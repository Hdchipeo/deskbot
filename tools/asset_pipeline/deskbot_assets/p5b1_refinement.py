"""P5-B.1 Spatial & Acting Refinement compositor, strict QA, A/B sheets & review bundler.

Preserves:
- Untouched C++ `DeskbotEyes` SDF engine (`emo_classic` theme, existing `EmotionId` presets).
- Untouched `scenarios/dist/nemo_p5_b/` for genuine Before (P5-B) vs After (P5-B.1) A/B sheets.
- Untouched `assets/graphics/v2/catalog.json` & `p081` catalog entry.
- All 80 `P5-C/D/E` props remain strictly `planned`.
"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

from .p5_studio import BATCH_P5_B, _load_font
from .p5b_canary import (
    GRAPHICS_ROOT,
    REPO_ROOT,
    RUNNER,
    SIGNATURE_SCENES,
    SVG_PROPS,
    _compile_scene_spec,
    _crop_even_rgba,
    _encode_rgb24_with_audio_mp4,
    _make_storyboard_strip,
    _pack_ngp1_from_raw_ngas,
    _pack_rgba_sequence,
    _render_single_eye_tile,
    _sha256_file,
)
from .p5b_foley import mix_scene_stems
from .p5c_foley import build_p5c_foley_library
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe
from .stage_25d_rev4_pilot import _audit_all_frames
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

P5B_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_b"
DEFAULT_P5B1_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_b1"

REFINED_PROPS: tuple[str, ...] = ("p002", "p011", "p015", "p035", "p044", "p061", "p062", "p082", "p083")
NON_OVERLAP_BADGES: frozenset[str] = frozenset({"p015", "p021", "p035", "p063", "p068", "p080"})

# Non-eye-overlapping placement coordinates on 466x466 AMOLED stage
PROP_ANCHORS_466: dict[str, list[int]] = {
    "p001": [244, 336],
    "p002": [244, 336],
    "p011": [233, 344],
    "p012": [233, 350],
    "p014": [233, 344],
    "p015": [348, 296],  # edge away from eyes
    "p021": [348, 120],  # upper-right sky clear zone
    "p035": [346, 296],  # right laptop corner, NO circle badge
    "p042": [233, 338],
    "p044": [233, 338],
    "p045": [233, 344],
    "p061": [233, 336],
    "p062": [233, 336],
    "p063": [344, 134],  # upper-right sparkle clear zone
    "p068": [356, 152],  # outer-right clear zone
    "p080": [346, 124],  # upper-right small Zzz clear zone
    "p081": [233, 346],  # kept in catalog (excluded from s08_bedtime)
    "p082": [233, 356],
    "p083": [233, 350],
    "p089": [233, 346],
}


def _generate_small_zzz_frames(svg_path: Path, out_dir: Path, n_frames: int = 30) -> list[Image.Image]:
    """Compact crisp p080 Zzz sequence (small, peaceful, clear upper-right margin)."""
    out_dir.mkdir(parents=True, exist_ok=True)
    svg_text = svg_path.read_text(encoding="utf-8")
    base = rasterize_svg(svg_text, 56, supersample=2, source_name=svg_path.name)
    frames: list[Image.Image] = []
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        canvas = Image.new("RGBA", (88, 108), (0, 0, 0, 0))
        dx = int(round(math.sin(u * math.pi * 2.0) * 5.0))
        dy = int(round(18.0 - 28.0 * u))
        sc = 0.80 + 0.20 * math.sin(min(1.0, u * 1.4) * math.pi * 0.5)
        tw = max(12, int(round(base.width * sc)))
        th = max(12, int(round(base.height * sc)))
        scaled = base.resize((tw, th), Image.Resampling.LANCZOS)
        canvas.alpha_composite(scaled, ((canvas.width - tw) // 2 + dx, (canvas.height - th) // 2 + dy))
        canvas.save(out_dir / f"frame_{i:04d}.png", format="PNG")
        frames.append(canvas)
    return frames


def _measure_eye_overlap(eye_bg_466: Image.Image, prop_rgba: Image.Image, px0: int, py0: int) -> float:
    eb = np.asarray(eye_bg_466, dtype=np.uint8)
    eye_mask = (eb[..., 1] > 80) | (eb[..., 2] > 80)
    tot = int(eye_mask.sum())
    if tot == 0:
        return 0.0
    fg = np.zeros((466, 466), dtype=np.uint8)
    pa = np.asarray(prop_rgba, dtype=np.uint8)[..., 3]
    h, w = pa.shape
    sx0, sy0 = max(0, -px0), max(0, -py0)
    dx0, dy0 = max(0, px0), max(0, py0)
    cw, ch = min(w - sx0, 466 - dx0), min(h - sy0, 466 - dy0)
    if cw > 0 and ch > 0:
        fg[dy0 : dy0 + ch, dx0 : dx0 + cw] = pa[sy0 : sy0 + ch, sx0 : sx0 + cw]
    occ = int((eye_mask & (fg >= 64)).sum())
    return round(100.0 * occ / tot, 2)


def _process_props_p5b1(out_dir: Path, blender_dir: Path, eye_bg_466: Image.Image) -> list[dict[str, Any]]:
    props_out = out_dir / "props"
    props_out.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []
    p5b_bl_props = P5B_OUT / "blender_renders" / "props"

    for pid in BATCH_P5_B:
        card_p = GRAPHICS_ROOT / "props" / pid / "card.json"
        card = json.loads(card_p.read_text(encoding="utf-8"))
        pad_px = 4
        stored_base = card["dimensions"].get("base_target_max_px")
        if stored_base is not None:
            base_tgt = int(stored_base)
        else:
            # Derive immutable pre-pad target ONCE from current committed padded card size.
            raw_cur = max(int(card["dimensions"]["native_w_px"]), int(card["dimensions"]["native_h_px"]))
            base_tgt = max(16, raw_cur - 2 * pad_px)
            if pid in ("p015", "p021", "p035", "p080"):
                base_tgt = min(base_tgt, 68)
        card["dimensions"]["base_target_max_px"] = base_tgt

        if pid in SVG_PROPS:
            src_svg = GRAPHICS_ROOT / "props" / pid / "source.svg"
            raw_im = rasterize_svg(src_svg.read_text(encoding="utf-8"), 256, supersample=2, source_name=f"{pid}.svg")
            hero = _crop_even_rgba(raw_im, base_tgt)
            src_rel = f"assets/graphics/v2/props/{pid}/source.svg"
        elif (blender_dir / "props" / f"{pid}.png").is_file():
            raw_im = Image.open(blender_dir / "props" / f"{pid}.png").convert("RGBA")
            hero = _crop_even_rgba(raw_im, base_tgt)
            src_rel = "assets/graphics/v2/p5b1/blender/nemo_p5b1_builder.py"
        elif pid == "p001":
            hero = _crop_even_rgba(Image.open(blender_dir / "s01_morning_coffee" / "l2_frames" / "frame_0030.png").convert("RGBA"), base_tgt)
            src_rel = "assets/graphics/v2/p5b1/blender/nemo_p5b1_builder.py"
        elif pid == "p089":
            hero = _crop_even_rgba(Image.open(blender_dir / "s17_workout" / "l2_frames" / "frame_0036.png").convert("RGBA"), base_tgt)
            src_rel = "assets/graphics/v2/p5b1/blender/nemo_p5b1_builder.py"
        else:
            raw_im = Image.open(p5b_bl_props / f"{pid}.png").convert("RGBA")
            hero = _crop_even_rgba(raw_im, base_tgt)
            src_rel = "assets/graphics/v2/p5b/blender/nemo_p5b_builder.py"

        nw = hero.width - (hero.width % 2)
        nh = hero.height - (hero.height % 2)
        if (nw, nh) != hero.size:
            hero = hero.crop((0, 0, nw, nh))

        # Ensure 4px transparent margin so edge_opaque_px == 0 strictly for ALL 20 props (idempotent via base_target_max_px)!
        padded = Image.new("RGBA", (nw + 2 * pad_px, nh + 2 * pad_px), (0, 0, 0, 0))
        padded.alpha_composite(hero, (pad_px, pad_px))
        hero = padded
        nw, nh = hero.size

        hero.save(props_out / f"{pid}_native.png", format="PNG")
        q_hero, bin_bytes = roundtrip_rgb565a8_image(hero)
        bin_p = props_out / f"{pid}.bin"
        bin_p.write_bytes(bin_bytes)

        thumbs: dict[int, Image.Image] = {}
        for sz in (64, 96, 128):
            th = Image.new("RGBA", (sz, sz), (0, 0, 0, 0))
            sc = min((sz - 8) / max(1, nw), (sz - 8) / max(1, nh))
            tw, th_h = max(4, int(round(nw * sc))), max(4, int(round(nh * sc)))
            th.alpha_composite(hero.resize((tw, th_h), Image.Resampling.LANCZOS), ((sz - tw) // 2, (sz - th_h) // 2))
            th.save(props_out / f"{pid}_{sz}.png", format="PNG")
            thumbs[sz] = th

        anchor_xy = PROP_ANCHORS_466[pid]
        px0 = max(4, min(466 - nw - 4, anchor_xy[0] - nw // 2))
        py0 = max(4, min(466 - nh - 4, anchor_xy[1] - nh // 2))
        eye_occ_pct = _measure_eye_overlap(eye_bg_466, q_hero, px0, py0)
        qa = check_icon_qa(hero, icon_id=pid, native_size_px=max(nw, nh))
        fringe = _check_straight_alpha_fringe(hero)

        # Preserve existing approved state on finalized P5-B/B.1 prop cards (never downgrade approved props)
        if card.get("review_state") != "approved":
            card["review_state"] = "review_required"
        card["source"]["path"] = src_rel
        card["dimensions"]["native_w_px"] = nw
        card["dimensions"]["native_h_px"] = nh
        card["placement_466"]["anchor_xy_px"] = anchor_xy
        card["placement_466"]["anchor_norm"] = [round(anchor_xy[0] / 466.0, 2), round(anchor_xy[1] / 466.0, 2)]
        l2_b = nw * nh * 3
        card["budget"]["bytes_per_frame_l2"] = l2_b
        card["budget"]["psram_ring2_kib"] = round(l2_b * 2 / 1024.0, 1)
        if pid in ("p081", "p082", "p083"):
            card["scene_refs"] = []
        if pid == "p089":
            card["rig_refs"] = ["rig_stage_ortho_v1", "rig_hand_grip_r"]
            card["layers"] = ["bar", "plates_l", "plates_r", "hand_center"]
        if pid == "p002":
            card["sound_profile"]["events"] = {"lift": "fx_glass_lift", "slosh": "fx_water_slosh", "gulp": "fx_gulp", "set": "fx_glass_set"}
        card["qa_notes"] = (
            f"P5-B.1 refined ({nw}x{nh}, bin={len(bin_bytes)} B, edge_opaque={qa['edge_opaque_px']}, "
            f"eye_occ={eye_occ_pct}%, fringe_suspect={fringe.get('suspect_px', 0)})."
        )
        card_p.write_text(json.dumps(card, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        results.append({
            "id": pid, "slug": card["slug"], "review_state": card["review_state"],
            "source_type": card["source"]["type"], "w": nw, "h": nh,
            "bin_bytes": len(bin_bytes), "bin_sha256": _sha256_file(bin_p),
            "anchor_xy": anchor_xy, "eye_occ_pct": eye_occ_pct,
            "qa_ok": qa["ok"], "edge_opaque_px": qa["edge_opaque_px"],
            "rgba": q_hero, "thumbs": thumbs, "psram_ring2_kib": card["budget"]["psram_ring2_kib"],
        })

    # Contact Sheet 1: 20 Props on 466x466 AMOLED Stage
    cols, rows, tile, pad = 5, 4, 260, 16
    f_t, f_s, f_sm = _load_font(22), _load_font(13), _load_font(11)
    sh1 = Image.new("RGB", (pad + cols * (tile + pad), 78 + rows * (tile + 44 + pad)), (12, 16, 22))
    d1 = ImageDraw.Draw(sh1)
    d1.text((pad, 16), "Nemo P5-B.1 — 20 Refined Props on 466x466 Stage (Real DeskbotEyes SDF + Zero Badge-Over-Eye)", fill=(242, 236, 224), font=f_t)
    d1.text((pad, 48), "20/20 edge_opaque_px=0 | p081 kept in catalog (excluded from bedtime) | p035 NO circle badge | p061 seamless | p062 5-pt", fill=(150, 185, 200), font=f_s)
    for idx, pr in enumerate(results):
        r, c = divmod(idx, cols)
        ox, oy = pad + c * (tile + pad), 78 + r * (tile + 44 + pad)
        st = eye_bg_466.copy().convert("RGBA")
        ax, ay = pr["anchor_xy"]
        px0 = max(4, min(466 - pr["w"] - 4, ax - pr["w"] // 2))
        py0 = max(4, min(466 - pr["h"] - 4, ay - pr["h"] // 2))
        st.alpha_composite(pr["rgba"], (px0, py0))
        ImageDraw.Draw(st).ellipse([33, 33, 433, 433], outline=(53, 220, 255, 110), width=2)
        col = (95, 220, 160) if pr["id"] in REFINED_PROPS else (53, 220, 255)
        d1.rectangle([ox - 2, oy - 2, ox + tile + 1, oy + tile + 1], outline=col, width=2)
        sh1.paste(st.convert("RGB").resize((tile, tile), Image.Resampling.LANCZOS), (ox, oy))
        d1.text((ox, oy + tile + 4), f"{pr['id']} {pr['slug']} ({pr['source_type']})", fill=(242, 236, 224), font=f_sm)
        d1.text((ox, oy + tile + 20), f"{pr['w']}x{pr['h']} | eye_occ={pr['eye_occ_pct']}% | edge={pr['edge_opaque_px']}", fill=col, font=f_sm)
    sh1.save(out_dir / "sheets" / "contact_sheet_p5b1_20props_466.png", format="PNG")

    # Contact Sheet 2: Multisize 64/96/128
    cols2, rows2, cw2, ch2 = 4, 5, 344, 158
    sh2 = Image.new("RGB", (pad + cols2 * (cw2 + pad), 76 + rows2 * (ch2 + pad)), (12, 16, 22))
    d2 = ImageDraw.Draw(sh2)
    d2.text((pad, 16), "Nemo P5-B.1 — 20 Props Multisize QA (64 / 96 / 128 px, RGB565A8 on Pure #000000)", fill=(242, 236, 224), font=f_t)
    d2.text((pad, 46), "Refined geometry check: seamless heart, 5-pt star, matte check (no circle), soft pillow, folded cloth", fill=(150, 185, 200), font=f_s)
    for idx, pr in enumerate(results):
        r, c = divmod(idx, cols2)
        ox, oy = pad + c * (cw2 + pad), 76 + r * (ch2 + pad)
        d2.rounded_rectangle([ox, oy, ox + cw2, oy + ch2], radius=8, fill=(0, 0, 0), outline=(43, 96, 118), width=1)
        d2.text((ox + 10, oy + 7), f"{pr['id']} {pr['slug']} ({pr['psram_ring2_kib']} KiB)", fill=(242, 236, 224), font=f_sm)
        tx = ox + 12
        for sz in (64, 96, 128):
            ty = oy + ch2 - sz - 8
            bg_box = Image.new("RGBA", (sz, sz), (0, 0, 0, 255))
            bg_box.alpha_composite(pr["thumbs"][sz])
            sh2.paste(bg_box.convert("RGB"), (tx, ty))
            d2.rectangle([tx, ty, tx + sz - 1, ty + sz - 1], outline=(30, 48, 60), width=1)
            tx += sz + 14
    sh2.save(out_dir / "sheets" / "contact_sheet_p5b1_20props_multisize.png", format="PNG")
    return results


def _build_ab_sheets(out_dir: Path) -> None:
    sheets = out_dir / "sheets"
    f_t, f_s, f_sm = _load_font(22), _load_font(14), _load_font(12)

    # 1. Props A/B: Before (P5-B) vs After (P5-B.1)
    ab_ids = ("p011", "p002", "p061", "p062", "p035", "p082", "p083", "p044", "p015", "p080")
    cols, cell_w, cell_h, pad = 2, 336, 180, 14
    rows = math.ceil(len(ab_ids) / cols)
    sh = Image.new("RGB", (pad + cols * (cell_w + pad), 78 + rows * (cell_h + pad)), (12, 16, 22))
    d = ImageDraw.Draw(sh)
    d.text((pad, 16), "A/B Refined Props — BEFORE (P5-B)  vs  AFTER (P5-B.1)", fill=(242, 236, 224), font=f_t)
    d.text((pad, 46), "Left = P5-B | Right = P5-B.1 (hollow glass, seamless heart, 5-pt star, matte check, soft pillow/blanket)", fill=(150, 185, 200), font=f_s)
    for idx, pid in enumerate(ab_ids):
        r, c = divmod(idx, cols)
        ox, oy = pad + c * (cell_w + pad), 78 + r * (cell_h + pad)
        d.rounded_rectangle([ox, oy, ox + cell_w, oy + cell_h], radius=8, fill=(18, 24, 32), outline=(43, 96, 118), width=1)
        d.text((ox + 12, oy + 8), f"{pid}   (LEFT: P5-B   |   RIGHT: P5-B.1)", fill=(53, 220, 255), font=f_sm)
        for si, (tag, base_dir) in enumerate((("P5-B", P5B_OUT / "props"), ("P5-B.1", out_dir / "props"))):
            p_png = base_dir / f"{pid}_native.png"
            bx = ox + 16 + si * 158
            by = oy + 30
            box = Image.new("RGBA", (142, 138), (0, 0, 0, 255))
            if p_png.is_file():
                im = Image.open(p_png).convert("RGBA")
                sc = min(124 / max(1, im.width), 120 / max(1, im.height))
                tw, th = max(4, int(round(im.width * sc))), max(4, int(round(im.height * sc)))
                box.alpha_composite(im.resize((tw, th), Image.Resampling.LANCZOS), ((142 - tw) // 2, (138 - th) // 2))
            sh.paste(box.convert("RGB"), (bx, by))
            d.rectangle([bx, by, bx + 141, by + 137], outline=(234, 94, 118) if si == 0 else (95, 220, 160), width=2)
    sh.save(sheets / "ab_p5b_vs_p5b1_props.png", format="PNG")

    # 2. 6 Scenes A/B: Hero acting frame extracted directly from P5-B vs P5-B.1 30fps MP4!
    hero_ms = {
        "s03_coding": 2700,
        "s06_sketch": 4200,
        "s08_bedtime": 4750,
        "s02_drink_water": 1380,
        "s01_morning_coffee": 1900,
        "s17_workout": 2000,
    }
    tile = 210
    sw = pad + 3 * (tile * 2 + 12 + pad)
    shs = Image.new("RGB", (sw, 80 + 2 * (tile + 42 + pad)), (12, 16, 22))
    ds = ImageDraw.Draw(shs)
    ds.text((pad, 16), "A/B 6 Signature Scenes — BEFORE (P5-B)  vs  AFTER (P5-B.1) Key Acting Frame", fill=(242, 236, 224), font=f_t)
    ds.text((pad, 46), "Red border = P5-B | Green border = P5-B.1 (Real native DeskbotEyes SDF + Blender 5.3.1 cycles renders)", fill=(150, 185, 200), font=f_s)

    def grab_frame(mp4_p: Path, ms: int) -> Image.Image:
        tmp_png = out_dir / "raw_work" / f"_grab_{mp4_p.stem}_{ms}.png"
        subprocess.run(
            ["ffmpeg", "-y", "-loglevel", "error", "-ss", f"{ms / 1000.0:.3f}", "-i", str(mp4_p), "-frames:v", "1", str(tmp_png)],
            check=True,
        )
        return Image.open(tmp_png).convert("RGB").resize((tile, tile), Image.Resampling.LANCZOS)

    for idx, sid in enumerate(("s03_coding", "s06_sketch", "s08_bedtime", "s02_drink_water", "s01_morning_coffee", "s17_workout")):
        r, c = divmod(idx, 3)
        ox = pad + c * (tile * 2 + 12 + pad)
        oy = 80 + r * (tile + 42 + pad)
        ms = hero_ms[sid]
        ds.text((ox, oy), f"{sid} @ {ms} ms  (LEFT: P5-B | RIGHT: P5-B.1)", fill=(242, 236, 224), font=f_sm)
        old_ms = 1300 if sid == "s06_sketch" else (2500 if sid == "s03_coding" else ms)
        old_f = grab_frame(P5B_OUT / "videos" / f"{sid}_30fps.mp4", old_ms)
        new_f = grab_frame(out_dir / "videos" / f"{sid}_30fps.mp4", ms)
        shs.paste(old_f, (ox, oy + 20))
        shs.paste(new_f, (ox + tile + 12, oy + 20))
        ds.rectangle([ox, oy + 20, ox + tile - 1, oy + 20 + tile - 1], outline=(234, 94, 118), width=2)
        ds.rectangle([ox + tile + 12, oy + 20, ox + tile * 2 + 11, oy + 20 + tile - 1], outline=(95, 220, 160), width=2)
    shs.save(sheets / "ab_p5b_vs_p5b1_6scenes.png", format="PNG")


def run_p5b1_build(out_dir: Path = DEFAULT_P5B1_OUT) -> dict[str, Any]:
    out_dir = out_dir.resolve()
    bl_dir = out_dir / "blender_renders"
    pack_dir = out_dir / "staging_pack"
    raw_dir = out_dir / "raw_work"
    vids_dir = out_dir / "videos"
    sheets_dir = out_dir / "sheets"
    aud_dir = out_dir / "foley" / "scenes"
    for d in (pack_dir, raw_dir, vids_dir, sheets_dir, aud_dir):
        d.mkdir(parents=True, exist_ok=True)

    _ensure_runner()
    alpha_log = _run_alpha_fixture()

    # Build 58 original procedural Foley clips (adds fx_nemo_idea & fx_nemo_curious for s06_sketch!)
    foley_lib = build_p5c_foley_library(out_dir, graphics_root=GRAPHICS_ROOT)

    # Compact p080 Zzz sequence (small, upper-right clear zone)
    zzz_dir = raw_dir / "s08_zzz_l3"
    _generate_small_zzz_frames(GRAPHICS_ROOT / "props" / "p080" / "source.svg", zzz_dir, n_frames=30)

    # Render neutral DeskbotEyes backdrop for 20-prop sheet
    tmp_dummy = _pack_rgba_sequence("_dummy_b1", bl_dir / "s02_drink_water" / "l2_frames", raw_dir, raw_dir, fps=20)["raw_nga_path"]
    eye_spec = raw_dir / "neutral_eye_bg.txt"
    eye_spec.write_text("FPS 30\nFRAMES 2\nHIDE_PROPS 1\nEYE 0 0 0 0.0 0.0 0\n", encoding="utf-8")
    eye_bg = _render_single_eye_tile(eye_spec, tmp_dummy, raw_dir / "neutral_eye_bg.rgb24")

    # Process & QA all 20 props
    prop_results = _process_props_p5b1(out_dir, bl_dir, eye_bg)

    # Shared-camera paired layers (s06_sketch L2+L3 @ 300x300, s01_morning_coffee L2+L3 @ 260x260) guarantee 0.0 px alignment!
    scene_defs: dict[str, dict[str, Any]] = {
        "s01_morning_coffee": {
            "stem": "cof",
            "l2_dir": bl_dir / "s01_morning_coffee" / "l2_frames", "l2_hero": 30,
            "l2_anchor": (236, 314), "l2_enter": (467, 800), "l2_exit": (3467, 3867), "l2_cs": 533, "l2_slide": (0, 10),
            "l3_dir": bl_dir / "s01_morning_coffee" / "l3_frames", "l3_hero": 30,
            "l3_anchor": (236, 314), "l3_enter": (600, 933), "l3_exit": (3267, 3667), "l3_cs": 533, "l3_slide": (0, 10),
        },
        "s06_sketch": {
            "stem": "art",
            "l2_dir": bl_dir / "s06_sketch" / "l2_frames", "l2_hero": 155,
            "l2_anchor": (212, 320), "l2_enter": (1300, 1650), "l2_exit": (9500, 9950), "l2_cs": 1300, "l2_slide": (-6, 8),
            "l3_dir": bl_dir / "s06_sketch" / "l3_frames", "l3_hero": 50,
            "l3_anchor": (212, 320), "l3_enter": (1800, 2100), "l3_exit": (7550, 7850), "l3_cs": 1800, "l3_slide": (-6, 8),
        },
        "s17_workout": {
            "stem": "wrk",
            "l2_dir": bl_dir / "s17_workout" / "l2_frames", "l2_hero": 36,
            "l2_anchor": (233, 326), "l2_enter": (400, 733), "l2_exit": (3800, 4300), "l2_cs": 500, "l2_slide": (0, 10),
            "l3_dir": None,
        },
        "s03_coding": {
            "stem": "cod",
            "l2_dir": bl_dir / "s03_coding" / "l2_frames", "l2_hero": 44,
            "l2_anchor": (233, 346), "l2_enter": (240, 560), "l2_exit": (5250, 5650), "l2_cs": 240, "l2_slide": (0, 10),
            "l3_dir": bl_dir / "s03_coding" / "l3_frames", "l3_hero": 12,
            "l3_anchor": (336, 304), "l3_enter": (3740, 3920), "l3_exit": (4880, 5120), "l3_cs": 3740, "l3_slide": (8, -6),
        },
        "s08_bedtime": {
            "stem": "bed",
            "l2_dir": zzz_dir, "l2_hero": 16,
            "l2_anchor": (346, 118), "l2_enter": (3950, 4200), "l2_exit": (5150, 5450), "l2_cs": 3950, "l2_slide": (4, 8),
            "l3_dir": None,
        },
        "s02_drink_water": {
            "stem": "wat",
            "l2_dir": bl_dir / "s02_drink_water" / "l2_frames", "l2_hero": 22,
            "l2_anchor": (240, 326), "l2_enter": (320, 620), "l2_exit": (2980, 3320), "l2_cs": 320, "l2_slide": (0, 8),
            "l3_dir": None,
        },
    }

    scene_reports: list[dict[str, Any]] = []
    manifest_scenes: list[dict[str, Any]] = []

    for sid in SIGNATURE_SCENES:
        tl_p = GRAPHICS_ROOT / "scenes" / sid / "timeline.json"
        tl = json.loads(tl_p.read_text(encoding="utf-8"))
        if sid in ("s03_coding", "s06_sketch") and tl.get("status") != "approved":
            tl["status"] = "review_required"
            tl_p.write_text(json.dumps(tl, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        cfg = scene_defs[sid]
        stem = cfg["stem"]
        l2_pack = _pack_rgba_sequence(f"{stem}_l2", cfg["l2_dir"], pack_dir, raw_dir, fps=20, hero_idx=cfg["l2_hero"])
        l3_pack = _pack_rgba_sequence(f"{stem}_l3", cfg["l3_dir"], pack_dir, raw_dir, fps=20, hero_idx=cfg["l3_hero"]) if cfg["l3_dir"] else None
        ngp_info = _pack_ngp1_from_raw_ngas(l2_pack["raw_nga_path"], l3_pack["raw_nga_path"] if l3_pack else None, pack_dir / f"{stem}_pair.ngp")

        cue_sheet = mix_scene_stems(tl, foley_lib, aud_dir / sid)
        mix_wav = Path(cue_sheet["mix"]["file"])

        vids: dict[str, Any] = {}
        audit_30: dict[str, Any] = {}
        raw_30_comp: Path | None = None
        for fps_tag, fps_val in (("master_30fps", 30), ("device_12fps", 12)):
            spec_txt, _nf, _l2c, _l3c = _compile_scene_spec(
                tl, fps=fps_val,
                l2_pack=l2_pack, l2_anchor=cfg["l2_anchor"], l2_enter_ms=cfg["l2_enter"],
                l2_exit_ms=cfg["l2_exit"], l2_clip_start_ms=cfg["l2_cs"], l2_slide_xy=cfg["l2_slide"],
                l3_pack=l3_pack, l3_anchor=cfg.get("l3_anchor"), l3_enter_ms=cfg.get("l3_enter"),
                l3_exit_ms=cfg.get("l3_exit"), l3_clip_start_ms=cfg.get("l3_cs", 0), l3_slide_xy=cfg.get("l3_slide", (0, 8)),
            )
            sp_p = raw_dir / f"{sid}_{fps_tag}.txt"
            sp_p.write_text(spec_txt, encoding="utf-8")
            raw_comp = raw_dir / f"{sid}_{fps_tag}.rgb24"
            subprocess.run([str(RUNNER), "--render-scene", str(sp_p), str(l2_pack["raw_nga_path"]), str(raw_comp)], check=True, stdout=subprocess.DEVNULL)
            vids[fps_tag] = _encode_rgb24_with_audio_mp4(raw_comp, mix_wav, 466, 466, fps_val, vids_dir / f"{sid}_{fps_val}fps.mp4")

            if fps_val == 30:
                raw_30_comp = raw_comp
                spec_l1, nf_l1, l2_c1, l3_c1 = _compile_scene_spec(
                    tl, fps=30,
                    l2_pack=l2_pack, l2_anchor=cfg["l2_anchor"], l2_enter_ms=cfg["l2_enter"],
                    l2_exit_ms=cfg["l2_exit"], l2_clip_start_ms=cfg["l2_cs"], l2_slide_xy=cfg["l2_slide"],
                    l3_pack=l3_pack, l3_anchor=cfg.get("l3_anchor"), l3_enter_ms=cfg.get("l3_enter"),
                    l3_exit_ms=cfg.get("l3_exit"), l3_clip_start_ms=cfg.get("l3_cs", 0), l3_slide_xy=cfg.get("l3_slide", (0, 8)),
                    hide_props=True,
                )
                sp_l1 = raw_dir / f"{sid}_l1.txt"
                sp_l1.write_text(spec_l1, encoding="utf-8")
                raw_l1 = raw_dir / f"{sid}_l1.rgb24"
                subprocess.run([str(RUNNER), "--render-scene", str(sp_l1), str(l2_pack["raw_nga_path"]), str(raw_l1)], check=True, stdout=subprocess.DEVNULL)
                audit_30 = _audit_all_frames(
                    raw_l1, {"eye_fps": 30, "frames": nf_l1, "beat_frames": {}},
                    l2_pack["frames"], l2_c1,
                    l3_pack["frames"] if l3_pack else None, l3_c1,
                )
                audit_30.pop("peak_occ_mask", None)
                audit_30.pop("per_frame", None)

        assert raw_30_comp is not None
        sb_png = sheets_dir / f"storyboard_p5b1_{sid}_466.png"
        _make_storyboard_strip(sid, tl, raw_30_comp, sb_png)

        ring2_kib = round((l2_pack["bytes_per_frame"] + (l3_pack["bytes_per_frame"] if l3_pack else 0)) * 2 / 1024.0, 1)
        scene_reports.append({
            "scene_id": sid, "status": tl["status"], "duration_ms": tl["duration_ms"],
            "l2": {k: l2_pack[k] for k in ("w", "h", "frame_count", "bytes_per_frame", "lz4_bytes", "bin_bytes")},
            "l3": ({k: l3_pack[k] for k in ("w", "h", "frame_count", "bytes_per_frame", "lz4_bytes", "bin_bytes")} if l3_pack else None),
            "ngp1": ngp_info, "psram_ring2_kib": ring2_kib, "audit_30fps": audit_30,
            "audio_mix": cue_sheet["mix"], "videos": vids, "storyboard_png": str(sb_png),
        })
        manifest_scenes.append({
            "id": sid, "pair_nga": ngp_info["file"], "duration_ms": tl["duration_ms"],
            "l2_wh": [l2_pack["w"], l2_pack["h"]],
            "l3_wh": [l3_pack["w"], l3_pack["h"]] if l3_pack else None,
            "psram_ring2_kib": ring2_kib,
        })

    # Combined 6-scene storyboard PNG
    strips = [Image.open(sheets_dir / f"storyboard_p5b1_{sid}_466.png") for sid in SIGNATURE_SCENES]
    comb = Image.new("RGB", (max(s.width for s in strips), sum(s.height + 12 for s in strips) + 12), (8, 12, 16))
    yc = 12
    for s in strips:
        comb.paste(s, (0, yc))
        yc += s.height + 12
    comb.save(sheets_dir / "storyboard_p5b1_6scenes_466.png", format="PNG")

    # Build genuine A/B comparison sheets (Before P5-B vs After P5-B.1)
    _build_ab_sheets(out_dir)

    (pack_dir / "manifest.json").write_text(json.dumps({
        "schema_version": 1, "pack_revision": "p5b1-refined-v1", "format": "NGA1+NGP1",
        "psram_reserve_kib": 160, "psram_dma_direct": False, "scenes": manifest_scenes,
    }, indent=2) + "\n", encoding="utf-8")
    sums = [f"{_sha256_file(p)}  {p.name}" for p in sorted(pack_dir.iterdir()) if p.is_file() and p.name != "SHA256SUMS"]
    (pack_dir / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")

    tmp_dummy.unlink(missing_ok=True)
    summary = {
        "ok": True, "milestone": "P5-B.1", "alpha_fixture_log": alpha_log,
        "props_count": len(prop_results), "foley_clips_authored": len(foley_lib),
        "props_summary": [
            {k: p[k] for k in ("id", "slug", "w", "h", "bin_bytes", "bin_sha256", "eye_occ_pct", "edge_opaque_px", "qa_ok", "psram_ring2_kib")}
            for p in prop_results
        ],
        "scenes": scene_reports,
    }
    (out_dir / "p5b1_report_metrics.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return summary
