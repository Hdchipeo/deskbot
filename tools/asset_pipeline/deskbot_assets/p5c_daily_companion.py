"""P5-C Daily Companion builder — 30 Props, 57 Foley Clips, 2 Mini-Scenes, 5 Micros, 12 Eye Anims.

Strictly preserves:
- Untouched C++ `DeskbotEyes` SDF engine (`emo_classic` theme, existing `EmotionId` presets).
- Untouched 20 approved P5-B/B.1 props & 6 approved signature scenes.
- Untouched `assets/graphics/v2/catalog.json` & all 50 P5-D/E props (`planned`).
- All 30 P5-C props & 19 P5-C animations marked `review_required` (never self-approved).
"""

from __future__ import annotations

import json
import math
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

from .p5_studio import BATCH_P5_C, _load_font
from .p5b_canary import (
    GRAPHICS_ROOT,
    REPO_ROOT,
    RUNNER,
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
from .p5b1_refinement import _measure_eye_overlap
from .p5c_foley import build_p5c_foley_library
from .p5c_timelines import write_p5c_timelines
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe
from .stage_25d_rev4_pilot import _audit_all_frames
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

DEFAULT_P5C_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_c"
P5B1_PROPS_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_b1" / "props"

P5C_SVG_PROPS: tuple[str, ...] = (
    "p016", "p022", "p023", "p024", "p025", "p026", "p027", "p028", "p029", "p030",
)

P5C_DAILY_SCENES: tuple[str, ...] = ("s07_weather_rain", "s09_alarm_wakeup")
P5C_MICRO_SCENES: tuple[str, ...] = ("m01_wake_ack", "m03_sneaky_wink", "m05_shock", "m09_task_success", "m10_notify")
P5C_EYE_ANIMS: tuple[str, ...] = (
    "e01_idle_breathe", "e02_saccade", "e03_blink_soft", "e04_double_blink",
    "e05_wink", "e06_curious", "e07_happy", "e08_surprise",
    "e09_sleepy", "e10_thinking", "e11_listening", "e12_speaking",
)

# Non-eye-overlapping placements on 466x466 AMOLED stage
P5C_PROP_ANCHORS: dict[str, list[int]] = {
    "p003": [240, 336], "p004": [233, 342], "p005": [233, 340], "p006": [233, 340],
    "p007": [233, 340], "p008": [240, 338], "p009": [233, 342], "p010": [240, 338],
    "p013": [233, 346], "p016": [233, 342], "p017": [348, 106], "p018": [233, 342],
    "p019": [233, 342], "p020": [233, 344],
    "p022": [310, 118], "p023": [233, 108], "p024": [348, 116], "p025": [346, 114],
    "p026": [342, 120], "p027": [348, 108], "p028": [346, 118], "p029": [348, 108],
    "p030": [233, 112],
    "p031": [233, 344], "p032": [350, 108], "p033": [233, 342], "p034": [233, 340],
    "p036": [233, 342], "p037": [233, 342], "p038": [233, 342],
}


def _gen_rain_cloud_frames(svg_path: Path, out_dir: Path, n_frames: int = 36) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    # Render pure cloud silhouette + dynamic falling teardrop dots cleanly
    base = rasterize_svg(svg_path.read_text(encoding="utf-8"), 108, supersample=2, source_name=svg_path.name)
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        canvas = Image.new("RGBA", (136, 114), (0, 0, 0, 0))
        dx = int(round(math.sin(u * math.pi * 2.0) * 6.0))
        dy = int(round(math.cos(u * math.pi * 2.0) * 3.0))
        canvas.alpha_composite(base, ((136 - base.width) // 2 + dx, 2 + dy))
        # Add 2 soft falling cyan raindrop accents synced to loop
        dr = ImageDraw.Draw(canvas)
        for j, ox in enumerate((48, 70, 92)):
            p = (u * 2.0 + j * 0.33) % 1.0
            ry = int(round(78 + p * 26))
            al = int(round(220 * math.sin(math.pi * p)))
            dr.ellipse([ox + dx - 3, ry - 5, ox + dx + 3, ry + 5], fill=(53, 220, 255, al))
        canvas.save(out_dir / f"frame_{i:04d}.png", format="PNG")


def _gen_drift_svg_frames(svg_path: Path, out_dir: Path, canvas_wh: tuple[int, int], icon_px: int, n_frames: int = 24, *, mode: str = "float") -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    base = rasterize_svg(svg_path.read_text(encoding="utf-8"), icon_px, supersample=2, source_name=svg_path.name)
    cw, ch = canvas_wh
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        canvas = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
        dx = dy = 0
        sc = 1.0
        if mode == "float":
            dx = int(round(math.sin(u * math.pi * 2.0) * 5.0))
            dy = int(round(math.sin(u * math.pi * 4.0) * 2.0))
        elif mode == "pulse":
            sc = 0.88 + 0.14 * math.sin(u * math.pi * 2.0) * 0.5 + 0.06
        elif mode == "pop":
            t = min(1.0, u * 1.8)
            s = t - 1.0
            sc = max(0.20, min(1.12, 1.0 + s * s * (2.6 * s + 1.6)))
            dy = int(round((1.0 - min(1.0, u * 2.0)) * 8.0))
        elif mode == "twinkle":
            sc = 0.72 + 0.30 * abs(math.sin(u * math.pi * 2.0))
        tw = max(12, int(round(base.width * sc)))
        th = max(12, int(round(base.height * sc)))
        rz = base.resize((tw, th), Image.Resampling.LANCZOS)
        canvas.alpha_composite(rz, ((cw - tw) // 2 + dx, (ch - th) // 2 + dy))
        canvas.save(out_dir / f"frame_{i:04d}.png", format="PNG")


def _gen_png_pop_frames(png_path: Path, out_dir: Path, canvas_wh: tuple[int, int], icon_px: int, n_frames: int = 24, *, twinkle: bool = False) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    raw = Image.open(png_path).convert("RGBA")
    base = _crop_even_rgba(raw, icon_px)
    cw, ch = canvas_wh
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        canvas = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
        if twinkle:
            sc = 0.76 + 0.24 * math.sin(u * math.pi * 2.0) * 0.5 + 0.04
            rot = math.sin(u * math.pi * 2.0) * 10.0
        else:
            t = min(1.0, u * 2.0)
            s = t - 1.0
            sc = max(0.22, min(1.08, 1.0 + s * s * (2.4 * s + 1.4)))
            rot = 0.0
        im = base.rotate(rot, resample=Image.Resampling.BICUBIC, expand=True) if rot else base
        tw = max(12, int(round(im.width * sc)))
        th = max(12, int(round(im.height * sc)))
        rz = im.resize((tw, th), Image.Resampling.LANCZOS)
        canvas.alpha_composite(rz, ((cw - tw) // 2, (ch - th) // 2))
        canvas.save(out_dir / f"frame_{i:04d}.png", format="PNG")


def _process_30_p5c_props(out_dir: Path, bl_dir: Path, eye_bg_466: Image.Image) -> list[dict[str, Any]]:
    props_out = out_dir / "props"
    props_out.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []

    for pid in BATCH_P5_C:
        card_p = GRAPHICS_ROOT / "props" / pid / "card.json"
        card = json.loads(card_p.read_text(encoding="utf-8"))
        pad_px = 4
        stored_base = card["dimensions"].get("base_target_max_px")
        if stored_base is not None:
            base_tgt = int(stored_base)
        else:
            raw_cur = max(int(card["dimensions"]["native_w_px"]), int(card["dimensions"]["native_h_px"]))
            base_tgt = max(16, raw_cur - 2 * pad_px)
        card["dimensions"]["base_target_max_px"] = base_tgt

        if pid in P5C_SVG_PROPS:
            src_svg = GRAPHICS_ROOT / "props" / pid / "source.svg"
            raw_im = rasterize_svg(src_svg.read_text(encoding="utf-8"), 256, supersample=2, source_name=f"{pid}.svg")
            hero = _crop_even_rgba(raw_im, min(base_tgt, 112))
            src_rel = f"assets/graphics/v2/props/{pid}/source.svg"
        else:
            raw_im = Image.open(bl_dir / "props" / f"{pid}.png").convert("RGBA")
            hero = _crop_even_rgba(raw_im, base_tgt)
            src_rel = "assets/graphics/v2/p5c/blender/nemo_p5c_builder.py"

        nw = hero.width - (hero.width % 2)
        nh = hero.height - (hero.height % 2)
        if (nw, nh) != hero.size:
            hero = hero.crop((0, 0, nw, nh))

        # 4 px transparent pad -> edge_opaque_px == 0 strictly for ALL 30 props (idempotent via base_target_max_px)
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

        anchor_xy = P5C_PROP_ANCHORS[pid]
        px0 = max(4, min(466 - nw - 4, anchor_xy[0] - nw // 2))
        py0 = max(4, min(466 - nh - 4, anchor_xy[1] - nh // 2))
        eye_occ_pct = _measure_eye_overlap(eye_bg_466, q_hero, px0, py0)
        qa = check_icon_qa(hero, icon_id=pid, native_size_px=max(nw, nh))
        fringe = _check_straight_alpha_fringe(hero)

        # Update ONLY P5-C cards -> review_required (NEVER touch P5-B approved or P5-D/E planned!)
        card["review_state"] = "review_required"
        card["version"] = "1.0-p5c"
        card["source"]["path"] = src_rel
        card["dimensions"]["native_w_px"] = nw
        card["dimensions"]["native_h_px"] = nh
        card["placement_466"]["anchor_xy_px"] = anchor_xy
        card["placement_466"]["anchor_norm"] = [round(anchor_xy[0] / 466.0, 2), round(anchor_xy[1] / 466.0, 2)]
        l2_b = nw * nh * 3
        card["budget"]["bytes_per_frame_l2"] = l2_b
        card["budget"]["psram_ring2_kib"] = round(l2_b * 2 / 1024.0, 1)
        card["qa_notes"] = (
            f"P5-C rendered ({nw}x{nh}, bin={len(bin_bytes)} B, edge_opaque={qa['edge_opaque_px']}, "
            f"eye_occ={eye_occ_pct}%, fringe_suspect={fringe.get('suspect_px', 0)}). Pending P5-C Art Gate."
        )
        card_p.write_text(json.dumps(card, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        results.append({
            "id": pid, "slug": card["slug"], "category": card["category"],
            "source_type": card["source"]["type"], "review_state": "review_required",
            "w": nw, "h": nh, "bin_bytes": len(bin_bytes), "bin_sha256": _sha256_file(bin_p),
            "anchor_xy": anchor_xy, "eye_occ_pct": eye_occ_pct,
            "qa_ok": qa["ok"], "edge_opaque_px": qa["edge_opaque_px"],
            "psram_ring2_kib": card["budget"]["psram_ring2_kib"],
            "rgba": q_hero, "thumbs": thumbs,
        })

    # 3 Group-of-10 contact sheets on real 466x466 DeskbotEyes stage
    sheets_dir = out_dir / "sheets"
    f_t, f_s, f_sm = _load_font(22), _load_font(13), _load_font(11)
    group_titles = [
        ("g1", "Group 1/3 (p003–p010, p013, p016): Food, Drink & Tech"),
        ("g2", "Group 2/3 (p017–p020, p022–p027): Tools & Weather"),
        ("g3", "Group 3/3 (p028–p034, p036–p038): Space, Reminders & Time"),
    ]
    for gi, (gtag, gtitle) in enumerate(group_titles):
        chunk = results[gi * 10 : (gi + 1) * 10]
        cols, rows, tile, pad = 5, 2, 260, 16
        sh = Image.new("RGB", (pad + cols * (tile + pad), 78 + rows * (tile + 44 + pad)), (12, 16, 22))
        d = ImageDraw.Draw(sh)
        d.text((pad, 16), f"Nemo P5-C Daily Companion — {gtitle}", fill=(242, 236, 224), font=f_t)
        d.text((pad, 48), "Real DeskbotEyes SDF (emo_classic) + Rev.4 Stylized 2.5D Stage | Thin cyan ring = r=200 safe circle | review_required", fill=(150, 185, 200), font=f_s)
        for idx, pr in enumerate(chunk):
            r, c = divmod(idx, cols)
            ox, oy = pad + c * (tile + pad), 78 + r * (tile + 44 + pad)
            st = eye_bg_466.copy().convert("RGBA")
            ax, ay = pr["anchor_xy"]
            px0 = max(4, min(466 - pr["w"] - 4, ax - pr["w"] // 2))
            py0 = max(4, min(466 - pr["h"] - 4, ay - pr["h"] // 2))
            st.alpha_composite(pr["rgba"], (px0, py0))
            ImageDraw.Draw(st).ellipse([33, 33, 433, 433], outline=(53, 220, 255, 110), width=2)
            col = (244, 182, 61)
            d.rectangle([ox - 2, oy - 2, ox + tile + 1, oy + tile + 1], outline=col, width=2)
            sh.paste(st.convert("RGB").resize((tile, tile), Image.Resampling.LANCZOS), (ox, oy))
            d.text((ox, oy + tile + 4), f"{pr['id']} {pr['slug']} ({pr['source_type']})", fill=(242, 236, 224), font=f_sm)
            d.text((ox, oy + tile + 20), f"{pr['w']}x{pr['h']} | occ={pr['eye_occ_pct']}% | edge={pr['edge_opaque_px']}", fill=col, font=f_sm)
        sh.save(sheets_dir / f"contact_sheet_p5c_{gtag}_466.png", format="PNG")

    # Combined 30-prop multisize QA sheet (64 / 96 / 128 on pure #000000)
    cols2, rows2, cw2, ch2, pad = 5, 6, 336, 156, 14
    sh_m = Image.new("RGB", (pad + cols2 * (cw2 + pad), 76 + rows2 * (ch2 + pad)), (12, 16, 22))
    dm = ImageDraw.Draw(sh_m)
    dm.text((pad, 16), "Nemo P5-C — 30 New Props Multisize QA (64 / 96 / 128 px, RGB565A8 on Pure #000000)", fill=(242, 236, 224), font=f_t)
    dm.text((pad, 46), "Zero baked text | 30/30 even dims & edge_opaque_px=0 | Stylized 2.5D matte palette", fill=(150, 185, 200), font=f_s)
    for idx, pr in enumerate(results):
        r, c = divmod(idx, cols2)
        ox, oy = pad + c * (cw2 + pad), 76 + r * (ch2 + pad)
        dm.rounded_rectangle([ox, oy, ox + cw2, oy + ch2], radius=8, fill=(0, 0, 0), outline=(43, 96, 118), width=1)
        dm.text((ox + 10, oy + 7), f"{pr['id']} {pr['slug']} ({pr['psram_ring2_kib']} KiB)", fill=(242, 236, 224), font=f_sm)
        tx = ox + 10
        for sz in (64, 96, 128):
            ty = oy + ch2 - sz - 8
            bg_box = Image.new("RGBA", (sz, sz), (0, 0, 0, 255))
            bg_box.alpha_composite(pr["thumbs"][sz])
            sh_m.paste(bg_box.convert("RGB"), (tx, ty))
            dm.rectangle([tx, ty, tx + sz - 1, ty + sz - 1], outline=(30, 48, 60), width=1)
            tx += sz + 12
    sh_m.save(sheets_dir / "contact_sheet_p5c_30props_multisize.png", format="PNG")
    return results


def _make_eyes12_sheet(eye_records: list[tuple[str, dict[str, Any], Path]], out_png: Path) -> None:
    """Renders 12 eye procedural animations into one crisp 3x4 review grid (4 key poses each)."""
    f_t, f_s, f_sm = _load_font(22), _load_font(13), _load_font(11)
    tile = 104
    cols, pad = 3, 14
    cell_w = tile * 4 + 18 + 16
    cell_h = tile + 48
    rows = math.ceil(len(eye_records) / cols)
    canvas = Image.new("RGB", (pad + cols * (cell_w + pad), 80 + rows * (cell_h + pad)), (12, 16, 22))
    d = ImageDraw.Draw(canvas)
    d.text((pad, 16), "Nemo P5-C — 12 Core Eye Procedural Animations (e01–e12, Native C++ DeskbotEyes SDF)", fill=(242, 236, 224), font=f_t)
    d.text((pad, 48), "Zero eye redesign | Real emo_classic presets | e11_listening & e12_speaking strict silence | review_required", fill=(150, 185, 200), font=f_s)
    st = 466 * 466 * 3
    for idx, (eid, tl, raw_p) in enumerate(eye_records):
        r, c = divmod(idx, cols)
        ox = pad + c * (cell_w + pad)
        oy = 80 + r * (cell_h + pad)
        d.rounded_rectangle([ox, oy, ox + cell_w, oy + cell_h], radius=8, fill=(18, 24, 32), outline=(43, 96, 118), width=1)
        d.text((ox + 10, oy + 6), f"{eid} ({tl['duration_ms']} ms) — {tl['title_vi']}", fill=(53, 220, 255), font=f_sm)
        raw = raw_p.read_bytes()
        n_f = len(raw) // st
        if eid == "e03_blink_soft":
            idxs = [0, max(0, n_f // 3), max(0, (n_f * 2) // 3 - 1), n_f - 1]
            # Guarantee peak closed blink frame is shown explicitly
            lit = [int(((np.frombuffer(raw[i * st : (i + 1) * st], dtype=np.uint8).reshape(466, 466, 3)[..., 1] > 80)).sum()) for i in range(n_f)]
            min_i = int(np.argmin(lit))
            idxs = [0, min_i, min(n_f - 1, min_i + 1), n_f - 1]
        elif eid == "e04_double_blink":
            lit = [int(((np.frombuffer(raw[i * st : (i + 1) * st], dtype=np.uint8).reshape(466, 466, 3)[..., 1] > 80)).sum()) for i in range(n_f)]
            mid = max(2, n_f // 2)
            b1 = int(np.argmin(lit[:mid]))
            b2 = mid + int(np.argmin(lit[mid:]))
            open_mid = b1 + int(np.argmax(lit[b1 : max(b1 + 1, b2)]))
            idxs = [0, b1, open_mid, b2]
        else:
            idxs = [min(n_f - 1, max(0, int(round((n_f - 1) * frac)))) for frac in (0.05, 0.30, 0.62, 0.90)]
        for bi, fi in enumerate(idxs):
            fr = Image.frombytes("RGB", (466, 466), raw[fi * st : (fi + 1) * st]).resize((tile, tile), Image.Resampling.LANCZOS)
            fx = ox + 10 + bi * (tile + 4)
            fy = oy + 26
            canvas.paste(fr, (fx, fy))
            d.rectangle([fx, fy, fx + tile - 1, fy + tile - 1], outline=(30, 48, 60), width=1)
            t_ms = int(round(fi * 1000.0 / 30.0))
            d.text((fx + 3, fy + tile - 13), f"{t_ms}ms", fill=(160, 210, 225), font=f_sm)
    canvas.save(out_png, format="PNG")


def run_p5c_build(out_dir: Path = DEFAULT_P5C_OUT) -> dict[str, Any]:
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

    # 1. Write 19 P5-C timelines & storyboards + mark them review_required in animation_catalog.json
    written_tls = write_p5c_timelines(GRAPHICS_ROOT)

    # 2. Synthesize 57 Foley clips (33 P5-B + 24 P5-C) -> update foley/catalog.json & PROVENANCE.md
    foley_lib = build_p5c_foley_library(out_dir, graphics_root=GRAPHICS_ROOT)

    # 3. Generate neutral DeskbotEyes backdrop for 30-prop contact sheets
    tmp_dummy = _pack_rgba_sequence("_dummy_c", bl_dir / "m10_notify" / "l2_frames", raw_dir, raw_dir, fps=20)["raw_nga_path"]
    eye_spec = raw_dir / "neutral_eye_bg.txt"
    eye_spec.write_text("FPS 30\nFRAMES 2\nHIDE_PROPS 1\nEYE 0 0 0 0.0 0.0 0\n", encoding="utf-8")
    eye_bg = _render_single_eye_tile(eye_spec, tmp_dummy, raw_dir / "neutral_eye_bg.rgb24")

    # 4. Process & QA all 30 P5-C props + 4 contact sheets
    prop_results = _process_30_p5c_props(out_dir, bl_dir, eye_bg)

    # 5. Prepare animated RGBA sequences for SVG/approved-reuse P5-C scenes & micro-reactions
    seq_root = raw_dir / "seqs"
    _gen_rain_cloud_frames(GRAPHICS_ROOT / "props" / "p023" / "source.svg", seq_root / "rain_cloud", n_frames=36)
    _gen_drift_svg_frames(GRAPHICS_ROOT / "props" / "p022" / "source.svg", seq_root / "cream_cloud", (116, 86), 92, n_frames=30, mode="float")
    _gen_drift_svg_frames(GRAPHICS_ROOT / "props" / "p021" / "source.svg", seq_root / "sun_l3", (80, 80), 62, n_frames=34, mode="pulse")
    _gen_drift_svg_frames(GRAPHICS_ROOT / "props" / "p063" / "source.svg", seq_root / "sparkle_l2", (80, 80), 60, n_frames=20, mode="twinkle")
    _gen_png_pop_frames(P5B1_PROPS_OUT / "p068_native.png", seq_root / "exclaim_l2", (76, 84), 62, n_frames=16, twinkle=False)
    _gen_drift_svg_frames(GRAPHICS_ROOT / "props" / "p035" / "source.svg", seq_root / "check_l2", (80, 80), 62, n_frames=28, mode="pop")
    _gen_png_pop_frames(P5B1_PROPS_OUT / "p062_native.png", seq_root / "star_l3", (80, 80), 62, n_frames=24, twinkle=True)

    # Compact scaled copy of Blender swinging bell so m10_notify has crisp black margin above curious right eye
    bell_compact = seq_root / "m10_bell_compact"
    bell_compact.mkdir(parents=True, exist_ok=True)
    for bf in sorted((bl_dir / "m10_notify" / "l2_frames").glob("frame_*.png")):
        im = Image.open(bf).convert("RGBA")
        sc_w, sc_h = max(16, int(round(im.width * 0.62))), max(16, int(round(im.height * 0.62)))
        im.resize((sc_w, sc_h), Image.Resampling.LANCZOS).save(bell_compact / bf.name, format="PNG")

    # 6. Render 2 daily mini-scenes + 5 micro-reactions (30 FPS master + 12 FPS device preview + AAC audio)
    scene_defs: dict[str, dict[str, Any]] = {
        "s07_weather_rain": {
            "stem": "rain",
            "l2_dir": seq_root / "rain_cloud", "l2_hero": 14,
            "l2_anchor": (233, 104), "l2_enter": (340, 620), "l2_exit": (2350, 2650), "l2_cs": 340, "l2_slide": (0, -8),
            "l3_dir": seq_root / "cream_cloud", "l3_hero": 12,
            "l3_anchor": (316, 118), "l3_enter": (2480, 2760), "l3_exit": (3680, 3950), "l3_cs": 2480, "l3_slide": (12, -4),
        },
        "s09_alarm_wakeup": {
            "stem": "alm",
            "l2_dir": bl_dir / "s09_alarm_wakeup" / "l2_frames", "l2_hero": 18,
            "l2_anchor": (233, 344), "l2_enter": (400, 640), "l2_exit": (3050, 3350), "l2_cs": 400, "l2_slide": (0, 10),
            "l3_dir": seq_root / "sun_l3", "l3_hero": 12,
            "l3_anchor": (348, 120), "l3_enter": (2150, 2450), "l3_exit": (3520, 3820), "l3_cs": 2150, "l3_slide": (6, 8),
        },
        "m01_wake_ack": {
            "stem": "m01",
            "l2_dir": seq_root / "sparkle_l2", "l2_hero": 8,
            "l2_anchor": (344, 134), "l2_enter": (140, 300), "l2_exit": (940, 1120), "l2_cs": 140, "l2_slide": (4, -4),
            "l3_dir": None,
        },
        "m03_sneaky_wink": {
            "stem": "m03",
            "l2_dir": seq_root / "sparkle_l2", "l2_hero": 8,
            "l2_anchor": (344, 134), "l2_enter": (190, 310), "l2_exit": (640, 780), "l2_cs": 190, "l2_slide": (4, -4),
            "l3_dir": None,
        },
        "m05_shock": {
            "stem": "m05",
            "l2_dir": seq_root / "exclaim_l2", "l2_hero": 6,
            "l2_anchor": (368, 134), "l2_enter": (100, 200), "l2_exit": (680, 820), "l2_cs": 100, "l2_slide": (0, 8),
            "l3_dir": None,
        },
        "m09_task_success": {
            "stem": "m09",
            "l2_dir": seq_root / "check_l2", "l2_hero": 12,
            "l2_anchor": (340, 296), "l2_enter": (180, 360), "l2_exit": (1340, 1580), "l2_cs": 180, "l2_slide": (0, 6),
            "l3_dir": seq_root / "star_l3", "l3_hero": 10,
            "l3_anchor": (132, 134), "l3_enter": (340, 520), "l3_exit": (1300, 1520), "l3_cs": 340, "l3_slide": (-4, -6),
        },
        "m10_notify": {
            "stem": "m10",
            "l2_dir": bell_compact, "l2_hero": 6,
            "l2_anchor": (350, 114), "l2_enter": (100, 220), "l2_exit": (800, 960), "l2_cs": 100, "l2_slide": (4, -6),
            "l3_dir": None,
        },
    }

    scene_reports: list[dict[str, Any]] = []
    manifest_scenes: list[dict[str, Any]] = []
    micro_strips: list[Path] = []

    for sid in (*P5C_DAILY_SCENES, *P5C_MICRO_SCENES):
        tl = json.loads((GRAPHICS_ROOT / "scenes" / sid / "timeline.json").read_text(encoding="utf-8"))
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
                l3_exit_ms=cfg.get("l3_exit"), l3_clip_start_ms=cfg.get("l3_cs", 0), l3_slide_xy=cfg.get("l3_slide", (0, 6)),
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
                    l3_exit_ms=cfg.get("l3_exit"), l3_clip_start_ms=cfg.get("l3_cs", 0), l3_slide_xy=cfg.get("l3_slide", (0, 6)),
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
        sb_png = sheets_dir / f"storyboard_p5c_{sid}_466.png"
        _make_storyboard_strip(sid, tl, raw_30_comp, sb_png)
        if sid in P5C_MICRO_SCENES:
            micro_strips.append(sb_png)

        ring2_kib = round((l2_pack["bytes_per_frame"] + (l3_pack["bytes_per_frame"] if l3_pack else 0)) * 2 / 1024.0, 1)
        scene_reports.append({
            "scene_id": sid, "kind": "mini_scene" if sid.startswith("s") else "micro_reaction",
            "status": tl["status"], "duration_ms": tl["duration_ms"],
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

    # Combined 5-micro storyboard PNG
    m_imgs = [Image.open(p) for p in micro_strips]
    m_comb = Image.new("RGB", (max(s.width for s in m_imgs), sum(s.height + 10 for s in m_imgs) + 10), (8, 12, 16))
    ym = 10
    for s in m_imgs:
        m_comb.paste(s, (0, ym))
        ym += s.height + 10
    m_comb.save(sheets_dir / "storyboard_p5c_micro5_466.png", format="PNG")

    # 7. Render all 12 eye procedural animations (eye_only via real C++ DeskbotEyes SDF!)
    eye_records: list[tuple[str, dict[str, Any], Path]] = []
    eye_reports: list[dict[str, Any]] = []
    eye_12_mp4s: list[Path] = []
    dummy_l2 = {"w": 16, "h": 16, "crop_shift_xy": [0, 0]}
    for eid in P5C_EYE_ANIMS:
        tl = json.loads((GRAPHICS_ROOT / "scenes" / eid / "timeline.json").read_text(encoding="utf-8"))
        cue_sheet = mix_scene_stems(tl, foley_lib, aud_dir / eid)
        mix_wav = Path(cue_sheet["mix"]["file"])
        vids_e: dict[str, Any] = {}
        raw_30_e: Path | None = None
        for fps_tag, fps_val in (("master_30fps", 30), ("device_12fps", 12)):
            spec_txt, _nf, _c1, _c2 = _compile_scene_spec(
                tl, fps=fps_val,
                l2_pack=dummy_l2, l2_anchor=(233, 340), l2_enter_ms=(0, 1),
                l2_exit_ms=(0, 1), l2_clip_start_ms=0, l2_slide_xy=(0, 0),
                hide_props=True,
            )
            sp_p = raw_dir / f"{eid}_{fps_tag}.txt"
            sp_p.write_text(spec_txt, encoding="utf-8")
            raw_comp = raw_dir / f"{eid}_{fps_tag}.rgb24"
            subprocess.run([str(RUNNER), "--render-scene", str(sp_p), str(tmp_dummy), str(raw_comp)], check=True, stdout=subprocess.DEVNULL)
            mp4_p = vids_dir / f"{eid}_{fps_val}fps.mp4"
            vids_e[fps_tag] = _encode_rgb24_with_audio_mp4(raw_comp, mix_wav, 466, 466, fps_val, mp4_p)
            if fps_val == 30:
                raw_30_e = raw_comp
            else:
                eye_12_mp4s.append(mp4_p)
        assert raw_30_e is not None
        eye_records.append((eid, tl, raw_30_e))
        eye_reports.append({
            "scene_id": eid, "kind": "eye_procedural", "status": tl["status"],
            "duration_ms": tl["duration_ms"], "audio_mix": cue_sheet["mix"], "videos": vids_e,
        })

    _make_eyes12_sheet(eye_records, sheets_dir / "storyboard_p5c_eyes12_466.png")

    # Concatenate 12 eye animations into one handy 12 FPS review reel!
    concat_txt = raw_dir / "eyes12_concat.txt"
    concat_txt.write_text("\n".join(f"file '{p}'" for p in eye_12_mp4s) + "\n", encoding="utf-8")
    reel_mp4 = vids_dir / "p5c_eyes12_reel_12fps.mp4"
    subprocess.run(
        ["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", str(concat_txt), "-c", "copy", "-movflags", "+faststart", str(reel_mp4)],
        check=True,
    )

    # 8. Write P5-C staging manifest + SHA256SUMS
    (pack_dir / "manifest.json").write_text(json.dumps({
        "schema_version": 1, "pack_revision": "p5c-daily-companion-v1", "format": "NGA1+NGP1",
        "psram_reserve_kib": 160, "psram_dma_direct": False, "scenes": manifest_scenes,
    }, indent=2) + "\n", encoding="utf-8")
    sums = [f"{_sha256_file(p)}  {p.name}" for p in sorted(pack_dir.iterdir()) if p.is_file() and p.name != "SHA256SUMS"]
    (pack_dir / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")

    tmp_dummy.unlink(missing_ok=True)
    summary = {
        "ok": True, "milestone": "P5-C",
        "alpha_fixture_log": alpha_log,
        "props_count": len(prop_results),
        "foley_clips_authored": len(foley_lib),
        "timelines_authored": len(written_tls),
        "eyes12_reel_mp4": str(reel_mp4),
        "props_summary": [
            {k: p[k] for k in ("id", "slug", "category", "source_type", "w", "h", "bin_bytes", "bin_sha256", "eye_occ_pct", "edge_opaque_px", "qa_ok", "psram_ring2_kib")}
            for p in prop_results
        ],
        "scenes": scene_reports,
        "eye_animations": eye_reports,
    }
    (out_dir / "p5c_report_metrics.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return summary
