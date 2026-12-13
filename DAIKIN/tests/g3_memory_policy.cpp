#include "g3_memory_policy.h"
#include <cassert>
int main(){
  g3memory::Policy p;
  auto check=[&](uint32_t t,bool on,bool wifi,bool busy,bool weather,size_t heap,size_t block,bool running,bool a,bool r) {
    const auto d=p.poll(t,on,wifi,busy,weather,heap,block,running);
    assert(d.allow==a&&d.reclaim==r);
  };
  check(0,true,true,false,false,100000,40000,false,false,false);
  check(5000,true,true,false,false,100000,40000,false,true,false);
  check(5001,true,true,false,false,40000,20000,true,true,false);
  check(5002,true,true,true,false,40000,20000,true,false,false);
  check(6502,true,true,true,false,40000,20000,true,false,true);
  check(6503,true,true,false,true,100000,40000,false,false,true);
  check(6504,true,true,false,false,100000,40000,false,false,false);
  check(11504,true,true,false,false,100000,40000,false,true,false);
  check(11505,true,true,false,false,20000,20000,true,false,true);
  check(11506,false,true,false,false,100000,40000,true,false,true);
  check(11507,true,true,false,false,100000,20000,false,false,false);

  // Replay field measurements; the 24-cycle trace must not arm BLE again.
  g3memory::Policy lab;
  using g3memory::Reason;
  auto poll=[&](uint32_t t,size_t h,size_t b,bool allocated,bool enable=true,
                bool weather=false,g3memory::Limits limits=g3memory::labLimits){
    return lab.poll(t,enable,true,false,weather,h,b,allocated,limits);
  };
  assert(!poll(0,31996,10240,false).allow);
  assert(poll(1,55000,10240,false).reason==Reason::Block);
  for(uint32_t t=2;t<24*35000;t+=1000){
    auto d=poll(t,48916,23552,false);
    assert(!d.allow&&d.reason==Reason::Heap); // exact failed field admission
  }
  // The original 260-byte peak cannot be accepted as a normal workload.
  assert(!g3memory::workloadFits(16756,10000,20*1024,8192));
  assert(g3memory::workloadFits(24000,10000,6*1024,4096));
  assert(!g3memory::workloadFits(24000,10000,20*1024,8192));
  assert(!g3memory::workloadFits(40000,4095,6*1024,4096));
  g3memory::Policy command;
  auto reserved=command.poll(0,true,true,false,false,24000,10000,true,g3memory::labLimits,true);
  assert(!reserved.allow&&reserved.reclaim&&reserved.reason==Reason::Workload);
  assert(poll(900000,54800,23552,false).reason==Reason::Quiet);
  assert(poll(905000,54800,23552,false).allow);
  // Simulated improved startup: a 24 KiB debit and 6 KiB lightweight request.
  // This is a modeled workload, not a hardware measurement.
  for(uint32_t t=905001;t<906000;++t){
    const size_t heap=54800-24576-(t%2?6144:0);
    auto d=poll(t,heap,12000,true);
    assert(d.allow&&!d.reclaim);
  }
  // Weather can reserve the radio without falsely charging a pressure failure.
  assert(poll(906000,32000,12000,true,true,true).reason==Reason::Weather);
  assert(!poll(906001,54800,23552,false).allow);
  assert(poll(911001,54800,23552,false).allow);
  // Actual previous BLE post-start and peak: 16,756 B and 260 B.
  auto d=poll(911002,16756,10000,true);
  assert(!d.allow&&d.reclaim&&d.reason==Reason::Heap);
  d=poll(911003,260,128,true);
  assert(!d.allow&&d.reclaim);
  assert(lab.startFloor(g3memory::labLimits)==54800+8192);
  d=poll(911004,54800,23552,false);
  assert(!d.allow&&d.reason==Reason::Cooldown);
  // Even after cooldown, replay 24 automatic retries at unchanged heap.
  for(uint32_t t=945000;t<945000+24*35000;t+=1000){
    d=poll(t,54800,23552,false);
    assert(!d.allow&&d.reason==Reason::Headroom);
  }
  // Recovery only after a material increase, then another stable interval.
  d=poll(1800000,63000,25000,false);
  assert(!d.allow&&d.reason==Reason::Quiet);
  assert(poll(1805000,63000,25000,false).allow);
  assert(poll(1805001,63000,25000,true,false).reclaim);
  assert(lab.retryFloor==0);
  assert(g3memory::sdkLimits.startHeap==65536);
}
