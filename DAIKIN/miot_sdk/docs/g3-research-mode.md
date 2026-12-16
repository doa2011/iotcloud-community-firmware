# G3 private-use read-only MIoT research candidate

Reference: haohaozi328-arch/miot-ble-sdk, particularly
examples/daikin_bry_bridge and docs/daikin-mibeacon-limits.md.
Retain the upstream Non-Commercial License and NOTICE. Use only for
interoperability testing on the user's own hardware and account.

This manual-update candidate offers the 3 Pro compatibility profile's four
supported sensor slots. It is not a branded or certified device, does not
modify the Mi Home app, and does not copy MAC addresses, cloud device IDs, or
keys from another product. Temperature, humidity, CO2 and actual battery data
are exported; PM2.5 and TVOC remain available in G3 and HA. No control writes.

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
identity and reserves counter blocks before advertising; after restart or
memory reclamation it reloads the identity and does not reuse counter blocks.
BLE is off after reboot, regardless of whether identity was saved. A bound
device broadcasts each property individually with the upstream object types.
Crypto and the host are released on stop. The signing workflow marks the
artifact experimental/manual-only; no production OTA is enabled.

Build success is not hardware or account verification. Test using a fresh
local pairing window on the owned device and original Mi Home app. Gateway
availability and acceptance depend on the installed app/account region and
the actual upstream experimental compatibility.
