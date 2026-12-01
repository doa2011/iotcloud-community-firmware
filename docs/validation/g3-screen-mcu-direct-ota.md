# G3 screen MCU: direct OTA server publishing

The only OTA delivery endpoint is the existing service:

- Latest manifest: `https://phicomm.fjrcn.com/g3/screen-mcu/latest.json`
- Firmware image: the immutable URL in the manifest's `url` field

There are no additional release channels, GitHub Pages firmware mirrors, domestic cache mirrors, or CDN caching rules for these files. The Worker returns `Cache-Control: no-store`, `CDN-Cache-Control: no-store` and `Surrogate-Control: no-store`.

## Flow

1. The screen-MCU repository runs `Screen host and preview contracts` for a push to `fix/**`, `hotfix/**`, or `release/screen-*`.
2. Only a successful push CI run starts the pinned SWM34S build.
3. The publisher validates the exact source commit, clean build, `BRY88BBA15G-screen` target, `installable: true`, application range `0x14000..0x67000`, exact 421,888-byte size and SHA-256.
4. The image is uploaded to `g3/screen-mcu/<commit>/screen_firmware.bin` in the existing `phicomm-ota` R2 bucket.
5. The image is read back through `https://phicomm.fjrcn.com` and its size/hash checked.
6. Only after the image is verified does the publisher update `g3/screen-mcu/latest.json`, then read the manifest back through the public OTA host.
7. A monotonic CI run ID prevents an older completed job from rolling the latest pointer backwards.

The only mutable object is the one `latest.json` pointer. Firmware image objects are immutable and keyed by the full source commit.

## Credentials

The screen-MCU workflow uses the `signed-ota-production` GitHub Actions environment and its `CLOUDFLARE_API_TOKEN` secret. It needs R2 object read/write access to the existing `phicomm-ota` bucket. The OTA Worker itself is deployed from this repository by `.github/workflows/deploy-g3-ota-worker.yml`; the MCU workflow does not modify DNS, proxy rules, Pages or cache configuration.
