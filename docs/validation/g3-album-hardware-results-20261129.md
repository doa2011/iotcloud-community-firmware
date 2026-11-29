# Physical validation — G3 OTA-verified baseline, 2026-11-29

User-reported results, ESP32 f9b0c2 / MCU 2694f8, matching HA candidate 146c107 (HA exact installed version not independently read). Preserve baseline refs unchanged. 14 passed, 0 failed, 5 untested.

| Check | Result |
|---|---|
| MCU normal software restart | PASS |
| Cold power-on | PASS |
| Original six pages | PASS |
| Sensor data | PASS |
| WebUI uptime | PASS |
| HA start album wakes sleeping device | PASS |
| Dedicated seventh full-screen page | PASS |
| Album brightness 30% | PASS |
| External supply always on | PASS |
| Battery 5-minute screen-off without exit | PASS |
| Single click does not exit | PASS |
| Double click exits | PASS |
| Explicit manual page switch exits | UNTESTED |
| HA does not re-enter after exit | PASS |
| Binary upload confirmed | UNTESTED |
| Continuous photo switching without black screen | PASS |
| 460800 baud | UNTESTED |
| 921600 baud | UNTESTED |
| Automatic fallback | UNTESTED |

User observes about 11 seconds between photos. This is not necessarily upload duration: configured dwell, preparation, transfer, decode and present overlap. Do not infer baud or throughput from it. No monochrome image encoding.

## Next diagnostic steps without firmware changes
1. Read screen.link.get {} and screen.media.get {} during album. Record configured mode, rate, actual_rate, hardware_rate, state, session, retries, fallbacks, CRC and framing counters, dedicated_album_supported, album_mode and binary_album_batch_bytes. Existing HA dedicated path uses epoch-fenced binary batches when capabilities and album_epoch are available; capability flags alone are not observed transport evidence.
2. Stop album before changing link. Use screen.link.set {"mode":"fixed","rate":460800,"apply_now":true}; this saves preferences and requests MCU restart. Confirm normal sensor data, available link, actual_rate and hardware_rate before starting album. Repeat with 921600 only after successful 460800. Retain original settings for rollback; fixed 115200 with apply_now true is the known restart path when link available. If unavailable, wait for recovery or cold power-cycle, do not use rear long press (factory reset). No rate change during OTA.
3. Use identical image set and dwell at each speed; observe at least 5 changes and counter deltas. For automatic selection use {"mode":"auto","max_rate":921600,"apply_now":true}; do not deliberately induce physical link corruption. A successful negotiation at top speed does not test fallback. Measure actual upload bytes and duration in future HA instrumentation; do not equate dwell interval to upload speed.
4. No further flash required for these tests. Keep validated OTA owner code frozen. Next code tasks: album settings persistence/UI, rear short provisioning / long MCU-only restart, optional bounded per-image timing diagnostics, in isolated branches. 

## Follow-up: maximum UART rate negotiated (11:13:49, user device local time)

User selected automatic maximum rate in WebUI Advanced. screen.link.get returned available=true, mode=auto, rate=115200 (saved fixed setting), max_rate=921600, actual_rate=921600, hardware_rate=922190, apb_hz=80000000, negotiation_phase=0, last_failed_phase=0, state=ready, session=4062053954, crc_errors=0, framing_errors=0, retries=0, fallbacks=0, frames=28; framing timeouts/formats=0. Hardware baud deviation +0.064%. Maximum-rate negotiation and initial communication PASS; sustained binary JPEG transfer at 921600 is still untested by this evidence. Do not count 460800 or fallback as passed. Next capture screen.link.get and screen.media.get before/after five to ten photos at identical dwell; record counter deltas, decoder errors and image size/time if available. Do not change proven OTA baseline.
