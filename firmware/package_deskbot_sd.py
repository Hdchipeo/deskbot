"""Export the optional SD overlay after a successful Deskbot build."""
import hashlib
import os
from pathlib import Path
import sys
from zipfile import ZipFile, ZIP_DEFLATED


def package(build):
    image = (build / "xiaozhi.bin").read_bytes()
    if not (4096 <= len(image) <= 0x580000 and image[0] == 0xe9 and image[23] == 1
            and b"Deskbot-S3-AMOLED-175/580000/4e0000/v1" in image
            and hashlib.sha256(image[:-32]).digest() == image[-32:]):
        raise ValueError("Invalid Deskbot SD firmware")
    card = build / "sdcard"
    font = card / "fonts/font_noto_sans_common_30_4.bin"
    index = (build / "deskbot_font.idx").read_bytes()
    if index not in image or font.stat().st_size != int.from_bytes(index[:4], "little"):
        raise ValueError("Mismatch between Deskbot font and firmware")
    update = card / "firmware/update.bin"
    update.parent.mkdir(exist_ok=True)
    update.with_suffix(".tmp").write_bytes(image)
    os.replace(update.with_suffix(".tmp"), update)
    files = [font, update]
    signing_key = os.environ.get("NEMO_RELEASE_KEY")
    if signing_key:
        from sign_nemo_release import sign
        sign(update, Path(signing_key))
        files.extend([update.with_suffix(".manifest"), update.with_suffix(".sig")])
    else:
        for suffix in (".manifest", ".sig"):
            update.with_suffix(suffix).unlink(missing_ok=True)
        print("Unsigned bootstrap overlay; signed OTA requires NEMO_RELEASE_KEY")
    output = build / "deskbot-sd.zip"
    with ZipFile(output.with_suffix(".zip.tmp"), "w", ZIP_DEFLATED) as archive:
        for f in files:
            archive.write(f, f.relative_to(card))
    os.replace(output.with_suffix(".zip.tmp"), output)
    print(f"Deskbot SD overlay: {output}")


if __name__ == "__main__":
    package(Path(sys.argv[1]))
