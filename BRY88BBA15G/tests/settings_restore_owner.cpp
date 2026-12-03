#include "screen_settings_restore.h"
#include <cassert>
#include <cstdio>

int main() {
  StaticJsonDocument<512> expected, actual;
  expected["display"]["luminance"] = 22;
  expected["display"]["data_type"] = 0;
  expected["display"]["power_screen_time"] = 2;
  expected["display"]["battery_screen_time"] = 1;
  expected["no_disturb"]["state"] = true;
  actual.set(expected);
  actual["display"]["luminance"] = 68;
  assert(!screenSettingsJsonMatches(expected.as<JsonVariantConst>(),
                                    actual.as<JsonVariantConst>()));
  actual["display"]["luminance"] = 22;
  assert(screenSettingsJsonMatches(expected.as<JsonVariantConst>(),
                                   actual.as<JsonVariantConst>()));
  actual["no_disturb"]["state"] = false;
  assert(!screenSettingsJsonMatches(expected.as<JsonVariantConst>(),
                                    actual.as<JsonVariantConst>()));

  actual["no_disturb"]["state"] = true;
  expected["weather_performance"]["interval_ms"] = 67;
  StaticJsonDocument<512> legacy;
  screenLegacySettingsCopy(legacy.to<JsonObject>(), expected.as<JsonObjectConst>());
  assert(!legacy.containsKey("weather_performance"));
  assert(screenLegacySettingsCount(expected.as<JsonObjectConst>()) == 2);
  assert(screenLegacySettingsMatch(expected.as<JsonObjectConst>(), actual.as<JsonObjectConst>()));
  actual["display"]["luminance"] = 99;
  assert(!screenLegacySettingsMatch(expected.as<JsonObjectConst>(), actual.as<JsonObjectConst>()));
  expected.clear();expected["weather_performance"]["interval_ms"] = 67;
  assert(screenLegacySettingsCount(expected.as<JsonObjectConst>()) == 0);

  ScreenSettingsRestoreState state;
  assert(screenSettingsRestoreReady(state, 101, 100));
  screenSettingsRestoreBegin(state, 101, 100, 90);
  assert(state.phase == SCREEN_SETTINGS_RESTORE_WAIT_ACK);
  assert(!screenSettingsRestoreReady(state, 101, 101));
  assert(screenSettingsRestoreAck(state, 101, 200, 0));
  assert(state.phase == SCREEN_SETTINGS_RESTORE_WAIT_READBACK);
  screenSettingsRestoreReadback(state, 101, 201, false);
  assert(state.phase == SCREEN_SETTINGS_RESTORE_IDLE);
  assert(state.last_code == -4 && state.retry_at == 2201);
  assert(!screenSettingsRestoreReady(state, 101, 2200));
  assert(screenSettingsRestoreReady(state, 101, 2201));

  screenSettingsRestoreBegin(state, 101, 2201, 200);
  assert(screenSettingsRestoreAck(state, 101, 2202, 0));
  screenSettingsRestoreReadback(state, 101, 2203, true);
  assert(state.phase == SCREEN_SETTINGS_RESTORE_CONFIRMED);
  assert(!screenSettingsRestoreReady(state, 101, 9999));

  screenSettingsRestoreReset(state, 202);
  assert(screenSettingsRestoreReady(state, 202, 0));
  screenSettingsRestoreBegin(state, 202, 0, 0);
  assert(!screenSettingsRestoreAck(state, 202, 1, 7));
  assert(state.phase == SCREEN_SETTINGS_RESTORE_IDLE);
  assert(state.last_code == 7 && state.retry_at == 2001);
  assert(!screenSettingsRestoreReady(state, 202, 2000));
  assert(screenSettingsRestoreReady(state, 202, 2001));

  screenSettingsRestoreBegin(state, 202, 2001, 0);
  assert(!screenSettingsRestoreAck(state, 202, 2002, -2));
  screenSettingsRestoreBegin(state, 202, 4002, 0);
  assert(!screenSettingsRestoreAck(state, 202, 4003, -2));
  assert(state.phase == SCREEN_SETTINGS_RESTORE_FAILED);
  assert(state.retry_at == 34003);
  assert(!screenSettingsRestoreReady(state, 202, 34002));
  assert(screenSettingsRestoreReady(state, 202, 34003));
  assert(state.attempts == 0);

  screenSettingsRestoreBegin(state, 0xFFFFFFFFu, 0xFFFFFF00u, 0);
  assert(screenSettingsRestoreAck(state, 0xFFFFFFFFu, 0xFFFFFF10u, 0));
  screenSettingsRestoreReadback(state, 0xFFFFFFFFu, 0xFFFFFF20u, false);
  assert(state.phase == SCREEN_SETTINGS_RESTORE_IDLE);
  assert(screenSettingsRestoreReady(state, 0xFFFFFFFFu, 0x000006F0u));

  // Missing ACK must leave WAIT_ACK at its deadline and permit bounded retry.
  ScreenSettingsRestoreState timeoutState;
  screenSettingsRestoreReset(timeoutState, 303);
  screenSettingsRestoreBegin(timeoutState, 303, 1000, 900);
  assert(!screenSettingsRestoreAckTimeout(timeoutState, 303, 10999));
  assert(timeoutState.phase == SCREEN_SETTINGS_RESTORE_WAIT_ACK);
  assert(screenSettingsRestoreAckTimeout(timeoutState, 303, 11000));
  assert(timeoutState.phase == SCREEN_SETTINGS_RESTORE_IDLE);
  assert(timeoutState.last_code == -2 && timeoutState.retry_at == 13000);
  assert(screenSettingsRestoreReady(timeoutState, 303, 13000));
  screenSettingsRestoreBegin(timeoutState, 303, 13000, 12000);
  assert(screenSettingsRestoreAckTimeout(timeoutState, 303, 23000));
  screenSettingsRestoreBegin(timeoutState, 303, 25000, 24000);
  assert(screenSettingsRestoreAckTimeout(timeoutState, 303, 35000));
  assert(timeoutState.phase == SCREEN_SETTINGS_RESTORE_FAILED);
  assert(timeoutState.retry_at == 65000);

  std::puts("Settings restore owner: ACK, retry, readback, mismatch, "
            "session reset and millis wrap passed");
}
