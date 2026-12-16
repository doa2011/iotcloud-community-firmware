# G3 private-use read-only MIoT research candidate (SS006)

Reference: haohaozi328-arch/miot-ble-sdk, particularly
docs/daikin-mibeacon-limits.md and the SS006 compatibility profile.
Retain the upstream Non-Commercial License and NOTICE. Use only for
interoperability testing on the user's own hardware and account.

This manual-update candidate uses the SS006 (0x6651) compatibility profile.
It is not a branded or certified device, does not modify the Mi Home app,
and does not copy MAC addresses, cloud device IDs, or keys from another
device. It does not support control writes.

| G3 source | SS006 property | Wire object | Mapping |
| --- | --- | --- | --- |
| Temperature | 3.1001 | 0x4C01 | float Celsius, 1 degree step |
| Humidity | 3.1008 | 0x4C08 | float percent, 0.1 step |
| PM2.5 | 3.1028 | 0x4C1C | uint16 estimated PM2.5 sub-index |
| CO2 | 3.1029 | 0x4C1D | uint16 ppm, up to 8000 |
| TVOC | 3.1031 | 0x4C1F | float estimated mg/m3, up to 2 |
| HCHO | 3.1030 | 0x4C1E | Not produced: G3 HCHO is not validated |

SS006 does not have a supported public battery slot or raw PM2.5 slot.
All original G3, HA and MQTT readings retain their original units.
For the research export only, PM2.5 uses the upstream HJ 633-2012
breakpoint interpolation, saturated at 500; instantaneous indoor sensor
data is not a regulatory 24-hour AQI. TVOC original output is ppb, not
ug/m3. An explicitly approximate isobutylene-equivalent factor of
0.0023 mg/m3 per ppb is used, quantized to 0.01 mg/m3 and limited to 2.
The G3 sensor's exact reference gas/composition is unverified, so the
result is not a calibrated mass measurement. Invalid samples are omitted.
The property diagnostics retain the source reading and show the mapped
estimate separately.

The controller is started by the existing memory coordinator. The worker
owns authentication, encryption, NVS and radio commands; NimBLE callbacks
only enqueue bounded packets. Registration can be initiated only during a
locally requested two-minute window. The upstream research authentication
flow does not validate a cloud trust chain. The G3 wrapper requires the
standard encrypted identity exchange, a nonempty device signature and
successful NVS persistence before enabling reported binding status. This is
not a substitute for a production credential verifier. Never distribute the
manual candidate as a certified or commercially usable product.

During registration, G3 exposes FE95 and 0010/0019/001A/001B. It retains the
identity in a dedicated SS006 NVS namespace and reserves counter blocks
before advertising. After restart or memory reclamation it reloads the
identity and does not reuse counter blocks. BLE stays off after reboot.
A bound device sends normal properties individually, followed by a TVOC
single-slot burst of 293 frames at 400 ms (72 seconds plus 45 seconds).
Between gas bursts, normal data resumes for at least 60 seconds; unchanged
gas data is refreshed after 10 minutes. Invalid gas data aborts a burst.
The advertising profile is always constrained by the existing memory
coordinator; interruption or connection may extend the wall-clock time.
Crypto and the host are released on stop.

The signing workflow marks the artifact experimental/manual-only;
no production OTA is enabled. Build success is not hardware or account
verification. Use a fresh local pairing window on the owned device and
original Mi Home app. Gateway availability and acceptance depend on the
installed app/account region and upstream experimental compatibility.
