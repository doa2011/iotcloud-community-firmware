#pragma once
#include <stdint.h>
#include <math.h>

// Read-only, project-specific GATT sample, version 1, little-endian.
// Bytes: version, validity bitmap, temp centidegrees (signed), RH centipercent,
// CO2 ppm, battery percent. Invalid fields are zero and must be ignored.
namespace g3ble {
struct Sample { uint8_t bytes[9]; };
inline void le16(uint8_t *p, uint16_t n) { p[0]=n&255; p[1]=n>>8; }
inline Sample encode(float temp, float rh, float co2, float battery) {
  Sample s={{1,0,0,0,0,0,0,0,0}};
  if (isfinite(temp)&&temp>=-40&&temp<=85) {
    s.bytes[1]|=1; le16(s.bytes+2,static_cast<uint16_t>(static_cast<int16_t>(lroundf(temp*100))));
  }
  if (isfinite(rh)&&rh>=0&&rh<=100) {
    s.bytes[1]|=2; le16(s.bytes+4,static_cast<uint16_t>(lroundf(rh*100)));
  }
  if (isfinite(co2)&&co2>=0&&co2<=65535) {
    s.bytes[1]|=4; le16(s.bytes+6,static_cast<uint16_t>(lroundf(co2)));
  }
  if (isfinite(battery)&&battery>=0&&battery<=100) {
    s.bytes[1]|=8; s.bytes[8]=static_cast<uint8_t>(lroundf(battery));
  }
  return s;
}
}
