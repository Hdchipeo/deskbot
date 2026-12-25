"""Technical QA checks, RGB565A8 contact sheets, A/B legacy comparison, and silent previews."""

from __future__ import annotations

import math
import subprocess
import tempfile
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from .graphics_preview import COLORS as LEGACY_NEON_COLORS, neon_svg as legacy_neon_svg, raster as legacy_neon_raster
from .media_designer import _draw_motif_canvas
from .vector_renderer import roundtrip_rgb565a8_image

REPO_ROOT = Path(__file__).resolve().parents[3]


def _load_font(size: int = 13) -> ImageFont.ImageFont | ImageFont.FreeTypeFont:
    for candidate in (
        "/System/Library/Fonts/SFNSMono.ttf",
        "/System/Library/Fonts/Menlo.ttc",
        "/System/Library/Fonts/Helvetica.ttc",
    ):
        if Path(candidate).is_file():
            try:
                return ImageFont.truetype(candidate, size)
            except Exception:
                pass
    return ImageFont.load_default()


def check_icon_qa(
    rgba_img: Image.Image,
    *,
    icon_id: str,
    native_size_px: int,
    safe_radius_px: int = 200,
    display_center: tuple[int, int] = (233, 233),
) -> dict[str, Any]:
    """Runs technical QA checks on straight RGBA image and RGB565A8 round-trip."""
    w, h = rgba_img.size
    issues: list[str] = []
    if w % 2 != 0 or h % 2 != 0:
        issues.append(f"Odd dimensions: {w}x{h}")

    arr = np.asarray(rgba_img, dtype=np.uint8)
    alpha = arr[..., 3]
    min_a = int(alpha.min())
    max_a = int(alpha.max())
    if min_a != 0:
        issues.append(f"Background not transparent (min_alpha={min_a})")
    if max_a < 200:
        issues.append(f"Peak alpha too low ({max_a} < 200)")

    # Edge clipping check: opaque pixels touching outer 1px border
    border_mask = np.zeros((h, w), dtype=bool)
    border_mask[0, :] = True
    border_mask[-1, :] = True
    border_mask[:, 0] = True
    border_mask[:, -1] = True
    edge_opaque = int(np.count_nonzero(alpha[border_mask] >= 32))
    if edge_opaque > 0:
        issues.append(f"Edge clip detected: {edge_opaque} border pixels have alpha >= 32")

    # Safe circle check on 466x466 display centered at (233, 233)
    ys, xs = np.nonzero(alpha >= 16)
    max_r = 0.0
    if len(xs) > 0:
        dx = xs.astype(np.float32) - (w - 1) * 0.5
        dy = ys.astype(np.float32) - (h - 1) * 0.5
        max_r = float(np.sqrt(dx * dx + dy * dy).max())
    if max_r > float(safe_radius_px):
        issues.append(f"Exceeds safe circle r={safe_radius_px}px (max_r={max_r:.1f}px)")

    # Quantized RGB565A8 contrast check against #000000 AMOLED
    q_img, bin_bytes = roundtrip_rgb565a8_image(rgba_img)
    q_arr = np.asarray(q_img, dtype=np.float32)
    visible = q_arr[..., 3] >= 128
    mean_luma = 0.0
    if np.any(visible):
        rgb = q_arr[visible, :3]
        luma = 0.2126 * rgb[:, 0] + 0.7152 * rgb[:, 1] + 0.0722 * rgb[:, 2]
        mean_luma = float(luma.mean())
    contrast_vs_black = (mean_luma / 255.0 + 0.05) / 0.05

    return {
        "id": icon_id,
        "size": [w, h],
        "native_size_px": native_size_px,
        "min_alpha": min_a,
        "max_alpha": max_a,
        "edge_opaque_px": edge_opaque,
        "max_radius_px": round(max_r, 2),
        "safe_circle_ok": max_r <= float(safe_radius_px),
        "rgb565a8_bytes": len(bin_bytes),
        "mean_luma_visible": round(mean_luma, 1),
        "contrast_vs_black": round(contrast_vs_black, 2),
        "ok": len(issues) == 0,
        "issues": issues,
    }


def _paste_on_black(canvas: Image.Image, icon: Image.Image, x: int, y: int) -> None:
    patch = Image.new("RGBA", icon.size, (0, 0, 0, 255))
    patch.alpha_composite(icon)
    canvas.paste(patch.convert("RGB"), (x, y))


def render_multisize_contact_sheet(
    items: list[dict[str, Any]],
    out_path: Path,
    *,
    sizes: tuple[int, ...] = (64, 96, 128, 160),
) -> Path:
    """Renders RGB565A8-quantized contact sheet at 64/96/128/160px on AMOLED #000000."""
    font = _load_font(14)
    font_sm = _load_font(12)
    row_h = 200
    label_w = 180
    col_widths = [max(s + 36, 136) for s in sizes]
    amoled_col_w = 240
    header_h = 56
    total_w = label_w + sum(col_widths) + amoled_col_w + 30
    total_h = header_h + len(items) * row_h + 24

    sheet = Image.new("RGB", (total_w, total_h), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    dr.text((18, 16), "Nemo Graphics V2 — RGB565A8 Quantized Contact Sheet (AMOLED #000000)", fill=(53, 220, 255), font=font)

    cx = label_w
    for s, cw in zip(sizes, col_widths):
        dr.text((cx + cw // 2 - 20, 36), f"{s}px", fill=(160, 190, 205), font=font_sm)
        cx += cw
    dr.text((cx + 38, 36), "Round AMOLED (r=200)", fill=(160, 190, 205), font=font_sm)

    for r_idx, item in enumerate(items):
        y0 = header_h + r_idx * row_h
        dr.line((12, y0, total_w - 12, y0), fill=(24, 38, 48), width=1)
        dr.text((18, y0 + 68), f"{item['id']} · {item['slug']}", fill=(240, 250, 255), font=font)
        dr.text((18, y0 + 90), f"native {item['native_size_px']}px · {item['motion']}", fill=(130, 175, 195), font=font_sm)
        dr.text((18, y0 + 110), f"status: {item['review_status']}", fill=(255, 196, 92), font=font_sm)

        x_cur = label_w
        for s, cw in zip(sizes, col_widths):
            q_img = item["quantized_by_size"][s]
            px = x_cur + (cw - s) // 2
            py = y0 + (row_h - s) // 2
            _paste_on_black(sheet, q_img, px, py)
            dr.rectangle((px - 1, py - 1, px + s, py + s), outline=(28, 44, 56), width=1)
            dr.text((px + s // 2 - 22, py + s + 6), f"{item['bin_bytes_by_size'][s] // 1024} KiB", fill=(110, 145, 160), font=font_sm)
            x_cur += cw

        # Scaled-down 1:2 preview of the 466x466 round AMOLED display with r=200 safe circle
        prev_size = 180
        disp = Image.new("RGB", (466, 466), (0, 0, 0))
        dd = ImageDraw.Draw(disp)
        dd.ellipse((0, 0, 465, 465), outline=(45, 75, 92), width=3)
        dd.ellipse((33, 33, 433, 433), outline=(53, 220, 255), width=2)
        nat = item["native_size_px"]
        q_nat = item["quantized_by_size"][nat]
        _paste_on_black(disp, q_nat, 233 - nat // 2, 233 - nat // 2)
        disp_small = disp.resize((prev_size, prev_size), Image.Resampling.LANCZOS)
        sheet.paste(disp_small, (x_cur + (amoled_col_w - prev_size) // 2, y0 + (row_h - prev_size) // 2))

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_path, format="PNG")
    return out_path


def _render_legacy_reference(icon_id: str, size_px: int) -> tuple[Image.Image, str]:
    """Renders real legacy repository sprite/icon at matching size & RGB565A8."""
    legacy_motif_map = {
        "p001": ("coffee_cup", "neon"),
        "p011": ("laptop", "neon"),
        "p021": ("sun", "neon"),
        "p061": ("heart", "neon"),
    }
    if icon_id in legacy_motif_map:
        motif, style = legacy_motif_map[icon_id]
        raw = _draw_motif_canvas(motif, style)
        if raw.size != (size_px, size_px):
            raw = raw.resize((size_px, size_px), Image.Resampling.LANCZOS)
        q, _ = roundtrip_rgb565a8_image(raw)
        return q, f"legacy {style}/{motif}"

    if icon_id == "p092":
        svg_path = REPO_ROOT / "assets" / "graphics" / "neon" / "source" / "cat.svg"
        svg_txt = legacy_neon_svg(svg_path, LEGACY_NEON_COLORS["cyan"], size=size_px)
        raw = legacy_neon_raster(svg_txt, size=size_px)
        q, _ = roundtrip_rgb565a8_image(raw)
        return q, "legacy neon/cat.svg"

    blank = Image.new("RGBA", (size_px, size_px), (0, 0, 0, 0))
    return blank, "none"


def render_ab_legacy_sheet(items: list[dict[str, Any]], out_path: Path) -> Path:
    """Renders side-by-side Legacy vs V2 comparison at identical size on AMOLED #000000."""
    font = _load_font(15)
    font_sm = _load_font(12)
    compare_size = 160
    card_w = 220
    header_h = 62
    card_h = 264
    gap = 18
    total_w = 24 + len(items) * (card_w + gap)
    total_h = header_h + 2 * card_h + 36

    sheet = Image.new("RGB", (total_w, total_h), (0, 0, 0))
    dr = ImageDraw.Draw(sheet)
    dr.text(
        (20, 16),
        "Nemo Graphics V2 — A/B Comparison: Legacy (top) vs V2 Soft Neon Kawaii 2.5D (bottom) · 160px RGB565A8",
        fill=(53, 220, 255),
        font=font,
    )
    dr.text(
        (20, 38),
        "Same size (160x160), same AMOLED #000000 background, same RGB565A8 quantization. Status: review_required",
        fill=(145, 175, 190),
        font=font_sm,
    )

    for idx, item in enumerate(items):
        x0 = 20 + idx * (card_w + gap)
        leg_img, leg_label = _render_legacy_reference(item["id"], compare_size)
        v2_img = item["quantized_by_size"][compare_size]

        # Legacy card (top)
        yt = header_h
        dr.rounded_rectangle((x0, yt, x0 + card_w, yt + card_h - 14), radius=14, outline=(52, 62, 72), width=1)
        dr.text((x0 + 14, yt + 12), f"A · {leg_label}", fill=(175, 185, 195), font=font_sm)
        _paste_on_black(sheet, leg_img, x0 + (card_w - compare_size) // 2, yt + 42)
        dr.text((x0 + 14, yt + card_h - 40), f"{item['id']} ({item['slug']})", fill=(140, 155, 168), font=font_sm)

        # V2 card (bottom)
        yb = header_h + card_h
        dr.rounded_rectangle((x0, yb, x0 + card_w, yb + card_h - 14), radius=14, outline=(53, 220, 255), width=2)
        dr.text((x0 + 14, yb + 12), "B · V2 Soft Neon 2.5D", fill=(53, 220, 255), font=font_sm)
        _paste_on_black(sheet, v2_img, x0 + (card_w - compare_size) // 2, yb + 42)
        dr.text((x0 + 14, yb + card_h - 40), f"{item['id']} · {item['motion']}", fill=(235, 248, 255), font=font_sm)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_path, format="PNG")
    return out_path


def render_silent_preview_mp4(frames: list[Image.Image], fps: int, out_mp4: Path, *, canvas_px: int = 256) -> dict[str, Any]:
    """Composites RGBA frames onto #000000 AMOLED and encodes silent H.264 MP4 via ffmpeg."""
    if not frames:
        raise ValueError("Cannot render preview MP4 from empty frame list")
    out_mp4.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="nemo_preview_") as tmp_str:
        tmp = Path(tmp_str)
        for i, fr in enumerate(frames):
            bg = Image.new("RGBA", fr.size, (0, 0, 0, 255))
            bg.alpha_composite(fr)
            rgb = bg.convert("RGB")
            if rgb.size != (canvas_px, canvas_px):
                rgb = rgb.resize((canvas_px, canvas_px), Image.Resampling.NEAREST)
            rgb.save(tmp / f"frame_{i:04d}.png", format="PNG")

        cmd = [
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            "-framerate",
            str(fps),
            "-i",
            str(tmp / "frame_%04d.png"),
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv420p",
            "-an",
            "-movflags",
            "+faststart",
            str(out_mp4),
        ]
        subprocess.run(cmd, check=True)

    probe = subprocess.run(
        [
            "ffprobe",
            "-v",
            "error",
            "-select_streams",
            "v:0",
            "-count_frames",
            "-show_entries",
            "stream=nb_read_frames,r_frame_rate,width,height",
            "-of",
            "default=noprint_wrappers=1:nokey=1",
            str(out_mp4),
        ],
        check=True,
        capture_output=True,
        text=True,
    )
    lines = [ln.strip() for ln in probe.stdout.splitlines() if ln.strip()]
    return {
        "path": str(out_mp4),
        "bytes": out_mp4.stat().st_size,
        "ffprobe": lines,
        "frame_count_expected": len(frames),
        "fps": fps,
    }
