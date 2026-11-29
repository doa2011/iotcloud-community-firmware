#!/usr/bin/env python3
"""Build an immutable G3 custom OTA catalog from verified local artifacts."""
import argparse
import hashlib
import json
import re
import shutil
from pathlib import Path

LIMITS = {"esp32": 0x1e0000 + 192, "mcu": 421888,
          "sense": 0x100000, "font": 0x1fe000}

def publish(root, channel, build, specs, changelog=()):
    if channel not in ("stable", "beta", "dev") or not 0 < build <= 2**53-1:
        raise ValueError("invalid channel or build")
    dest = Path(root) / "g3" / channel
    index = dest / "manifest.json"
    if index.exists() and json.loads(index.read_text())["build"] >= build:
        raise ValueError("build must increase")
    bundle = dest / f"build-{build}"
    if bundle.exists():
        raise FileExistsError(bundle)
    assets = {}
    files = {}
    for kind, version, filename in specs:
        path = Path(filename)
        if kind not in LIMITS or kind in assets or not re.fullmatch(r"[A-Za-z0-9._+-]{1,64}", version):
            raise ValueError("invalid component or version")
        if not re.fullmatch(r"[A-Za-z0-9_.-]+", path.name) or path.name in files:
            raise ValueError("invalid or duplicate artifact name")
        data = path.read_bytes()
        if not 32 <= len(data) <= LIMITS[kind] or (kind == "mcu" and len(data) != LIMITS[kind]):
            raise ValueError(f"{kind}: invalid size")
        asset = {"version": version, "size": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                 "url": f"build-{build}/{path.name}"}
        if kind == "esp32":
            if data[:8] == b"PHOTA001" and path.name.endswith(".signed"):
                from package import verify_package
                verified = verify_package(data, "bry88bba15g")
                # Package version is a release identity; the running build suffix
                # must match the authenticated commit prefix.
                if not version.endswith("-" + verified["commit"][:6]) and not version.endswith("-" + verified["commit"][:7]):
                    raise ValueError("ESP32 catalog version does not match signed commit")
                asset["format"] = "signed"
            elif data[0] == 0xe9 and path.name.endswith(".raw") and len(data) <= LIMITS[kind]-192:
                asset["format"] = "raw"  # download only; no unsigned online install
            else:
                raise ValueError("ESP32 artifact must be native raw or a trusted signed package")
        if kind == "sense":
            import sys
            sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "BRY88BBA15G/tools"))
            from install_sense import validate
            validate(data)
        assets[kind] = asset
        files[path.name] = data
    if not assets:
        raise ValueError("empty manifest")
    manifest = {"schema": 1, "model": "BRY88BBA15G", "channel": channel,
                "build": build, "components": assets, "changelog": list(changelog)}
    bundle.mkdir(parents=True)
    for filename, data in files.items():
        (bundle / filename).write_bytes(data)
    tmp = dest / "manifest.json.tmp"
    tmp.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    tmp.replace(index)
    return index

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--channel", choices=("stable","beta","dev"), default="dev")
    p.add_argument("--build", type=int, required=True)
    p.add_argument("--component", action="append", nargs=3, required=True,
                   metavar=("KIND","VERSION","FILE"))
    p.add_argument("--note", action="append", default=[])
    a = p.parse_args()
    print(publish(a.output,a.channel,a.build,a.component,a.note))
if __name__ == "__main__":
    main()
