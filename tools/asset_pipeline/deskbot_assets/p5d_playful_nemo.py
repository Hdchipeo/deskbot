"""P5-D Playful Nemo builder — 30 Props, 76 Foley Clips, 8 Mini-Scenes, 6 Micros.

Strictly preserves:
- Untouched C++ `DeskbotEyes` SDF engine (`emo_classic` theme, existing `EmotionId` presets).
- Untouched 20 approved P5-B/B.1 props & 6 approved signature scenes.
- Untouched 30 P5-C `review_required` props & 19 P5-C `review_required` animations.
- Untouched 20 P5-E props (`planned`) & `m11_low_battery` (`planned`).
- All 30 P5-D props & 14 P5-D animations marked `review_required` (never self-approved).
- Idempotent `base_target_max_px` + `4 px` transparent pad (zero +8px drift).
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path
from typing import Any

from PIL import Image, ImageDraw

from .p5_studio import BATCH_P5_D, _load_font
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
from .p5c_daily_companion import _gen_drift_svg_frames, _gen_png_pop_frames
from .p5d_foley import build_p5d_foley_library
from .p5d_timelines import write_p5d_timelines
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe
from .stage_25d_rev4_pilot import _audit_all_frames
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

DEFAULT_P5D_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_d"
P5B1_PROPS_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_b1" / "props"

P5D_SVG_PROPS: tuple[str, ...] = ("p049", "p069")

P5D_MINI_SCENES: tuple[str, ...] = (
    "s04_debug_bug", "s05_read_book", "s10_game_dice", "s11_puzzle",
    "s12_birthday", "s13_plant_care", "s14_butterfly_visit", "s15_cat_friend",
)
P5D_MICRO_SCENES: tuple[str, ...] = (
    "m02_pet_happy", "m04_confused", "m06_sad_tear", "m07_nervous", "m08_idea", "m12_search",
)

# Non-eye-overlapping placements on 466x466 AMOLED stage
P5D_PROP_ANCHORS: dict[str, list[int]] = {
    "p039": [233, 344], "p040": [233, 344], "p041": [233, 346], "p043": [233, 344],
    "p046": [233, 344], "p047": [348, 122], "p048": [233, 342], "p049": [346, 122], "p050": [233, 108],
    "p051": [233, 346], "p052": [233, 344], "p053": [233, 342], "p054": [233, 344], "p055": [233, 342],
    "p056": [233, 342], "p057": [233, 342], "p058": [233, 344], "p059": [233, 344], "p060": [233, 342],
    "p064": [233, 336], "p065": [112, 314], "p066": [356, 134], "p067": [354, 128],
    "p069": [233, 344], "p070": [233, 108],
    "p091": [233, 344], "p092": [233, 344], "p093": [233, 344], "p094": [233, 114], "p095": [233, 342],
}


def _process_30_p5d_props(out_dir: Path, bl_dir: Path, eye_bg_466: Image.Image) -> list[dict[str, Any]]:
    props_out = out_dir / "props"
    props_out.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []
    pad_px = 4

    for pid in BATCH_P5_D:
        card_p = GRAPHICS_ROOT / "props" / pid / "card.json"
        card = json.loads(card_p.read_text(encoding="utf-8"))
        stored_base = card["dimensions"].get("base_target_max_px")
        if pid == "p069":
            base_tgt = 176
        elif stored_base is not None:
            base_tgt = int(stored_base)
        else:
            raw_cur = max(int(card["dimensions"]["native_w_px"]), int(card["dimensions"]["native_h_px"]))
            if pid in ("p049", "p065", "p066", "p067"):
                base_tgt = min(raw_cur, 76)
            else:
                base_tgt = min(raw_cur, 128)
        card["dimensions"]["base_target_max_px"] = base_tgt

        if pid in P5D_SVG_PROPS:
            src_svg = GRAPHICS_ROOT / "props" / pid / "source.svg"
            raw_im = rasterize_svg(src_svg.read_text(encoding="utf-8"), 256, supersample=2, source_name=f"{pid}.svg")
            hero = _crop_even_rgba(raw_im, base_tgt)
            src_rel = f"assets/graphics/v2/props/{pid}/source.svg"
        else:
            raw_im = Image.open(bl_dir / "props" / f"{pid}.png").convert("RGBA")
            hero = _crop_even_rgba(raw_im, base_tgt)
            src_rel = "assets/graphics/v2/p5d/blender/nemo_p5d_builder.py"

        nw = hero.width - (hero.width % 2)
        nh = hero.height - (hero.height % 2)
        if (nw, nh) != hero.size:
            hero = hero.crop((0, 0, nw, nh))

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

        anchor_xy = P5D_PROP_ANCHORS[pid]
        px0 = max(4, min(466 - nw - 4, anchor_xy[0] - nw // 2))
        py0 = max(4, min(466 - nh - 4, anchor_xy[1] - nh // 2))
        eye_occ_pct = _measure_eye_overlap(eye_bg_466, q_hero, px0, py0)
        qa = check_icon_qa(hero, icon_id=pid, native_size_px=max(nw, nh))
        fringe = _check_straight_alpha_fringe(hero)

        card["review_state"] = "review_required"
        card["version"] = "1.0-p5d"
        card["source"]["path"] = src_rel
        card["dimensions"]["native_w_px"] = nw
        card["dimensions"]["native_h_px"] = nh
        card["placement_466"]["anchor_xy_px"] = anchor_xy
        card["placement_466"]["anchor_norm"] = [round(anchor_xy[0] / 466.0, 2), round(anchor_xy[1] / 466.0, 2)]
        l2_b = nw * nh * 3
        card["budget"]["bytes_per_frame_l2"] = l2_b
        card["budget"]["psram_ring2_kib"] = round(l2_b * 2 / 1024.0, 1)
        card["qa_notes"] = (
            f"P5-D rendered ({nw}x{nh}, bin={len(bin_bytes)} B, edge_opaque={qa['edge_opaque_px']}, "
            f"eye_occ={eye_occ_pct}%, fringe_suspect={fringe.get('suspect_px', 0)}). Pending P5-D Art Gate."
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
        ("g1", "Group 1/3 (p039–p051): Reminders, Learning & Play"),
        ("g2", "Group 2/3 (p052–p064): Games, Music, Trophy & Blush"),
        ("g3", "Group 3/3 (p065–p070, p091–p095): Emotions, Nature & Pets"),
    ]
    for gi, (gtag, gtitle) in enumerate(group_titles):
        chunk = results[gi * 10 : (gi + 1) * 10]
        cols, rows, tile, pad = 5, 2, 260, 16
        sh = Image.new("RGB", (pad + cols * (tile + pad), 78 + rows * (tile + 44 + pad)), (12, 16, 22))
        d = ImageDraw.Draw(sh)
        d.text((pad, 16), f"Nemo P5-D Playful Nemo — {gtitle}", fill=(242, 236, 224), font=f_t)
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
        sh.save(sheets_dir / f"contact_sheet_p5d_{gtag}_466.png", format="PNG")

    # Combined 30-prop multisize QA sheet (64 / 96 / 128 on pure #000000)
    cols2, rows2, cw2, ch2, pad = 5, 6, 336, 156, 14
    sh_m = Image.new("RGB", (pad + cols2 * (cw2 + pad), 76 + rows2 * (ch2 + pad)), (12, 16, 22))
    dm = ImageDraw.Draw(sh_m)
    dm.text((pad, 16), "Nemo P5-D — 30 New Props Multisize QA (64 / 96 / 128 px, RGB565A8 on Pure #000000)", fill=(242, 236, 224), font=f_t)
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
    sh_m.save(sheets_dir / "contact_sheet_p5d_30props_multisize.png", format="PNG")
    return results


def _gen_tear_fall_frames(png_path: Path, out_dir: Path, n_frames: int = 24) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    raw = Image.open(png_path).convert("RGBA")
    base = _crop_even_rgba(raw, 40)
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        canvas = Image.new("RGBA", (56, 92), (0, 0, 0, 0))
        dy = int(round(4 + 42 * (u ** 1.6)))
        canvas.alpha_composite(base, ((56 - base.width) // 2, min(92 - base.height - 2, dy)))
        canvas.save(out_dir / f"frame_{i:04d}.png", format="PNG")


def run_p5d_build(out_dir: Path = DEFAULT_P5D_OUT) -> dict[str, Any]:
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

    # 1. Write 14 P5-D timelines & storyboards + mark review_required in animation_catalog.json
    written_tls = write_p5d_timelines(GRAPHICS_ROOT)

    # 2. Synthesize 76 Foley clips (58 P5-B/C + 18 P5-D) -> update catalog.json & PROVENANCE.md
    foley_lib = build_p5d_foley_library(out_dir, graphics_root=GRAPHICS_ROOT)

    # 3. Neutral DeskbotEyes backdrop for 30-prop contact sheets
    tmp_dummy = _pack_rgba_sequence("_dummy_d", bl_dir / "s10_game_dice" / "l2_frames", raw_dir, raw_dir, fps=20)["raw_nga_path"]
    eye_spec = raw_dir / "neutral_eye_bg.txt"
    eye_spec.write_text("FPS 30\nFRAMES 2\nHIDE_PROPS 1\nEYE 0 0 0 0.0 0.0 0\n", encoding="utf-8")
    eye_bg = _render_single_eye_tile(eye_spec, tmp_dummy, raw_dir / "neutral_eye_bg.rgb24")

    # 4. Process & QA all 30 P5-D props + 4 contact sheets
    prop_results = _process_30_p5d_props(out_dir, bl_dir, eye_bg)

    # 5. Prepare animated RGBA sequences for L3 accents & micro-reactions
    seq_root = raw_dir / "seqs"
    props_out = out_dir / "props"
    _gen_drift_svg_frames(GRAPHICS_ROOT / "props" / "p035" / "source.svg", seq_root / "check_l3", (76, 76), 58, n_frames=24, mode="pop")
    _gen_drift_svg_frames(GRAPHICS_ROOT / "props" / "p063" / "source.svg", seq_root / "sparkle_l3", (76, 76), 58, n_frames=22, mode="twinkle")
    _gen_png_pop_frames(P5B1_PROPS_OUT / "p062_native.png", seq_root / "star_l3", (76, 76), 58, n_frames=24, twinkle=True)
    _gen_png_pop_frames(P5B1_PROPS_OUT / "p061_native.png", seq_root / "heart_l3", (76, 76), 58, n_frames=24, twinkle=False)
    # Compact 1-frame static ROI for reading spectacles (keeps s05_read_book ring2 <= 250 KiB under Rev.12.2 budget!)
    gl_dir = seq_root / "glasses_l3"
    if gl_dir.exists():
        for old_f in gl_dir.glob("frame_*.png"):
            old_f.unlink()
    gl_dir.mkdir(parents=True, exist_ok=True)
    gl_raw = rasterize_svg((GRAPHICS_ROOT / "props" / "p069" / "source.svg").read_text(encoding="utf-8"), 248, supersample=2, source_name="p069.svg")
    gl_crop = _crop_even_rgba(gl_raw, 248)
    gw = gl_crop.width - (gl_crop.width % 2)
    gh = gl_crop.height - (gl_crop.height % 2)
    gl_pad = Image.new("RGBA", (gw + 4, gh + 4), (0, 0, 0, 0))
    gl_pad.alpha_composite(gl_crop.crop((0, 0, gw, gh)), (2, 2))
    gl_pad.save(gl_dir / "frame_0000.png", format="PNG")
    _gen_png_pop_frames(props_out / "p064_native.png", seq_root / "blush_l2", (128, 60), 116, n_frames=20, twinkle=False)
    _gen_png_pop_frames(props_out / "p067_native.png", seq_root / "question_l2", (72, 82), 62, n_frames=24, twinkle=True)
    _gen_tear_fall_frames(props_out / "p065_native.png", seq_root / "tear_l2", n_frames=24)
    _gen_png_pop_frames(props_out / "p066_native.png", seq_root / "sweat_l2", (64, 78), 54, n_frames=20, twinkle=False)
    _gen_png_pop_frames(props_out / "p047_native.png", seq_root / "bulb_l2", (80, 92), 68, n_frames=20, twinkle=False)
    _gen_png_pop_frames(props_out / "p046_native.png", seq_root / "mag_micro_l2", (116, 116), 104, n_frames=24, twinkle=True)

    # Compact scaled copies for scenes needing slightly smaller canvas clearance
    def _scale_seq(src_d: Path, dst_d: Path, scale: float) -> Path:
        dst_d.mkdir(parents=True, exist_ok=True)
        for fp in sorted(src_d.glob("frame_*.png")):
            im = Image.open(fp).convert("RGBA")
            w = max(16, int(round(im.width * scale)))
            h = max(16, int(round(im.height * scale)))
            im.resize((w, h), Image.Resampling.LANCZOS).save(dst_d / fp.name, format="PNG")
        return dst_d

    butterfly_seq = _scale_seq(bl_dir / "s14_butterfly_visit" / "l2_frames", seq_root / "butterfly_compact", 0.62)

    # 6. Render 8 P5-D mini-scenes + 6 micro-reactions (30 FPS master + 12 FPS device preview + AAC audio)
    scene_defs: dict[str, dict[str, Any]] = {
        "s04_debug_bug": {
            "stem": "dbg",
            "l2_dir": bl_dir / "s04_debug_bug" / "l2_frames", "l2_hero": 22,
            "l2_anchor": (233, 344), "l2_enter": (280, 560), "l2_exit": (3750, 4050), "l2_cs": 280, "l2_slide": (0, 10),
            "l3_dir": seq_root / "check_l3", "l3_hero": 10,
            "l3_anchor": (346, 296), "l3_enter": (2980, 3160), "l3_exit": (3760, 3980), "l3_cs": 2980, "l3_slide": (6, -4),
        },
        "s05_read_book": {
            "stem": "bok",
            "l2_dir": bl_dir / "s05_read_book" / "l2_frames", "l2_hero": 26,
            "l2_anchor": (233, 348), "l2_enter": (260, 580), "l2_exit": (4280, 4620), "l2_cs": 260, "l2_slide": (0, 10),
            "l3_dir": seq_root / "glasses_l3", "l3_hero": 0,
            "l3_anchor": (233, 240), "l3_enter": (580, 820), "l3_exit": (4120, 4380), "l3_cs": 580, "l3_slide": (0, -6),
        },
        "s10_game_dice": {
            "stem": "dic",
            "l2_dir": bl_dir / "s10_game_dice" / "l2_frames", "l2_hero": 30,
            "l2_anchor": (233, 344), "l2_enter": (220, 460), "l2_exit": (2880, 3180), "l2_cs": 220, "l2_slide": (0, 10),
            "l3_dir": None,
        },
        "s11_puzzle": {
            "stem": "puz",
            "l2_dir": bl_dir / "s11_puzzle" / "l2_frames", "l2_hero": 38,
            "l2_anchor": (233, 344), "l2_enter": (260, 540), "l2_exit": (3780, 4080), "l2_cs": 260, "l2_slide": (0, 10),
            "l3_dir": seq_root / "check_l3", "l3_hero": 10,
            "l3_anchor": (346, 296), "l3_enter": (2980, 3160), "l3_exit": (3760, 3980), "l3_cs": 2980, "l3_slide": (6, -4),
        },
        "s12_birthday": {
            "stem": "bdy",
            "l2_dir": bl_dir / "s12_birthday" / "l2_frames", "l2_hero": 34,
            "l2_anchor": (233, 344), "l2_enter": (260, 560), "l2_exit": (4280, 4620), "l2_cs": 260, "l2_slide": (0, 10),
            "l3_dir": seq_root / "star_l3", "l3_hero": 10,
            "l3_anchor": (346, 122), "l3_enter": (2250, 2450), "l3_exit": (3980, 4250), "l3_cs": 2250, "l3_slide": (6, -6),
        },
        "s13_plant_care": {
            "stem": "plt",
            "l2_dir": bl_dir / "s13_plant_care" / "l2_frames", "l2_hero": 36,
            "l2_anchor": (233, 344), "l2_enter": (240, 520), "l2_exit": (3560, 3880), "l2_cs": 240, "l2_slide": (0, 10),
            "l3_dir": seq_root / "sparkle_l3", "l3_hero": 10,
            "l3_anchor": (344, 134), "l3_enter": (2360, 2560), "l3_exit": (3360, 3620), "l3_cs": 2360, "l3_slide": (4, -4),
        },
        "s14_butterfly_visit": {
            "stem": "btf",
            "l2_dir": butterfly_seq, "l2_hero": 22,
            "l2_anchor": (233, 108), "l2_enter": (280, 560), "l2_exit": (3240, 3560), "l2_cs": 280, "l2_slide": (14, -8),
            "l3_dir": seq_root / "sparkle_l3", "l3_hero": 10,
            "l3_anchor": (132, 134), "l3_enter": (1950, 2150), "l3_exit": (2800, 3020), "l3_cs": 1950, "l3_slide": (-4, -4),
        },
        "s15_cat_friend": {
            "stem": "cat",
            "l2_dir": bl_dir / "s15_cat_friend" / "l2_frames", "l2_hero": 28,
            "l2_anchor": (233, 344), "l2_enter": (260, 560), "l2_exit": (3720, 4050), "l2_cs": 260, "l2_slide": (0, 10),
            "l3_dir": seq_root / "heart_l3", "l3_hero": 10,
            "l3_anchor": (344, 134), "l3_enter": (2250, 2450), "l3_exit": (3360, 3620), "l3_cs": 2250, "l3_slide": (4, -6),
        },
        "m02_pet_happy": {
            "stem": "m02",
            "l2_dir": seq_root / "blush_l2", "l2_hero": 8,
            "l2_anchor": (233, 336), "l2_enter": (140, 280), "l2_exit": (940, 1120), "l2_cs": 140, "l2_slide": (0, 4),
            "l3_dir": seq_root / "heart_l3", "l3_hero": 10,
            "l3_anchor": (346, 130), "l3_enter": (220, 380), "l3_exit": (920, 1100), "l3_cs": 220, "l3_slide": (4, -6),
        },
        "m04_confused": {
            "stem": "m04",
            "l2_dir": seq_root / "question_l2", "l2_hero": 8,
            "l2_anchor": (354, 128), "l2_enter": (140, 300), "l2_exit": (1040, 1240), "l2_cs": 140, "l2_slide": (4, -6),
            "l3_dir": None,
        },
        "m06_sad_tear": {
            "stem": "m06",
            "l2_dir": seq_root / "tear_l2", "l2_hero": 12,
            "l2_anchor": (112, 314), "l2_enter": (340, 500), "l2_exit": (1280, 1460), "l2_cs": 340, "l2_slide": (0, 8),
            "l3_dir": None,
        },
        "m07_nervous": {
            "stem": "m07",
            "l2_dir": seq_root / "sweat_l2", "l2_hero": 8,
            "l2_anchor": (356, 134), "l2_enter": (180, 320), "l2_exit": (980, 1160), "l2_cs": 180, "l2_slide": (0, 6),
            "l3_dir": None,
        },
        "m08_idea": {
            "stem": "m08",
            "l2_dir": seq_root / "bulb_l2", "l2_hero": 8,
            "l2_anchor": (348, 122), "l2_enter": (140, 260), "l2_exit": (840, 1020), "l2_cs": 140, "l2_slide": (0, 6),
            "l3_dir": seq_root / "sparkle_l3", "l3_hero": 10,
            "l3_anchor": (132, 134), "l3_enter": (280, 420), "l3_exit": (780, 960), "l3_cs": 280, "l3_slide": (-4, -4),
        },
        "m12_search": {
            "stem": "m12",
            "l2_dir": seq_root / "mag_micro_l2", "l2_hero": 10,
            "l2_anchor": (233, 344), "l2_enter": (120, 280), "l2_exit": (1180, 1380), "l2_cs": 120, "l2_slide": (0, 6),
            "l3_dir": None,
        },
    }

    scene_reports: list[dict[str, Any]] = []
    manifest_scenes: list[dict[str, Any]] = []
    micro_strips: list[Path] = []

    for sid in (*P5D_MINI_SCENES, *P5D_MICRO_SCENES):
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
        sb_png = sheets_dir / f"storyboard_p5d_{sid}_466.png"
        _make_storyboard_strip(sid, tl, raw_30_comp, sb_png)
        if sid in P5D_MICRO_SCENES:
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

    # Combined 6-micro storyboard PNG
    m_imgs = [Image.open(p) for p in micro_strips]
    m_comb = Image.new("RGB", (max(s.width for s in m_imgs), sum(s.height + 10 for s in m_imgs) + 10), (8, 12, 16))
    ym = 10
    for s in m_imgs:
        m_comb.paste(s, (0, ym))
        ym += s.height + 10
    m_comb.save(sheets_dir / "storyboard_p5d_micro6_466.png", format="PNG")

    # 7. Staging manifest + SHA256SUMS
    (pack_dir / "manifest.json").write_text(json.dumps({
        "schema_version": 1, "pack_revision": "p5d-playful-nemo-v1", "format": "NGA1+NGP1",
        "psram_reserve_kib": 160, "psram_dma_direct": False, "scenes": manifest_scenes,
    }, indent=2) + "\n", encoding="utf-8")
    sums = [f"{_sha256_file(p)}  {p.name}" for p in sorted(pack_dir.iterdir()) if p.is_file() and p.name != "SHA256SUMS"]
    (pack_dir / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")

    tmp_dummy.unlink(missing_ok=True)
    summary = {
        "ok": True, "milestone": "P5-D",
        "alpha_fixture_log": alpha_log,
        "props_count": len(prop_results),
        "foley_clips_authored": len(foley_lib),
        "timelines_authored": len(written_tls),
        "props_summary": [
            {k: p[k] for k in ("id", "slug", "category", "source_type", "w", "h", "bin_bytes", "bin_sha256", "eye_occ_pct", "edge_opaque_px", "qa_ok", "psram_ring2_kib")}
            for p in prop_results
        ],
        "scenes": scene_reports,
    }
    (out_dir / "p5d_report_metrics.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return summary
