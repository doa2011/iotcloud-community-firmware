#pragma once
#include "g3_miot.h"

// Noncommercial local research compatibility profile. No copied credentials,
// device id or MAC. All runtime identity material comes from this device's
// normal registration exchange. Not an official Xiaomi certified product.
namespace g3miot {
constexpr uint16_t researchPid=0x9AB9;
inline Profile researchProfile(){
  static const Property props[]={
    {Field::Temperature,7,1001,Format::Float,-40,85,0.1f,true},
    {Field::Humidity,7,1002,Format::UInt8,0,100,1,true},
    {Field::CO2,8,1029,Format::UInt16,0,65535,1,true},
    {Field::Battery,4,1003,Format::UInt8,0,100,1,true}
  };
  return {props,sizeof(props)/sizeof(props[0])};
}
inline uint16_t researchObject(uint16_t siid,uint16_t piid){
  if(siid==7&&piid==1001)return 0x5c01;
  if(siid==7&&piid==1002)return 0x5c02;
  if(siid==8&&piid==1029)return 0x601d;
  if(siid==4&&piid==1003)return 0x100a;
  return 0;
}
}
