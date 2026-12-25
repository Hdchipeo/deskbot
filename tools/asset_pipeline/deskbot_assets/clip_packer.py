"""Experimental NGA1 clip packer/verifier and isolated staging bundle builder.

NOTE: NGA1 is compiler-verified in P2. Firmware C++ reader ships in P4.
Do not label NGA1 bundles robot-compatible until P4 reader tests pass.
"""

from __future__ import annotations

import hashlib
import importlib.metadata
import json
import os
import platform
import struct
import zlib
from pathlib import Path
from typing import Any

from PIL import Image

from .catalog_v2 import load_catalog, select_icons
from .sprite_pipeline import decode_lvgl9_bin_header, encode_lvgl9_bin

NGA1_MAGIC = b"NGA1"
NGA1_VERSION = 1
NGA1_FLAG_RAW_SEQUENTIAL = 0x0001
NGA1_COLOR_FORMAT_RGB565A8 = 0x14
NGA1_MAX_FRAMES = 2048
NGA1_MAX_DIM = 466

_HEADER_FMT = "<4sHHHHHHHII"  # 26 bytes
_HEADER_SIZE = struct.calcsize(_HEADER_FMT)
_ENTRY_FMT = "<IIHHHHIIIHHI"  # 36 bytes
_ENTRY_SIZE = struct.calcsize(_ENTRY_FMT)


def _crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _guard_not_legacy_bundle(out_dir: Path) -> None:
    resolved = out_dir.resolve()
    name_low = resolved.name.lower()
    if name_low.startswith("library50"):
        raise ValueError(f"Refusing to write V2 staging pack into legacy bundle directory: {resolved}")
    for parent in resolved.parents:
        if parent.name.lower().startswith("library50"):
            raise ValueError(f"Refusing to write V2 staging pack inside legacy bundle: {resolved}")


def pack_nga1(
    frames: list[Image.Image],
    timestamps_ms: list[int],
    durations_ms: list[int],
    pivot_norm: tuple[float, float] | list[float] = (0.5, 0.5),
) -> bytes:
    """Packs RGBA frames into raw sequential NGA1 RGB565A8 clip format."""
    if not frames:
        raise ValueError("Cannot pack empty frame list")
    if len(frames) > NGA1_MAX_FRAMES:
        raise ValueError(f"Frame count {len(frames)} exceeds NGA1_MAX_FRAMES ({NGA1_MAX_FRAMES})")
    if len(frames) != len(timestamps_ms) or len(frames) != len(durations_ms):
        raise ValueError("frames, timestamps_ms, and durations_ms must have equal length")

    canvas_w, canvas_h = frames[0].size
    if canvas_w < 2 or canvas_h < 2 or canvas_w > NGA1_MAX_DIM or canvas_h > NGA1_MAX_DIM:
        raise ValueError(f"Canvas dimensions out of bounds: {canvas_w}x{canvas_h}")
    if (canvas_w % 2 != 0) or (canvas_h % 2 != 0):
        raise ValueError(f"Canvas dimensions must be even: {canvas_w}x{canvas_h}")

    px_q8 = max(0, min(256, round(float(pivot_norm[0]) * 256.0)))
    py_q8 = max(0, min(256, round(float(pivot_norm[1]) * 256.0)))

    index_end = _HEADER_SIZE + len(frames) * _ENTRY_SIZE
    payload_parts: list[bytes] = []
    entries: list[bytes] = []
    cur_offset = index_end
    total_ms = 0

    for frame, t_ms, dur_ms in zip(frames, timestamps_ms, durations_ms):
        if frame.size != (canvas_w, canvas_h):
            raise ValueError(f"Inconsistent frame size {frame.size}, expected {(canvas_w, canvas_h)}")
        if t_ms < 0 or dur_ms <= 0:
            raise ValueError(f"Invalid frame timing t_ms={t_ms}, dur_ms={dur_ms}")

        lvgl_bin = encode_lvgl9_bin(frame, with_alpha=True)
        # Strip 12-byte LVGL header; store raw planar RGB565 + A8 payload.
        frame_payload = lvgl_bin[12:]
        stride = canvas_w * 2
        expected_len = canvas_w * canvas_h * 3
        if len(frame_payload) != expected_len:
            raise ValueError("Unexpected encoded RGB565A8 payload size")

        entries.append(
            struct.pack(
                _ENTRY_FMT,
                int(t_ms),
                int(dur_ms),
                0,
                0,
                canvas_w,
                canvas_h,
                stride,
                cur_offset,
                expected_len,
                NGA1_COLOR_FORMAT_RGB565A8,
                0,
                _crc32(frame_payload),
            )
        )
        payload_parts.append(frame_payload)
        cur_offset += expected_len
        total_ms = max(total_ms, int(t_ms) + int(dur_ms))

    header_prefix = struct.pack(
        _HEADER_FMT[:-1],
        NGA1_MAGIC,
        NGA1_VERSION,
        NGA1_FLAG_RAW_SEQUENTIAL,
        len(frames),
        canvas_w,
        canvas_h,
        px_q8,
        py_q8,
        total_ms,
    )
    header = header_prefix + struct.pack("<I", _crc32(header_prefix))
    return header + b"".join(entries) + b"".join(payload_parts)


def verify_nga1(data: bytes) -> dict[str, Any]:
    """Strictly validates an NGA1 binary buffer (bounds, overflow, stride, CRCs)."""
    total_len = len(data)
    if total_len < _HEADER_SIZE:
        raise ValueError(f"Truncated NGA1 header: {total_len} < {_HEADER_SIZE}")

    magic, ver, flags, frame_count, cw, ch, px_q8, py_q8, timebase_ms, hdr_crc = struct.unpack_from(_HEADER_FMT, data, 0)
    if magic != NGA1_MAGIC:
        raise ValueError(f"Bad NGA1 magic: {magic!r}")
    if ver != NGA1_VERSION:
        raise ValueError(f"Unsupported NGA1 version: {ver}")
    actual_hdr_crc = _crc32(data[: _HEADER_SIZE - 4])
    if hdr_crc != actual_hdr_crc:
        raise ValueError(f"NGA1 header CRC mismatch: expected 0x{hdr_crc:08X}, got 0x{actual_hdr_crc:08X}")
    if frame_count < 1 or frame_count > NGA1_MAX_FRAMES:
        raise ValueError(f"Invalid NGA1 frame_count: {frame_count}")
    if cw < 2 or ch < 2 or cw > NGA1_MAX_DIM or ch > NGA1_MAX_DIM or (cw % 2 != 0) or (ch % 2 != 0):
        raise ValueError(f"Invalid NGA1 canvas dimensions: {cw}x{ch}")

    index_end = _HEADER_SIZE + frame_count * _ENTRY_SIZE
    if total_len < index_end:
        raise ValueError(f"Truncated NGA1 frame index: {total_len} < {index_end}")

    prev_end = index_end
    parsed_frames: list[dict[str, Any]] = []
    for idx in range(frame_count):
        off = _HEADER_SIZE + idx * _ENTRY_SIZE
        t_ms, dur_ms, rx, ry, rw, rh, stride, data_off, data_len, cf, f_flags, f_crc = struct.unpack_from(_ENTRY_FMT, data, off)
        if dur_ms == 0:
            raise ValueError(f"Frame {idx}: zero duration_ms")
        if cf != NGA1_COLOR_FORMAT_RGB565A8:
            raise ValueError(f"Frame {idx}: unsupported color_format 0x{cf:02X}")
        if rw < 2 or rh < 2 or (rw % 2 != 0) or (rh % 2 != 0) or (rx % 2 != 0) or (ry % 2 != 0):
            raise ValueError(f"Frame {idx}: unaligned/empty rect ({rx},{ry},{rw},{rh})")
        if rx + rw > cw or ry + rh > ch:
            raise ValueError(f"Frame {idx}: rect ({rx},{ry},{rw},{rh}) exceeds canvas {cw}x{ch}")
        expected_stride = rw * 2
        expected_len = rw * rh * 3
        if stride != expected_stride:
            raise ValueError(f"Frame {idx}: stride mismatch {stride} != {expected_stride}")
        if data_len != expected_len:
            raise ValueError(f"Frame {idx}: length mismatch {data_len} != {expected_len}")
        if data_off < prev_end or data_off > total_len or data_len > total_len - data_off:
            raise ValueError(f"Frame {idx}: offset/length out of bounds or overlapping ({data_off}+{data_len} > {total_len})")

        payload = data[data_off : data_off + data_len]
        actual_crc = _crc32(payload)
        if actual_crc != f_crc:
            raise ValueError(f"Frame {idx}: CRC mismatch expected 0x{f_crc:08X}, got 0x{actual_crc:08X}")
        prev_end = data_off + data_len
        parsed_frames.append({
            "index": idx,
            "timestamp_ms": t_ms,
            "duration_ms": dur_ms,
            "rect": [rx, ry, rw, rh],
            "offset": data_off,
            "length": data_len,
            "crc32": f"0x{f_crc:08X}",
        })

    return {
        "magic": "NGA1",
        "version": ver,
        "flags": flags,
        "frame_count": frame_count,
        "canvas": [cw, ch],
        "pivot_normalized": [round(px_q8 / 256.0, 4), round(py_q8 / 256.0, 4)],
        "timebase_ms": timebase_ms,
        "total_bytes": total_len,
        "frames": parsed_frames,
    }


def _tool_versions() -> dict[str, str]:
    out = {"python": platform.python_version()}
    for pkg in ("numpy", "pillow", "resvg-py", "svg-path"):
        try:
            out[pkg] = importlib.metadata.version(pkg)
        except importlib.metadata.PackageNotFoundError:
            out[pkg] = "unknown"
    return out


def pack_staging_bundle(
    graphics_root: Path,
    render_dir: Path,
    out_dir: Path,
    *,
    icon_ids: list[str],
    approved_only: bool = True,
    allow_unapproved_pilot: bool = False,
) -> dict[str, Any]:
    """Assembles an isolated V2 staging bundle with manifest v2 and SHA256SUMS."""
    _guard_not_legacy_bundle(out_dir)
    cat = load_catalog(graphics_root)
    selected = select_icons(cat, ids=icon_ids)

    unapproved = [
        i["id"]
        for i in selected
        if i["review_status"] not in ("approved", "packed", "sim_verified", "device_verified")
    ]
    if unapproved and approved_only and not allow_unapproved_pilot:
        raise ValueError(
            f"Refusing to pack unapproved assets ({', '.join(unapproved)}). "
            "Pass --allow-unapproved-pilot ONLY for isolated simulator/art review."
        )

    sprite_dst_dir = out_dir / "media" / "sprites" / "nemo_v2"
    clip_dst_dir = out_dir / "media" / "clips" / "nemo_v2"
    sprite_dst_dir.mkdir(parents=True, exist_ok=True)
    clip_dst_dir.mkdir(parents=True, exist_ok=True)

    manifest_icons: list[dict[str, Any]] = []
    manifest_clips: list[dict[str, Any]] = []
    checksum_lines: list[str] = []

    for item in selected:
        iid = item["id"]
        src_bin = render_dir / "sprites" / f"{iid}.bin"
        if not src_bin.is_file():
            raise FileNotFoundError(f"Rendered static sprite missing: {src_bin}")
        bin_data = src_bin.read_bytes()
        hdr = decode_lvgl9_bin_header(bin_data)
        rel_path = f"media/sprites/nemo_v2/{iid}.bin"
        dst_bin = out_dir / rel_path
        tmp = dst_bin.with_suffix(".bin.tmp")
        tmp.write_bytes(bin_data)
        os.replace(tmp, dst_bin)
        sha = _sha256_file(dst_bin)
        checksum_lines.append(f"{sha}  {rel_path}")
        manifest_icons.append({
            "id": iid,
            "slug": item["slug"],
            "legacy_aliases": item.get("legacy_aliases", []),
            "path": rel_path,
            "width": hdr["width"],
            "height": hdr["height"],
            "format": "rgb565a8",
            "bytes": len(bin_data),
            "sha256": sha,
            "provenance": item.get("provenance", "original_nemo"),
            "review_status": item["review_status"],
            "dbs_v3_media_ref": f"sprites/nemo_v2/{iid}.bin",
        })

    clips_src_dir = render_dir / "clips"
    if clips_src_dir.is_dir():
        icon_set = set(icon_ids)
        for nga_path in sorted(clips_src_dir.glob("*.nga")):
            prefix = nga_path.stem.split("_", 1)[0]
            if prefix not in icon_set:
                continue
            nga_bytes = nga_path.read_bytes()
            info = verify_nga1(nga_bytes)
            rel_path = f"media/clips/nemo_v2/{nga_path.name}"
            dst_nga = out_dir / rel_path
            tmp = dst_nga.with_suffix(".nga.tmp")
            tmp.write_bytes(nga_bytes)
            os.replace(tmp, dst_nga)
            sha = _sha256_file(dst_nga)
            checksum_lines.append(f"{sha}  {rel_path}")
            manifest_clips.append({
                "id": nga_path.stem,
                "path": rel_path,
                "format": "NGA1",
                "version": info["version"],
                "frame_count": info["frame_count"],
                "canvas": info["canvas"],
                "pivot_normalized": info["pivot_normalized"],
                "timebase_ms": info["timebase_ms"],
                "bytes": info["total_bytes"],
                "sha256": sha,
                "firmware_supported": False,
            })

    manifest = {
        "schema_version": 2,
        "pack_name": "nemo_graphics_v2_pilot" if unapproved else "nemo_graphics_v2",
        "pilot_unapproved": bool(unapproved),
        "firmware_clip_reader_ready": False,
        "compatibility_note": "Static .bin RGB565A8 sprites are verified in LVGL 9.5 native sim. NGA1 clips require P4 firmware reader.",
        "tool_versions": _tool_versions(),
        "icons": manifest_icons,
        "clips": manifest_clips,
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (out_dir / "SHA256SUMS").write_text("\n".join(sorted(checksum_lines)) + "\n", encoding="utf-8")
    return manifest


def verify_staging_bundle(bundle_dir: Path) -> tuple[bool, list[str]]:
    errors: list[str] = []
    manifest_path = bundle_dir / "manifest.json"
    sums_path = bundle_dir / "SHA256SUMS"
    if not manifest_path.is_file():
        return False, [f"Missing manifest.json in {bundle_dir}"]
    if not sums_path.is_file():
        return False, [f"Missing SHA256SUMS in {bundle_dir}"]

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("schema_version") != 2:
        errors.append(f"Unexpected manifest schema_version: {manifest.get('schema_version')}")

    expected_sums: dict[str, str] = {}
    for line in sums_path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        sha, rel = line.split("  ", 1)
        expected_sums[rel] = sha

    for ic in manifest.get("icons", []):
        rel = ic["path"]
        p = bundle_dir / rel
        if not p.is_file():
            errors.append(f"Missing sprite file: {rel}")
            continue
        actual_sha = _sha256_file(p)
        if actual_sha != ic["sha256"] or expected_sums.get(rel) != actual_sha:
            errors.append(f"SHA256 mismatch for {rel}")
        try:
            hdr = decode_lvgl9_bin_header(p.read_bytes())
            if hdr["width"] != ic["width"] or hdr["height"] != ic["height"]:
                errors.append(f"Dimension mismatch in {rel}")
        except Exception as exc:
            errors.append(f"Invalid LVGL9 .bin {rel}: {exc}")

    for cl in manifest.get("clips", []):
        rel = cl["path"]
        p = bundle_dir / rel
        if not p.is_file():
            errors.append(f"Missing clip file: {rel}")
            continue
        actual_sha = _sha256_file(p)
        if actual_sha != cl["sha256"] or expected_sums.get(rel) != actual_sha:
            errors.append(f"SHA256 mismatch for {rel}")
        try:
            info = verify_nga1(p.read_bytes())
            if info["frame_count"] != cl["frame_count"]:
                errors.append(f"Frame count mismatch in {rel}")
        except Exception as exc:
            errors.append(f"Invalid NGA1 clip {rel}: {exc}")

    return len(errors) == 0, errors
