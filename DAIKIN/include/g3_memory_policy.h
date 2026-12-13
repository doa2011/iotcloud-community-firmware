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
constexpr Limits sdkLimits={65536,32768,24576,16384};
enum class Reason : uint8_t { Disabled, Wifi, Busy, Weather, Heap, Block, Quiet, Allowed };
inline const char *reasonName(Reason r){
  switch(r){
    case Reason::Disabled:return "disabled";
    case Reason::Wifi:return "wifi_not_stable";
    case Reason::Busy:return "g3_busy";
    case Reason::Weather:return "weather_reserved";
    case Reason::Heap:return "low_heap";
    case Reason::Block:return "fragmented_heap";
    case Reason::Quiet:return "quiet_wait";
    default:return "allowed";
  }
}
struct Policy {
  static constexpr uint32_t quietMs=5000, reclaimMs=1500;
  bool quiet=false, blocked=false;
  uint32_t quietAt=0, blockedAt=0;
  struct Decision { bool allow, reclaim; Reason reason; };
  Decision poll(uint32_t now,bool enabled,bool wifi,bool heavy,bool weather,
                size_t heap,size_t block,bool running,Limits limits=sdkLimits) {
    const bool lowHeap=heap<(running?limits.runHeap:limits.startHeap);
    const bool lowBlock=block<(running?limits.runBlock:limits.startBlock);
    const bool low=lowHeap||lowBlock;
    const bool pause=!enabled||!wifi||heavy||weather||low;
    if(pause) {
      quiet=false;
      if(!blocked){blocked=true;blockedAt=now;}
      const bool reclaim=!enabled||weather||(running&&low)||
        uint32_t(now-blockedAt)>=reclaimMs;
      const Reason r=!enabled?Reason::Disabled:!wifi?Reason::Wifi:
        weather?Reason::Weather:heavy?Reason::Busy:lowHeap?Reason::Heap:Reason::Block;
      return {false,reclaim,r};
    }
    blocked=false;
    if(running)return {true,false,Reason::Allowed};
    if(!quiet){quiet=true;quietAt=now;}
    const bool ready=uint32_t(now-quietAt)>=quietMs;
    return {ready,false,ready?Reason::Allowed:Reason::Quiet};
  }
};
}
