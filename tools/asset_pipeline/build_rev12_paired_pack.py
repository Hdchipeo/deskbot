#!/usr/bin/env python3
"""Builds the isolated Rev.12-C NGP1 sequential paired L2+L3 staging pack.

Reads untouched Rev.5 RAW clips from `scenarios/dist/nemo_graphics_v2_pilot_v1/media/v2_pilot/`
and writes `scenarios/dist/nemo_graphics_v2_rev12_hybrid/staging_pack_pair/`:
  - cof_pair.ngp (L2 + L3 aligned, LZ4-HC9 w/ RAW fallback + per-layer CRC32)
  - wrk_pair.ngp (L2 single-layer, LZ4-HC9 w/ RAW fallback + CRC32)
  - art_pair.ngp (L2 + L3 aligned, LZ4-HC9 w/ RAW fallback + per-layer CRC32)
  - 5 static .bin fallbacks copied verbatim
  - manifest.json (adds optional "pair_nga" field per scene; preserves legacy fields)
  - SHA256SUMS (exact digests for all 9 files)

Verifies 100% byte-for-byte RGB565 + A8 + CRC32 parity for EVERY paired frame.
"""

from __future__ import annotations

import hashlib
import json
import shutil
import sys
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "asset_pipeline"))

from deskbot_assets.clip_packer import pack_ngp1_from_raw_ngas  # noqa: E402

SRC_BUNDLE = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_pilot_v1" / "media" / "v2_pilot"
OUT_PACK = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rev12_hybrid" / "staging_pack_pair"


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> int:
    if OUT_PACK.exists():
        shutil.rmtree(OUT_PACK)
    OUT_PACK.mkdir(parents=True, exist_ok=True)

    specs = [
        ("art_studio", "art_l2.nga", "art_l3.nga", "art_pair.ngp"),
        ("coffee", "cof_l2.nga", "cof_l3.nga", "cof_pair.ngp"),
        ("workout", "wrk_l2.nga", None, "wrk_pair.ngp"),
    ]
    pair_summaries: dict[str, Any] = {}
    for sc_id, l2_name, l3_name, ngp_name in specs:
        l3_path = (SRC_BUNDLE / l3_name) if l3_name else None
        pair_summaries[sc_id] = pack_ngp1_from_raw_ngas(SRC_BUNDLE / l2_name, l3_path, OUT_PACK / ngp_name)

    # Copy 5 static fallback .bin files verbatim
    bin_files = ("art_l2.bin", "art_l3.bin", "cof_l2.bin", "cof_l3.bin", "wrk_l2.bin")
    for bf in bin_files:
        shutil.copy2(SRC_BUNDLE / bf, OUT_PACK / bf)

    # Clone manifest.json with pack_revision and optional "pair_nga" field per scene
    mf = json.loads((SRC_BUNDLE / "manifest.json").read_text(encoding="utf-8"))
    mf["pack_revision"] = "rev12-pair-v1"
    for sc in mf["scenes"]:
        sid = sc["id"]
        if sid in pair_summaries:
            sc["pair_nga"] = pair_summaries[sid]["file"]
    (OUT_PACK / "manifest.json").write_text(json.dumps(mf, indent=2) + "\n", encoding="utf-8")

    # Write SHA256SUMS for all 9 allowlisted files
    ordered_files = [
        "manifest.json",
        "art_pair.ngp",
        "art_l2.bin",
        "art_l3.bin",
        "cof_pair.ngp",
        "cof_l2.bin",
        "cof_l3.bin",
        "wrk_pair.ngp",
        "wrk_l2.bin",
    ]
    sums_lines = [f"{_sha256_file(OUT_PACK / fn)}  {fn}" for fn in ordered_files]
    (OUT_PACK / "SHA256SUMS").write_text("\n".join(sums_lines) + "\n", encoding="utf-8")

    print(f"NGP1_PACK_OK out={OUT_PACK}")
    for sid, info in pair_summaries.items():
        print(f"  {sid:10s}: {info['file']} pairs={info['pair_count']} size={info['bytes']}B "
              f"max_pair={info['max_pair_bytes']}B vsRAW=-{info['pct_vs_raw']}% sha={info['sha256']}")
    print("SHA256SUMS:")
    for ln in sums_lines:
        print(" ", ln)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
