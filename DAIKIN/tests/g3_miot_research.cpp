#include "g3_miot_research.h"
#include <cassert>
using namespace g3miot;
int main(){
  auto p=researchProfile();
  assert(researchPid==0x6651&&validProfile(p)&&p.size==5);
  Snapshot sample{{14.4f,62.4f,530,21,339,94}};
  const Snapshot mapped=researchSnapshot(sample);
  const uint16_t expected[]={0x4c01,0x4c08,0x4c1c,0x4c1d,0x4c1f};
  const float values[]={14,62.4f,30,530,0.78f};
  for(size_t i=0;i<p.size;++i){
    Value v{};
    assert(researchObject(p.properties[i].siid,p.properties[i].piid)==expected[i]);
    assert(convert(p.properties[i],mapped,v)==Result::Ok);
    assert(fabsf(v.number-values[i])<0.001f);
  }
  assert(sample.values[3]==21&&sample.values[4]==339); // raw source preserved
  assert(!researchObject(3,1030)&&!researchObject(4,1003)); // absent HCHO/private battery
  const float pm[]={0,35,75,115,150,250,350,500,600,55,12.5f};
  const float aqi[]={0,50,100,150,200,300,400,500,500,75,18};
  for(unsigned i=0;i<sizeof(pm)/sizeof(pm[0]);++i)assert(researchAqi(pm[i])==aqi[i]);
  assert(isnan(researchAqi(-1))&&isnan(researchAqi(NAN)));
  assert(researchTvoc(0)==0&&researchTvoc(2000)==2&&isnan(researchTvoc(NAN)));
  sample.values[4]=NAN;
  Value v{};assert(convert(p.properties[4],researchSnapshot(sample),v)==Result::Unavailable);
  ResearchWheel wheel;uint32_t now=0;
  for(unsigned i=0;i<4;++i){
    unsigned slot=wheel.select(now,true,0.78f);assert(slot==i);
    assert(wheel.interval()==1500);wheel.sent(now,slot,0);now+=1500;
  }
  for(unsigned i=0;i<ResearchWheel::gasFrames;++i){
    unsigned slot=wheel.select(now,true,0.78f);assert(slot==4&&wheel.interval()==400);
    wheel.sent(now,slot,0.78f);now+=400;
  }
  assert(!wheel.gasActive());
  const auto finish=now-400;
  for(unsigned i=0;i<4;++i){
    auto slot=wheel.select(now,true,0.79f);assert(slot<4);wheel.sent(now,slot,0);now+=1500;
  }
  assert(wheel.select(finish+59999,true,0.79f)<4);
  assert(wheel.select(finish+60000,true,0.79f)==4);
  assert(wheel.select(finish+60400,false,NAN)<4&&!wheel.gasActive());
  // No valid normal channels: still advance to the gas channel after a scan.
  wheel.reset();
  for(unsigned i=0;i<4;++i)assert(wheel.select(i,true,0.5f)<4);
  assert(wheel.select(4,true,0.5f)==4);
}
