#pragma once
#include <ArduinoJson.h>
#include <stdint.h>
#include <string.h>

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
static inline bool screenAlbumPolicyFromJson(JsonVariantConst value,
                                             ScreenAlbumPolicy &out) {
  if (!value.is<JsonObjectConst>()) return false;
  JsonObjectConst o = value.as<JsonObjectConst>();
  if (o.size() != 7 || !o["priority"].is<const char *>() ||
      !o["brightness"].is<unsigned>() ||
      !o["external_minutes"].is<unsigned>() ||
      !o["battery_minutes"].is<unsigned>() ||
      !o["exit_single"].is<bool>() || !o["exit_double"].is<bool>() ||
      !o["exit_manual"].is<bool>())
    return false;
  const char *priority = o["priority"];
  if (strcmp(priority, "high") && strcmp(priority, "low")) return false;
  unsigned brightness = o["brightness"];
  unsigned external = o["external_minutes"];
  unsigned battery = o["battery_minutes"];
  if (brightness > 100 || external > 1440 || battery > 1440) return false;
  ScreenAlbumPolicy next = {
      !strcmp(priority, "high"),
      static_cast<uint8_t>(brightness),
      static_cast<uint8_t>((o["exit_single"].as<bool>() ? 1 : 0) |
                           (o["exit_double"].as<bool>() ? 2 : 0) |
                           (o["exit_manual"].as<bool>() ? 4 : 0)),
      static_cast<uint16_t>(external),
      static_cast<uint16_t>(battery)};
  if (!screenAlbumPolicyValid(next)) return false;
  out = next;
  return true;
}
static inline void screenAlbumPolicyToJson(JsonObject out,
                                           const ScreenAlbumPolicy &p) {
  out["priority"] = p.above_schedule ? "high" : "low";
  out["brightness"] = p.brightness;
  out["external_minutes"] = p.external_minutes;
  out["battery_minutes"] = p.battery_minutes;
  out["exit_single"] = (p.exit_mask & 1u) != 0;
  out["exit_double"] = (p.exit_mask & 2u) != 0;
  out["exit_manual"] = (p.exit_mask & 4u) != 0;
}
static inline bool screenAlbumPolicyEqual(const ScreenAlbumPolicy &a,
                                          const ScreenAlbumPolicy &b) {
  return a.above_schedule == b.above_schedule &&
         a.brightness == b.brightness && a.exit_mask == b.exit_mask &&
         a.external_minutes == b.external_minutes &&
         a.battery_minutes == b.battery_minutes;
}
