# Sense HD desktop upload

Close WebUI resource/preview pages and stop HA album/camera streams before using this tool. Keep external power. No MCU reboot or OTA firmware operation is performed. The old resource pack is erased only by explicit --confirm-replace and MCU ownership validation.

Windows:
```powershell
py -m pip install msgpack
py BRY88BBA15G/tools/install_sense.py --pack "C:\\Users\\Lee\\Downloads\\sense.pack" --validate-only
py BRY88BBA15G/tools/install_sense.py --url http://192.168.1.2 --status
py BRY88BBA15G/tools/install_sense.py --url http://192.168.1.2 --pack "C:\\Users\\Lee\\Downloads\\sense.pack" --confirm-replace --log sense-upload.jsonl
```

If a live transfer is still active with matching size/CRC, use --resume instead of --confirm-replace. If the MCU transfer has expired, use --confirm-replace to restart. --cancel explicitly stops an active transfer; it cannot restore erased resources. The default 256-byte chunk is deliberately conservative; --chunk-size 128 can help noisy links. The 45-second receipt wait does not extend MCU-side 20-second receipt or 30-second inter-chunk deadlines. Mutations are never blindly retried. The JSONL receipt log excludes credentials and payload bytes. 
