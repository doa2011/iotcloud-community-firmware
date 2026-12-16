#if defined(PHICOMM_G3_BLE_LAB) && defined(IOTCLOUD_BRY88_SCREEN)
#include "g3_miot_sdk.h"
#include "../../include/g3_miot_product.h"
#include <atomic>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"
#if !defined(PHICOMM_G3_MIOT_SDK) && !defined(PHICOMM_G3_MIOT_RESEARCH)
namespace g3miot { Port *authorizedPort(){return nullptr;} }
#endif
namespace g3sdk {
namespace {
std::atomic<bool> desired{false},permitted{false},active{false};
std::atomic<unsigned> nStart{0},nStop{0},beforeStart{0},afterStart{0},
    beforeStop{0},afterStop{0},stackMargin{0};
struct Input {
  g3miot::Snapshot sample;
  uint32_t capturedAt;
  bool pair;
};
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
Input input={{{NAN,NAN,NAN,NAN,NAN,NAN}},0,false};
g3miot::Status state;
unsigned heap(){return heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
uint32_t nowMs(){return uint32_t(xTaskGetTickCount())*portTICK_PERIOD_MS;}
void publish(const g3miot::Status &s){
  portENTER_CRITICAL(&mux);state=s;portEXIT_CRITICAL(&mux);
}
void worker(void *){
  // Lifetime is permanent, even if a vendor shutdown fails. Never release a
  // callback context that a faulty port might still hold. No accesses from
  // another task are permitted by the SDK contract.
  static g3miot::Runtime runtime(*g3miot::authorizedPort(),g3miot::productProfile());
  beforeStart=heap();
  bool first=true,stopping=false;
  for(;;){
    Input next;
    portENTER_CRITICAL(&mux);next=input;input.pair=false;portEXIT_CRITICAL(&mux);
    const bool allow=desired.load()&&permitted.load();
    if(!allow&&!stopping){beforeStop=heap();stopping=true;}
    runtime.tick(nowMs(),next.sample,next.capturedAt,allow,next.pair);
    const auto s=runtime.status();
    if(first){afterStart=heap();if(s.life==g3miot::Life::Running)++nStart;first=false;}
    stackMargin=uxTaskGetStackHighWaterMark(nullptr);
    if(s.life!=g3miot::Life::Running){
      if(stopping){afterStop=heap();if(s.settled)++nStop;}
      publish(s);break;
    }
    publish(s);
    vTaskDelay(pdMS_TO_TICKS(50));
  }
  active=false;
  vTaskDelete(nullptr);
}
}
bool selected(){
#if defined(PHICOMM_G3_MIOT_SDK) || defined(PHICOMM_G3_MIOT_RESEARCH)
  return true;
#else
  return false;
#endif
}
bool available(){return selected()&&g3miot::authorizedPort()!=nullptr&&g3miot::validProfile(g3miot::productProfile());}
bool requested(){return desired;}
g3miot::Status status(){
  portENTER_CRITICAL(&mux);const auto s=state;portEXIT_CRITICAL(&mux);
  return s;
}
bool enable(bool on){
  if(on&&(!available()||status().life==g3miot::Life::Failed))return false;
  desired=on;
  if(!on){permitted=false;portENTER_CRITICAL(&mux);input.pair=false;portEXIT_CRITICAL(&mux);}
  return true;
}
bool pair(){
  if(!available()||!desired||!permitted)return false;
  portENTER_CRITICAL(&mux);
  const bool ok=state.life==g3miot::Life::Running&&state.known&&!state.registered&&!state.window;
  if(ok)input.pair=true;
  portEXIT_CRITICAL(&mux);
  return ok;
}
void poll(bool allow,const g3miot::Snapshot &sample){
  if(!available())return;
  const auto now=nowMs();
  permitted=allow&&desired;
#ifdef PHICOMM_G3_MIOT_RESEARCH
  const auto mapped=g3miot::researchSnapshot(sample);
#else
  const auto &mapped=sample;
#endif
  portENTER_CRITICAL(&mux);
  input.sample=mapped;input.capturedAt=now;
  if(!permitted)input.pair=false;
  portEXIT_CRITICAL(&mux);
  if(!permitted||active||status().life==g3miot::Life::Failed)return;
  static uint32_t last=0;
  if(uint32_t(now-last)<100)return;
  last=now;
  active=true;
  g3miot::Status pending=status();pending.life=g3miot::Life::Starting;pending.settled=false;
  publish(pending);
  #ifdef PHICOMM_G3_MIOT_RESEARCH
  constexpr unsigned ownerStack=8192; // crypto runs here, not in NimBLE host
#else
  constexpr unsigned ownerStack=4096;
#endif
  if(xTaskCreate(worker,"g3-miot",ownerStack,nullptr,2,nullptr)!=pdPASS){
    pending.life=g3miot::Life::Off;pending.settled=true;
    publish(pending);active=false;
  }
}
unsigned starts(){return nStart;} unsigned stops(){return nStop;}
unsigned heapBeforeStart(){return beforeStart;} unsigned heapAfterStart(){return afterStart;}
unsigned heapBeforeStop(){return beforeStop;} unsigned heapAfterStop(){return afterStop;}
unsigned stackFree(){return stackMargin;}
}
#endif
