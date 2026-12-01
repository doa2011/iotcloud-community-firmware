OTA signing uses P-256 and SHA-256. Install `cryptography==46.0.3` and invoke:

```
python3 tools/ota/package.py --key /path/outside/repository/release-key.pem \
  --model tc1 --version v0.9.2 --commit FULL_40_CHARACTER_GIT_SHA \
  phicomm_tc1_a1.ota.bin.raw phicomm_tc1_a1.ota.bin.signed
```

Models: `tc1`, `m1`, `a1`; key_id defaults to 1. The key must match
`common/ota/keyring.h`. CI only signs tested `v*` tags on main ancestry.
The private key is never part of any build artifact. Preserve original raw
`.ota.bin.raw` and `.all.bin` files for legacy bootstrapping and recovery.

Legacy firmware cannot interpret the signed envelope. First install the new
verifier firmware using its native `.ota.bin.raw` through the existing trusted
local upload procedure. Subsequent default uploads and all URL/MQTT downloads
must use `.ota.bin.signed`. Never upload the signed envelope to a raw bootloader.

Run `tests/ota/run.sh`; use `TC1_TEST_IMAGE` to point the TC1 adapter tests at a
built native OTA image. Tests generate their own temporary keys. Hardware timing,
stack/heap and power interruption tests remain separate acceptance activities.


## G3 BRY88BBA15G MCU development OTA

The dedicated G3 development catalog is served by the existing Cloudflare OTA Worker and R2 bucket:

- Catalog: \`https://phicomm.fjrcn.com/g3/dev/manifest.json\`
- Source/base URL for the G3 custom OTA page: \`https://phicomm.fjrcn.com\`
- Channel: \`dev\`

The MCU sync workflow polls the public screen-MCU GitHub Releases every 15 minutes. It accepts only a release whose \`manifest.json\` identifies \`BRY88BBA15G-screen\`, marks the image \`installable: true\`, and matches the exact 421,888-byte BIN size and SHA-256. It uploads an immutable \`build-N\` directory first and publishes the short-lived manifest pointer last. The worker serves only the allowlisted \`g3/{stable,beta,dev}\` catalog paths.

Screen-MCU fixes are published as immutable GitHub Releases after the screen contract CI succeeds on \`fix/**\`, \`hotfix/**\`, or \`release/screen-*\` branches. The scheduled sync then makes the newest eligible image available in the G3 \`dev\` channel. This is a development catalog, separate from the signed production \`stable.json\` channel; it does not replace the ESP32 firmware release or claim hardware acceptance. The G3 custom OTA source can be configured once to the base URL above and channel \`dev\`.
