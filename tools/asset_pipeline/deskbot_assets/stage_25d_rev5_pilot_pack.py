"""Freezes polished rev. 5 assets into versioned pilot SD bundle `nemo_graphics_v2_pilot_v1`."""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import zlib
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

from .clip_packer import pack_nga1, verify_nga1
from .qa_graphics import check_icon_qa
from .stage_25d_rev4_pilot import _crop_union_sequence
from .vector_renderer import roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
REV5_ROOT = REPO_ROOT / "assets" / "graphics" / "v2" / "stage_25d_rev5"
OUT_ROOT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_pilot_v1"
BUNDLE_DIR = OUT_ROOT / "media" / "v2_pilot"
BL_OUT = OUT_ROOT / "blender_renders"
BLEND_DIR = OUT_ROOT / "blender"


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _crc32(data: bytes) -> str:
    return f"{zlib.crc32(data) & 0xFFFFFFFF:08x}"


def _audit_all_frames_edge_alpha(frames: list[Image.Image]) -> dict[str, Any]:
    max_edge_px = 0
    edge_frames = 0
    for fr in frames:
        a = np.asarray(fr, dtype=np.uint8)[..., 3]
        top = int((a[0, :] >= 32).sum())
        bot = int((a[-1, :] >= 32).sum())
        left = int((a[:, 0] >= 32).sum())
        right = int((a[:, -1] >= 32).sum())
        tot = top + bot + left + right
        if tot > 0:
            edge_frames += 1
            max_edge_px = max(max_edge_px, tot)
    return {"edge_clip_frames": edge_frames, "max_edge_opaque_px": max_edge_px}


def _pack_layer(
    file_stem: str,
    raw_seq_dir: Path,
    *,
    hero_idx: int,
    fps: int = 20,
    pad: int = 6,
) -> dict[str, Any]:
    files = sorted(raw_seq_dir.glob("frame_*.png"))
    if not files:
        raise FileNotFoundError(f"Missing frames in {raw_seq_dir}")
    raw_frames = [Image.open(fp).convert("RGBA") for fp in files]
    raw_edge = _audit_all_frames_edge_alpha(raw_frames)
    cropped, bbox, shift_xy = _crop_union_sequence(raw_frames, thresh=8, pad=pad)
    # Guarantee strictly transparent >=2px outer border if a frame touched render buffer
    crop_edge = _audit_all_frames_edge_alpha(cropped)
    hero_rgba = cropped[min(hero_idx, len(cropped) - 1)]

    _, bin_bytes = roundtrip_rgb565a8_image(hero_rgba)
    bin_path = BUNDLE_DIR / f"{file_stem}.bin"
    bin_path.write_bytes(bin_bytes)

    step_ms = round(1000.0 / fps)
    ts = [i * step_ms for i in range(len(cropped))]
    dur = [step_ms for _ in range(len(cropped))]
    nga_bytes = pack_nga1(cropped, ts, dur, pivot_norm=[0.5, 0.5])
    nga_info = verify_nga1(nga_bytes)
    nga_path = BUNDLE_DIR / f"{file_stem}.nga"
    nga_path.write_bytes(nga_bytes)

    cw, ch = hero_rgba.size
    qa = check_icon_qa(hero_rgba, icon_id=file_stem, native_size_px=max(cw, ch))
    bpf = cw * ch * 3
    return {
        "stem": file_stem,
        "asset_nga": f"{file_stem}.nga",
        "fallback_bin": f"{file_stem}.bin",
        "encoded_w": cw,
        "encoded_h": ch,
        "crop_bbox": list(bbox),
        "crop_shift_xy": list(shift_xy),
        "frame_count": nga_info["frame_count"],
        "fps": fps,
        "duration_ms": nga_info["timebase_ms"],
        "pivot_norm": [0.5, 0.5],
        "bytes_per_frame": bpf,
        "sd_15fps_MBps": round(bpf * 15 / 1e6, 3),
        "sd_20fps_MBps": round(bpf * 20 / 1e6, 3),
        "psram_3f_ring_KiB": round(bpf * 3 / 1024, 1),
        "nga_bytes": len(nga_bytes),
        "nga_sha256": _sha256(nga_path),
        "nga_crc32": _crc32(nga_bytes),
        "bin_bytes": len(bin_bytes),
        "bin_sha256": _sha256(bin_path),
        "raw_edge_check": raw_edge,
        "crop_edge_check": crop_edge,
        "hero_qa_ok": qa["ok"],
        "hero_edge_opaque_px": qa["edge_opaque_px"],
    }


def main() -> int:
    if BL_OUT.exists():
        shutil.rmtree(BL_OUT)
    BUNDLE_DIR.mkdir(parents=True, exist_ok=True)
    BLEND_DIR.mkdir(parents=True, exist_ok=True)

    subprocess.run(
        [
            "blender", "--background",
            "--python", str(REV5_ROOT / "blender" / "nemo_stage_rev5_builder.py"),
            "--",
            "--scene", "all",
            "--out-dir", str(BL_OUT),
            "--blend-dir", str(BLEND_DIR),
            "--samples", "24",
        ],
        check=True,
    )
    bcfg = json.loads((BLEND_DIR / "stage_config.json").read_text(encoding="utf-8"))

    layers = {
        "art_l2": _pack_layer("art_l2", BL_OUT / "art_studio" / "l2_frames", hero_idx=18),
        "art_l3": _pack_layer("art_l3", BL_OUT / "art_studio" / "l3_frames", hero_idx=18),
        "cof_l2": _pack_layer("cof_l2", BL_OUT / "coffee" / "l2_frames", hero_idx=28),
        "cof_l3": _pack_layer("cof_l3", BL_OUT / "coffee" / "l3_frames", hero_idx=28),
        "wrk_l2": _pack_layer("wrk_l2", BL_OUT / "workout" / "l2_frames", hero_idx=38),
    }

    scenes_manifest = []
    for key, jname, l2_id, l2_key, l3_id, l3_key in (
        ("art_studio", "art_studio_rev5.json", "art_l2", "l2_easel", "art_l3", "l3_hand_brush"),
        ("coffee", "coffee_rev5.json", "cof_l2", "l2_mug_hand", "cof_l3", "l3_steam"),
        ("workout", "workout_rev5.json", "wrk_l2", "l2_barbell_hands", None, None),
    ):
        sc = json.loads((REV5_ROOT / "scenes" / jname).read_text(encoding="utf-8"))
        l2_cfg = sc[l2_key]
        l2_meta = layers[l2_id]
        entry: dict[str, Any] = {
            "id": key,
            "prop_id": sc["prop_id"],
            "duration_ms": sc["duration_ms"],
            "eye_fps": sc["eye_fps"],
            "prop_fps": sc["prop_fps"],
            "hud_rings": False,
            "l2": {
                **l2_meta,
                "anchor_xy": [l2_cfg["xy"][0] + l2_meta["crop_shift_xy"][0], l2_cfg["xy"][1] + l2_meta["crop_shift_xy"][1]],
                "enter_ms": round(l2_cfg["enter_frames"][0] * 1000 / 30),
                "enter_end_ms": round(l2_cfg["enter_frames"][1] * 1000 / 30),
                "exit_ms": round(l2_cfg["exit_frames"][0] * 1000 / 30),
                "exit_end_ms": round(l2_cfg["exit_frames"][1] * 1000 / 30),
                "clip_start_ms": round(l2_cfg["clip_start_frame"] * 1000 / 30),
                "slide_xy": l2_cfg["slide_in_out_px"],
            },
            "l3": None,
            "eye_cues": sc["eye_cues"],
        }
        if l3_id and l3_key:
            l3_cfg = sc[l3_key]
            l3_meta = layers[l3_id]
            entry["l3"] = {
                **l3_meta,
                "anchor_xy": [l3_cfg["xy"][0] + l3_meta["crop_shift_xy"][0], l3_cfg["xy"][1] + l3_meta["crop_shift_xy"][1]],
                "enter_ms": round(l3_cfg["enter_frames"][0] * 1000 / 30),
                "enter_end_ms": round(l3_cfg["enter_frames"][1] * 1000 / 30),
                "exit_ms": round(l3_cfg["exit_frames"][0] * 1000 / 30),
                "exit_end_ms": round(l3_cfg["exit_frames"][1] * 1000 / 30),
                "clip_start_ms": round(l3_cfg["clip_start_frame"] * 1000 / 30),
                "slide_xy": l3_cfg["slide_in_out_px"],
            }
        scenes_manifest.append(entry)

    manifest = {
        "schema_version": 1,
        "pack_revision": "rev5-pilot-v1",
        "format": "NGA1",
        "min_firmware_build": 18,
        "encoder": f"blender-{bcfg['blender_version']}+deskbot-nga1-v1",
        "source_builder_sha256": _sha256(REV5_ROOT / "blender" / "nemo_stage_rev5_builder.py"),
        "scenes": scenes_manifest,
    }
    manifest_p = BUNDLE_DIR / "manifest.json"
    manifest_p.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    sums = []
    for p in sorted(BUNDLE_DIR.iterdir()):
        if p.is_file() and p.name != "SHA256SUMS":
            sums.append(f"{_sha256(p)}  {p.name}")
    (BUNDLE_DIR / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")

    print("[PASS] Frozen rev. 5 pilot SD bundle ready:", BUNDLE_DIR)
    for k, m in layers.items():
        print(f"  {k}: {m['encoded_w']}x{m['encoded_h']} ({m['frame_count']}f, {m['nga_bytes']}B) "
              f"raw_edge={m['raw_edge_check']} crop_edge={m['crop_edge_check']} "
              f"sd20={m['sd_20fps_MBps']}MB/s psram3f={m['psram_3f_ring_KiB']}KiB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
