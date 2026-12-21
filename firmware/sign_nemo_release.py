"""Sign a Nemo app image using a P-256 release key held outside the repository."""
import argparse
import hashlib
from pathlib import Path
import re

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils


def sign(image_path, key_path):
    image = image_path.read_bytes()
    version = image[48:80].split(b"\0", 1)[0].decode("ascii")
    match = re.fullmatch(r"2\.6\.0-nemo\.([1-9][0-9]{0,8})", version)
    if not match or not 4096 <= len(image) <= 0x580000:
        raise ValueError("Invalid Nemo version or image size")
    if hashlib.sha256(image[:-32]).digest() != image[-32:]:
        raise ValueError("Invalid appended image digest")
    build = match[1]
    manifest = (
        "nemo-ota-v1\nkey=pilot-p256\nboard=Deskbot-S3-AMOLED-175/580000/4e0000/v1\n"
        f"chip=esp32s3\nassets_abi=1\nrelease=nemo-{build}\nbuild={build}\nversion={version}\n"
        f"size={len(image)}\nsha256={hashlib.sha256(image).hexdigest()}\nartifact=firmware/update.bin\n"
    ).encode("ascii")
    key = serialization.load_pem_private_key(key_path.read_bytes(), password=None)
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(key.curve, ec.SECP256R1):
        raise ValueError("Expected P-256 signing key")
    header = Path(__file__).parent / "xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_ota_key.h"
    pinned = bytes(int(value, 16) for value in re.findall(r"0x([0-9a-f]{2})", header.read_text()))
    if key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint) != pinned:
        raise ValueError("Signing key does not match pinned pilot public key")
    r, s = utils.decode_dss_signature(key.sign(manifest, ec.ECDSA(hashes.SHA256())))
    image_path.with_suffix(".manifest").write_bytes(manifest)
    image_path.with_suffix(".sig").write_bytes(r.to_bytes(32, "big") + s.to_bytes(32, "big"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("image", type=Path)
    parser.add_argument("--key", type=Path, required=True)
    args = parser.parse_args()
    sign(args.image, args.key)
