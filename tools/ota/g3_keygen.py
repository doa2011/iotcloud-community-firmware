#!/usr/bin/env python3
"""Create a local P-256 OTA key; emit only its public key for firmware review."""
import argparse
import os
from pathlib import Path
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    path = a.output.resolve()
    if path.is_relative_to(Path(__file__).resolve().parents[2]):
        p.error("private key must be outside the source repository")
    key = ec.generate_private_key(ec.SECP256R1())
    raw = key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd,"wb") as out:
        out.write(raw)
    public = key.public_key().public_numbers()
    xy = public.x.to_bytes(32,"big") + public.y.to_bytes(32,"big")
    print("Public key ID 2 (send ONLY this public hex for review):")
    print(xy.hex())
    print("Private key created locally; never upload or share it.")
if __name__ == "__main__":
    main()
