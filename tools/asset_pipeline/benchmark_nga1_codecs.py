#!/usr/bin/env python3
"""Benchmarks RAW vs RLE8 vs RLE16+8 vs LZ4-default vs LZ4-HC9 on all Rev.5 pilot NGA1 frames.

Writes isolated Rev.9 LZ4 staging pack and benchmark artifacts strictly under
`scenarios/dist/nemo_graphics_v2_rev9_codec/` (never modifies `nemo_graphics_v2_pilot_v1/`).
"""

from __future__ import annotations

import csv
import hashlib
import json
import random
import shutil
import struct
import sys
import time
import zlib
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "tools" / "asset_pipeline"))

from deskbot_assets.clip_packer import (  # noqa: E402
    NGA1_FLAG_ALLOW_LZ4,
    NGA1_FLAG_RAW_SEQUENTIAL,
    NGA1_FRAME_FLAG_LZ4,
    NGA1_FRAME_FLAG_RAW,
    lz4_block_compress,
    lz4_block_decompress,
    pack_nga1_raw_payloads,
    verify_nga1,
)

SRC_BUNDLE = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_pilot_v1" / "media" / "v2_pilot"
OUT_ROOT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rev9_codec"
OUT_PACK = OUT_ROOT / "staging_pack_lz4"
CLIP_FILES = ("cof_l2.nga", "cof_l3.nga", "wrk_l2.nga", "art_l2.nga", "art_l3.nga")

_HDR_FMT = "<4sHHHHHHHII"
_ENT_FMT = "<IIHHHHIIIHHI"
_HDR_SZ = struct.calcsize(_HDR_FMT)
_ENT_SZ = struct.calcsize(_ENT_FMT)


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _pct(vals: list[float] | list[int], q: float) -> float:
    s = sorted(vals)
    return float(s[min(len(s) - 1, int(len(s) * q))])


def _rle8_enc(data: bytes) -> bytes:
    out = bytearray()
    n = len(data)
    i = 0
    while i < n:
        j = i + 1
        while j < n and data[j] == data[i] and (j - i) < 129:
            j += 1
        run = j - i
        if run >= 3:
            out.append(257 - run)
            out.append(data[i])
            i = j
        else:
            lit_start = i
            i += 1
            while i < n and (i - lit_start) < 128:
                if i + 2 < n and data[i] == data[i + 1] == data[i + 2]:
                    break
                i += 1
            out.append((i - lit_start) - 1)
            out.extend(data[lit_start:i])
    return bytes(out)


def _rle8_dec(src: bytes, raw_len: int) -> bytes:
    out = bytearray()
    i = 0
    n = len(src)
    while i < n:
        hdr = src[i]
        i += 1
        if hdr < 128:
            cnt = hdr + 1
            out.extend(src[i : i + cnt])
            i += cnt
        else:
            cnt = 257 - hdr
            out.extend(bytes([src[i]]) * cnt)
            i += 1
    assert len(out) == raw_len
    return bytes(out)


def _rle16_enc(data: bytes) -> bytes:
    out = bytearray()
    n = len(data) // 2
    mv = memoryview(data)
    i = 0
    while i < n:
        val = mv[i * 2 : i * 2 + 2]
        j = i + 1
        while j < n and mv[j * 2 : j * 2 + 2] == val and (j - i) < 129:
            j += 1
        run = j - i
        if run >= 2:
            out.append(257 - run)
            out.extend(val)
            i = j
        else:
            lit_start = i
            i += 1
            while i < n and (i - lit_start) < 128:
                if i + 1 < n and mv[i * 2 : i * 2 + 2] == mv[(i + 1) * 2 : (i + 1) * 2 + 2]:
                    break
                i += 1
            out.append((i - lit_start) - 1)
            out.extend(mv[lit_start * 2 : i * 2])
    return bytes(out)


def _rle16_dec(src: bytes, raw_len: int) -> bytes:
    out = bytearray()
    i = 0
    n = len(src)
    while i < n:
        hdr = src[i]
        i += 1
        if hdr < 128:
            cnt = (hdr + 1) * 2
            out.extend(src[i : i + cnt])
            i += cnt
        else:
            cnt = 257 - hdr
            out.extend(src[i : i + 2] * cnt)
            i += 2
    assert len(out) == raw_len
    return bytes(out)


def _rle_planar_enc(data: bytes, w: int, h: int) -> bytes:
    rgb_len = w * h * 2
    c_rgb = _rle16_enc(data[:rgb_len])
    c_a = _rle8_enc(data[rgb_len:])
    return struct.pack("<II", len(c_rgb), len(c_a)) + c_rgb + c_a


def _rle_planar_dec(src: bytes, w: int, h: int) -> bytes:
    l_rgb, l_a = struct.unpack_from("<II", src, 0)
    rgb = _rle16_dec(src[8 : 8 + l_rgb], w * h * 2)
    alpha = _rle8_dec(src[8 + l_rgb : 8 + l_rgb + l_a], w * h)
    return rgb + alpha


def main() -> int:
    OUT_ROOT.mkdir(parents=True, exist_ok=True)
    if OUT_PACK.exists():
        shutil.rmtree(OUT_PACK)
    OUT_PACK.mkdir(parents=True, exist_ok=True)

    # Verify incompressible frame automatically falls back to RAW.
    rng = random.Random(20261225)
    incomp = rng.randbytes(32 * 32 * 3)
    incomp_nga = pack_nga1_raw_payloads([incomp], (32, 32), [0], [50], compression="lz4")
    incomp_info = verify_nga1(incomp_nga)
    assert incomp_info["codec_summary"]["raw_frames"] == 1
    assert incomp_info["codec_summary"]["lz4_frames"] == 0
    assert incomp_info["flags"] == NGA1_FLAG_RAW_SEQUENTIAL

    per_frame_rows: list[dict[str, Any]] = []
    clip_summaries: list[dict[str, Any]] = []
    checksum_lines: list[str] = []
    total_frames = 0
    total_raw_payload = 0
    total_lz4_payload = 0

    for fname in CLIP_FILES:
        src_path = SRC_BUNDLE / fname
        src_bytes = src_path.read_bytes()
        magic, ver, flags, fc, cw, ch, px_q8, py_q8, _tb, _hcrc = struct.unpack_from(_HDR_FMT, src_bytes, 0)
        assert magic == b"NGA1" and ver == 1 and flags == NGA1_FLAG_RAW_SEQUENTIAL

        raw_payloads: list[bytes] = []
        ts_list: list[int] = []
        dur_list: list[int] = []
        stats: dict[str, list[float]] = {
            "raw": [],
            "rle8": [],
            "rle_planar": [],
            "lz4_def": [],
            "lz4_hc9": [],
            "rle8_dec_us": [],
            "rle_planar_dec_us": [],
            "lz4_def_dec_us": [],
            "lz4_hc9_dec_us": [],
        }

        for idx in range(fc):
            t_ms, dur_ms, rx, ry, rw, rh, _stride, off, length, _cf, fflags, fcrc = struct.unpack_from(
                _ENT_FMT, src_bytes, _HDR_SZ + idx * _ENT_SZ
            )
            assert rx == 0 and ry == 0 and rw == cw and rh == ch and fflags == NGA1_FRAME_FLAG_RAW
            payload = src_bytes[off : off + length]
            assert (zlib.crc32(payload) & 0xFFFFFFFF) == fcrc
            rgb_len = rw * rh * 2
            raw_payloads.append(payload)
            ts_list.append(t_ms)
            dur_list.append(dur_ms)

            # RLE8
            c_r8 = _rle8_enc(payload)
            t0 = time.perf_counter()
            d_r8 = _rle8_dec(c_r8, length)
            dt_r8 = (time.perf_counter() - t0) * 1e6
            assert d_r8[:rgb_len] == payload[:rgb_len] and d_r8[rgb_len:] == payload[rgb_len:]

            # RLE16+8 planar
            c_rp = _rle_planar_enc(payload, rw, rh)
            t0 = time.perf_counter()
            d_rp = _rle_planar_dec(c_rp, rw, rh)
            dt_rp = (time.perf_counter() - t0) * 1e6
            assert d_rp[:rgb_len] == payload[:rgb_len] and d_rp[rgb_len:] == payload[rgb_len:]

            # LZ4-default
            c_l4 = lz4_block_compress(payload, hc=False)
            t0 = time.perf_counter()
            d_l4 = lz4_block_decompress(c_l4, length)
            dt_l4 = (time.perf_counter() - t0) * 1e6
            assert d_l4[:rgb_len] == payload[:rgb_len] and d_l4[rgb_len:] == payload[rgb_len:]

            # LZ4-HC9
            c_hc = lz4_block_compress(payload, hc=True, hc_level=9)
            t0 = time.perf_counter()
            d_hc = lz4_block_decompress(c_hc, length)
            dt_hc = (time.perf_counter() - t0) * 1e6
            assert d_hc[:rgb_len] == payload[:rgb_len] and d_hc[rgb_len:] == payload[rgb_len:]
            assert (zlib.crc32(d_hc) & 0xFFFFFFFF) == fcrc

            stats["raw"].append(length)
            stats["rle8"].append(len(c_r8))
            stats["rle_planar"].append(len(c_rp))
            stats["lz4_def"].append(len(c_l4))
            stats["lz4_hc9"].append(len(c_hc))
            stats["rle8_dec_us"].append(dt_r8)
            stats["rle_planar_dec_us"].append(dt_rp)
            stats["lz4_def_dec_us"].append(dt_l4)
            stats["lz4_hc9_dec_us"].append(dt_hc)

            per_frame_rows.append({
                "clip": fname,
                "frame_idx": idx,
                "timestamp_ms": t_ms,
                "raw_bytes": length,
                "rle8_bytes": len(c_r8),
                "rle_planar_bytes": len(c_rp),
                "lz4_def_bytes": len(c_l4),
                "lz4_hc9_bytes": len(c_hc),
                "lz4_hc9_saved_pct": round((1.0 - len(c_hc) / length) * 100.0, 2),
                "lz4_hc9_py_ctypes_dec_us": round(dt_hc, 2),
                "crc32": f"0x{fcrc:08X}",
            })

        # Pack isolated Rev.9 LZ4-HC9 NGA1 file and verify full parity against RAW source.
        lz4_nga = pack_nga1_raw_payloads(
            raw_payloads,
            (cw, ch),
            ts_list,
            dur_list,
            pivot_norm=(px_q8 / 256.0, py_q8 / 256.0),
            compression="lz4",
            hc_level=9,
        )
        lz4_info = verify_nga1(lz4_nga)
        assert lz4_info["frame_count"] == fc
        assert lz4_info["flags"] == (NGA1_FLAG_RAW_SEQUENTIAL | NGA1_FLAG_ALLOW_LZ4)
        dst_nga = OUT_PACK / fname
        dst_nga.write_bytes(lz4_nga)
        checksum_lines.append(f"{_sha256_file(dst_nga)}  {fname}")

        raw_sum = int(sum(stats["raw"]))
        total_frames += fc
        total_raw_payload += raw_sum
        total_lz4_payload += int(sum(stats["lz4_hc9"]))

        def _codec_stat(key: str) -> dict[str, Any]:
            tot = int(sum(stats[key]))
            return {
                "total_bytes": tot,
                "saved_pct": round((1.0 - tot / raw_sum) * 100.0, 2),
                "p50_bytes": int(_pct(stats[key], 0.50)),
                "p95_bytes": int(_pct(stats[key], 0.95)),
                "max_bytes": int(max(stats[key])),
            }

        # Project DB-001 SDMMC 1-bit 20 MHz read time using measured Rev.8 ~1.09 MiB/s steady rate.
        est_sd_bps = 1.09 * 1024.0 * 1024.0
        clip_summaries.append({
            "clip": fname,
            "width": cw,
            "height": ch,
            "frame_count": fc,
            "raw_file_bytes": len(src_bytes),
            "lz4_file_bytes": len(lz4_nga),
            "raw_bytes_per_frame": int(stats["raw"][0]),
            "codecs": {
                "raw": _codec_stat("raw"),
                "rle8": _codec_stat("rle8"),
                "rle_planar_16_8": _codec_stat("rle_planar"),
                "lz4_default": _codec_stat("lz4_def"),
                "lz4_hc9": _codec_stat("lz4_hc9"),
            },
            "host_py_dec_us": {
                "rle8_p50_p95_max": [round(_pct(stats["rle8_dec_us"], 0.5), 1), round(_pct(stats["rle8_dec_us"], 0.95), 1), round(max(stats["rle8_dec_us"]), 1)],
                "rle_planar_p50_p95_max": [round(_pct(stats["rle_planar_dec_us"], 0.5), 1), round(_pct(stats["rle_planar_dec_us"], 0.95), 1), round(max(stats["rle_planar_dec_us"]), 1)],
                "lz4_def_p50_p95_max": [round(_pct(stats["lz4_def_dec_us"], 0.5), 1), round(_pct(stats["lz4_def_dec_us"], 0.95), 1), round(max(stats["lz4_def_dec_us"]), 1)],
                "lz4_hc9_p50_p95_max": [round(_pct(stats["lz4_hc9_dec_us"], 0.5), 1), round(_pct(stats["lz4_hc9_dec_us"], 0.95), 1), round(max(stats["lz4_hc9_dec_us"]), 1)],
            },
            "lz4_verify_codec_summary": lz4_info["codec_summary"],
            "est_db001_sd_read_ms_p50": {
                "raw": round(stats["raw"][0] / est_sd_bps * 1000.0, 2),
                "lz4_hc9": round(_pct(stats["lz4_hc9"], 0.5) / est_sd_bps * 1000.0, 2),
            },
            "psram_comp_scratch_bytes": lz4_info["codec_summary"]["max_compressed_bytes"],
        })
        print(
            f"{fname:12s} {cw}x{ch} fc={fc:2d} | RAW={stats['raw'][0]:.0f}B -> "
            f"RLE8={_codec_stat('rle8')['saved_pct']}% RLE16+8={_codec_stat('rle_planar')['saved_pct']}% "
            f"LZ4def={_codec_stat('lz4_def')['saved_pct']}% LZ4HC9={_codec_stat('lz4_hc9')['saved_pct']}% "
            f"(p50/p95/max={int(_pct(stats['lz4_hc9'],0.5))}/{int(_pct(stats['lz4_hc9'],0.95))}/{int(max(stats['lz4_hc9']))}B)",
            flush=True,
        )

    # Copy fallback .bin sprites + manifest.json unchanged into isolated Rev.9 staging pack.
    for extra in sorted(SRC_BUNDLE.iterdir()):
        if extra.suffix == ".bin" or extra.name == "manifest.json":
            dst = OUT_PACK / extra.name
            shutil.copy2(extra, dst)
            checksum_lines.append(f"{_sha256_file(dst)}  {extra.name}")
    (OUT_PACK / "SHA256SUMS").write_text("\n".join(sorted(checksum_lines)) + "\n", encoding="utf-8")

    # Write CSV & summary JSON.
    csv_path = OUT_ROOT / "codec_benchmark_per_frame.csv"
    with csv_path.open("w", newline="", encoding="utf-8") as fh:
        wr = csv.DictWriter(fh, fieldnames=list(per_frame_rows[0].keys()))
        wr.writeheader()
        wr.writerows(per_frame_rows)

    summary = {
        "selected_codec": "lz4_hc9_block_with_raw_fallback",
        "source_bundle": str(SRC_BUNDLE.relative_to(REPO_ROOT)),
        "rev9_lz4_staging_pack": str(OUT_PACK.relative_to(REPO_ROOT)),
        "total_frames_verified": total_frames,
        "rgb565_alpha_crc32_byte_exact": True,
        "incompressible_raw_fallback_verified": True,
        "total_raw_payload_bytes": total_raw_payload,
        "total_lz4_payload_bytes": total_lz4_payload,
        "total_saved_pct": round((1.0 - total_lz4_payload / total_raw_payload) * 100.0, 2),
        "projected_db001_sd_rate_mib_per_s": 1.09,
        "projected_dual_layer_read_ms_p50": {
            "coffee_raw": round((84564 + 24480) / (1.09 * 1024 * 1024) * 1000.0, 1),
            "coffee_lz4_hc9": round((clip_summaries[0]["codecs"]["lz4_hc9"]["p50_bytes"] + clip_summaries[1]["codecs"]["lz4_hc9"]["p50_bytes"]) / (1.09 * 1024 * 1024) * 1000.0, 1),
            "art_studio_raw": round((91008 + 40800) / (1.09 * 1024 * 1024) * 1000.0, 1),
            "art_studio_lz4_hc9": round((clip_summaries[3]["codecs"]["lz4_hc9"]["p50_bytes"] + clip_summaries[4]["codecs"]["lz4_hc9"]["p50_bytes"]) / (1.09 * 1024 * 1024) * 1000.0, 1),
            "target_12fps_budget_ms": 83.3,
        },
        "psram_scratch_dual_layer_bytes": {
            "art_studio": clip_summaries[3]["psram_comp_scratch_bytes"] + clip_summaries[4]["psram_comp_scratch_bytes"],
            "coffee": clip_summaries[0]["psram_comp_scratch_bytes"] + clip_summaries[1]["psram_comp_scratch_bytes"],
            "workout": clip_summaries[2]["psram_comp_scratch_bytes"],
            "internal_dma_sram_added_bytes": 0,
            "legacy_raw_scratch_bytes": 0,
        },
        "clips": clip_summaries,
    }
    sum_path = OUT_ROOT / "codec_benchmark_summary.json"
    sum_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"TOTAL: {total_frames} frames, {total_raw_payload/1048576:.2f} MiB -> {total_lz4_payload/1048576:.2f} MiB ({summary['total_saved_pct']}% saved)")
    print(f"SAVED: {sum_path} & {csv_path} & {OUT_PACK}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
