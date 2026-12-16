#include "g3_miot_research.h"
#include <cassert>
using namespace g3miot;
int main(){
  auto p=researchProfile();
  assert(validProfile(p)&&p.size==4);
  Snapshot sample{{14.4f,62.4f,530,21,339,94}};
  const uint16_t expected[]={0x5c01,0x5c02,0x601d,0x100a};
  const float values[]={14.4f,62,530,94};
  for(size_t i=0;i<p.size;++i){
    Value v{};
    assert(researchObject(p.properties[i].siid,p.properties[i].piid)==expected[i]);
    assert(convert(p.properties[i],sample,v)==Result::Ok);
    assert(fabsf(v.number-values[i])<0.001f);
  }
  sample.values[5]=NAN;
  Value out{};assert(convert(p.properties[3],sample,out)==Result::Unavailable);
  assert(!researchObject(0,0)&&!researchObject(1,1));
}
