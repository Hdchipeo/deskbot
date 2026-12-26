#!/usr/bin/env python3
"""Offline Rev.13 Motion Compiler research benchmark on Mac mini (NO changes to robot SD packs).

Compares 4 lossless strategies across all 350 Rev.5 pilot NGA1 frames:
  A: Full-frame LZ4-HC9 (Rev.9/11d baseline)
  B: Keyframe + independent changed tiles (tile_idx + LZ4-HC9 tile payload)
  C: Keyframe + XOR-delta changed tiles (prev_tile ^ cur_tile -> LZ4-HC9)
  D: Keyframe + full-frame XOR delta (prev_frame ^ cur_frame -> LZ4-HC9)

Every strategy verifies 350/350 byte-exact RGB565 + A8 + CRC32 parity against Rev.5 RAW source.
"""

from __future__ import annotations

import csv
import json
import math
import struct
import sys
import time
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
OUT_DIR = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rev12_hybrid" / "rev13_compiler_study"
CLIP_FILES = ("cof_l2.nga", "cof_l3.nga", "wrk_l2.nga", "art_l2.nga", "art_l3.nga")

_HDR_FMT = "<4sHHHHHHHII"
_ENT_FMT = "<IIHHHHIIIHHI"
_HDR_SZ = struct.calcsize(_HDR_FMT)
_ENT_SZ = struct.calcsize(_ENT_FMT)


def _pct(vals: list[float] | list[int], q: float) -> float:
    if not vals:
        return 0.0
    s = sorted(vals)
    return float(s[min(len(s) - 1, int(len(s) * q))])


def _xor_bytes(a: bytes, b: bytes) -> bytes:
    ia = int.from_bytes(a, "little")
    ib = int.from_bytes(b, "little")
    return (ia ^ ib).to_bytes(len(a), "little")


def _extract_tile(frame: bytes, w: int, h: int, tx: int, ty: int, tw: int, th: int) -> bytes:
    """Extracts planar RGB565+A8 tile bytes for tile (tx, ty) of size (tw, th)."""
    x0 = tx * tw
    y0 = ty * th
    cw = min(tw, w - x0)
    ch = min(th, h - y0)
    rgb_plane = w * h * 2
    out = bytearray(cw * ch * 3)
    rgb_out_len = cw * ch * 2
    dst_r = 0
    dst_a = rgb_out_len
    for ry in range(ch):
        sy = y0 + ry
        r_off = (sy * w + x0) * 2
        a_off = rgb_plane + sy * w + x0
        out[dst_r : dst_r + cw * 2] = frame[r_off : r_off + cw * 2]
        out[dst_a : dst_a + cw] = frame[a_off : a_off + cw]
        dst_r += cw * 2
        dst_a += cw
    return bytes(out)


def _blit_tile(dst: bytearray, w: int, h: int, tx: int, ty: int, tw: int, th: int, tile: bytes, xor_mode: bool) -> None:
    x0 = tx * tw
    y0 = ty * th
    cw = min(tw, w - x0)
    ch = min(th, h - y0)
    rgb_plane = w * h * 2
    rgb_t_len = cw * ch * 2
    src_r = 0
    src_a = rgb_t_len
    for ry in range(ch):
        sy = y0 + ry
        r_off = (sy * w + x0) * 2
        a_off = rgb_plane + sy * w + x0
        if xor_mode:
            dst[r_off : r_off + cw * 2] = _xor_bytes(bytes(dst[r_off : r_off + cw * 2]), tile[src_r : src_r + cw * 2])
            dst[a_off : a_off + cw] = _xor_bytes(bytes(dst[a_off : a_off + cw]), tile[src_a : src_a + cw])
        else:
            dst[r_off : r_off + cw * 2] = tile[src_r : src_r + cw * 2]
            dst[a_off : a_off + cw] = tile[src_a : src_a + cw]
        src_r += cw * 2
        src_a += cw


def _load_clip(path: Path) -> tuple[int, int, list[tuple[bytes, int]]]:
    data = path.read_bytes()
    magic, ver, flags, fc, cw, ch, _px, _py, _tb, _hcrc = struct.unpack_from(_HDR_FMT, data, 0)
    assert magic == b"NGA1" and ver == 1 and flags == NGA1_FLAG_RAW_SEQUENTIAL
    frames: list[tuple[bytes, int]] = []
    for i in range(fc):
        _t, _d, rx, ry, rw, rh, _st, off, length, _cf, fflags, fcrc = struct.unpack_from(
            _ENT_FMT, data, _HDR_SZ + i * _ENT_SZ
        )
        assert rx == 0 and ry == 0 and rw == cw and rh == ch and fflags == NGA1_FRAME_FLAG_RAW
        payload = data[off : off + length]
        assert (zlib.crc32(payload) & 0xFFFFFFFF) == fcrc
        frames.append((payload, fcrc))
    return cw, ch, frames


def _eval_strategy_A(clips: dict[str, tuple[int, int, list[tuple[bytes, int]]]]) -> dict[str, Any]:
    frame_sizes: list[int] = []
    dec_us: list[float] = []
    total_raw = 0
    total_comp = 0
    total_frames = 0
    for _name, (w, h, frames) in clips.items():
        raw_len = w * h * 3
        for payload, fcrc in frames:
            comp = lz4_block_compress(payload, hc=True, hc_level=9)
            use_raw = len(comp) >= len(payload)
            wire = payload if use_raw else comp
            t0 = time.perf_counter()
            out = wire if use_raw else lz4_block_decompress(wire, raw_len)
            dec_us.append((time.perf_counter() - t0) * 1e6)
            assert out == payload and (zlib.crc32(out) & 0xFFFFFFFF) == fcrc
            frame_sizes.append(len(wire))
            total_raw += raw_len
            total_comp += len(wire)
            total_frames += 1
    return {
        "strategy": "A_full_lz4_hc9",
        "kf_interval": 1,
        "tile_size": "full",
        "frames": total_frames,
        "total_raw_bytes": total_raw,
        "total_comp_bytes": total_comp,
        "pct_vs_raw": round((1.0 - total_comp / total_raw) * 100.0, 2),
        "frame_p50_bytes": int(_pct(frame_sizes, 0.50)),
        "frame_p95_bytes": int(_pct(frame_sizes, 0.95)),
        "frame_max_bytes": max(frame_sizes),
        "changed_tile_mean_pct": 100.0,
        "changed_tile_p95_pct": 100.0,
        "changed_tile_max_pct": 100.0,
        "dec_p50_us": round(_pct(dec_us, 0.50), 1),
        "dec_p95_us": round(_pct(dec_us, 0.95), 1),
        "dec_max_us": round(max(dec_us), 1),
        "seek_worst_frames": 1,
        "seek_worst_bytes": max(frame_sizes),
        "scratch_ram_est_bytes": max(frame_sizes) + max(w * h * 3 for w, h, _ in clips.values()),
        "parity_ok": True,
    }


def _eval_strategy_BC(
    clips: dict[str, tuple[int, int, list[tuple[bytes, int]]]],
    tile_w: int,
    kf_interval: int,
    xor_mode: bool,
) -> dict[str, Any]:
    frame_sizes: list[int] = []
    dec_us: list[float] = []
    changed_pcts: list[float] = []
    total_raw = 0
    total_comp = 0
    total_frames = 0
    seek_worst_bytes = 0
    max_raw_frame = 0
    max_comp_frame = 0

    for _name, (w, h, frames) in clips.items():
        raw_len = w * h * 3
        max_raw_frame = max(max_raw_frame, raw_len)
        cols = math.ceil(w / tile_w)
        rows = math.ceil(h / tile_w)
        num_tiles = cols * rows
        prev_tiles: list[bytes] = []
        recon = bytearray(raw_len)
        kf_run_bytes = 0

        for idx, (payload, fcrc) in enumerate(frames):
            is_kf = (idx % kf_interval == 0)
            cur_tiles = [
                _extract_tile(payload, w, h, tx, ty, tile_w, tile_w)
                for ty in range(rows)
                for tx in range(cols)
            ]

            if is_kf:
                comp = lz4_block_compress(payload, hc=True, hc_level=9)
                use_raw = len(comp) >= raw_len
                wire = comp if not use_raw else payload
                pkt_bytes = 8 + len(wire)  # keyframe header: type+len+crc
                t0 = time.perf_counter()
                out = wire if use_raw else lz4_block_decompress(wire, raw_len)
                recon[:] = out
                dec_us.append((time.perf_counter() - t0) * 1e6)
                changed_pcts.append(100.0)
                kf_run_bytes = pkt_bytes
                seek_worst_bytes = max(seek_worst_bytes, kf_run_bytes)
            else:
                changed: list[tuple[int, int, int, bytes, bool, int]] = []
                pkt_bytes = 6  # delta header: type+tile_count+crc
                for tidx in range(num_tiles):
                    if cur_tiles[tidx] == prev_tiles[tidx]:
                        continue
                    ty, tx = divmod(tidx, cols)
                    t_raw = cur_tiles[tidx]
                    src_tile = _xor_bytes(prev_tiles[tidx], t_raw) if xor_mode else t_raw
                    c_tile = lz4_block_compress(src_tile, hc=True, hc_level=9)
                    if len(c_tile) < len(src_tile):
                        changed.append((tidx, tx, ty, c_tile, True, len(src_tile)))
                        pkt_bytes += 4 + len(c_tile)  # 16b idx/flags + 16b comp_len
                    else:
                        changed.append((tidx, tx, ty, src_tile, False, len(src_tile)))
                        pkt_bytes += 4 + len(src_tile)

                # Decode & verify parity
                t0 = time.perf_counter()
                for _tidx, tx, ty, blob, is_lz4, raw_t_len in changed:
                    dec_tile = lz4_block_decompress(blob, raw_t_len) if is_lz4 else blob
                    _blit_tile(recon, w, h, tx, ty, tile_w, tile_w, dec_tile, xor_mode=xor_mode)
                dec_us.append((time.perf_counter() - t0) * 1e6)
                changed_pcts.append((len(changed) / num_tiles) * 100.0)
                kf_run_bytes += pkt_bytes
                seek_worst_bytes = max(seek_worst_bytes, kf_run_bytes)

            assert bytes(recon) == payload and (zlib.crc32(recon) & 0xFFFFFFFF) == fcrc
            prev_tiles = cur_tiles
            frame_sizes.append(pkt_bytes)
            max_comp_frame = max(max_comp_frame, pkt_bytes)
            total_raw += raw_len
            total_comp += pkt_bytes
            total_frames += 1

    label = f"{'C_xor_tile' if xor_mode else 'B_ind_tile'}_{tile_w}x{tile_w}_kf{kf_interval}"
    return {
        "strategy": label,
        "kf_interval": kf_interval,
        "tile_size": f"{tile_w}x{tile_w}",
        "frames": total_frames,
        "total_raw_bytes": total_raw,
        "total_comp_bytes": total_comp,
        "pct_vs_raw": round((1.0 - total_comp / total_raw) * 100.0, 2),
        "frame_p50_bytes": int(_pct(frame_sizes, 0.50)),
        "frame_p95_bytes": int(_pct(frame_sizes, 0.95)),
        "frame_max_bytes": max(frame_sizes),
        "changed_tile_mean_pct": round(sum(changed_pcts) / len(changed_pcts), 2),
        "changed_tile_p95_pct": round(_pct(changed_pcts, 0.95), 2),
        "changed_tile_max_pct": round(max(changed_pcts), 2),
        "dec_p50_us": round(_pct(dec_us, 0.50), 1),
        "dec_p95_us": round(_pct(dec_us, 0.95), 1),
        "dec_max_us": round(max(dec_us), 1),
        "seek_worst_frames": kf_interval,
        "seek_worst_bytes": seek_worst_bytes,
        "scratch_ram_est_bytes": max_raw_frame + max_comp_frame + (tile_w * tile_w * 3 * 2),
        "parity_ok": True,
    }


def _eval_strategy_D(
    clips: dict[str, tuple[int, int, list[tuple[bytes, int]]]],
    kf_interval: int,
) -> dict[str, Any]:
    frame_sizes: list[int] = []
    dec_us: list[float] = []
    total_raw = 0
    total_comp = 0
    total_frames = 0
    seek_worst_bytes = 0
    max_raw_frame = 0
    max_comp_frame = 0

    for _name, (w, h, frames) in clips.items():
        raw_len = w * h * 3
        max_raw_frame = max(max_raw_frame, raw_len)
        prev = b""
        recon = bytearray(raw_len)
        kf_run_bytes = 0
        for idx, (payload, fcrc) in enumerate(frames):
            is_kf = (idx % kf_interval == 0)
            src = payload if is_kf else _xor_bytes(prev, payload)
            comp = lz4_block_compress(src, hc=True, hc_level=9)
            use_raw = len(comp) >= raw_len
            wire = src if use_raw else comp
            pkt_bytes = 8 + len(wire)
            t0 = time.perf_counter()
            dec = wire if use_raw else lz4_block_decompress(wire, raw_len)
            if is_kf:
                recon[:] = dec
                kf_run_bytes = pkt_bytes
            else:
                recon[:] = _xor_bytes(bytes(recon), dec)
                kf_run_bytes += pkt_bytes
            dec_us.append((time.perf_counter() - t0) * 1e6)
            assert bytes(recon) == payload and (zlib.crc32(recon) & 0xFFFFFFFF) == fcrc
            prev = payload
            frame_sizes.append(pkt_bytes)
            max_comp_frame = max(max_comp_frame, pkt_bytes)
            seek_worst_bytes = max(seek_worst_bytes, kf_run_bytes)
            total_raw += raw_len
            total_comp += pkt_bytes
            total_frames += 1

    return {
        "strategy": f"D_full_xor_kf{kf_interval}",
        "kf_interval": kf_interval,
        "tile_size": "full_xor",
        "frames": total_frames,
        "total_raw_bytes": total_raw,
        "total_comp_bytes": total_comp,
        "pct_vs_raw": round((1.0 - total_comp / total_raw) * 100.0, 2),
        "frame_p50_bytes": int(_pct(frame_sizes, 0.50)),
        "frame_p95_bytes": int(_pct(frame_sizes, 0.95)),
        "frame_max_bytes": max(frame_sizes),
        "changed_tile_mean_pct": 100.0,
        "changed_tile_p95_pct": 100.0,
        "changed_tile_max_pct": 100.0,
        "dec_p50_us": round(_pct(dec_us, 0.50), 1),
        "dec_p95_us": round(_pct(dec_us, 0.95), 1),
        "dec_max_us": round(max(dec_us), 1),
        "seek_worst_frames": kf_interval,
        "seek_worst_bytes": seek_worst_bytes,
        "scratch_ram_est_bytes": max_raw_frame * 2 + max_comp_frame,
        "parity_ok": True,
    }


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    clips: dict[str, tuple[int, int, list[tuple[bytes, int]]]] = {}
    for fname in CLIP_FILES:
        clips[fname] = _load_clip(SRC_BUNDLE / fname)

    results: list[dict[str, Any]] = []
    base = _eval_strategy_A(clips)
    base["pct_vs_A_lz4"] = 0.0
    results.append(base)
    base_bytes = base["total_comp_bytes"]

    for tile_w in (16, 32):
        for kf in (10, 15, 20):
            r_b = _eval_strategy_BC(clips, tile_w, kf, xor_mode=False)
            r_b["pct_vs_A_lz4"] = round((1.0 - r_b["total_comp_bytes"] / base_bytes) * 100.0, 2)
            results.append(r_b)
            r_c = _eval_strategy_BC(clips, tile_w, kf, xor_mode=True)
            r_c["pct_vs_A_lz4"] = round((1.0 - r_c["total_comp_bytes"] / base_bytes) * 100.0, 2)
            results.append(r_c)

    for kf in (10, 15, 20):
        r_d = _eval_strategy_D(clips, kf)
        r_d["pct_vs_A_lz4"] = round((1.0 - r_d["total_comp_bytes"] / base_bytes) * 100.0, 2)
        results.append(r_d)

    json_path = OUT_DIR / "rev13_benchmark.json"
    json_path.write_text(json.dumps({"clips": list(CLIP_FILES), "results": results}, indent=2), encoding="utf-8")

    csv_path = OUT_DIR / "rev13_summary.csv"
    cols = list(results[0].keys())
    with csv_path.open("w", newline="", encoding="utf-8") as fh:
        w = csv.DictWriter(fh, fieldnames=cols)
        w.writeheader()
        w.writerows(results)

    print(f"REV13_STUDY_DONE strategies={len(results)} saved={json_path}")
    for r in results:
        print(
            f"  {r['strategy']:24s} bytes={r['total_comp_bytes']:7d} "
            f"vsRAW=-{r['pct_vs_raw']:5.2f}% vsA={r['pct_vs_A_lz4']:+6.2f}% "
            f"p95={r['frame_p95_bytes']:6d}B max={r['frame_max_bytes']:6d}B "
            f"chg={r['changed_tile_mean_pct']:5.1f}%/{r['changed_tile_p95_pct']:5.1f}% "
            f"seek={r['seek_worst_bytes']:7d}B dec_p95={r['dec_p95_us']:7.1f}us"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
