#include "g3_miot_port.h"
#include <cassert>
using namespace g3miot;
struct Fake final:Port{
  bool bound=false,auth=false,window=false,live=false;
  bool startOK=true,stopOK=true,pollOK=true,windowOK=true,bindOnPoll=false;
  int starts=0,stops=0,reports=0,opens=0;
  Runtime *runtime=nullptr;
  bool start(Runtime &r)override{++starts;runtime=&r;live=startOK;window=false;return startOK;}
  bool stop()override{++stops;if(stopOK){live=false;window=false;}return stopOK;}
  bool poll()override{if(bindOnPoll)bound=true;return pollOK;}
  bool registrationWindow(bool open)override{if(!windowOK)return false;window=open;if(open)++opens;return true;}
  bool registered()const override{return bound;}
  bool authenticated(uint32_t connection)const override{return auth&&connection==7;}
  bool advertising()const override{return live&&window;}
  bool submit(uint16_t siid,uint16_t piid,Value value)override{
    assert(bound&&siid==101&&piid==11&&value.number==23.5f);++reports;return true;
  }
};
int main(){
  const Property p[]={{Field::Temperature,101,11,Format::Float,-40,85,0.5f,true}};
  const Snapshot sample{{23.3f,NAN,NAN,NAN,NAN,NAN}};
  Fake sdk;
  Runtime r(sdk,{p,1});
  auto tick=[&](uint32_t now,bool allow=true,bool pair=false){
    r.tick(now,sample,now,allow,pair);
  };
  Value v{};
  tick(0,false,true);assert(sdk.starts==0);
  tick(1);assert(sdk.starts==1&&!sdk.window&&r.status().known);
  assert(r.read(7,101,11,v)==Result::Unauthorized);
  tick(2,true,true);assert(sdk.window&&sdk.opens==1);
  tick(3,true,true);assert(sdk.opens==1);
  tick(120002);assert(!sdk.window);
  tick(120003,true,true);assert(sdk.window);
  sdk.bound=true;tick(120004);assert(!sdk.window&&r.status().registered&&sdk.reports==1);
  assert(r.read(7,101,11,v)==Result::Unauthorized);
  sdk.auth=true;
  assert(r.read(8,101,11,v)==Result::Unauthorized);
  assert(r.read(7,101,11,v)==Result::Ok&&v.number==23.5f);
  tick(120005,false,true);assert(r.status().settled&&sdk.stops==1&&!r.status().known);
  assert(r.read(7,101,11,v)==Result::Unauthorized);
  tick(120006);assert(sdk.starts==2&&!sdk.window&&sdk.reports==2);
  sdk.bound=false;tick(120007);assert(!r.status().registered);
  sdk.bound=true;tick(120008);assert(sdk.reports==3);
  r.tick(124009,sample,120008,true,false);assert(r.status().settled&&sdk.stops==2);
  tick(124010);assert(sdk.starts==3);
  sdk.stopOK=false;tick(124011,false);
  assert(r.status().life==Life::Failed&&!r.status().settled&&r.status().error==5);
  tick(124012);assert(sdk.starts==3);
  // Even when a faulty vendor still retains its authenticated connection,
  // a later resource-ready tick must not reopen access after failed stop.
  assert(sdk.bound&&sdk.auth&&sdk.live);
  assert(r.read(7,101,11,v)==Result::Unauthorized);
  // Registration loss observed before poll resets cached reports even if
  // the SDK restores registration during the same poll.
  Fake rebound;rebound.bound=true;rebound.auth=true;
  Runtime rebinding(rebound,{p,1});
  rebinding.tick(10,sample,10,true,false);assert(rebound.reports==1);
  rebound.bound=false;rebound.bindOnPoll=true;
  rebinding.tick(11,sample,11,true,false);
  assert(rebound.bound&&rebound.reports==2);

  Fake failure;failure.startOK=false;
  Runtime startFail(failure,{p,1});
  startFail.tick(1,sample,1,true,true);
  assert(startFail.status().settled&&startFail.status().life==Life::Failed&&failure.stops==1);
  Fake empty;Runtime noProfile(empty,{nullptr,0});
  noProfile.tick(1,sample,1,true,true);assert(!noProfile.configured()&&empty.starts==0);
  Fake wrap;Runtime rollover(wrap,{p,1});
  rollover.tick(UINT32_MAX-1000,sample,UINT32_MAX-1000,true,true);
  rollover.tick(119000,sample,119000,true,false);assert(!wrap.window);
}
