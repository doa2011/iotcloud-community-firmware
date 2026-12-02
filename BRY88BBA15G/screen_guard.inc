/* Internal boot-flash export runs independently of the UI capability session. */
#include "protocol/guard.h"
struct ScreenGuard {
  bool activation = false;
  bool linkReset = false;
  uint32_t linkResetAt = 0;
  uint32_t exported = 0;
  uint32_t session = 0, sequence = 0, seen = 0, remaining = 0;
  uint32_t inheritedControl = 0, inheritedReset = 0, inheritedClock = 0,
           resetStatus = 0;
  unsigned mode = 0, operation = 0, result = 0;
  uint32_t request = 0, offset = 0, deadline = 0;
  unsigned length = 0;
  uint8_t bytes[SCREEN_BOOT_CHUNK] = {};
  char imageMd5[33] = {};
  uint32_t diagnostic[24] = {}, diagnosticSeen = 0;
  unsigned diagnosticVersion = 0;
  bool hasDiagnostic = false;
  const char *state = "unavailable";
};
static ScreenGuard screenGuard;
/* Per-attempt identity, never a compiled-in firmware allowlist. */
static struct {
  char sourceMd5[33] = {};
  uint8_t targetMd5[16] = {}, targetSha[32] = {};
  uint32_t session = 0, size = 0;
} screenLiveIdentity;
static bool screenLiveIdentityMatches() {
  return screenLiveIdentity.session && screenLiveIdentity.sourceMd5[0] &&
      screenGuard.session == screenLiveIdentity.session &&
      !strcmp(screenGuard.imageMd5, screenLiveIdentity.sourceMd5) &&
      screenImage.size == screenLiveIdentity.size &&
      !memcmp(screenImage.md5, screenLiveIdentity.targetMd5, 16) &&
      !memcmp(screenImage.sha, screenLiveIdentity.targetSha, 32);
}
/* Preparation is separate from the raw UART owner: Guard must remain usable. */
static struct {
  unsigned phase = 0; // 1: wait for held recovery session, 2: wait for NOR Quad ACK
  uint32_t session = 0, request = 0, deadline = 0;
} screenOtaPrepare;
// Bounded volatile trace remains readable after UART loss and install timeout.
static struct {
  struct Entry { const char *event; uint32_t at,session,request,offset; unsigned mode,op,result,stage; } records[16] = {};
  unsigned next=0,count=0;
  bool enabled=false;
} screenOtaTrace;
static void screenOtaTraceMark(const char *event) {
  if(!screenOtaTrace.enabled)return;
  auto &e=screenOtaTrace.records[screenOtaTrace.next++%16];
  e={event,millis(),screenGuard.session,screenGuard.request,screenImage.offset,screenGuard.mode,
     screenGuard.operation,screenGuard.result,screenGuard.hasDiagnostic?screenGuard.diagnostic[1]:0};
  if(screenOtaTrace.count<16)++screenOtaTrace.count;
}
static __attribute__((unused)) void screenOtaTraceGet(JsonObject out) {
  out["state"]=screenImage.state;
  out["error"]=screenOtaErrorText();
  out["live_mode"]=screenImage.live;
  out["last_session"]=screenGuard.session;
  out["last_mode"]=screenGuard.mode;
  out["last_operation"]=screenGuard.operation;
  out["last_request"]=screenGuard.request;
  out["last_result"]=screenGuard.result;
  out["guard_age_ms"]=uint32_t(millis()-screenGuard.seen);
  out["install_session"]=screenImage.installSession;
  if(screenGuard.hasDiagnostic){
    JsonObject d=out.createNestedObject("cached_mcu_diagnostic");
    d["age_ms"]=uint32_t(millis()-screenGuard.diagnosticSeen);
    d["version"]=screenGuard.diagnosticVersion;
    d["stage"]=screenGuard.diagnostic[1];d["previous_stage"]=screenGuard.diagnostic[2];
    d["uptime_ms"]=screenGuard.diagnostic[12];
    JsonArray words=d.createNestedArray("words");
    for(unsigned i=0;i<24;++i)words.add(screenGuard.diagnostic[i]);
  }
  JsonArray records=out.createNestedArray("events");
  for(unsigned i=screenOtaTrace.next-screenOtaTrace.count;i<screenOtaTrace.next;++i){
    const auto &e=screenOtaTrace.records[i%16];
    JsonArray a=records.createNestedArray();
    a.add(e.event);a.add(e.at);a.add(e.session);a.add(e.mode);a.add(e.op);a.add(e.request);a.add(e.result);a.add(e.offset);a.add(e.stage);
  }
}
static bool screenGuardAvailable() {
  return screenGuard.session && uint32_t(millis() - screenGuard.seen) < 15000;
}
/* A staged OTA must retain the original session and selected image. */
static bool screenOtaStageSessionValid() {
  if (!screenGuardAvailable() || !screenGuard.activation ||
      screenGuard.session != screenImage.installSession ||
      !strcmp(screenGuard.state, "pending"))
    return false;
  return screenImage.live ? screenGuard.mode == 0 && screenLiveIdentityMatches()
                          : screenGuard.mode != 0;
}
/* Raw transfer deadline and post-activation deadline are independent.
 * A Guard ACK only acknowledges the install request, not a new boot. */
static bool screenInstallPending() {
  return !strcmp(screenImage.state, "installing") ||
         !strcmp(screenImage.state, "factory_installing");
}
/* Hold the ESP32 APB/UART power lease until the new MCU session is verified. */
static bool screenOtaPowerLeaseActive() {
  return screenOtaPrepare.phase || screenImage.active || screenInstallPending() ||
         !strcmp(screenImage.state,"staged_verified");
}
static bool screenInstallConfirm() {
  if (!screenInstallPending() || !screenGuardAvailable() || screenGuard.mode ||
      screenGuard.session == screenImage.installSession ||
      !screenGuard.imageMd5[0] ||
      screenHex(screenImage.md5, 16) != screenGuard.imageMd5)
    return false;
  screenOtaTraceMark("boot_confirmed");
  screenImage.state = "installed";
  return true;
}
static const char *screenInstallPoll(uint32_t now) {
  if (!screenInstallPending()) return nullptr;
  if (screenInstallConfirm()) {
    invalidateBusinessStatusCache();
    return nullptr;
  }
  if (screenOtaErrorText()[0]) {
    screenImage.state = "install_failed";
    invalidateBusinessStatusCache();
    return nullptr;
  }
  if (screenGuard.session == screenImage.installSession &&
      screenGuard.operation == GUARD_INSTALL &&
      !strcmp(screenGuard.state, "mcu_rejected")) {
    screenImage.state = "install_failed";
    invalidateBusinessStatusCache();
    return "install_rejected";
  }
  if ((int32_t)(now - screenImage.deadline) >= 0) {
    screenOtaTraceMark("install_boot_timeout");
    screenImage.state = "timeout";
    invalidateBusinessStatusCache();
    return "install_boot_timeout";
  }
  return nullptr;
}
/* The MCU's legacy factory owner only asks mac? once, and suppresses
 * both snapshots and capability offers until have_mac && configured.
 * That request may be lost while the preceding OTA still owns UART.
 * Replay only the real local adapter identity on normal Guard recovery,
 * followed by the existing extension reset; never touch NOR or reset MCU. */
static bool screenBusinessLinkRecover() {
  const char *id=deviceId.c_str();
  char mac[13];
  if(deviceId.length()!=12)return false;
  bool nonzero=false;
  for(unsigned i=0;i<12;i++){
    char c=id[i];
    if(c>='a'&&c<='f')c-=('a'-'A');
    if(!((c>='0'&&c<='9')||(c>='A'&&c<='F')))return false;
    mac[i]=c;nonzero|=c!='0';
  }
  if(!nonzero)return false;
  mac[12]=0;
  char wire[64];
  int n=snprintf(wire,sizeof(wire),"\r\n+mac:%s\r\n+screen_link_reset:1\r\n",mac);
  return n>0&&size_t(n)<sizeof(wire)&&screenSend(String(wire));
}
static bool screenGuardAnnounce(const String &arg) {
  unsigned version, session, sequence, mode, remaining, control, reset, clock, status;
  char extra;
  if (sscanf(arg.c_str(), "%u %8x %u %u %u %8x %8x %8x %8x%c", &version, &session,
             &sequence, &mode, &remaining, &control, &reset, &clock, &status,
             &extra) != 9 || version != 3 || !session || mode > 3 || remaining > 30000)
    return true;
  bool changed = session != screenGuard.session || mode != screenGuard.mode ||
                 !screenGuardAvailable();
  if (session != screenGuard.session) {
    screenGuard = {};
    screenGuard.session = session;
    screenGuard.state = "ready";
  }
  screenGuard.sequence = max(screenGuard.sequence, (uint32_t)sequence);
  screenGuard.seen = millis();
  screenGuard.mode = mode;
  screenGuard.activation = true;
  screenGuard.remaining = remaining;
  screenGuard.inheritedControl = control;
  screenGuard.inheritedReset = reset;
  screenGuard.inheritedClock = clock;
  screenGuard.resetStatus = status;
  screenRecovering = mode != 0;
  if(changed && screenOtaPowerLeaseActive())screenOtaTraceMark("guard_announce");
  // A normal Guard announcement can precede install confirmation. Business
  // replies are still blocked by the OTA lease then, so do not consume the
  // link-reset attempt until that lease is released. Retry a missed handshake
  // at bounded intervals, stopping as soon as capabilities are established.
  if (!mode && !screenOtaPowerLeaseActive()) {
    if (screenBridge.extended) {
      screenGuard.linkReset = true;
      screenGuard.linkResetAt = millis();
    } else if (!screenGuard.linkReset ||
               uint32_t(millis() - screenGuard.linkResetAt) >= 5000) {
      if (screenBusinessLinkRecover()) {
        screenGuard.linkReset = true;
        screenGuard.linkResetAt = millis();
        screenOtaTraceMark("business_link_reset");
      }
    }
  }
  // The MCU repeats this heartbeat every five seconds. Keep the leased
  // publication readable unless its session or recovery state changed.
  if (changed)
    invalidateBusinessStatusCache();
  else
    requestBusinessStatusRefresh();
  return true;
}
static bool screenGuardImageAnnounce(const String &arg) {
  if (arg.length() == 34 && arg.startsWith("1 ")) {
    bool ok = true;
    for (unsigned i = 2; i < 34; i++) {
      char c = arg.c_str()[i];
      ok = ok && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    }
    if (ok) {
      bool changed = strcmp(screenGuard.imageMd5, arg.c_str() + 2);
      memcpy(screenGuard.imageMd5, arg.c_str() + 2, 32);
      screenGuard.imageMd5[32] = 0;
      if (screenInstallConfirm()) changed = true;
      if (changed)
        invalidateBusinessStatusCache();
    }
  }
  return true;
}
static bool screenGuardLine(const uint8_t *p, size_t n) {
  uint8_t reply[11 + SCREEN_BOOT_CHUNK];
  size_t size = sizeof(reply);
  uint32_t session, sequence;
  if (!screenGuard.session || !screen_link_decode((const char *)p, n, &session,
          &sequence, reply, &size) || session != screenGuard.session || !size)
    return false;
  if (reply[0] == SCREEN_GUARD_DIAGNOSTIC) {
    if (((size == SCREEN_GUARD_DIAGNOSTIC_V3_BYTES && reply[1] == 3) ||
         (size == SCREEN_GUARD_DIAGNOSTIC_V4_BYTES && reply[1] == 4)) &&
        scene_u32(reply + 2) <= 6 && scene_u32(reply + 6) >= 1 &&
        scene_u32(reply + 6) <= 19) {
      for (unsigned i = 0; i < 24; i++)
        screenGuard.diagnostic[i] = i < (size - 2) / 4 ?
            scene_u32(reply + 2 + i * 4) : 0;
      screenGuard.diagnosticVersion = reply[1];
      screenGuard.hasDiagnostic = true;
      screenGuard.diagnosticSeen = millis();
      requestBusinessStatusRefresh();
    }
    return true;
  }
  if (reply[0] != SCREEN_GUARD_REPLY)
    return false;
  if (strcmp(screenGuard.state, "pending") || sequence != screenGuard.request)
    return true;
  if (size < 11 || reply[1] != screenGuard.operation ||
      scene_u32(reply + 3) != screenGuard.offset ||
      scene_u32(reply + 7) != SCREEN_BOOT_BYTES || reply[2] > GUARD_IO ||
      (reply[2] == GUARD_OK &&
       size != 11 + (screenGuard.operation == GUARD_READ_BOOT ? screenGuard.length : 0)) ||
      (reply[2] != GUARD_OK && size != 11)) {
    screenGuard.state = "invalid_response";
  } else {
    screenGuard.result = reply[2];
    screenGuard.state = reply[2] == GUARD_OK ? "complete" : "mcu_rejected";
    if (reply[2] == GUARD_OK && screenGuard.operation == GUARD_READ_BOOT) {
      memcpy(screenGuard.bytes, reply + 11, screenGuard.length);
      if (screenGuard.offset == screenGuard.exported)
        screenGuard.exported += screenGuard.length;
    }
  }
  if(screenOtaPowerLeaseActive())screenOtaTraceMark("guard_reply");
  invalidateBusinessStatusCache();
  return true;
}
static const char *screenGuardRequest(unsigned op, uint32_t offset, unsigned n,
                                       JsonObject data) {
  if (!screenGuardAvailable())
    return "not_supported";
  if (screenJpegBusy.load() || screenImage.active || !strcmp(screenGuard.state, "pending"))
    return "busy";
  if (screenGuard.sequence == UINT32_MAX)
    return "not_ready";
  uint8_t p[8] = {SCREEN_GUARD_REQUEST, (uint8_t)op};
  scene_put32(p + 2, offset);
  p[6] = n;
  p[7] = n >> 8;
  char wire[64];
  uint32_t request = ++screenGuard.sequence;
  size_t used = screen_link_encode(wire, sizeof(wire), screenGuard.session,
                                   request, p, sizeof(p));
  if (!used || screenUartWrite((const uint8_t *)wire, used) != used)
    return "busy";
  screenGuard.operation = op;
  screenGuard.offset = offset;
  screenGuard.length = n;
  screenGuard.request = request;
  screenGuard.state = "pending";
  /* Installation rehashes the full NOR through bounded GPIO SPI. */
  screenGuard.deadline = millis() + (op == GUARD_INSTALL ? 180000 : 3000);
  data["request"] = request;
  data["session"] = screenGuard.session;
  return "accepted";
}
static const char *screenRecoveryRestart(JsonObjectConst params, JsonObject data) {
  if(params.size())return "invalid_params";
  // Guard remains the MCU's reset owner after normal startup as well as in
  // its maintenance window. Do not require a nonzero recovery mode: mode 0
  // is the ordinary running state and supports an authenticated screen-only
  // restart without toggling the AM1008L module-enable pin.
  if(!screenGuardAvailable() || !screenGuard.activation)
    return "not_ready";
  if(screenOtaPowerLeaseActive())return "busy";
  const char *result=screenGuardRequest(GUARD_RESTART,0,0,data);
  if(!strcmp(result,"accepted"))screenOtaTraceMark("recovery_restart_requested");
  return result;
}

static void screenGuardStatus(JsonObject data, bool bytes, bool detail = false) {
  data["available"] = screenGuardAvailable();
  data["diagnostic_max_version"] = 4;
  data["session"] = screenGuard.session;
  data["mode"] = !screenGuardAvailable() ? "unavailable" : screenGuard.mode == 0 ? "normal" : screenGuard.mode == 1 ? "window" : screenGuard.mode == 2 ? "held" : "fault_recovery";
  uint32_t age = millis() - screenGuard.seen;
  data["window_ms"] = screenGuardAvailable() && screenGuard.remaining > age ? screenGuard.remaining - age : 0;
  data["ota_activation"] = screenGuardAvailable() && screenGuard.activation;
  data["boot_exported"] = screenGuard.exported;
  data["image_md5"] = screenGuard.imageMd5;
  data["state"] = screenGuard.state;
  data["request"] = screenGuard.request;
  data["result"] = screenGuard.result;
  data["offset"] = screenGuard.offset;
  data["total"] = SCREEN_BOOT_BYTES;
  JsonObject wdt = data.createNestedObject("inherited_wdt");
  wdt["control"] = screenGuard.inheritedControl;
  wdt["reset_value"] = screenGuard.inheritedReset;
  wdt["clock_select"] = screenGuard.inheritedClock;
  wdt["reset_status"] = screenGuard.resetStatus;
  JsonObject diag = data.createNestedObject("diagnostic");
  bool present = screenGuardAvailable() && screenGuard.hasDiagnostic &&
      uint32_t(millis() - screenGuard.diagnosticSeen) < 15000;
  diag["available"] = present;
  if (present) {
    static const char *const names[] = {"reason", "stage", "previous_stage",
      "ipsr", "cfsr", "hfsr", "mmfar", "bfar", "exception_lr",
      "exception_msp", "rtc_status", "sdram_error", "uptime_ms",
      "fault_pc", "stacked_lr", "stacked_xpsr", "control_actual",
      "control_expected", "control_address", "sensor_step",
      "hardware_rx_overruns", "ring_dropped_bytes", "rx_loss_resets", "last_rx_loss_ms"};
    diag["version"] = screenGuard.diagnosticVersion;
    unsigned count = detail && screenGuard.diagnosticVersion == 4 ? 24u : 20u;
    for (unsigned i = 0; i < count; i++)
      diag[names[i]] = screenGuard.diagnostic[i];
  }
  if (bytes && screenGuard.operation == GUARD_READ_BOOT &&
      !strcmp(screenGuard.state, "complete")) {
    data["length"] = screenGuard.length;
    data["bytes"] = screenBase64(screenGuard.bytes, screenGuard.length);
    data["crc32"] = scene_crc32(screenGuard.bytes, screenGuard.length);
  }
}
