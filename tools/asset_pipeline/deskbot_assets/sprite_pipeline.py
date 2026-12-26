"""LVGL 9.5 RGB565 / RGB565A8 binary image encoder and PNG optimizer for Deskbot-2."""

from __future__ import annotations

import os
import struct
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

LV_IMAGE_HEADER_MAGIC = 0x19
LV_COLOR_FORMAT_RGB565 = 0x12
LV_COLOR_FORMAT_RGB565A8 = 0x14
_HEADER_FMT = "<BBHHHHH"
_HEADER_SIZE = struct.calcsize(_HEADER_FMT)  # 12 bytes


def _apply_circle_mask(rgba: Image.Image) -> Image.Image:
    w, h = rgba.size
    yy, xx = np.ogrid[:h, :w]
    cx = (w - 1) * 0.5
    cy = (h - 1) * 0.5
    r = max(1.0, min(cx, cy))
    dist = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2)
    arr = np.asarray(rgba, dtype=np.uint8).copy()
    arr[dist > r] = 0
    return Image.fromarray(arr, mode="RGBA")


def encode_lvgl9_bin(img: Image.Image, with_alpha: bool = True) -> bytes:
    """Encodes a PIL Image into LVGL 9.5 .bin format (RGB565 or RGB565A8)."""
    rgba = img.convert("RGBA")
    w, h = rgba.size
    if w <= 0 or h <= 0:
        raise ValueError(f"Invalid image dimensions: {w}x{h}")

    arr = np.asarray(rgba, dtype=np.uint16)
    r = arr[..., 0]
    g = arr[..., 1]
    b = arr[..., 2]
    rgb565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    rgb565_bytes = rgb565.astype("<u2").tobytes()

    cf = LV_COLOR_FORMAT_RGB565A8 if with_alpha else LV_COLOR_FORMAT_RGB565
    stride = w * 2
    header = struct.pack(_HEADER_FMT, LV_IMAGE_HEADER_MAGIC, cf, 0, w, h, stride, 0)
    if with_alpha:
        alpha_bytes = np.asarray(rgba, dtype=np.uint8)[..., 3].tobytes()
        return header + rgb565_bytes + alpha_bytes
    return header + rgb565_bytes


def decode_lvgl9_bin_header(data: bytes) -> dict[str, Any]:
    if len(data) < _HEADER_SIZE:
        raise ValueError("Binary image shorter than 12-byte LVGL header")
    magic, cf, flags, w, h, stride, _res = struct.unpack_from(_HEADER_FMT, data, 0)
    if magic != LV_IMAGE_HEADER_MAGIC:
        raise ValueError(f"Bad LVGL9 magic: 0x{magic:02X}")
    if w <= 0 or h <= 0:
        raise ValueError(f"Invalid LVGL9 dimensions: {w}x{h}")
    expected_stride = w * 2
    expected_pixels = w * h
    if cf == LV_COLOR_FORMAT_RGB565:
        expected_body = expected_pixels * 2
    elif cf == LV_COLOR_FORMAT_RGB565A8:
        expected_body = expected_pixels * 3
    else:
        raise ValueError(f"Unsupported color format: 0x{cf:02X}")
    if stride != expected_stride:
        raise ValueError(f"Stride mismatch: got {stride}, expected {expected_stride} for width={w}")
    if len(data) != _HEADER_SIZE + expected_body:
        raise ValueError(f"Length mismatch: got {len(data)}, expected {_HEADER_SIZE + expected_body}")
    return {
        "magic": magic,
        "cf": cf,
        "flags": flags,
        "width": w,
        "height": h,
        "stride": stride,
        "bytes": len(data),
    }


def convert_sprite(
    src: Path,
    dst: Path,
    size: int = 64,
    fmt: str = "rgb565a8",
    circular_mask: bool = False,
) -> dict[str, Any]:
    if fmt not in ("rgb565a8", "rgb565", "png"):
        raise ValueError(f"Unsupported sprite format '{fmt}'")
    if not src.is_file():
        raise FileNotFoundError(f"Source sprite not found: {src}")

    target_dim = max(2, min(466, int(size)) & ~1)
    with Image.open(src) as im:
        rgba = im.convert("RGBA")
        if rgba.size != (target_dim, target_dim):
            rgba.thumbnail((target_dim, target_dim), Image.Resampling.LANCZOS)
            canvas = Image.new("RGBA", (target_dim, target_dim), (0, 0, 0, 0 if fmt != "rgb565" else 255))
            ox = (target_dim - rgba.width) // 2
            oy = (target_dim - rgba.height) // 2
            canvas.alpha_composite(rgba, (ox, oy))
            rgba = canvas
        if circular_mask:
            rgba = _apply_circle_mask(rgba)

    dst = dst.with_suffix(".png" if fmt == "png" else ".bin")
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.stem}.tmp{dst.suffix}")

    try:
        if fmt == "png":
            rgba.save(tmp, format="PNG", optimize=True)
        elif fmt == "rgb565":
            bg = Image.new("RGBA", rgba.size, (0, 0, 0, 255))
            bg.alpha_composite(rgba)
            payload = encode_lvgl9_bin(bg, with_alpha=False)
            tmp.write_bytes(payload)
            decode_lvgl9_bin_header(payload)
        else:
            payload = encode_lvgl9_bin(rgba, with_alpha=True)
            tmp.write_bytes(payload)
            decode_lvgl9_bin_header(payload)
        os.replace(tmp, dst)
    finally:
        if tmp.exists():
            tmp.unlink(missing_ok=True)

    return {
        "path": str(dst),
        "format": fmt,
        "width": target_dim,
        "height": target_dim,
        "bytes": dst.stat().st_size,
    }
