#pragma once
#include <ArduinoJson.h>
#include <string.h>
#include "screen_album_policy.h"

static inline bool screenAlbumPolicyFromJson(JsonVariantConst value,
                                             ScreenAlbumPolicy &out) {
  if (!value.is<JsonObjectConst>()) return false;
  JsonObjectConst o = value.as<JsonObjectConst>();
  const bool extended = o.size() == 9;
  if ((o.size() != 7 && !extended) || !o["priority"].is<const char *>() ||
      !o["brightness"].is<unsigned>() ||
      !o["external_minutes"].is<unsigned>() ||
      !o["battery_minutes"].is<unsigned>() ||
      !o["exit_single"].is<bool>() || !o["exit_double"].is<bool>() ||
      !o["exit_manual"].is<bool>() ||
      (extended && (!o["transition"].is<const char *>() ||
                    !o["duration_ms"].is<unsigned>())))
    return false;
  const char *priority = o["priority"];
  if (strcmp(priority, "high") && strcmp(priority, "low")) return false;
  unsigned brightness = o["brightness"];
  unsigned external = o["external_minutes"];
  unsigned battery = o["battery_minutes"];
  if (brightness > 100 || external > 1440 || battery > 1440) return false;
  ScreenAlbumPolicy next = screenAlbumPolicyDefault();
  next.above_schedule = !strcmp(priority, "high");
  next.brightness = static_cast<uint8_t>(brightness);
  next.exit_mask = static_cast<uint8_t>((o["exit_single"].as<bool>() ? 1 : 0) |
      (o["exit_double"].as<bool>() ? 2 : 0) |
      (o["exit_manual"].as<bool>() ? 4 : 0));
  next.external_minutes = static_cast<uint16_t>(external);
  next.battery_minutes = static_cast<uint16_t>(battery);
  if(extended) {
    unsigned duration=o["duration_ms"].as<unsigned>();
    if(duration<100 || duration>1500)return false;
    next.transition = screenAlbumTransitionId(o["transition"].as<const char *>());
    next.transition_ms = static_cast<uint16_t>(duration);
  }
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
  out["transition"] = screenAlbumTransitionName(p.transition);
  out["duration_ms"] = p.transition_ms;
}
