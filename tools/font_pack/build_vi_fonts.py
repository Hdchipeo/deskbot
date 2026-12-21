#!/usr/bin/env python3
"""Build lightweight Vietnamese + ASCII CBIN (.bin) font packs for Deskbot-2 microSD (/sdcard/fonts/).

Generates 12 compact LVGL9 CBIN files (bpp=4, ~35-100 KB each) for:
  - noto_sans_{16,20,24,30}.bin
  - be_vietnam_{16,20,24,30}.bin
  - nunito_{16,20,24,30}.bin

Uses 78/lv_font_conv (exact format expected by cbin_font_create() in XiaoZhi firmware).
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CACHE_DIR = ROOT / ".cache" / "vi_fonts"
CONVERTER_DIR = CACHE_DIR / "lv_font_conv"
CONVERTER_COMMIT = "c420999fe79adb0bc2a480c4a64fd33fc6e34519"
DEFAULT_OUT_DIR = ROOT / "assets" / "sd_fonts"

SIZES = (16, 20, 24, 30)

# ASCII + Latin-1 + complete Vietnamese precomposed diacritics + common punctuation & VND sign
VIETNAMESE_RANGES = (
    "0x20-0x7E,"
    "0xA0-0xFF,"
    "0x0102-0x0103,"
    "0x0110-0x0111,"
    "0x0128-0x0129,"
    "0x0168-0x0169,"
    "0x01A0-0x01A1,"
    "0x01AF-0x01B0,"
    "0x1EA0-0x1EF9,"
    "0x2013-0x2014,"
    "0x2018-0x201D,"
    "0x2026,"
    "0x20AB"
)

FONT_SOURCES = {
    "noto_sans": {
        "local_candidates": [
            ROOT / "firmware/xiaozhi-esp32/managed_components/78__xiaozhi-fonts/source/Noto_Sans/static/NotoSans-Regular.ttf",
        ],
        "url": "https://github.com/notofonts/notofonts.github.io/raw/main/fonts/NotoSans/hinted/ttf/NotoSans-Regular.ttf",
        "filename": "NotoSans-Regular.ttf",
    },
    "be_vietnam": {
        "local_candidates": [],
        "url": "https://github.com/bettergui/BeVietnamPro/raw/main/fonts/ttf/BeVietnamPro-Regular.ttf",
        "filename": "BeVietnamPro-Regular.ttf",
    },
    "nunito": {
        "local_candidates": [],
        "url": "https://github.com/google/fonts/raw/main/ofl/nunito/Nunito%5Bwght%5D.ttf",
        "filename": "Nunito-Regular.ttf",
    },
}


def ensure_cbin_converter() -> list[str]:
    existing = ROOT / "firmware/xiaozhi-esp32/managed_components/78__xiaozhi-fonts/build/tools/lv_font_conv/lv_font_conv.js"
    if existing.exists():
        return ["node", str(existing)]
    marker = CONVERTER_DIR / ".installed-commit"
    if not marker.exists() or marker.read_text(encoding="utf-8").strip() != CONVERTER_COMMIT:
        if CONVERTER_DIR.exists():
            shutil.rmtree(CONVERTER_DIR)
        CONVERTER_DIR.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            ["git", "clone", "--quiet", "https://github.com/78/lv_font_conv.git", str(CONVERTER_DIR)],
            check=True,
        )
        subprocess.run(["git", "-C", str(CONVERTER_DIR), "checkout", "--quiet", CONVERTER_COMMIT], check=True)
        subprocess.run(["npm", "ci", "--omit=dev", "--ignore-scripts"], cwd=CONVERTER_DIR, check=True)
        marker.write_text(CONVERTER_COMMIT + "\n", encoding="utf-8")
    return ["node", str(CONVERTER_DIR / "lv_font_conv.js")]


def resolve_ttf(family: str) -> Path:
    spec = FONT_SOURCES[family]
    for candidate in spec["local_candidates"]:
        if candidate.exists():
            return candidate
    ttf_path = CACHE_DIR / "ttf" / spec["filename"]
    if ttf_path.exists() and ttf_path.stat().st_size > 1024:
        return ttf_path
    ttf_path.parent.mkdir(parents=True, exist_ok=True)
    print(f"Downloading {family} ({spec['url']})...")
    urllib.request.urlretrieve(spec["url"], ttf_path)
    return ttf_path


def build_fonts(out_dir: Path, families: list[str], sizes: tuple[int, ...]) -> None:
    converter = ensure_cbin_converter()
    out_dir.mkdir(parents=True, exist_ok=True)

    for family in families:
        ttf_path = resolve_ttf(family)
        for size in sizes:
            out_file = out_dir / f"{family}_{size}.bin"
            cmd = converter + [
                "--no-compress",
                "--no-prefilter",
                "--force-fast-kern-format",
                "--font", str(ttf_path),
                "--format", "cbin",
                "--bpp", "4",
                "--size", str(size),
                "-r", VIETNAMESE_RANGES,
                "-o", str(out_file),
            ]
            subprocess.run(cmd, check=True)
            print(f"Built {out_file} ({out_file.stat().st_size / 1024:.1f} KB)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Build Vietnamese CBIN subtitle fonts for Deskbot-2 microSD")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR, help="Output directory (default: assets/sd_fonts)")
    parser.add_argument(
        "--families",
        nargs="+",
        default=list(FONT_SOURCES.keys()),
        choices=list(FONT_SOURCES.keys()),
        help="Font families to build",
    )
    args = parser.parse_args()
    build_fonts(args.out, args.families, SIZES)


if __name__ == "__main__":
    main()
