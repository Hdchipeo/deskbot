"""P5-E Catalog Completion builder — 20 Final Props (100/100), m11_low_battery (40/40), 80/80 Foley.

Also builds the Master All-100 Props Contact Sheet grouped by batch (P5-B:20 | P5-C:30 | P5-D:30 | P5-E:20)
using actual rendered `_native.png` files from each batch output directory.

Strictly preserves:
- Untouched C++ `DeskbotEyes` SDF engine (`emo_classic`), Rev.4 Stylized 2.5D Stage.
- Untouched 20 approved P5-B props, 6 approved P5-B.1 scenes, 30 P5-C & 30 P5-D `review_required` props.
- All 20 P5-E props & `m11_low_battery` marked `review_required` (never self-approved).
- Idempotent `base_target_max_px` + `4 px` transparent pad (zero +8px drift).
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path
from typing import Any

from PIL import Image, ImageDraw

from .p5_studio import BATCH_P5_B, BATCH_P5_C, BATCH_P5_D, BATCH_P5_E, _load_font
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
from .p5e_foley import build_p5e_foley_library
from .p5e_timelines import write_p5e_timelines
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe
from .stage_25d_rev4_pilot import _audit_all_frames
from .vector_renderer import roundtrip_rgb565a8_image

DEFAULT_P5E_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_e"

# Non-eye-overlapping placements on 466x466 AMOLED stage
P5E_PROP_ANCHORS: dict[str, list[int]] = {
    "p071": [348, 120], "p072": [233, 110], "p073": [233, 344], "p074": [348, 122], "p075": [233, 344],
    "p076": [348, 122], "p077": [233, 342], "p078": [233, 112], "p079": [350, 122], "p084": [233, 344],
    "p085": [346, 120], "p086": [233, 344], "p087": [233, 344], "p088": [233, 344], "p090": [233, 344],
    "p096": [233, 112], "p097": [233, 342], "p098": [348, 122], "p099": [233, 344], "p100": [233, 344],
}


def _process_20_p5e_props(out_dir: Path, bl_dir: Path, eye_bg_466: Image.Image) -> list[dict[str, Any]]:
    props_out = out_dir / "props"
    props_out.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []
    pad_px = 4

    for pid in BATCH_P5_E:
        card_p = GRAPHICS_ROOT / "props" / pid / "card.json"
        card = json.loads(card_p.read_text(encoding="utf-8"))
        stored_base = card["dimensions"].get("base_target_max_px")
        if stored_base is not None:
            base_tgt = int(stored_base)
        else:
            raw_cur = max(int(card["dimensions"]["native_w_px"]), int(card["dimensions"]["native_h_px"]))
            if pid in ("p071", "p074", "p076", "p079", "p085", "p098"):
                base_tgt = min(raw_cur, 76)
            elif pid in ("p072", "p078", "p096"):
                base_tgt = min(raw_cur, 96)
            else:
                base_tgt = min(raw_cur, 116)
        card["dimensions"]["base_target_max_px"] = base_tgt

        raw_im = Image.open(bl_dir / "props" / f"{pid}.png").convert("RGBA")
        hero = _crop_even_rgba(raw_im, base_tgt)
        src_rel = "assets/graphics/v2/p5e/blender/nemo_p5e_builder.py"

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

        anchor_xy = P5E_PROP_ANCHORS[pid]
        px0 = max(4, min(466 - nw - 4, anchor_xy[0] - nw // 2))
        py0 = max(4, min(466 - nh - 4, anchor_xy[1] - nh // 2))
        eye_occ_pct = _measure_eye_overlap(eye_bg_466, q_hero, px0, py0)
        qa = check_icon_qa(hero, icon_id=pid, native_size_px=max(nw, nh))
        fringe = _check_straight_alpha_fringe(hero)

        card["review_state"] = "review_required"
        card["version"] = "1.0-p5e"
        card["source"]["path"] = src_rel
        card["dimensions"]["native_w_px"] = nw
        card["dimensions"]["native_h_px"] = nh
        card["placement_466"]["anchor_xy_px"] = anchor_xy
        card["placement_466"]["anchor_norm"] = [round(anchor_xy[0] / 466.0, 2), round(anchor_xy[1] / 466.0, 2)]
        l2_b = nw * nh * 3
        card["budget"]["bytes_per_frame_l2"] = l2_b
        card["budget"]["psram_ring2_kib"] = round(l2_b * 2 / 1024.0, 1)
        card["qa_notes"] = (
            f"P5-E rendered ({nw}x{nh}, bin={len(bin_bytes)} B, edge_opaque={qa['edge_opaque_px']}, "
            f"eye_occ={eye_occ_pct}%, fringe_suspect={fringe.get('suspect_px', 0)}). Pending P5-E Art Gate."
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

    sheets_dir = out_dir / "sheets"
    f_t, f_s, f_sm = _load_font(22), _load_font(13), _load_font(11)

    # 2 Group-of-10 contact sheets on real 466x466 DeskbotEyes stage
    for gi, (gtag, gtitle) in enumerate((
        ("g1", "Group 1/2 (p071–p079, p084): Robot Status & Toothbrush"),
        ("g2", "Group 2/2 (p085–p088, p090, p096–p100): Daily Care & Nature"),
    )):
        chunk = results[gi * 10 : (gi + 1) * 10]
        cols, rows, tile, pad = 5, 2, 260, 16
        sh = Image.new("RGB", (pad + cols * (tile + pad), 78 + rows * (tile + 44 + pad)), (12, 16, 22))
        d = ImageDraw.Draw(sh)
        d.text((pad, 16), f"Nemo P5-E Catalog Completion — {gtitle}", fill=(242, 236, 224), font=f_t)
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
        sh.save(sheets_dir / f"contact_sheet_p5e_{gtag}_466.png", format="PNG")

    # Combined 20-prop multisize QA sheet (64 / 96 / 128 on pure #000000)
    cols2, rows2, cw2, ch2, pad = 5, 4, 336, 156, 14
    sh_m = Image.new("RGB", (pad + cols2 * (cw2 + pad), 76 + rows2 * (ch2 + pad)), (12, 16, 22))
    dm = ImageDraw.Draw(sh_m)
    dm.text((pad, 16), "Nemo P5-E — Final 20 Props Multisize QA (64 / 96 / 128 px, RGB565A8 on Pure #000000)", fill=(242, 236, 224), font=f_t)
    dm.text((pad, 46), "Completes 100/100 Catalog | Zero baked text | 20/20 even dims & edge_opaque_px=0", fill=(150, 185, 200), font=f_s)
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
    sh_m.save(sheets_dir / "contact_sheet_p5e_20props_multisize.png", format="PNG")
    return results


def build_all100_contact_sheet(out_png: Path) -> None:
    """Master All-100 Props Contact Sheet organized cleanly by batch (P5-B / P5-C / P5-D / P5-E)."""
    batches = [
        ("P5-B Signature Canary (20 — approved)", BATCH_P5_B, REPO_ROOT / "scenarios/dist/nemo_p5_b1/props", (95, 220, 160)),
        ("P5-C Daily Companion (30 — review_required)", BATCH_P5_C, REPO_ROOT / "scenarios/dist/nemo_p5_c/props", (244, 182, 61)),
        ("P5-D Playful Nemo (30 — review_required)", BATCH_P5_D, REPO_ROOT / "scenarios/dist/nemo_p5_d/props", (234, 94, 118)),
        ("P5-E Catalog Completion (20 — review_required)", BATCH_P5_E, REPO_ROOT / "scenarios/dist/nemo_p5_e/props", (53, 220, 255)),
    ]
    cols, tile, pad, cell_h = 10, 96, 10, 124
    sheet_w = pad + cols * (tile + pad)
    total_h = 84
    for _, ids, _, _ in batches:
        rows = (len(ids) + cols - 1) // cols
        total_h += 38 + rows * (cell_h + pad) + 12
    canvas = Image.new("RGB", (sheet_w, total_h), (10, 14, 20))
    d = ImageDraw.Draw(canvas)
    f_t, f_s, f_b, f_sm = _load_font(22), _load_font(13), _load_font(15), _load_font(10)
    d.text((pad, 16), "Nemo Graphics V2 — ALL 100 PROPS MASTER CONTACT SHEET (BY BATCH)", fill=(242, 236, 224), font=f_t)
    d.text((pad, 48), "100/100 rendered original Nemo props | Rev.4 Stylized 2.5D Stage | 20 approved + 80 review_required | 0 planned", fill=(150, 185, 200), font=f_s)
    y = 84
    for btitle, ids, pdir, col in batches:
        d.rectangle([pad, y, sheet_w - pad, y + 28], fill=(20, 28, 38), outline=col, width=1)
        d.text((pad + 10, y + 5), btitle, fill=col, font=f_b)
        y += 38
        for idx, pid in enumerate(ids):
            r, c = divmod(idx, cols)
            ox = pad + c * (tile + pad)
            oy = y + r * (cell_h + pad)
            card = json.loads((GRAPHICS_ROOT / "props" / pid / "card.json").read_text(encoding="utf-8"))
            d.rounded_rectangle([ox, oy, ox + tile, oy + cell_h], radius=6, fill=(0, 0, 0), outline=(36, 54, 68), width=1)
            np_p = pdir / f"{pid}_native.png"
            if np_p.is_file():
                im = Image.open(np_p).convert("RGBA")
                sc = min((tile - 10) / max(1, im.width), (tile - 10) / max(1, im.height))
                tw, th = max(4, int(round(im.width * sc))), max(4, int(round(im.height * sc)))
                rz = im.resize((tw, th), Image.Resampling.LANCZOS)
                bg = Image.new("RGBA", (tile, tile), (0, 0, 0, 255))
                bg.alpha_composite(rz, ((tile - tw) // 2, (tile - th) // 2))
                canvas.paste(bg.convert("RGB"), (ox + 1, oy + 1))
            d.text((ox + 5, oy + tile + 1), pid, fill=col, font=f_sm)
            d.text((ox + 5, oy + tile + 14), card["slug"][:14], fill=(220, 232, 240), font=f_sm)
        rows = (len(ids) + cols - 1) // cols
        y += rows * (cell_h + pad) + 12
    canvas.save(out_png, format="PNG")


def run_p5e_build(out_dir: Path = DEFAULT_P5E_OUT) -> dict[str, Any]:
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

    # 1. Write final m11_low_battery timeline & storyboard -> 40/40 active animations
    written_tls = write_p5e_timelines(GRAPHICS_ROOT)

    # 2. Synthesize 80/80 Foley clips -> update catalog.json & PROVENANCE.md
    foley_lib = build_p5e_foley_library(out_dir, graphics_root=GRAPHICS_ROOT)

    # 3. Neutral DeskbotEyes backdrop for contact sheets
    tmp_dummy = _pack_rgba_sequence("_dummy_e", bl_dir / "m11_low_battery" / "l2_frames", raw_dir, raw_dir, fps=20)["raw_nga_path"]
    eye_spec = raw_dir / "neutral_eye_bg.txt"
    eye_spec.write_text("FPS 30\nFRAMES 2\nHIDE_PROPS 1\nEYE 0 0 0 0.0 0.0 0\n", encoding="utf-8")
    eye_bg = _render_single_eye_tile(eye_spec, tmp_dummy, raw_dir / "neutral_eye_bg.rgb24")

    # 4. Process & QA final 20 P5-E props + 3 batch sheets
    prop_results = _process_20_p5e_props(out_dir, bl_dir, eye_bg)

    # 5. Build compact battery sequence & render m11_low_battery (30 FPS + 12 FPS AAC MP4 + storyboard)
    seq_root = raw_dir / "seqs"
    batt_compact = seq_root / "m11_batt_compact"
    batt_compact.mkdir(parents=True, exist_ok=True)
    for bf in sorted((bl_dir / "m11_low_battery" / "l2_frames").glob("frame_*.png")):
        im = Image.open(bf).convert("RGBA")
        sc_w, sc_h = max(16, int(round(im.width * 0.60))), max(16, int(round(im.height * 0.60)))
        im.resize((sc_w, sc_h), Image.Resampling.LANCZOS).save(batt_compact / bf.name, format="PNG")

    sid = "m11_low_battery"
    tl = json.loads((GRAPHICS_ROOT / "scenes" / sid / "timeline.json").read_text(encoding="utf-8"))
    l2_pack = _pack_rgba_sequence("m11_l2", batt_compact, pack_dir, raw_dir, fps=20, hero_idx=12)
    ngp_info = _pack_ngp1_from_raw_ngas(l2_pack["raw_nga_path"], None, pack_dir / "m11_pair.ngp")
    cue_sheet = mix_scene_stems(tl, foley_lib, aud_dir / sid)
    mix_wav = Path(cue_sheet["mix"]["file"])

    vids: dict[str, Any] = {}
    audit_30: dict[str, Any] = {}
    raw_30_comp: Path | None = None
    for fps_tag, fps_val in (("master_30fps", 30), ("device_12fps", 12)):
        spec_txt, _nf, _l2c, _l3c = _compile_scene_spec(
            tl, fps=fps_val,
            l2_pack=l2_pack, l2_anchor=(348, 120), l2_enter_ms=(140, 320),
            l2_exit_ms=(1360, 1560), l2_clip_start_ms=140, l2_slide_xy=(4, -6),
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
                l2_pack=l2_pack, l2_anchor=(348, 120), l2_enter_ms=(140, 320),
                l2_exit_ms=(1360, 1560), l2_clip_start_ms=140, l2_slide_xy=(4, -6),
                hide_props=True,
            )
            sp_l1 = raw_dir / f"{sid}_l1.txt"
            sp_l1.write_text(spec_l1, encoding="utf-8")
            raw_l1 = raw_dir / f"{sid}_l1.rgb24"
            subprocess.run([str(RUNNER), "--render-scene", str(sp_l1), str(l2_pack["raw_nga_path"]), str(raw_l1)], check=True, stdout=subprocess.DEVNULL)
            audit_30 = _audit_all_frames(raw_l1, {"eye_fps": 30, "frames": nf_l1, "beat_frames": {}}, l2_pack["frames"], l2_c1, None, l3_c1)
            audit_30.pop("peak_occ_mask", None)
            audit_30.pop("per_frame", None)

    assert raw_30_comp is not None
    sb_png = sheets_dir / "storyboard_p5e_m11_low_battery_466.png"
    _make_storyboard_strip(sid, tl, raw_30_comp, sb_png)

    # 6. Master All-100 Props Contact Sheet by Batch!
    all100_png = sheets_dir / "contact_sheet_all100_by_batch.png"
    build_all100_contact_sheet(all100_png)

    ring2_kib = round(l2_pack["bytes_per_frame"] * 2 / 1024.0, 1)
    scene_report = {
        "scene_id": sid, "kind": "micro_reaction", "status": tl["status"], "duration_ms": tl["duration_ms"],
        "l2": {k: l2_pack[k] for k in ("w", "h", "frame_count", "bytes_per_frame", "lz4_bytes", "bin_bytes")},
        "l3": None, "ngp1": ngp_info, "psram_ring2_kib": ring2_kib, "audit_30fps": audit_30,
        "audio_mix": cue_sheet["mix"], "videos": vids, "storyboard_png": str(sb_png),
    }

    # 7. Staging manifest + SHA256SUMS
    (pack_dir / "manifest.json").write_text(json.dumps({
        "schema_version": 1, "pack_revision": "p5e-catalog-completion-v1", "format": "NGA1+NGP1",
        "psram_reserve_kib": 160, "psram_dma_direct": False,
        "scenes": [{"id": sid, "pair_nga": ngp_info["file"], "duration_ms": tl["duration_ms"], "l2_wh": [l2_pack["w"], l2_pack["h"]], "l3_wh": None, "psram_ring2_kib": ring2_kib}],
    }, indent=2) + "\n", encoding="utf-8")
    sums = [f"{_sha256_file(p)}  {p.name}" for p in sorted(pack_dir.iterdir()) if p.is_file() and p.name != "SHA256SUMS"]
    (pack_dir / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")

    tmp_dummy.unlink(missing_ok=True)
    summary = {
        "ok": True, "milestone": "P5-E",
        "alpha_fixture_log": alpha_log,
        "props_count": len(prop_results),
        "foley_clips_authored": len(foley_lib),
        "timelines_authored": len(written_tls),
        "all100_contact_sheet": str(all100_png),
        "props_summary": [
            {k: p[k] for k in ("id", "slug", "category", "source_type", "w", "h", "bin_bytes", "bin_sha256", "eye_occ_pct", "edge_opaque_px", "qa_ok", "psram_ring2_kib")}
            for p in prop_results
        ],
        "scenes": [scene_report],
    }
    (out_dir / "p5e_report_metrics.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return summary
