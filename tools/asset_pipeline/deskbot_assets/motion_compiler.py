"""Deterministic keyframe motion compiler for SVG layer animations."""

from __future__ import annotations

import hashlib
import math
from pathlib import Path
from typing import Any

from PIL import Image

from .vector_renderer import apply_layer_transforms, rasterize_svg


def ease_value(u: float, ease: str) -> float:
    t = max(0.0, min(1.0, float(u)))
    if ease == "linear":
        return t
    if ease == "step":
        return 0.0 if t < 1.0 else 1.0
    if ease == "ease_in":
        return t * t * t
    if ease == "ease_out":
        return 1.0 - (1.0 - t) ** 3
    if ease == "ease_in_out":
        return 4.0 * t * t * t if t < 0.5 else 1.0 - ((-2.0 * t + 2.0) ** 3) / 2.0
    if ease == "ease_in_out_sine":
        return -(math.cos(math.pi * t) - 1.0) / 2.0
    if ease == "ease_out_back":
        c1 = 1.70158
        c3 = c1 + 1.0
        return 1.0 + c3 * ((t - 1.0) ** 3) + c1 * ((t - 1.0) ** 2)
    raise ValueError(f"Unsupported easing curve: '{ease}'")


def sample_track(keys: list[dict[str, Any]], t_ms: float) -> float:
    if not keys:
        raise ValueError("Track has no keyframes")
    sorted_keys = sorted(keys, key=lambda k: float(k["ms"]))
    if t_ms <= float(sorted_keys[0]["ms"]):
        return float(sorted_keys[0]["value"])
    if t_ms >= float(sorted_keys[-1]["ms"]):
        return float(sorted_keys[-1]["value"])

    for left, right in zip(sorted_keys, sorted_keys[1:]):
        t0 = float(left["ms"])
        t1 = float(right["ms"])
        if t0 <= t_ms <= t1:
            span = t1 - t0
            if span <= 0.0:
                return float(right["value"])
            u = (t_ms - t0) / span
            e = ease_value(u, str(left.get("ease", "linear")))
            v0 = float(left["value"])
            v1 = float(right["value"])
            return v0 + (v1 - v0) * e

    return float(sorted_keys[-1]["value"])


def compute_union_bbox(frames: list[Image.Image], alpha_threshold: int = 8) -> tuple[int, int, int, int] | None:
    union: list[int] | None = None
    for frame in frames:
        alpha = frame.getchannel("A")
        mask = alpha.point(lambda a: 255 if a >= alpha_threshold else 0)
        bbox = mask.getbbox()
        if bbox is None:
            continue
        if union is None:
            union = list(bbox)
        else:
            union[0] = min(union[0], bbox[0])
            union[1] = min(union[1], bbox[1])
            union[2] = max(union[2], bbox[2])
            union[3] = max(union[3], bbox[3])
    return tuple(union) if union is not None else None  # type: ignore[return-value]


def compute_clip_input_hash(clip_spec: dict[str, Any], svg_bytes: bytes) -> str:
    import json

    digest = hashlib.sha256()
    digest.update(svg_bytes)
    digest.update(b"\0")
    digest.update(json.dumps(clip_spec, sort_keys=True, separators=(",", ":")).encode("utf-8"))
    return digest.hexdigest()


def evaluate_motion_clip(
    clip_spec: dict[str, Any],
    svg_path: Path,
    *,
    supersample: int = 2,
) -> tuple[list[Image.Image], list[int], list[int], dict[str, Any]]:
    """Compiles a motion JSON clip against its master SVG into RGBA frames.

    Returns (frames, timestamps_ms, durations_ms, metadata).
    Never appends a duplicate loop endpoint frame.
    """
    svg_bytes = svg_path.read_bytes()
    svg_text = svg_bytes.decode("utf-8")

    clip_id = str(clip_spec["id"])
    fps = int(clip_spec["fps"])
    duration_ms = int(clip_spec["duration_ms"])
    canvas_px = int(clip_spec["canvas_px"])
    loop = bool(clip_spec.get("loop", True))
    pivot_norm = clip_spec.get("pivot_normalized", [0.5, 0.5])
    layer_pivots = clip_spec.get("layer_pivots", {})
    tracks = list(clip_spec.get("tracks", []))

    if fps <= 0 or fps > 60:
        raise ValueError(f"{clip_id}: fps must be in 1..60, got {fps}")
    if duration_ms <= 0:
        raise ValueError(f"{clip_id}: duration_ms must be > 0, got {duration_ms}")

    frame_count = max(1, round(duration_ms * fps / 1000.0))
    step_ms = round(1000.0 / fps)

    frames: list[Image.Image] = []
    timestamps_ms: list[int] = []
    durations_ms: list[int] = []

    for i in range(frame_count):
        t_ms = round(i * duration_ms / frame_count) if loop else min(duration_ms, i * step_ms)
        if i + 1 < frame_count:
            next_t = round((i + 1) * duration_ms / frame_count) if loop else min(duration_ms, (i + 1) * step_ms)
            dur_ms = max(1, next_t - t_ms)
        else:
            dur_ms = max(1, duration_ms - t_ms) if duration_ms > t_ms else step_ms

        layer_states: dict[str, dict[str, float]] = {}
        for tr in tracks:
            layer = str(tr["layer"])
            prop = str(tr["property"])
            val = sample_track(list(tr["keys"]), float(t_ms))
            layer_states.setdefault(layer, {})[prop] = val

        frame_svg = apply_layer_transforms(
            svg_text,
            layer_states,
            layer_pivots=layer_pivots,
            source_name=f"{svg_path.name}@{t_ms}ms",
        )
        frames.append(rasterize_svg(frame_svg, canvas_px, supersample=supersample, source_name=svg_path.name))
        timestamps_ms.append(int(t_ms))
        durations_ms.append(int(dur_ms))

    meta: dict[str, Any] = {
        "id": clip_id,
        "icon_id": clip_spec["icon_id"],
        "fps": fps,
        "duration_ms": duration_ms,
        "loop": loop,
        "frame_count": len(frames),
        "canvas_px": canvas_px,
        "pivot_normalized": pivot_norm,
        "union_bbox": compute_union_bbox(frames),
        "input_hash": compute_clip_input_hash(clip_spec, svg_bytes),
    }
    return frames, timestamps_ms, durations_ms, meta
