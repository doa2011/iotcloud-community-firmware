#!/usr/bin/env python3
"""Verify a published G3 screen-MCU release and atomically sync its dev OTA catalog."""
import argparse
import hashlib
import json
import os
import re
import sys
import tempfile
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "ota"))
sys.path.insert(0, str(ROOT / "tools" / "release"))
from g3_catalog import publish as build_catalog
from cloudflare import ACCOUNT, api, usage

REPOSITORY = "doa2011/iotcloud-bry88bba15g-screenmcu"
API_ROOT = "https://api.github.com/repos/" + REPOSITORY
BUCKET = f"/accounts/{ACCOUNT}/r2/buckets/phicomm-ota/objects/"
DEFAULT_PUBLIC_BASE = "https://phicomm.fjrcn.com"


def github_json(url):
    request = urllib.request.Request(url, headers={
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": "g3-mcu-ota-sync",
    })
    with urllib.request.urlopen(request, timeout=45) as response:
        if response.status != 200:
            raise ValueError(f"GitHub API returned HTTP {response.status}")
        return json.loads(response.read())


def choose_release(tag=None):
    if tag:
        release = github_json(API_ROOT + "/releases/tags/" + urllib.parse.quote(tag, safe=""))
        candidates = [release]
    else:
        releases = github_json(API_ROOT + "/releases?per_page=100")
        candidates = [
            item for item in releases
            if not item.get("draft")
            and (item.get("tag_name", "").startswith("screen-")
                 or item.get("tag_name", "").startswith("g3-dev-mcu-"))
        ]
    candidates = [
        item for item in candidates
        if not item.get("draft")
        and {"manifest.json", "screen_firmware.bin"}.issubset(
            {asset.get("name") for asset in item.get("assets", [])})
    ]
    if not candidates:
        raise ValueError("No published G3 screen-MCU release with manifest.json and screen_firmware.bin")
    return max(candidates, key=lambda item: int(item["id"]))


def download_asset(release, name):
    asset = next((item for item in release["assets"] if item.get("name") == name), None)
    if not asset:
        raise ValueError("Missing release asset: " + name)
    request = urllib.request.Request(asset["browser_download_url"],
        headers={"User-Agent": "g3-mcu-ota-sync", "Accept": "application/octet-stream"})
    with urllib.request.urlopen(request, timeout=90) as response:
        body = response.read(int(asset["size"]) + 1)
    if len(body) != int(asset["size"]):
        raise ValueError("Release asset size mismatch: " + name)
    digest = hashlib.sha256(body).hexdigest()
    expected = asset.get("digest")
    if expected and expected != "sha256:" + digest:
        raise ValueError("GitHub release asset digest mismatch: " + name)
    return body


def validate_mcu_release(release, manifest, image):
    tag = release.get("tag_name", "")
    if not (tag.startswith("screen-") or tag.startswith("g3-dev-mcu-")):
        raise ValueError("Unexpected MCU release tag")
    source = manifest.get("source")
    if not isinstance(source, dict):
        raise ValueError("MCU build manifest has no source identity")
    version = source.get("version")
    commit = source.get("commit")
    if not isinstance(version, str) or not re.fullmatch(r"[A-Za-z0-9._+-]{1,64}", version):
        raise ValueError("Invalid MCU firmware version")
    if not isinstance(commit, str) or not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Invalid MCU source commit")
    if tag not in ("screen-" + commit, "g3-dev-mcu-" + commit):
        raise ValueError("Release tag and MCU source commit differ")
    if manifest.get("target") != "BRY88BBA15G-screen":
        raise ValueError("MCU target is not BRY88BBA15G-screen")
    if manifest.get("installable") is not True:
        raise ValueError("MCU install gate is not satisfied")
    if manifest.get("application_base") != 0x14000 or manifest.get("application_limit") != 0x67000:
        raise ValueError("Unexpected MCU application layout")
    if len(image) != 421888 or manifest.get("size") != len(image):
        raise ValueError("MCU BIN must be exactly 421,888 bytes")
    digest = hashlib.sha256(image).hexdigest()
    if manifest.get("sha256") != digest:
        raise ValueError("MCU manifest SHA-256 does not match screen_firmware.bin")
    return version, commit, digest


def r2_get(key):
    return api(BUCKET + urllib.parse.quote(key, safe=""), content_type="application/octet-stream",
               missing_ok=True)


def r2_put_immutable(key, body):
    old = r2_get(key)
    if old is not None:
        if old != body:
            raise ValueError("Immutable G3 OTA object conflict: " + key)
        return
    api(BUCKET + urllib.parse.quote(key, safe=""), "PUT", body, "application/octet-stream")
    if r2_get(key) != body:
        raise ValueError("R2 readback mismatch: " + key)


def public_get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "g3-mcu-ota-sync",
                                                   "Accept-Encoding": "identity"})
    with urllib.request.urlopen(request, timeout=60) as response:
        if response.status != 200:
            raise ValueError("Public OTA readback failed: " + url)
        return response.read()


def sync(tag=None, channel="dev", public_base=DEFAULT_PUBLIC_BASE):
    if channel not in ("stable", "beta", "dev"):
        raise ValueError("Invalid G3 OTA channel")
    release = choose_release(tag)
    manifest_bytes = download_asset(release, "manifest.json")
    image = download_asset(release, "screen_firmware.bin")
    build_manifest = json.loads(manifest_bytes)
    version, commit, digest = validate_mcu_release(release, build_manifest, image)
    build = int(release["id"])
    index_key = f"g3/{channel}/manifest.json"
    current_bytes = r2_get(index_key)
    if current_bytes:
        current = json.loads(current_bytes)
        current_build = int(current.get("build", 0))
        if current_build > build:
            print(f"OTA catalog already newer (build {current_build}); skip release {build}")
            return current
        if current_build == build:
            current_mcu = current.get("components", {}).get("mcu", {})
            if current_mcu.get("sha256") != digest or current_mcu.get("version") != version:
                raise ValueError("Same G3 OTA build number has different MCU content")
            print(f"OTA catalog already contains {version} (build {build})")
            return current
    with tempfile.TemporaryDirectory(prefix="g3-mcu-ota-") as temp:
        source = Path(temp) / "screen_firmware.bin"
        source.write_bytes(image)
        index = build_catalog(temp, channel, build,
            [("mcu", version, str(source))],
            [f"GitHub release: {release['html_url']}", f"Source commit: {commit}"])
        channel_dir = index.parent
        bundle = channel_dir / f"build-{build}"
        index_body = index.read_bytes()
        print("R2 account bytes before upload:", usage())
        # Immutable image first; the mutable manifest pointer is published last.
        for file in sorted(bundle.iterdir()):
            key = f"g3/{channel}/build-{build}/{file.name}"
            r2_put_immutable(key, file.read_bytes())
        api(BUCKET + urllib.parse.quote(index_key, safe=""), "PUT",
            index_body, "application/octet-stream")
        if r2_get(index_key) != index_body:
            raise ValueError("G3 OTA manifest pointer readback mismatch")
        base = public_base.rstrip("/")
        public_manifest = public_get(base + "/" + index_key)
        if public_manifest != index_body:
            raise ValueError("Public G3 OTA manifest differs from R2")
        asset_path = json.loads(index_body)["components"]["mcu"]["url"]
        public_image = public_get(base + f"/g3/{channel}/" + asset_path)
        if hashlib.sha256(public_image).hexdigest() != digest or len(public_image) != len(image):
            raise ValueError("Public G3 OTA MCU asset failed size/SHA-256 verification")
        print(f"Published G3 MCU {version} to {base}/g3/{channel}/manifest.json")
        print(f"Release: {release['html_url']}")
        print(f"SHA256: {digest}")
        return json.loads(index_body)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release-tag", help="Exact GitHub release tag; default selects the newest eligible release")
    parser.add_argument("--channel", choices=("stable", "beta", "dev"), default="dev")
    parser.add_argument("--public-base", default=os.environ.get("G3_OTA_PUBLIC_BASE", DEFAULT_PUBLIC_BASE))
    args = parser.parse_args()
    sync(args.release_tag, args.channel, args.public_base)


if __name__ == "__main__":
    main()
