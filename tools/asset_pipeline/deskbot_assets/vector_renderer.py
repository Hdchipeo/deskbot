"""Offline-safe SVG sanitizer, layer transform applier, and resvg-py rasterizer."""

from __future__ import annotations

import io
import re
import xml.etree.ElementTree as ET
from typing import Any

import numpy as np
import resvg_py
from PIL import Image

from .sprite_pipeline import decode_lvgl9_bin_header, encode_lvgl9_bin

SVG_NS = "http://www.w3.org/2000/svg"
ET.register_namespace("", SVG_NS)

ALLOWED_TAGS: frozenset[str] = frozenset({
    "svg",
    "defs",
    "linearGradient",
    "radialGradient",
    "stop",
    "clipPath",
    "g",
    "path",
    "circle",
    "ellipse",
    "rect",
    "line",
    "polyline",
    "polygon",
})

FORBIDDEN_TAGS: frozenset[str] = frozenset({
    "script",
    "foreignObject",
    "image",
    "use",
    "a",
    "iframe",
    "object",
    "embed",
    "text",
    "tspan",
})

_URL_REF_RE = re.compile(r"url\(\s*([^)]+)\s*\)", re.IGNORECASE)


def _local_tag(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def sanitize_svg(svg_input: str | bytes, source_name: str = "<svg>") -> ET.Element:
    """Parses and strictly validates an inline offline SVG document."""
    raw = svg_input.decode("utf-8") if isinstance(svg_input, (bytes, bytearray)) else str(svg_input)
    if "<!DOCTYPE" in raw.upper() or "<!ENTITY" in raw.upper():
        raise ValueError(f"{source_name}: XML DTD/ENTITY declarations are forbidden")

    try:
        root = ET.fromstring(raw)
    except ET.ParseError as exc:
        raise ValueError(f"{source_name}: invalid SVG XML: {exc}") from exc

    if _local_tag(root.tag) != "svg":
        raise ValueError(f"{source_name}: root element must be <svg>")
    if "viewBox" not in root.attrib:
        raise ValueError(f"{source_name}: missing viewBox attribute")

    for node in root.iter():
        tag = _local_tag(node.tag)
        if tag in FORBIDDEN_TAGS:
            raise ValueError(f"{source_name}: forbidden SVG element <{tag}>")
        if tag not in ALLOWED_TAGS:
            raise ValueError(f"{source_name}: unsupported SVG element <{tag}>")

        for attr_key, attr_val in node.attrib.items():
            key_local = _local_tag(attr_key).lower()
            if key_local.startswith("on"):
                raise ValueError(f"{source_name}: forbidden event handler '{attr_key}'")
            if key_local in ("href", "src"):
                val = attr_val.strip()
                if not val.startswith("#"):
                    raise ValueError(f"{source_name}: external reference '{attr_key}={val}' forbidden")
            for match in _URL_REF_RE.finditer(attr_val):
                target = match.group(1).strip().strip("'\"")
                if not target.startswith("#"):
                    raise ValueError(f"{source_name}: external url() ref '{target}' forbidden")

    return root


def apply_layer_transforms(
    svg_text: str,
    layer_states: dict[str, dict[str, float]],
    layer_pivots: dict[str, list[float]] | None = None,
    source_name: str = "<svg>",
) -> str:
    """Applies non-destructive per-layer transforms and opacity by <g id='...'>."""
    root = sanitize_svg(svg_text, source_name=source_name)
    pivots = layer_pivots or {}

    for node in root.iter():
        node_id = node.attrib.get("id")
        if not node_id or node_id not in layer_states:
            continue
        state = layer_states[node_id]
        px, py = pivots.get(node_id, [128.0, 128.0])

        tx = float(state.get("translate_x", 0.0))
        ty = float(state.get("translate_y", 0.0))
        rot = float(state.get("rotate_deg", 0.0))
        sc_uniform = float(state.get("scale", 1.0))
        sx = float(state.get("scale_x", sc_uniform))
        sy = float(state.get("scale_y", sc_uniform))

        ops: list[str] = []
        if abs(tx) > 1e-4 or abs(ty) > 1e-4:
            ops.append(f"translate({tx:.3f} {ty:.3f})")
        if abs(rot) > 1e-4:
            ops.append(f"rotate({rot:.3f} {px:.3f} {py:.3f})")
        if abs(sx - 1.0) > 1e-4 or abs(sy - 1.0) > 1e-4:
            ops.append(f"translate({px:.3f} {py:.3f}) scale({sx:.4f} {sy:.4f}) translate({-px:.3f} {-py:.3f})")

        if ops:
            existing = node.attrib.get("transform", "").strip()
            node.attrib["transform"] = " ".join([existing, *ops]).strip() if existing else " ".join(ops)

        if "opacity" in state:
            opa = max(0.0, min(1.0, float(state["opacity"])))
            node.attrib["opacity"] = f"{opa:.4f}"

    return ET.tostring(root, encoding="unicode")


def rasterize_svg(
    svg_text: str,
    size_px: int,
    *,
    supersample: int = 2,
    source_name: str = "<svg>",
) -> Image.Image:
    """Rasterizes a sanitized SVG via resvg-py into an even-sized RGBA PIL Image."""
    sanitize_svg(svg_text, source_name=source_name)
    if size_px < 2 or size_px > 466 or (size_px % 2 != 0):
        raise ValueError(f"Target size_px must be even integer in [2, 466], got {size_px}")
    ss = max(1, min(4, int(supersample)))
    render_dim = size_px * ss
    png_bytes = resvg_py.svg_to_bytes(
        svg_string=svg_text,
        width=render_dim,
        height=render_dim,
        skip_system_fonts=True,
    )
    img = Image.open(io.BytesIO(png_bytes)).convert("RGBA")
    if img.size != (size_px, size_px):
        img = img.resize((size_px, size_px), Image.Resampling.LANCZOS)
    return img


def decode_lvgl9_rgb565a8_to_rgba(data: bytes) -> Image.Image:
    """Decodes an LVGL 9.5 RGB565A8 binary sprite back to straight RGBA for QA preview."""
    hdr = decode_lvgl9_bin_header(data)
    if hdr["cf"] != 0x14:
        raise ValueError(f"Expected RGB565A8 (0x14), got 0x{hdr['cf']:02X}")
    w, h = hdr["width"], hdr["height"]
    offset_rgb = 12
    rgb_bytes_len = w * h * 2
    rgb565 = np.frombuffer(data[offset_rgb : offset_rgb + rgb_bytes_len], dtype="<u2").reshape((h, w))
    alpha = np.frombuffer(data[offset_rgb + rgb_bytes_len :], dtype=np.uint8).reshape((h, w))

    r5 = (rgb565 >> 11) & 0x1F
    g6 = (rgb565 >> 5) & 0x3F
    b5 = rgb565 & 0x1F
    r = ((r5 << 3) | (r5 >> 2)).astype(np.uint8)
    g = ((g6 << 2) | (g6 >> 4)).astype(np.uint8)
    b = ((b5 << 3) | (b5 >> 2)).astype(np.uint8)

    rgba = np.stack([r, g, b, alpha], axis=-1)
    return Image.fromarray(rgba, mode="RGBA")


def roundtrip_rgb565a8_image(img: Image.Image) -> tuple[Image.Image, bytes]:
    """Encodes image to LVGL 9.5 RGB565A8 .bin, verifies header, and decodes back."""
    bin_bytes = encode_lvgl9_bin(img, with_alpha=True)
    decode_lvgl9_bin_header(bin_bytes)
    quantized = decode_lvgl9_rgb565a8_to_rgba(bin_bytes)
    return quantized, bin_bytes
