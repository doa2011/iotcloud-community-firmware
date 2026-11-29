# G3 custom OTA catalog (development phase)

The native WebUI can check a user-defined HTTP/HTTPS source using the browser.
A base URL resolves to `g3/{stable,beta,dev}/manifest.json`; a full JSON URL is
also accepted. The server must allow CORS. The selected source is stored in
browser localStorage, not device NVS. Existing upstream update sources are
unchanged.

Generate a local catalog with explicit build identities:
```sh
python tools/ota/g3_catalog.py --output site --channel dev --build 1 \
  --component esp32 1.0.0-abcdef daikin_BRY88BBA15G.ota.bin.raw \
  --component mcu 0.0.0-abcdef screen_firmware.bin
```
Publish the resulting site directory to a trusted static server. Use immutable
build directories; publish the manifest last. Test the tool:
`python tools/ota/test_g3_catalog.py`.

Raw ESP32 packages are download-only; signed installation retains the existing
firmware trust store. To create a personal P-256 signing key locally, run
`python tools/ota/g3_keygen.py --output /path/outside/repo/g3-release.pem`.
Only send the 128-character public hex for firmware review; never share the
private PEM. ID 2 is reserved for the proposed G3 fork key, NOT yet trusted.
A one-time trusted local update is required to enroll it. The existing upstream
key remains valid. No CI signing secret or publishing repository is created by
these scripts.

Manifest hashes detect corruption, not publisher authenticity when the source
is untrusted or HTTP. Use trusted HTTPS wherever possible, and explicitly
confirm all installations. MCU images use existing image validation and the
normal stage/install protocol; do not silently fall back to special repair
paths. Font/Sense assets are currently listed for manual download. No automatic
installation, downgrade ordering or compatibility guarantee is implied by the
catalog build number. Physical OTA tests remain required.
