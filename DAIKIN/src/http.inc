#ifdef IOTCLOUD_BRY88_SCREEN
#include "../../BRY88BBA15G/backup_json.h"
#endif
static esp_err_t jsonResponse(httpd_req_t *req,const char *status,const String &body){
  httpd_resp_set_hdr(req,"Access-Control-Allow-Origin","*");httpd_resp_set_status(req,status);httpd_resp_set_type(req,"application/msgpack");httpd_resp_set_hdr(req,"Cache-Control","no-store");
  httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
  if(body.startsWith("{")||body.startsWith("[")){
    String wire;
    if(body.length()<384){StaticJsonDocument<768> doc;if(deserializeJson(doc,body.c_str(),body.length()))return ESP_FAIL;if(!serializeWireMP(doc,wire)){httpd_resp_set_status(req,"503 Service Unavailable");return httpd_resp_send(req,"\x81\xa4" "code" "\xa4" "busy",11);}}
    else {
      size_t capacity=12288;
#ifdef IOTCLOUD_HUB
      // Most replies fit below the maximum pool. Release each failed pool
      // before growing so HAP's fragmented heap can still serve inventory.
      capacity=std::min<size_t>(capacity,body.length()+512);
#endif
      for(;;){
        DynamicJsonDocument doc(capacity);auto error=deserializeJson(doc,body.c_str(),body.length());
        if(error==DeserializationError::NoMemory&&capacity<12288){capacity=std::min<size_t>(12288,capacity+1024);continue;}
        if(error||!serializeWireMP(doc,wire)){httpd_resp_set_status(req,"503 Service Unavailable");return httpd_resp_send(req,"\x81\xa4" "code" "\xa4" "busy",11);}
        break;
      }
    }
    return httpd_resp_send(req,wire.c_str(),wire.length());
  }
  return httpd_resp_send(req,body.c_str(),body.length());
}
static bool authorized(httpd_req_t *req);
// HTTP and LAN share the credential epoch; restore revokes even unchanged passwords.
static String currentWebPassword(){char password[33];portENTER_CRITICAL(&authMux);memcpy(password,webPassword,sizeof(password));portEXIT_CRITICAL(&authMux);return String(password);}
static bool requestAuthorization(httpd_req_t *req,char header[80]){return httpd_req_get_hdr_value_str(req,"Authorization",header,80)==ESP_OK;}
static bool authorized(httpd_req_t *req){char header[80]={};ph_auth_context context;if(!configRecovery&&localAuthReady&&(requestAuthorization(req,header),ph_auth_http_check(&localAuth,header,&context)))return true;jsonResponse(req,"401 Unauthorized","{\"code\":\"unauthorized\"}");return false;}
static esp_err_t loginHandler(httpd_req_t *req){
  char type[64]={};
  if(httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK||strcmp(type,"application/msgpack"))return jsonResponse(req,"415 Unsupported Media Type","{\"code\":\"invalid_params\"}");
  if(req->content_len<=0||req->content_len>128)return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\"}");
  char body[128];int left=req->content_len,read=0;while(left){int n=httpd_req_recv(req,body+read,left);if(n<=0)return ESP_FAIL;read+=n;left-=n;}
  ph_value root,value;char password[33]={};if(!phv_parse(PH_WIRE_MSGPACK,body,read,&root)||!phv_keys(&root,"|password||username|")||
     (phv_get(&root,"username",&value)&&!phv_equal_text(&value,"admin"))||!phv_get(&root,"password",&value)||!phv_text(&value,password,sizeof(password)))return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\"}");
  char token[33]={};auto result=localAuthReady&&!configRecovery?ph_auth_http_login_result(&localAuth,password,token):PH_AUTH_LOGIN_BUSY;memset(password,0,sizeof(password));
  if(result!=PH_AUTH_LOGIN_OK)return jsonResponse(req,result==PH_AUTH_LOGIN_BUSY?"503 Service Unavailable":"401 Unauthorized",result==PH_AUTH_LOGIN_BUSY?"{\"code\":\"busy\"}":"{\"code\":\"unauthorized\"}");
  if(*token)httpd_resp_set_hdr(req,"X-IotCloud-Session",token);
  // The login result owns this decision. A later password change must not
  // turn a stateless result into a purported authenticated session.
  DynamicJsonDocument reply(768);reply["code"]="ok";reply["data"]["token"]=token;reply["data"]["password_required"]=*token!=0;reply["data"]["expires_in"]=1800;String wire;serializeWireMP(reply,wire);
  // IDF borrows the token header until httpd_resp_send finishes.
  const esp_err_t sent=jsonResponse(req,"200 OK",wire);
  memset(token,0,sizeof(token));return sent;
}
static esp_err_t logoutHandler(httpd_req_t *req){
  char header[80]={};ph_auth_context context;
  requestAuthorization(req,header);
  if(configRecovery||!localAuthReady||!ph_auth_http_check(&localAuth,header,&context))return jsonResponse(req,"401 Unauthorized","{\"code\":\"unauthorized\"}");
  if(context.source==PH_AUTH_HTTP&&!ph_auth_http_logout(&localAuth,header))return jsonResponse(req,"401 Unauthorized","{\"code\":\"unauthorized\"}");
  return jsonResponse(req,"200 OK","{\"code\":\"ok\"}");
}
// HTTP handlers run on the server task; application work is queued below.
static portMUX_TYPE webMux=portMUX_INITIALIZER_UNLOCKED;
static volatile bool webPending=false,webDone=true;
static volatile bool otaActive=false;
static String webBody,webResult;
static unsigned webOperation=0;
#ifdef IOTCLOUD_BRY88_SCREEN
static bool webBackupBasic=false;
#endif
static ph_auth_context webAuthContext;
static bool webAuthRequired=false;
#ifdef IOTCLOUD_BRY88_SCREEN
static const char *screenMediaOtaResult="idle";
static void screenMediaOtaPreparePoll();
static bool screenMediaOtaBegin(httpd_req_t *);
struct ScreenMediaOtaScope {
  bool held=false;
  bool begin(httpd_req_t *req){held=screenMediaOtaBegin(req);return held;}
  ~ScreenMediaOtaScope(){if(held)screenMediaOtaPreparing.store(false);}
};
#endif
static bool captureWebAuthorization(httpd_req_t *req){char header[80]={};if(configRecovery||!localAuthReady||!(requestAuthorization(req,header),ph_auth_http_check(&localAuth,header,&webAuthContext))){jsonResponse(req,"401 Unauthorized","{\"code\":\"unauthorized\"}");return false;}webAuthRequired=true;return true;}
#ifdef IOTCLOUD_HUB
static iotcloud::HubService::Request hubHttpRequest("","");
static int hubHttpStatus=200;
static bool hubHttpDeferred=false;
static iotcloud::HubHttpCommand hubHttpCommand;
#endif
static esp_err_t rootHandler(httpd_req_t *req){
  httpd_resp_set_type(req,"text/html; charset=utf-8");httpd_resp_set_hdr(req,"Content-Encoding","gzip");
  return httpd_resp_send(req,(const char*)web_data,sizeof(web_data));
}
// A strict borrowed parameter view selects only two public, side-effect-free
// reads. The owned response is complete before the request buffer can expire.
static bool publicReadCommand(const String &body,String &response,bool binaryErrors=false){
  ph_value root,action,params,id;char requestId[65]={};
  if(!phv_parse(PH_WIRE_MSGPACK,body.c_str(),body.length(),&root)||
     !phv_keys(&root,"|request_id||action||params|")||
     !phv_get(&root,"action",&action)||
     (!phv_equal_text(&action,"status.get")&&!phv_equal_text(&action,"config.get"))||
     !phv_get(&root,"params",&params)||params.kind!=PHV_MAP||!phv_keys(&params,""))return false;
  if(phv_get(&root,"request_id",&id)&&(!phv_text(&id,requestId,sizeof(requestId))||!requestId[0]))return false;
  auto busy=[&](){StaticJsonDocument<256> error;error["code"]="busy";if(*requestId)error["request_id"]=requestId;response="";if(binaryErrors)serializeWireMP(error,response);else serializeJson(error,response);};
  String data;
  // The application owner refreshes the immutable snapshot independently of
  // this HTTP task. A brief invalidation/lock hand-off is not a lost device:
  // yield for a bounded interval so the owner can publish the next snapshot.
  bool copied = false;
  for (unsigned attempt = 0; attempt < 8; ++attempt) {
    if (businessReadSnapshot.copy(data, false, millis())) {
      copied = true;
      break;
    }
    if (attempt + 1 < 8)
      delay(10);
  }
  if (!copied) { busy(); return true; }
  ph_writer writer;
  if(!phw_init_capacity(&writer,PH_WIRE_MSGPACK,data.length()+160)){busy();return true;}
  ph_buf cached={const_cast<char*>(data.c_str()),data.length(),data.length()+1,nullptr,nullptr,0};
  phw_begin(&writer,nullptr,false);if(*requestId)phw_text(&writer,"request_id",requestId);
  phw_text(&writer,"code","ok");phw_text(&writer,"message","ok");
  phw_cached_value(&writer,"data",&cached,8);phw_end(&writer);
  ph_buf *wire=phw_take(&writer);
  if(!wire||!response.reserve(wire->len)||!response.concat(wire->buf,wire->len))busy();
  ph_buf_free(wire);return true;
}
static esp_err_t commandHandler(httpd_req_t *req){
  if(!authorized(req))return ESP_OK;
  if(req->content_len<=0||req->content_len>4096)return jsonResponse(req,"413 Payload Too Large","{\"code\":\"invalid_params\",\"message\":\"Command too large\"}");
  char type[64];if(httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK||strcmp(type,"application/msgpack"))return jsonResponse(req,"415 Unsupported Media Type","{\"code\":\"invalid_params\",\"message\":\"Expected MessagePack\"}");
  String body;if(!body.reserve(req->content_len))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");char buffer[513];int left=req->content_len;
  while(left){int n=httpd_req_recv(req,buffer,min(left,512));if(n<=0)return ESP_FAIL;buffer[n]=0;if(!body.concat(buffer,n))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");left-=n;}
  String response;
  if(!authorized(req))return ESP_OK; // Recheck after receiving the body.
  if(!otaActive&&publicReadCommand(body,response))return jsonResponse(req,response.startsWith("{")?"503 Service Unavailable":"200 OK",response);
  if(webPending||!webDone)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\",\"message\":\"Command still pending\"}");
#ifdef IOTCLOUD_BRY88_SCREEN
  ScreenMediaOtaScope mediaScope;
  // Only write/activation requests need the handoff. The normal dispatcher
  // still performs complete parameter, image and authorization validation.
  ph_value root,action,params;
  if(phv_parse(PH_WIRE_MSGPACK,body.c_str(),body.length(),&root)&&
     phv_keys(&root,"|request_id||action||params|")&&phv_get(&root,"action",&action)&&
     phv_get(&root,"params",&params)&&params.kind==PHV_MAP&&
     (phv_equal_text(&action,"ota.install")||phv_equal_text(&action,"screen.update.start")||
      phv_equal_text(&action,"screen.update.install"))) {
    if(!mediaScope.begin(req))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"media_handoff_failed\"}");
  }
#endif
  if(!captureWebAuthorization(req))return ESP_OK;
  webOperation=0;
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
  webBody=std::move(body); // No second live copy while the owner parses the command.
  webResult=String();
#else
  webBody=body;
#endif
  webDone=false;
  portENTER_CRITICAL(&webMux);webPending=true;portEXIT_CRITICAL(&webMux);
  const uint32_t started=millis();
  while(!webDone){
    if(uint32_t(millis()-started)>=10000)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"timeout\",\"message\":\"Command timed out; query state before retrying\"}");
    delay(1);
  }
#ifdef PHICOMM_G3_PUBLIC_BLE_MEMORY
  const esp_err_t sent=jsonResponse(req,"200 OK",webResult);
  webResult=String();
  return sent;
#else
  return jsonResponse(req,"200 OK",webResult);
#endif
}
static String backupExecute(){
#ifdef IOTCLOUD_HUB
  if(hubRestartPending())return "{\"code\":\"restart_required\"}";
#endif
  if(configRecovery)return "{\"code\":\"migration_required\"}";
#ifdef IOTCLOUD_BRY88_SCREEN
  const size_t screenExtra = screenConfigCapacity(screenWeatherConfig,
      screenSavedSettings, screenSchedule, screenNotices) +
      ((SCENE_BYTES + 2) / 3 * 4) +
      ((DISPLAY_POLICY_BYTES + 2) / 3 * 4) +
      ((APPEARANCE_BYTES + 2) / 3 * 4) + 3 + 1024;
  const size_t backupLimit = 65536;
#else
  const size_t screenExtra = 0;
  const size_t backupLimit = configCapacity + 1024;
#endif
  if(webOperation==1){
    // The HTTP owner has queued this export; the prior response is no longer
    // in use. Release it before reserving the new envelope and output.
    webResult=String();
#ifdef IOTCLOUD_BRY88_SCREEN
    if(webBackupBasic){
      DynamicJsonDocument out(4096);
      if(!out.capacity())return "{\"code\":\"busy\",\"message\":\"basic backup allocation failed\"}";
      out["schema"]=3;out["scope"]="basic";out["model"]="daikin";
      out["variant"]=DAIKIN_VARIANT;out["config_version"]=1;
      out["firmware_version"]=version;out["hardware_model"]=hardwareModel;
      JsonObject selected=out.createNestedObject("config");
      selected["wifi"].set(config["wifi"]);
      selected["mqtt"].set(config["mqtt"]);
      selected["auth"].set(config["auth"]);
      JsonObjectConst selectedConst=selected;
      if(!backupJsonBasicConfigShape(selectedConst)||
         !validConfig(selectedConst)||out.overflowed())
        return "{\"code\":\"busy\",\"message\":\"basic backup config capture failed\"}";
      const size_t length=measureJson(out);String text;
      if(length>65536||!text.reserve(length))return "{\"code\":\"busy\",\"message\":\"basic backup output allocation failed\"}";
      serializeJson(out,text);
      if(text.length()!=length)return "{\"code\":\"busy\",\"message\":\"basic backup serialization incomplete\"}";
      return text;
    }
#endif
    DynamicJsonDocument out(config.memoryUsage()+screenExtra+1024);
    if(!out.capacity())return "{\"code\":\"busy\",\"message\":\"backup envelope allocation failed\"}";
#ifdef IOTCLOUD_BRY88_SCREEN
    out["schema"]=2;
#else
    out["schema"]=1;
#endif
    out["model"]="daikin";out["variant"]=DAIKIN_VARIANT;
    out["config_version"]=1;out["firmware_version"]=version;out["config"]=config;
#ifdef IOTCLOUD_BRY88_SCREEN
    out["hardware_model"]=hardwareModel;
    if(!screenConfigBackupCapture(out.as<JsonObject>()))return "{\"code\":\"busy\",\"message\":\"backup screen capture failed\"}";
#endif
    if(out.overflowed())return "{\"code\":\"busy\",\"message\":\"backup JSON pool exhausted\"}";
    const size_t length=measureJson(out);String text;
#ifdef IOTCLOUD_BRY88_SCREEN
    if(length>backupLimit)return "{\"code\":\"invalid_backup\",\"message\":\"backup exceeds restore limit\"}";
#endif
    if(!text.reserve(length))return "{\"code\":\"busy\",\"message\":\"backup output allocation failed\"}";
    serializeJson(out,text);
    if(text.length()!=length)return "{\"code\":\"busy\",\"message\":\"backup serialization incomplete\"}";
    return text;
  }
  // A preceding export can leave a large response allocated. The HTTP
  // owner is now waiting for this restore, so release the old response.
  webResult=String();
  // The export formula reserves several copies of the Base64 payload.
  // Restore starts from the actual upload, not the export worst case.
#ifdef IOTCLOUD_BRY88_SCREEN
  // The 12+ KiB Base64 scene remains in the mutable HTTP upload. Only
  // structural slots need a JSON pool; count them before parsing because
  // a failed zero-copy parse mutates the input and cannot be retried.
  const size_t capacity=backupJsonPoolCapacity(webBody.c_str(),webBody.length(),backupLimit);
  if(!capacity)return "{\"code\":\"invalid_backup\",\"message\":\"restore JSON structure limit or unterminated string\"}";
#else
  size_t capacity=webBody.length()+2048;
  if(capacity>backupLimit)capacity=backupLimit;
#endif
  for(;;){
    // JSON structure and strings determine memory use. Retry a genuinely larger
    // document after NoMemory, releasing each previous pool before allocating.
    DynamicJsonDocument backup(capacity);
#ifdef IOTCLOUD_BRY88_SCREEN
    if(!backup.capacity()){
      char detail[192];
      snprintf(detail,sizeof(detail),"{\"code\":\"busy\",\"message\":\"restore JSON allocation failed: requested=%u largest_internal=%u free_internal=%u\"}",
        unsigned(capacity),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),
        unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)));
      return String(detail);
    }
    auto error=deserializeJson(backup,&webBody[0],webBody.length());
    if(error==DeserializationError::NoMemory)
      return "{\"code\":\"busy\",\"message\":\"restore JSON structural pool exhausted\"}";
    // Keep the mutable upload alive until screen and device candidates have
    // copied every field. Never retry against mutated JSON input.
#else
    if(!backup.capacity())return "{\"code\":\"busy\",\"message\":\"restore JSON allocation failed\"}";
    auto error=deserializeJson(backup,webBody.c_str(),webBody.length());
    if(error==DeserializationError::NoMemory){
      if(capacity==backupLimit)return "{\"code\":\"busy\",\"message\":\"restore JSON pool exhausted\"}";
      const size_t growth=capacity/4>1024?capacity/4:1024;
      capacity=growth>backupLimit-capacity?backupLimit:capacity+growth;continue;
    }
    // The const input overload copies strings into the document. Release the
    // upload before allocating the decoded layout and rollback state.
    webBody=String();
#endif
    JsonObjectConst restored=backup["config"].as<JsonObjectConst>();
#ifdef IOTCLOUD_BRY88_SCREEN
    const bool basicEnvelope = backup["schema"]==3 &&
        String(backup["scope"]|"")=="basic" &&
        String(backup["hardware_model"]|"")=="BRY88BBA15G" &&
        backupJsonBasicConfigShape(restored);
    const bool fullEnvelope = backup["schema"]==2 &&
        String(backup["hardware_model"]|"")=="BRY88BBA15G" &&
        screenConfigBackupVerify(backup.as<JsonObjectConst>());
    const bool envelopeValid = basicEnvelope||fullEnvelope;
#else
    const bool envelopeValid = backup["schema"]==1;
#endif
    if(error||!backup.is<JsonObject>()||!envelopeValid||
      String(backup["model"]|"")!="daikin"||
      String(backup["variant"]|"")!=DAIKIN_VARIANT||
      backup["config_version"]!=1||
      !validConfig(restored))
      return "{\"code\":\"invalid_backup\",\"message\":\"restore envelope, checksum or device config validation failed\"}";
#ifdef IOTCLOUD_BRY88_SCREEN
    if(basicEnvelope){
      const char *restoredPassword=restored["auth"]["password"]|"";
      if(strlen(restoredPassword)<8||strlen(restoredPassword)>32)
        return "{\"code\":\"invalid_backup\",\"message\":\"basic backup requires a web password\"}";
      const size_t candidateCapacity=config.memoryUsage()+
          measureMsgPack(config.as<JsonObjectConst>())+512;
      DynamicJsonDocument candidate(std::min(configCapacity,candidateCapacity));
      if(!candidate.capacity()||
         !backupJsonBasicConfigMerge(candidate,config.as<JsonObjectConst>(),restored))
        return "{\"code\":\"busy\",\"message\":\"basic restore config allocation failed\"}";
      if(!validConfig(candidate.as<JsonObjectConst>()))
        return "{\"code\":\"invalid_backup\",\"message\":\"basic restore config validation failed\"}";
      // All selected fields are now owned by candidate; release the mutable
      // upload before committing the credential and NVS transaction.
      webBody=String();
      if(!saveConfigTransaction(candidate,true))
        return "{\"code\":\"storage_error\"}";
#ifdef IOTCLOUD_HUB
      hubRestoreChanged();
#endif
      rebootAt=millis()+15000;
      return "{\"code\":\"accepted\"}";
    }
#endif

#ifdef IOTCLOUD_BRY88_SCREEN
    size_t candidateCapacity=restored.memoryUsage()+measureMsgPack(restored)+128;
#else
    size_t candidateCapacity=restored.memoryUsage()+1024;
#endif
    if(candidateCapacity>configCapacity)candidateCapacity=configCapacity;
    DynamicJsonDocument candidate(candidateCapacity);
#ifdef IOTCLOUD_BRY88_SCREEN
    if(!backupJsonCopyOwned(candidate,restored))
      return "{\"code\":\"busy\",\"message\":\"restore device config allocation failed\"}";
    const char *screenResult=screenConfigBackupRestore(backup,webBody);
    if(strcmp(screenResult,"ok"))
      return String("{\"code\":\"")+screenResult+"\",\"message\":\"restore stage: "+screenBackupRestoreStage+"\"}";
    // The screen restore has already released the input envelope.
    if(!saveConfigTransaction(candidate,true)){
      if(!screenConfigBackupSnapshotRestore())
        return "{\"code\":\"restore_rollback_failed\"}";
      return "{\"code\":\"storage_error\"}";
    }
    screenConfigBackupSnapshotDiscard();
#else
    if(!candidate.capacity()||!candidate.set(restored)||candidate.overflowed())
      return "{\"code\":\"busy\",\"message\":\"restore device config allocation failed\"}";
    if(!saveConfigTransaction(candidate,true))
      return "{\"code\":\"storage_error\"}";
#endif
#ifdef IOTCLOUD_HUB
    hubRestoreChanged();
#endif
    // A successful durable restore must reboot even if the original HTTP
    // request timed out or disconnected before it could schedule the reboot.
    // The handler still shortens this deadline after sending its HTTP 202.
    rebootAt=millis()+15000;
    return "{\"code\":\"accepted\"}";
  }
}
static esp_err_t backupHandler(httpd_req_t *req){
  // CORS applies to every response, including auth failures and restore ACKs,
  // so authenticated backup/restore works through VPNs and routed origins.
  httpd_resp_set_hdr(req,"Access-Control-Allow-Origin","*");
  httpd_resp_set_hdr(req,"Cache-Control","no-store");
  if(!authorized(req))return ESP_OK;
  bool passwordSet;portENTER_CRITICAL(&authMux);passwordSet=*webPassword;portEXIT_CRITICAL(&authMux);
  if(!passwordSet)return jsonResponse(req,"403 Forbidden","{\"code\":\"set_web_password_first\"}");
  if(webPending||!webDone)return jsonResponse(req,"409 Conflict","{\"code\":\"busy\"}");
  const bool restore=req->method==HTTP_POST;
  bool basic=false;
  if(!restore){
    const size_t queryLength=httpd_req_get_url_query_len(req);
    if(queryLength){
      char query[64]={},scope[16]={};
      if(queryLength>=sizeof(query)||
         httpd_req_get_url_query_str(req,query,sizeof(query))!=ESP_OK||
         httpd_query_key_value(query,"scope",scope,sizeof(scope))!=ESP_OK||
         (strcmp(scope,"basic")&&strcmp(scope,"full")))
        return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\",\"message\":\"Unsupported backup scope\"}");
      if(strcmp(query,"scope=basic")&&strcmp(query,"scope=full"))
        return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\",\"message\":\"Unsupported backup query\"}");
#ifdef IOTCLOUD_BRY88_SCREEN
      basic=strcmp(scope,"basic")==0;
#else
      if(!strcmp(scope,"basic"))return jsonResponse(req,"400 Bad Request","{\"code\":\"unsupported_action\"}");
#endif
    }
  }
  #ifdef IOTCLOUD_BRY88_SCREEN
  const size_t requestLimit=65536;
#else
  const size_t requestLimit=configCapacity+1024;
#endif
  if(restore&&(req->content_len<=0||req->content_len>int(requestLimit)))return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_backup\"}");
  // Completed response is no longer borrowed by the HTTP server. Free a
  // prior large export before reserving a restore upload.
  webResult=String();
  String body;char buffer[513];int left=restore?req->content_len:0;
  if(restore&&!body.reserve(left))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\",\"message\":\"restore upload allocation failed\"}");
  while(left){int n=httpd_req_recv(req,buffer,min(left,512));if(n<=0)return ESP_FAIL;buffer[n]=0;if(!body.concat(buffer,n))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");left-=n;}
  if(!captureWebAuthorization(req))return ESP_OK;
  webBody=std::move(body);webOperation=restore?2:1;
#ifdef IOTCLOUD_BRY88_SCREEN
  webBackupBasic=!restore&&basic;
#endif
  webDone=false;
  portENTER_CRITICAL(&webMux);webPending=true;portEXIT_CRITICAL(&webMux);
  uint32_t started=millis();while(!webDone){if(uint32_t(millis()-started)>=10000)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"timeout\"}");delay(1);}
  if(!restore&&webResult.startsWith("{\"schema\":")){
    httpd_resp_set_hdr(req,"Access-Control-Allow-Origin","*");httpd_resp_set_hdr(req,"Cache-Control","no-store");httpd_resp_set_type(req,"application/octet-stream");
    const esp_err_t sent=httpd_resp_send(req,webResult.c_str(),webResult.length());
    webResult=String();return sent;
  }
  if(webResult.startsWith("{\"code\":\"busy\""))return jsonResponse(req,"503 Service Unavailable",webResult);
  if(webResult.indexOf("accepted")>=0){
    /* Start the reboot timer only after the HTTP 202 response has been sent.
     * Scheduling it in backupExecute() can reset the ESP32 while a large
     * restore response is still being transmitted to the browser. */
    esp_err_t sent=jsonResponse(req,"202 Accepted",webResult);
    if(restore)rebootAt=millis()+2000;
    return sent;
  }
  return jsonResponse(req,"400 Bad Request",webResult);
}
struct OtaFlash {const esp_partition_t *partition;esp_ota_handle_t handle;size_t work;};
static bool otaErase(void *context){
  auto *f=(OtaFlash*)context;
  // Writes are continuous and bounded to 1024 bytes. Let IDF erase only newly
  // reached sectors instead of blocking the HTTP task on a whole-image erase.
#ifdef IOTCLOUD_BRY88_SCREEN
  if(!screenModulePowerBeforeFlash())return false;
#endif
  return esp_ota_begin(f->partition,OTA_WITH_SEQUENTIAL_WRITES,&f->handle)==ESP_OK;
}
static void otaYield(OtaFlash *f,size_t n){
#ifdef IOTCLOUD_BRY88_SCREEN
  // The UART owner must service the MCU power-lease ACK while flash writes
  // keep the higher-priority HTTP task runnable. Yield after each sector.
  if((f->work+=n)>=4096){f->work=0;delay(10);}
#else
  if((f->work+=n)>=16384){f->work=0;delay(1);}
#endif
}
static bool otaWrite(void *context,uint32_t offset,const uint8_t *data,size_t n){
  (void)offset;auto *f=(OtaFlash*)context;
#ifdef IOTCLOUD_BRY88_SCREEN
  if(!screenModulePowerBeforeFlash())return false;
#endif
  if(esp_ota_write(f->handle,data,n)!=ESP_OK)return false;
  otaYield(f,n);return true;
}
static bool otaRead(void *context,uint32_t offset,uint8_t *data,size_t n){
  auto *f=(OtaFlash*)context;
#ifdef IOTCLOUD_BRY88_SCREEN
  if(!screenModulePowerBeforeFlash())return false;
#endif
  if(esp_partition_read(f->partition,offset,data,n)!=ESP_OK)return false;
  otaYield(f,n);return true;
}
static bool receiveExact(httpd_req_t *req,uint8_t *data,size_t n){while(n){int used=httpd_req_recv(req,(char*)data,n);if(used<=0)return false;data+=used;n-=used;}return true;}
static esp_err_t uploadFirmware(httpd_req_t *req,bool signedImage,const daikin::FirmwareIdentity &expected){
  const esp_partition_t *partition=esp_ota_get_next_update_partition(nullptr);
  const int envelope=signedImage?OTA_ENVELOPE_SIZE:0;
  const size_t prefix=daikin::firmwarePrefixSize;
  static_assert(sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)==daikin::firmwareDescriptorOffset,"Unexpected ESP image header layout");
  static_assert(sizeof(esp_app_desc_t)==256,"Unexpected ESP app descriptor layout");
  if(!partition||req->content_len<(int)prefix+envelope||req->content_len-envelope>(int)partition->size)return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_image\",\"message\":\"Invalid image size\"}");
#ifdef IOTCLOUD_BRY88_SCREEN
  ScreenMediaOtaScope mediaScope;
  if(g3OnlineBusy||otaActive||screenUploadBusy||screenImage.active)
    return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");
  if(!mediaScope.begin(req))
    return jsonResponse(req,"503 Service Unavailable","{\"code\":\"media_handoff_failed\"}");
  if(!screenModulePowerBegin())return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");
#endif
  otaActive=true;uint8_t buffer[1024];int left=req->content_len-envelope;
  static_assert(sizeof(buffer)>=OTA_ENVELOPE_SIZE+daikin::firmwarePrefixSize,"OTA prefix buffer too small");
  OtaFlash flash={partition,0,0};signed_ota verifier;
#ifdef IOTCLOUD_BRY88_SCREEN
  bool modulePowerLost=false;
#endif
  // Buffer the bounded envelope and prefix before the verifier can erase the
  // inactive slot. This is only an identity prefilter; signature and complete
  // staged-payload digest validation remain mandatory for every signed image.
  bool ok=receiveExact(req,buffer,envelope+prefix);
  const esp_app_desc_t *self=esp_ota_get_app_description();
  if(ok)ok=daikin::matchingFirmwarePrefix(buffer+envelope,prefix,expected,self->project_name);
  if(ok&&signedImage){
    signed_ota_io io={otaErase,otaWrite,otaRead,&flash};
    ok=signed_ota_begin(&verifier,req->content_len,partition->size,otaModel,1,io)&&signed_ota_write(&verifier,buffer,envelope);
  }
  if(ok&&!signedImage)ok=otaErase(&flash);
  if(ok){ok=signedImage?signed_ota_write(&verifier,buffer+envelope,prefix):otaWrite(&flash,0,buffer,prefix);left-=prefix;}
  while(ok&&left>0){
#ifdef IOTCLOUD_BRY88_SCREEN
    if(!screenModulePowerBeforeFlash()){modulePowerLost=true;ok=false;break;}
#endif
    int n=httpd_req_recv(req,(char*)buffer,min(left,512));if(n<=0){ok=false;break;}ok=signedImage?signed_ota_write(&verifier,buffer,n):otaWrite(&flash,0,buffer,n);left-=n;}
  if(ok&&signedImage)ok=signed_ota_finish(&verifier);
  // Verify the actual staged identity again after signature/digest validation.
  if(ok)ok=otaRead(&flash,0,buffer,prefix)&&daikin::matchingFirmwarePrefix(buffer,prefix,expected,self->project_name);
#ifdef IOTCLOUD_BRY88_SCREEN
  if(ok&&!screenModulePowerBeforeFlash()){modulePowerLost=true;ok=false;}
#endif
  if(ok){ok=esp_ota_end(flash.handle)==ESP_OK;flash.handle=0;}
  if(flash.handle)esp_ota_abort(flash.handle);
#ifdef IOTCLOUD_BRY88_SCREEN
  if(ok&&!screenModulePowerBeforeFlash()){modulePowerLost=true;ok=false;}
  if(!ok&&!screenModulePowerHealthy())modulePowerLost=true;
#endif
  if(ok)ok=esp_ota_set_boot_partition(partition)==ESP_OK;
  otaActive=false;
#ifdef IOTCLOUD_BRY88_SCREEN
  if(!ok)screenModulePowerEnd(); // On success keep SET low until the restart.
  if(modulePowerLost)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\",\"message\":\"MCU update power lease lost; retry after device is ready\"}");
#endif
  if(!ok)return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_image\",\"message\":\"Signature, target, digest or flash validation failed\"}");
  prefs.putBool("ota_signed",signedImage);
  rebootAt=millis()+1500;
  return jsonResponse(req,"202 Accepted","{\"code\":\"accepted\",\"message\":\"Image verified; rebooting\"}");
}
static esp_err_t uploadHandler(httpd_req_t *req){
  if(!authorized(req))return ESP_OK;
  // Confirmation headers never change either ordinary upload route's target.
  return uploadFirmware(req,strcmp(req->uri,"/api/v1/ota/upload-unsigned")!=0,daikin_target);
}
#if !defined(IOTCLOUD_HUB) && !defined(IOTCLOUD_BRY88_SCREEN)
static esp_err_t convertHandler(httpd_req_t *req){
  if(!authorized(req))return ESP_OK;
  if(configRecovery)return jsonResponse(req,"409 Conflict","{\"code\":\"migration_required\"}");
  if(otaActive||webPending||!webDone||rebootAt)return jsonResponse(req,"409 Conflict","{\"code\":\"busy\"}");
  char target[8]={},confirm[16]={};
  if(httpd_req_get_hdr_value_str(req,"X-IoTCloud-Target-Variant",target,sizeof(target))!=ESP_OK||strcmp(target,"hub")||
     httpd_req_get_hdr_value_str(req,"X-IoTCloud-Confirm",confirm,sizeof(confirm))!=ESP_OK||strcmp(confirm,"full-to-hub"))
    return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\"}");
  daikin::FirmwareIdentity expected;
  if(!daikin::fullToHubIdentity(daikin_target,expected))return jsonResponse(req,"409 Conflict","{\"code\":\"unsupported_conversion\"}");
  return uploadFirmware(req,true,expected);
}
#endif
static esp_err_t infoHandler(httpd_req_t *req){
  DynamicJsonDocument reply(1536);reply["code"]="ok";JsonObject data=reply.createNestedObject("data");
  data["hardware_model"]=hardwareModel;
  data["api_version"]=1;data["model"]="daikin";data["firmware_variant"]=DAIKIN_VARIANT;
  data["version"]=version;data["device_id"]=deviceId;data["mac"]=deviceId;
  data["api_version"]=1;data["model"]="daikin";data["variant"]=DAIKIN_VARIANT;data["device_id"]=deviceId;data["fw"]=version;data["firmware_version"]=version;
  data["auth"]="bearer";data["password_set"]=currentWebPassword().length()>0;data["auth_required"]=currentWebPassword().length()>0;data["wire_version"]=1;data.createNestedArray("wire_formats").add("msgpack");data["default_wire_format"]="msgpack";
  String body;serializeWireMP(reply,body);return jsonResponse(req,"200 OK",body);
}
static esp_err_t statusHandler(httpd_req_t *req){
  if(!authorized(req))return ESP_OK;
  if(otaActive)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");
  String response;
  bool copied=false;
  for(unsigned attempt=0;attempt<8;++attempt){
    if(businessReadSnapshot.copy(response,true,millis())){copied=true;break;}
    if(attempt+1<8)delay(10);
  }
  if(!copied)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");
  return jsonResponse(req,"200 OK",response);
}
static esp_err_t optionsHandler(httpd_req_t *req){httpd_resp_set_hdr(req,"Access-Control-Allow-Origin","*");httpd_resp_set_hdr(req,"Access-Control-Allow-Methods","GET, POST, PUT, DELETE, OPTIONS");httpd_resp_set_hdr(req,"Access-Control-Allow-Headers","Content-Type, Authorization, Accept, X-IoTCloud-Target-Variant, X-IoTCloud-Confirm");httpd_resp_set_hdr(req,"Access-Control-Allow-Private-Network","true");httpd_resp_set_hdr(req,"Access-Control-Max-Age","600");httpd_resp_set_status(req,"204 No Content");return httpd_resp_send(req,nullptr,0);}

#ifdef IOTCLOUD_HUB
static esp_err_t hubAssetsHandler(httpd_req_t *req){
  String path=req->uri;int query=path.indexOf('?');if(query>=0)path=path.substring(0,query);
  if(path=="/iotcloud"||path=="/iotcloud/")path="/iotcloud/index.html";
  for(const auto &asset:hub_assets)if(path==asset.path){
    httpd_resp_set_type(req,asset.type);httpd_resp_set_hdr(req,"Content-Encoding","gzip");httpd_resp_set_hdr(req,"Cache-Control","no-cache");
    return httpd_resp_send(req,(const char*)asset.data,asset.size);
  }
  httpd_resp_set_status(req,"404 Not Found");return httpd_resp_send(req,nullptr,0);
}
static esp_err_t hubApiHandler(httpd_req_t *req){
  // Allow the device API to be reached through VPNs, routed networks and
  // reverse proxies. Authentication remains mandatory for every private API.
  if(req->method==HTTP_OPTIONS)return optionsHandler(req);
  if(webPending||!webDone)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");
  char host[96]={};
  httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host));
  String hostname=host;int colon=hostname.indexOf(':');if(colon>=0)hostname=hostname.substring(0,colon);
  bool get=req->method==HTTP_GET;
  String path=req->uri;if(path.indexOf('?')>=0)return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\"}");
  if(path=="/api/auth/login"&&req->method==HTTP_POST)return loginHandler(req);
  if(path=="/api/auth/logout"&&req->method==HTTP_POST)return logoutHandler(req);
  if(!authorized(req))return ESP_OK;
  const bool deviceCommand=path.startsWith("/api/hub/devices/");
  if(req->content_len>(deviceCommand?int(LAN_V4_REQUEST_MAX):12288)||req->content_len<0)return jsonResponse(req,"413 Payload Too Large","{\"code\":\"invalid_params\"}");
  if(!get&&req->method!=HTTP_DELETE){char type[64]={};if(httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK||strcmp(type,"application/msgpack"))return jsonResponse(req,"415 Unsupported Media Type","{\"code\":\"invalid_params\"}");}
  String body;if(!body.reserve(req->content_len))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");char buffer[513];int left=req->content_len;
  while(left){int n=httpd_req_recv(req,buffer,min(left,512));if(n<=0)return ESP_FAIL;buffer[n]=0;if(!body.concat(buffer,n))return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");left-=n;}
  // Device commands retain the exact binary contract, including binary values
  // and duplicate-field rejection by the common typed-wire parser.
  if(body.length()&&!deviceCommand){
    // Small configuration edits must work with HAP's fragmented byte heap.
    // Keep the existing cap for large bodies, without reserving it for all.
    DynamicJsonDocument decoded(std::min<size_t>(24576,body.length()*8+512));
    auto error=deserializeMsgPack(decoded,body.c_str(),body.length());
    if(error==DeserializationError::NoMemory)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"busy\"}");
    if(error||!decoded.is<JsonObject>())return jsonResponse(req,"400 Bad Request","{\"code\":\"invalid_params\"}");
    String internal;serializeJson(decoded,internal);body=std::move(internal);
  }
  if(!captureWebAuthorization(req))return ESP_OK;
  hubHttpRequest=iotcloud::HubService::Request(get?"GET":req->method==HTTP_POST?"POST":req->method==HTTP_PUT?"PUT":"DELETE",path.c_str(),std::string(body.c_str(),body.length()),true,hostname.c_str());
  webOperation=3;webDone=false;hubHttpDeferred=false;
  portENTER_CRITICAL(&webMux);webPending=true;portEXIT_CRITICAL(&webMux);
  uint32_t started=millis();while(!webDone){if(uint32_t(millis()-started)>=12000)return jsonResponse(req,"503 Service Unavailable","{\"code\":\"timeout\"}");delay(1);}
  if(!localAuthContextValid(&webAuthContext))return jsonResponse(req,"401 Unauthorized","{\"code\":\"unauthorized\"}");
  const char *status=hubHttpStatus==200?"200 OK":hubHttpStatus==201?"201 Created":hubHttpStatus==202?"202 Accepted":hubHttpStatus==400?"400 Bad Request":hubHttpStatus==401?"401 Unauthorized":hubHttpStatus==403?"403 Forbidden":hubHttpStatus==404?"404 Not Found":hubHttpStatus==405?"405 Method Not Allowed":hubHttpStatus==409?"409 Conflict":hubHttpStatus==429?"429 Too Many Requests":"503 Service Unavailable";
  return jsonResponse(req,status,webResult);
}
static void registerHubHttp(){
  if(!web)return;
  for(auto path:{"/iotcloud","/iotcloud/*"}){httpd_uri_t uri={};uri.uri=path;uri.method=HTTP_GET;uri.handler=hubAssetsHandler;httpd_register_uri_handler(web,&uri);}
  for(auto method:{HTTP_GET,HTTP_POST,HTTP_PUT,HTTP_DELETE,HTTP_OPTIONS}){httpd_uri_t uri={};uri.uri="/api/*";uri.method=method;uri.handler=hubApiHandler;httpd_register_uri_handler(web,&uri);}
}
#endif
