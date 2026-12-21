"""GIF normalization and CO5300 AMOLED optimization for Deskbot-2 microSD."""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageSequence

MAX_CO5300_GIF_DIM = 466

GIF_PRESETS: dict[str, dict[str, Any]] = {
    "meme": {"max_dim": 240, "fps": 12, "colors": 96, "circular_vignette": False, "lossy": 30},
    "explain": {"max_dim": 240, "fps": 12, "colors": 96, "circular_vignette": False, "lossy": 30},
    "emotion": {"max_dim": 240, "fps": 12, "colors": 96, "circular_vignette": False, "lossy": 30},
    "holiday": {"max_dim": 240, "fps": 12, "colors": 96, "circular_vignette": False, "lossy": 30},
    "bg": {"max_dim": 260, "fps": 10, "colors": 64, "circular_vignette": True, "lossy": 35},
    "eye_overlay": {"max_dim": 120, "fps": 12, "colors": 64, "circular_vignette": False, "lossy": 25},
    "reaction": {"max_dim": 320, "fps": 12, "colors": 128, "circular_vignette": False, "lossy": 15},
    "fullscreen": {"max_dim": 466, "fps": 12, "colors": 128, "circular_vignette": False, "lossy": 15},
    "story": {"max_dim": 466, "fps": 8, "colors": 128, "circular_vignette": False, "lossy": 15},
}


def _even_dim(val: int, min_val: int = 2, max_val: int = MAX_CO5300_GIF_DIM) -> int:
    clamped = max(min_val, min(max_val, val))
    even = clamped & ~1
    return max(min_val, even)


def _apply_amoled_vignette(rgba: Image.Image) -> Image.Image:
    """Applies a smooth radial fade to pure AMOLED black (#000000) near circular edges."""
    arr = np.asarray(rgba, dtype=np.float32).copy()
    h, w = arr.shape[:2]
    cy = (h - 1) * 0.5
    cx = (w - 1) * 0.5
    yy, xx = np.ogrid[:h, :w]
    radius = max(1.0, min(cx, cy))
    dist = np.sqrt(((xx - cx) / radius) ** 2 + ((yy - cy) / radius) ** 2)
    # Full brightness inside 0.72R, smooth falloff to pure black at 1.0R
    mask = np.clip((1.0 - dist) / 0.28, 0.0, 1.0)
    mask = mask * mask * (3.0 - 2.0 * mask)
    arr[..., 0] *= mask
    arr[..., 1] *= mask
    arr[..., 2] *= mask
    return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), mode="RGBA")


def probe_gif(path: Path) -> dict[str, Any]:
    with Image.open(path) as im:
        w, h = im.size
        frames = getattr(im, "n_frames", 1)
        dur = im.info.get("duration", 100)
        # Decode every frame; a valid header does not imply an intact stream.
        for frame in ImageSequence.Iterator(im):
            frame.load()
    return {
        "path": str(path),
        "width": int(w),
        "height": int(h),
        "frames": int(frames),
        "frame_ms": int(dur) if isinstance(dur, (int, float)) else 100,
        "bytes": path.stat().st_size if path.is_file() else 0,
    }


def normalize_gif(
    src: Path,
    dst: Path,
    preset: str = "meme",
    max_frames: int = 60,
) -> dict[str, Any]:
    if preset not in GIF_PRESETS:
        raise ValueError(f"Unknown GIF preset '{preset}'. Expected one of {sorted(GIF_PRESETS)}")
    if not src.is_file():
        raise FileNotFoundError(f"Source image/GIF not found: {src}")
    if max_frames < 1:
        raise ValueError("max_frames must be positive")

    cfg = GIF_PRESETS[preset]
    max_dim = min(MAX_CO5300_GIF_DIM, int(cfg["max_dim"]))
    target_fps = max(1, int(cfg["fps"]))
    frame_delay_ms = max(20, int(round(1000.0 / target_fps)))
    colors = int(cfg["colors"])

    raw_frames: list[Image.Image] = []
    raw_durations: list[int] = []

    with Image.open(src) as im:
        src_w, src_h = im.size
        scale = min(1.0, float(max_dim) / float(max(src_w, src_h, 1)))
        out_w = _even_dim(int(round(src_w * scale)), min_val=2, max_val=max_dim)
        out_h = _even_dim(int(round(src_h * scale)), min_val=2, max_val=max_dim)

        for frame in ImageSequence.Iterator(im):
            rgba = frame.convert("RGBA")
            if rgba.size != (out_w, out_h):
                rgba = rgba.resize((out_w, out_h), Image.Resampling.LANCZOS)
            if cfg["circular_vignette"]:
                rgba = _apply_amoled_vignette(rgba)
            raw_frames.append(rgba)
            raw_durations.append(max(20, int(frame.info.get("duration", frame_delay_ms) or frame_delay_ms)))

    if not raw_frames:
        raise ValueError(f"No frames decoded from {src}")

    # Resample timeline cleanly to target FPS while capping total frames
    # GIF delays are integer centiseconds. Quantize cumulative boundaries, not
    # each frame separately, so a frame cap never speeds up the animation.
    total_cs = max(2, int(round(sum(raw_durations) / 10)))
    total_ms = total_cs * 10
    sampled: list[Image.Image] = []
    if len(raw_frames) == 1 or total_ms <= frame_delay_ms:
        sampled = [raw_frames[0]]
    else:
        cum_ms: list[int] = []
        acc = 0
        for d in raw_durations:
            acc += d
            cum_ms.append(acc)
        n_out = max(1, min(max_frames, int(round(total_ms / frame_delay_ms))))
        step_ms = float(total_ms) / float(n_out)
        for idx in range(n_out):
            t = idx * step_ms
            chosen = 0
            for fi, end_t in enumerate(cum_ms):
                if t < end_t:
                    chosen = fi
                    break
            sampled.append(raw_frames[chosen])

    boundaries = [round(i * total_cs / len(sampled)) for i in range(len(sampled) + 1)]
    sampled_durations = [(b - a) * 10 for a, b in zip(boundaries, boundaries[1:])]

    pal_frames: list[Image.Image] = []
    reaction_palette = None
    opaque_frames = preset in {"reaction", "fullscreen", "story"}
    if opaque_frames:
        # A single palette avoids frame-to-frame color shimmer in photo GIFs.
        samples = sampled[::max(1, len(sampled) // 12)][:12]
        atlas = Image.new("RGB", (out_w, out_h * len(samples)), "black")
        for i, frame in enumerate(samples):
            matte = Image.new("RGBA", frame.size, "black")
            matte.alpha_composite(frame)
            atlas.paste(matte.convert("RGB"), (0, i * out_h))
        reaction_palette = atlas.quantize(colors=colors, method=Image.Quantize.MEDIANCUT)
    for fr in sampled:
        if reaction_palette is not None:
            matte = Image.new("RGBA", fr.size, "black")
            matte.alpha_composite(fr)
            pal_frames.append(matte.convert("RGB").quantize(palette=reaction_palette, dither=Image.Dither.NONE))
        elif cfg["circular_vignette"]:
            # Flatten onto pure AMOLED black for background GIFs
            bg = Image.new("RGBA", fr.size, (0, 0, 0, 255))
            bg.alpha_composite(fr)
            pal = bg.convert("RGB").quantize(colors=colors, method=Image.Quantize.MEDIANCUT)
            pal_frames.append(pal)
        else:
            alpha = fr.getchannel("A")
            rgb = fr.convert("RGB").quantize(colors=max(2, colors - 1), method=Image.Quantize.MEDIANCUT)
            # Reserve palette index 255 for transparency when frame has alpha holes
            has_trans = alpha.getextrema()[0] < 128
            if has_trans:
                pal_img = rgb.copy()
                pal_data = pal_img.getpalette() or [0] * 768
                if len(pal_data) < 768:
                    pal_data.extend([0] * (768 - len(pal_data)))
                pal_img.putpalette(pal_data[:768])
                arr = np.asarray(pal_img, dtype=np.uint8).copy()
                a_arr = np.asarray(alpha, dtype=np.uint8)
                arr[a_arr < 128] = 255
                out_p = Image.fromarray(arr, mode="P")
                out_p.putpalette(pal_data[:768])
                out_p.info["transparency"] = 255
                pal_frames.append(out_p)
            else:
                pal_frames.append(rgb)

    dst = dst.with_suffix(".gif")
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.stem}.tmp{dst.suffix}")

    try:
        save_kwargs: dict[str, Any] = {
            "save_all": len(pal_frames) > 1,
            "append_images": pal_frames[1:] if len(pal_frames) > 1 else [],
            "duration": sampled_durations if len(pal_frames) > 1 else sampled_durations[0],
            "loop": 0,
            # LVGL's ARGB GIF decoder turns delta transparency into alpha=0
            # rather than retaining prior pixels. Reaction cards therefore use
            # complete opaque frames; Pillow emits full frames with disposal 2.
            "optimize": not opaque_frames,
            "disposal": 2,
        }
        if any("transparency" in f.info for f in pal_frames):
            save_kwargs["transparency"] = 255
        pal_frames[0].save(tmp, format="GIF", **save_kwargs)

        gifsicle = shutil.which("gifsicle")
        if gifsicle and not opaque_frames:
            opt_tmp = dst.with_name(f".{dst.stem}.opt{dst.suffix}")
            subprocess.run(
                [gifsicle, "-O3", f"--lossy={cfg['lossy']}", str(tmp), "-o", str(opt_tmp)],
                check=True,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            os.replace(opt_tmp, dst)
            tmp.unlink(missing_ok=True)
        else:
            os.replace(tmp, dst)
    finally:
        if tmp.exists():
            tmp.unlink(missing_ok=True)

    out_info = probe_gif(dst)
    if out_info["width"] > MAX_CO5300_GIF_DIM or out_info["height"] > MAX_CO5300_GIF_DIM:
        raise AssertionError(f"GIF exceeds CO5300 max {MAX_CO5300_GIF_DIM}px: {out_info}")
    out_info["preset"] = preset
    return out_info
