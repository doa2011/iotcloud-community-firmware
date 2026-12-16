#include "../../common/i18n.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include "wire_mp.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include "../../common/device_hostname.h"
#ifdef IOTCLOUD_BRY88_SCREEN
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#endif
#include <Wire.h>
#include <Preferences.h>
#include <nvs.h>
#include <memory>
#include <atomic>
#include <freertos/semphr.h>
#include "http_read_snapshot.h"
extern "C" {
#include "../../common/local_auth.h"
#include "../../common/typed_wire.h"
#include "../../common/lan_wire.h"
#include "../../common/lan_wire_v4.h"
}
#include <ESPmDNS.h>
#include <esp_http_server.h>
#include <esp_ota_ops.h>
#include <esp_app_format.h>
#include <esp_pm.h>
#include <esp_wifi.h>
#include <driver/uart.h>
#include <mqtt_client.h>
#include <mbedtls/base64.h>
#ifdef IOTCLOUD_HUB
#include <esp_heap_caps.h>
#include <mbedtls/pkcs5.h>
#include "hub_service.h"
#include "hub_native_publish.h"
#include "hub_device_bus.h"
#include "hub_lan_discovery.h"
#include "hub_lan_client.h"
#include "hub_lan_queue.h"
#include "hub_lan_result.h"
#include "hub_http_command.h"
#include <mdns.h>
#include "hub_relay.h"
#include "hub_home.h"
#include "hub_home_storage.h"
#include <HomeSpan.h>
#include <HAP.h>
#include "hub_web.h"
#endif
#include "frames.h"
#include "cm1106.h"
#include "climate.h"
#include "indicator_json.h"
extern "C" {
#include "../../common/ota/signed_ota.h"
}
#include "web.h"

// BRY88AX151K family, tested BRY88AB151K board wiring; see README.
static TwoWire pmBus(0), thBus(1);
static HardwareSerial co2Uart(2), hchoUart(1);
enum Sensor { PM25, CO2, TEMPERATURE, HUMIDITY, TVOC, HCHO, PM10, SENSOR_COUNT };
static daikin::Sample readings[SENSOR_COUNT];
static uint32_t sensorBoot=0,sensorSequence=0;
static const char *keys[]={"pm25","co2","temperature","humidity","tvoc","formaldehyde","pm10"};
static const char *units[]={"µg/m³","ppm","°C","%","ppb","mg/m³","µg/m³"};
static Preferences prefs;
static httpd_handle_t web;
static esp_mqtt_client_handle_t mqtt=nullptr;
static volatile bool mqttConnected=false;
static volatile bool mqttCommandReady=false;
static volatile int mqttLastEvent=MQTT_EVENT_ANY,mqttErrorType=0,mqttSocketError=0;
static bool hchoPresent=false, indicator=false;
static bool sensorPresent(unsigned i){return i==HCHO?hchoPresent:i!=PM10||readings[PM10].received;}
static int commandSubId=-1;
static bool sgpReady=false;
static uint32_t sgpSince=0, nextSample=0, nextSgp=0, nextPublish=0, connectAt=0;
static volatile uint32_t rebootAt=0;
static String deviceId, apName, mqttRoot, deviceHostname;
static portMUX_TYPE mqttMux=portMUX_INITIALIZER_UNLOCKED;
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
// Allocate only while an MQTT client is configured; HA may use local HTTP.
static char *mqttPending=nullptr;
#else
static char mqttPending[4097];
#endif
static volatile bool mqttQueued=false;
static bool mqttReceiving=false;
static size_t mqttReceived=0;
#ifdef IOTCLOUD_HUB
static constexpr size_t configCapacity=16384;
#else
static constexpr size_t configCapacity=6144;
#endif
static DynamicJsonDocument config(configCapacity);
static bool configRecovery=false;
#ifdef IOTCLOUD_HUB
static iotcloud::HubService hubService(config);
static iotcloud::HubDeviceBus hubDeviceBus;
static iotcloud::HubRelay hubRelay(config,hubService,hubDeviceBus);
static iotcloud::HubHome hubHome(hubDeviceBus);
static bool homeReset();
static bool homeFactoryReset();
static void homeStatus(JsonObject);
static void homeChanged();
static void homeQuiesce();
static void homeInit();
static void pollHome(uint32_t);
static bool hubReady();
static void pollLocalControls(uint32_t);
static bool hubAllocationReady(size_t);
static bool hubAllocationReady(size_t,size_t);
static size_t hubByteHeap();
static size_t hubByteBlock();
static bool hubLanSend(const std::string &,const std::string &,bool);
static void pollHubLan(uint32_t);
static void hubLanReset();
static void hubLanStatus(JsonObject);
static void hubApiExecute();
static void hubLocalPublish(const String &,const String &,bool);
static bool hubCapture(esp_mqtt_event_handle_t,unsigned);
static void hubSubscribe();
static void hubConfigureUpstream();
static void hubUpstreamChanged();
static void hubRestoreChanged();
static bool hubRestartPending();
#endif
static daikin::LightSettings lightSettings=daikin::defaultLightSettings();
static bool customLightSettings=false;
static String lastRequest[8], lastBody[8], lastResponse[8];
static unsigned requestSlot=0;
static daikin::CM1106 co2Module;
static uint8_t hchoFrame[9];
static size_t hchoUsed=0;
static bool hchoWaiting=false;
static uint32_t hchoSent=0;
static bool mqttRestart=false, wifiRestart=false;
#include "build_info.h"
#include "firmware_identity.h"
static const char *version=DAIKIN_VERSION;
#ifdef IOTCLOUD_BRY88_SCREEN
static constexpr const char *hardwareModel="BRY88BBA15G";
static constexpr unsigned otaModel=6;
#else
static constexpr const char *hardwareModel="BRY88AX151K";
static constexpr unsigned otaModel=4;
#endif
extern "C" {
extern const daikin::FirmwareIdentity daikin_target __attribute__((section(".rodata_custom_desc"),used)) = {
  DAIKIN_TARGET,"PHICOMM-DAIKIN-1:" DAIKIN_VARIANT
};
}
static char webPassword[33]={};
static portMUX_TYPE authMux=portMUX_INITIALIZER_UNLOCKED;
static void updatePassword(){
  const char *pass=config["auth"]["password"]|"";
  portENTER_CRITICAL(&authMux);strlcpy(webPassword,pass,sizeof(webPassword));portEXIT_CRITICAL(&authMux);
}
static const char *pmModel="detecting";

static ph_auth_state localAuth;
static ph_auth_store loadedAuthStore;
static SemaphoreHandle_t localAuthMutex;
static bool localAuthReady=false;
static void requestBusinessStatusRefresh();
static void invalidateBusinessStatusCache();
static bool pollBusinessStatusCache(uint32_t);
static bool lanBusinessPacket(const ph_value *,const char *,uint16_t);
static void pollLanBusiness();
static void advertiseLanBusiness();
#ifdef IOTCLOUD_HUB
static bool hubLanPacket(const ph_value *,const char *,uint16_t);
static void initHubLan();
#endif
static bool saveConfig(DynamicJsonDocument &);
static bool saveConfigTransaction(DynamicJsonDocument &,bool);
#include "auth_storage.inc"
static String loadLegacyConfigText(){
  const char *key="config";
#ifdef IOTCLOUD_HUB
  // Never reuse the legacy string key for a blob: IDF may retain both types.
  // A present hub key is authoritative, including invalid data (fail closed).
  if(prefs.isKey("config_hub"))key="config_hub";
#endif
  auto type=prefs.getType(key);
  if(type==PT_BLOB){
    const size_t n=prefs.getBytesLength(key);
    if(n&&n<=6144){std::unique_ptr<char[]> data(new(std::nothrow) char[n+1]);if(data&&prefs.getBytes(key,data.get(),n)==n){data[n]=0;return String(data.get(),n);}}
    return "invalid";
  }
#ifdef IOTCLOUD_HUB
  if(!strcmp(key,"config_hub"))return "invalid";
#endif
  if(prefs.isKey(key)&&type!=PT_STR)return "invalid";
  return prefs.getString(key,"{}");
}
static bool due(uint32_t now,uint32_t at){return int32_t(now-at)>=0;}
static bool saveConfigTransaction(DynamicJsonDocument &candidate,bool forceRevoke){
  if(!localAuthReady){bool saved=persistAuthConfig(candidate,ph_auth_store_empty_value());if(saved)invalidateBusinessStatusCache();return saved;}
  struct Transaction {DynamicJsonDocument *candidate;} transaction{&candidate};
  char password[33];strlcpy(password,candidate["auth"]["password"]|"",sizeof(password));
  bool saved=ph_auth_credential_commit(&localAuth,password,forceRevoke,
    [](void *opaque,const ph_auth_store *store){return persistAuthConfig(*static_cast<Transaction*>(opaque)->candidate,store);},&transaction);
  memset(password,0,sizeof(password));if(saved)invalidateBusinessStatusCache();return saved;
}
static bool saveConfig(DynamicJsonDocument &candidate){return saveConfigTransaction(candidate,false);}
#ifndef IOTCLOUD_BRY88_SCREEN
static bool resetSensorCalibration();
#endif
static bool resetConfiguration(){
#ifndef IOTCLOUD_BRY88_SCREEN
  if(!resetSensorCalibration())return false;
#endif
  DynamicJsonDocument empty(128);empty.to<JsonObject>();
  bool recovery=configRecovery;configRecovery=false;bool saved=saveConfigTransaction(empty,true);if(!saved)configRecovery=recovery||configRecovery;
  return saved;
}
static void startAccessPoint(){
  const IPAddress address(192,168,0,1),netmask(255,255,255,0);
  WiFi.softAPConfig(address,address,netmask);
  WiFi.softAP(apName.c_str());
}
static void startWifi(){
  WiFi.setHostname(deviceHostname.c_str());
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(WIFI_PS_MIN_MODEM);
  // Recovery AP remains available when the saved station is unreachable.
  startAccessPoint();
  const char *ssid=config["wifi"]["ssid"]|"";
  if(*ssid)WiFi.begin(ssid,config["wifi"]["password"]|"");
  connectAt=millis();
}
#ifdef IOTCLOUD_BRY88_SCREEN
static bool g3OnlineBusy=false;
static std::atomic<bool> screenJpegBusy{false}, screenMediaOtaPreparing{false};
#ifdef PHICOMM_G3_BLE_LAB
#include "ble_lab/g3_ble_lab.h"
#include "../include/g3_memory_policy.h"
#include "../include/g3_miot_product.h"
static g3memory::Policy g3MemoryPolicy;
static g3memory::Reason g3AdmissionReason=g3memory::Reason::Disabled;
static g3memory::Reason g3LastReclaimReason=g3memory::Reason::Disabled;
static bool g3ReclaimRecorded=false,g3HasReclaim=false;
static size_t g3LastReclaimHeap=0,g3LastReclaimBlock=0;
static size_t g3AdmissionHeap=0,g3AdmissionBlock=0;
static g3memory::Limits g3SampledLimits=g3memory::labLimits;
static bool g3CommandMemoryWaiting=false;
#ifdef PHICOMM_G3_MIOT_RESEARCH
static bool g3CommandMemoryReclaim=false;
#endif
static g3memory::Limits g3AdmissionLimits(){
#ifdef PHICOMM_G3_MIOT_RESEARCH
  // The upstream reference runs crypto on the owner, not on NimBLE's host.
  // Keep more total RAM than the plain GATT lab without requiring a single
  // 32 KiB block (the allocations are independently bounded).
  return g3memory::researchLimits;
#else
  return g3sdk::selected()?g3memory::sdkLimits:g3memory::labLimits;
#endif
}
#endif
#include "../../BRY88BBA15G/runtime.inc"
#include "../../BRY88BBA15G/screen_services.inc"
#ifdef PHICOMM_G3_BLE_LAB
// Called only by the existing G3 command/UART owner, not by a radio callback.
// The AIRM correction is applied only to the Mi Home export. The stock screen,
// MQTT and HA sensor values remain untouched. Offsets are configurable and
// persisted in the existing application config so the board can be calibrated
// without reflashing.
static g3miot::Snapshot g3MiotSnapshot(uint32_t now){
  const auto fresh=[now](Sensor i){return readings[i].valid(now)?readings[i].value:NAN;};
  // Temperature and humidity are already globally compensated at acquisition.
  const float temperature=fresh(TEMPERATURE),humidity=fresh(HUMIDITY);
  JsonVariantConst batteryStatus=screenSnapshot["status"];
  float battery=NAN;
  if(uint32_t(now-screenSnapshotAt)<20000 &&
     batteryStatus["battery_status"].as<unsigned>()==0x51 &&
     batteryStatus["battery"].is<unsigned>() &&
     batteryStatus["battery"].as<unsigned>()<=100)
    battery=batteryStatus["battery"].as<float>();
  return {{temperature,humidity,fresh(CO2),fresh(PM25),fresh(TVOC),battery}};
}
static void g3MiotDiagnostics(JsonObject data){
  const auto p=g3miot::productProfile();
  const auto sample=g3MiotSnapshot(millis());
#ifdef PHICOMM_G3_MIOT_RESEARCH
  const auto mappedSample=g3miot::researchSnapshot(sample);
  data["tvoc_mg_per_ppb"]=g3miot::researchTvocMgPerPpb;
  data["tvoc_mapping"]="estimated_isobutylene_equivalent";
  data["aqi_mapping"]="instant_pm25_index";
#else
  const auto &mappedSample=sample;
#endif
  const bool configured=g3miot::validProfile(p);
  const auto sdk=g3sdk::status();
#ifdef PHICOMM_G3_MIOT_RESEARCH
  data["backend"]="community_research";
#else
  data["backend"]=g3sdk::available()?"authorized_sdk":"sdk_missing";
#endif
  data["profile_configured"]=configured;
  data["registered"]=sdk.registered;
  data["registration_known"]=sdk.known;
  data["pairing_supported"]=g3sdk::available();
  data["pairing_window"]=sdk.window;
  data["reports_accepted"]=sdk.reports;
  data["sdk_error"]=sdk.error;
  JsonObject climate=data.createNestedObject("climate_compensation");
  climate["method"]="magnus_tetens_absolute_humidity";
  climate["temperature_offset"]=config["climate"]["temperature_offset"]|4.2f;
  climate["humidity_multiplier_max"]=config["climate"]["humidity_multiplier_max"]|1.40f;
  if(readings[TEMPERATURE].valid(millis()))climate["raw_temperature"]=readings[TEMPERATURE].value;
  if(readings[HUMIDITY].valid(millis()))climate["raw_humidity"]=readings[HUMIDITY].value;
  if(isfinite(sample.values[static_cast<size_t>(g3miot::Field::Temperature)]))
    climate["mi_home_temperature"]=sample.values[static_cast<size_t>(g3miot::Field::Temperature)];
  if(isfinite(sample.values[static_cast<size_t>(g3miot::Field::Humidity)]))
    climate["mi_home_humidity"]=sample.values[static_cast<size_t>(g3miot::Field::Humidity)];
  JsonArray fields=data.createNestedArray("properties");
  for(size_t i=0;i<g3miot::count;++i){
    const auto field=static_cast<g3miot::Field>(i);
    JsonObject row=fields.createNestedObject();
    row["name"]=g3miot::name(field);row["unit"]=g3miot::unit(field);
    const bool valid=g3miot::physical(field,sample.values[i]);
    row["valid"]=valid;
    if(valid)row["value"]=sample.values[i];else row["value"]=nullptr;
    if(configured)for(size_t j=0;j<p.size;++j){
      const auto &prop=p.properties[j];
      if(prop.field!=field)continue;
      row["siid"]=prop.siid;row["piid"]=prop.piid;
      row["notify"]=prop.notify;
      g3miot::Value value{};
      #ifdef PHICOMM_G3_MIOT_RESEARCH
       if(field==g3miot::Field::PM25)row["mapped_unit"]="AQI estimate";
       if(field==g3miot::Field::TVOC)row["mapped_unit"]="mg/m3 estimate";
#endif
       if(g3miot::convert(prop,mappedSample,value)==g3miot::Result::Ok)
        row["mapped_value"]=value.number;
      else row["mapped_value"]=nullptr;
    }
  }
}
#endif

#else
#include "sensors.inc"
#endif
#include "indicators.inc"
#include "lan_pairing.inc"
#include "sessions.inc"
#ifdef IOTCLOUD_BRY88_SCREEN
static const char *g3OnlineCommand(const String &,JsonObjectConst,JsonObject);
static void g3OnlinePoll();
#endif
#ifdef PHICOMM_G3_MIOT_RESEARCH
static bool g3SmallAlbumControl(const ph_value &action,size_t n){
  return n<=512&&(phv_equal_text(&action,"screen.album.mode.start")||
       phv_equal_text(&action,"screen.album.mode.stop")||phv_equal_text(&action,"screen.album.mode.wake")||
       phv_equal_text(&action,"screen.album.mode.frame")||phv_equal_text(&action,"screen.album.set")||
       phv_equal_text(&action,"screen.album.clear"));
}
#endif
#include "commands.inc"
#include "http.inc"
#ifdef IOTCLOUD_BRY88_SCREEN
#include "../../BRY88BBA15G/screen_http.inc"
#include "../../BRY88BBA15G/online_ota.inc"
#endif
#include "lan_business.inc"
#include "mqtt.inc"
#ifdef IOTCLOUD_HUB
#include "hub_lan.inc"
#include "hub.inc"
#include "home.inc"
#endif
// Called by loop and by bounded HAP waits; never re-enters homeSpan.poll().
static void pollLocalControls(uint32_t now){
  // GPIO34 reset key: hold >=5 s to reopen provisioning, retaining device settings.
  #ifndef IOTCLOUD_BRY88_SCREEN
  static uint32_t pressedAt=0;static bool pressed=false,handled=false;
  if(digitalRead(34)==LOW){
    if(!pressed){pressed=true;handled=false;pressedAt=now;}
    else if(!handled&&!otaActive&&uint32_t(now-pressedAt)>=5000){handled=true;startWifi();}
  }else{pressed=false;handled=false;}
  #endif
  pollIndicators(now);
  if(!otaActive)pollSensors(now);
  pollBusinessStatusCache(now);
}
void setup(){
  Serial.begin(115200);
#ifdef PHICOMM_G3_BLE_LAB
  g3BleLabReleaseClassicMemory();
#endif
  businessReadSnapshot.begin();
  if(!prefs.begin(
#ifdef IOTCLOUD_BRY88_SCREEN
    "bry88-screen",
#else
    "daikin",
#endif
    false)){Serial.println("NVS unavailable");while(true)delay(1000);}
  {
    String text=loadAuthConfigText();
    if(deserializeJson(config,text.c_str(),text.length())||!config.is<JsonObject>()||!validConfig(config.as<JsonObjectConst>())){
      configRecovery=true;config.clear();config.to<JsonObject>();Serial.println("Configuration recovery required");
    }
  }
  config.shrinkToFit();
  updatePassword();initLocalAuth();indicator=config["indicator"]|false;
  customLightSettings=daikin::readLightSettings(config["indicator_rules"],lightSettings);
  WiFi.mode(WIFI_AP_STA);deviceId=WiFi.macAddress();deviceId.replace(":","");deviceId.toLowerCase();
  String hostnameModel=hardwareModel;hostnameModel.toLowerCase();
  char hostname[64];
  if(!ph_device_hostname(hostname,sizeof(hostname),hostnameModel.c_str(),deviceId.c_str())){Serial.println("Invalid factory MAC");while(true)delay(1000);}
  deviceHostname=hostname;
  apName=String(hardwareModel)+"-AP-"+deviceId.substring(6);apName.toUpperCase();
  #ifdef IOTCLOUD_BRY88_SCREEN
  screenInit();
  #endif
  startWifi();
  #ifndef IOTCLOUD_BRY88_SCREEN
  pmBus.begin(23,22,100000);thBus.begin(19,21,100000);pmBus.setTimeOut(50);thBus.setTimeOut(50);
  co2Uart.begin(9600,SERIAL_8N1,16,17);hchoUart.begin(9600,SERIAL_8N1,5,18);
  for(int p:{4,25,32,33}){pinMode(p,OUTPUT);digitalWrite(p,LOW);}
  pinMode(34,INPUT); // External pull resistor is required on input-only GPIO34.
  const uint8_t hdcConfig[]={2,0x10,0};writeI2c(thBus,0x40,hdcConfig,3);
  const uint8_t hchoMode[]={0xff,1,0x78,0x41,0,0,0,0,0x46};hchoUart.write(hchoMode,9);
  #endif
  httpd_config_t server=HTTPD_DEFAULT_CONFIG();server.stack_size=10240;server.recv_wait_timeout=10;server.max_uri_handlers=48;
  // Separate browser pages retain idle keep-alive sockets. Reclaim the oldest
  // idle connection when the fixed connection table fills.
  server.lru_purge_enable=true;
#ifdef IOTCLOUD_HUB
  server.uri_match_fn=httpd_uri_match_wildcard;
#endif
  if(httpd_start(&web,&server)==ESP_OK){
    httpd_uri_t root={};root.uri="/";root.method=HTTP_GET;root.handler=rootHandler;httpd_register_uri_handler(web,&root);
    httpd_uri_t info={};info.uri="/api/v1/info";info.method=HTTP_GET;info.handler=infoHandler;httpd_register_uri_handler(web,&info);
    for(auto path:{"/api/v1/auth/login","/api/v1/auth/logout"}){httpd_uri_t auth={};auth.uri=path;auth.method=HTTP_POST;auth.handler=strstr(path,"logout")?logoutHandler:loginHandler;httpd_register_uri_handler(web,&auth);}
    httpd_uri_t status={};status.uri="/api/v1/status";status.method=HTTP_GET;status.handler=statusHandler;httpd_register_uri_handler(web,&status);
    for(auto path:{"/api/v1/auth/login","/api/v1/auth/logout","/api/v1/info","/api/v1/status","/api/v1/command","/api/v1/ota/upload","/api/v1/ota/upload-unsigned","/api/v1/config/backup","/api/v1/config/restore"}){httpd_uri_t options={};options.uri=path;options.method=HTTP_OPTIONS;options.handler=optionsHandler;httpd_register_uri_handler(web,&options);}
    for(auto path:{"/api/v1/config/backup","/api/v1/config/restore"}){httpd_uri_t backup={};backup.uri=path;backup.method=strstr(path,"restore")?HTTP_POST:HTTP_GET;backup.handler=backupHandler;httpd_register_uri_handler(web,&backup);}
#ifdef IOTCLOUD_BRY88_SCREEN
    httpd_uri_t screenUpload={};screenUpload.uri="/api/v1/screen/ota/upload";screenUpload.method=HTTP_POST;screenUpload.handler=screenUploadHandler;httpd_register_uri_handler(web,&screenUpload);
    screenUpload.method=HTTP_OPTIONS;screenUpload.handler=optionsHandler;httpd_register_uri_handler(web,&screenUpload);
    httpd_uri_t jpeg={};jpeg.uri="/api/v1/screen/media/jpeg";jpeg.method=HTTP_POST;jpeg.handler=screenJpegHandler;httpd_register_uri_handler(web,&jpeg);
    jpeg.uri="/api/v1/screen/media/jpeg/batch";httpd_register_uri_handler(web,&jpeg);
#endif
    httpd_uri_t cmd={};cmd.uri="/api/v1/command";cmd.method=HTTP_POST;cmd.handler=commandHandler;httpd_register_uri_handler(web,&cmd);
    for(auto path:{"/api/v1/ota/upload","/api/v1/ota/upload-unsigned"}){httpd_uri_t ota={};ota.uri=path;ota.method=HTTP_POST;ota.handler=uploadHandler;httpd_register_uri_handler(web,&ota);}
#if !defined(IOTCLOUD_HUB) && !defined(IOTCLOUD_BRY88_SCREEN)
    httpd_uri_t convert={};convert.uri="/api/v1/ota/convert";convert.method=HTTP_POST;convert.handler=convertHandler;httpd_register_uri_handler(web,&convert);
    convert.method=HTTP_OPTIONS;convert.handler=optionsHandler;httpd_register_uri_handler(web,&convert);
#endif
  }
#ifdef IOTCLOUD_HUB
  sensorBoot=esp_random()|1;
  registerHubHttp();hubInit();initHubLan();homeInit();
#endif
  // Confirm local startup once the command server is available.
  if(web)esp_ota_mark_app_valid_cancel_rollback();
  if(!sensorBoot)sensorBoot=esp_random()|1;sensorUdp.begin(11288);
  startMqtt();Serial.printf("iotcloud %s %s %s\n",hardwareModel,version,deviceId.c_str());
#ifdef IOTCLOUD_BRY88_SCREEN
  // Keep console baud independent of APB when DFS selects the 10 MHz crystal.
  Serial.flush();
  uart_config_t console = {};
  console.baud_rate=115200;console.data_bits=UART_DATA_8_BITS;
  console.parity=UART_PARITY_DISABLE;console.stop_bits=UART_STOP_BITS_1;
  console.flow_ctrl=UART_HW_FLOWCTRL_DISABLE;console.source_clk=UART_SCLK_REF_TICK;
  ESP_ERROR_CHECK(uart_param_config(UART_NUM_0,&console));
  const esp_pm_config_esp32_t power = {80,10,true};
  ESP_ERROR_CHECK(esp_pm_configure(&power));
#endif
}
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
static bool g3CommandNeedsMemory(const char *bytes,size_t n){
  size_t peak=20*1024,largest=8192;
  ph_value root,action;
  if(phv_parse(PH_WIRE_MSGPACK,bytes,n,&root)&&phv_get(&root,"action",&action)){
    if(phv_equal_text(&action,"ble_lab.get")||phv_equal_text(&action,"ble_lab.set")||
       phv_equal_text(&action,"mi_home.get")||phv_equal_text(&action,"status.get")||
       phv_equal_text(&action,"config.get")||phv_equal_text(&action,"screen.link.get")){
      peak=6*1024;largest=4096;
#ifdef PHICOMM_G3_MIOT_RESEARCH
    }else if(g3SmallAlbumControl(action,n)){
      // Small control packets, not full image/JSON transfers. Keep a reserve
      // for parsing/response and leave large or malformed-sized inputs guarded.
      peak=g3memory::researchAlbumControlPeak;largest=g3memory::researchAlbumControlBlock;
#endif
    }else if(phv_equal_text(&action,"screen.media.get")||phv_equal_text(&action,"screen.album.mode.get")){
      peak=14*1024;largest=8192;
    }
  }
  constexpr uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
  return !g3memory::workloadFits(heap_caps_get_free_size(caps),
      heap_caps_get_largest_free_block(caps),peak,largest);
}
#endif
void loop(){
  uint32_t now=millis();
  pollLocalControls(now);
  if(!otaActive){pollSessions();pollLanPairing();}
  pollBusinessStatusCache(now);pollLanBusiness();
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
  // Snapshot queue publication before inspecting its immutable request.
  // The HTTP and MQTT tasks cannot replace the body until their owner acks it.
  const bool ownerWeb=webPending && webOperation!=5 && webOperation!=6;
  const bool ownerMqtt=mqttQueued;
  const bool needsMemory=(ownerWeb&&(webOperation==1||webOperation==2||
      (webOperation==0&&g3CommandNeedsMemory(webBody.c_str(),webBody.length()))))||
      (ownerMqtt&&g3CommandNeedsMemory(mqttPending,mqttReceived));
  static uint32_t commandMemorySince=0;
#ifdef PHICOMM_G3_MIOT_RESEARCH
  // First defer the queued command, allowing a transient heap dip to recover.
  // Once teardown is requested, latch it until the owner is fully stopped.
  const bool reserve=(ownerWeb||ownerMqtt)&&g3BleLabAllocated()&&(needsMemory||g3CommandMemoryReclaim);
#else
  const bool reserve=(ownerWeb||ownerMqtt)&&g3BleLabAllocated()&&(needsMemory||g3CommandMemoryWaiting);
#endif
  if(reserve&&!g3CommandMemoryWaiting)commandMemorySince=millis();
  g3CommandMemoryWaiting=reserve;
#ifdef PHICOMM_G3_MIOT_RESEARCH
  g3CommandMemoryReclaim=reserve&&(g3CommandMemoryReclaim||uint32_t(millis()-commandMemorySince)>=1500);
#endif
  // Wait asynchronously: UART, BLE teardown and sensors continue to run.
  // Do not execute a queued request if reclaim failed within the HTTP deadline.
  const bool memoryTimeout=reserve&&uint32_t(millis()-commandMemorySince)>=7000;
  const bool ownerWebReady=ownerWeb&&(!reserve||memoryTimeout);
  const bool ownerMqttReady=ownerMqtt&&(!reserve||memoryTimeout);
#endif
#ifdef IOTCLOUD_BRY88_SCREEN
  if(webPending&&webOperation==5)screenJpegOwnerPoll();
  else if(webPending&&webOperation==6)screenMediaOtaPreparePoll();
  else
#endif
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
  if(ownerWebReady){
#else
  if(webPending){
#endif
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
    if(memoryTimeout)webResult="{\"code\":\"busy\",\"message\":\"BLE memory reclaim timeout\"}";
    else
#endif
    if(webAuthRequired&&!localAuthContextValid(&webAuthContext)){
      webResult="{\"code\":\"unauthorized\"}";
#ifdef IOTCLOUD_HUB
      hubHttpStatus=401;
#endif
    }else{
#ifdef IOTCLOUD_HUB
    if(webOperation==3){if(otaActive){hubHttpStatus=503;webResult="{\"code\":\"busy\"}";}else hubApiExecute();}else
#endif
    if(webOperation==4){if(businessStatusReady)webResult=cachedHttpStatus();else webResult="{\"code\":\"busy\"}";}else webResult=otaActive?"{\"code\":\"busy\",\"message\":\"OTA active\"}":webOperation?backupExecute():execute(webBody);}
    // The owner has finished using the upload, including authorization,
    // allocation and OTA rejection paths. Never retain a failed backup body.
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
    if(webOperation==0)webBody=String();
#endif
    if(webOperation==1||webOperation==2)webBody=String();
#ifdef IOTCLOUD_BRY88_SCREEN
    if(webOperation==1||webOperation==2)webBackupBasic=false;
#endif
    portENTER_CRITICAL(&webMux);webPending=false;
#ifdef IOTCLOUD_HUB
    webDone=!hubHttpDeferred;
#else
    webDone=true;
#endif
    portEXIT_CRITICAL(&webMux);}
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
  if(ownerMqttReady){
#else
  if(mqttQueued){
#endif
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
    if(memoryTimeout){portENTER_CRITICAL(&mqttMux);mqttQueued=false;portEXIT_CRITICAL(&mqttMux);
      publish(mqttRoot+"/result",String("\x81\xa4" "code" "\xa4" "busy",11),false);}
    else
#endif
    {String body(mqttPending,mqttReceived);bool sensor=mqttSensorCommand;portENTER_CRITICAL(&mqttMux);mqttQueued=false;portEXIT_CRITICAL(&mqttMux);if(!otaActive){if(sensor)sessionGrant(body);else if(!sessionGrant(body))publish(mqttRoot+"/result",execute(body),false);}}
  }
  if(mqttOnline){mqttOnline=false;
    DynamicJsonDocument doc(1024);capabilities(doc.to<JsonObject>());String text;serializeWireMP(doc,text);publish(mqttRoot+"/capabilities",text);publish(mqttRoot+"/availability","online");
    String discoveryTopic=mqttRoot.substring(0,mqttRoot.indexOf("/daikin/"))+"/discovery/"+deviceId;
    doc.clear();doc["schema"]=2;doc["model"]="daikin";doc["protocol"]="tmcp";doc["protocol_version"]=2;doc["version"]="v2";
    doc["device_id"]=deviceId;doc["firmware_version"]=version;doc["variant"]=DAIKIN_VARIANT;doc["wire_version"]=1;
    doc.createNestedArray("wire_formats").add("msgpack");doc["default_wire_format"]="msgpack";
    text="";serializeWireMP(doc,text);publish(discoveryTopic,text);haBirth=true;
    doc.clear();doc["ip"]=WiFi.localIP().toString();text="";serializeWireMP(doc,text);
    publish(sensorRoot.substring(0,sensorRoot.indexOf("/sensor/"))+"/address/"+deviceId,text);
  }
  static bool previousHcho=false,previousPm10=false;
  if(previousHcho!=hchoPresent||previousPm10!=sensorPresent(PM10)){previousHcho=hchoPresent;previousPm10=sensorPresent(PM10);haBirth=true;}
  #ifdef IOTCLOUD_HUB
  pollHub(now);pollHubHttpCommand(millis());
  const bool outputReady=mqttConnected||hubReady();
#else
  const bool outputReady=mqttConnected;
#endif
  if(haBirth&&outputReady){haBirth=false;discovery();}
  if(outputReady&&due(now,nextPublish)){nextPublish=now+5000;publishState();}
  if(mqttRestart){mqttRestart=false;startMqtt();}
  if(wifiRestart){wifiRestart=false;startWifi();}
  pollIndicators(now);
  // G3 closes its recovery AP sooner to reduce startup load after joining Wi-Fi.
#ifdef IOTCLOUD_BRY88_SCREEN
  constexpr uint32_t apCloseDelay=5000;
#else
  constexpr uint32_t apCloseDelay=120000;
#endif
  static uint32_t connectedSince=0;
  if(WiFi.status()==WL_CONNECTED){if(!connectedSince){connectedSince=now;if(MDNS.begin(deviceHostname.c_str())){MDNS.addService("http","tcp",80);advertiseLanBusiness();}}
#ifdef IOTCLOUD_BRY88_SCREEN
    const bool keepProvisioningAp = screenProvisioning;
#else
    const bool keepProvisioningAp = false;
#endif
  if(!configRecovery&&!keepProvisioningAp&&(WiFi.getMode()&WIFI_AP)&&uint32_t(now-connectedSince)>apCloseDelay&&uint32_t(now-connectAt)>apCloseDelay)WiFi.softAPdisconnect(true);}
  else{if(connectedSince){
#ifdef IOTCLOUD_HUB
    hubLanMdnsEnding();
#endif
    MDNS.end();}connectedSince=0;if(!(WiFi.getMode()&WIFI_AP))startAccessPoint();}
  #ifdef IOTCLOUD_HUB
  pollHome(millis());
  #endif
  if(!otaActive&&rebootAt&&due(now,rebootAt))ESP.restart();
  // Local serial console uses the same bounded command dispatcher. Credentials
  // are accepted for provisioning but are never echoed or returned in queries.
  static String serialBody;static bool serialOverflow=false;
  while(Serial.available()){
    char c=Serial.read();if(c=='\r')continue;
    if(c=='\n'){if(!serialOverflow&&serialBody.length())Serial.println(otaActive?"{\"code\":\"busy\"}":execute(serialBody,false));serialBody="";serialOverflow=false;}
    else if(!serialOverflow){if(serialBody.length()<4096)serialBody+=c;else{serialBody="";serialOverflow=true;}}
  }
  #ifdef IOTCLOUD_BRY88_SCREEN
  g3OnlinePoll();
  screenPoll(millis());
#ifdef PHICOMM_G3_BLE_LAB
  // BLE remains subordinate to resource-heavy screen operations, weather TLS and ESP OTA.
  const uint32_t bleNow=millis();
  const auto sample=g3MiotSnapshot(bleNow);
  const auto caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
  const size_t freeHeap=heap_caps_get_free_size(caps),largestBlock=heap_caps_get_largest_free_block(caps);
  const bool mediaBusy=g3memory::mediaBlocksBle(
#ifdef PHICOMM_G3_MIOT_RESEARCH
      true,
#else
      false,
#endif
      screenRelay.connection||screenRelay.closing||screenRelay.pending,
      screenOtaActive(),screenJpegBusy.load(),screenMediaNeedsFastPoll());
  const bool busy=otaActive||g3OnlineBusy||screenUploadBusy||screenImage.active||
      screenFontBusy()||screenWallpaper.active||screenWallpaper.pending||
      screenWeatherBusy||mediaBusy||screenMediaOtaPreparing.load()||
      screenOtaPowerLeaseActive()||
      screenPowerPhase.load()!=POWER_IDLE||rebootAt;
  const bool wifiStable=WiFi.status()==WL_CONNECTED&&connectedSince&&
      uint32_t(bleNow-connectedSince)>10000;
  g3SampledLimits=g3AdmissionLimits();
  const bool bleAllocated=g3BleLabAllocated();
  const auto decision=g3MemoryPolicy.poll(bleNow,g3BleLabRequested(),wifiStable,busy,
      screenWeatherMemoryWaiting||screenWeatherBusy,freeHeap,largestBlock,bleAllocated,g3SampledLimits,
#ifdef PHICOMM_G3_MIOT_RESEARCH
      g3CommandMemoryReclaim,true);
#else
      g3CommandMemoryWaiting);
#endif
  if(!bleAllocated)g3ReclaimRecorded=false;
  else if(decision.reclaim&&!g3ReclaimRecorded){
    g3ReclaimRecorded=g3HasReclaim=true;
    g3LastReclaimReason=decision.reason;g3LastReclaimHeap=freeHeap;g3LastReclaimBlock=largestBlock;
  }
  g3AdmissionReason=decision.reason;g3AdmissionHeap=freeHeap;g3AdmissionBlock=largestBlock;
  g3BleLabPoll(decision.allow,decision.reclaim,sample);
#endif
  // UART publications invalidate status near the end of this iteration.
  // Publish their replacement before tickless idle exposes a busy window.
  if(businessStatusInvalid)pollBusinessStatusCache(millis());
  screenPowerPoll(millis(),otaActive||screenUploadBusy||screenOtaPowerLeaseActive()||g3OnlineBusy||screenPowerPhase.load()!=POWER_IDLE||screenJpegBusy.load()||screenMediaOtaPreparing.load());
  // Active stop-and-wait traffic needs prompt credit/ACK service. Keep the
  // longer tickless idle interval when no media transfer owns the UART.
  delay((screenPowerPhase.load()!=POWER_IDLE||screenMediaNeedsFastPoll())?1:10);
  #else
  delay(2);
  #endif
}
