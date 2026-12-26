"""P5-B Signature Canary builder — 20 Props, 6 Scenes (30/12 FPS w/ Foley), Packs & Storyboards.

CRITICAL:
- NEVER redesigns Nemo eyes. Renders ALL 6 scene videos (30 FPS master & 12 FPS device preview)
  and ALL 466x466 stage tiles through the real C++ LVGL 9.5 + DeskbotEyes SDF binary
  (`host_lvgl_rework_runner`, `emo_classic` theme, existing `EmotionId` presets).
- Keeps `assets/graphics/v2/catalog.json` untouched.
- Marks 16 newly rendered P5-B props & 3 new canary scenes as `review_required` (never self-approved).
- Leaves remaining 80 props (`P5-C/D/E`) strictly `planned`.
"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import struct
import subprocess
import zipfile
import zlib
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

from .clip_packer import (
    NGA1_FLAG_RAW_SEQUENTIAL,
    NGA1_FRAME_FLAG_RAW,
    lz4_block_compress,
    lz4_block_decompress,
    pack_nga1,
    pack_nga1_raw_payloads,
    verify_nga1,
)
from .p5_studio import BATCH_P5_B, _load_font
from .p5b_foley import build_p5b_foley_library, mix_scene_stems
from .qa_graphics import check_icon_qa
from .rework_expressive_2d import _ensure_runner, _run_alpha_fixture
from .stage_25d_pilot import _check_straight_alpha_fringe
from .stage_25d_rev4_pilot import _audit_all_frames, _crop_union_sequence
from .vector_renderer import rasterize_svg, roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]
GRAPHICS_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
REV4_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_stage_rev4"
REV4_BLENDER = REV4_OUT / "blender_renders"
REV4_PNG = REV4_OUT / "review" / "png"
RUNNER = REPO_ROOT / "scenarios" / "dist" / "nemo_graphics_v2_rework" / "bin" / "host_lvgl_rework_runner"
DEFAULT_P5B_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_b"

SVG_PROPS: tuple[str, ...] = ("p014", "p021", "p035", "p063", "p080")
APPROVED_REV4_PROPS: frozenset[str] = frozenset({"p001", "p044", "p045", "p089"})
SIGNATURE_SCENES: tuple[str, ...] = (
    "s01_morning_coffee",
    "s06_sketch",
    "s17_workout",
    "s03_coding",
    "s08_bedtime",
    "s02_drink_water",
)

# Exact existing EmotionId mapping (components/deskbot_eyes/include/deskbot_eyes_types.h)
EMOTION_MAP: dict[str, int] = {
    "neutral": 0,
    "happy": 1,
    "laughing": 2,
    "funny": 3,
    "sad": 4,
    "angry": 5,
    "crying": 6,
    "loving": 7,
    "embarrassed": 8,
    "surprise": 9,
    "surprised": 9,
    "shock": 10,
    "shocked": 10,
    "focused": 11,
    "determined": 11,
    "thinking": 11,
    "wink": 12,
    "cool": 13,
    "relaxed": 14,
    "delicious": 15,
    "kissy": 16,
    "confident": 17,
    "sleepy": 18,
    "silly": 19,
    "curious": 20,
    "confused": 20,
}


def _sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _encode_rgb24_with_audio_mp4(raw_path: Path, wav_path: Path, w: int, h: int, fps: int, out_mp4: Path) -> dict[str, Any]:
    out_mp4.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            "ffmpeg", "-y", "-loglevel", "error",
            "-f", "rawvideo", "-pix_fmt", "rgb24",
            "-s", f"{w}x{h}", "-r", str(fps),
            "-i", str(raw_path),
            "-i", str(wav_path),
            "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "18", "-preset", "medium",
            "-c:a", "aac", "-b:a", "128k", "-ar", "48000", "-ac", "1",
            "-shortest", "-movflags", "+faststart",
            str(out_mp4),
        ],
        check=True,
    )
    probe = subprocess.run(
        [
            "ffprobe", "-v", "error", "-show_format", "-show_streams",
            "-of", "json", str(out_mp4),
        ],
        check=True, capture_output=True, text=True,
    )
    pdata = json.loads(probe.stdout)
    vstream = next(s for s in pdata["streams"] if s["codec_type"] == "video")
    astream = next((s for s in pdata["streams"] if s["codec_type"] == "audio"), None)
    return {
        "file": str(out_mp4),
        "bytes": out_mp4.stat().st_size,
        "sha256": _sha256_file(out_mp4),
        "width": int(vstream["width"]),
        "height": int(vstream["height"]),
        "r_frame_rate": vstream["r_frame_rate"],
        "nb_frames": int(vstream.get("nb_frames", 0)),
        "has_audio": astream is not None,
        "audio_codec": astream["codec_name"] if astream else None,
        "audio_sr": int(astream["sample_rate"]) if astream else 0,
        "duration_s": round(float(pdata["format"]["duration"]), 3),
    }


def _pack_ngp1_from_raw_ngas(l2_path: Path, l3_path: Path | None, out_path: Path) -> dict[str, Any]:
    """Matches tools/asset_pipeline/build_rev12_paired_pack.py binary layout verbatim."""
    nga_hdr_fmt = "<4sHHHHHHHII"
    nga_ent_fmt = "<IIHHHHIIIHHI"
    nga_hdr_sz = struct.calcsize(nga_hdr_fmt)
    nga_ent_sz = struct.calcsize(nga_ent_fmt)
    ngp_hdr_fmt = "<4sHHHHHHHIIIII"
    ngp_ent_fmt = "<IIIIIHHIIIHHHHI"
    ngp_hdr_sz = struct.calcsize(ngp_hdr_fmt)
    ngp_ent_sz = struct.calcsize(ngp_ent_fmt)
    ngp_flag_lz4 = 0x0002

    def load_nga(p: Path):
        data = p.read_bytes()
        magic, ver, flags, fc, cw, ch, *_ = struct.unpack_from(nga_hdr_fmt, data, 0)
        assert magic == b"NGA1" and ver == 1 and flags == NGA1_FLAG_RAW_SEQUENTIAL
        frs = []
        for i in range(fc):
            t_ms, dur_ms, _rx, _ry, rw, rh, _st, off, length, _cf, fflags, fcrc = struct.unpack_from(
                nga_ent_fmt, data, nga_hdr_sz + i * nga_ent_sz
            )
            assert fflags == NGA1_FRAME_FLAG_RAW
            pay = data[off : off + length]
            assert (zlib.crc32(pay) & 0xFFFFFFFF) == fcrc
            frs.append((t_ms, dur_ms, pay, fcrc))
        dur_total = (frs[-1][0] + frs[-1][1]) if frs else 0
        return cw, ch, dur_total, frs

    def enc(raw: bytes) -> tuple[bytes, int]:
        comp = lz4_block_compress(raw, hc=True, hc_level=9)
        if len(comp) < len(raw):
            dec = lz4_block_decompress(comp, len(raw))
            assert dec == raw
            return comp, 1
        return raw, 0

    l2_w, l2_h, l2_dur, l2_frs = load_nga(l2_path)
    l3_w = l3_h = l3_dur = 0
    l3_frs = []
    if l3_path is not None:
        l3_w, l3_h, l3_dur, l3_frs = load_nga(l3_path)

    cur_off = ngp_hdr_sz + len(l2_frs) * ngp_ent_sz
    entries: list[bytes] = []
    blobs: list[bytes] = []
    raw_sum = comp_sum = max_pair = 0

    for t_ms, dur_ms, raw2, crc2 in l2_frs:
        w2, fl2 = enc(raw2)
        raw_sum += len(raw2)
        comp_sum += len(w2)
        if l3_frs:
            t3 = t_ms % l3_dur if l3_dur > 0 else 0
            cand = l3_frs[0]
            for f3 in l3_frs:
                if f3[0] <= t3:
                    cand = f3
                else:
                    break
            raw3, crc3 = cand[2], cand[3]
            w3, fl3 = enc(raw3)
            raw_sum += len(raw3)
            comp_sum += len(w3)
            blob = w2 + w3
            l3_len = len(w3)
        else:
            blob = w2
            l3_len = 0
            fl3 = 0
            crc3 = 0
        max_pair = max(max_pair, len(blob))
        entries.append(struct.pack(
            ngp_ent_fmt,
            t_ms, dur_ms, cur_off, len(blob), len(w2),
            0, 0, l3_len,
            crc2, crc3,
            fl2, fl3, 0, 0, 0,
        ))
        blobs.append(blob)
        cur_off += len(blob)

    hdr_wo_crc = struct.pack(
        ngp_hdr_fmt,
        b"NGP1", 1, ngp_flag_lz4, len(l2_frs),
        l2_w, l2_h, l3_w, l3_h,
        l2_dur, l2_w * l2_h * 3, l3_w * l3_h * 3 if l3_frs else 0,
        max_pair, 0,
    )[:-4]
    hdr = hdr_wo_crc + struct.pack("<I", zlib.crc32(hdr_wo_crc) & 0xFFFFFFFF)
    out_bytes = hdr + b"".join(entries) + b"".join(blobs)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(out_bytes)
    return {
        "file": out_path.name,
        "bytes": len(out_bytes),
        "raw_bytes": raw_sum,
        "ratio": round(comp_sum / max(1, raw_sum), 3),
        "pair_count": len(l2_frs),
        "max_pair_bytes": max_pair,
        "sha256": _sha256_file(out_path),
    }


def _generate_zzz_l3_frames(svg_path: Path, out_dir: Path, n_frames: int = 30) -> list[Image.Image]:
    out_dir.mkdir(parents=True, exist_ok=True)
    svg_text = svg_path.read_text(encoding="utf-8")
    base = rasterize_svg(svg_text, 96, supersample=2, source_name=svg_path.name)
    frames: list[Image.Image] = []
    for i in range(n_frames):
        u = i / max(1, n_frames - 1)
        canvas = Image.new("RGBA", (128, 136), (0, 0, 0, 0))
        dx = int(round(math.sin(u * math.pi * 2.0) * 6.0))
        dy = int(round(18.0 - 26.0 * u))
        sc = 0.86 + 0.14 * math.sin(min(1.0, u * 1.4) * math.pi * 0.5)
        tw = max(16, int(round(base.width * sc)))
        th = max(16, int(round(base.height * sc)))
        scaled = base.resize((tw, th), Image.Resampling.LANCZOS)
        canvas.alpha_composite(scaled, ((canvas.width - tw) // 2 + dx, (canvas.height - th) // 2 + dy))
        canvas.save(out_dir / f"frame_{i:04d}.png", format="PNG")
        frames.append(canvas)
    return frames


def _pack_rgba_sequence(
    stem: str,
    seq_dir: Path,
    pack_dir: Path,
    raw_dir: Path,
    *,
    fps: int = 20,
    hero_idx: int = 0,
) -> dict[str, Any]:
    files = sorted(seq_dir.glob("frame_*.png"))
    if not files:
        raise FileNotFoundError(f"Missing sequence frames in {seq_dir}")
    raw_frames = [Image.open(p).convert("RGBA") for p in files]
    cropped, bbox, shift_xy = _crop_union_sequence(raw_frames, thresh=8, pad=4)
    cw, ch = cropped[0].size
    step_ms = round(1000.0 / fps)
    ts = [i * step_ms for i in range(len(cropped))]
    dur = [step_ms for _ in range(len(cropped))]

    raw_payloads: list[bytes] = []
    for fr in cropped:
        _, bin_b = roundtrip_rgb565a8_image(fr)
        raw_payloads.append(bin_b[12:])

    # Uncompressed RAW NGA1 for host_lvgl_rework_runner
    raw_nga = pack_nga1(cropped, ts, dur, pivot_norm=[0.5, 0.5])
    verify_nga1(raw_nga)
    raw_nga_p = raw_dir / f"{stem}_raw.nga"
    raw_nga_p.parent.mkdir(parents=True, exist_ok=True)
    raw_nga_p.write_bytes(raw_nga)

    # LZ4 NGA1 for staging pack
    lz4_nga = pack_nga1_raw_payloads(raw_payloads, (cw, ch), ts, dur, compression="lz4")
    lz4_info = verify_nga1(lz4_nga)
    lz4_nga_p = pack_dir / f"{stem}_lz4.nga"
    lz4_nga_p.parent.mkdir(parents=True, exist_ok=True)
    lz4_nga_p.write_bytes(lz4_nga)

    # Static RGB565A8 fallback .bin
    hero = cropped[min(hero_idx, len(cropped) - 1)]
    _, hero_bin = roundtrip_rgb565a8_image(hero)
    bin_p = pack_dir / f"{stem}.bin"
    bin_p.write_bytes(hero_bin)

    bpf = cw * ch * 3
    return {
        "stem": stem,
        "frames": cropped,
        "frame_count": len(cropped),
        "crop_bbox": list(bbox),
        "crop_shift_xy": list(shift_xy),
        "w": cw, "h": ch,
        "bytes_per_frame": bpf,
        "raw_nga_path": raw_nga_p,
        "lz4_nga_path": lz4_nga_p,
        "lz4_bytes": len(lz4_nga),
        "lz4_sha256": _sha256_file(lz4_nga_p),
        "lz4_codec_summary": lz4_info.get("codec_summary", {}),
        "bin_path": bin_p,
        "bin_bytes": len(hero_bin),
        "bin_sha256": _sha256_file(bin_p),
        "psram_ring2_kib": round(bpf * 2 / 1024.0, 1),
    }


def _compile_scene_spec(
    timeline: dict[str, Any],
    *,
    fps: int,
    l2_pack: dict[str, Any],
    l2_anchor: tuple[int, int],
    l2_enter_ms: tuple[int, int],
    l2_exit_ms: tuple[int, int],
    l2_clip_start_ms: int,
    l2_slide_xy: tuple[int, int],
    l3_pack: dict[str, Any] | None = None,
    l3_anchor: tuple[int, int] | None = None,
    l3_enter_ms: tuple[int, int] | None = None,
    l3_exit_ms: tuple[int, int] | None = None,
    l3_clip_start_ms: int = 0,
    l3_slide_xy: tuple[int, int] = (0, 10),
    hide_props: bool = False,
) -> tuple[str, int, dict[str, Any], dict[str, Any] | None]:
    dur_ms = int(timeline["duration_ms"])
    n_frames = max(1, int(round(dur_ms * fps / 1000.0)))

    def ms_to_f(ms: int) -> int:
        return int(round(ms * fps / 1000.0))

    cx = l2_anchor[0] + l2_pack["crop_shift_xy"][0]
    cy = l2_anchor[1] + l2_pack["crop_shift_xy"][1]
    l2_cfg = {
        "xy": [cx, cy],
        "enter_frames": [ms_to_f(l2_enter_ms[0]), ms_to_f(l2_enter_ms[1])],
        "exit_frames": [ms_to_f(l2_exit_ms[0]), ms_to_f(l2_exit_ms[1])],
        "clip_start_frame": ms_to_f(l2_clip_start_ms),
        "slide_in_out_px": list(l2_slide_xy),
    }
    lines = [
        f"FPS {fps}",
        f"FRAMES {n_frames}",
        f"PROP_XY {cx} {cy}",
        f"ENTER_F {l2_cfg['enter_frames'][0]} {l2_cfg['enter_frames'][1]}",
        f"EXIT_F {l2_cfg['exit_frames'][0]} {l2_cfg['exit_frames'][1]}",
        f"CLIP_START {l2_cfg['clip_start_frame']}",
        f"L2_SLIDE {l2_slide_xy[0]} {l2_slide_xy[1]}",
        f"HIDE_PROPS {1 if hide_props else 0}",
    ]
    l3_cfg = None
    if l3_pack is not None and l3_anchor is not None and l3_enter_ms and l3_exit_ms:
        lx = l3_anchor[0] + l3_pack["crop_shift_xy"][0]
        ly = l3_anchor[1] + l3_pack["crop_shift_xy"][1]
        l3_cfg = {
            "xy": [lx, ly],
            "enter_frames": [ms_to_f(l3_enter_ms[0]), ms_to_f(l3_enter_ms[1])],
            "exit_frames": [ms_to_f(l3_exit_ms[0]), ms_to_f(l3_exit_ms[1])],
            "clip_start_frame": ms_to_f(l3_clip_start_ms),
            "slide_in_out_px": list(l3_slide_xy),
        }
        lines.extend([
            f"L3_NGA {l3_pack['raw_nga_path']}",
            f"L3_XY {lx} {ly}",
            f"L3_ENTER_F {l3_cfg['enter_frames'][0]} {l3_cfg['enter_frames'][1]}",
            f"L3_EXIT_F {l3_cfg['exit_frames'][0]} {l3_cfg['exit_frames'][1]}",
            f"L3_CLIP_START {l3_cfg['clip_start_frame']}",
            f"L3_SLIDE {l3_slide_xy[0]} {l3_slide_xy[1]}",
        ])

    for cue in timeline["tracks"]["eye"]:
        emo_id = EMOTION_MAP.get(cue["emotion"], 0)
        lines.append(
            f"EYE {ms_to_f(cue['at_ms'])} {emo_id} {int(cue.get('variant', 0))} "
            f"{float(cue['gaze_x']):.3f} {float(cue['gaze_y']):.3f} {int(cue['blink'])}"
        )
    return "\n".join(lines) + "\n", n_frames, l2_cfg, l3_cfg


def _render_single_eye_tile(spec_path: Path, dummy_nga: Path, out_raw: Path) -> Image.Image:
    subprocess.run([str(RUNNER), "--render-scene", str(spec_path), str(dummy_nga), str(out_raw)], check=True, stdout=subprocess.DEVNULL)
    raw = out_raw.read_bytes()
    return Image.frombytes("RGB", (466, 466), raw[: 466 * 466 * 3])


def _crop_even_rgba(img: Image.Image, target_max: int) -> Image.Image:
    arr = np.asarray(img, dtype=np.uint8)
    ys, xs = np.nonzero(arr[..., 3] >= 12)
    if len(xs) == 0:
        return img
    x0 = max(0, int(xs.min()) - 4)
    y0 = max(0, int(ys.min()) - 4)
    x1 = min(img.width, int(xs.max()) + 5)
    y1 = min(img.height, int(ys.max()) + 5)
    cr = img.crop((x0, y0, x1, y1))
    scale = min(1.0, float(target_max) / max(cr.width, cr.height))
    nw = max(16, int(round(cr.width * scale)))
    nh = max(16, int(round(cr.height * scale)))
    nw += nw % 2
    nh += nh % 2
    return cr.resize((nw, nh), Image.Resampling.LANCZOS)


def _process_20_props(out_dir: Path, blender_dir: Path, eye_bg_466: Image.Image) -> list[dict[str, Any]]:
    props_out = out_dir / "props"
    props_out.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []

    for pid in BATCH_P5_B:
        card_p = GRAPHICS_ROOT / "props" / pid / "card.json"
        card = json.loads(card_p.read_text(encoding="utf-8"))
        tgt_max = max(int(card["dimensions"]["native_w_px"]), int(card["dimensions"]["native_h_px"]))

        if pid in SVG_PROPS:
            src_svg = GRAPHICS_ROOT / "props" / pid / "source.svg"
            raw_im = rasterize_svg(src_svg.read_text(encoding="utf-8"), 256, supersample=2, source_name=f"{pid}.svg")
            hero = _crop_even_rgba(raw_im, tgt_max)
            src_rel = f"assets/graphics/v2/props/{pid}/source.svg"
        elif pid == "p001":
            hero = Image.open(REV4_PNG / "rev4_s02_mug_hand_l2.png").convert("RGBA")
            src_rel = "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py"
        elif pid == "p044":
            hero = Image.open(REV4_PNG / "rev4_s01_hand_brush_l3.png").convert("RGBA")
            src_rel = "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py"
        elif pid == "p089":
            hero = Image.open(REV4_PNG / "rev4_s03_barbell_hands_l2.png").convert("RGBA")
            src_rel = "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py"
        else:
            raw_im = Image.open(blender_dir / "props" / f"{pid}.png").convert("RGBA")
            hero = _crop_even_rgba(raw_im, tgt_max)
            src_rel = "assets/graphics/v2/p5b/blender/nemo_p5b_builder.py"

        # Ensure strictly even dimensions
        nw = hero.width - (hero.width % 2)
        nh = hero.height - (hero.height % 2)
        if (nw, nh) != hero.size:
            hero = hero.crop((0, 0, nw, nh))

        png_nat = props_out / f"{pid}_native.png"
        hero.save(png_nat, format="PNG")
        q_hero, bin_bytes = roundtrip_rgb565a8_image(hero)
        bin_p = props_out / f"{pid}.bin"
        bin_p.write_bytes(bin_bytes)

        # Save 64/96/128 review thumbnails on transparent canvas
        thumbs: dict[int, Image.Image] = {}
        for sz in (64, 96, 128):
            th = Image.new("RGBA", (sz, sz), (0, 0, 0, 0))
            sc = min((sz - 8) / max(1, hero.width), (sz - 8) / max(1, hero.height))
            tw = max(4, int(round(hero.width * sc)))
            th_h = max(4, int(round(hero.height * sc)))
            rz = hero.resize((tw, th_h), Image.Resampling.LANCZOS)
            th.alpha_composite(rz, ((sz - tw) // 2, (sz - th_h) // 2))
            th.save(props_out / f"{pid}_{sz}.png", format="PNG")
            thumbs[sz] = th

        qa = check_icon_qa(hero, icon_id=pid, native_size_px=max(nw, nh))
        fringe = _check_straight_alpha_fringe(hero)

        # Update ONLY the 20 P5-B Prop Design Cards (preserve catalog.json & 80 P5-C/D/E cards!)
        new_state = "approved" if pid in APPROVED_REV4_PROPS else "review_required"
        card["review_state"] = new_state
        card["source"]["path"] = src_rel
        if pid not in ("p001", "p044", "p089"):
            card["dimensions"]["native_w_px"] = nw
            card["dimensions"]["native_h_px"] = nh
            l2_b = nw * nh * 3
            card["budget"]["bytes_per_frame_l2"] = l2_b
            card["budget"]["psram_ring2_kib"] = round(l2_b * 2 / 1024.0, 1)
        card["qa_notes"] = (
            f"P5-B rendered ({nw}x{nh}, bin={len(bin_bytes)} B, edge_opaque={qa['edge_opaque_px']}, "
            f"fringe_suspect={fringe.get('suspect_px', 0)}). "
            + ("Rev.4 approved pilot anchor." if new_state == "approved" else "Ready for Bro Art Gate review.")
        )
        card_p.write_text(json.dumps(card, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        results.append({
            "id": pid,
            "slug": card["slug"],
            "review_state": new_state,
            "source_type": card["source"]["type"],
            "w": nw, "h": nh,
            "bin_bytes": len(bin_bytes),
            "bin_sha256": _sha256_file(bin_p),
            "anchor_xy": card["placement_466"]["anchor_xy_px"],
            "qa_ok": qa["ok"],
            "edge_opaque_px": qa["edge_opaque_px"],
            "fringe": fringe,
            "rgba": q_hero,
            "thumbs": thumbs,
            "psram_ring2_kib": card["budget"]["psram_ring2_kib"],
        })

    # Contact sheet 1: 20 props on 466x466 AMOLED stage tiles w/ real SDF eyes background
    cols, rows = 5, 4
    tile = 260
    pad = 16
    f_t = _load_font(22)
    f_s = _load_font(13)
    f_sm = _load_font(11)
    sh1 = Image.new("RGB", (pad + cols * (tile + pad), 78 + rows * (tile + 42 + pad)), (12, 16, 22))
    d1 = ImageDraw.Draw(sh1)
    d1.text((pad, 16), "Nemo P5-B — 20 Canary Props on 466x466 AMOLED Stage (Real DeskbotEyes SDF + Rev.4 Style)", fill=(242, 236, 224), font=f_t)
    d1.text((pad, 48), "GREEN = Rev.4 approved anchor (4) | CYAN = New P5-B review_required (16) | Thin cyan ring = r=200 QA safe circle", fill=(150, 185, 200), font=f_s)
    for idx, pr in enumerate(results):
        r, c = divmod(idx, cols)
        ox = pad + c * (tile + pad)
        oy = 78 + r * (tile + 42 + pad)
        stage = eye_bg_466.copy().convert("RGBA")
        # Composite prop at card anchor
        ax, ay = pr["anchor_xy"]
        px0 = max(4, min(466 - pr["w"] - 4, ax - pr["w"] // 2))
        py0 = max(4, min(466 - pr["h"] - 4, ay - pr["h"] // 2))
        stage.alpha_composite(pr["rgba"], (px0, py0))
        sd = ImageDraw.Draw(stage)
        sd.ellipse([33, 33, 433, 433], outline=(53, 220, 255, 110), width=2)
        stage_rgb = stage.convert("RGB").resize((tile, tile), Image.Resampling.LANCZOS)
        border = (95, 220, 160) if pr["review_state"] == "approved" else (53, 220, 255)
        d1.rectangle([ox - 2, oy - 2, ox + tile + 1, oy + tile + 1], outline=border, width=2)
        sh1.paste(stage_rgb, (ox, oy))
        d1.text((ox, oy + tile + 4), f"{pr['id']} {pr['slug']} ({pr['source_type']})", fill=(242, 236, 224), font=f_sm)
        d1.text((ox, oy + tile + 20), f"{pr['w']}x{pr['h']} | {pr['bin_bytes']//1024}KB | {pr['review_state']}", fill=border, font=f_sm)
    sh1.save(out_dir / "sheets" / "contact_sheet_p5b_20props_466.png", format="PNG")

    # Contact sheet 2: 20 props multisize 64 / 96 / 128 on pure #000000
    cols2, rows2 = 4, 5
    cw2, ch2 = 344, 158
    sh2 = Image.new("RGB", (pad + cols2 * (cw2 + pad), 76 + rows2 * (ch2 + pad)), (12, 16, 22))
    d2 = ImageDraw.Draw(sh2)
    d2.text((pad, 16), "Nemo P5-B — 20 Props Multisize Readability QA (64 / 96 / 128 px on Pure #000000, RGB565A8)", fill=(242, 236, 224), font=f_t)
    d2.text((pad, 46), "Zero text baked into props | Straight alpha check | Disjoint P5-B canary batch", fill=(150, 185, 200), font=f_s)
    for idx, pr in enumerate(results):
        r, c = divmod(idx, cols2)
        ox = pad + c * (cw2 + pad)
        oy = 76 + r * (ch2 + pad)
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
    sh2.save(out_dir / "sheets" / "contact_sheet_p5b_20props_multisize.png", format="PNG")
    return results


def _make_storyboard_strip(scene_id: str, timeline: dict[str, Any], raw_30: Path, out_png: Path) -> None:
    raw = raw_30.read_bytes()
    st = 466 * 466 * 3
    n_f = len(raw) // st
    markers = timeline["tracks"]["markers"]
    # Pick up to 6 evenly informative key beats covering markers + mid action
    picks: list[tuple[int, str, str]] = []
    for m in markers:
        picks.append((m["at_ms"], m["beat"], m["note"]))
    if len(picks) < 6:
        dur = int(timeline["duration_ms"])
        extra_ms = [int(dur * f) for f in (0.18, 0.42, 0.68, 0.86)]
        existing = {p[0] for p in picks}
        for em in extra_ms:
            if len(picks) >= 6:
                break
            if all(abs(em - e) > 250 for e in existing):
                picks.append((em, "action_hold", "Key motion pose"))
                existing.add(em)
    picks = sorted(picks, key=lambda x: x[0])[:6]

    f_t = _load_font(20)
    f_s = _load_font(12)
    f_sm = _load_font(11)
    tile = 236
    pad = 14
    w = pad + len(picks) * (tile + pad)
    h = 72 + tile + 82
    canvas = Image.new("RGB", (w, h), (12, 16, 22))
    d = ImageDraw.Draw(canvas)
    d.text((pad, 14), f"Storyboard — {scene_id} ({timeline['title_vi']}) | {timeline['duration_ms']} ms | {timeline['status']}", fill=(242, 236, 224), font=f_t)
    d.text((pad, 42), "Real C++ DeskbotEyes SDF (emo_classic) + Rev.4 2.5D Props | interrupt: voice_preempts_scene", fill=(150, 185, 200), font=f_s)

    motion_cues = timeline["tracks"]["motion"]
    foley_cues = timeline["tracks"]["foley"] + timeline["tracks"]["character_sfx"]
    eye_cues = timeline["tracks"]["eye"]

    for i, (at_ms, beat, note) in enumerate(picks):
        fi = min(n_f - 1, max(0, int(round(at_ms * 30 / 1000.0))))
        fr = Image.frombytes("RGB", (466, 466), raw[fi * st : (fi + 1) * st])
        ox = pad + i * (tile + pad)
        oy = 70
        canvas.paste(fr.resize((tile, tile), Image.Resampling.LANCZOS), (ox, oy))
        d.rectangle([ox, oy, ox + tile - 1, oy + tile - 1], outline=(43, 96, 118), width=1)
        # Nearest cue labels
        eye_c = max((e for e in eye_cues if e["at_ms"] <= at_ms), key=lambda e: e["at_ms"], default=eye_cues[0])
        mot_c = max((m for m in motion_cues if m["at_ms"] <= at_ms), key=lambda m: m["at_ms"], default=motion_cues[0])
        snd_c = min(foley_cues, key=lambda s: abs(s["at_ms"] - at_ms)) if foley_cues else None
        d.text((ox, oy + tile + 6), f"{at_ms} ms  {beat}", fill=(53, 220, 255), font=f_s)
        d.text((ox, oy + tile + 22), f"eye: {eye_c['emotion']} ({eye_c['gaze_x']:.2f},{eye_c['gaze_y']:.2f})", fill=(242, 236, 224), font=f_sm)
        d.text((ox, oy + tile + 38), f"head: p={mot_c['pan_norm']:+.2f} t={mot_c['tilt_norm']:+.2f}", fill=(244, 182, 61), font=f_sm)
        if snd_c and abs(snd_c["at_ms"] - at_ms) <= 650:
            d.text((ox, oy + tile + 54), f"sfx: {snd_c['clip']}", fill=(234, 94, 118), font=f_sm)
        else:
            d.text((ox, oy + tile + 54), "sfx: (hold/silence)", fill=(135, 160, 175), font=f_sm)

    out_png.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_png, format="PNG")


def run_p5b_build(out_dir: Path = DEFAULT_P5B_OUT) -> dict[str, Any]:
    out_dir = out_dir.resolve()
    blender_dir = out_dir / "blender_renders"
    pack_dir = out_dir / "staging_pack"
    raw_dir = out_dir / "raw_work"
    videos_dir = out_dir / "videos"
    sheets_dir = out_dir / "sheets"
    audio_scenes_dir = out_dir / "foley" / "scenes"
    for d in (pack_dir, raw_dir, videos_dir, sheets_dir, audio_scenes_dir):
        d.mkdir(parents=True, exist_ok=True)

    # 1. Verify native LVGL 9.5 + DeskbotEyes runner & 4x2 alpha fixture
    _ensure_runner()
    alpha_log = _run_alpha_fixture()

    # 2. Build / verify P5-B Foley Library (31 original procedural clips, 48k/24b WAV + 24k Opus)
    foley_lib = build_p5b_foley_library(out_dir, graphics_root=GRAPHICS_ROOT)

    # 3. Generate p080 Zzz L3 sequence directly from validated SVG
    zzz_seq_dir = raw_dir / "s08_zzz_l3"
    _generate_zzz_l3_frames(GRAPHICS_ROOT / "props" / "p080" / "source.svg", zzz_seq_dir, n_frames=30)

    # 4. Pack all 6 scenes' L2 (+ L3) sequences into RAW NGA1 (for LVGL runner) + LZ4 NGA1 + NGP1
    scene_layer_defs: dict[str, dict[str, Any]] = {
        "s01_morning_coffee": {
            "stem": "cof",
            "l2_dir": REV4_BLENDER / "coffee" / "l2_frames", "l2_hero": 30,
            "l2_anchor": (264, 301), "l2_enter": (467, 800), "l2_exit": (3467, 3867), "l2_cs": 533, "l2_slide": (0, 14),
            "l3_dir": REV4_BLENDER / "coffee" / "l3_frames", "l3_hero": 30,
            "l3_anchor": (234, 231), "l3_enter": (600, 933), "l3_exit": (3267, 3667), "l3_cs": 533, "l3_slide": (0, 10),
        },
        "s06_sketch": {
            "stem": "art",
            "l2_dir": REV4_BLENDER / "art_studio" / "l2_frames", "l2_hero": 80,
            "l2_anchor": (206, 328), "l2_enter": (333, 733), "l2_exit": (4200, 4600), "l2_cs": 533, "l2_slide": (-8, 10),
            "l3_dir": REV4_BLENDER / "art_studio" / "l3_frames", "l3_hero": 22,
            "l3_anchor": (261, 220), "l3_enter": (533, 733), "l3_exit": (2400, 2667), "l3_cs": 533, "l3_slide": (8, -6),
        },
        "s17_workout": {
            "stem": "wrk",
            "l2_dir": REV4_BLENDER / "workout" / "l2_frames", "l2_hero": 36,
            "l2_anchor": (233, 335), "l2_enter": (400, 733), "l2_exit": (3800, 4300), "l2_cs": 533, "l2_slide": (0, 18),
            "l3_dir": None,
        },
        "s03_coding": {
            "stem": "cod",
            "l2_dir": blender_dir / "s03_coding" / "l2_frames", "l2_hero": 44,
            "l2_anchor": (233, 326), "l2_enter": (240, 560), "l2_exit": (5250, 5650), "l2_cs": 240, "l2_slide": (0, 14),
            "l3_dir": blender_dir / "s03_coding" / "l3_frames", "l3_hero": 14,
            "l3_anchor": (320, 248), "l3_enter": (2200, 2380), "l3_exit": (4880, 5120), "l3_cs": 2200, "l3_slide": (10, -8),
        },
        "s08_bedtime": {
            "stem": "bed",
            "l2_dir": blender_dir / "s08_bedtime" / "l2_frames", "l2_hero": 60,
            "l2_anchor": (233, 324), "l2_enter": (350, 750), "l2_exit": (5050, 5400), "l2_cs": 350, "l2_slide": (0, 8),
            "l3_dir": zzz_seq_dir, "l3_hero": 16,
            "l3_anchor": (326, 154), "l3_enter": (3950, 4200), "l3_exit": (5150, 5450), "l3_cs": 3950, "l3_slide": (4, 10),
        },
        "s02_drink_water": {
            "stem": "wat",
            "l2_dir": blender_dir / "s02_drink_water" / "l2_frames", "l2_hero": 22,
            "l2_anchor": (240, 314), "l2_enter": (320, 620), "l2_exit": (2980, 3320), "l2_cs": 320, "l2_slide": (0, 8),
            "l3_dir": None,
        },
    }

    # Build a neutral SDF eye backdrop tile (exact DeskbotEyes emo_classic) for 20-prop sheet
    dummy_nga = _pack_rgba_sequence("cod_tmp_dummy", blender_dir / "s03_coding" / "l2_frames", raw_dir, raw_dir, fps=20)["raw_nga_path"]
    eye_spec_p = raw_dir / "neutral_eye_bg.txt"
    eye_spec_p.write_text("FPS 30\nFRAMES 2\nHIDE_PROPS 1\nEYE 0 0 0 0.0 0.0 0\n", encoding="utf-8")
    eye_bg_466 = _render_single_eye_tile(eye_spec_p, dummy_nga, raw_dir / "neutral_eye_bg.rgb24")

    # 5. Process & QA all 20 P5-B Props + contact sheets
    prop_results = _process_20_props(out_dir, blender_dir, eye_bg_466)

    # 6. Render, audit, mix & mux all 6 Signature Scenes (30 FPS Master + 12 FPS Device Preview)
    scene_reports: list[dict[str, Any]] = []
    manifest_scenes: list[dict[str, Any]] = []

    for sid in SIGNATURE_SCENES:
        tl_p = GRAPHICS_ROOT / "scenes" / sid / "timeline.json"
        tl = json.loads(tl_p.read_text(encoding="utf-8"))
        cfg = scene_layer_defs[sid]
        stem = cfg["stem"]

        l2_pack = _pack_rgba_sequence(f"{stem}_l2", cfg["l2_dir"], pack_dir, raw_dir, fps=20, hero_idx=cfg["l2_hero"])
        l3_pack = _pack_rgba_sequence(f"{stem}_l3", cfg["l3_dir"], pack_dir, raw_dir, fps=20, hero_idx=cfg["l3_hero"]) if cfg["l3_dir"] else None
        ngp_info = _pack_ngp1_from_raw_ngas(l2_pack["raw_nga_path"], l3_pack["raw_nga_path"] if l3_pack else None, pack_dir / f"{stem}_pair.ngp")

        # Mix stems + cue sheet
        cue_sheet = mix_scene_stems(tl, foley_lib, audio_scenes_dir / sid)
        mix_wav = Path(cue_sheet["mix"]["file"])

        # Render 30 FPS Master + 30 FPS L1-only audit pass + 12 FPS Device Preview
        vids: dict[str, Any] = {}
        audit_30: dict[str, Any] = {}
        raw_30_comp: Path | None = None
        for fps_tag, fps_val in (("master_30fps", 30), ("device_12fps", 12)):
            spec_txt, _nf, l2_c, l3_c = _compile_scene_spec(
                tl, fps=fps_val,
                l2_pack=l2_pack, l2_anchor=cfg["l2_anchor"], l2_enter_ms=cfg["l2_enter"],
                l2_exit_ms=cfg["l2_exit"], l2_clip_start_ms=cfg["l2_cs"], l2_slide_xy=cfg["l2_slide"],
                l3_pack=l3_pack, l3_anchor=cfg.get("l3_anchor"), l3_enter_ms=cfg.get("l3_enter"),
                l3_exit_ms=cfg.get("l3_exit"), l3_clip_start_ms=cfg.get("l3_cs", 0), l3_slide_xy=cfg.get("l3_slide", (0, 10)),
            )
            sp_p = raw_dir / f"{sid}_{fps_tag}.txt"
            sp_p.write_text(spec_txt, encoding="utf-8")
            raw_comp = raw_dir / f"{sid}_{fps_tag}.rgb24"
            subprocess.run([str(RUNNER), "--render-scene", str(sp_p), str(l2_pack["raw_nga_path"]), str(raw_comp)], check=True, stdout=subprocess.DEVNULL)
            mp4_out = videos_dir / f"{sid}_{fps_val}fps.mp4"
            vids[fps_tag] = _encode_rgb24_with_audio_mp4(raw_comp, mix_wav, 466, 466, fps_val, mp4_out)

            if fps_val == 30:
                raw_30_comp = raw_comp
                spec_l1, nf_l1, l2_c1, l3_c1 = _compile_scene_spec(
                    tl, fps=30,
                    l2_pack=l2_pack, l2_anchor=cfg["l2_anchor"], l2_enter_ms=cfg["l2_enter"],
                    l2_exit_ms=cfg["l2_exit"], l2_clip_start_ms=cfg["l2_cs"], l2_slide_xy=cfg["l2_slide"],
                    l3_pack=l3_pack, l3_anchor=cfg.get("l3_anchor"), l3_enter_ms=cfg.get("l3_enter"),
                    l3_exit_ms=cfg.get("l3_exit"), l3_clip_start_ms=cfg.get("l3_cs", 0), l3_slide_xy=cfg.get("l3_slide", (0, 10)),
                    hide_props=True,
                )
                sp_l1 = raw_dir / f"{sid}_l1.txt"
                sp_l1.write_text(spec_l1, encoding="utf-8")
                raw_l1 = raw_dir / f"{sid}_l1.rgb24"
                subprocess.run([str(RUNNER), "--render-scene", str(sp_l1), str(l2_pack["raw_nga_path"]), str(raw_l1)], check=True, stdout=subprocess.DEVNULL)
                sc_fake = {"eye_fps": 30, "frames": nf_l1, "beat_frames": {}}
                audit_30 = _audit_all_frames(
                    raw_l1, sc_fake, l2_pack["frames"], l2_c1,
                    l3_pack["frames"] if l3_pack else None, l3_c1,
                )
                audit_30.pop("peak_occ_mask", None)
                audit_30.pop("per_frame", None)

        # Update ONLY the 3 new canary scenes to review_required (keep 3 Rev.4 pilots approved!)
        # BEFORE generating storyboard PNG so header prints the accurate review status.
        if sid in ("s03_coding", "s08_bedtime", "s02_drink_water"):
            tl["status"] = "review_required"
            tl_p.write_text(json.dumps(tl, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        assert raw_30_comp is not None
        sb_png = sheets_dir / f"storyboard_{sid}_466.png"
        _make_storyboard_strip(sid, tl, raw_30_comp, sb_png)

        ring2_kib = round((l2_pack["bytes_per_frame"] + (l3_pack["bytes_per_frame"] if l3_pack else 0)) * 2 / 1024.0, 1)
        scene_reports.append({
            "scene_id": sid,
            "status": tl["status"],
            "duration_ms": tl["duration_ms"],
            "l2": {k: l2_pack[k] for k in ("w", "h", "frame_count", "bytes_per_frame", "lz4_bytes", "lz4_sha256", "bin_bytes", "crop_bbox")},
            "l3": ({k: l3_pack[k] for k in ("w", "h", "frame_count", "bytes_per_frame", "lz4_bytes", "lz4_sha256", "bin_bytes", "crop_bbox")} if l3_pack else None),
            "ngp1": ngp_info,
            "psram_ring2_kib": ring2_kib,
            "psram_reserve_kib": 160,
            "audit_30fps": audit_30,
            "audio_mix": cue_sheet["mix"],
            "audio_cues_count": len(cue_sheet["cues"]),
            "videos": vids,
            "storyboard_png": str(sb_png),
        })
        manifest_scenes.append({
            "id": sid, "pair_nga": ngp_info["file"], "duration_ms": tl["duration_ms"],
            "l2_wh": [l2_pack["w"], l2_pack["h"]],
            "l3_wh": [l3_pack["w"], l3_pack["h"]] if l3_pack else None,
            "psram_ring2_kib": ring2_kib,
        })

    # Combined 6-scene storyboard overview PNG (stack the 6 real strips!)
    strips = [Image.open(sheets_dir / f"storyboard_{sid}_466.png") for sid in SIGNATURE_SCENES]
    max_w = max(s.width for s in strips)
    tot_h = sum(s.height + 12 for s in strips) + 12
    comb = Image.new("RGB", (max_w, tot_h), (8, 12, 16))
    y_cur = 12
    for s in strips:
        comb.paste(s, (0, y_cur))
        y_cur += s.height + 12
    comb_p = sheets_dir / "storyboard_6scenes_466.png"
    comb.save(comb_p, format="PNG")

    # Pack manifest + SHA256SUMS
    (pack_dir / "manifest.json").write_text(json.dumps({
        "schema_version": 1, "pack_revision": "p5b-canary-v1", "format": "NGA1+NGP1",
        "psram_reserve_kib": 160, "psram_dma_direct": False, "scenes": manifest_scenes,
    }, indent=2) + "\n", encoding="utf-8")
    sums = [f"{_sha256_file(p)}  {p.name}" for p in sorted(pack_dir.iterdir()) if p.is_file() and p.name != "SHA256SUMS"]
    (pack_dir / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")

    # Clean temp dummy
    dummy_nga.unlink(missing_ok=True)

    summary = {
        "ok": True,
        "milestone": "P5-B",
        "alpha_fixture_log": alpha_log,
        "props_count": len(prop_results),
        "props_summary": [
            {k: p[k] for k in ("id", "slug", "review_state", "w", "h", "bin_bytes", "bin_sha256", "qa_ok", "edge_opaque_px", "psram_ring2_kib")}
            for p in prop_results
        ],
        "foley_clips_authored": len(foley_lib),
        "scenes": scene_reports,
        "combined_storyboard": str(comb_p),
    }
    (out_dir / "p5b_report_metrics.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return summary
