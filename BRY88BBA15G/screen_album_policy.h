#pragma once
#include <stdint.h>\n#include <string.h>

/* ESP32-persisted mirror of the MCU's dedicated album policy. Keep this
 * compact, trivially-copyable so full-config rollback can exchange it safely. */
enum {
  SCREEN_ALBUM_TRANSITION_NONE=0, SCREEN_ALBUM_TRANSITION_CROSSFADE=1,
  SCREEN_ALBUM_TRANSITION_SLIDE_LEFT=2, SCREEN_ALBUM_TRANSITION_SLIDE_UP=3,
  SCREEN_ALBUM_TRANSITION_WIPE_LEFT=4, SCREEN_ALBUM_TRANSITION_WIPE_DOWN=5,
  SCREEN_ALBUM_TRANSITION_BLINDS=6, SCREEN_ALBUM_TRANSITION_CHECKERBOARD=7,
  SCREEN_ALBUM_TRANSITION_CENTER_OUT=8, SCREEN_ALBUM_TRANSITION_EDGE_IN=9,
  SCREEN_ALBUM_TRANSITION_ZOOM_FADE=10, SCREEN_ALBUM_TRANSITION_RANDOM=11
};
struct ScreenAlbumPolicy {
  bool above_schedule;
  uint8_t brightness;
  uint8_t exit_mask;
  uint16_t external_minutes;
  uint16_t battery_minutes;
  uint8_t transition;
  uint16_t transition_ms;
};
static inline const char *screenAlbumTransitionName(uint8_t id) {
  static const char *const names[] = {"none","fade","slide_left","slide_up",
    "wipe_left","wipe_down","blinds","checkerboard","center_out","edge_in",
    "zoom_fade","random"};
  return id < sizeof(names)/sizeof(names[0]) ? names[id] : "fade";
}
static inline uint8_t screenAlbumTransitionId(const char *name) {
  if(!name)return 255;
  for(uint8_t i=0;i<=SCREEN_ALBUM_TRANSITION_RANDOM;i++)
    if(!strcmp(name,screenAlbumTransitionName(i)))return i;
  return 255;
}

static inline ScreenAlbumPolicy screenAlbumPolicyDefault() {
  return {true, 30, 6, 0, 5, SCREEN_ALBUM_TRANSITION_CROSSFADE, 300};
}
static inline bool screenAlbumPolicyValid(const ScreenAlbumPolicy &p) {
  return p.brightness >= 1 && p.brightness <= 100 &&
         p.external_minutes <= 1440 && p.battery_minutes <= 1440 &&
         !(p.exit_mask & ~7u) && p.transition <= SCREEN_ALBUM_TRANSITION_RANDOM &&\n         p.transition_ms >= 100 && p.transition_ms <= 1500;
}
static inline bool screenAlbumPolicyEqual(const ScreenAlbumPolicy &a,
                                          const ScreenAlbumPolicy &b) {
  return a.above_schedule == b.above_schedule &&
         a.brightness == b.brightness && a.exit_mask == b.exit_mask &&
         a.external_minutes == b.external_minutes &&
         a.battery_minutes == b.battery_minutes &&\n         a.transition == b.transition && a.transition_ms == b.transition_ms;
}
