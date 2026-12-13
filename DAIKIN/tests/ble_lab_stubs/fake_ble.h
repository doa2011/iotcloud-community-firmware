#pragma once
// Test-only API facsimile of the subset used by g3_ble_lab.cpp.
// Never linked into ESP32 builds. The fake tracks requests, not RF behavior.
#include <cstddef>
#include <cstdint>
#include <vector>
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_ERR_INVALID_STATE=0x103,ESP_ERR_NO_MEM=0x101,ESP_ERR_TIMEOUT=0x107;
enum { ESP_BT_CONTROLLER_STATUS_IDLE, ESP_BT_CONTROLLER_STATUS_INITED, ESP_BT_CONTROLLER_STATUS_ENABLED };
enum { ESP_BT_MODE_CLASSIC_BT, ESP_BT_MODE_BLE };
struct esp_bt_controller_config_t {};
#define BT_CONTROLLER_INIT_CONFIG_DEFAULT() esp_bt_controller_config_t{}
constexpr uint32_t MALLOC_CAP_INTERNAL=1,MALLOC_CAP_8BIT=2;
esp_err_t esp_bt_controller_init(esp_bt_controller_config_t*);
esp_err_t esp_bt_controller_enable(int);
esp_err_t esp_bt_controller_disable();
esp_err_t esp_bt_controller_deinit();
esp_err_t esp_bt_controller_mem_release(int);
int esp_bt_controller_get_status();
size_t heap_caps_get_free_size(uint32_t);
size_t heap_caps_get_largest_free_block(uint32_t);
esp_err_t esp_nimble_hci_init();
esp_err_t esp_nimble_hci_and_controller_deinit();

using TaskHandle_t=void*;
using TaskFunction_t=void(*)(void*);
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define pdMS_TO_TICKS(ms) (ms)
#define pdPASS 1
#define configMAX_PRIORITIES 25
#define CONFIG_BT_NIMBLE_TASK_STACK_SIZE 4096
void portENTER_CRITICAL(portMUX_TYPE*);
void portEXIT_CRITICAL(portMUX_TYPE*);
uint32_t xTaskGetTickCount();
TaskHandle_t xTaskGetCurrentTaskHandle();
unsigned uxTaskGetStackHighWaterMark(TaskHandle_t);
int xTaskCreate(TaskFunction_t,const char*,unsigned,void*,int,TaskHandle_t*);
void vTaskDelete(TaskHandle_t);
void vTaskDelay(unsigned);

constexpr uint8_t BLE_UUID_TYPE_128=128;
struct ble_uuid_t { uint8_t type; };
struct ble_uuid128_t { ble_uuid_t u; uint8_t value[16]; };
struct os_mbuf { std::vector<uint8_t> data; };
int os_mbuf_append(os_mbuf*,const void*,size_t);
constexpr int BLE_GATT_ACCESS_OP_READ_CHR=0,BLE_ATT_ERR_READ_NOT_PERMITTED=2,BLE_ATT_ERR_INSUFFICIENT_RES=17;
struct ble_gatt_access_ctxt { int op; os_mbuf *om; };
using AccessCallback=int(*)(uint16_t,uint16_t,ble_gatt_access_ctxt*,void*);
struct ble_gatt_chr_def { const ble_uuid_t *uuid; AccessCallback access_cb; unsigned flags; };
struct ble_gatt_svc_def { unsigned type; const ble_uuid_t* uuid; const ble_gatt_chr_def* characteristics; };
constexpr unsigned BLE_GATT_SVC_TYPE_PRIMARY=1,BLE_GATT_CHR_F_READ=2;
struct ble_hs_cfg_t { void(*sync_cb)(); void(*reset_cb)(int); };
extern ble_hs_cfg_t ble_hs_cfg;
int ble_hs_util_ensure_addr(int);
int ble_hs_id_infer_auto(int,uint8_t*);
void ble_svc_gap_init();
void ble_svc_gatt_init();
int ble_svc_gap_device_name_set(const char*);
int ble_gatts_count_cfg(const ble_gatt_svc_def*);
int ble_gatts_add_svcs(const ble_gatt_svc_def*);
void nimble_port_init();
void nimble_port_run();
int nimble_port_stop();
void nimble_port_deinit();
constexpr uint16_t BLE_HS_CONN_HANDLE_NONE=0xffff;
constexpr int BLE_GAP_EVENT_CONNECT=1,BLE_GAP_EVENT_ADV_COMPLETE=2,BLE_GAP_EVENT_DISCONNECT=3;
struct ble_gap_event { int type; struct { int status; uint16_t conn_handle; } connect; };
using GapCallback=int(*)(ble_gap_event*,void*);
constexpr uint8_t BLE_HS_ADV_F_DISC_GEN=2,BLE_HS_ADV_F_BREDR_UNSUP=4;
struct ble_hs_adv_fields {
  uint8_t flags;
  const ble_uuid128_t *uuids128;
  uint8_t num_uuids128,uuids128_is_complete;
  const uint8_t *name;
  uint8_t name_len,name_is_complete;
};
struct ble_gap_adv_params { uint8_t conn_mode,disc_mode; uint16_t itvl_min,itvl_max; };
constexpr int BLE_GAP_CONN_MODE_UND=2,BLE_GAP_DISC_MODE_GEN=2,BLE_HS_FOREVER=-1,BLE_ERR_REM_USER_CONN_TERM=0x13;
int ble_gap_adv_active();
int ble_gap_adv_set_fields(const ble_hs_adv_fields*);
int ble_gap_adv_rsp_set_fields(const ble_hs_adv_fields*);
int ble_gap_adv_start(uint8_t,const void*,int,const ble_gap_adv_params*,GapCallback,void*);
int ble_gap_adv_stop();
int ble_gap_terminate(uint16_t,int);
