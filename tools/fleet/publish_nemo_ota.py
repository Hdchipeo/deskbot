"""Verify and publish a signed firmware release to the explicitly selected pilot devices."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import tempfile

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec, utils

ROOT = Path(__file__).resolve().parents[2]
CLOUD = ROOT / "cloud/deskbot-cloud"
KEY = ROOT / "firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_ota_key.h"


def sql(value):
    return "'" + str(value).replace("'", "''") + "'"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="signed update.bin with .manifest and .sig siblings")
    parser.add_argument("--device", action="append", required=True)
    parser.add_argument("--notes", default="Nemo OTA pilot")
    parser.add_argument("--wrangler", default="wrangler")
    parser.add_argument("--enable", action="store_true")
    parser.add_argument("--apply", action="store_true", help="upload and register on remote Cloudflare")
    args = parser.parse_args()
    source = args.image.resolve()
    image = source.read_bytes()
    manifest = source.with_suffix(".manifest").read_bytes()
    signature = source.with_suffix(".sig").read_bytes()
    if len(signature) != 64 or not 4096 <= len(image) <= 0x580000:
        raise ValueError("Invalid signature or app image length")
    public = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", KEY.read_text()))
    key = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), public)
    key.verify(utils.encode_dss_signature(int.from_bytes(signature[:32], "big"),
        int.from_bytes(signature[32:], "big")), manifest, ec.ECDSA(hashes.SHA256()))
    digest = hashlib.sha256(image).hexdigest()
    version = image[48:80].split(b"\0", 1)[0].decode("ascii")
    build = int(re.fullmatch(r"2\.6\.0-nemo\.([1-9][0-9]{0,8})", version)[1])
    release = f"nemo-{build}"
    expected = (f"nemo-ota-v1\nkey=pilot-p256\nboard=Deskbot-S3-AMOLED-175/580000/4e0000/v1\n"
        f"chip=esp32s3\nassets_abi=1\nrelease={release}\nbuild={build}\nversion={version}\n"
        f"size={len(image)}\nsha256={digest}\nartifact=firmware/update.bin\n").encode()
    if manifest != expected or any(not re.fullmatch(r"[a-z0-9][a-z0-9-]{2,22}", d) for d in args.device):
        raise ValueError("Invalid signed manifest or device identifier")
    artifact = f"nemo-ota/releases/{release}/{digest}.bin"
    values = (sql(release),str(build),sql(version),sql(manifest.decode()),sql(signature.hex()),
              sql(digest),str(len(image)),sql(artifact),sql(args.notes),str(int(args.enable)))
    commands = ["INSERT INTO ota_releases VALUES(" + ",".join(values) + ");"]
    commands.extend(f"INSERT INTO ota_release_devices VALUES({sql(release)},{sql(d)});" for d in args.device)
    print(f"Verified {version}, {len(image)} bytes, allowed devices: {', '.join(args.device)}")
    if not args.apply:
        print("Dry run; no cloud changes.")
        return
    subprocess.run([args.wrangler,"r2","object","put",f"deskbot-sd-staging/{artifact}",
        "--file",str(source),"--content-type","application/octet-stream","--remote"],cwd=CLOUD,check=True)
    with tempfile.TemporaryDirectory() as temp:
        path=Path(temp)/"release.sql"
        path.write_text("\n".join(commands))
        subprocess.run([args.wrangler,"d1","execute","NEMO_DB","--remote","--file",str(path)],cwd=CLOUD,check=True)


if __name__ == "__main__":
    main()
