"""Sign a reviewed Freenove build locally. Verify CI provenance before signing."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import struct

from cryptography.hazmat.primitives import hashes, serialization as ser
from cryptography.hazmat.primitives.asymmetric import ec

ROOT = Path(__file__).resolve().parents[1]
KEY = Path(os.environ.get("GIGI_SIGNING_KEY", "~/.config/gigiradar/signing.pem")).expanduser()
PUBLIC = ROOT / "src/ota_public.h"
MAGIC = b"GigiRadar-S3-v1"
HEADER = struct.Struct("<16sII32s")
MARKER = rb"GigiRadar-S3:([1-9][0-9]{0,9})\x00"


def header_for(key):
    der = key.public_key().public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo)
    lines = ["    " + ", ".join(f"0x{v:02x}" for v in der[i:i+12]) for i in range(0, len(der), 12)]
    return "#pragma once\nstatic const unsigned char otaPublicKey[] = {\n" + ",\n".join(lines) + "\n};\n"


def init():
    if PUBLIC.exists() or KEY.exists():
        raise SystemExit("Key already configured. Refusing to replace either half.")
    key = ec.generate_private_key(ec.SECP256R1())
    KEY.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with os.fdopen(os.open(KEY, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), "wb") as pem:
        pem.write(key.private_bytes(ser.Encoding.PEM, ser.PrivateFormat.PKCS8, ser.NoEncryption()))
    with PUBLIC.open("x") as header:
        header.write(header_for(key))
    print(f"Back up the private signing key securely at {KEY}")


def package(key, image):
    if not 1024 <= len(image) <= 0x640000 or image[0] != 0xe9 or image[12:14] != b"\x09\x00":
        raise ValueError("Expected an ESP32-S3 application image that fits the OTA slot")
    builds = set(re.findall(MARKER, image))
    if len(builds) != 1 or int(next(iter(builds))) > 0xffffffff:
        raise ValueError("Expected one GigiRadar build number")
    build = int(builds.pop())
    der = key.public_key().public_bytes(ser.Encoding.DER, ser.PublicFormat.SubjectPublicKeyInfo)
    if der not in image:
        raise ValueError("Image was built for a different signing key")
    header = HEADER.pack(MAGIC, build, len(image), hashlib.sha256(image).digest())
    signature = key.sign(header, ec.ECDSA(hashes.SHA256()))
    return (header + signature).ljust(128, b"\0") + image, build


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--init", action="store_true", help="generate the initial signing key")
    parser.add_argument("--image", type=Path, default=ROOT / ".pio/build/freenove/firmware.bin")
    parser.add_argument("--out", type=Path, default=ROOT / "dist/gigiradar-freenove.ota")
    args = parser.parse_args()
    if args.init:
        return init()
    if not KEY.is_file():
        raise SystemExit(f"Restore the signing key at {KEY} or set GIGI_SIGNING_KEY.")
    key = ser.load_pem_private_key(KEY.read_bytes(), password=None)
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(key.curve, ec.SECP256R1) or header_for(key) != PUBLIC.read_text():
        raise SystemExit("Signing key does not match src/ota_public.h")
    data, build = package(key, args.image.read_bytes())
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(data)
    print(f"Signed build {build} ({len(data)} bytes) at {args.out}")


if __name__ == "__main__":
    main()
