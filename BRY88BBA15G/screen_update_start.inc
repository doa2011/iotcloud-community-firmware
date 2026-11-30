/* Start the shared UART owner after validating the explicit installation path.
 * Normal application sessions enter maintenance in place: no pre-OTA reset,
 * no early-recovery SDRAM window. Recovery sessions retain the guarded NOR path. */
static const char *screenUpdateStart(JsonObjectConst params) {
  String mode = params["mode"] | "";
  bool bootstrap = mode == "factory-bootstrap";
  if ((mode != "stage" && !bootstrap) ||
      !screenFields(params, "|mode||sha256|") ||
      params.size() != (bootstrap ? 2u : 1u))
    return "invalid_params";
  if (screenJpegBusy.load() || screenUploadBusy || screenWallpaper.active ||
      screenWallpaper.pending || screenFontBusy())
    return "busy";
  screenImportArtifact();
  if (!screenImage.valid)
    return "not_ready";
  if (screenOtaPowerLeaseActive())
    return "busy";
  if (bootstrap) {
    if (screenGuardAvailable() ||
        !params["sha256"].is<const char *>() ||
        String(params["sha256"].as<const char *>()) != screenHex(screenImage.sha, 32))
      return "invalid_firmware";
  } else if (!screenGuardAvailable() || !screenGuard.activation)
    return "not_ready";
  if (!bootstrap && !strcmp(screenGuard.state, "pending"))
    return "busy";
  if (!screenStoreMutex || xSemaphoreTake(screenStoreMutex, 0) != pdTRUE)
    return "busy";
  if (!screenImageVerify()) {
    xSemaphoreGive(screenStoreMutex);
    return "invalid_firmware";
  }

  /* Every community OTA uses the proven minimal maintenance environment.
   * A normal application first resets into held recovery (mode 3), then ACKs
   * SFC Quad. An MCU already in recovery only needs the Quad ACK. */
  const bool prepare = !bootstrap;
  const bool resetFirst = prepare && screenGuard.mode == 0;
  portENTER_CRITICAL(&screenImageMux);
  screenImage.active = !prepare;
  screenImage.live = false;
  if (prepare)
    screenOtaPrepare.phase = resetFirst ? 1 : 2;
  // Delayed business replies must not interleave with factory raw blocks.
  while (screenHead != screenTail) {
    screenQueue[screenHead].wire = "";
    screenHead = (screenHead + 1) % 12;
  }
  portEXIT_CRITICAL(&screenImageMux);
  xSemaphoreGive(screenStoreMutex);

  screenImage.pending = false;
  screenImage.bootstrap = bootstrap;
  screenImage.installSession = screenGuard.session;
  screenImage.offset = 0;
  screenOtaError = "";
  screenImage.deadline = millis() + 60000;
  screenImage.state = "waiting_for_mcu";
  screenOtaTrace = {};
  screenOtaTrace.enabled = true;
  screenOtaTraceMark("start");
  if (!screenMediaQuiesce()) {
    screenOtaPrepare = {};
    screenImage.active = false;
    screenImage.live = false;
    screenImage.state = "uart_busy";
    return "busy";
  }

  if (prepare) {
    StaticJsonDocument<128> receipt;
    screenOtaPrepare.session = screenGuard.session;
    const unsigned operation = resetFirst ? GUARD_RESET : GUARD_NOR_MODE;
    const char *code = screenGuardRequest(
        operation, resetFirst ? 0 : GUARD_NOR_SFC_QUAD, 0,
        receipt.to<JsonObject>());
    if (strcmp(code, "accepted")) {
      screenOtaPrepare = {};
      screenImage.state = "install_failed";
      screenOtaError = resetFirst ? "maintenance_reset_rejected"
                                  : "maintenance_nor_request_failed";
      invalidateBusinessStatusCache();
      return code;
    }
    screenOtaPrepare.request = screenGuard.request;
    screenOtaPrepare.deadline = millis() + (resetFirst ? 60000u : 15000u);
    screenOtaTraceMark(resetFirst ? "maintenance_reset" :
                                    "quad_request_existing_recovery");
    invalidateBusinessStatusCache();
    return "accepted";
  }

  bool sent;
  if (bootstrap) {
    DynamicJsonDocument request(512);
    request["client_token"] = "iotcloud-bootstrap-" + String(millis());
    JsonObject data = request.createNestedObject("data");
    data["upgrade_method"] = 1;
    JsonObject target = data.createNestedArray("upgrade_info").createNestedObject();
    target["device_type"] = "SENSOR3_MCU";
    target["to_version"] = "SV.99.00.01.00";
    sent = screenDelivery(screenRoot() + "/mqtt/service/ota", request, 0);
  } else {
    if (!screenOtaStageSessionValid()) {
      screenImage.active = false;
      screenImage.live = false;
      screenImage.state = "install_failed";
      screenOtaError = "maintenance_session_changed";
      invalidateBusinessStatusCache();
      return "not_ready";
    }
    screenOtaTraceMark("live_stage_request");
    sent = screenSend("\r\n+screen_recover:1\r\n");
  }
  if (!sent) {
    screenImage.active = false;
    screenImage.live = false;
    screenImage.state = "install_failed";
    screenOtaError = "maintenance_stage_send_failed";
    return "busy";
  }
  return "accepted";
}

// Recovery-mode preparation: require an acknowledged Quad switch in the
// current session. Normal-mode OTA bypasses this phase and never resets first.
static void screenOtaPrepareFail(const char *error) {
  screenOtaTraceMark(error);
  screenOtaPrepare = {};
  screenImage.active = screenImage.pending = false;
  screenImage.live = false;
  screenImage.state = "install_failed";
  screenOtaError = error;
  invalidateBusinessStatusCache();
}
static void screenOtaPreparePoll(uint32_t now) {
  if (!screenOtaPrepare.phase)
    return;
  if ((int32_t)(now - screenOtaPrepare.deadline) >= 0) {
    screenOtaPrepareFail("maintenance_prepare_timeout");
    return;
  }
  if (!screenGuardAvailable())
    return;

  /* GUARD_RESET is acknowledged by a new forced-recovery session, not by a
   * normal operation reply. Do not send raw OTA commands before that state. */
  if (screenOtaPrepare.phase == 1) {
    if (screenGuard.session == screenOtaPrepare.session) {
      if (screenGuard.request == screenOtaPrepare.request &&
          !strcmp(screenGuard.state, "mcu_rejected"))
        screenOtaPrepareFail("maintenance_reset_rejected");
      return;
    }
    if (screenGuard.mode != 3 || !screenGuard.activation) {
      screenOtaPrepareFail("maintenance_not_held");
      return;
    }
    StaticJsonDocument<128> receipt;
    const char *code = screenGuardRequest(
        GUARD_NOR_MODE, GUARD_NOR_SFC_QUAD, 0, receipt.to<JsonObject>());
    if (strcmp(code, "accepted")) {
      screenOtaPrepareFail("maintenance_nor_request_failed");
      return;
    }
    screenOtaPrepare.phase = 2;
    screenOtaPrepare.session = screenGuard.session;
    screenOtaPrepare.request = screenGuard.request;
    screenOtaPrepare.deadline = millis() + 15000;
    screenOtaTraceMark("quad_request");
    invalidateBusinessStatusCache();
    return;
  }

  if (screenOtaPrepare.phase != 2 ||
      screenGuard.session != screenOtaPrepare.session ||
      !screenGuard.mode || !screenGuard.activation ||
      screenGuard.request != screenOtaPrepare.request ||
      screenGuard.operation != GUARD_NOR_MODE) {
    screenOtaPrepareFail("maintenance_session_changed");
    return;
  }
  if (!strcmp(screenGuard.state, "pending"))
    return;
  if (strcmp(screenGuard.state, "complete") ||
      screenGuard.result != GUARD_OK) {
    screenOtaPrepareFail("maintenance_nor_rejected");
    return;
  }

  screenOtaTraceMark("quad_confirmed");
  screenImage.active = true;
  screenImage.live = false;
  screenImage.installSession = screenGuard.session;
  screenImage.deadline = millis() + 60000;
  screenOtaPrepare = {};
  if (!screenSend("+screen_recover:1\r\n")) {
    screenOtaPrepareFail("maintenance_stage_send_failed");
    return;
  }
  screenOtaTraceMark("stage_request_sent");
  invalidateBusinessStatusCache();
}
