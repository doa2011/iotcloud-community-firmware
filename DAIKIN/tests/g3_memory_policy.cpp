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
}
