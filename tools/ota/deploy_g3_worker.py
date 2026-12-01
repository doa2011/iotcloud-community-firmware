#!/usr/bin/env python3
"""Deploy only the existing phicomm-ota Worker script and its R2 binding."""
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "release"))
from cloudflare import ACCOUNT, api

BOUNDARY = "phicomm-g3-worker-deploy"
metadata = {
    "main_module": "src.js",
    "compatibility_date": "2026-10-15",
    "bindings": [{"name": "RELEASES", "type": "r2_bucket", "bucket_name": "phicomm-ota"}],
}
parts = []
for name, content_type, body in (
    ("metadata", "application/json", json.dumps(metadata)),
    ("src.js", "application/javascript+module", (ROOT / "infra/ota-worker/src.js").read_text()),
):
    parts.append(
        f"--{BOUNDARY}\r\nContent-Disposition: form-data; name=\"{name}\"; filename=\"{name}\"\r\n"
        f"Content-Type: {content_type}\r\n\r\n{body}\r\n"
    )
payload = ("".join(parts) + f"--{BOUNDARY}--\r\n").encode()
api(
    f"/accounts/{ACCOUNT}/workers/scripts/phicomm-ota",
    "PUT",
    payload,
    f"multipart/form-data; boundary={BOUNDARY}",
)
print("Deployed phicomm-ota Worker route allowlist; DNS and zone rules unchanged.")
