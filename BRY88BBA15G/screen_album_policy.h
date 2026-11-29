#pragma once
#include <stdint.h>

/* ESP32-persisted mirror of the MCU's dedicated album policy. Keep this
 * compact, trivially-copyable so full-config rollback can exchange it safely. */
struct ScreenAlbumPolicy {
  bool above_schedule;
  uint8_t brightness;
  uint8_t exit_mask;
  uint16_t external_minutes;
  uint16_t battery_minutes;
};

static inline ScreenAlbumPolicy screenAlbumPolicyDefault() {
  return {true, 30, 6, 0, 5};
}
static inline bool screenAlbumPolicyValid(const ScreenAlbumPolicy &p) {
  return p.brightness >= 1 && p.brightness <= 100 &&
         p.external_minutes <= 1440 && p.battery_minutes <= 1440 &&
         !(p.exit_mask & ~7u);
}
static inline bool screenAlbumPolicyEqual(const ScreenAlbumPolicy &a,
                                          const ScreenAlbumPolicy &b) {
  return a.above_schedule == b.above_schedule &&
         a.brightness == b.brightness && a.exit_mask == b.exit_mask &&
         a.external_minutes == b.external_minutes &&
         a.battery_minutes == b.battery_minutes;
}
