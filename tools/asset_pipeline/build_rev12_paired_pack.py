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
import struct
import sys
import zlib
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "asset_pipeline"))

from deskbot_assets.clip_packer import (  # noqa: E402
    NGA1_FLAG_RAW_SEQUENTIAL,
    NGA1_FRAME_FLAG_RAW,
    lz4_block_compress,
    lz4_block_decompress,
)

SRC_BUNDLE = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_pilot_v1" / "media" / "v2_pilot"
OUT_PACK = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rev12_hybrid" / "staging_pack_pair"

_NGA_HDR_FMT = "<4sHHHHHHHII"
_NGA_ENT_FMT = "<IIHHHHIIIHHI"
_NGA_HDR_SZ = struct.calcsize(_NGA_HDR_FMT)
_NGA_ENT_SZ = struct.calcsize(_NGA_ENT_FMT)

_NGP_HDR_FMT = "<4sHHHHHHHIIIII"
_NGP_ENT_FMT = "<IIIIIHHIIIHHHHI"
_NGP_HDR_SZ = struct.calcsize(_NGP_HDR_FMT)
_NGP_ENT_SZ = struct.calcsize(_NGP_ENT_FMT)
assert _NGP_HDR_SZ == 38, f"expected 38B, got {_NGP_HDR_SZ}"
assert _NGP_ENT_SZ == 48, f"expected 48B, got {_NGP_ENT_SZ}"

NGP1_FLAG_ALLOW_LZ4 = 0x0002
NGP1_FRAME_RAW = 0
NGP1_FRAME_LZ4 = 1


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _load_nga1(path: Path) -> tuple[int, int, int, list[dict[str, Any]]]:
    data = path.read_bytes()
    magic, ver, flags, fc, cw, ch, _px, _py, _tb, _hcrc = struct.unpack_from(_NGA_HDR_FMT, data, 0)
    assert magic == b"NGA1" and ver == 1 and flags == NGA1_FLAG_RAW_SEQUENTIAL
    frames: list[dict[str, Any]] = []
    for i in range(fc):
        t_ms, dur_ms, rx, ry, rw, rh, _st, off, length, _cf, fflags, fcrc = struct.unpack_from(
            _NGA_ENT_FMT, data, _NGA_HDR_SZ + i * _NGA_ENT_SZ
        )
        assert rx == 0 and ry == 0 and rw == cw and rh == ch and fflags == NGA1_FRAME_FLAG_RAW
        payload = data[off : off + length]
        assert (zlib.crc32(payload) & 0xFFFFFFFF) == fcrc
        frames.append({
            "t_ms": t_ms,
            "dur_ms": dur_ms,
            "w": rw,
            "h": rh,
            "payload": payload,
            "crc32": fcrc,
        })
    duration_ms = (frames[-1]["t_ms"] + frames[-1]["dur_ms"]) if frames else 0
    return cw, ch, duration_ms, frames


def _encode_layer(raw: bytes) -> tuple[bytes, int]:
    comp = lz4_block_compress(raw, hc=True, hc_level=9)
    if len(comp) < len(raw):
        return comp, NGP1_FRAME_LZ4
    return raw, NGP1_FRAME_RAW


def _pack_ngp1(l2_path: Path, l3_path: Path | None, out_path: Path) -> dict[str, Any]:
    l2_w, l2_h, l2_dur, l2_frames = _load_nga1(l2_path)
    l3_w = 0
    l3_h = 0
    l3_dur = 0
    l3_frames: list[dict[str, Any]] = []
    if l3_path is not None:
        l3_w, l3_h, l3_dur, l3_frames = _load_nga1(l3_path)

    pair_count = len(l2_frames)
    assert pair_count > 0
    l2_max_raw = l2_w * l2_h * 3
    l3_max_raw = l3_w * l3_h * 3 if l3_frames else 0

    data_offset = _NGP_HDR_SZ + pair_count * _NGP_ENT_SZ
    cur_offset = data_offset
    entries: list[bytes] = []
    blobs: list[bytes] = []
    total_raw = 0
    total_comp = 0
    max_pair_bytes = 0

    for i, f2 in enumerate(l2_frames):
        raw2 = f2["payload"]
        crc2 = f2["crc32"]
        wire2, fl2 = _encode_layer(raw2)
        total_raw += len(raw2)
        total_comp += len(wire2)

        # Verify decode parity immediately
        dec2 = lz4_block_decompress(wire2, len(raw2)) if fl2 == NGP1_FRAME_LZ4 else wire2
        assert dec2 == raw2 and (zlib.crc32(dec2) & 0xFFFFFFFF) == crc2

        if l3_frames:
            # Align L3 frame at L2 timestamp (wrapping smoothly if L3 clip is shorter, e.g. art_l3 46 vs art_l2 92)
            t3 = f2["t_ms"] % l3_dur if l3_dur > 0 else 0
            f3 = l3_frames[0]
            for cand in l3_frames:
                if cand["t_ms"] <= t3:
                    f3 = cand
                else:
                    break
            raw3 = f3["payload"]
            crc3 = f3["crc32"]
            wire3, fl3 = _encode_layer(raw3)
            total_raw += len(raw3)
            total_comp += len(wire3)
            dec3 = lz4_block_decompress(wire3, len(raw3)) if fl3 == NGP1_FRAME_LZ4 else wire3
            assert dec3 == raw3 and (zlib.crc32(dec3) & 0xFFFFFFFF) == crc3
            l3_len = len(wire3)
            pair_blob = wire2 + wire3
        else:
            crc3 = 0
            fl3 = 0
            l3_len = 0
            pair_blob = wire2

        pair_bytes = len(pair_blob)
        max_pair_bytes = max(max_pair_bytes, pair_bytes)
        entries.append(struct.pack(
            _NGP_ENT_FMT,
            f2["t_ms"],
            f2["dur_ms"],
            cur_offset,
            pair_bytes,
            len(wire2),
            fl2,
            fl3,
            crc2,
            l3_len,
            crc3,
            l2_w,
            l2_h,
            l3_w,
            l3_h,
            0,  # reserved
        ))
        blobs.append(pair_blob)
        cur_offset += pair_bytes

    hdr_wo_crc = struct.pack(
        _NGP_HDR_FMT[:-1],
        b"NGP1",
        1,
        NGP1_FLAG_ALLOW_LZ4,
        pair_count,
        l2_w,
        l2_h,
        l3_w,
        l3_h,
        1000,
        l2_dur,
        l2_max_raw,
        l3_max_raw,
    )
    hdr_crc = zlib.crc32(hdr_wo_crc) & 0xFFFFFFFF
    hdr = hdr_wo_crc + struct.pack("<I", hdr_crc)
    assert len(hdr) == _NGP_HDR_SZ

    out_bytes = hdr + b"".join(entries) + b"".join(blobs)
    out_path.write_bytes(out_bytes)
    return {
        "file": out_path.name,
        "pair_count": pair_count,
        "bytes": len(out_bytes),
        "raw_payload_bytes": total_raw,
        "comp_payload_bytes": total_comp,
        "pct_vs_raw": round((1.0 - total_comp / total_raw) * 100.0, 2),
        "max_pair_bytes": max_pair_bytes,
        "l2_wh": [l2_w, l2_h],
        "l3_wh": [l3_w, l3_h],
        "duration_ms": l2_dur,
        "sha256": _sha256_file(out_path),
    }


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
        pair_summaries[sc_id] = _pack_ngp1(SRC_BUNDLE / l2_name, l3_path, OUT_PACK / ngp_name)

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
