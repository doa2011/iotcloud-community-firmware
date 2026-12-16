#if defined(PHICOMM_G3_MIOT_RESEARCH) && defined(IOTCLOUD_BRY88_SCREEN)
#include "../../include/g3_miot_research.h"
#include "../../include/g3_miot_port.h"
#include "../../include/g3_miot_wire.h"
#include "../../include/g3_miot_beacon.h"
#include "miot_ble/miot_auth.h"
#include "miot_ble/miot_ag2.h"
#include <atomic>
#include <new>
#include <string.h>
#include "esp_bt.h"
#include "esp_nimble_hci.h"
#include "esp_system.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "os/os_mbuf.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "nvs.h"

extern "C" void miot_port_esp32_crypto_init(void);
extern "C" void miot_port_esp32_crypto_deinit(void);
namespace g3miot {
namespace {
constexpr uint16_t none=BLE_HS_CONN_HANDLE_NONE;
constexpr char ns[]="g3miotair";
struct Stored {
  uint32_t version=1;
  uint32_t highWater=0;
  miot_auth_identity_t id{};
};
struct Rx { uint32_t generation;uint16_t peer;uint8_t channel,len,data[64]; };
bool nonzero(const uint8_t *p,size_t n){uint8_t b=0;while(n--)b|=*p++;return b!=0;}
uint32_t ms(){return uint32_t(xTaskGetTickCount())*portTICK_PERIOD_MS;}
class ResearchPort final : public Port {
  static ResearchPort *self;
  Runtime *runtime_=nullptr;
  WireSession *wire_=nullptr;
  miot_auth_t auth_{};
  miot_ag2_t ag_{};
  Stored stored_{};
  uint32_t next_=0,end_=0,seen_=0,lastAdv_=0;
  uint16_t tid_=0,ownerPeer_=none;
  uint8_t own_=0,mac_[6]={};
  ResearchWheel wheel_;
  bool controller_=false,hci_=false,hostInit_=false,window_=false,bound_=false,session_=false;
  bool haveStored_=false,storeError_=false,adv_=false;
  std::atomic<bool> synced_{false},exited_{true},reset_{false};
  std::atomic<uint16_t> peer_{none};
  std::atomic<uint32_t> generation_{0};
  QueueHandle_t rx_=nullptr;
  uint16_t handles_[4]={};
  ble_uuid16_t service_={{BLE_UUID_TYPE_16},0xfe95};
  ble_uuid16_t ids_[4]={{{BLE_UUID_TYPE_16},0x0010},{{BLE_UUID_TYPE_16},0x0019},
                        {{BLE_UUID_TYPE_16},0x001a},{{BLE_UUID_TYPE_16},0x001b}};
  ble_gatt_chr_def chars_[5]={};
  ble_gatt_svc_def services_[2]={};
  bool identityValid(const miot_auth_identity_t &id)const{
    return id.pid==researchPid&&!memcmp(id.mac,mac_,6)&&nonzero(id.did,20)&&
      nonzero(id.sign,64)&&nonzero(id.token,12)&&nonzero(id.bind_key,16);
  }
  bool writeStore(){
    nvs_handle_t h;
    if(nvs_open(ns,NVS_READWRITE,&h)!=ESP_OK)return false;
    auto rc=nvs_set_blob(h,"binding",&stored_,sizeof(stored_));
    if(rc==ESP_OK)rc=nvs_commit(h);
    nvs_close(h);return rc==ESP_OK;
  }
  void loadStore(){
    stored_=Stored{};haveStored_=false;
    nvs_handle_t h;
    if(nvs_open(ns,NVS_READONLY,&h)!=ESP_OK)return;
    size_t n=sizeof(stored_);
    auto rc=nvs_get_blob(h,"binding",&stored_,&n);nvs_close(h);
    if(rc!=ESP_OK||n!=sizeof(stored_)||stored_.version!=1){stored_=Stored{};return;}
    haveStored_=identityValid(stored_.id);
  }
  bool reserve(uint32_t &v){
    if(!bound_||storeError_)return false;
    if(next_==end_){
      if(stored_.highWater>UINT32_MAX-20000)return false;
      const auto old=stored_.highWater;stored_.highWater+=20000;
      if(!writeStore()){stored_.highWater=old;storeError_=true;return false;}
      next_=old;end_=stored_.highWater;
    }
    v=next_++;return true;
  }
  static bool reserveCb(void *p,uint32_t &v){return static_cast<ResearchPort*>(p)->reserve(v);}
  static int randomCb(void *,uint8_t *p,size_t n){esp_fill_random(p,n);return 0;}
  static bool loadCb(void *p,miot_auth_identity_t *id){
    auto &s=*static_cast<ResearchPort*>(p);if(!s.haveStored_)return false;
    *id=s.stored_.id;return true;
  }
  // The research SDK may invoke save before the cloud registration result.
  // Only commit at its final result, with a nonempty encrypted DID/signature.
  // This is the upstream experimental flow, not validation of a trust chain.
  static void saveCb(void *,const miot_auth_identity_t *){}
  int notify(unsigned channel,const uint8_t *d,size_t n){
    int rc=-1;
    for(unsigned attempt=0;attempt<3;++attempt){
      if(ownerPeer_==none||peer_!=ownerPeer_||generation_!=seen_||!handles_[channel])return -1;
      auto *om=ble_hs_mbuf_from_flat(d,n);
      if(om){rc=ble_gattc_notify_custom(ownerPeer_,handles_[channel],om);if(!rc)return 0;}
      vTaskDelay(pdMS_TO_TICKS(10));
    }
    return rc;
  }
  static int note10(void *p,const uint8_t *d,size_t len){
    auto &s=*static_cast<ResearchPort*>(p);
    if(len&&d[0]==MIOT_AUTH_R_REG_OK){
      // Never generate DID or key material outside the normal protocol.
      // Keep registration confined to the user's local pairing window.
      if(!s.window_||!s.auth_.bound||!s.identityValid(s.auth_.id)){
        s.auth_.bound=0;uint8_t fail[4]={MIOT_AUTH_R_REG_FAIL,0,0,0};return s.notify(0,fail,4);
      }
      s.stored_.id=s.auth_.id;
      if(!s.writeStore()){
        s.auth_.bound=0;s.storeError_=true;
        uint8_t fail[4]={MIOT_AUTH_R_REG_FAIL,0,0,0};return s.notify(0,fail,4);
      }
      s.bound_=s.haveStored_=true;s.next_=s.end_=s.stored_.highWater;
    }
    return s.notify(0,d,len);
  }
  static int note19(void *p,const uint8_t *d,size_t n){return static_cast<ResearchPort*>(p)->notify(1,d,n);}
  static void agSend(void *p,const uint8_t *d,size_t n){static_cast<ResearchPort*>(p)->notify(2,d,n);}
  static void agFrame(void *p,const uint8_t *d,size_t n){
    auto &s=*static_cast<ResearchPort*>(p);
    uint8_t out[160];
    if(s.wire_&&s.session_){
      int m=s.wire_->receive(s.ownerPeer_,d,n,out,sizeof(out));
      if(m>0)miot_ag2_send(&s.ag_,out,size_t(m));
    }
  }
  void resetSession(){
    session_=false;if(wire_)wire_->reset();
    miot_auth_on_disconnect(&auth_);auth_.bound=bound_;
    if(bound_)auth_.id=stored_.id;
    else {auth_.id={};auth_.id.pid=researchPid;memcpy(auth_.id.mac,mac_,6);}
    miot_ag2_init(&ag_);ag_.user=this;ag_.send=agSend;ag_.on_frame=agFrame;
  }
  static int access(uint16_t conn,uint16_t attr,ble_gatt_access_ctxt *ctxt,void *arg){
    auto &s=*static_cast<ResearchPort*>(arg);
    if(ctxt->op!=BLE_GATT_ACCESS_OP_WRITE_CHR||conn!=s.peer_)return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    Rx r{};r.peer=conn;r.generation=s.generation_;
    const uint16_t len=OS_MBUF_PKTLEN(ctxt->om);
    if(!len||len>sizeof(r.data))return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    r.len=uint8_t(len);unsigned i=0;
    for(;i<4&&s.handles_[i]!=attr;++i){}
    if(i==4)return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    r.channel=uint8_t(i);
    uint16_t copied=0;
    if(ble_hs_mbuf_to_flat(ctxt->om,r.data,sizeof(r.data),&copied)||copied!=len)return BLE_ATT_ERR_UNLIKELY;
    return s.rx_&&xQueueSend(s.rx_,&r,0)==pdTRUE?0:BLE_ATT_ERR_INSUFFICIENT_RES;
  }
  static int gap(ble_gap_event *e,void *arg){
    auto &s=*static_cast<ResearchPort*>(arg);
    if(e->type==BLE_GAP_EVENT_CONNECT){++s.generation_;s.peer_=e->connect.status?none:e->connect.conn_handle;}
    if(e->type==BLE_GAP_EVENT_DISCONNECT){++s.generation_;s.peer_=none;}
    return 0;
  }
  static void sync(){
    auto &s=*self;
    if(ble_hs_util_ensure_addr(0)||ble_hs_id_infer_auto(0,&s.own_)||
       ble_hs_id_copy_addr(s.own_,s.mac_,nullptr)){s.reset_=true;return;}
    s.synced_=true;
  }
  static void reset(int){self->reset_=true;self->synced_=false;}
  static void host(void *p){
    auto &s=*static_cast<ResearchPort*>(p);nimble_port_run();
    s.synced_=false;s.exited_=true;vTaskDelete(nullptr);
  }
  void stopAdv(){
    if(synced_&&ble_gap_adv_active())ble_gap_adv_stop();
    adv_=false;
  }
  bool advertisingFrame(){
    if(!synced_||peer_!=none||(!window_&&!bound_)){stopAdv();return true;}
    if(uint32_t(ms()-lastAdv_)<(bound_?wheel_.interval():1500)&&ble_gap_adv_active()){adv_=true;return true;}
    lastAdv_=ms();
    uint8_t sd[26]={0x95,0xfe};int n=-1;
    unsigned transmitted=99;float sentValue=NAN;
    if(!bound_){
      // Standard upstream unbound discovery; only during explicit pairing.
      n=miot_beacon_frame_unbound(researchPid,mac_,0x30,0x58,0x10,uint8_t(ms()/1500),sd+2,sizeof(sd)-2);
    }else{
      const auto profile=researchProfile();miot_beacon_cfg_t cfg{};cfg.pid=researchPid;
      memcpy(cfg.mac_air,mac_,6);memcpy(cfg.beacon_key,stored_.id.bind_key,16);
      Value gas{};
      const bool gasValid=runtime_->localRead(3,1031,gas)==Result::Ok;
      for(unsigned i=0;i<4;++i){
        unsigned j=wheel_.select(lastAdv_,gasValid,gas.number);
        const auto &prop=profile.properties[j];Value v{};
        if(runtime_->localRead(prop.siid,prop.piid,v)!=Result::Ok)continue;
        // Single property per frame; no-MAC floats fit the 31-byte legacy ADV.
        n=encodeBeacon(*runtime_,cfg,researchObject(prop.siid,prop.piid),v,
          v.format!=Format::Float,reserveCb,this,sd+2,sizeof(sd)-2);
        if(n>0){transmitted=j;sentValue=v.number;break;}
      }
    }
    if(n<=0){stopAdv();return !storeError_;}
    stopAdv();
    ble_hs_adv_fields fields={};fields.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    fields.svc_data_uuid16=sd;fields.svc_data_uuid16_len=uint8_t(n+2);
    if(ble_gap_adv_set_fields(&fields))return false;
    const char name[]="G3 MIoT Lab";
    ble_hs_adv_fields response={};response.name=reinterpret_cast<const uint8_t*>(name);
    response.name_len=sizeof(name)-1;response.name_is_complete=1;
    if(ble_gap_adv_rsp_set_fields(&response))return false;
    ble_gap_adv_params params={};params.conn_mode=BLE_GAP_CONN_MODE_UND;params.disc_mode=BLE_GAP_DISC_MODE_GEN;
    params.itvl_min=wheel_.gasActive()?160:800;params.itvl_max=wheel_.gasActive()?240:960;
    if(ble_gap_adv_start(own_,nullptr,BLE_HS_FOREVER,&params,gap,this))return false;
    adv_=true;if(transmitted!=99)wheel_.sent(lastAdv_,transmitted,sentValue);return true;
  }
public:
  bool start(Runtime &rt)override{
    self=this;runtime_=&rt;window_=bound_=session_=adv_=storeError_=false;
    peer_=none;ownerPeer_=none;reset_=synced_=false;exited_=true;
    lastAdv_=0;wheel_.reset();
    rx_=xQueueCreate(12,sizeof(Rx));if(!rx_)return false;
    wire_=new(std::nothrow) WireSession(rt);if(!wire_)return false;
    esp_bt_controller_config_t config=BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    if(esp_bt_controller_init(&config)!=ESP_OK)return false;controller_=true;
    if(esp_bt_controller_enable(ESP_BT_MODE_BLE)!=ESP_OK)return false;
    if(esp_nimble_hci_init()!=ESP_OK)return false;hci_=true;
    nimble_port_init();hostInit_=true;
    ble_hs_cfg.sync_cb=sync;ble_hs_cfg.reset_cb=reset;
    ble_svc_gap_init();ble_svc_gatt_init();
    if(ble_svc_gap_device_name_set("G3 MIoT Lab"))return false;
    memset(chars_,0,sizeof(chars_));memset(services_,0,sizeof(services_));
    for(unsigned i=0;i<4;++i){chars_[i].uuid=&ids_[i].u;chars_[i].access_cb=access;chars_[i].arg=this;
      chars_[i].flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP|(i==3?0:BLE_GATT_CHR_F_NOTIFY);
      chars_[i].val_handle=&handles_[i];}
    services_[0].type=BLE_GATT_SVC_TYPE_PRIMARY;services_[0].uuid=&service_.u;services_[0].characteristics=chars_;
    if(ble_gatts_count_cfg(services_)||ble_gatts_add_svcs(services_))return false;
    exited_=false;
    if(xTaskCreate(host,"g3-miot-host",CONFIG_BT_NIMBLE_TASK_STACK_SIZE,this,configMAX_PRIORITIES-4,nullptr)!=pdPASS){exited_=true;return false;}
    for(unsigned i=0;i<400&&!synced_&&!reset_;++i)vTaskDelay(pdMS_TO_TICKS(10));
    if(!synced_)return false;
    loadStore();bound_=haveStored_;next_=end_=stored_.highWater;
    miot_port_esp32_crypto_init();
    miot_auth_port_t p={};p.user=this;p.notify_0010=note10;p.notify_0019=note19;
    p.random=randomCb;p.load=loadCb;p.save=saveCb;
    miot_auth_init(&auth_,&p);miot_auth_set_mode(&auth_,MIOT_AUTH_MODE_STANDARD);
    auth_.id.pid=researchPid;memcpy(auth_.id.mac,mac_,6);resetSession();
    return true;
  }
  bool stop()override{
    window_=false;stopAdv();
    if(synced_&&peer_!=none)ble_gap_terminate(peer_,BLE_ERR_REM_USER_CONN_TERM);
    if(hostInit_&&!exited_){
      if(nimble_port_stop())return false;
      for(unsigned i=0;i<200&&!exited_;++i)vTaskDelay(pdMS_TO_TICKS(10));
      if(!exited_)return false;
    }
    if(hostInit_){nimble_port_deinit();hostInit_=false;}
    if(hci_){if(esp_nimble_hci_and_controller_deinit()!=ESP_OK)return false;hci_=controller_=false;}
    else if(controller_){
      if(esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_ENABLED&&esp_bt_controller_disable()!=ESP_OK)return false;
      if(esp_bt_controller_deinit()!=ESP_OK)return false;controller_=false;
    }
    if(rx_){vQueueDelete(rx_);rx_=nullptr;}
    delete wire_;wire_=nullptr;runtime_=nullptr;
    miot_port_esp32_crypto_deinit();memset(&auth_,0,sizeof(auth_));stored_=Stored{};
    return true;
  }
  bool poll()override{
    if(reset_||!synced_||storeError_)return false;
    const auto gen=generation_.load();
    if(gen!=seen_){seen_=gen;ownerPeer_=peer_;resetSession();}
    Rx r{};
    for(unsigned count=0;count<12&&xQueueReceive(rx_,&r,0)==pdTRUE;++count){
      if(r.generation!=seen_||r.peer!=ownerPeer_||r.peer!=peer_)continue;
      if(!bound_&&!window_)continue;
      if(r.channel==0){
        if(r.len==4&&(r.data[0]&0x7f)==0x22){
          if(bound_||!window_)continue;
          miot_auth_prepare(&auth_);
        }
        if(r.len==4&&r.data[0]==MIOT_AUTH_CMD_LOGIN&&!bound_)continue;
        miot_auth_on_0010(&auth_,r.data,r.len);
      }else if(r.channel==1){miot_auth_on_0019(&auth_,r.data,r.len);}
      else if(session_)miot_ag2_rx(&ag_,r.data,r.len);
      if(bound_&&!session_&&miot_auth_is_logged_in(&auth_)&&wire_){
        session_=true;if(!wire_->open(ownerPeer_,miot_auth_session_keys(&auth_),40))session_=false;
      }
    }
    if(ownerPeer_!=none&&(window_||bound_))miot_auth_poll(&auth_,ms());
    return advertisingFrame();
  }
  bool registrationWindow(bool open)override{
    window_=open;
    if(!open&&!bound_){if(peer_!=none)ble_gap_terminate(peer_,BLE_ERR_REM_USER_CONN_TERM);stopAdv();resetSession();}
    return true;
  }
  bool registered() const override{return bound_;}
  bool authenticated(uint32_t c) const override{return bound_&&session_&&c==ownerPeer_&&c==peer_;}
  bool advertising() const override{return adv_&&peer_==none;}
  bool submit(uint16_t siid,uint16_t piid,Value value)override{
    if(!bound_)return false;
    if(session_&&wire_){
      uint8_t out[64];int n=wire_->report(++tid_,siid,piid,value,out,sizeof(out));
      if(n>0)miot_ag2_send(&ag_,out,size_t(n));
    }
    // Broadcast loop reads live values directly; do not imply cloud delivery.
    return researchObject(siid,piid)!=0;
  }
};
ResearchPort *ResearchPort::self=nullptr;
}
Port *authorizedPort(){static ResearchPort port;return &port;}
}
#endif
