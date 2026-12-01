# G3 BRY88BBA15G custom MCU OTA

## Published development channel

The screen MCU development catalog is served by the existing phicomm OTA Worker and R2 bucket:

- Base URL for the G3 custom OTA source: `https://phicomm.fjrcn.com`
- Channel: `dev`
- Manifest: `https://phicomm.fjrcn.com/g3/dev/manifest.json`

The catalog currently publishes the screen MCU application as the `mcu` component. It is not an ESP32 image and must be installed through the G3 screen-MCU update path. This custom development catalog is separate from the signed production `stable.json` OTA channel.

## Automatic publication

1. A screen-MCU fix is pushed to a dedicated repository branch named `fix/*`, `hotfix/*`, or `release/screen-*`.
2. The MCU repository's `Screen host and preview contracts` workflow runs.
3. Only a successful push CI run triggers the versioned MCU release workflow. It rebuilds the exact tested commit, checks `manifest.json` has `installable: true`, and publishes immutable `screen-<full-commit>` release assets.
4. The firmware repository polls the public MCU releases every 15 minutes. Merging the initial OTA publisher/Worker route to main also deploys the Worker and synchronizes the newest eligible release immediately. It accepts only the BRY88BBA15G target, exact 421,888-byte application layout, matching SHA-256, and satisfied install gate.
5. The sync workflow uploads the immutable `g3/dev/build-<release-id>/` image to R2, verifies the R2 readback, and updates `g3/dev/manifest.json` last. It then reads the manifest and binary back through the public Worker URL and verifies their contents.

The workflow uses the existing `signed-ota-production` GitHub Environment's `CLOUDFLARE_API_TOKEN`. It does not use or expose the OTA signing private key, and it does not alter the production `stable.json` pointer.

## Configure the G3 WebUI once

In the G3 custom OTA source settings, use:

- Source/base URL: `https://phicomm.fjrcn.com`
- Channel: `dev`

If the UI asks for a complete manifest URL instead, use `https://phicomm.fjrcn.com/g3/dev/manifest.json`.

After this one-time configuration, new successful MCU fix releases appear in the `dev` catalog automatically, usually within 15 minutes after the MCU GitHub Release is published. The catalog verifies integrity and target compatibility; it is a development channel and does not imply physical-board acceptance.
