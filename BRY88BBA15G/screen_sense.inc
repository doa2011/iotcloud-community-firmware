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
