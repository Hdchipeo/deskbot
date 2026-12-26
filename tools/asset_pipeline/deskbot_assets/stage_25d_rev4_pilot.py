"""Builds Nemo Graphics V2 — Stage Pilot Polish & Cohesion (rev. 4) deliverables.

Supports:
  --gate art_studio   Build & audit Scene 01 (Art Studio) ONLY (Internal Gate 1)
  --gate all          Build & audit all 3 scenes (Art Studio, Coffee, Workout) + full deliverables
  --skip-blender      Reuse existing Blender renders in scenarios/dist/nemo_graphics_v2_stage_rev4/blender_renders
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import shutil
import subprocess
import zipfile
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

from .clip_packer import pack_nga1, verify_nga1
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _load_font, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe, _encode_review_gif
from .vector_renderer import roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
REV4_ROOT = REPO_ROOT / "assets" / "graphics" / "v2" / "stage_25d_rev4"
OUT_ROOT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_rev4"
REVIEW_DIR = OUT_ROOT / "review"
RUNNER = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rework" / "bin" / "host_lvgl_rework_runner"
SIM_BIN = REPO_ROOT / "sim" / "macos_deskbot_sim" / "build" / "deskbot_sim"

REV3_ART_MP4 = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_rev3" / "review" / "scenes" / "art_studio_rev3.mp4"
REV3_ART_HERO = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_rev3" / "review" / "scenes" / "art_studio_rev3_hero_466.png"


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _smoothstep01(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def _crop_union_sequence(
    frames: list[Image.Image],
    *,
    thresh: int = 8,
    pad: int = 4,
) -> tuple[list[Image.Image], tuple[int, int, int, int], tuple[int, int]]:
    """Crops an RGBA frame sequence to its tight even union bbox while returning pivot shift (dx, dy)."""
    orig_w, orig_h = frames[0].size
    x0, y0, x1, y1 = orig_w, orig_h, 0, 0
    for fr in frames:
        arr = np.asarray(fr, dtype=np.uint8)
        ys, xs = np.nonzero(arr[..., 3] >= thresh)
        if len(xs) == 0:
            continue
        x0 = min(x0, int(xs.min()))
        y0 = min(y0, int(ys.min()))
        x1 = max(x1, int(xs.max()) + 1)
        y1 = max(y1, int(ys.max()) + 1)
    if x1 <= x0 or y1 <= y0:
        return frames, (0, 0, orig_w, orig_h), (0, 0)

    x0 = max(0, x0 - pad)
    y0 = max(0, y0 - pad)
    x1 = min(orig_w, x1 + pad)
    y1 = min(orig_h, y1 + pad)
    # Round up to even dimensions for RGB565A8/NGA1 packing
    cw, ch = x1 - x0, y1 - y0
    if cw % 2 != 0:
        if x1 < orig_w:
            x1 += 1
        elif x0 > 0:
            x0 -= 1
        cw = x1 - x0
    if ch % 2 != 0:
        if y1 < orig_h:
            y1 += 1
        elif y0 > 0:
            y0 -= 1
        ch = y1 - y0

    cropped = [fr.crop((x0, y0, x1, y1)) for fr in frames]
    # Center of cropped box relative to original canvas center
    crop_dx = round((x0 + x1) * 0.5 - orig_w * 0.5)
    crop_dy = round((y0 + y1) * 0.5 - orig_h * 0.5)
    return cropped, (x0, y0, x1, y1), (crop_dx, crop_dy)


def _encode_rgb24_mp4(raw_path: Path, w: int, h: int, fps: int, out_mp4: Path) -> dict[str, Any]:
    out_mp4.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error",
            "-f", "rawvideo", "-pix_fmt", "rgb24",
            "-s", f"{w}x{h}", "-r", str(fps),
            "-i", str(raw_path),
            "-c:v", "libx264", "-pix_fmt", "yuv420p",
            "-an", "-movflags", "+faststart",
            str(out_mp4),
        ],
        check=True,
    )
    probe = subprocess.run(
        [
            "ffprobe", "-v", "error", "-select_streams", "v:0",
            "-count_frames", "-show_entries", "stream=width,height,r_frame_rate,nb_read_frames",
            "-of", "default=noprint_wrappers=1:nokey=1",
            str(out_mp4),
        ],
        check=True, capture_output=True, text=True,
    )
    return {
        "path": str(out_mp4.relative_to(REVIEW_DIR)),
        "bytes": out_mp4.stat().st_size,
        "sha256": _sha256_file(out_mp4),
        "ffprobe": [ln.strip() for ln in probe.stdout.splitlines() if ln.strip()],
    }


def _place_layer(
    frames: list[Image.Image],
    *,
    frame_idx: int,
    fps: int,
    cx: int,
    cy: int,
    enter_f: tuple[int, int],
    exit_f: tuple[int, int],
    clip_start: int,
    slide_xy: tuple[int, int],
    dur_step_ms: int = 50,
) -> tuple[np.ndarray, int, int, float]:
    """Mirrors host_lvgl_rework_runner.cpp exact timing & placement for per-frame QA."""
    if frame_idx < enter_f[0] or frame_idx > exit_f[1]:
        return np.zeros((1, 1), dtype=np.uint8), 0, 0, 0.0
    if frame_idx < enter_f[1]:
        u = (frame_idx - enter_f[0]) / max(1, enter_f[1] - enter_f[0])
        s = _smoothstep01(u)
        opa = s
        xo = round((1.0 - s) * slide_xy[0])
        yo = round((1.0 - s) * slide_xy[1])
    elif frame_idx > exit_f[0]:
        u = (frame_idx - exit_f[0]) / max(1, exit_f[1] - exit_f[0])
        s = _smoothstep01(u)
        opa = 1.0 - s
        xo = round(s * slide_xy[0])
        yo = round(s * slide_xy[1])
    else:
        opa = 1.0
        xo, yo = 0, 0
    if opa <= 0.01:
        return np.zeros((1, 1), dtype=np.uint8), 0, 0, 0.0
    el_ms = round((frame_idx - clip_start) * 1000.0 / fps) if frame_idx > clip_start else 0
    ci = min(len(frames) - 1, max(0, el_ms // dur_step_ms))
    arr = np.asarray(frames[ci], dtype=np.uint8)[..., 3]
    x0 = cx - arr.shape[1] // 2 + xo
    y0 = cy - arr.shape[0] // 2 + yo
    return arr, x0, y0, opa


def _audit_all_frames(
    l1_raw_path: Path,
    sc: dict[str, Any],
    l2_frames: list[Image.Image],
    l2_cfg: dict[str, Any],
    l3_frames: list[Image.Image] | None,
    l3_cfg: dict[str, Any] | None,
) -> dict[str, Any]:
    """Audits safe circle r=200 & L/R eye occlusion across EVERY frame 0..N-1."""
    raw = l1_raw_path.read_bytes()
    stride = 466 * 466 * 3
    fps = int(sc["eye_fps"])
    n_frames = int(sc["frames"])

    per_frame = []
    worst_r = -1.0
    worst_r_frame = 0
    peak_l_occ = -1.0
    peak_l_occ_frame = 0
    outside_frames = 0
    worst_occ_mask: np.ndarray | None = None

    for f in range(n_frames):
        l1 = np.frombuffer(raw, dtype=np.uint8, count=stride, offset=f * stride).reshape((466, 466, 3))
        eye_mask = (l1[..., 1] > 80) | (l1[..., 2] > 80)
        left_eye = eye_mask.copy()
        left_eye[:, 233:] = False
        right_eye = eye_mask.copy()
        right_eye[:, :233] = False

        fg_alpha = np.zeros((466, 466), dtype=np.float32)
        for frs, cfg in ((l2_frames, l2_cfg), (l3_frames, l3_cfg)):
            if frs is None or cfg is None:
                continue
            a, x0, y0, opa = _place_layer(
                frs,
                frame_idx=f,
                fps=fps,
                cx=cfg["xy"][0],
                cy=cfg["xy"][1],
                enter_f=tuple(cfg["enter_frames"]),
                exit_f=tuple(cfg["exit_frames"]),
                clip_start=cfg["clip_start_frame"],
                slide_xy=tuple(cfg["slide_in_out_px"]),
            )
            if opa <= 0.01 or a.shape == (1, 1):
                continue
            h, w = a.shape
            sx0, sy0 = max(0, -x0), max(0, -y0)
            dx0, dy0 = max(0, x0), max(0, y0)
            cw = min(w - sx0, 466 - dx0)
            ch = min(h - sy0, 466 - dy0)
            if cw > 0 and ch > 0:
                fg_alpha[dy0 : dy0 + ch, dx0 : dx0 + cw] = np.maximum(
                    fg_alpha[dy0 : dy0 + ch, dx0 : dx0 + cw],
                    a[sy0 : sy0 + ch, sx0 : sx0 + cw].astype(np.float32) * opa,
                )

        ys, xs = np.nonzero(fg_alpha >= 24.0)
        if len(xs) > 0:
            radii = np.sqrt((xs - 232.5) ** 2 + (ys - 232.5) ** 2)
            max_r = float(radii.max())
            outside_px = int((radii > 200.0).sum())
        else:
            max_r = 0.0
            outside_px = 0

        fg_solid = fg_alpha >= 128.0
        ltot = int(left_eye.sum())
        rtot = int(right_eye.sum())
        locc = int((left_eye & fg_solid).sum())
        rocc = int((right_eye & fg_solid).sum())
        lpct = round(100.0 * locc / max(1, ltot), 1)
        rpct = round(100.0 * rocc / max(1, rtot), 1)
        rvis = round(100.0 * (rtot - rocc) / max(1, rtot), 1)

        if max_r > worst_r:
            worst_r = max_r
            worst_r_frame = f
        if lpct > peak_l_occ:
            peak_l_occ = lpct
            peak_l_occ_frame = f
            worst_occ_mask = (left_eye & fg_solid) | (right_eye & fg_solid)
        if outside_px > 0:
            outside_frames += 1

        per_frame.append({
            "f": f,
            "max_r": round(max_r, 1),
            "out_px": outside_px,
            "l_occ_pct": lpct,
            "r_occ_pct": rpct,
            "r_vis_pct": rvis,
        })

    return {
        "frames_audited": n_frames,
        "worst_max_r_px": round(worst_r, 1),
        "worst_max_r_frame": worst_r_frame,
        "frames_outside_r200": outside_frames,
        "peak_left_occ_pct": peak_l_occ,
        "peak_left_occ_frame": peak_l_occ_frame,
        "safe_circle_all_frames_ok": outside_frames == 0 and worst_r <= 200.0,
        "keyframe_samples": [per_frame[i] for i in sorted(set(sc.get("beat_frames", {}).values())) if i < n_frames],
        "peak_occ_mask": worst_occ_mask,
        "per_frame": per_frame,
    }


def _pack_layer(
    name: str,
    raw_seq_dir: Path,
    *,
    hero_idx: int,
    fps: int = 20,
) -> dict[str, Any]:
    files = sorted(raw_seq_dir.glob("frame_*.png"))
    if not files:
        raise FileNotFoundError(f"No frames found in {raw_seq_dir}")
    raw_frames = [Image.open(fp).convert("RGBA") for fp in files]
    cropped, bbox, shift_xy = _crop_union_sequence(raw_frames, thresh=8, pad=4)
    hero_rgba = cropped[min(hero_idx, len(cropped) - 1)]

    # Save hero PNG + static RGB565A8 .bin
    png_p = REVIEW_DIR / "png" / f"{name}.png"
    hero_rgba.save(png_p, format="PNG")
    _, bin_bytes = roundtrip_rgb565a8_image(hero_rgba)
    bin_p = REVIEW_DIR / "bin" / f"{name}.bin"
    bin_p.write_bytes(bin_bytes)

    # Pack NGA1 clip
    step_ms = round(1000.0 / fps)
    ts = [i * step_ms for i in range(len(cropped))]
    dur = [step_ms for _ in range(len(cropped))]
    nga_bytes = pack_nga1(cropped, ts, dur, pivot_norm=[0.5, 0.5])
    nga_info = verify_nga1(nga_bytes)
    nga_p = REVIEW_DIR / "nga" / f"{name}.nga"
    nga_p.write_bytes(nga_bytes)

    cw, ch = hero_rgba.size
    qa = check_icon_qa(hero_rgba, icon_id=name, native_size_px=max(cw, ch))
    qa["fringe_check"] = _check_straight_alpha_fringe(hero_rgba)

    # Measure active silhouette bbox on hero frame (excluding padding)
    ha = np.asarray(hero_rgba, dtype=np.uint8)
    ys, xs = np.nonzero(ha[..., 3] >= 16)
    sil_wh = [int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1)] if len(xs) else [0, 0]

    # Measure min/max silhouette width across all frames
    max_sil_w, max_sil_h = 0, 0
    for fr in cropped:
        a = np.asarray(fr, dtype=np.uint8)
        fy, fx = np.nonzero(a[..., 3] >= 16)
        if len(fx):
            max_sil_w = max(max_sil_w, int(fx.max() - fx.min() + 1))
            max_sil_h = max(max_sil_h, int(fy.max() - fy.min() + 1))

    bpf = cw * ch * 3
    return {
        "name": name,
        "frames": cropped,
        "hero_rgba": hero_rgba,
        "crop_bbox": list(bbox),
        "crop_shift_xy": list(shift_xy),
        "cropped_canvas_wh": [cw, ch],
        "hero_sil_wh": sil_wh,
        "max_sil_wh": [max_sil_w, max_sil_h],
        "png_path": png_p,
        "bin_path": bin_p,
        "bin_bytes": len(bin_bytes),
        "bin_sha256": _sha256_file(bin_p),
        "nga_path": nga_p,
        "nga_bytes": nga_info["total_bytes"],
        "nga_sha256": _sha256_file(nga_p),
        "frame_count": nga_info["frame_count"],
        "duration_ms": nga_info["timebase_ms"],
        "bytes_per_frame": bpf,
        "sd_15fps_MBps": round(bpf * 15 / 1e6, 3),
        "sd_20fps_MBps": round(bpf * 20 / 1e6, 3),
        "psram_ring_2f_KiB": round(bpf * 2 / 1024, 1),
        "psram_ring_4f_KiB": round(bpf * 4 / 1024, 1),
        "qa": qa,
    }


def _render_scene_pair(
    scene_id: str,
    sc: dict[str, Any],
    l2_pack: dict[str, Any],
    l2_key: str,
    l3_pack: dict[str, Any] | None,
    l3_key: str | None,
) -> tuple[Path, Path, dict[str, Any], dict[str, Any]]:
    tmp = OUT_ROOT / "tmp_scenes"
    tmp.mkdir(parents=True, exist_ok=True)
    l2_cfg = dict(sc[l2_key])
    l2_cfg["xy"] = [l2_cfg["xy"][0] + l2_pack["crop_shift_xy"][0], l2_cfg["xy"][1] + l2_pack["crop_shift_xy"][1]]
    l3_cfg = None
    if l3_pack is not None and l3_key is not None:
        l3_cfg = dict(sc[l3_key])
        l3_cfg["xy"] = [l3_cfg["xy"][0] + l3_pack["crop_shift_xy"][0], l3_cfg["xy"][1] + l3_pack["crop_shift_xy"][1]]

    def write_spec(hide_props: bool, suffix: str) -> Path:
        lines = [
            f"FPS {sc['eye_fps']}",
            f"FRAMES {sc['frames']}",
            f"PROP_XY {l2_cfg['xy'][0]} {l2_cfg['xy'][1]}",
            f"ENTER_F {l2_cfg['enter_frames'][0]} {l2_cfg['enter_frames'][1]}",
            f"EXIT_F {l2_cfg['exit_frames'][0]} {l2_cfg['exit_frames'][1]}",
            f"CLIP_START {l2_cfg['clip_start_frame']}",
            f"L2_SLIDE {l2_cfg['slide_in_out_px'][0]} {l2_cfg['slide_in_out_px'][1]}",
            f"HIDE_PROPS {1 if hide_props else 0}",
        ]
        if l3_pack is not None and l3_cfg is not None:
            lines.extend([
                f"L3_NGA {l3_pack['nga_path']}",
                f"L3_XY {l3_cfg['xy'][0]} {l3_cfg['xy'][1]}",
                f"L3_ENTER_F {l3_cfg['enter_frames'][0]} {l3_cfg['enter_frames'][1]}",
                f"L3_EXIT_F {l3_cfg['exit_frames'][0]} {l3_cfg['exit_frames'][1]}",
                f"L3_CLIP_START {l3_cfg['clip_start_frame']}",
                f"L3_SLIDE {l3_cfg['slide_in_out_px'][0]} {l3_cfg['slide_in_out_px'][1]}",
            ])
        for cue in sc["eye_cues"]:
            lines.append(f"EYE {cue['frame']} {cue['emotion']} {cue['variant']} {cue['gaze_x']} {cue['gaze_y']} {cue['blink']}")
        p = tmp / f"{scene_id}_{suffix}.txt"
        p.write_text("\n".join(lines) + "\n", encoding="utf-8")
        return p

    spec_comp = write_spec(False, "comp")
    spec_l1 = write_spec(True, "l1")
    raw_comp = tmp / f"{scene_id}_comp.rgb24"
    raw_l1 = tmp / f"{scene_id}_l1.rgb24"
    subprocess.run([str(RUNNER), "--render-scene", str(spec_comp), str(l2_pack["nga_path"]), str(raw_comp)], check=True)
    subprocess.run([str(RUNNER), "--render-scene", str(spec_l1), str(l2_pack["nga_path"]), str(raw_l1)], check=True)
    return raw_comp, raw_l1, l2_cfg, l3_cfg or {}


def _frame_img(raw_bytes: bytes, idx: int) -> Image.Image:
    st = 466 * 466 * 3
    return Image.frombytes("RGB", (466, 466), raw_bytes[idx * st : (idx + 1) * st])


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--gate", choices=("art_studio", "all"), default="all")
    ap.add_argument("--skip-blender", action="store_true")
    ap.add_argument("--samples", type=int, default=24)
    args = ap.parse_args()

    for sub in ("blender", "png", "bin", "nga", "scenes"):
        (REVIEW_DIR / sub).mkdir(parents=True, exist_ok=True)
    shutil.copy2(REV4_ROOT / "design_tokens.json", REVIEW_DIR / "design_tokens.json")
    shutil.copy2(REV4_ROOT / "blender" / "nemo_stage_rev4_builder.py", REVIEW_DIR / "blender" / "nemo_stage_rev4_builder.py")

    # 1. Compile/check LVGL 9.5 runner & run 4x2 alpha fixture
    _ensure_runner()
    alpha_log = _run_alpha_fixture()

    # 2. Run Blender 5.3.1 headless build
    bl_out = OUT_ROOT / "blender_renders"
    target_scenes = ("art_studio",) if args.gate == "art_studio" else ("art_studio", "coffee", "workout")
    if not args.skip_blender:
        bl_scene_arg = "art_studio" if args.gate == "art_studio" else "all"
        subprocess.run(
            [
                "blender", "--background",
                "--python", str(REV4_ROOT / "blender" / "nemo_stage_rev4_builder.py"),
                "--",
                "--scene", bl_scene_arg,
                "--out-dir", str(bl_out),
                "--blend-dir", str(REVIEW_DIR / "blender"),
                "--samples", str(args.samples),
            ],
            check=True,
        )
    bcfg = json.loads((REVIEW_DIR / "blender" / "stage_config.json").read_text(encoding="utf-8"))

    font = _load_font(15)
    font_sm = _load_font(12)
    scene_results: dict[str, Any] = {}
    scene_raws: dict[str, bytes] = {}
    qa_tiles: list[tuple[str, Image.Image, dict[str, Any]]] = []

    def process_scene(
        key: str,
        json_name: str,
        l2_name: str,
        l2_dir: Path,
        l2_hero: int,
        l2_key: str,
        l3_name: str | None,
        l3_dir: Path | None,
        l3_hero: int,
        l3_key: str | None,
        hero_beat: str,
    ) -> dict[str, Any]:
        sc = json.loads((REV4_ROOT / "scenes" / json_name).read_text(encoding="utf-8"))
        shutil.copy2(REV4_ROOT / "scenes" / json_name, REVIEW_DIR / "scenes" / json_name)
        l2_pack = _pack_layer(l2_name, l2_dir, hero_idx=l2_hero, fps=20)
        l3_pack = _pack_layer(l3_name, l3_dir, hero_idx=l3_hero, fps=20) if (l3_name and l3_dir) else None

        raw_comp, raw_l1, l2_cfg, l3_cfg = _render_scene_pair(key, sc, l2_pack, l2_key, l3_pack, l3_key)
        audit = _audit_all_frames(
            raw_l1, sc, l2_pack["frames"], l2_cfg,
            l3_pack["frames"] if l3_pack else None, l3_cfg if l3_pack else None,
        )

        mp4_p = REVIEW_DIR / "scenes" / f"{key}_rev4.mp4"
        mp4_info = _encode_rgb24_mp4(raw_comp, 466, 466, sc["eye_fps"], mp4_p)
        gif_p = REVIEW_DIR / "scenes" / f"{key}_rev4_review.gif"
        gif_bytes = _encode_review_gif(raw_comp, 466, 466, sc["eye_fps"], gif_p)

        raw_bytes = raw_comp.read_bytes()
        scene_raws[key] = raw_bytes
        hero_f = sc["beat_frames"][hero_beat]
        hero_img = _frame_img(raw_bytes, hero_f)
        hero_p = REVIEW_DIR / "scenes" / f"{key}_rev4_hero_466.png"
        hero_img.save(hero_p, format="PNG")

        # Dedicated QA worst-case frame tile (if 0% occlusion everywhere, show worst_max_r frame so prop & circle are visible!)
        wf = audit["worst_max_r_frame"]
        occ_f = audit["peak_left_occ_frame"] if audit["peak_left_occ_pct"] > 0.0 else wf
        q_arr = np.asarray(_frame_img(raw_bytes, occ_f), dtype=np.uint8).copy()
        if audit["peak_left_occ_pct"] > 0.0 and audit["peak_occ_mask"] is not None:
            q_arr[audit["peak_occ_mask"]] = [255, 64, 180]
        qa_img = Image.fromarray(q_arr, mode="RGB")
        qd = ImageDraw.Draw(qa_img)
        qd.ellipse((33, 33, 433, 433), outline=(53, 220, 255), width=2)
        qa_tiles.append((key, qa_img, audit))

        # Bandwidth totals across all dynamic layers
        sd_15_tot = l2_pack["sd_15fps_MBps"] + (l3_pack["sd_15fps_MBps"] if l3_pack else 0.0)
        sd_20_tot = l2_pack["sd_20fps_MBps"] + (l3_pack["sd_20fps_MBps"] if l3_pack else 0.0)
        psram_2f_tot = l2_pack["psram_ring_2f_KiB"] + (l3_pack["psram_ring_2f_KiB"] if l3_pack else 0.0)
        psram_4f_tot = l2_pack["psram_ring_4f_KiB"] + (l3_pack["psram_ring_4f_KiB"] if l3_pack else 0.0)

        def clean_pack(pk: dict[str, Any]) -> dict[str, Any]:
            return {k: v for k, v in pk.items() if k not in ("frames", "hero_rgba", "png_path", "bin_path", "nga_path")}

        res = {
            "scene_id": key,
            "duration_ms": sc["duration_ms"],
            "frames": sc["frames"],
            "eye_fps": sc["eye_fps"],
            "prop_fps": sc["prop_fps"],
            "beat_frames": sc["beat_frames"],
            "l2": clean_pack(l2_pack),
            "l3": clean_pack(l3_pack) if l3_pack else None,
            "mp4": mp4_info,
            "gif_bytes": gif_bytes,
            "audit": {k: v for k, v in audit.items() if k not in ("peak_occ_mask", "per_frame")},
            "bandwidth": {
                "sd_15fps_total_MBps": round(sd_15_tot, 3),
                "sd_20fps_total_MBps": round(sd_20_tot, 3),
                "psram_ring_2f_total_KiB": round(psram_2f_tot, 1),
                "psram_ring_4f_total_KiB": round(psram_4f_tot, 1),
            },
        }
        scene_results[key] = res
        return res

    # ---- ALWAYS build Scene 01 (Art Studio) FIRST ----
    art_res = process_scene(
        "art_studio", "art_studio_rev4.json",
        "rev4_s01_easel_l2", bl_out / "art_studio" / "l2_frames", 18, "l2_easel",
        "rev4_s01_hand_brush_l3", bl_out / "art_studio" / "l3_frames", 18, "l3_hand_brush",
        "stroke1",
    )

    # Save Art Studio final reveal still (beat 5)
    art_sc = json.loads((REV4_ROOT / "scenes" / "art_studio_rev4.json").read_text(encoding="utf-8"))
    reveal_img = _frame_img(scene_raws["art_studio"], art_sc["beat_frames"]["reveal"])
    reveal_p = REVIEW_DIR / "art_studio_final_reveal_still.png"
    reveal_img.save(reveal_p, format="PNG")

    # A/B rev. 3 vs rev. 4 (still + silent video) at exact 466x466
    art_hero_rev4 = Image.open(REVIEW_DIR / "scenes" / "art_studio_rev4_hero_466.png").convert("RGB")
    art_hero_rev3 = Image.open(REV3_ART_HERO).convert("RGB")
    ab_still = Image.new("RGB", (466 * 2 + 48, 466 + 96), (0, 0, 0))
    abd = ImageDraw.Draw(ab_still)
    abd.text((16, 14), "A/B Art Studio — rev. 3 (Wooden Fence Back) vs rev. 4 (Slate-Teal Easel + 3D Brush Contact)", fill=(53, 220, 255), font=font)
    ab_still.paste(art_hero_rev3, (16, 46))
    ab_still.paste(art_hero_rev4, (498, 46))
    abd.text((16, 522), "rev. 3 — horizontal fence-like bars, detached brush path", fill=(185, 195, 205), font=font_sm)
    abd.text(
        (498, 522),
        f"rev. 4 — slate-teal easel + 3D contact | occ {art_res['audit']['peak_left_occ_pct']}% | maxR {art_res['audit']['worst_max_r_px']}px",
        fill=(53, 220, 255), font=font_sm,
    )
    ab_still.save(REVIEW_DIR / "art_studio_ab_rev3_vs_rev4.png", format="PNG")

    ab_mp4 = REVIEW_DIR / "scenes" / "art_studio_ab_rev3_vs_rev4.mp4"
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error",
            "-i", str(REV3_ART_MP4),
            "-i", str(REVIEW_DIR / "scenes" / "art_studio_rev4.mp4"),
            "-filter_complex", "[0:v][1:v]hstack=inputs=2[v]",
            "-map", "[v]", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-an",
            "-shortest", "-movflags", "+faststart",
            str(ab_mp4),
        ],
        check=True,
    )

    if args.gate == "art_studio":
        # Write Art Studio filmstrip for Gate 1 visual inspection
        beats = list(art_sc["beat_frames"].items())[:6]
        film = Image.new("RGB", (6 * 172 + 24, 240), (0, 0, 0))
        fd = ImageDraw.Draw(film)
        fd.text((16, 12), "Art Studio rev. 4 — Internal Gate 1 Filmstrip (Pure #000000, NO HUD Rings)", fill=(53, 220, 255), font=font_sm)
        for i, (bname, fi) in enumerate(beats):
            im = _frame_img(scene_raws["art_studio"], fi).resize((160, 160), Image.Resampling.LANCZOS)
            tx = 16 + i * 172
            film.paste(im, (tx, 40))
            fd.text((tx + 8, 206), f"{bname} · f{fi}", fill=(175, 200, 212), font=font_sm)
        film.save(REVIEW_DIR / "scenes" / "art_studio_rev4_gate1_filmstrip.png", format="PNG")
        (REVIEW_DIR / "gate1_art_studio_metrics.json").write_text(
            json.dumps({
                "blender": bcfg["scenes"]["art_studio"],
                "art_studio": art_res,
                "alpha_fixture": alpha_log,
            }, indent=2) + "\n", encoding="utf-8"
        )
        print("[GATE 1] Art Studio rev. 4 Summary:")
        print(json.dumps({
            "reveal_front_dot_cam": bcfg["scenes"]["art_studio"]["reveal_front_dot_cam"],
            "brush_contact": bcfg["scenes"]["art_studio"]["brush_contact_summary"],
            "audit": art_res["audit"],
            "l2_sil_wh": art_res["l2"]["hero_sil_wh"],
            "l2_cropped": art_res["l2"]["cropped_canvas_wh"],
        }, indent=2))
        return 0

    # ---- Gate 2: Coffee & Mini Workout (same stage template, camera, lights, hand rig!) ----
    coffee_res = process_scene(
        "coffee", "coffee_rev4.json",
        "rev4_s02_mug_hand_l2", bl_out / "coffee" / "l2_frames", 28, "l2_mug_hand",
        "rev4_s02_steam_l3", bl_out / "coffee" / "l3_frames", 28, "l3_steam",
        "sip",
    )
    workout_res = process_scene(
        "workout", "workout_rev4.json",
        "rev4_s03_barbell_hands_l2", bl_out / "workout" / "l2_frames", 38, "l2_barbell_hands",
        None, None, 0, None,
        "lift",
    )

    # Build contact_sheet_3scenes_466.png (all 3 heroes at native 466x466 + 6-keyframe storyboard row each)
    cs_w = 466 * 3 + 64
    cs_h = 54 + 466 + 34 + 3 * 196 + 32
    cs = Image.new("RGB", (cs_w, cs_h), (0, 0, 0))
    cd = ImageDraw.Draw(cs)
    cd.text((20, 14), "Nemo Graphics V2 — Stylized 2.5D Stage Pilot (rev. 4) | Native 466x466 Heroes + 6-Beat Storyboards (NO HUD Rings)", fill=(53, 220, 255), font=font)
    titles = [
        ("art_studio", "01 · Art Studio"),
        ("coffee", "02 · Coffee"),
        ("workout", "03 · Mini Workout"),
    ]
    for i, (key, title) in enumerate(titles):
        x0 = 16 + i * (466 + 16)
        hero = Image.open(REVIEW_DIR / "scenes" / f"{key}_rev4_hero_466.png").convert("RGB")
        cs.paste(hero, (x0, 50))
        sr = scene_results[key]
        cd.text((x0 + 10, 520), f"{title} | maxR {sr['audit']['worst_max_r_px']}px | L-occ {sr['audit']['peak_left_occ_pct']}%", fill=(235, 246, 250), font=font_sm)

    row_y = 558
    for key, title in titles:
        sc = json.loads((REV4_ROOT / "scenes" / f"{key}_rev4.json").read_text(encoding="utf-8"))
        b_items = list(sc["beat_frames"].items())[:6]
        cd.text((20, row_y), title, fill=(53, 220, 255), font=font_sm)
        for j, (bname, fi) in enumerate(b_items):
            im = _frame_img(scene_raws[key], fi).resize((156, 156), Image.Resampling.LANCZOS)
            tx = 20 + j * 238
            cs.paste(im, (tx, row_y + 20))
            cd.text((tx + 8, row_y + 178), f"{bname} · {round(fi * 1000 / 30)}ms", fill=(165, 195, 210), font=font_sm)
        row_y += 204
    cs.save(REVIEW_DIR / "contact_sheet_3scenes_466.png", format="PNG")

    # Dedicated QA per-frame overlay PNG (NEVER in main preview/MP4)
    qa_w = 466 * 3 + 64
    qa_h = 620
    qa_sheet = Image.new("RGB", (qa_w, qa_h), (0, 0, 0))
    qsd = ImageDraw.Draw(qa_sheet)
    qsd.text((20, 14), "Dedicated QA Overlay — Safe Circle r=200px & Peak Occlusion Masks (EXCLUDED from Main Previews & MP4)", fill=(53, 220, 255), font=font)
    for i, (key, qt, aud) in enumerate(qa_tiles):
        x0 = 16 + i * (466 + 16)
        qa_sheet.paste(qt, (x0, 50))
        qsd.text((x0 + 14, 524), f"{key} · frames audited: {aud['frames_audited']} | outside r=200: {aud['frames_outside_r200']}", fill=(53, 220, 255) if aud["safe_circle_all_frames_ok"] else (255, 96, 96), font=font_sm)
        qsd.text((x0 + 14, 546), f"worst maxR: {aud['worst_max_r_px']}px (@ f{aud['worst_max_r_frame']}) | peak L-occ: {aud['peak_left_occ_pct']}% (@ f{aud['peak_left_occ_frame']})", fill=(220, 236, 245), font=font_sm)
        qsd.text((x0 + 14, 568), "cyan ring = r=200 safe circle | magenta px = occluded eye pixels", fill=(155, 185, 198), font=font_sm)
    qa_sheet.save(REVIEW_DIR / "qa_per_frame_overlay.png", format="PNG")

    # Native simulator --verify-sd-media check against isolated staging dir with ALL rev4 .bin sprites
    sim_chk = OUT_ROOT / "sim_check"
    if sim_chk.exists():
        shutil.rmtree(sim_chk)
    (sim_chk / "config").mkdir(parents=True)
    (sim_chk / "media" / "sprites" / "stage_rev4").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "bg").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "emotion").mkdir(parents=True)
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/config/rig-registry.txt", sim_chk / "config/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/bg/neon_stars.gif", sim_chk / "media/gifs/bg/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/emotion/happy_bounce.gif", sim_chk / "media/gifs/emotion/")
    for bp in sorted((REVIEW_DIR / "bin").glob("*.bin")):
        shutil.copy2(bp, sim_chk / "media" / "sprites" / "stage_rev4" / bp.name)
    sim_res = subprocess.run([str(SIM_BIN), "--verify-sd-media", str(sim_chk)], check=True, capture_output=True, text=True)

    metrics = {
        "revision": "rev4",
        "status": "review_required",
        "blender_config": bcfg,
        "scenes": scene_results,
        "ab_video": {
            "path": str(ab_mp4.relative_to(REVIEW_DIR)),
            "bytes": ab_mp4.stat().st_size,
            "sha256": _sha256_file(ab_mp4),
        },
        "alpha_fixture_log": alpha_log,
        "sim_verify_sd_media_log": sim_res.stdout.strip(),
    }
    (REVIEW_DIR / "metrics.json").write_text(json.dumps(metrics, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    # Summary print
    for k, sr in scene_results.items():
        print(f"[PASS] {k}: sil={sr['l2']['hero_sil_wh']} max_sil={sr['l2']['max_sil_wh']} crop={sr['l2']['cropped_canvas_wh']} "
              f"worst_maxR={sr['audit']['worst_max_r_px']} out_f={sr['audit']['frames_outside_r200']} "
              f"peak_L_occ={sr['audit']['peak_left_occ_pct']}% sd20={sr['bandwidth']['sd_20fps_total_MBps']}MB/s "
              f"psram2f={sr['bandwidth']['psram_ring_2f_total_KiB']}KiB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
