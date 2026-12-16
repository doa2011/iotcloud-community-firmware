#include "climate.h"
#include <assert.h>
#include <stdio.h>

int main() {
  // Global AIRM-style Magnus correction: 29.6C / 53% with 4.2C offset.
  float t,h;
  assert(daikin::compensateClimate(29.6f,53.0f,t,h,4.2f,1.40f));
  assert(fabsf(t-25.4f)<0.0001f);
  const double psRaw=daikin::magnusSaturationPressure(29.6f);
  const double psEnv=daikin::magnusSaturationPressure(25.4f);
  const float expected=float(fmin(100.0,fmax(0.0,53.0*fmin(1.40,psRaw/psEnv))));
  assert(fabsf(h-expected)<0.001f);
  // All valid raw operating points remain finite and physically bounded.
  for(int rawT=-40;rawT<=85;rawT++)for(int rawH=0;rawH<=100;rawH++){
    float ct,ch;assert(daikin::compensateClimate(rawT,rawH,ct,ch));
    assert(isfinite(ct)&&isfinite(ch)&&ch>=0&&ch<=100);
  }
  assert(!daikin::compensateClimate(30,40,t,h,16,1.4f));
  assert(!daikin::compensateClimate(30,40,t,h,4.2f,0.9f));
  assert(!daikin::compensateClimate(30,40,t,h,4.2f,NAN));
  assert(!daikin::compensateClimate(NAN,40,t,h));
  assert(!daikin::compensateClimate(25,INFINITY,t,h));
  assert(!daikin::compensateClimate(25,-1,t,h));
  assert(!daikin::compensateClimate(126,40,t,h));
  puts("global Magnus climate correction and invalid-input tests PASS");
}
