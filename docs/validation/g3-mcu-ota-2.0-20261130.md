# G3 MCU OTA 2.0 — maintenance-first entry (2026-11-30)

## Objective

Use the previously field-tested maintenance/recovery installation path for
ordinary community MCU OTA. Do not stage or install from the healthy normal
application session. The goal is to leave `normal_ready` before raw OTA and
activation, so SDRAM-backed services, LCD scanout, DMA/JPEG, and normal runtime
state are not part of the install/reset handoff.

This is distinct from `factory-bootstrap`, which is the stock-MQTT migration
path for an original factory MCU. It is also distinct from staging in place
while Guard reports `mode=0`.

## Paired Sense MCU source

The current G3 feature build is paired with the full-screen HTC Sense MCU
source branch head:

- Repository: `doa2011/iotcloud-bry88bba15g-screenmcu`
- Branch: `feature/htc-sense-fullscreen-weather-20261130`
- Commit: `16b8c4b57427000391f7aa12a9717d0b5a5d6c08`

The ESP32 G3 workflow checks out this exact commit from
`screen-source.lock.json`, builds the G3 bridge against it, and packages the
G3 ESP32 firmware. A successful MCU-only workflow is not a substitute for
this G3 ESP32 integration workflow.

## Entry policy

The ESP32 uses the Guard heartbeat as the readiness contract:

- Healthy normal session (`mode=0`): acquire the OTA/UART and no-light-sleep
  leases, quiesce media/business traffic, issue `GUARD_RESET`, and wait for a
  *new* Guard session in held recovery mode (`mode=3`, activation supported).
  Do not send `+screen_recover:1` in the old normal session.
- After the new held-recovery session appears, issue
  `GUARD_NOR_MODE(SFC_QUAD)`, bind the request to that session, and wait for
  its matching successful ACK. Only then send `+screen_recover:1` to start
  the MCU maintenance receiver.
- If the MCU is already in a supported non-normal recovery session, request
  SFC Quad and require its ACK before raw transfer.
- No fresh Guard heartbeat, no activation capability, a changed session,
  reset rejection, or failed Quad ACK means the update stops. Never fall back
  to a normal-session raw transfer.
- `factory-bootstrap` remains a separate stock-MQTT path and is not used for
  ordinary community-to-community upgrades.

## Transfer and activation invariants

1. Validate uploaded artifact header, model, size, and ESP32-side MD5/SHA-256.
2. Hold exclusive UART ownership and disable light sleep throughout preparation,
   staging, and install; suspend media heartbeats, relay traffic, and baud
   negotiation. Keep the ESP32 power lease until the new normal MCU session and
   target MD5 are confirmed.
3. MCU maintenance receiver owns raw `+bin:` bytes; enforce sequential offsets,
   bounded 1024-byte blocks, NOR staging, and full readback verification.
4. Verify the MCU-reported final MD5.
5. Keep staging and activation separate. After `staged_verified`, issue
   `screen.update.install` in the same held-recovery session. The Guard install
   ACK is not proof of a successful boot.
6. The MCU performs supported-loader checks, a second NOR rehash, A1 commit,
   NOR/SFC idle handoff, and controlled reset from the minimal maintenance
   environment (without normal UI/SDRAM teardown).
7. Confirm a *new* Guard session in `mode=0` and the target image MD5 before
   marking the update installed or releasing the UART/power lease.

The staged image remains reserved until install, explicit cancel, or expiry.
An install already committed with A1 must not be cancelled or overwritten.

## Regression coverage

`BRY88BBA15G/tests/ota_owner.cpp` exercises:

- Factory bootstrap remains separate from community OTA.
- Normal-mode start sends Guard RESET and does not start raw transfer.
- A new held-recovery session is required before Quad selection.
- Quad request and matching ACK are required before `+screen_recover:1`.
- Existing recovery sessions also require the Quad ACK before raw transfer.
- Session changes, pending Guard operations, stale heartbeat, and failed
  preparation are rejected.
- Full-image maintenance receiver transfer, MD5/SHA validation, NOR readback,
  cancellation, and exclusive UART ownership.

## Physical-board acceptance

Host CI proves protocol/state-machine behavior, not electrical timing or
bootloader execution on a BRY88BBA15G. On hardware, keep stable power and verify:

1. Start with MCU in normal mode and note its version/session.
2. Start ordinary WebUI MCU OTA.
3. In `screen.log.get`, expect `maintenance_reset`, a new mode-3 session,
   `quad_request`, `quad_confirmed`, `stage_request_sent`,
   `staged_verified`, `install_request`, then `boot_confirmed`.
4. Confirm the new MCU version and MD5, display, sensor data, and ESP32 link.
5. Separately test starting from an already-held recovery session; expect
   `quad_request_existing_recovery` and `quad_confirmed` before staging.

A Guard install ACK or an A1 commit is not a successful OTA. A successful CI
build is not a claim of physical-board OTA validation.
