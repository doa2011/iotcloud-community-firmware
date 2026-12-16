#pragma once
#include <math.h>

namespace daikin {
inline bool validClimateOffsets(float temperature,float humidity) {
  return isfinite(temperature)&&isfinite(humidity)&&temperature>=-20&&temperature<=20&&humidity>=-30&&humidity<=30;
}
// Recovered from this DUT's original firmware: 0x400e551c / 0x400e564c /
// 0x400e5794. Celsius and percent RH in/out; pressure in Pa, mixing ratio g/kg.
inline double saturationPressure(float celsius) {
  const float k=celsius+273.15f;
  float first=10.795740127563477f*(1.0f-273.1600036621094f/k)+0.7861400246620178f;
  const double ratio=double(k)/273.16;
  const double exponent=first-5.0279998779296875*log10(ratio)
    +0.00011504750000312924*(1.0-pow(10.0,-8.296899795532227*(ratio-1.0)))
    +0.0004287300107534975*(pow(10.0,4.76954984664917*(1.0-1.0/ratio))-1.0);
  return 100.0*pow(10.0,exponent);
}
inline double magnusSaturationPressure(float celsius) {
  return 0.61078 * exp(17.27 * double(celsius) / (double(celsius) + 237.3));
}
// One global correction point for every consumer: display, MQTT/HA and MIoT.
// humidityMultiplierMax caps the Magnus vapour-pressure ratio; it is not a
// fixed humidity multiplier.
inline bool compensateClimate(float rawT,float rawH,float &t,float &h,
                              float temperatureOffset=4.2f,float humidityMultiplierMax=1.40f) {
  if(!isfinite(temperatureOffset)||!isfinite(humidityMultiplierMax)||
     temperatureOffset<0.0f||temperatureOffset>15.0f||
     humidityMultiplierMax<1.0f||humidityMultiplierMax>2.0f||
     !isfinite(rawT)||!isfinite(rawH)||rawT< -40||rawT>85||rawH<0||rawH>100)
    return false;
  const float corrected=rawT-temperatureOffset;
  const double rawPsat=magnusSaturationPressure(rawT);
  const double correctedPsat=magnusSaturationPressure(corrected);
  if(!isfinite(rawPsat)||!isfinite(correctedPsat)||correctedPsat<=0.0)return false;
  double ratio=rawPsat/correctedPsat;
  if(!isfinite(ratio)||ratio<=0.0)return false;
  if(ratio>humidityMultiplierMax)ratio=humidityMultiplierMax;
  t=corrected;
  h=float(fmin(100.0,fmax(0.0,double(rawH)*ratio)));
  return isfinite(h);
}
}
