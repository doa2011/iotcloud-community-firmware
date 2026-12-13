#if defined(PHICOMM_G3_BLE_LAB) && defined(IOTCLOUD_BRY88_SCREEN)
#include "g3_ble_lab.h"
#include "../../include/g3_ble_sample.h"
#include <atomic>
#include <string.h>
#include "esp_bt.h"
#include "esp_heap_caps.h"
#include "esp_nimble_hci.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "os/os_mbuf.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"

// Arduino's startup must retain the BT controller memory for a native host.
extern "C" bool btInUse();
static const bool btMemoryKept __attribute__((used))=btInUse();

namespace {
std::atomic<bool> desired{false}, ready{false}, permitted{false};
std::atomic<int> failure{0};
std::atomic<uint16_t> peer{BLE_HS_CONN_HANDLE_NONE};
enum class Life : uint8_t { Off, Starting, Running, Stopping, Failed };
std::atomic<Life> life{Life::Off};
std::atomic<bool> memorySettled{true};
// Classic-only reservation is not needed by any experimental build.
int classicRelease=ESP_ERR_INVALID_STATE;
unsigned classicBefore=0,classicAfter=0,classicBlockBefore=0,classicBlockAfter=0;
std::atomic<bool> hostExited{true}, advertising{false};
std::atomic<uint32_t> hostSyncSince{0};
std::atomic<TaskHandle_t> hostTask{nullptr};
std::atomic<unsigned> starts{0}, stops{0}, beforeStart{0}, afterStart{0},
  beforeStop{0}, afterStop{0}, hostStackFree{0};
constexpr uint32_t byteCaps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
unsigned byteHeap(){return heap_caps_get_free_size(byteCaps);}

uint8_t ownAddress=0;
portMUX_TYPE sampleMux=portMUX_INITIALIZER_UNLOCKED;
g3ble::Sample current={{1,0,0,0,0,0,0,0,0}};
// Original experimental UUIDs, not an existing manufacturer's product.
// ESP-IDF 4.4 BLE_UUID128_INIT uses C-only nested designators (.u.type);
// positional aggregate initialization is portable to the ESP32 C++11 compiler.
const ble_uuid128_t service={{BLE_UUID_TYPE_128},{0x02,0x55,0xf3,0x8c,0x17,0x7c,0x6e,0xb8,0x99,0x45,0x2a,0x78,0x01,0x30,0x9d,0xce}};
const ble_uuid128_t sample={{BLE_UUID_TYPE_128},{0x02,0x55,0xf3,0x8c,0x17,0x7c,0x6e,0xb8,0x99,0x45,0x2a,0x78,0x02,0x30,0x9d,0xce}};
constexpr char name[]="G3 Sensor Lab";

int readSample(uint16_t, uint16_t, ble_gatt_access_ctxt *ctxt, void *) {
  if(ctxt->op!=BLE_GATT_ACCESS_OP_READ_CHR || !desired || !permitted)
    return BLE_ATT_ERR_READ_NOT_PERMITTED;
  portENTER_CRITICAL(&sampleMux);
  auto snapshot=current;
  portEXIT_CRITICAL(&sampleMux);
  return os_mbuf_append(ctxt->om,snapshot.bytes,sizeof(snapshot.bytes))==0
      ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}
const ble_gatt_chr_def chars[]={
  {.uuid=&sample.u,.access_cb=readSample,.flags=BLE_GATT_CHR_F_READ},
  {0}
};
const ble_gatt_svc_def services[]={
  {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&service.u,.characteristics=chars},
  {0}
};
int gapEvent(ble_gap_event *event, void *) {
  if(xTaskGetCurrentTaskHandle()==hostTask.load())hostStackFree=uxTaskGetStackHighWaterMark(nullptr);
  if(event->type==BLE_GAP_EVENT_CONNECT){
    // Advertising ends even when the connection attempt fails.
    advertising=false;
    if(event->connect.status==0)peer=event->connect.conn_handle;
  }
  if(event->type==BLE_GAP_EVENT_ADV_COMPLETE)advertising=false;
  if(event->type==BLE_GAP_EVENT_DISCONNECT)peer=BLE_HS_CONN_HANDLE_NONE;
  return 0;
}
void reset(int) { hostSyncSince=xTaskGetTickCount();ready=false;advertising=false;peer=BLE_HS_CONN_HANDLE_NONE; }
void sync() {
  if(ble_hs_util_ensure_addr(0)!=0 || ble_hs_id_infer_auto(0,&ownAddress)!=0) {
    failure=-1;return;
  }
  hostStackFree=uxTaskGetStackHighWaterMark(nullptr);
  ready=true;
}
void host(void *) {
  // Own this task explicitly, so startup failures and exit are observable.
  hostTask=xTaskGetCurrentTaskHandle();
  nimble_port_run();
  hostStackFree=uxTaskGetStackHighWaterMark(nullptr);
  ready=false;advertising=false;hostTask=nullptr;hostExited=true;
  vTaskDelete(nullptr);
}
int begin() {
  ready=false;advertising=false;peer=BLE_HS_CONN_HANDLE_NONE;
  esp_bt_controller_config_t config=BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  esp_err_t rc=esp_bt_controller_init(&config);
  if(rc!=ESP_OK)return rc;
  rc=esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if(rc!=ESP_OK){esp_bt_controller_deinit();return rc;}
  rc=esp_nimble_hci_init();
  if(rc!=ESP_OK){esp_bt_controller_disable();esp_bt_controller_deinit();return rc;}
  nimble_port_init();
  ble_hs_cfg.sync_cb=sync;
  ble_hs_cfg.reset_cb=reset;
  ble_svc_gap_init();ble_svc_gatt_init();
  int result=ble_svc_gap_device_name_set(name);
  if(!result)result=ble_gatts_count_cfg(services);
  if(!result)result=ble_gatts_add_svcs(services);
  if(!result){
    hostExited=false;
    if(xTaskCreate(host,"g3-ble-host",CONFIG_BT_NIMBLE_TASK_STACK_SIZE,
        nullptr,configMAX_PRIORITIES-4,nullptr)==pdPASS)return 0;
    hostExited=true;result=ESP_ERR_NO_MEM;
  }
  nimble_port_deinit();
  esp_nimble_hci_and_controller_deinit();
  return result;
}
// Never release the permanent BTDM memory region: BLE must be restartable
// within this boot. The APIs below reclaim only deinitializable resources.
int shutdown() {
  const int result=nimble_port_stop();
  if(result)return result;
  for(unsigned i=0;!hostExited&&i<200;++i)vTaskDelay(pdMS_TO_TICKS(10));
  if(!hostExited)return ESP_ERR_TIMEOUT;
  nimble_port_deinit();
  return esp_nimble_hci_and_controller_deinit();
}
void lifecycleWorker(void *){
  const bool start=life==Life::Starting;
  if(start){
    beforeStart=byteHeap();hostStackFree=0;
    const int rc=begin();
    if(rc)failure=rc;
    afterStart=byteHeap();
    if(!rc){
      hostSyncSince=xTaskGetTickCount();
      ++starts;life=Life::Running;
    }
    else {
      memorySettled=(esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_IDLE&&hostExited);
      life=Life::Failed;
    }
  }else{
    beforeStop=byteHeap();
    const int rc=shutdown();
    ready=false;advertising=false;
    if(rc)failure=rc;afterStop=byteHeap();
    if(!rc){++stops;memorySettled=true;life=failure?Life::Failed:Life::Off;}
    else {memorySettled=false;life=Life::Failed;}
  }
  // No lifecycle calls after publication; the idle task reclaims this stack.
  vTaskDelete(nullptr);
}
bool schedule(Life transition){
  life=transition;
  if(transition==Life::Starting)memorySettled=false;
  if(xTaskCreate(lifecycleWorker,"g3-ble-life",4096,nullptr,2,nullptr)==pdPASS)
    return true;
  life=transition==Life::Starting?Life::Off:Life::Running;
  if(transition==Life::Starting)memorySettled=true;
  return false; // retry after the poll interval; weather keeps its reservation
}
void stop() {
  if(!ready)return;
  if(ble_gap_adv_active())ble_gap_adv_stop();
  advertising=false;
  auto connected=peer.load();
  if(connected!=BLE_HS_CONN_HANDLE_NONE)
    ble_gap_terminate(connected,BLE_ERR_REM_USER_CONN_TERM);
}
void advertise() {
  if(!ready||peer!=BLE_HS_CONN_HANDLE_NONE)return;
  if(ble_gap_adv_active()){advertising=true;return;}
  ble_hs_adv_fields fields={};
  fields.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
  fields.uuids128=&service;fields.num_uuids128=1;fields.uuids128_is_complete=1;
  int rc=ble_gap_adv_set_fields(&fields);
  if(rc!=0){failure=rc;return;}
  ble_hs_adv_fields response={};
  response.name=reinterpret_cast<const uint8_t*>(name);
  response.name_len=sizeof(name)-1;response.name_is_complete=1;
  rc=ble_gap_adv_rsp_set_fields(&response);
  if(rc!=0){failure=rc;return;}
  ble_gap_adv_params params={};
  params.conn_mode=BLE_GAP_CONN_MODE_UND;params.disc_mode=BLE_GAP_DISC_MODE_GEN;
  params.itvl_min=800;params.itvl_max=960;
  rc=ble_gap_adv_start(ownAddress,nullptr,BLE_HS_FOREVER,&params,gapEvent,nullptr);
  if(rc!=0)failure=rc;else advertising=ble_gap_adv_active()&&peer==BLE_HS_CONN_HANDLE_NONE;
}
}
// Called once at setup, before Wi-Fi allocates its buffers. Keep BLE/BTDM
// shared memory intact so the BLE controller remains restartable this boot.
void g3BleLabReleaseClassicMemory(){
  classicBefore=byteHeap();classicBlockBefore=heap_caps_get_largest_free_block(byteCaps);
  if(esp_bt_controller_get_status()==ESP_BT_CONTROLLER_STATUS_IDLE)
    classicRelease=esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
  classicAfter=byteHeap();classicBlockAfter=heap_caps_get_largest_free_block(byteCaps);
}
int g3BleLabClassicReleaseResult(){return classicRelease;}
unsigned g3BleLabClassicHeapBefore(){return classicBefore;}
unsigned g3BleLabClassicHeapAfter(){return classicAfter;}
unsigned g3BleLabClassicBlockBefore(){return classicBlockBefore;}
unsigned g3BleLabClassicBlockAfter(){return classicBlockAfter;}
bool g3BleLabAllocated(){
  if(g3sdk::selected())return !g3sdk::status().settled;
  return !memorySettled;
}
bool g3BleLabEnable(bool enabled) {
  if(g3sdk::selected())return g3sdk::enable(enabled);
  if(enabled&&failure)return false;
  desired=enabled;
  if(!enabled)permitted=false;
  return true;
}
void g3BleLabPoll(bool allowed,bool reclaim,const g3miot::Snapshot &snapshot) {
  if(g3sdk::selected()){g3sdk::poll(allowed,snapshot);return;}
  const auto wire=g3ble::encode(snapshot.values[0],snapshot.values[1],snapshot.values[2],snapshot.values[5]);
  portENTER_CRITICAL(&sampleMux);current=wire;portEXIT_CRITICAL(&sampleMux);
  permitted=allowed&&desired;
  static uint32_t lastPoll=0;
  const uint32_t now=xTaskGetTickCount();
  if(now-lastPoll<pdMS_TO_TICKS(100))return;
  lastPoll=now;
  const auto state=life.load();
  if(state==Life::Starting||state==Life::Stopping||state==Life::Failed)return;
  // A successful controller launch is not readiness. If the host never
  // synchronizes (or never re-synchronizes after reset), surface a fault and
  // reclaim rather than reporting "waiting" indefinitely.
  if(state==Life::Running&&!ready&&uint32_t(now-hostSyncSince.load())>=pdMS_TO_TICKS(8000)){
    int expected=0;
    failure.compare_exchange_strong(expected,ESP_ERR_TIMEOUT);
  }
  if(!permitted||failure){
    permitted=false;
    if(state==Life::Running){
      stop();
      if(reclaim||!desired||failure)schedule(Life::Stopping);
    }
    return;
  }
  if(state==Life::Off){schedule(Life::Starting);return;}
  if(ready)advertise();
}
bool g3BleLabRequested(){return g3sdk::selected()?g3sdk::requested():desired.load();}
bool g3BleLabReady(){return g3sdk::selected()?g3sdk::status().life==g3miot::Life::Running:life==Life::Running&&ready;}
bool g3BleLabAdvertising(){return g3sdk::selected()?g3sdk::status().advertising:life==Life::Running&&advertising;}
bool g3BleLabMemorySettled(){return g3sdk::selected()?g3sdk::status().settled:memorySettled.load();}
const char *g3BleLabLifecycle(){
  if(g3sdk::selected()){
    switch(g3sdk::status().life){
      case g3miot::Life::Off:return "off";
      case g3miot::Life::Starting:return "starting";
      case g3miot::Life::Running:return "running";
      case g3miot::Life::Stopping:return "stopping";
      default:return "failed";
    }
  }
  switch(life.load()){
    case Life::Off:return "off";
    case Life::Starting:return "starting";
    case Life::Running:return "running";
    case Life::Stopping:return "stopping";
    default:return "failed";
  }
}
int g3BleLabError(){return g3sdk::selected()?g3sdk::status().error:failure.load();}
unsigned g3BleLabStarts(){return g3sdk::selected()?g3sdk::starts():starts.load();}
unsigned g3BleLabStops(){return g3sdk::selected()?g3sdk::stops():stops.load();}
unsigned g3BleLabHeapBeforeStart(){return g3sdk::selected()?g3sdk::heapBeforeStart():beforeStart.load();}
unsigned g3BleLabHeapAfterStart(){return g3sdk::selected()?g3sdk::heapAfterStart():afterStart.load();}
unsigned g3BleLabHeapBeforeStop(){return g3sdk::selected()?g3sdk::heapBeforeStop():beforeStop.load();}
unsigned g3BleLabHeapAfterStop(){return g3sdk::selected()?g3sdk::heapAfterStop():afterStop.load();}
unsigned g3BleLabHostStackFree(){return g3sdk::selected()?g3sdk::stackFree():hostStackFree.load();}
#endif
