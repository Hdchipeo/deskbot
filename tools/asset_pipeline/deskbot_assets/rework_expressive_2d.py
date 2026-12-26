"""Builds all Nemo Expressive 2D (EMO-inspired) P1/P2 rework deliverables.

Preserves the Soft Neon 2.5D pilot intact and runs real native LVGL 9.5 checks
(4x2 RGB565A8 alpha fixture, stride guard, DeskbotEyes 466x466 scene renderer,
and deskbot_sim --verify-sd-media) without modifying firmware, sim, or LVGL.
"""

from __future__ import annotations

import hashlib
import json
import shutil
import struct
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from .clip_packer import pack_nga1, verify_nga1
from .motion_compiler import evaluate_motion_clip
from .qa_graphics import _render_legacy_reference, check_icon_qa, render_silent_preview_mp4
from .sprite_pipeline import decode_lvgl9_bin_header, encode_lvgl9_bin
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
E2D_ROOT = REPO_ROOT / "assets" / "graphics" / "v2" / "expressive_2d"
V25D_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
OUT_ROOT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rework"
REVIEW_DIR = OUT_ROOT / "review"
RUNNER = OUT_ROOT / "bin" / "host_lvgl_rework_runner"
SIM_BIN = REPO_ROOT / "sim" / "macos_deskbot_sim" / "build" / "deskbot_sim"

HERO_SPECS: list[dict[str, Any]] = [
    {"id": "p001", "slug": "coffee_mug", "native": 128, "pivot": [0.5, 0.78], "clip": "p001_coffee_e2d", "scene": "scene_p001_coffee"},
    {"id": "p011", "slug": "laptop", "native": 160, "pivot": [0.5, 0.74], "clip": "p011_laptop_e2d", "scene": "scene_p011_laptop"},
    {"id": "p021", "slug": "sun", "native": 128, "pivot": [0.5, 0.50], "clip": "p021_sun_e2d", "scene": "scene_p021_sun"},
    {"id": "p061", "slug": "heart", "native": 128, "pivot": [0.5, 0.56], "clip": "p061_heart_e2d", "scene": "scene_p061_heart"},
    {"id": "p092", "slug": "cat", "native": 128, "pivot": [0.5, 0.74], "clip": "p092_cat_e2d", "scene": "scene_p092_cat"},
]
SIZES: tuple[int, ...] = (64, 96, 128, 160)


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _load_font(size: int = 13) -> ImageFont.ImageFont | ImageFont.FreeTypeFont:
    for p in ("/System/Library/Fonts/SFNSMono.ttf", "/System/Library/Fonts/Menlo.ttc", "/System/Library/Fonts/Helvetica.ttc"):
        if Path(p).is_file():
            try:
                return ImageFont.truetype(p, size)
            except Exception:
                pass
    return ImageFont.load_default()


def _silhouette_stats(rgba: Image.Image, threshold: int = 16) -> dict[str, Any]:
    arr = np.asarray(rgba, dtype=np.uint8)
    mask = arr[..., 3] >= threshold
    ys, xs = np.nonzero(mask)
    total_px = int(rgba.width * rgba.height)
    occ_px = int(mask.sum())
    if len(xs) == 0:
        return {"bbox_w": 0, "bbox_h": 0, "occupancy_pct": 0.0, "opaque_px": 0}
    bw = int(xs.max() - xs.min() + 1)
    bh = int(ys.max() - ys.min() + 1)
    return {
        "bbox_w": bw,
        "bbox_h": bh,
        "occupancy_pct": round(100.0 * occ_px / total_px, 1),
        "opaque_px": occ_px,
    }


def _paste_on_black(canvas: Image.Image, icon: Image.Image, x: int, y: int) -> None:
    patch = Image.new("RGBA", icon.size, (0, 0, 0, 255))
    patch.alpha_composite(icon)
    canvas.paste(patch.convert("RGB"), (x, y))


def _ensure_runner() -> None:
    RUNNER.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        "c++", "-std=c++17", "-O2", "-Wall", "-Wextra",
        "-DLV_CONF_INCLUDE_SIMPLE", "-DLV_LVGL_H_INCLUDE_SIMPLE",
        f"-I{REPO_ROOT / 'sim/macos_deskbot_sim'}",
        f"-I{REPO_ROOT / 'sim/macos_deskbot_sim/third_party/lvgl'}",
        f"-I{REPO_ROOT / 'sim/macos_deskbot_sim/third_party/lvgl/src'}",
        f"-I{REPO_ROOT / 'components/deskbot_eyes/include'}",
        str(REPO_ROOT / "tools/asset_pipeline/host_lvgl_rework_runner.cpp"),
        str(REPO_ROOT / "sim/macos_deskbot_sim/build/deskbot_eyes/libdeskbot_eyes.a"),
        str(REPO_ROOT / "sim/macos_deskbot_sim/build/lvgl/lib/liblvgl.a"),
        "-o", str(RUNNER),
    ]
    subprocess.run(cmd, check=True)


def _run_alpha_fixture() -> str:
    fx_dir = OUT_ROOT / "fixtures"
    fx_dir.mkdir(parents=True, exist_ok=True)
    pixels = [
        (53, 220, 255, 0),    (255, 183, 43, 64),   (255, 92, 141, 128),  (44, 229, 155, 192),
        (53, 220, 255, 255),  (255, 183, 43, 192),  (255, 92, 141, 128),  (240, 248, 255, 64),
    ]
    im = Image.new("RGBA", (4, 2))
    im.putdata(pixels)
    good = encode_lvgl9_bin(im, with_alpha=True)
    hdr = decode_lvgl9_bin_header(good)
    bad = bytearray(good)
    struct.pack_into("<H", bad, 8, hdr["stride"] + 2)
    py_rejected = False
    py_msg = ""
    try:
        decode_lvgl9_bin_header(bytes(bad))
    except ValueError as exc:
        py_rejected = True
        py_msg = str(exc)
    if not py_rejected:
        raise RuntimeError("Strict Python stride validator failed to reject invalid stride!")

    good_p = fx_dir / "alpha_4x2.bin"
    bad_p = fx_dir / "alpha_4x2_bad_stride.bin"
    good_p.write_bytes(good)
    bad_p.write_bytes(bytes(bad))

    res = subprocess.run(
        [str(RUNNER), "--verify-alpha-fixture", str(good_p), str(bad_p)],
        check=True, capture_output=True, text=True,
    )
    return f"[PASS] Python strict stride reject: {py_msg}\n{res.stdout.strip()}"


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


def _render_abc_sheet(q_e2d_160: dict[str, Image.Image], out_path: Path) -> dict[str, Any]:
    font = _load_font(15)
    font_sm = _load_font(12)
    sz = 160
    card_w = 228
    row_h = 248
    gap = 16
    header_h = 68
    total_w = 28 + len(HERO_SPECS) * (card_w + gap)
    total_h = header_h + 3 * row_h + 24

    sheet = Image.new("RGB", (total_w, total_h), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    dr.text(
        (20, 16),
        "A/B/C Comparison — A: Legacy  |  B: Soft Neon 2.5D  |  C: Expressive 2D (Soft Toon, EMO-inspired)",
        fill=(53, 220, 255), font=font,
    )
    dr.text(
        (20, 40),
        "Identical 160x160 canvas, pure #000000 AMOLED, RGB565A8 quantized. Numbers show actual silhouette bbox & occupancy.",
        fill=(145, 175, 190), font=font_sm,
    )

    sil_report: dict[str, Any] = {}
    row_defs = [
        ("A · Legacy", (150, 160, 170), (52, 62, 72)),
        ("B · Soft Neon 2.5D", (255, 196, 92), (108, 86, 46)),
        ("C · Expressive 2D", (53, 220, 255), (53, 220, 255)),
    ]

    for col_idx, spec in enumerate(HERO_SPECS):
        iid = spec["id"]
        x0 = 20 + col_idx * (card_w + gap)
        leg_q, leg_lbl = _render_legacy_reference(iid, sz)
        v25_svg = (V25D_ROOT / "icons" / f"{iid}.svg").read_text(encoding="utf-8")
        v25_q, _ = roundtrip_rgb565a8_image(rasterize_svg(v25_svg, sz, supersample=2, source_name=f"{iid}_25d.svg"))
        e2d_q = q_e2d_160[iid]

        sil_a = _silhouette_stats(leg_q)
        sil_b = _silhouette_stats(v25_q)
        sil_c = _silhouette_stats(e2d_q)
        sil_report[iid] = {"legacy": sil_a, "soft_neon_25d": sil_b, "expressive_2d": sil_c}

        cols = [
            (leg_q, leg_lbl, sil_a),
            (v25_q, f"2.5D/{iid}.svg", sil_b),
            (e2d_q, f"E2D/{iid}.svg", sil_c),
        ]
        for r_idx, ((label, txt_col, box_col), (img_q, sub_lbl, sil)) in enumerate(zip(row_defs, cols)):
            y0 = header_h + r_idx * row_h
            dr.rounded_rectangle((x0, y0, x0 + card_w, y0 + row_h - 12), radius=14, outline=box_col, width=2 if r_idx == 2 else 1)
            dr.text((x0 + 12, y0 + 10), f"{label}", fill=txt_col, font=font_sm)
            _paste_on_black(sheet, img_q, x0 + (card_w - sz) // 2, y0 + 34)
            dr.text((x0 + 12, y0 + row_h - 46), f"{iid} · {sub_lbl}", fill=(165, 185, 198), font=font_sm)
            dr.text(
                (x0 + 12, y0 + row_h - 29),
                f"bbox {sil['bbox_w']}x{sil['bbox_h']}px · {sil['occupancy_pct']}% fill",
                fill=(120, 155, 172), font=font_sm,
            )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_path, format="PNG")
    return sil_report


def _render_contact_sheet(all_q: dict[str, dict[int, Image.Image]], all_b: dict[str, dict[int, int]], out_path: Path) -> None:
    font = _load_font(14)
    font_sm = _load_font(12)
    row_h = 200
    label_w = 198
    col_widths = [max(s + 36, 136) for s in SIZES]
    amoled_col_w = 240
    header_h = 56
    total_w = label_w + sum(col_widths) + amoled_col_w + 26
    total_h = header_h + len(HERO_SPECS) * row_h + 24

    sheet = Image.new("RGB", (total_w, total_h), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    dr.text((18, 16), "Nemo Expressive 2D (Soft Toon) — 64/96/128/160px RGB565A8 + Round AMOLED (r=200)", fill=(53, 220, 255), font=font)
    cx = label_w
    for s, cw in zip(SIZES, col_widths):
        dr.text((cx + cw // 2 - 18, 36), f"{s}px", fill=(160, 190, 205), font=font_sm)
        cx += cw
    dr.text((cx + 38, 36), "Round AMOLED (r=200)", fill=(160, 190, 205), font=font_sm)

    for r_idx, spec in enumerate(HERO_SPECS):
        iid = spec["id"]
        y0 = header_h + r_idx * row_h
        dr.line((12, y0, total_w - 12, y0), fill=(24, 38, 48), width=1)
        dr.text((18, y0 + 66), f"{iid} · {spec['slug']}", fill=(240, 250, 255), font=font)
        dr.text((18, y0 + 88), f"native {spec['native']}px · Soft Toon", fill=(130, 175, 195), font=font_sm)
        dr.text((18, y0 + 108), "status: review_required", fill=(255, 196, 92), font=font_sm)

        x_cur = label_w
        for s, cw in zip(SIZES, col_widths):
            px = x_cur + (cw - s) // 2
            py = y0 + (row_h - s) // 2
            _paste_on_black(sheet, all_q[iid][s], px, py)
            dr.rectangle((px - 1, py - 1, px + s, py + s), outline=(28, 44, 56), width=1)
            dr.text((px + s // 2 - 22, py + s + 6), f"{all_b[iid][s] // 1024} KiB", fill=(110, 145, 160), font=font_sm)
            x_cur += cw

        disp = Image.new("RGB", (466, 466), (0, 0, 0))
        dd = ImageDraw.Draw(disp)
        dd.ellipse((0, 0, 465, 465), outline=(45, 75, 92), width=3)
        dd.ellipse((33, 33, 433, 433), outline=(53, 220, 255), width=2)
        nat = spec["native"]
        _paste_on_black(disp, all_q[iid][nat], 233 - nat // 2, 233 - nat // 2)
        sheet.paste(disp.resize((180, 180), Image.Resampling.LANCZOS), (x_cur + (amoled_col_w - 180) // 2, y0 + (row_h - 180) // 2))

    sheet.save(out_path, format="PNG")


def _render_variant_ab_clean() -> None:
    font = _load_font(14)
    font_sm = _load_font(12)
    tmp = OUT_ROOT / "tmp_ab"
    tmp.mkdir(parents=True, exist_ok=True)
    variants = [
        ("A · Flat Expressive", E2D_ROOT / "icons" / "p001_flat.svg", "p001_flat"),
        ("B · Soft Toon (SELECTED)", E2D_ROOT / "icons" / "p001_soft_toon.svg", "p001_soft"),
    ]
    W, H = 1120, 560
    sheet = Image.new("RGB", (W, H), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    dr.text((22, 16), "p001 Coffee — Expressive 2D Variant Experiment (RGB565A8 quantized, AMOLED #000000)", fill=(53, 220, 255), font=font)
    for row, (title, svg_p, tag) in enumerate(variants):
        y0 = 56 + row * 244
        dr.line((16, y0, W - 16, y0), fill=(26, 42, 54), width=1)
        dr.text((22, y0 + 96), title, fill=(53, 220, 255) if row == 1 else (235, 245, 250), font=font)
        dr.text((22, y0 + 118), "no glow · no gradients", fill=(135, 170, 185), font=font_sm)
        svg_txt = svg_p.read_text(encoding="utf-8")
        x = 292
        for s in SIZES:
            q, _ = roundtrip_rgb565a8_image(rasterize_svg(svg_txt, s, supersample=2, source_name=svg_p.name))
            py = y0 + (236 - s) // 2
            _paste_on_black(sheet, q, x, py)
            dr.rectangle((x - 1, py - 1, x + s, py + s), outline=(30, 46, 58), width=1)
            dr.text((x + s // 2 - 16, py + s + 6), f"{s}px", fill=(140, 175, 190), font=font_sm)
            x += s + 28
        raw_p = tmp / f"{tag}.rgb24"
        if not raw_p.is_file():
            img = rasterize_svg(svg_txt, 128, supersample=2, source_name=svg_p.name)
            nga_p = tmp / f"{tag}.nga"
            nga_p.write_bytes(pack_nga1([img], [0], [100], pivot_norm=[0.5, 0.78]))
            sp = tmp / f"{tag}.txt"
            sp.write_text("FPS 20\nFRAMES 1\nPROP_XY 233 360\nENTER_F 0 0\nEXIT_F 10 10\nCLIP_START 0\nEYE 0 0 0 0.0 0.48 0\n")
            subprocess.run([str(RUNNER), "--render-scene", str(sp), str(nga_p), str(raw_p)], check=True)
        face = Image.frombytes("RGB", (466, 466), raw_p.read_bytes()).resize((206, 206), Image.Resampling.LANCZOS)
        sheet.paste(face, (888, y0 + 16))
        dr.text((918, y0 + 224), "466x466 Nemo Eyes", fill=(53, 220, 255), font=font_sm)
    sheet.save(REVIEW_DIR / "p001_variant_ab.png", format="PNG")


def main() -> int:
    for sub in ("svg", "png", "bin", "nga", "previews", "scenes"):
        (REVIEW_DIR / sub).mkdir(parents=True, exist_ok=True)
    shutil.copy2(E2D_ROOT / "design_tokens.json", REVIEW_DIR / "design_tokens.json")

    _ensure_runner()
    alpha_log = _run_alpha_fixture()
    _render_variant_ab_clean()

    all_q: dict[str, dict[int, Image.Image]] = {}
    all_b: dict[str, dict[int, int]] = {}
    icon_metrics: list[dict[str, Any]] = []
    clip_metrics: list[dict[str, Any]] = []
    scene_metrics: list[dict[str, Any]] = []
    storyboard_rows: list[tuple[str, list[tuple[str, Image.Image]]]] = []

    raw_tmp = OUT_ROOT / "raw_scenes"
    raw_tmp.mkdir(parents=True, exist_ok=True)

    for spec in HERO_SPECS:
        iid = spec["id"]
        svg_src = E2D_ROOT / "icons" / f"{iid}.svg"
        shutil.copy2(svg_src, REVIEW_DIR / "svg" / f"{iid}.svg")
        svg_txt = svg_src.read_text(encoding="utf-8")

        all_q[iid] = {}
        all_b[iid] = {}
        native_qa: dict[str, Any] | None = None
        for s in SIZES:
            img = rasterize_svg(svg_txt, s, supersample=2, source_name=svg_src.name)
            img.save(REVIEW_DIR / "png" / f"{iid}_{s}.png", format="PNG")
            q_im, bin_bytes = roundtrip_rgb565a8_image(img)
            all_q[iid][s] = q_im
            all_b[iid][s] = len(bin_bytes)
            if s == spec["native"]:
                bin_out = REVIEW_DIR / "bin" / f"{iid}.bin"
                bin_out.write_bytes(bin_bytes)
                qa = check_icon_qa(img, icon_id=iid, native_size_px=s)
                if not qa["ok"]:
                    raise RuntimeError(f"QA failed for {iid}: {qa['issues']}")
                qa["sha256"] = _sha256_file(bin_out)
                qa["svg_sha256"] = _sha256_file(svg_src)
                qa["slug"] = spec["slug"]
                native_qa = qa
        assert native_qa is not None
        native_qa["silhouette_160"] = _silhouette_stats(all_q[iid][160])
        icon_metrics.append(native_qa)

        # Render motion clip -> NGA1 + silent preview MP4
        clip_json = E2D_ROOT / "motion" / "clips" / f"{spec['clip']}.json"
        clip_spec = json.loads(clip_json.read_text(encoding="utf-8"))
        frames, ts_ms, dur_ms, meta = evaluate_motion_clip(clip_spec, svg_src, supersample=2)
        nga_bytes = pack_nga1(frames, ts_ms, dur_ms, pivot_norm=clip_spec["pivot_normalized"])
        nga_info = verify_nga1(nga_bytes)
        nga_out = REVIEW_DIR / "nga" / f"{spec['clip']}.nga"
        nga_out.write_bytes(nga_bytes)

        q_frames = [roundtrip_rgb565a8_image(fr)[0] for fr in frames]
        prev_out = REVIEW_DIR / "previews" / f"{spec['clip']}_preview.mp4"
        prev_info = render_silent_preview_mp4(q_frames, meta["fps"], prev_out, canvas_px=256)
        clip_metrics.append({
            "id": spec["clip"],
            "icon_id": iid,
            "fps": meta["fps"],
            "duration_ms": meta["duration_ms"],
            "frame_count": meta["frame_count"],
            "union_bbox": meta["union_bbox"],
            "nga_bytes": nga_info["total_bytes"],
            "nga_sha256": _sha256_file(nga_out),
            "preview_mp4": str(prev_out.relative_to(REVIEW_DIR)),
            "preview_bytes": prev_info["bytes"],
            "ffprobe": prev_info["ffprobe"],
        })

        # Render complete 466x466 native LVGL Eye+Prop scene MP4
        scene_json = E2D_ROOT / "motion" / "scenes" / f"{spec['scene']}.json"
        sc = json.loads(scene_json.read_text(encoding="utf-8"))
        spec_lines = [
            f"FPS {sc['fps']}",
            f"FRAMES {sc['frames']}",
            f"PROP_XY {sc['prop_xy'][0]} {sc['prop_xy'][1]}",
            f"ENTER_F {sc['enter_frames'][0]} {sc['enter_frames'][1]}",
            f"EXIT_F {sc['exit_frames'][0]} {sc['exit_frames'][1]}",
            f"CLIP_START {sc['clip_start_frame']}",
        ]
        for c in sc["eye_cues"]:
            spec_lines.append(f"EYE {c['frame']} {c['emotion']} {c['variant']} {c['gaze_x']} {c['gaze_y']} {c['blink']}")
        spec_txt_p = raw_tmp / f"{sc['id']}.txt"
        spec_txt_p.write_text("\n".join(spec_lines) + "\n", encoding="utf-8")
        raw_p = raw_tmp / f"{sc['id']}.rgb24"
        subprocess.run([str(RUNNER), "--render-scene", str(spec_txt_p), str(nga_out), str(raw_p)], check=True)
        scene_mp4 = REVIEW_DIR / "scenes" / f"{sc['id']}.mp4"
        sc_info = _encode_rgb24_to_mp4(raw_p, 466, 466, sc["fps"], scene_mp4)
        sc_info["id"] = sc["id"]
        sc_info["title"] = sc["title"]
        sc_info["sha256"] = _sha256_file(scene_mp4)
        scene_metrics.append(sc_info)

        # Sample 5 keyframe beats for storyboard strip PNG
        raw_bytes = raw_p.read_bytes()
        frame_stride = 466 * 466 * 3
        total_f = sc["frames"]
        sample_idxs = [0, total_f // 5, (total_f * 2) // 5, (total_f * 3) // 5, total_f - 1]
        thumbs: list[tuple[str, Image.Image]] = []
        for idx in sample_idxs:
            f_rgb = raw_bytes[idx * frame_stride : (idx + 1) * frame_stride]
            im_f = Image.frombytes("RGB", (466, 466), f_rgb).resize((164, 164), Image.Resampling.LANCZOS)
            t_ms = round(idx * 1000 / sc["fps"])
            thumbs.append((f"{t_ms}ms", im_f))
        storyboard_rows.append((f"{sc['id']} · {spec['slug']}", thumbs))

    # Build A/B/C comparison sheet & multi-size contact sheet
    sil_report = _render_abc_sheet({k: v[160] for k, v in all_q.items()}, REVIEW_DIR / "abc_legacy_vs_25d_vs_expressive2d.png")
    _render_contact_sheet(all_q, all_b, REVIEW_DIR / "contact_sheet_expressive_2d.png")

    # Build 466x466 scenes storyboard strip PNG
    font = _load_font(13)
    font_sm = _load_font(11)
    sb_w, sb_h = 268 + 5 * 176 + 18, 52 + len(storyboard_rows) * 194 + 16
    sb = Image.new("RGB", (sb_w, sb_h), (0, 0, 0))
    sbd = ImageDraw.Draw(sb)
    sbd.text((18, 16), "Native LVGL 9.5 + DeskbotEyes — 5 Complete 466x466 Scene Storyboards (Silent, 20 FPS)", fill=(53, 220, 255), font=font)
    for r_i, (label, thumbs) in enumerate(storyboard_rows):
        y0 = 50 + r_i * 194
        sbd.line((12, y0, sb_w - 12, y0), fill=(26, 42, 54), width=1)
        sbd.text((18, y0 + 80), label, fill=(235, 248, 255), font=font)
        for c_i, (ts_lbl, im_t) in enumerate(thumbs):
            tx = 268 + c_i * 176
            sb.paste(im_t, (tx, y0 + 8))
            sbd.text((tx + 58, y0 + 174), ts_lbl, fill=(145, 180, 196), font=font_sm)
    sb.save(REVIEW_DIR / "scenes_storyboard_strip.png", format="PNG")

    # Stage & run real native simulator --verify-sd-media
    sim_chk = OUT_ROOT / "sim_check"
    if sim_chk.exists():
        shutil.rmtree(sim_chk)
    (sim_chk / "config").mkdir(parents=True)
    (sim_chk / "media" / "sprites" / "nemo_e2d").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "bg").mkdir(parents=True)
    (sim_chk / "media" / "gifs" / "emotion").mkdir(parents=True)
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/config/rig-registry.txt", sim_chk / "config/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/bg/neon_stars.gif", sim_chk / "media/gifs/bg/")
    shutil.copy2("/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5/media/gifs/emotion/happy_bounce.gif", sim_chk / "media/gifs/emotion/")
    for spec in HERO_SPECS:
        shutil.copy2(REVIEW_DIR / "bin" / f"{spec['id']}.bin", sim_chk / "media/sprites/nemo_e2d" / f"{spec['id']}.bin")
    sim_res = subprocess.run([str(SIM_BIN), "--verify-sd-media", str(sim_chk)], check=True, capture_output=True, text=True)

    # Bandwidth & PSRAM prefetch theoretical model
    bandwidth = {
        "128px_rgb565a8_bytes_per_frame": 128 * 128 * 3,
        "128px_15fps_MBps": round(128 * 128 * 3 * 15 / 1e6, 3),
        "128px_20fps_MBps": round(128 * 128 * 3 * 20 / 1e6, 3),
        "128px_psram_ring_2_frames_KiB": round(128 * 128 * 3 * 2 / 1024, 1),
        "128px_psram_ring_4_frames_KiB": round(128 * 128 * 3 * 4 / 1024, 1),
        "160px_rgb565a8_bytes_per_frame": 160 * 160 * 3,
        "160px_15fps_MBps": round(160 * 160 * 3 * 15 / 1e6, 3),
        "160px_20fps_MBps": round(160 * 160 * 3 * 20 / 1e6, 3),
        "160px_psram_ring_2_frames_KiB": round(160 * 160 * 3 * 2 / 1024, 1),
        "160px_psram_ring_4_frames_KiB": round(160 * 160 * 3 * 4 / 1024, 1),
    }

    metrics = {
        "icons": icon_metrics,
        "clips": clip_metrics,
        "scenes": scene_metrics,
        "silhouette_abc_160px": sil_report,
        "bandwidth_psram_model": bandwidth,
        "alpha_fixture_log": alpha_log,
        "sim_verify_sd_media_log": sim_res.stdout.strip(),
    }
    (REVIEW_DIR / "metrics.json").write_text(json.dumps(metrics, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print("[PASS] Built all Expressive 2D rework deliverables in", REVIEW_DIR)
    print(json.dumps({"icons": len(icon_metrics), "clips": len(clip_metrics), "scenes": len(scene_metrics)}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
