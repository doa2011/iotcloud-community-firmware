#include "g3_miot_product.h"
#include <cassert>
#include <cmath>
using namespace g3miot;

int main(){
  const Property props[]={
    {Field::Temperature,101,11,Format::Float,-40,85,0.5f,true},
    {Field::Humidity,101,12,Format::UInt8,0,100,1,true},
    {Field::CO2,101,13,Format::UInt16,0,10000,1,false},
    {Field::PM25,101,14,Format::UInt16,0,1000,1,true},
    {Field::TVOC,101,15,Format::UInt16,0,65535,1,true},
    {Field::Battery,102,1,Format::UInt8,0,100,1,true},
  };
  Profile p{props,6};
  assert(validProfile(p));
  assert(!validProfile(productProfile())); // Public CI has no product identity.
  Property invalid[]={props[0],props[0]};
  assert(!validProfile({invalid,2}));
  invalid[1]=props[1];invalid[1].piid=11;
  assert(!validProfile({invalid,2}));
  invalid[0]=props[1];invalid[0].maximum=256;
  assert(!validProfile({invalid,1}));
  invalid[0]=props[0];invalid[0].step=0;
  assert(!validProfile({invalid,1}));
  Snapshot s{{23.26f,55.4f,827,19,42,80}};
  Value v{};
  Application app(p);
  assert(app.read(s,{true,false},101,11,v)==Result::Unauthorized);
  assert(app.read(s,{false,true},101,11,v)==Result::Unauthorized);
  assert(app.read(s,{true,true},101,11,v)==Result::Ok);
  assert(v.number==23.5f&&v.format==Format::Float);
  assert(app.read(s,{true,true},101,12,v)==Result::Ok&&v.number==55);
  assert(app.read(s,{true,true},101,13,v)==Result::Ok&&v.number==827);
  assert(app.read(s,{true,true},999,1,v)==Result::NotFound);
  s.values[1]=NAN;
  assert(app.read(s,{true,true},101,12,v)==Result::Unavailable);
  s.values[1]=101;
  assert(app.read(s,{true,true},101,12,v)==Result::Unavailable);
  s.values[2]=11000;
  assert(app.read(s,{true,true},101,13,v)==Result::Unavailable);
  // Only one valid notify property for deterministic retry/heartbeat tests.
  for(size_t i=1;i<count;++i)s.values[i]=NAN;
  size_t calls=0;
  auto fail=[&](uint16_t siid,uint16_t piid,Value val){
    ++calls;assert(siid==101&&piid==11&&val.number==23.5f);return false;
  };
  auto send=[&](uint16_t siid,uint16_t piid,Value val){
    ++calls;assert(siid==101&&piid==11&&val.number==23.5f);return true;
  };
  assert(!app.report(s,false,true,0,send));
  assert(!app.report(s,true,false,0,send));
  assert(calls==0);
  assert(!app.report(s,true,true,0,fail)&&calls==1);
  assert(!app.report(s,true,true,1999,send)&&calls==1);
  assert(app.report(s,true,true,2000,send)&&calls==2);
  assert(!app.report(s,true,true,61999,send)&&calls==2);
  assert(app.report(s,true,true,62000,send)&&calls==3);
  s.values[0]=NAN;
  assert(!app.report(s,true,true,64000,send)&&calls==3);
  s.values[0]=23.26f;
  assert(app.report(s,true,true,65000,send)&&calls==4);
  app.registrationLost();
  assert(!app.report(s,false,true,65001,send)&&calls==4);
  assert(app.report(s,true,true,65002,send)&&calls==5);
  // The scheduler works across the 32-bit millisecond wrap.
  app.registrationLost();
  assert(app.report(s,true,true,UINT32_MAX-1000,send));
  assert(!app.report(s,true,true,500,send));
  s.values[0]=NAN;
  assert(!app.report(s,true,true,1000,send));
}
