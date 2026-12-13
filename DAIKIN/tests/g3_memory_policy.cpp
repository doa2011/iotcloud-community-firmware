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

  // Real user's observed numbers must NOT admit an unproven startup.
  g3memory::Policy lab;
  using g3memory::Reason;
  auto d=lab.poll(0,true,true,false,false,31996,10240,false,g3memory::labLimits);
  assert(!d.allow&&d.reason==Reason::Heap);
  d=lab.poll(1,true,true,false,false,55000,10240,false,g3memory::labLimits);
  assert(!d.allow&&d.reason==Reason::Block);
  d=lab.poll(2,true,true,false,false,47996,25600,false,g3memory::labLimits);
  assert(!d.allow&&d.reason==Reason::Quiet);
  d=lab.poll(5002,true,true,false,false,47996,25600,false,g3memory::labLimits);
  assert(d.allow&&d.reason==Reason::Allowed);
  // Once allocation is underway use the run reserve, not the start gate.
  d=lab.poll(5003,true,true,false,false,30000,12000,true,g3memory::labLimits);
  assert(d.allow&&!d.reclaim);
  d=lab.poll(5004,true,true,false,true,30000,12000,true,g3memory::labLimits);
  assert(!d.allow&&d.reclaim&&d.reason==Reason::Weather);
  d=lab.poll(5005,true,true,false,false,17000,12000,true,g3memory::labLimits);
  assert(!d.allow&&d.reclaim&&d.reason==Reason::Heap);
  d=lab.poll(5006,true,true,false,false,30000,7000,true,g3memory::labLimits);
  assert(!d.allow&&d.reclaim&&d.reason==Reason::Block);
  d=lab.poll(5007,true,true,false,false,47996,25600,false,g3memory::labLimits);
  assert(!d.allow&&!d.reclaim&&d.reason==Reason::Cooldown);
  d=lab.poll(35005,true,true,false,false,47996,25600,false,g3memory::labLimits);
  assert(!d.allow&&d.reason==Reason::Quiet);
  d=lab.poll(40005,true,true,false,false,47996,25600,false,g3memory::labLimits);
  assert(d.allow);
  g3memory::Policy sdk;
  d=sdk.poll(0,true,true,false,false,47996,25600,false,g3memory::sdkLimits);
  assert(!d.allow&&d.reason==Reason::Heap);
}
