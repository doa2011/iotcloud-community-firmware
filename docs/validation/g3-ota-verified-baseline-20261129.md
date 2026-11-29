# G3 joint firmware hardware baseline — 2026-11-29

## Immutable reference commits (keep baseline branch heads unchanged)

- ESP32: f9b0c2b5142bb27cceaa3440ba157057b4385a8c, CI https://github.com/doa2011/iotcloud-community-firmware/actions/runs/46216208819
- MCU: 2694f82d2eecc0fcc808d79f80c41f8174c3e9cc, CI https://github.com/doa2011/iotcloud-bry88bba15g-screenmcu/actions/runs/46202760279
- HA candidate: 146c1073cd372cae2496256c973d584bfc9649de, CI https://github.com/doa2011/daikin-g3-ha/actions/runs/46214001006 (CI only, hardware not yet verified).
- Frontend: 3358d25be5c6575e048e34b8f80e0fc85416df3b.

Each repository has branch baseline/g3-ota-verified-20261129 pointing at its reference commit. These are conventionally frozen reference branches, not GitHub-enforced protected branches.

## User-reported physical evidence

Earlier ESP32 31c7f2 install of MCU 2694f8 from 3919f7 timed out after sending all 421888 bytes; cold power-on showed update screen then booted 2694f8. With ESP32 f9b0c2, user reported successful upgrade from 2694f8 to 3919f7 and then back to 2694f8. This is successful two-direction hardware hot-OTA evidence, not proof of all operating conditions or a single confirmed root cause. The last observed installed screen version is 2694f8 (actual manifest short version); source commit begins 2694f82.

Preserve automatic maintenance entry, new session check, Quad ACK, continuous UART ownership through staging/install, explicit no-light-sleep lock, media exclusion, final session/MD5 verification, existing bounded trace. Do not alter factory bootloader, reset path or add watchdog. Compare against pinned source before every new release; any changes touching OTA must have explicit regression evidence and be isolated. Preserve prior backup/restore and runtime UI fix. Do not force a downgrade merely for testing again.

## Hardware verification next, without flashing again

1. Stop HA album; confirm normal six pages and sensor updates. Ordinary MCU soft restart via verified screen.link.set fixed 115200 apply_now=true path; do not long-press rear RESET (factory reset in this build). Verify new Guard session and unchanged MCU image digest, normal mode and valid data after sensor warmup. Cold power-on once, verify same.
2. Install the matching HA candidate if not already installed. Open album from scheduled sleep: immediate wake, full-screen dedicated media page, brightness 30% subject to ceiling. High priority. External 0 minutes (always on), battery 5 minutes (screen off without ending session); single tap wakes, does not exit; double tap exits; manual ordinary-page switch exits. HA stop must always work. Preserve ordinary six pages. No stale photo should restart a stopped session.
3. Verify multiple images, preload/retain last valid frame, no intermediate black screen. Inspect screen.media.get (dedicated_album_supported, album_mode, binary_album_batch_bytes=4096, session and image ID) and screen.link.get (actual rate, errors and fallback). Begin with current rate; test 230400/460800/921600 individually only after successful baseline. Record measured actual transfer time, not theoretical baud alone. Do not add monochrome/1-bit image format.
4. Only after these hardware results, implement independent album policy settings UI, persistence and backup/restore, and rear key short provision / long MCU-only restart on a separate development branch. Rear long press currently factory resets and is not safe for restart testing. For further OTA failure collect screen.log.get, screen.recovery.get, screen.update.get and screen.link.get before reboot; trace volatile. Do not claim full joint product stable until these tests pass.

This branch initially changes documentation only. No new firmware is necessary for the immediate hardware validation.
