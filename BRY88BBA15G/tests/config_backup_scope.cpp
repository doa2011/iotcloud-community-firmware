#include "backup_json.h"

#include <cassert>
#include <cstring>

int main() {
  const char poolFixture[] = R"json({"wifi":{},"mqtt":{},"auth":{}})json";
  assert(backupJsonPoolCapacity(poolFixture, sizeof(poolFixture) - 1, 4096) > 0);
  DynamicJsonDocument current(2048);
  assert(!deserializeJson(current, R"json({
    "device":{"name":"Kitchen","language":"zh-CN"},
    "wifi":{"ssid":"old-network","password":"old-wifi-pass"},
    "mqtt":{"host":"old-broker","port":1883,"user":"old-user","password":"old-mqtt-pass","protocol":"tmcp"},
    "auth":{"password":"old-web-pass"},
    "screen":{"brightness":32,"page":4},
    "indicator":true
  })json"));

  DynamicJsonDocument source(1024);
  assert(!deserializeJson(source, R"json({
    "wifi":{"ssid":"restored-network","password":"restored-wifi"},
    "mqtt":{"host":"restored-broker","port":8883,"user":"restored-user","password":"restored-mqtt","protocol":"tmcp"},
    "auth":{"password":"restored-web-pass"}
  })json"));

  assert(backupJsonBasicConfigShape(source.as<JsonObjectConst>()));
  DynamicJsonDocument merged(2048);
  assert(backupJsonBasicConfigMerge(merged, current.as<JsonObjectConst>(),
                                    source.as<JsonObjectConst>()));
  assert(strcmp(merged["wifi"]["ssid"].as<const char*>(), "restored-network") == 0);
  assert(strcmp(merged["wifi"]["password"].as<const char*>(), "restored-wifi") == 0);
  assert(strcmp(merged["mqtt"]["host"].as<const char*>(), "restored-broker") == 0);
  assert(merged["mqtt"]["port"] == 8883);
  assert(strcmp(merged["auth"]["password"].as<const char*>(), "restored-web-pass") == 0);
  assert(strcmp(merged["device"]["name"].as<const char*>(), "Kitchen") == 0);
  assert(merged["screen"]["brightness"] == 32);
  assert(merged["screen"]["page"] == 4);
  assert(merged["indicator"] == true);

  DynamicJsonDocument missing(512);
  assert(!deserializeJson(missing, R"json({
    "wifi":{"ssid":"restored-network"},
    "mqtt":{"host":"restored-broker","port":1883},
    "auth":{"password":"restored-web-pass"},
    "device":{"name":"must-not-be-accepted"}
  })json"));
  assert(!backupJsonBasicConfigShape(missing.as<JsonObjectConst>()));

  DynamicJsonDocument wrongType(512);
  assert(!deserializeJson(wrongType, R"json({
    "wifi":{"ssid":"restored-network"},
    "mqtt":[],
    "auth":{"password":"restored-web-pass"}
  })json"));
  assert(!backupJsonBasicConfigShape(wrongType.as<JsonObjectConst>()));

  DynamicJsonDocument tooSmall(64);
  assert(!backupJsonBasicConfigMerge(tooSmall, current.as<JsonObjectConst>(),
                                     source.as<JsonObjectConst>()));
  return 0;
}
