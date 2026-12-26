"""Builds Nemo Stylized 2.5D Stage pilot deliverables (rev. 2) using Blender 5.3.1 + LVGL 9.5."""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from .clip_packer import pack_nga1, verify_nga1
from .qa_graphics import _render_legacy_reference, check_icon_qa
from .rework_expressive_2d import _ensure_runner, _load_font, _paste_on_black, _run_alpha_fixture, _silhouette_stats
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
STAGE_ROOT = REPO_ROOT / "assets" / "graphics" / "v2" / "stage_25d"
V25D_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
E2D_ROOT = V25D_ROOT / "expressive_2d"
OUT_ROOT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_pilot"
REVIEW_DIR = OUT_ROOT / "review"
RUNNER = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rework" / "bin" / "host_lvgl_rework_runner"
SIM_BIN = REPO_ROOT / "sim" / "macos_deskbot_sim" / "build" / "deskbot_sim"

SCENES: list[dict[str, Any]] = [
    {"scene_id": "stage_s01_coffee", "prop_id": "p001", "label": "01 · Coffee", "native": 128, "pivot": [0.5, 0.72], "hero_sample_frac": 0.44},
    {"scene_id": "stage_s02_workout", "prop_id": "p089", "label": "02 · Mini Workout", "native": 160, "pivot": [0.5, 0.56], "hero_sample_frac": 0.46},
    {"scene_id": "stage_s03_art_studio", "prop_id": "stage_s03_art_studio", "label": "03 · Mini Art Studio", "native": 160, "pivot": [0.5, 0.70], "hero_sample_frac": 0.64},
]
SIZES: tuple[int, ...] = (64, 96, 128, 160)


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _check_straight_alpha_fringe(img: Image.Image) -> dict[str, Any]:
    """Detects dark premultiplied black halo bleeding into semi-transparent edge pixels."""
    arr = np.asarray(img, dtype=np.float32)
    a = arr[..., 3]
    semi = (a >= 16) & (a <= 200)
    if not np.any(semi):
        return {"semi_px": 0, "mean_luma_semi": 0.0, "dark_fringe_pct": 0.0}
    rgb = arr[semi, :3]
    luma = 0.2126 * rgb[:, 0] + 0.7152 * rgb[:, 1] + 0.0722 * rgb[:, 2]
    dark_pct = float(100.0 * np.mean(luma < 8.0))
    return {
        "semi_px": int(semi.sum()),
        "mean_luma_semi": round(float(luma.mean()), 1),
        "dark_fringe_pct": round(dark_pct, 2),
    }


def _union_bbox(frames: list[Image.Image], thresh: int = 12) -> tuple[int, int, int, int]:
    x0, y0, x1, y1 = 9999, 9999, -1, -1
    for fr in frames:
        arr = np.asarray(fr, dtype=np.uint8)
        ys, xs = np.nonzero(arr[..., 3] >= thresh)
        if len(xs) == 0:
            continue
        x0 = min(x0, int(xs.min()))
        y0 = min(y0, int(ys.min()))
        x1 = max(x1, int(xs.max()) + 1)
        y1 = max(y1, int(ys.max()) + 1)
    if x1 < 0:
        return (0, 0, 0, 0)
    return (x0, y0, x1, y1)


def _encode_rgb24_to_mp4(raw_path: Path, w: int, h: int, fps: int, out_mp4: Path) -> dict[str, Any]:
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
        "ffprobe": [ln.strip() for ln in probe.stdout.splitlines() if ln.strip()],
    }


def _encode_review_gif(raw_rgb24: Path, w: int, h: int, fps: int, out_gif: Path) -> int:
    """Encodes a review-only animated GIF (NOT a runtime format!)."""
    out_gif.parent.mkdir(parents=True, exist_ok=True)
    # Downsample to 233x233 @ 10fps for compact easy visual review
    vf = "fps=10,scale=234:234:flags=lanczos,split[s0][s1];[s0]palettegen=max_colors=128[p];[s1][p]paletteuse=dither=bayer"
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error",
            "-f", "rawvideo", "-pix_fmt", "rgb24",
            "-s", f"{w}x{h}", "-r", str(fps),
            "-i", str(raw_rgb24),
            "-vf", vf,
            str(out_gif),
        ],
        check=True,
    )
    return out_gif.stat().st_size


def _render_4way_p001(stage_p001_160: Image.Image, out_path: Path) -> dict[str, Any]:
    sz = 160
    card_w, card_h = 228, 256
    gap = 18
    header_h = 70
    total_w = 24 + 4 * (card_w + gap)
    total_h = header_h + card_h + 24

    sheet = Image.new("RGB", (total_w, total_h), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    font = _load_font(15)
    font_sm = _load_font(12)
    dr.text((20, 16), "p001 Coffee — 4-Way Art Direction Comparison (160x160 RGB565A8 on AMOLED #000000)", fill=(53, 220, 255), font=font)
    dr.text((20, 40), "A: Legacy  |  B: Soft Neon 2.5D  |  C: Expressive 2D (Soft Toon)  |  D: Stylized 2.5D Stage (Blender Matte 3D)", fill=(145, 175, 190), font=font_sm)

    leg_q, _ = _render_legacy_reference("p001", sz)
    v25_q, _ = roundtrip_rgb565a8_image(rasterize_svg((V25D_ROOT / "icons/p001.svg").read_text(), sz, supersample=2, source_name="p001.svg"))
    e2d_q, _ = roundtrip_rgb565a8_image(rasterize_svg((E2D_ROOT / "icons/p001.svg").read_text(), sz, supersample=2, source_name="p001.svg"))
    st_q = stage_p001_160

    cols = [
        ("A · Legacy", (150, 160, 170), (52, 62, 72), leg_q, "legacy neon"),
        ("B · Soft Neon 2.5D", (255, 196, 92), (108, 86, 46), v25_q, "SVG gradients/glow"),
        ("C · Expressive 2D", (120, 220, 255), (42, 108, 130), e2d_q, "flat cel Soft Toon"),
        ("D · Stage 2.5D (3D)", (53, 220, 255), (53, 220, 255), st_q, "Blender Cycles matte"),
    ]
    report: dict[str, Any] = {}
    for i, (title, tcol, bcol, qimg, sub) in enumerate(cols):
        x0 = 20 + i * (card_w + gap)
        y0 = header_h
        dr.rounded_rectangle((x0, y0, x0 + card_w, y0 + card_h - 10), radius=14, outline=bcol, width=2 if i == 3 else 1)
        dr.text((x0 + 12, y0 + 12), title, fill=tcol, font=font_sm)
        _paste_on_black(sheet, qimg, x0 + (card_w - sz) // 2, y0 + 38)
        sil = _silhouette_stats(qimg)
        dr.text((x0 + 12, y0 + card_h - 50), sub, fill=(170, 190, 202), font=font_sm)
        dr.text((x0 + 12, y0 + card_h - 32), f"bbox {sil['bbox_w']}x{sil['bbox_h']}px · {sil['occupancy_pct']}% fill", fill=(120, 155, 172), font=font_sm)
        report[title] = sil

    sheet.save(out_path, format="PNG")
    return report


def _render_contact_sheet(all_q: dict[str, dict[int, Image.Image]], all_b: dict[str, dict[int, int]], out_path: Path) -> None:
    font = _load_font(14)
    font_sm = _load_font(12)
    row_h = 200
    label_w = 278
    col_widths = [max(s + 36, 136) for s in SIZES]
    amoled_col_w = 240
    header_h = 56
    total_w = label_w + sum(col_widths) + amoled_col_w + 24
    total_h = header_h + len(SCENES) * row_h + 24

    sheet = Image.new("RGB", (total_w, total_h), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    dr.text((18, 16), "Nemo Stylized 2.5D Stage — 64/96/128/160px RGB565A8 Contact Sheet (Blender Cycles Matte)", fill=(53, 220, 255), font=font)
    cx = label_w
    for s, cw in zip(SIZES, col_widths):
        dr.text((cx + cw // 2 - 18, 36), f"{s}px", fill=(160, 190, 205), font=font_sm)
        cx += cw
    dr.text((cx + 38, 36), "Round AMOLED (r=200)", fill=(160, 190, 205), font=font_sm)

    for r_idx, spec in enumerate(SCENES):
        pid = spec["prop_id"]
        y0 = header_h + r_idx * row_h
        dr.line((12, y0, total_w - 12, y0), fill=(24, 38, 48), width=1)
        dr.text((18, y0 + 66), spec["label"], fill=(240, 250, 255), font=font)
        dr.text((18, y0 + 88), f"id: {pid} · native {spec['native']}px", fill=(130, 175, 195), font=font_sm)
        dr.text((18, y0 + 108), "status: review_required", fill=(255, 196, 92), font=font_sm)

        x_cur = label_w
        for s, cw in zip(SIZES, col_widths):
            px = x_cur + (cw - s) // 2
            py = y0 + (row_h - s) // 2
            _paste_on_black(sheet, all_q[pid][s], px, py)
            dr.rectangle((px - 1, py - 1, px + s, py + s), outline=(28, 44, 56), width=1)
            dr.text((px + s // 2 - 22, py + s + 6), f"{all_b[pid][s] // 1024} KiB", fill=(110, 145, 160), font=font_sm)
            x_cur += cw

        disp = Image.new("RGB", (466, 466), (0, 0, 0))
        dd = ImageDraw.Draw(disp)
        dd.ellipse((0, 0, 465, 465), outline=(45, 75, 92), width=3)
        dd.ellipse((33, 33, 433, 433), outline=(53, 220, 255), width=2)
        nat = spec["native"]
        _paste_on_black(disp, all_q[pid][nat], 233 - nat // 2, 233 - nat // 2)
        sheet.paste(disp.resize((180, 180), Image.Resampling.LANCZOS), (x_cur + (amoled_col_w - 180) // 2, y0 + (row_h - 180) // 2))

    sheet.save(out_path, format="PNG")


def main() -> int:
    for sub in ("blender", "png", "bin", "nga", "scenes"):
        (REVIEW_DIR / sub).mkdir(parents=True, exist_ok=True)
    shutil.copy2(STAGE_ROOT / "design_tokens.json", REVIEW_DIR / "design_tokens.json")
    shutil.copy2(STAGE_ROOT / "blender" / "nemo_stage_builder.py", REVIEW_DIR / "blender" / "nemo_stage_builder.py")

    # 1. Recompile host LVGL 9.5 runner (30fps eyes + 20fps NGA1 + background FX layer)
    _ensure_runner()
    alpha_log = _run_alpha_fixture()

    # 2. Run Blender 5.3.1 headless to produce .blend files + RGBA sequences + hero stills
    blender_out = OUT_ROOT / "blender_renders"
    if blender_out.exists():
        shutil.rmtree(blender_out)
    subprocess.run(
        [
            "blender", "--background",
            "--python", str(STAGE_ROOT / "blender" / "nemo_stage_builder.py"),
            "--",
            "--out-dir", str(blender_out),
            "--blend-dir", str(REVIEW_DIR / "blender"),
            "--samples", "20",
        ],
        check=True,
    )
    blender_cfg = json.loads((REVIEW_DIR / "blender" / "stage_config.json").read_text(encoding="utf-8"))

    all_q: dict[str, dict[int, Image.Image]] = {}
    all_b: dict[str, dict[int, int]] = {}
    prop_metrics: list[dict[str, Any]] = []
    clip_metrics: list[dict[str, Any]] = []
    scene_metrics: list[dict[str, Any]] = []
    hero_composites: list[tuple[str, Image.Image]] = []
    filmstrip_rows: list[tuple[str, list[tuple[str, Image.Image]]]] = []

    raw_tmp = OUT_ROOT / "raw_scenes"
    raw_tmp.mkdir(parents=True, exist_ok=True)

    for spec in SCENES:
        pid = spec["prop_id"]
        all_q[pid] = {}
        all_b[pid] = {}

        # Hero multi-size PNGs -> RGB565A8 quantized QA + native .bin
        native_qa: dict[str, Any] | None = None
        for sz in SIZES:
            src_png = blender_out / pid / "hero" / f"{pid}_{sz}.png"
            dst_png = REVIEW_DIR / "png" / f"{pid}_{sz}.png"
            shutil.copy2(src_png, dst_png)
            im = Image.open(src_png).convert("RGBA")
            q_im, bin_bytes = roundtrip_rgb565a8_image(im)
            all_q[pid][sz] = q_im
            all_b[pid][sz] = len(bin_bytes)
            if sz == spec["native"]:
                bin_out = REVIEW_DIR / "bin" / f"{pid}.bin"
                bin_out.write_bytes(bin_bytes)
                qa = check_icon_qa(im, icon_id=pid, native_size_px=sz)
                qa["fringe_check"] = _check_straight_alpha_fringe(im)
                qa["unique_rgb565_colors"] = int(len(np.unique(np.frombuffer(bin_bytes[12 : 12 + sz * sz * 2], dtype="<u2"))))
                qa["sha256"] = _sha256_file(bin_out)
                native_qa = qa
        assert native_qa is not None
        prop_metrics.append(native_qa)

        # Pack Blender RGBA frame sequence -> NGA1 (20 FPS)
        seq_files = sorted((blender_out / pid / "frames").glob("frame_*.png"))
        frames = [Image.open(fp).convert("RGBA") for fp in seq_files]
        ts_ms = [i * 50 for i in range(len(frames))]
        dur_ms = [50 for _ in range(len(frames))]
        nga_bytes = pack_nga1(frames, ts_ms, dur_ms, pivot_norm=spec["pivot"])
        nga_info = verify_nga1(nga_bytes)
        nga_out = REVIEW_DIR / "nga" / f"{spec['scene_id']}.nga"
        nga_out.write_bytes(nga_bytes)

        ub = _union_bbox(frames)
        ub_w = max(2, ub[2] - ub[0])
        ub_h = max(2, ub[3] - ub[1])
        clip_metrics.append({
            "id": spec["scene_id"],
            "prop_id": pid,
            "fps": 20,
            "frame_count": nga_info["frame_count"],
            "duration_ms": nga_info["timebase_ms"],
            "canvas": nga_info["canvas"],
            "nga_bytes": nga_info["total_bytes"],
            "nga_sha256": _sha256_file(nga_out),
            "union_bbox": list(ub),
            "dirty_rect_px": [ub_w, ub_h],
            "dirty_rect_rgb565_bytes": ub_w * ub_h * 2,
            "sd_20fps_MBps": round(spec["native"] * spec["native"] * 3 * 20 / 1e6, 3),
            "sd_15fps_MBps": round(spec["native"] * spec["native"] * 3 * 15 / 1e6, 3),
            "psram_ring_2_KiB": round(spec["native"] * spec["native"] * 3 * 2 / 1024, 1),
            "psram_ring_4_KiB": round(spec["native"] * spec["native"] * 3 * 4 / 1024, 1),
        })

        # Render full 466x466 3-layer scene (30 FPS DeskbotEyes + 20 FPS Blender NGA1 + background FX)
        sc = json.loads((STAGE_ROOT / "scenes" / f"{spec['scene_id']}.json").read_text(encoding="utf-8"))
        lines = [
            f"FPS {sc['eye_fps']}",
            f"FRAMES {sc['frames']}",
            f"PROP_XY {sc['prop_xy'][0]} {sc['prop_xy'][1]}",
            f"ENTER_F {sc['enter_frames'][0]} {sc['enter_frames'][1]}",
            f"EXIT_F {sc['exit_frames'][0]} {sc['exit_frames'][1]}",
            f"CLIP_START {sc['clip_start_frame']}",
            f"BG_FX_HEX {sc['bg_fx']['hex']} {sc['bg_fx']['opacity']}",
        ]
        for cue in sc["eye_cues"]:
            lines.append(f"EYE {cue['frame']} {cue['emotion']} {cue['variant']} {cue['gaze_x']} {cue['gaze_y']} {cue['blink']}")
        spec_txt = raw_tmp / f"{sc['id']}.txt"
        spec_txt.write_text("\n".join(lines) + "\n", encoding="utf-8")
        raw_p = raw_tmp / f"{sc['id']}.rgb24"
        subprocess.run([str(RUNNER), "--render-scene", str(spec_txt), str(nga_out), str(raw_p)], check=True)

        mp4_p = REVIEW_DIR / "scenes" / f"{sc['id']}.mp4"
        gif_p = REVIEW_DIR / "scenes" / f"{sc['id']}_review.gif"
        mp4_info = _encode_rgb24_to_mp4(raw_p, 466, 466, sc["eye_fps"], mp4_p)
        gif_bytes = _encode_review_gif(raw_p, 466, 466, sc["eye_fps"], gif_p)
        scene_metrics.append({
            "id": sc["id"],
            "title": sc["title"],
            "mp4": mp4_info["path"],
            "mp4_bytes": mp4_info["bytes"],
            "mp4_ffprobe": mp4_info["ffprobe"],
            "mp4_sha256": _sha256_file(mp4_p),
            "gif_review_only": str(gif_p.relative_to(REVIEW_DIR)),
            "gif_bytes": gif_bytes,
        })

        # Extract hero 466x466 composite & 6-beat filmstrip
        raw_bytes = raw_p.read_bytes()
        fstride = 466 * 466 * 3
        tot_f = sc["frames"]
        hero_idx = int(round((tot_f - 1) * spec["hero_sample_frac"]))
        hero_im = Image.frombytes("RGB", (466, 466), raw_bytes[hero_idx * fstride : (hero_idx + 1) * fstride])
        hero_im.save(REVIEW_DIR / "scenes" / f"{sc['id']}_hero_466.png", format="PNG")
        hero_composites.append((spec["label"], hero_im))

        idxs = [int(round((tot_f - 1) * frac)) for frac in (0.04, 0.22, 0.38, 0.54, 0.72, 0.94)]
        thumbs = []
        for idx in idxs:
            im_f = Image.frombytes("RGB", (466, 466), raw_bytes[idx * fstride : (idx + 1) * fstride]).resize((156, 156), Image.Resampling.LANCZOS)
            thumbs.append((f"{round(idx * 1000 / sc['eye_fps'])}ms", im_f))
        filmstrip_rows.append((spec["label"], thumbs))

    # Build visual review sheets
    cmp_4way = _render_4way_p001(all_q["p001"][160], REVIEW_DIR / "comparison_4way_p001.png")
    _render_contact_sheet(all_q, all_b, REVIEW_DIR / "contact_sheet_stage_25d.png")

    # Side-by-side 466x466 composites
    font = _load_font(16)
    font_sm = _load_font(12)
    cw, ch = 466, 466
    comp = Image.new("RGB", (cw * 3 + 64, ch + 96), (0, 0, 0))
    cd = ImageDraw.Draw(comp)
    cd.text((20, 16), "Nemo Stylized 2.5D Stage — 466x466 Native LVGL 9.5 Composites (30 FPS Eyes + 20 FPS Blender 3D Props)", fill=(53, 220, 255), font=font)
    for i, (lbl, him) in enumerate(hero_composites):
        x0 = 16 + i * (cw + 16)
        comp.paste(him, (x0, 52))
        cd.text((x0 + 148, ch + 62), lbl, fill=(235, 248, 255), font=font)
    comp.save(REVIEW_DIR / "composites_466_3scenes.png", format="PNG")

    # Filmstrip PNG
    fb = Image.new("RGB", (212 + 6 * 168 + 16, 56 + 3 * 190 + 12), (0, 0, 0))
    fd = ImageDraw.Draw(fb)
    fd.text((18, 16), "3-Scene Keyframe Filmstrip (Silent, 30 FPS Eyes + 20 FPS Blender 3D NGA1 Props, 3-Layer Stage)", fill=(53, 220, 255), font=_load_font(14))
    for r_i, (lbl, thumbs) in enumerate(filmstrip_rows):
        y0 = 52 + r_i * 190
        fd.line((12, y0, fb.width - 12, y0), fill=(26, 42, 54), width=1)
        fd.text((18, y0 + 76), lbl, fill=(240, 250, 255), font=_load_font(13))
        for c_i, (ts_lbl, im_t) in enumerate(thumbs):
            tx = 212 + c_i * 168
            fb.paste(im_t, (tx, y0 + 8))
            fd.text((tx + 54, y0 + 168), ts_lbl, fill=(145, 180, 196), font=font_sm)
    fb.save(REVIEW_DIR / "filmstrip_3scenes.png", format="PNG")

    # Native simulator --verify-sd-media check
    sim_chk = OUT_ROOT / "sim_check"
    if sim_chk.exists():
        shutil.rmtree(sim_chk)
    (sim_chk / "config").mkdir(parents=True)
    (sim_chk / "media" / "sprites" / "stage_25d").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "bg").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "emotion").mkdir(parents=True)
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/config/rig-registry.txt", sim_chk / "config/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/bg/neon_stars.gif", sim_chk / "media/gifs/bg/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/emotion/happy_bounce.gif", sim_chk / "media/gifs/emotion/")
    for spec in SCENES:
        shutil.copy2(REVIEW_DIR / "bin" / f"{spec['prop_id']}.bin", sim_chk / "media/sprites/stage_25d" / f"{spec['prop_id']}.bin")
    sim_res = subprocess.run([str(SIM_BIN), "--verify-sd-media", str(sim_chk)], check=True, capture_output=True, text=True)

    metrics = {
        "blender_config": blender_cfg,
        "props": prop_metrics,
        "clips": clip_metrics,
        "scenes": scene_metrics,
        "comparison_4way_p001": cmp_4way,
        "alpha_fixture_log": alpha_log,
        "sim_verify_sd_media_log": sim_res.stdout.strip(),
    }
    (REVIEW_DIR / "metrics.json").write_text(json.dumps(metrics, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print("[PASS] Built Stylized 2.5D Stage pilot deliverables in", REVIEW_DIR)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
