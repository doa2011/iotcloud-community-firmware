#pragma once
#include <stdint.h>
#include <stddef.h>

// INTERNAL|8BIT only. A weather reservation blocks BLE restart until TLS exits.
// The public, small GATT lab uses smaller admission limits after releasing
// Classic BT. An authorized SDK may need more memory: retain the old limits.
namespace g3memory {
struct Limits {
  size_t startHeap,startBlock,runHeap,runBlock;
};
constexpr Limits labLimits={49152,16384,18432,8192};
// Protect the short-lived allocation peak before executing a general request.
// A light diagnostics read uses <= 6 KiB; a large command can need >16 KiB.
constexpr size_t temporaryReserve=8192;
inline bool workloadFits(size_t heap,size_t block,size_t peak,size_t largest){
  return heap>=peak&&heap-peak>=temporaryReserve&&block>=largest;
}
constexpr Limits sdkLimits={65536,32768,24576,16384};
enum class Reason : uint8_t { Disabled, Wifi, Busy, Weather, Workload, Heap, Block, Quiet, Cooldown, Headroom, Allowed };
inline const char *reasonName(Reason r){
  switch(r){
    case Reason::Disabled:return "disabled";
    case Reason::Wifi:return "wifi_not_stable";
    case Reason::Busy:return "g3_busy";
    case Reason::Weather:return "weather_reserved";
    case Reason::Workload:return "command_memory_reserved";
    case Reason::Heap:return "low_heap";
    case Reason::Block:return "fragmented_heap";
    case Reason::Quiet:return "quiet_wait";
    case Reason::Cooldown:return "low_memory_cooldown";
    case Reason::Headroom:return "low_memory_retry_headroom";
    default:return "allowed";
  }
}
struct Policy {
  static constexpr uint32_t quietMs=5000, reclaimMs=1500, cooldownMs=30000;
  bool quiet=false, blocked=false, cooling=false;
  uint32_t quietAt=0, blockedAt=0, coolingAt=0;
  size_t lastAdmission=0,retryFloor=0;
  // A pressure episode must be followed by a materially better heap sample,
  // not merely a time delay. Keep the raised floor until manual disable.
  static constexpr size_t retryGain=8192;
  size_t startFloor(Limits limits)const{
    return limits.startHeap>retryFloor?limits.startHeap:retryFloor;
  }
  struct Decision { bool allow, reclaim; Reason reason; };
  Decision poll(uint32_t now,bool enabled,bool wifi,bool heavy,bool weather,
                size_t heap,size_t block,bool running,Limits limits=sdkLimits,bool workload=false) {
    const bool lowHeap=heap<(running?limits.runHeap:limits.startHeap);
    const bool lowBlock=block<(running?limits.runBlock:limits.startBlock);
    const bool low=lowHeap||lowBlock;
    // Avoid repeatedly starting/tearing down the stack when the post-start
    // reserve proves insufficient. Manual disable resets the quiet/backoff state.
    if(!enabled){cooling=false;retryFloor=0;lastAdmission=0;}
    else if(running&&low&&!cooling){
      cooling=true;coolingAt=now;
      if(lastAdmission){
        const size_t floor=lastAdmission>SIZE_MAX-retryGain?SIZE_MAX:lastAdmission+retryGain;
        if(floor>retryFloor)retryFloor=floor;
      }
    }
    const bool pause=!enabled||!wifi||heavy||weather||workload||low;
    if(pause) {
      quiet=false;
      if(!blocked){blocked=true;blockedAt=now;}
      const bool reclaim=!enabled||weather||workload||(running&&low)||
        uint32_t(now-blockedAt)>=reclaimMs;
      const Reason r=!enabled?Reason::Disabled:!wifi?Reason::Wifi:
        weather?Reason::Weather:workload?Reason::Workload:heavy?Reason::Busy:lowHeap?Reason::Heap:Reason::Block;
      return {false,reclaim,r};
    }
    blocked=false;
    if(running)return {true,false,Reason::Allowed};
    if(cooling){
      if(uint32_t(now-coolingAt)<cooldownMs){
        quiet=false;return {false,false,Reason::Cooldown};
      }
      cooling=false;
    }
    if(heap<startFloor(limits)){
      quiet=false;return {false,false,Reason::Headroom};
    }
    if(!quiet){quiet=true;quietAt=now;}
    const bool ready=uint32_t(now-quietAt)>=quietMs;
    if(ready)lastAdmission=heap;
    return {ready,false,ready?Reason::Allowed:Reason::Quiet};
  }
};
}
