# G3 authorized MIoT data plane

The G3 firmware component compiles the upstream Spec, crypto and MiBeacon
codecs and the G3 adaptations. The existing public BLE lab remains unchanged
on air (no product identity is assigned).

The authorized port owns the real radio, credentials and session verification.
It can use the following interfaces on its single serialized owner:

- After successful authenticated session setup, call
  `WireSession::open(connection, keys, 40)` once, with freshly derived session
  keys. Pass only complete K61 payloads through `receive` after AG2 reassembly.
  Send the resulting encrypted reply through AG2. Reset on disconnect, unbind,
  or stop. Do not reopen with an old session key. If the session exhausts its
  sequence numbers, re-authenticate with new session keys.
- `WireSession::report` emits encrypted `properties_changed` using the current
  registered profile and current sensor sample; it rejects stale or mismatched
  inputs. Only GET and version exchange are accepted. Writes and actions are
  not supported for the sensor-only G3 interface.
- `encodeBeacon` uses an authenticated, registered identity and an explicitly
  authorized object ID and format. The port must supply a durable fresh counter
  reservation for every frame and refuse rollover, including across reboot.
  The no-MAC variant is appropriate only if permitted by the product profile
  and the actual advertiser address matches the binding identity.
- The port must not register `miot_auth.c` as an authorized verifier as-is:
  the upstream reference accepts binding status before verification of a cloud
  certificate. A trusted product SDK/verification and credential store are
  required. The real product allocation, certificate format and trust anchors
  must be supplied by the authorized product provider; no existing vendor PID
  is substituted and no credentials are embedded in public builds.
- The private build target still requires `miot_private/port.cpp` and
  `g3_miot_product.local.h`. The private SDK CMake must not re-add the three
  common codec source files; it should provide only additional SDK sources
  and its crypto backend. Do not enable both the public lab and the private
  radio owner concurrently.

Host CI uses OpenSSL AES-CCM for the actual codec tests, covering authenticated
GET, reporting, tampered tags, replay, unsupported writes, invalid framing,
registration loss, encrypted MiBeacon, and the legacy advertisement payload
budget. The host test identity is synthetic and is not built into the firmware.
These tests are not a Mi Home registration or hardware acceptance test.
