// Exercise the actual g3_ble_lab.cpp and g3_memory_policy.h with a deterministic
// IDF/FreeRTOS API fake. The 24 KiB startup debit is an input, not a measured
// ESP32 value. Physical GATT/RF validation remains a separate hardware test.
#include "fake_ble.h"
#include "../src/ble_lab/g3_ble_lab.h"
#include "../include/g3_memory_policy.h"
#include "../include/g3_ble_sample.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

namespace {
constexpr unsigned controllerBytes=12288,hciBytes=4096,hostBytes=4096,hostStack=4096,lifeStack=4096;
constexpr unsigned idleHeap=54800;
std::atomic<unsigned> heap{idleHeap},block{23552},ticks{0};
std::atomic<int> controller{ESP_BT_CONTROLLER_STATUS_IDLE};
std::atomic<bool> radio{false},syncAllowed{true},hostEntered{false},stopRequested{false},hostFinished{true};
std::mutex hostMutex,sampleMutex;
std::condition_variable hostCv;
std::thread hostThread;
thread_local TaskHandle_t taskId=nullptr;
int hostId,workerId;
TaskFunction_t pendingWorker=nullptr;
void *workerArg=nullptr;
bool failInit=false,failAdv=false;
unsigned advCalls=0,classicCalls=0;
const ble_gatt_svc_def *registered=nullptr;
std::string gapName,scanName;
std::vector<uint8_t> advUuid;
GapCallback gapCallback=nullptr;
void *gapArg=nullptr;
void debit(unsigned n){assert(heap.load()>=n);heap.fetch_sub(n);}
void credit(unsigned n){heap.fetch_add(n);}
void waitUntil(const std::atomic<bool>&v){
  for(int i=0;i<1000&&!v.load();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  assert(v.load());
}
void pump(){
  if(pendingWorker){
    auto fn=pendingWorker;auto arg=workerArg;pendingWorker=nullptr;
    taskId=&workerId;fn(arg);taskId=nullptr;credit(lifeStack);
  }
}
void gap(int type,int status=0,uint16_t handle=1){
  assert(gapCallback);
  ble_gap_event e{};e.type=type;e.connect.status=status;e.connect.conn_handle=handle;
  if(type==BLE_GAP_EVENT_CONNECT||type==BLE_GAP_EVENT_ADV_COMPLETE)radio=false;
  assert(gapCallback(&e,gapArg)==0);
}
g3memory::Policy policy;
g3miot::Snapshot snapshot{{14.8f,62,505,21,0,94}};
void poll(uint32_t now,bool weather=false,bool workload=false,bool busy=false){
  ticks=now;
  const auto d=policy.poll(now,g3BleLabRequested(),true,busy,weather,heap,block,g3BleLabAllocated(),g3memory::labLimits,workload);
  g3BleLabPoll(d.allow,d.reclaim,snapshot);
  pump();
}
void waitReady(){
  waitUntil(hostEntered);
  for(int i=0;i<1000&&!g3BleLabReady();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
  assert(g3BleLabReady());
}
void startAt(unsigned t){
  assert(g3BleLabEnable(true));
  poll(t);assert(!g3BleLabAdvertising());
  poll(t+4900);assert(!g3BleLabAdvertising());
  poll(t+5000);waitReady();
  poll(t+5100);assert(g3BleLabAdvertising()&&radio);
  assert(std::strcmp(g3BleLabLifecycle(),"running")==0);
  assert(g3BleLabError()==0);
}
void offAt(unsigned t){
  assert(g3BleLabEnable(false));poll(t);
  assert(!g3BleLabAdvertising()&&!radio&&g3BleLabMemorySettled());
  assert(std::strcmp(g3BleLabLifecycle(),"off")==0);
}
} // namespace

ble_hs_cfg_t ble_hs_cfg{};
extern "C" bool btInUse(){return true;}
namespace g3sdk {
bool selected(){return false;} bool available(){return false;} bool enable(bool){return false;}
bool requested(){return false;} bool pair(){return false;}
void poll(bool,const g3miot::Snapshot&){} g3miot::Status status(){return {};}
unsigned starts(){return 0;} unsigned stops(){return 0;} unsigned heapBeforeStart(){return 0;}
unsigned heapAfterStart(){return 0;} unsigned heapBeforeStop(){return 0;}
unsigned heapAfterStop(){return 0;} unsigned stackFree(){return 0;}
}
esp_err_t esp_bt_controller_init(esp_bt_controller_config_t*){
  assert(controller==ESP_BT_CONTROLLER_STATUS_IDLE);
  if(failInit)return ESP_ERR_NO_MEM;
  debit(controllerBytes);controller=ESP_BT_CONTROLLER_STATUS_INITED;return ESP_OK;
}
esp_err_t esp_bt_controller_enable(int mode){assert(controller==ESP_BT_CONTROLLER_STATUS_INITED&&mode==ESP_BT_MODE_BLE);controller=ESP_BT_CONTROLLER_STATUS_ENABLED;return ESP_OK;}
esp_err_t esp_bt_controller_disable(){assert(controller==ESP_BT_CONTROLLER_STATUS_ENABLED);controller=ESP_BT_CONTROLLER_STATUS_INITED;return ESP_OK;}
esp_err_t esp_bt_controller_deinit(){assert(controller==ESP_BT_CONTROLLER_STATUS_INITED);controller=ESP_BT_CONTROLLER_STATUS_IDLE;credit(controllerBytes);return ESP_OK;}
esp_err_t esp_bt_controller_mem_release(int mode){assert(mode==ESP_BT_MODE_CLASSIC_BT&&controller==ESP_BT_CONTROLLER_STATUS_IDLE);++classicCalls;credit(14992);return ESP_OK;}
int esp_bt_controller_get_status(){return controller;}
size_t heap_caps_get_free_size(uint32_t caps){assert(caps==(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));return heap;}
size_t heap_caps_get_largest_free_block(uint32_t){return block;}
esp_err_t esp_nimble_hci_init(){debit(hciBytes);return ESP_OK;}
esp_err_t esp_nimble_hci_and_controller_deinit(){credit(hciBytes);esp_bt_controller_disable();return esp_bt_controller_deinit();}
void portENTER_CRITICAL(portMUX_TYPE*){sampleMutex.lock();}
void portEXIT_CRITICAL(portMUX_TYPE*){sampleMutex.unlock();}
uint32_t xTaskGetTickCount(){return ticks;}
TaskHandle_t xTaskGetCurrentTaskHandle(){return taskId;}
unsigned uxTaskGetStackHighWaterMark(TaskHandle_t){return 3072;}
int xTaskCreate(TaskFunction_t fn,const char*name,unsigned stack,void*arg,int,TaskHandle_t*){
  if(std::strcmp(name,"g3-ble-life")==0){
    assert(stack==lifeStack&&!pendingWorker);debit(stack);pendingWorker=fn;workerArg=arg;return pdPASS;
  }
  assert(std::strcmp(name,"g3-ble-host")==0&&stack==hostStack&&!hostThread.joinable());
  debit(stack);hostFinished=false;
  hostThread=std::thread([fn,arg,stack]{taskId=&hostId;fn(arg);credit(stack);hostFinished=true;});
  return pdPASS;
}
void vTaskDelete(TaskHandle_t){}
void vTaskDelay(unsigned){std::this_thread::sleep_for(std::chrono::milliseconds(1));}
int os_mbuf_append(os_mbuf*b,const void*p,size_t n){auto x=static_cast<const uint8_t*>(p);b->data.insert(b->data.end(),x,x+n);return 0;}
int ble_hs_util_ensure_addr(int){return 0;}
int ble_hs_id_infer_auto(int,uint8_t*a){*a=0;return 0;}
void ble_svc_gap_init(){}
void ble_svc_gatt_init(){}
int ble_svc_gap_device_name_set(const char*n){gapName=n;return 0;}
int ble_gatts_count_cfg(const ble_gatt_svc_def*s){assert(s[0].type==BLE_GATT_SVC_TYPE_PRIMARY&&s[1].type==0);return 0;}
int ble_gatts_add_svcs(const ble_gatt_svc_def*s){registered=s;return 0;}
void nimble_port_init(){debit(hostBytes);hostEntered=false;stopRequested=false;registered=nullptr;}
void nimble_port_run(){
  hostEntered=true;
  if(syncAllowed)ble_hs_cfg.sync_cb();
  std::unique_lock<std::mutex> lock(hostMutex);
  hostCv.wait(lock,[]{return stopRequested.load();});
}
int nimble_port_stop(){
  radio=false;
  {std::lock_guard<std::mutex> lock(hostMutex);stopRequested=true;}
  hostCv.notify_all();return 0;
}
void nimble_port_deinit(){if(hostThread.joinable())hostThread.join();assert(hostFinished);credit(hostBytes);}
int ble_gap_adv_active(){return radio;}
int ble_gap_adv_set_fields(const ble_hs_adv_fields*f){
  assert(f->flags==(BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP));
  assert(f->num_uuids128==1&&f->uuids128_is_complete&&f->uuids128->u.type==BLE_UUID_TYPE_128);
  advUuid.assign(f->uuids128->value,f->uuids128->value+16);
  assert(3+2+advUuid.size()<=31);return 0;
}
int ble_gap_adv_rsp_set_fields(const ble_hs_adv_fields*f){
  assert(f->name_is_complete&&f->name_len+2<=31);scanName.assign(reinterpret_cast<const char*>(f->name),f->name_len);return 0;
}
int ble_gap_adv_start(uint8_t addr,const void*,int duration,const ble_gap_adv_params*p,GapCallback cb,void*arg){
  assert(addr==0&&duration==BLE_HS_FOREVER&&p->conn_mode==BLE_GAP_CONN_MODE_UND&&p->disc_mode==BLE_GAP_DISC_MODE_GEN);
  assert(p->itvl_min==800&&p->itvl_max==960&&!radio);
  ++advCalls;gapCallback=cb;gapArg=arg;
  if(failAdv)return 42;
  radio=true;return 0;
}
int ble_gap_adv_stop(){radio=false;return 0;}
int ble_gap_terminate(uint16_t handle,int){gap(BLE_GAP_EVENT_DISCONNECT,0,handle);return 0;}

int main(int argc,char**argv){
  const std::string scenario=argc>1?argv[1]:"normal";
  heap=idleHeap-14992;g3BleLabReleaseClassicMemory();
  assert(classicCalls==1&&g3BleLabClassicReleaseResult()==ESP_OK&&heap==idleHeap);
  if(scenario=="init-fail"){
    failInit=true;assert(g3BleLabEnable(true));poll(100);poll(5100);
    assert(std::strcmp(g3BleLabLifecycle(),"failed")==0&&g3BleLabError()==ESP_ERR_NO_MEM);
    assert(g3BleLabMemorySettled()&&!radio&&heap==idleHeap);
    assert(!g3BleLabEnable(true));
  }else if(scenario=="adv-fail"){
    failAdv=true;assert(g3BleLabEnable(true));poll(100);poll(5100);waitReady();
    poll(5200);assert(!g3BleLabAdvertising()&&g3BleLabError()==42);
    poll(5300);assert(g3BleLabMemorySettled()&&!radio&&heap==idleHeap);
    assert(std::strcmp(g3BleLabLifecycle(),"failed")==0);
  }else if(scenario=="sync-timeout"){
    syncAllowed=false;assert(g3BleLabEnable(true));poll(100);poll(5100);waitUntil(hostEntered);
    assert(!g3BleLabReady()&&!radio);
    poll(13200); // time since successful controller/host launch > 8 seconds
    assert(g3BleLabError()==ESP_ERR_TIMEOUT&&g3BleLabMemorySettled()&&!radio);
    assert(std::strcmp(g3BleLabLifecycle(),"failed")==0&&heap==idleHeap);
  }else if(scenario=="field-profile"){
    // User observation: 53156 -> 28036 after BLE start, transient low
    // 13256 before reclaim. Model the original 14780 B pressure conservatively,
    // with only 12 KiB of the estimated sparse-record saving credited.
    credit(53156+12288-idleHeap);block=25600;
    const unsigned baseline=heap.load();
    startAt(100);
    unsigned minHeap=heap.load();
    for(unsigned t=5300;t<=1805300;t+=100){
      const unsigned pressure=14780+((t%1000==300)?2048:0);
      debit(pressure);block=12000;minHeap=std::min(minHeap,heap.load());
      poll(t);credit(pressure);block=25600;
      assert(g3BleLabAdvertising()&&radio&&g3BleLabStarts()==1&&g3BleLabStops()==0);
    }
    gap(BLE_GAP_EVENT_CONNECT,0,7);gap(BLE_GAP_EVENT_DISCONNECT,0,7);
    poll(1805400);assert(radio);
    offAt(1805500);assert(heap==baseline);
    std::cout<<"30 min modeled field pressure, min "<<minHeap<<" B, one start/one explicit stop, no automatic reclaim\n";
  }else if(scenario=="normal"){
    startAt(100);
    assert(g3BleLabStarts()==1&&g3BleLabStops()==0&&heap==idleHeap-24576);
    const std::vector<uint8_t> expectedUuid={0x02,0x55,0xf3,0x8c,0x17,0x7c,0x6e,0xb8,0x99,0x45,0x2a,0x78,0x01,0x30,0x9d,0xce};
    assert(advUuid==expectedUuid&&gapName=="G3 Sensor Lab"&&scanName==gapName);
    // Two simulated minutes of polling, including periodic small status reads.
    for(unsigned t=5300;t<=125300;t+=100){
      debit(6144);poll(t);credit(6144);
      assert(g3BleLabAdvertising()&&radio&&g3BleLabStarts()==1&&g3BleLabStops()==0);
    }
    gap(BLE_GAP_EVENT_CONNECT,0,7);
    assert(!g3BleLabAdvertising());
    os_mbuf b;ble_gatt_access_ctxt c{BLE_GATT_ACCESS_OP_READ_CHR,&b};
    assert(registered[0].characteristics[0].flags==BLE_GATT_CHR_F_READ);
    const uint8_t *uuid=reinterpret_cast<const ble_uuid128_t*>(registered[0].characteristics[0].uuid)->value;
    assert(uuid[12]==2&&registered[0].characteristics[0].access_cb(7,1,&c,nullptr)==0);
    const auto sample=g3ble::encode(14.8f,62,505,94);
    assert(b.data==std::vector<uint8_t>(sample.bytes,sample.bytes+9));
    gap(BLE_GAP_EVENT_DISCONNECT,0,7);poll(125400);
    assert(g3BleLabAdvertising()&&radio);
    gap(BLE_GAP_EVENT_CONNECT,1,0);assert(!g3BleLabAdvertising());poll(125500);assert(g3BleLabAdvertising()&&radio);
    // A real GAP reset requires a new sync; the timer is refreshed at reset.
    radio=false;ble_hs_cfg.reset_cb(1);
    assert(!g3BleLabReady()&&!g3BleLabAdvertising());
    poll(125550);assert(g3BleLabError()==0);
    ble_hs_cfg.sync_cb();
    poll(125600);assert(radio&&g3BleLabAdvertising());
    // Reserve weather and large command memory: controller off, later resume.
    poll(125700,true);assert(g3BleLabMemorySettled()&&!radio);
    poll(140000,true);assert(g3BleLabStarts()==1);
    poll(140100);poll(145100);waitReady();poll(145200);assert(radio);
    poll(145300,false,true);assert(g3BleLabMemorySettled()&&!radio);
    poll(145400);poll(150400);waitReady();poll(150500);assert(radio);
    // Reproduce previous field pressure, then prohibit unchanged-heap restart.
    const unsigned pressure=heap.load()-16756;debit(pressure);
    poll(150600);credit(pressure);assert(g3BleLabMemorySettled()&&!radio&&heap==idleHeap);
    const unsigned prior=g3BleLabStarts();
    for(unsigned t=151000;t<151000+24*35000;t+=1000){poll(t);assert(g3BleLabStarts()==prior&&!radio);}
    credit(8192);poll(1000000);poll(1005000);waitReady();poll(1005100);assert(radio);
    offAt(1005200);debit(8192);assert(heap==idleHeap);
    for(unsigned i=0;i<20;++i){unsigned t=1010000+i*10000;startAt(t);offAt(t+5200);assert(heap==idleHeap);}
    assert(g3BleLabStarts()==g3BleLabStops()&&g3BleLabStarts()==24);
    std::cout<<"24 modeled starts/stops, 120 s continuous simulated broadcast, GATT read and recovery passed\n";
  }else assert(false);
  std::cout<<"PASS BLE lifecycle "<<scenario<<" (fake controller; not RF)\n";
}
