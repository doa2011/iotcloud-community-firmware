#pragma once
#include "g3_miot.h"

// Noncommercial SS006 compatibility profile for G3's own measurements.
// PM2.5 is exported as an estimated single-pollutant index; TVOC is an
// isobutylene-equivalent estimate, not a measurement of chemical composition.
namespace g3miot {
constexpr uint16_t researchPid=0x6651;
constexpr float researchTvocMgPerPpb=0.0023f;
inline float researchAqi(float pm){
  if(!physical(Field::PM25,pm))return NAN;
  constexpr float mass[]={0,35,75,115,150,250,350,500};
  constexpr float index[]={0,50,100,150,200,300,400,500};
  if(pm>=500)return 500;
  for(unsigned i=1;i<8;++i)if(pm<=mass[i])
    return roundf(index[i-1]+(pm-mass[i-1])*(index[i]-index[i-1])/(mass[i]-mass[i-1]));
  return NAN;
}
inline float researchTvoc(float ppb){
  if(!physical(Field::TVOC,ppb))return NAN;
  return fminf(2.0f,roundf(ppb*researchTvocMgPerPpb*100.0f)/100.0f);
}
// Only the MIoT worker sees these mapped values. Original screen/HA/MQTT
// data and its units remain untouched.
inline Snapshot researchSnapshot(Snapshot raw){
  const size_t pm=static_cast<size_t>(Field::PM25),tvoc=static_cast<size_t>(Field::TVOC);
  raw.values[pm]=researchAqi(raw.values[pm]);
  raw.values[tvoc]=researchTvoc(raw.values[tvoc]);
  return raw;
}
inline Profile researchProfile(){
  static const Property props[]={
    {Field::Temperature,3,1001,Format::Float,-30,100,1,true},
    {Field::Humidity,3,1008,Format::Float,0,100,0.1f,true},
    {Field::PM25,3,1028,Format::UInt16,0,600,1,true},
    {Field::CO2,3,1029,Format::UInt16,0,8000,1,true},
    {Field::TVOC,3,1031,Format::Float,0,2,0.01f,true}
  };
  return {props,sizeof(props)/sizeof(props[0])};
}
inline uint16_t researchObject(uint16_t siid,uint16_t piid){
  if(siid!=3)return 0;
  switch(piid){
    case 1001:return 0x4c01;
    case 1008:return 0x4c08;
    case 1028:return 0x4c1c;
    case 1029:return 0x4c1d;
    case 1031:return 0x4c1f;
    default:return 0;
  }
}
// Upstream gas aggregation needs 180 * 400 ms plus 45 seconds of repeated
// same-slot advertising. Reserve a normal-data window before another burst.
class ResearchWheel {
  uint16_t remaining_=0;
  uint8_t next_=0,normal_=0;
  uint32_t finished_=0;
  float last_=NAN;
public:
  static constexpr unsigned gasSlot=4;
  static constexpr uint16_t gasFrames=293;
  void reset(){remaining_=0;next_=normal_=0;finished_=0;last_=NAN;}
  bool gasActive()const{return remaining_!=0;}
  uint32_t interval()const{return gasActive()?400:1500;}
  unsigned select(uint32_t now,bool gasValid,float value){
    if(!gasValid){remaining_=0;last_=NAN;normal_=0;}
    if(gasValid&&!remaining_&&normal_>=4&&
       (!isfinite(last_)||(uint32_t(now-finished_)>=60000&&
                          (value!=last_||uint32_t(now-finished_)>=600000)))){
      remaining_=gasFrames;normal_=0;
    }
    if(remaining_)return gasSlot;
    unsigned j=next_;next_=uint8_t((next_+1)%4);if(normal_<4)++normal_;return j;
  }
  void sent(uint32_t now,unsigned slot,float value){
    if(slot==gasSlot&&remaining_){
      if(!--remaining_){last_=value;finished_=now;normal_=0;}
    }
  }
};
}
