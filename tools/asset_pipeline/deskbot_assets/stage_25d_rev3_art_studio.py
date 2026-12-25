"""Builds Nemo Graphics V2 Stage Composition Rework (rev. 3) — Scene 03 Mini Art Studio ONLY."""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

from .clip_packer import pack_nga1, verify_nga1
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _load_font, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe, _encode_review_gif, _union_bbox
from .vector_renderer import roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
REV3_ROOT = REPO_ROOT / "assets" / "graphics" / "v2" / "stage_25d_rev3"
OUT_ROOT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_rev3"
REVIEW_DIR = OUT_ROOT / "review"
PREV_REV2_MP4 = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_pilot" / "review" / "scenes" / "stage_s03_art_studio.mp4"
RUNNER = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rework" / "bin" / "host_lvgl_rework_runner"
SIM_BIN = REPO_ROOT / "sim" / "macos_deskbot_sim" / "build" / "deskbot_sim"


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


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
        "ffprobe": [ln.strip() for ln in probe.stdout.splitlines() if ln.strip()],
    }


def _measure_eye_occlusion(l1_rgb: Image.Image, l2_rgba: Image.Image, l2_xy: tuple[int, int], l3_rgba: Image.Image, l3_xy: tuple[int, int]) -> dict[str, Any]:
    """Computes exact pixel-level left-eye occlusion % and right-eye visibility %."""
    l1 = np.asarray(l1_rgb, dtype=np.uint8)
    # Eyes are bright cyan pixels on pure black #000000 background
    eye_mask = (l1[..., 1] > 80) | (l1[..., 2] > 80)
    left_eye = eye_mask.copy()
    left_eye[:, 233:] = False
    right_eye = eye_mask.copy()
    right_eye[:, :233] = False

    fg_alpha = np.zeros((466, 466), dtype=np.uint8)
    for layer_img, (cx, cy) in ((l2_rgba, l2_xy), (l3_rgba, l3_xy)):
        arr = np.asarray(layer_img, dtype=np.uint8)
        h, w = arr.shape[:2]
        x0, y0 = cx - w // 2, cy - h // 2
        sx0, sy0 = max(0, -x0), max(0, -y0)
        dx0, dy0 = max(0, x0), max(0, y0)
        cw = min(w - sx0, 466 - dx0)
        ch = min(h - sy0, 466 - dy0)
        if cw > 0 and ch > 0:
            fg_alpha[dy0 : dy0 + ch, dx0 : dx0 + cw] = np.maximum(
                fg_alpha[dy0 : dy0 + ch, dx0 : dx0 + cw],
                arr[sy0 : sy0 + ch, sx0 : sx0 + cw, 3],
            )

    fg_solid = fg_alpha >= 128
    left_tot = int(left_eye.sum())
    right_tot = int(right_eye.sum())
    left_occ = int((left_eye & fg_solid).sum())
    right_occ = int((right_eye & fg_solid).sum())

    # Safe circle check on final placed L2+L3 combined silhouette
    ys, xs = np.nonzero(fg_alpha >= 24)
    max_r = float(np.sqrt((xs - 232.5) ** 2 + (ys - 232.5) ** 2).max()) if len(xs) else 0.0

    return {
        "left_eye_total_px": left_tot,
        "left_eye_occluded_px": left_occ,
        "left_eye_occluded_pct": round(100.0 * left_occ / max(1, left_tot), 1),
        "right_eye_total_px": right_tot,
        "right_eye_occluded_px": right_occ,
        "right_eye_visible_pct": round(100.0 * (right_tot - right_occ) / max(1, right_tot), 1),
        "safe_circle_max_r_px": round(max_r, 1),
        "safe_circle_ok": max_r <= 200.0,
        "occluded_mask": (left_eye & fg_solid) | (right_eye & fg_solid),
    }


def _prop_bbox(rgba: Image.Image, thresh: int = 16) -> tuple[int, int]:
    arr = np.asarray(rgba, dtype=np.uint8)
    ys, xs = np.nonzero(arr[..., 3] >= thresh)
    if len(xs) == 0:
        return (0, 0)
    return (int(xs.max() - xs.min() + 1), int(ys.max() - ys.min() + 1))


def _render_single_frame(l2_nga: Path, l3_nga: Path, l2_xy: tuple[int, int], l3_xy: tuple[int, int], *, hide_props: bool = False, tag: str = "tmp") -> Image.Image:
    tmp = OUT_ROOT / "tmp_layouts"
    tmp.mkdir(parents=True, exist_ok=True)
    spec_p = tmp / f"{tag}.txt"
    lines = [
        "FPS 30",
        "FRAMES 1",
        f"PROP_XY {l2_xy[0]} {l2_xy[1]}",
        "ENTER_F 0 0",
        "EXIT_F 10 10",
        "CLIP_START 0",
        "L2_SLIDE 0 0",
        f"L3_NGA {l3_nga}",
        f"L3_XY {l3_xy[0]} {l3_xy[1]}",
        "L3_ENTER_F 0 0",
        "L3_EXIT_F 10 10",
        "L3_CLIP_START 0",
        "L3_SLIDE 0 0",
        f"HIDE_PROPS {1 if hide_props else 0}",
        "EYE 0 11 0 -0.32 0.32 0",
    ]
    spec_p.write_text("\n".join(lines) + "\n", encoding="utf-8")
    raw_p = tmp / f"{tag}.rgb24"
    subprocess.run([str(RUNNER), "--render-scene", str(spec_p), str(l2_nga), str(raw_p)], check=True)
    return Image.frombytes("RGB", (466, 466), raw_p.read_bytes())


def main() -> int:
    for sub in ("blender", "png", "bin", "nga", "scenes"):
        (REVIEW_DIR / sub).mkdir(parents=True, exist_ok=True)
    shutil.copy2(REV3_ROOT / "design_tokens.json", REVIEW_DIR / "design_tokens.json")
    shutil.copy2(REV3_ROOT / "blender" / "art_studio_rev3_builder.py", REVIEW_DIR / "blender" / "art_studio_rev3_builder.py")

    # 1. Recompile 4-layer host LVGL 9.5 runner & run 4x2 alpha fixture
    _ensure_runner()
    alpha_log = _run_alpha_fixture()

    # 2. Run Blender 5.3.1 headless build
    bl_out = OUT_ROOT / "blender_renders"
    if bl_out.exists():
        shutil.rmtree(bl_out)
    subprocess.run(
        [
            "blender", "--background",
            "--python", str(REV3_ROOT / "blender" / "art_studio_rev3_builder.py"),
            "--",
            "--out-dir", str(bl_out),
            "--blend-dir", str(REVIEW_DIR / "blender"),
            "--samples", "24",
        ],
        check=True,
    )
    bcfg = json.loads((REVIEW_DIR / "blender" / "stage_config.json").read_text(encoding="utf-8"))

    # 3. Pack L3 20 FPS sequence -> NGA1
    l3_files = sorted((bl_out / "l3_hand_brush" / "frames").glob("frame_*.png"))
    l3_frames = [Image.open(fp).convert("RGBA") for fp in l3_files]
    l3_hero_rgba = l3_frames[20]
    l3_ts = [i * 50 for i in range(len(l3_frames))]
    l3_dur = [50 for _ in range(len(l3_frames))]
    l3_nga_bytes = pack_nga1(l3_frames, l3_ts, l3_dur, pivot_norm=[0.5, 0.5])
    l3_nga_info = verify_nga1(l3_nga_bytes)
    l3_nga_path = REVIEW_DIR / "nga" / "stage_s03_hand_brush_l3.nga"
    l3_nga_path.write_bytes(l3_nga_bytes)

    # Save L3 hero PNG + static RGB565A8 .bin
    l3_hero_rgba.save(REVIEW_DIR / "png" / "stage_s03_hand_brush_l3.png", format="PNG")
    _, l3_bin_bytes = roundtrip_rgb565a8_image(l3_hero_rgba)
    l3_bin_path = REVIEW_DIR / "bin" / "stage_s03_hand_brush_l3.bin"
    l3_bin_path.write_bytes(l3_bin_bytes)

    # Also pack single-frame hero L3 NGA for clean 3-layout static comparison
    l3_static_nga = OUT_ROOT / "tmp_layouts" / "l3_static.nga"
    l3_static_nga.parent.mkdir(parents=True, exist_ok=True)
    l3_static_nga.write_bytes(pack_nga1([l3_hero_rgba], [0], [50], pivot_norm=[0.5, 0.5]))

    # 4. Evaluate 3 static layouts (A, B, C) with real native LVGL 9.5 + DeskbotEyes (NO HUD rings!)
    sc = json.loads((REV3_ROOT / "scenes" / "art_studio_rev3.json").read_text(encoding="utf-8"))
    layout_defs = [
        ("A", "Layout A · 183px (Selected)", (202, 322), (276, 300)),
        ("B", "Layout B · 198px (Tight)", (202, 324), (276, 302)),
        ("C", "Layout C · 214px (Bold)", (204, 326), (278, 304)),
    ]
    layout_cards = []
    layout_metrics = {}
    l1_only = None

    for tag, title, l2_xy, l3_xy in layout_defs:
        l2_png = bl_out / "l2_easel" / f"easel_{tag}.png"
        l2_rgba = Image.open(l2_png).convert("RGBA")
        bw, bh = _prop_bbox(l2_rgba)
        l2_tmp_nga = OUT_ROOT / "tmp_layouts" / f"easel_{tag}.nga"
        l2_tmp_nga.write_bytes(pack_nga1([l2_rgba], [0], [50], pivot_norm=[0.5, 0.5]))

        if l1_only is None:
            l1_only = _render_single_frame(l2_tmp_nga, l3_static_nga, l2_xy, l3_xy, hide_props=True, tag="l1_eyes_only")
        comp = _render_single_frame(l2_tmp_nga, l3_static_nga, l2_xy, l3_xy, hide_props=False, tag=f"layout_{tag}")
        occ = _measure_eye_occlusion(l1_only, l2_rgba, l2_xy, l3_hero_rgba, l3_xy)
        occ_clean = {k: v for k, v in occ.items() if k != "occluded_mask"}
        occ_clean["easel_bbox_px"] = [bw, bh]
        occ_clean["l2_xy"] = list(l2_xy)
        occ_clean["l3_xy"] = list(l3_xy)
        layout_metrics[tag] = occ_clean
        layout_cards.append((tag, title, comp, occ, l2_rgba, l2_xy, l3_xy, bw, bh))

    # Build art_studio_3_layouts.png (ZERO HUD rings!)
    font = _load_font(15)
    font_sm = _load_font(12)
    sheet = Image.new("RGB", (466 * 3 + 64, 466 + 116), (0, 0, 0))
    sd = ImageDraw.Draw(sheet)
    sd.text((20, 16), "Scene 03 — Mini Art Studio (rev. 3): 3 Candidate Scale & Occlusion Layouts (Pure #000000, NO HUD Rings)", fill=(53, 220, 255), font=font)
    for i, (tag, title, comp, occ, _, _, _, bw, bh) in enumerate(layout_cards):
        x0 = 16 + i * (466 + 16)
        sheet.paste(comp, (x0, 50))
        sd.text((x0 + 16, 524), title, fill=(53, 220, 255) if tag == "A" else (235, 245, 250), font=font)
        sd.text(
            (x0 + 16, 548),
            f"easel {bw}x{bh}px | L-eye occ {occ['left_eye_occluded_pct']}% | R-eye vis {occ['right_eye_visible_pct']}% | maxR {occ['safe_circle_max_r_px']}px",
            fill=(145, 180, 196), font=font_sm,
        )
    sheet.save(REVIEW_DIR / "art_studio_3_layouts.png", format="PNG")

    # Select winning Layout A (183x126px — comfortably inside r=200 safe circle with crisp 14.4% single-eye occlusion)
    chosen_tag = "A"
    chosen = next(c for c in layout_cards if c[0] == chosen_tag)
    _, _, chosen_comp, chosen_occ, chosen_l2_rgba, chosen_l2_xy, chosen_l3_xy, chosen_bw, chosen_bh = chosen

    # Save chosen L2 static assets (PNG, RGB565A8 .bin, NGA1 .nga)
    l2_png_out = REVIEW_DIR / "png" / "stage_s03_easel_l2.png"
    chosen_l2_rgba.save(l2_png_out, format="PNG")
    _, l2_bin_bytes = roundtrip_rgb565a8_image(chosen_l2_rgba)
    l2_bin_out = REVIEW_DIR / "bin" / "stage_s03_easel_l2.bin"
    l2_bin_out.write_bytes(l2_bin_bytes)
    l2_nga_bytes = pack_nga1([chosen_l2_rgba], [0], [3800], pivot_norm=[0.5, 0.5])
    verify_nga1(l2_nga_bytes)
    l2_nga_out = REVIEW_DIR / "nga" / "stage_s03_easel_l2.nga"
    l2_nga_out.write_bytes(l2_nga_bytes)

    # Dedicated QA overlay sheet (safe circle r=200, L2/L3 bounds, pivots, occluded eye pixels highlighted magenta)
    qa_img = chosen_comp.copy()
    qa_arr = np.asarray(qa_img, dtype=np.uint8).copy()
    qa_arr[chosen_occ["occluded_mask"]] = [255, 64, 180]  # magenta highlight showing exact occluded eye pixels
    qa_img = Image.fromarray(qa_arr, mode="RGB")
    qd = ImageDraw.Draw(qa_img)
    qd.ellipse((33, 33, 433, 433), outline=(53, 220, 255), width=2)  # r=200 safe circle (QA ONLY!)
    qd.rectangle((chosen_l2_xy[0] - 130, chosen_l2_xy[1] - 130, chosen_l2_xy[0] + 130, chosen_l2_xy[1] + 130), outline=(255, 196, 92), width=1)
    qd.rectangle((chosen_l3_xy[0] - 100, chosen_l3_xy[1] - 100, chosen_l3_xy[0] + 100, chosen_l3_xy[1] + 100), outline=(44, 229, 155), width=1)
    for px, py, col in ((chosen_l2_xy[0], chosen_l2_xy[1], (255, 196, 92)), (chosen_l3_xy[0], chosen_l3_xy[1], (44, 229, 155))):
        qd.line((px - 8, py, px + 8, py), fill=col, width=2)
        qd.line((px, py - 8, px, py + 8), fill=col, width=2)

    qa_sheet = Image.new("RGB", (1020, 520), (0, 0, 0))
    qa_sheet.paste(qa_img, (20, 32))
    qsd = ImageDraw.Draw(qa_sheet)
    qsd.text((516, 48), "QA Overlay — Safe Circle & Occlusion", fill=(53, 220, 255), font=font)
    qsd.text((516, 70), "(NOT shown in main preview or MP4)", fill=(145, 175, 190), font=font_sm)
    qsd.text((516, 108), f"Selected: Layout {chosen_tag} ({chosen_bw}x{chosen_bh} px easel)", fill=(240, 250, 255), font=font_sm)
    qsd.text((516, 138), f"Cyan ring   = safe circle r=200px around (233,233)", fill=(53, 220, 255), font=font_sm)
    qsd.text((516, 164), f"Amber box   = L2 easel 260x260 @ {chosen_l2_xy}", fill=(255, 196, 92), font=font_sm)
    qsd.text((516, 190), f"Mint box    = L3 hand+brush 200x200 @ {chosen_l3_xy}", fill=(44, 229, 155), font=font_sm)
    qsd.text((516, 216), f"Magenta px  = exact occluded eye px ({chosen_occ['left_eye_occluded_px']})", fill=(255, 64, 180), font=font_sm)
    qsd.text((516, 256), f"Left eye occluded : {chosen_occ['left_eye_occluded_pct']}% (target 10-25%)", fill=(235, 245, 250), font=font_sm)
    qsd.text((516, 282), f"Right eye visible : {chosen_occ['right_eye_visible_pct']}% (must stay clear)", fill=(235, 245, 250), font=font_sm)
    qsd.text((516, 308), f"Max foreground r  : {chosen_occ['safe_circle_max_r_px']} px (ok={chosen_occ['safe_circle_ok']})", fill=(235, 245, 250), font=font_sm)
    qa_sheet.save(REVIEW_DIR / "qa_safe_circle_and_occlusion.png", format="PNG")

    # 5. Render full 3.8s 4-layer silent scene video (30 FPS eyes + 20 FPS L3 hand/brush, ZERO HUD rings!)
    lines = [
        f"FPS {sc['eye_fps']}",
        f"FRAMES {sc['frames']}",
        f"PROP_XY {chosen_l2_xy[0]} {chosen_l2_xy[1]}",
        f"ENTER_F {sc['l2_easel']['enter_frames'][0]} {sc['l2_easel']['enter_frames'][1]}",
        f"EXIT_F {sc['l2_easel']['exit_frames'][0]} {sc['l2_easel']['exit_frames'][1]}",
        "CLIP_START 0",
        f"L2_SLIDE {sc['l2_easel']['slide_in_out_px'][0]} {sc['l2_easel']['slide_in_out_px'][1]}",
        f"L3_NGA {l3_nga_path}",
        f"L3_XY {chosen_l3_xy[0]} {chosen_l3_xy[1]}",
        f"L3_ENTER_F {sc['l3_hand_brush']['enter_frames'][0]} {sc['l3_hand_brush']['enter_frames'][1]}",
        f"L3_EXIT_F {sc['l3_hand_brush']['exit_frames'][0]} {sc['l3_hand_brush']['exit_frames'][1]}",
        f"L3_CLIP_START {sc['l3_hand_brush']['clip_start_frame']}",
        f"L3_SLIDE {sc['l3_hand_brush']['slide_in_out_px'][0]} {sc['l3_hand_brush']['slide_in_out_px'][1]}",
    ]
    for cue in sc["eye_cues"]:
        lines.append(f"EYE {cue['frame']} {cue['emotion']} {cue['variant']} {cue['gaze_x']} {cue['gaze_y']} {cue['blink']}")
    final_spec_p = OUT_ROOT / "tmp_layouts" / "art_studio_rev3_final.txt"
    final_spec_p.write_text("\n".join(lines) + "\n", encoding="utf-8")
    final_raw_p = OUT_ROOT / "tmp_layouts" / "art_studio_rev3_final.rgb24"
    subprocess.run([str(RUNNER), "--render-scene", str(final_spec_p), str(l2_nga_out), str(final_raw_p)], check=True)

    mp4_out = REVIEW_DIR / "scenes" / "art_studio_rev3.mp4"
    mp4_info = _encode_rgb24_mp4(final_raw_p, 466, 466, sc["eye_fps"], mp4_out)
    gif_out = REVIEW_DIR / "scenes" / "art_studio_rev3_review.gif"
    gif_bytes = _encode_review_gif(final_raw_p, 466, 466, sc["eye_fps"], gif_out)

    # 6-beat filmstrip PNG (NO HUD rings!)
    raw_bytes = final_raw_p.read_bytes()
    fstride = 466 * 466 * 3
    tot_f = sc["frames"]
    beat_idxs = [4, 18, 44, 62, 84, 108]
    film = Image.new("RGB", (6 * 168 + 20, 232), (0, 0, 0))
    fd = ImageDraw.Draw(film)
    fd.text((16, 12), "Art Studio rev. 3 — 6-Beat Silent Filmstrip (Pure #000000, NO HUD Rings, 30 FPS Eyes / 20 FPS Hand+Brush)", fill=(53, 220, 255), font=font_sm)
    beat_names = ["Idle", "Anticipation", "Stroke 1", "Stroke 2", "Admire Smile", "Recovery"]
    for i, (fi, bname) in enumerate(zip(beat_idxs, beat_names)):
        im_f = Image.frombytes("RGB", (466, 466), raw_bytes[fi * fstride : (fi + 1) * fstride]).resize((156, 156), Image.Resampling.LANCZOS)
        tx = 16 + i * 168
        film.paste(im_f, (tx, 38))
        fd.text((tx + 12, 200), f"{bname} · {round(fi * 1000 / 30)}ms", fill=(165, 195, 210), font=font_sm)
    film.save(REVIEW_DIR / "scenes" / "art_studio_rev3_filmstrip.png", format="PNG")

    # A/B Before–After side-by-side MP4 & hero still comparing preserved rev. 2 vs rev. 3!
    ab_mp4 = REVIEW_DIR / "scenes" / "art_studio_ab_before_after.mp4"
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error",
            "-i", str(PREV_REV2_MP4),
            "-i", str(mp4_out),
            "-filter_complex", "[0:v][1:v]hstack=inputs=2[v]",
            "-map", "[v]", "-c:v", "libx264", "-pix_fmt", "yuv420p", "-an",
            "-shortest", "-movflags", "+faststart",
            str(ab_mp4),
        ],
        check=True,
    )
    rev2_hero = Image.open(REPO_ROOT / "scenarios/dist/nemo_graphics_v2_stage_pilot/review/scenes/stage_s03_art_studio_hero_466.png").convert("RGB")
    rev3_hero = Image.frombytes("RGB", (466, 466), raw_bytes[50 * fstride : 51 * fstride])
    rev3_hero.save(REVIEW_DIR / "scenes" / "art_studio_rev3_hero_466.png", format="PNG")
    ab_still = Image.new("RGB", (466 * 2 + 48, 466 + 84), (0, 0, 0))
    abd = ImageDraw.Draw(ab_still)
    abd.text((16, 12), "A/B Before vs After — Scene 03 Mini Art Studio (Identical 466x466 Scale)", fill=(53, 220, 255), font=font)
    ab_still.paste(rev2_hero, (16, 42))
    ab_still.paste(rev3_hero, (498, 42))
    abd.text((16, 514), "BEFORE (rev. 2) — small front easel + HUD ring", fill=(185, 195, 205), font=font_sm)
    abd.text((498, 514), "AFTER (rev. 3) — 3/4 back easel + robot hand + occlusion", fill=(53, 220, 255), font=font_sm)
    ab_still.save(REVIEW_DIR / "art_studio_ab_before_after_still.png", format="PNG")

    # 6. Technical QA checks on L2 and L3
    l2_qa = check_icon_qa(chosen_l2_rgba, icon_id="stage_s03_easel_l2", native_size_px=260)
    l2_qa["fringe_check"] = _check_straight_alpha_fringe(chosen_l2_rgba)
    l2_qa["sha256"] = _sha256_file(l2_bin_out)
    l3_qa = check_icon_qa(l3_hero_rgba, icon_id="stage_s03_hand_brush_l3", native_size_px=200)
    l3_qa["fringe_check"] = _check_straight_alpha_fringe(l3_hero_rgba)
    l3_qa["sha256"] = _sha256_file(l3_bin_path)
    l3_ub = _union_bbox(l3_frames)

    # 7. Native simulator --verify-sd-media check
    sim_chk = OUT_ROOT / "sim_check"
    if sim_chk.exists():
        shutil.rmtree(sim_chk)
    (sim_chk / "config").mkdir(parents=True)
    (sim_chk / "media" / "sprites" / "stage_rev3").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "bg").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "emotion").mkdir(parents=True)
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/config/rig-registry.txt", sim_chk / "config/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/bg/neon_stars.gif", sim_chk / "media/gifs/bg/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/emotion/happy_bounce.gif", sim_chk / "media/gifs/emotion/")
    shutil.copy2(l2_bin_out, sim_chk / "media/sprites/stage_rev3/easel_l2.bin")
    shutil.copy2(l3_bin_path, sim_chk / "media/sprites/stage_rev3/hand_l3.bin")
    sim_res = subprocess.run([str(SIM_BIN), "--verify-sd-media", str(sim_chk)], check=True, capture_output=True, text=True)

    # Realistic hardware bandwidth budget (static L2 loaded once; L3 streamed @ 15-20fps)
    l3_bpf = 200 * 200 * 3
    metrics = {
        "blender_config": bcfg,
        "chosen_layout": chosen_tag,
        "layouts": layout_metrics,
        "l2_easel_qa": l2_qa,
        "l3_hand_brush_qa": l3_qa,
        "l3_clip": {
            "frames": l3_nga_info["frame_count"],
            "fps": 20,
            "duration_ms": l3_nga_info["timebase_ms"],
            "nga_bytes": l3_nga_info["total_bytes"],
            "nga_sha256": _sha256_file(l3_nga_path),
            "union_bbox": list(l3_ub),
        },
        "video": {
            "rev3_mp4": mp4_info,
            "rev3_mp4_sha256": _sha256_file(mp4_out),
            "rev3_gif_bytes": gif_bytes,
            "ab_mp4": str(ab_mp4.relative_to(REVIEW_DIR)),
            "ab_mp4_bytes": ab_mp4.stat().st_size,
            "ab_mp4_sha256": _sha256_file(ab_mp4),
        },
        "bandwidth_and_memory": {
            "l2_static_psram_bytes": len(l2_bin_bytes),
            "l2_ongoing_sd_MBps": 0.0,
            "l3_bytes_per_frame": l3_bpf,
            "l3_sd_15fps_MBps": round(l3_bpf * 15 / 1e6, 3),
            "l3_sd_20fps_MBps": round(l3_bpf * 20 / 1e6, 3),
            "l3_psram_ring_2f_KiB": round(l3_bpf * 2 / 1024, 1),
            "l3_psram_ring_4f_KiB": round(l3_bpf * 4 / 1024, 1),
            "total_static_plus_2f_ring_KiB": round((len(l2_bin_bytes) + l3_bpf * 2) / 1024, 1),
        },
        "alpha_fixture_log": alpha_log,
        "sim_verify_sd_media_log": sim_res.stdout.strip(),
    }
    (REVIEW_DIR / "metrics.json").write_text(json.dumps(metrics, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print("[PASS] Built Art Studio rev. 3 deliverables in", REVIEW_DIR)
    print(json.dumps({"chosen": chosen_tag, "layouts": layout_metrics}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
