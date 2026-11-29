/* First-install-only weather resource transport. No generic NOR write API. */
static struct {
 uint32_t request=0,session=0,deadline=0,received=0,total=0,crc=0,scanned=0,at=0;
 uint8_t resource=0,code=0;
 bool pending=false,active=false,have=false;
 const char *state="idle";
} screenSense;
static bool screenSenseBusy(){return screenSense.active||screenSense.pending;}
static void screenSenseReceive(const uint8_t *p,size_t n){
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
 if(screenSense.session!=screenBridge.session){
  screenSense.pending=screenSense.active=screenSense.have=false;
  screenSense.state="idle";screenSense.session=screenBridge.session;
 }
 if(screenSense.pending&&(int32_t)(now-screenSense.deadline)>=0){
  screenSense.pending=false;screenSense.state="timeout";
 }
}
static const char *screenSenseCommand(const String &action,JsonObjectConst params,JsonObject out){
 if(action=="screen.sense.receipt.get"){
  // Explicit read-only receipt endpoint. It never allocates a new MCU request.
  if(params.size())return "invalid_params";
  screenSenseGet(out);return "ok";
 }
 if(action=="screen.sense.get"){
  if(params.size()>1 || (params.size()==1 && !params["passive"].is<bool>()))return "invalid_params";
  // Passive receipt polling never allocates a new UART request ID.
  if(!(params["passive"] | false) && (screenBridge.capabilities&SCREEN_CAP_SENSE_INSTALL)&&!screenSense.pending&&
      !screenImage.active&&!screenRecovering&&
      (!screenSense.have||uint32_t(millis()-screenSense.at)>500u))
   screenSenseSend(WP_QUERY,0,nullptr,0);
  screenSenseGet(out);return "ok";
 }
 if(!(screenBridge.capabilities&SCREEN_CAP_SENSE_INSTALL))return "unsupported";
 if(screenSense.pending||screenImage.active||screenRecovering||screenUploadBusy||
    screenFont.active||screenFont.pending||screenWallpaper.active||screenWallpaper.pending)return "busy";
 uint8_t bytes[512];size_t n=0;unsigned op;uint32_t offset=0;
 if(action=="screen.sense.begin"){
  if(params.size()!=2||!params["crc32"].is<uint32_t>()||
     !screenUnbase64(params["header"],bytes,16,n)||n!=16||
     memcmp(bytes,"IOTSNS01",8)||scene_u32(bytes+8)<36||
     scene_u32(bytes+8)>0x100000u||screenSense.active)return "invalid_params";
  screenSense.total=scene_u32(bytes+8);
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
