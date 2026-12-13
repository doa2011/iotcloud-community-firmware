#if defined(PHICOMM_G3_BLE_LAB) && defined(IOTCLOUD_BRY88_SCREEN)
#include "g3_ble_lab.h"
#include <atomic>
#include <string.h>
#include "esp_bt.h"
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
bool attempted=false;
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
  if(event->type==BLE_GAP_EVENT_CONNECT && event->connect.status==0)
    peer=event->connect.conn_handle;
  if(event->type==BLE_GAP_EVENT_DISCONNECT)peer=BLE_HS_CONN_HANDLE_NONE;
  return 0;
}
void reset(int) { ready=false;peer=BLE_HS_CONN_HANDLE_NONE; }
void sync() {
  if(ble_hs_util_ensure_addr(0)!=0 || ble_hs_id_infer_auto(0,&ownAddress)!=0) {
    failure=-1;return;
  }
  ready=true;
}
void host(void *) { nimble_port_run();nimble_port_freertos_deinit(); }
int begin() {
  // Single attempt per boot. No destructive reinitialisation on failure.
  esp_bt_controller_config_t config=BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  esp_err_t rc=esp_bt_controller_init(&config);
  if(rc!=ESP_OK)return rc;
  rc=esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if(rc!=ESP_OK)return rc;
  rc=esp_nimble_hci_init();
  if(rc!=ESP_OK)return rc;
  nimble_port_init();
  ble_hs_cfg.sync_cb=sync;
  ble_hs_cfg.reset_cb=reset;
  ble_svc_gap_init();ble_svc_gatt_init();
  if(int result=ble_svc_gap_device_name_set(name))return result;
  if(int result=ble_gatts_count_cfg(services))return result;
  if(int result=ble_gatts_add_svcs(services))return result;
  nimble_port_freertos_init(host);
  return 0;
}
void stop() {
  if(!ready)return;
  if(ble_gap_adv_active())ble_gap_adv_stop();
  auto connected=peer.load();
  if(connected!=BLE_HS_CONN_HANDLE_NONE)
    ble_gap_terminate(connected,BLE_ERR_REM_USER_CONN_TERM);
}
void advertise() {
  if(!ready||peer!=BLE_HS_CONN_HANDLE_NONE||ble_gap_adv_active())return;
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
  if(rc!=0)failure=rc;
}
}
bool g3BleLabEnable(bool enabled) {
  if(enabled&&failure)return false;
  desired=enabled;
  if(!enabled){permitted=false;stop();}
  return true;
}
void g3BleLabPoll(bool allowed,const g3ble::Sample &snapshot) {
  portENTER_CRITICAL(&sampleMux);current=snapshot;portEXIT_CRITICAL(&sampleMux);
  permitted=allowed&&desired;
  // Avoid repeated host commands on every 10 ms application loop.
  static uint32_t lastPoll=0;
  const uint32_t now=xTaskGetTickCount();
  if(now-lastPoll<pdMS_TO_TICKS(100))return;
  lastPoll=now;
  if(!permitted){if(ready&&(ble_gap_adv_active()||peer!=BLE_HS_CONN_HANDLE_NONE))stop();return;}
  if(!attempted){attempted=true;failure=begin();}
  if(!failure)advertise();
}
bool g3BleLabRequested(){return desired;}
bool g3BleLabReady(){return ready;}
bool g3BleLabAdvertising(){return ready&&ble_gap_adv_active();}
int g3BleLabError(){return failure;}
#endif
