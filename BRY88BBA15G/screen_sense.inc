
/* Weather renderer controls are persisted with the existing screen settings.
 * The MCU keeps only runtime telemetry; ESP32 replays config on each link session. */
static struct {
 uint32_t request=0,session=0,deadline=0,retry_at=0,at=0;
 uint32_t draw_calls=0,draw_total_us=0,draw_max_us=0,draw_pixels=0,frames=0;
 uint16_t effective_interval_ms=0,actual_fps_x10=0;uint8_t active_particles=0;
 uint8_t code=0,applied_mode=SCREEN_WEATHER_PERFORMANCE_AUTO,applied_complexity=SCREEN_WEATHER_COMPLEXITY_BALANCED;
 uint16_t applied_interval_ms=50;
 bool pending=false,have=false,dirty=true,applied=false,cycle=false;
 const char *state="idle";
} screenWeatherPerf;
static void screenWeatherPerfConfig(uint8_t &mode,uint8_t &complexity,uint16_t &interval){
 JsonObjectConst c=screenSavedSettings["weather_performance"].as<JsonObjectConst>();
 unsigned m=c["mode"]|0u,q=c["complexity"]|1u,t=c["interval_ms"]|50u;
 if(m>1||q>2||t<33||t>100){m=0;q=1;t=50;}
 mode=(uint8_t)m;complexity=(uint8_t)q;interval=(uint16_t)t;
}
static unsigned weatherPlay(){
 unsigned v=screenSavedSettings["weather_performance"]["play_seconds"]|15u;
 return v>=1&&v<=255?v:15u;
}
static unsigned weatherQuiet(){
 unsigned v=screenSavedSettings["weather_performance"]["quiet_minutes"]|5u;
 return v<=255?v:5u;
}
static void screenWeatherPerfGet(JsonObject out){
 uint8_t mode,complexity;uint16_t interval;screenWeatherPerfConfig(mode,complexity,interval);
 bool supported=(screenBridge.capabilities&SCREEN_CAP_WEATHER_PERFORMANCE)!=0;
 bool available=screenWeatherPerf.have&&screenWeatherPerf.session==screenBridge.session;
 out["supported"]=supported;out["available"]=available;out["state"]=supported?screenWeatherPerf.state:"unsupported";
 out["session"]=screenWeatherPerf.session;out["request"]=screenWeatherPerf.request;
 out["mode"]=mode;out["complexity"]=complexity;out["interval_ms"]=interval;
 out["applied"]=available&&screenWeatherPerf.applied;
 out["cycle_supported"]=supported&&available&&screenWeatherPerf.cycle;
 out["play_seconds"]=weatherPlay();out["quiet_minutes"]=weatherQuiet();
 out["mcu_mode"]=available?screenWeatherPerf.applied_mode:0;
 out["mcu_complexity"]=available?screenWeatherPerf.applied_complexity:0;
 out["mcu_interval_ms"]=available?screenWeatherPerf.applied_interval_ms:0;
 out["effective_interval_ms"]=available?screenWeatherPerf.effective_interval_ms:0;
 out["draw_calls"]=available?screenWeatherPerf.draw_calls:0;
 out["draw_total_us"]=available?screenWeatherPerf.draw_total_us:0;
 out["draw_max_us"]=available?screenWeatherPerf.draw_max_us:0;
 out["draw_pixels"]=available?screenWeatherPerf.draw_pixels:0;
 out["actual_fps_x10"]=available?screenWeatherPerf.actual_fps_x10:0;
 out["active_particles"]=available?screenWeatherPerf.active_particles:0;
 out["frames"]=available?screenWeatherPerf.frames:0;
}
static bool screenWeatherPerfSend(unsigned op){
 if(!(screenBridge.capabilities&SCREEN_CAP_WEATHER_PERFORMANCE))return false;
 uint8_t mode=0,complexity=0;uint16_t interval=0;
 if(op==SCREEN_WEATHER_PERFORMANCE_SET)screenWeatherPerfConfig(mode,complexity,interval);
 uint8_t p[SCREEN_WEATHER_PERFORMANCE_REQUEST_BYTES+2]={SCREEN_MSG_WEATHER_PERFORMANCE,1,(uint8_t)op,mode,complexity,(uint8_t)interval,(uint8_t)(interval>>8),0};
 if(!++screenWeatherPerf.request)++screenWeatherPerf.request;
 scene_put32(p+8,screenWeatherPerf.request);
 bool extended=screenWeatherPerf.have&&screenWeatherPerf.cycle&&screenWeatherPerf.session==screenBridge.session&&op==SCREEN_WEATHER_PERFORMANCE_SET;
 if(extended){p[12]=(uint8_t)weatherPlay();p[13]=(uint8_t)weatherQuiet();}
 if(!bry_bridge_send(&screenBridge,p,extended?sizeof(p):SCREEN_WEATHER_PERFORMANCE_REQUEST_BYTES,SCREEN_CAP_WEATHER_PERFORMANCE))return false;
 screenWeatherPerf.session=screenBridge.session;screenWeatherPerf.pending=true;
 screenWeatherPerf.deadline=millis()+5000;screenWeatherPerf.state="pending";screenWeatherPerf.dirty=false;
 if(op==SCREEN_WEATHER_PERFORMANCE_SET)screenWeatherPerf.applied=false;
 return true;
}
static void screenWeatherPerfReceive(const uint8_t *p,size_t n){
 if(n!=SCREEN_WEATHER_PERFORMANCE_STATUS_BYTES||p[0]!=SCREEN_MSG_WEATHER_PERFORMANCE_STATUS||
    p[1]!=1||p[2]>1||!screenWeatherPerf.pending||
    scene_u32(p+12)!=screenWeatherPerf.request||screenWeatherPerf.session!=screenBridge.session)return;
 screenWeatherPerf.pending=false;screenWeatherPerf.have=true;screenWeatherPerf.at=millis();
 screenWeatherPerf.code=p[2];
 screenWeatherPerf.applied_mode=p[3];screenWeatherPerf.applied_complexity=p[4];
 screenWeatherPerf.applied_interval_ms=(uint16_t)(p[5]|(uint16_t)p[6]<<8);
 screenWeatherPerf.effective_interval_ms=(uint16_t)(p[7]|(uint16_t)p[8]<<8);
 uint8_t wanted_mode,wanted_complexity;uint16_t wanted_interval;
 screenWeatherPerfConfig(wanted_mode,wanted_complexity,wanted_interval);
 screenWeatherPerf.cycle=p[9]==0xc1;
 bool matches=(!screenWeatherPerf.cycle||(p[10]==weatherPlay()&&p[11]==weatherQuiet()))&&screenWeatherPerf.applied_mode==wanted_mode&&
              screenWeatherPerf.applied_complexity==wanted_complexity&&
              screenWeatherPerf.applied_interval_ms==wanted_interval;
 if(p[2]){
  screenWeatherPerf.state="mcu_rejected";screenWeatherPerf.applied=false;screenWeatherPerf.dirty=false;
 }else if(matches){
  screenWeatherPerf.state="complete";screenWeatherPerf.applied=true;screenWeatherPerf.dirty=false;
 }else{
  /* An older in-flight SET/GET may finish after the user changes settings.
   * Its ACK must not clear the newer desired configuration. Retry the latest
   * persisted values once this stale request has been retired. */
  screenWeatherPerf.state="syncing";screenWeatherPerf.applied=false;
  screenWeatherPerf.dirty=true;screenWeatherPerf.retry_at=millis()+100;
 }
 screenWeatherPerf.draw_calls=scene_u32(p+16);screenWeatherPerf.draw_total_us=scene_u32(p+20);
 screenWeatherPerf.draw_max_us=scene_u32(p+24);screenWeatherPerf.draw_pixels=scene_u32(p+28);
 screenWeatherPerf.actual_fps_x10=(uint16_t)(p[32]|(uint16_t)p[33]<<8);screenWeatherPerf.active_particles=p[34];screenWeatherPerf.frames=scene_u32(p+36);
 invalidateBusinessStatusCache();
}
static void screenWeatherPerfPoll(uint32_t now){
 if(screenWeatherPerf.session!=screenBridge.session){
  screenWeatherPerf.session=screenBridge.session;screenWeatherPerf.pending=false;
  screenWeatherPerf.have=false;screenWeatherPerf.applied=false;screenWeatherPerf.dirty=true;screenWeatherPerf.retry_at=now;
  screenWeatherPerf.state="syncing";
 }
 if(!(screenBridge.capabilities&SCREEN_CAP_WEATHER_PERFORMANCE)){screenWeatherPerf.state="unsupported";return;}
 if(screenWeatherPerf.pending&&(int32_t)(now-screenWeatherPerf.deadline)>=0){
  screenWeatherPerf.pending=false;screenWeatherPerf.applied=false;screenWeatherPerf.dirty=true;screenWeatherPerf.retry_at=now+1000;
  screenWeatherPerf.state="timeout";invalidateBusinessStatusCache();
 }
 bool refresh_due=screenWeatherPerf.dirty||
    (screenWeatherPerf.have&&(uint32_t)(now-screenWeatherPerf.at)>=1000u);
 if(!refresh_due||screenWeatherPerf.pending||
    (int32_t)(now-screenWeatherPerf.retry_at)<0||screenSenseBusy()||
    screenFontBusy()||screenWallpaper.active||screenWallpaper.pending||
    screenOtaPowerLeaseActive()||screenRecovering||screenUploadBusy)return;
 unsigned op=screenWeatherPerf.dirty?SCREEN_WEATHER_PERFORMANCE_SET:SCREEN_WEATHER_PERFORMANCE_GET;
 if(!screenWeatherPerfSend(op)){
  screenWeatherPerf.state="queued";screenWeatherPerf.retry_at=now+500;
 }
}
static const char *screenWeatherPerfCommand(const String &action,JsonObjectConst params,JsonObject out){
 if(action=="screen.weather.performance.get"){
  if(params.size())return "invalid_params";
  screenWeatherPerfPoll(millis());screenWeatherPerfGet(out);return "ok";
 }
 if(action!="screen.weather.performance.set")return "unknown_action";
 bool timing=params.size()==5;
 if(timing&&(!params["play_seconds"].is<unsigned>()||!params["quiet_minutes"].is<unsigned>()||
    params["play_seconds"].as<unsigned>()<1||params["play_seconds"].as<unsigned>()>255||
    params["quiet_minutes"].as<unsigned>()>255))return "invalid_params";
 if((!timing&&params.size()!=3)||
    !params["mode"].is<unsigned>()||!params["complexity"].is<unsigned>()||
    !params["interval_ms"].is<unsigned>())return "invalid_params";
 unsigned mode=params["mode"],complexity=params["complexity"],interval=params["interval_ms"];
 if(mode>1||complexity>2||interval<33||interval>100)return "invalid_params";
 DynamicJsonDocument previous(screenSavedSettings.capacity());
 if(!previous.capacity()||!previous.set(screenSavedSettings))return "busy";
 if(timing){
  screenSavedSettings["weather_performance"]["play_seconds"]=params["play_seconds"].as<unsigned>();
  screenSavedSettings["weather_performance"]["quiet_minutes"]=params["quiet_minutes"].as<unsigned>();
 }
 screenSavedSettings["weather_performance"]["mode"]=mode;
 screenSavedSettings["weather_performance"]["complexity"]=complexity;
 screenSavedSettings["weather_performance"]["interval_ms"]=interval;
 if(screenSavedSettings.overflowed()||!screenSave()){
  screenSavedSettings.set(previous);
  return "storage_error";
 }
 screenWeatherPerf.applied=false;screenWeatherPerf.dirty=true;
 screenWeatherPerf.state="syncing";screenWeatherPerf.retry_at=millis();
 screenWeatherPerfPoll(millis());screenWeatherPerfGet(out);return "ok";
}

/* Weather resource transport. Explicit replacement uses begin offset=1;
 * MCU owns NOR range/ownership checks. No generic NOR write API. */
static struct {
 uint32_t request=0,session=0,deadline=0,received=0,total=0,crc=0,scanned=0,at=0;
 uint8_t resource=0,code=0;
 bool pending=false,active=false,have=false;
 const char *state="idle";
} screenSense;
/* Version 2 preview messages have independent receipts from NOR installer. */
static struct {
 uint32_t request=0,session=0,deadline=0,at=0,remaining=0;
 uint32_t bank=0,entries=0,bytes=0,hits=0,misses=0,errors=0,draws=0,tracks=0;
 uint8_t mode=0,code=0;
 bool pending=false,have=false;
 const char *state="idle";
} screenSensePreview;
static void screenSensePreviewGet(JsonObject out){
 out["supported"]=screenSensePreview.have&&screenSensePreview.session==screenBridge.session;
 out["state"]=screenSensePreview.state;
 out["session"]=screenSensePreview.session;out["request"]=screenSensePreview.request;
 out["code"]=screenSensePreview.code;out["mode"]=screenSensePreview.mode;
 uint32_t age=millis()-screenSensePreview.at;
 out["remaining_ms"]=age<screenSensePreview.remaining?screenSensePreview.remaining-age:0;
 out["age_ms"]=age;
 out["bank_state"]=screenSensePreview.bank;out["entries"]=screenSensePreview.entries;
 out["cache_bytes"]=screenSensePreview.bytes;out["cache_capacity"]=16384;
 out["hits"]=screenSensePreview.hits;out["misses"]=screenSensePreview.misses;
 out["errors"]=screenSensePreview.errors;out["draw_calls"]=screenSensePreview.draws;
 out["tracks"]=screenSensePreview.tracks;
}
static bool screenSensePreviewSend(unsigned op,unsigned mode){
 uint8_t p[12]={0x39,2,(uint8_t)op};
 if(!++screenSensePreview.request)++screenSensePreview.request;
 scene_put32(p+4,screenSensePreview.request);scene_put32(p+8,mode);
 if(!bry_bridge_send(&screenBridge,p,sizeof(p),SCREEN_CAP_SENSE_INSTALL))return false;
 screenSensePreview.session=screenBridge.session;screenSensePreview.pending=true;
 screenSensePreview.deadline=millis()+5000;screenSensePreview.state="pending";
 return true;
}
static void screenSensePreviewReceive(const uint8_t *p,size_t n){
 if(n!=44||p[1]!=2||p[2]>1||p[3]>8||!screenSensePreview.pending||
    scene_u32(p+4)!=screenSensePreview.request||screenSensePreview.session!=screenBridge.session)return;
 screenSensePreview.pending=false;screenSensePreview.have=true;screenSensePreview.at=millis();
 screenSensePreview.code=p[2];screenSensePreview.mode=p[3];
 screenSensePreview.state=p[2]?"mcu_rejected":"complete";
 screenSensePreview.remaining=scene_u32(p+8);screenSensePreview.bank=scene_u32(p+12);
 screenSensePreview.entries=scene_u32(p+16);screenSensePreview.bytes=scene_u32(p+20);
 screenSensePreview.hits=scene_u32(p+24);screenSensePreview.misses=scene_u32(p+28);
 screenSensePreview.errors=scene_u32(p+32);screenSensePreview.draws=scene_u32(p+36);
 screenSensePreview.tracks=scene_u32(p+40);
 invalidateBusinessStatusCache();
}
static bool screenSenseBusy(){return screenSense.active||screenSense.pending;}
static void screenSenseReceive(const uint8_t *p,size_t n){
 if(n>=2&&p[1]==2){screenSensePreviewReceive(p,n);return;}
 if(n!=20||p[1]!=1||p[2]>1||p[3]>7||scene_u32(p+4)!=screenSense.request||
    screenSense.session!=screenBridge.session)return;
 screenSense.pending=false;screenSense.have=true;screenSense.code=p[2];
 screenSense.state=p[2]?"mcu_rejected":"complete";screenSense.resource=p[3];
 screenSense.active=p[3]>=6;screenSense.received=scene_u32(p+8);
 screenSense.crc=scene_u32(p+12);screenSense.scanned=scene_u32(p+16);screenSense.at=millis();
 invalidateBusinessStatusCache();
}
static bool screenSenseSend(unsigned op,uint32_t offset,const uint8_t *bytes,size_t n){
 uint8_t p[524]={0x39,1,(uint8_t)op};
 if(n>512)return false;
 if(!++screenSense.request)++screenSense.request;
 scene_put32(p+4,screenSense.request);scene_put32(p+8,offset);
 if(n)memcpy(p+12,bytes,n);
 if(!bry_bridge_send(&screenBridge,p,n+12,SCREEN_CAP_SENSE_INSTALL))return false;
 screenSense.session=screenBridge.session;screenSense.pending=true;
 screenSense.deadline=millis()+20000;screenSense.state="pending";
 return true;
}
static void screenSenseGet(JsonObject out){
 out["supported"]=bool(screenBridge.capabilities&SCREEN_CAP_SENSE_INSTALL);
 out["available"]=screenSense.have&&screenSense.session==screenBridge.session;
 out["session"]=screenSense.session;out["request"]=screenSense.request;
 out["state"]=screenSense.state;out["code"]=screenSense.code;
 out["resource_state"]=screenSense.resource;out["active"]=screenSense.active;
 out["received"]=screenSense.received;out["total"]=screenSense.total;
 out["crc"]=screenSense.crc;out["scanned"]=screenSense.scanned;
}
static void screenSensePoll(uint32_t now){
 if(screenSensePreview.session!=screenBridge.session){
  screenSensePreview={};screenSensePreview.session=screenBridge.session;
 }
 if(screenSensePreview.pending&&(int32_t)(now-screenSensePreview.deadline)>=0){
  screenSensePreview.pending=false;screenSensePreview.state="timeout";
 }
 if(screenSense.session!=screenBridge.session){
  screenSense.pending=screenSense.active=screenSense.have=false;
  screenSense.state="idle";screenSense.session=screenBridge.session;
 }
 if(screenSense.pending&&(int32_t)(now-screenSense.deadline)>=0){
  screenSense.pending=false;screenSense.state="timeout";
 }
}
static const char *screenSenseCommand(const String &action,JsonObjectConst params,JsonObject out){
 if(action=="screen.sense.preview.receipt.get"||action=="screen.sense.preview.get"||
    action=="screen.sense.preview.start"||action=="screen.sense.preview.stop"){
  if(action=="screen.sense.preview.receipt.get"){
   if(params.size())return "invalid_params";
   screenSensePreviewGet(out);return "ok";
  }
  if(!(screenBridge.capabilities&SCREEN_CAP_SENSE_INSTALL))return "unsupported";
  if(screenSensePreview.pending||screenSenseBusy()||screenOtaPowerLeaseActive()||screenRecovering||
     screenUploadBusy||screenFont.active||screenFont.pending||screenWallpaper.active||screenWallpaper.pending)return "busy";
  unsigned op=0,mode=0;
  if(action=="screen.sense.preview.start"){
   if(params.size()!=1||!params["mode"].is<unsigned>())return "invalid_params";
   mode=params["mode"].as<unsigned>();if(mode<1||mode>8)return "invalid_params";
   if(!screenSensePreview.have||screenSensePreview.session!=screenBridge.session)return "not_ready";
   op=1;
  }else if(action=="screen.sense.preview.stop"){
   if(params.size())return "invalid_params";
   op=2;
  }else if(action=="screen.sense.preview.get"){
   if(params.size())return "invalid_params";
  }else return "unknown_action";
  if(!screenSensePreviewSend(op,mode))return "busy";
  screenSensePreviewGet(out);return "ok";
 }
 if(action=="screen.sense.receipt.get"){
  // Explicit read-only receipt endpoint. It never allocates a new MCU request.
  if(params.size())return "invalid_params";
  screenSenseGet(out);return "ok";
 }
 if(action=="screen.sense.get"){
  if(params.size()>1 || (params.size()==1 && !params["passive"].is<bool>()))return "invalid_params";
  // Passive receipt polling never allocates a new UART request ID.
  if(!(params["passive"] | false) && (screenBridge.capabilities&SCREEN_CAP_SENSE_INSTALL)&&!screenSense.pending&&
      !screenOtaPowerLeaseActive()&&!screenRecovering&&
      (!screenSense.have||uint32_t(millis()-screenSense.at)>500u))
   screenSenseSend(WP_QUERY,0,nullptr,0);
  screenSenseGet(out);return "ok";
 }
 if(!(screenBridge.capabilities&SCREEN_CAP_SENSE_INSTALL))return "unsupported";
 if(screenSense.pending||screenOtaPowerLeaseActive()||screenRecovering||screenUploadBusy||
    screenFont.active||screenFont.pending||screenWallpaper.active||screenWallpaper.pending)return "busy";
 uint8_t bytes[512];size_t n=0;unsigned op;uint32_t offset=0;
 if(action=="screen.sense.begin"){
  const bool replace=params.containsKey("replace");
  if(params.size()!=(replace?3u:2u)||!params["crc32"].is<uint32_t>()||
     (replace&&(!params["replace"].is<unsigned>()||params["replace"].as<unsigned>()!=1))||
     !screenUnbase64(params["header"],bytes,16,n)||n!=16||
     memcmp(bytes,"IOTSNS01",8)||scene_u32(bytes+8)<36||
     scene_u32(bytes+8)>(replace?0xff000u:0x100000u)||screenSense.active)return "invalid_params";
  screenSense.total=scene_u32(bytes+8);offset=replace?1u:0u;
  scene_put32(bytes+16,params["crc32"].as<uint32_t>());n=20;op=WP_BEGIN;
 }else if(action=="screen.sense.chunk"){
  if(params.size()!=2||!params["offset"].is<uint32_t>()||
     !screenUnbase64(params["bytes"],bytes,sizeof(bytes),n)||!n||
     !screenSense.active||screenSense.resource!=6)return "invalid_params";
  offset=params["offset"];
  if(offset!=screenSense.received||offset>screenSense.total||n>screenSense.total-offset)return "invalid_params";
  op=WP_CHUNK;
 }else if(action=="screen.sense.commit"||action=="screen.sense.cancel"){
  if(params.size())return "invalid_params";
  op=action.endsWith("commit")?WP_COMMIT:WP_CANCEL;
  if(op==WP_COMMIT&&(!screenSense.active||screenSense.resource!=6||
     screenSense.received!=screenSense.total))return "invalid_params";
 }else return "unknown_action";
 if(!screenSenseSend(op,offset,bytes,n))return "busy";
 screenSenseGet(out);return "ok";
}
