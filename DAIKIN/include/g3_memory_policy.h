#pragma once
#include <stdint.h>
#include <stddef.h>

// Conservative admission policy; measurements refer to INTERNAL|8BIT only.
// A weather reservation blocks BLE restart until the weather worker exits.
namespace g3memory {
struct Policy {
  static constexpr size_t startHeap=65536, startBlock=32768;
  static constexpr size_t runHeap=24576, runBlock=16384;
  static constexpr uint32_t quietMs=5000, reclaimMs=1500;
  bool quiet=false, blocked=false;
  uint32_t quietAt=0, blockedAt=0;
  struct Decision { bool allow, reclaim; };
  Decision poll(uint32_t now,bool enabled,bool wifi,bool heavy,bool weather,
                size_t heap,size_t block,bool running) {
    const bool low=heap<(running?runHeap:startHeap)||block<(running?runBlock:startBlock);
    const bool pause=!enabled||!wifi||heavy||weather||low;
    if(pause) {
      quiet=false;
      if(!blocked){blocked=true;blockedAt=now;}
      const bool reclaim=!enabled||weather||(running&&low)||
        uint32_t(now-blockedAt)>=reclaimMs;
      return {false,reclaim};
    }
    blocked=false;
    if(running)return {true,false};
    if(!quiet){quiet=true;quietAt=now;}
    return {uint32_t(now-quietAt)>=quietMs,false};
  }
};
}
