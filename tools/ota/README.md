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


## G3 BRY88BBA15G screen MCU OTA

The screen MCU firmware is published directly to the existing OTA server:

- Latest manifest: `https://phicomm.fjrcn.com/g3/screen-mcu/latest.json`
- The manifest's `url` field points to the current immutable `screen_firmware.bin`.
- The Worker sends `Cache-Control: no-store`, `CDN-Cache-Control: no-store` and `Surrogate-Control: no-store` for both files.
- No stable/beta/dev channel, Pages mirror, GitHub Release download endpoint, or domestic cache is used as the OTA delivery path.

The screen-MCU repository's successful CI workflow uploads the verified 421,888-byte application directly to the existing `phicomm-ota` R2 bucket. It verifies the public file first and updates the single `latest.json` pointer last. See `docs/validation/g3-screen-mcu-direct-ota.md` for the full flow.
