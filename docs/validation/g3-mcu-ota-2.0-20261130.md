# G3 MCU OTA 2.0 — live-first maintenance entry (2026-11-30)

## Objective

Promote the previously hash-pinned live-repair mechanism into the ordinary MCU
upgrade path. Do not reset a healthy MCU into the early recovery window before
starting an application update. Keep the existing guarded recovery path for an
MCU that is already in recovery mode.

## Entry policy

The ESP32 uses the Guard heartbeat as the readiness contract:

- `mode=0`: the MCU application has set `normal_ready=true`; SDRAM and normal
  application initialization have completed. The ESP32 acquires its OTA/UART
  owner and sends `+screen_recover:1` in the existing session. It does not send
  `GUARD_RESET` and does not switch NOR mode.
- `mode=1/2/3`: the MCU is in a recovery window, held recovery, or forced fault
  recovery. The ESP32 requests `GUARD_NOR_MODE(SFC_QUAD)`, waits for the ACK in
  the same session, and only then sends `+screen_recover:1`.
- No fresh Guard heartbeat, no activation capability, a changed session, or a
  failed NOR ACK means the update stops. It never silently falls back to an
  unguarded write.
- Factory bootstrap remains a separate stock-MQTT installation path.

The former `stage-live-repair` mode and its hard-coded source MD5 / target SHA256
pair are removed. Ordinary `mode=stage` now selects the safe entry path from
the current MCU Guard mode.

## Transfer and activation invariants

The existing implementation remains authoritative for:

1. Uploaded artifact header validation and ESP32-side MD5/SHA-256 readback.
2. UART/media quiescence and exclusive raw `+bin:` ownership.
3. MCU sequential offset checks, bounded 1024-byte blocks, NOR staging and
   readback verification.
4. MCU-reported final MD5 comparison.
5. Guard install request, supported loader check, second NOR rehash and A1
   commit.
6. NOR/SFC handoff readiness, display/DMA quiescence and controlled reset.
7. New-session confirmation using the target image MD5.

The staged image remains leased until install, explicit cancel, or expiry.
Explicit cancellation now clears the MCU's staged reservation rather than
leaving its media/NOR hold until the three-minute expiry.

## Regression coverage

`BRY88BBA15G/tests/ota_owner.cpp` exercises:

- Factory bootstrap validation and exclusion from live mode.
- Recovery mode Quad request / ACK before raw transfer.
- Recovery session change while waiting for Quad ACK.
- Normal mode live entry with no reset and no NOR-mode request.
- Live entry session binding and stale-heartbeat rejection.
- Production ESP32 owner <-> MCU maintenance receiver full-image transfers,
  MD5/SHA validation, NOR readback, errors and cancellation.

## Physical-board acceptance

Host CI proves protocol/state-machine behavior, not the electrical timing of a
real BRY88BBA15G. On hardware, keep stable power and verify:

1. Start with MCU in normal mode and note its version/session.
2. Upload and install one MCU candidate through the ordinary WebUI action.
3. In `screen.log.get`, expect `live_stage_request`, `metadata_request`,
   `start_ota_received`, `staged_verified`, `install_request`, then
   `boot_confirmed`.
4. Confirm the new MCU version and MD5, display, sensor data, and ESP32 link.
5. Separately test an MCU already in recovery mode; expect
   `quad_request_existing_recovery` and `quad_confirmed` before staging.

Do not interrupt power after the A1 install commit. A successful CI build is not
a claim of physical-board OTA validation.
