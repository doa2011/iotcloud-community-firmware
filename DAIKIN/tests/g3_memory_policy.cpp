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
  // SS006 trace: the field's 20,668 B should no longer stop the SDK.
  g3memory::Policy research;
  auto rp=[&](uint32_t now,size_t heap,size_t block,bool allocated,bool enabled=true,bool workload=false){
    return research.poll(now,enabled,true,false,false,heap,block,allocated,g3memory::researchLimits,workload,true);
  };
  assert(!rp(0,62244,47104,false).allow);
  assert(rp(5000,62244,47104,false).allow);
  assert(rp(5001,35864,22000,true).allow);
  assert(rp(5100,20668,12000,true).allow);
  auto soft=rp(6000,18000,9000,true);
  assert(soft.allow&&!soft.reclaim);
  assert(rp(10999,18000,9000,true).allow);
  assert(rp(11000,25000,9000,true).allow); // transient recovered
  assert(research.retryFloor==0);
  assert(rp(12000,18000,9000,true).allow);
  assert(rp(16999,18000,9000,true).allow);
  auto stop=rp(17000,18000,9000,true);
  assert(!stop.allow&&stop.reclaim);
  assert(!rp(17001,35000,9000,true).allow); // do not cancel in-flight teardown
  assert(research.startFloor(g3memory::researchLimits)==56*1024);
  assert(!rp(18000,70896,51200,false).allow);
  assert(!rp(47000,70896,51200,false).allow);
  assert(rp(52000,70896,51200,false).allow);
  assert(rp(52001,7932,8192,true).reclaim); // emergency floor
  assert(research.startFloor(g3memory::researchLimits)==60*1024);
  assert(!rp(172001,60000,20000,false).allow); // retry floor decays
  assert(research.startFloor(g3memory::researchLimits)==56*1024);
  assert(rp(177001,60000,20000,false).allow);
  assert(rp(177002,30000,4095,true).reclaim); // largest block emergency
  assert(rp(177003,30000,16000,true,false).reclaim);
  assert(research.retryFloor==0);
  g3memory::Policy urgent;
  assert(urgent.poll(1,true,true,false,false,50000,20000,true,g3memory::researchLimits,true,true).reclaim);
  // millis wrap must not prematurely expire the grace.
  g3memory::Policy wrap;
  auto wp=[&](uint32_t now){return wrap.poll(now,true,true,false,false,18000,9000,true,g3memory::researchLimits,false,true);};
  assert(wp(UINT32_MAX-2000).allow);
  assert(wp(2998).allow);
  assert(wp(2999).reclaim);
  // Album operations no longer force SS006 radio teardown.
  assert(!g3memory::mediaBlocksBle(true,false,false,true,true));
  assert(!g3memory::mediaBlocksBle(true,false,false,false,true));
  assert(g3memory::mediaBlocksBle(true,true,false,false,true));
  assert(g3memory::mediaBlocksBle(true,false,true,true,true));
  assert(g3memory::mediaBlocksBle(false,false,false,true,true)); // legacy unchanged
  assert(g3memory::workloadFits(27992,8192,g3memory::researchAlbumControlPeak,g3memory::researchAlbumControlBlock));
  assert(!g3memory::workloadFits(27992,8192,20*1024,8192));
  assert(!g3memory::workloadFits(19000,8192,g3memory::researchAlbumControlPeak,g3memory::researchAlbumControlBlock));
  g3memory::Policy album;
  auto ap=[&](uint32_t now,size_t heap,size_t block,bool relay,bool ota){
    return album.poll(now,true,true,g3memory::mediaBlocksBle(true,relay,ota,true,true),
       false,heap,block,true,g3memory::researchLimits,false,true);
  };
  assert(ap(0,36400,20480,false,false).allow); // field heap before reclaim
  assert(ap(100,27992,8192,false,false).allow);
  assert(ap(200,19000,8192,false,false).allow); // soft pressure
  assert(ap(5100,19000,8192,false,false).allow);
  assert(ap(5200,30000,8192,false,false).allow); // short dip recovered
  assert(ap(5300,5052,8192,false,false).reclaim); // emergency protection intact
  g3memory::Policy camera;
  assert(camera.poll(0,true,true,g3memory::mediaBlocksBle(true,true,false,false,true),
      false,36400,20480,true,g3memory::researchLimits,false,true).reclaim);
}
