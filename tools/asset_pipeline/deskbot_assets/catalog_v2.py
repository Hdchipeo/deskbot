"""Catalog V2 loader, schema validator, and selector for Nemo Graphics V2."""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any

VALID_REVIEW_STATUSES: frozenset[str] = frozenset({
    "planned",
    "designed",
    "rendered",
    "validated",
    "review_required",
    "approved",
    "packed",
    "sim_verified",
    "device_verified",
})

VALID_PRIORITIES: frozenset[str] = frozenset({"P0", "P1"})
VALID_ANIM_KINDS: frozenset[str] = frozenset({"eye_procedural", "micro_reaction", "mini_scene"})
VALID_COLOR_MODES: frozenset[str] = frozenset({"full_color", "themeable_mask"})
_ID_RE = re.compile(r"^p\d{3}$")


def _load_json(path: Path) -> dict[str, Any]:
    if not path.is_file():
        raise FileNotFoundError(f"Missing required Graphics V2 file: {path}")
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict):
        raise ValueError(f"Expected JSON object in {path}")
    return data


def load_catalog(root: Path) -> dict[str, Any]:
    return _load_json(root / "catalog.json")


def load_animations(root: Path) -> dict[str, Any]:
    return _load_json(root / "animation_catalog.json")


def load_design_tokens(root: Path) -> dict[str, Any]:
    return _load_json(root / "design_tokens.json")


def _is_safe_rel_path(rel_path: str) -> bool:
    if not rel_path or rel_path.startswith("/") or "\\" in rel_path:
        return False
    return ".." not in Path(rel_path).parts


def validate_catalog_v2(root: Path, *, require_existing_sources: bool = False) -> list[str]:
    """Validates catalog.json, animation_catalog.json, and motion clip refs."""
    errors: list[str] = []
    try:
        cat = load_catalog(root)
        anim_doc = load_animations(root)
    except Exception as exc:  # pragma: no cover - surfaced as structured error
        return [f"Failed to load catalog files: {exc}"]

    if cat.get("schema_version") != 1:
        errors.append(f"Unsupported catalog schema_version: {cat.get('schema_version')}")

    icons = cat.get("icons")
    if not isinstance(icons, list):
        errors.append("catalog.icons must be a list")
        return errors

    if len(icons) != 100:
        errors.append(f"Expected 100 icons, found {len(icons)}")

    seen_ids: set[str] = set()
    seen_slugs: set[str] = set()
    seen_aliases: dict[str, str] = {}
    p0_count = 0

    for idx, item in enumerate(icons):
        if not isinstance(item, dict):
            errors.append(f"icons[{idx}] is not an object")
            continue
        iid = str(item.get("id", ""))
        slug = str(item.get("slug", ""))
        if not _ID_RE.match(iid):
            errors.append(f"Invalid icon id '{iid}'")
        if iid in seen_ids:
            errors.append(f"Duplicate icon id '{iid}'")
        seen_ids.add(iid)

        if not slug:
            errors.append(f"{iid}: missing slug")
        elif slug in seen_slugs:
            errors.append(f"Duplicate icon slug '{slug}'")
        seen_slugs.add(slug)

        prio = item.get("priority")
        if prio not in VALID_PRIORITIES:
            errors.append(f"{iid}: invalid priority '{prio}'")
        elif prio == "P0":
            p0_count += 1

        size = item.get("native_size_px")
        if not isinstance(size, int) or size < 16 or size > 466 or (size % 2 != 0):
            errors.append(f"{iid}: native_size_px must be even integer in [16, 466], got {size!r}")

        status = item.get("review_status")
        if status not in VALID_REVIEW_STATUSES:
            errors.append(f"{iid}: invalid review_status '{status}'")

        cmode = item.get("color_mode", "full_color")
        if cmode not in VALID_COLOR_MODES:
            errors.append(f"{iid}: invalid color_mode '{cmode}'")

        src_svg = str(item.get("source_svg", ""))
        if not _is_safe_rel_path(src_svg):
            errors.append(f"{iid}: unsafe source_svg path '{src_svg}'")
        elif require_existing_sources and not (root / src_svg).is_file():
            errors.append(f"{iid}: source_svg missing: {src_svg}")

        pivot = item.get("pivot_normalized")
        if pivot is not None:
            if (
                not isinstance(pivot, list)
                or len(pivot) != 2
                or not all(isinstance(v, (int, float)) and 0.0 <= float(v) <= 1.0 for v in pivot)
            ):
                errors.append(f"{iid}: invalid pivot_normalized {pivot!r}")

        aliases = item.get("legacy_aliases", [])
        if not isinstance(aliases, list):
            errors.append(f"{iid}: legacy_aliases must be a list")
        else:
            for alias in aliases:
                if not isinstance(alias, str) or not alias:
                    errors.append(f"{iid}: invalid legacy alias {alias!r}")
                    continue
                if alias in seen_aliases:
                    errors.append(f"Duplicate legacy alias '{alias}' in {seen_aliases[alias]} and {iid}")
                seen_aliases[alias] = iid

    if p0_count != 20:
        errors.append(f"Expected 20 P0 icons, found {p0_count}")

    anims = anim_doc.get("animations")
    if not isinstance(anims, list):
        errors.append("animation_catalog.animations must be a list")
        return errors

    if len(anims) != 40:
        errors.append(f"Expected 40 animations, found {len(anims)}")

    seen_anim_ids: set[str] = set()
    kind_counts: dict[str, int] = {k: 0 for k in VALID_ANIM_KINDS}
    for idx, anim in enumerate(anims):
        if not isinstance(anim, dict):
            errors.append(f"animations[{idx}] is not an object")
            continue
        aid = str(anim.get("id", ""))
        if not aid:
            errors.append(f"animations[{idx}]: missing id")
        elif aid in seen_anim_ids:
            errors.append(f"Duplicate animation id '{aid}'")
        seen_anim_ids.add(aid)

        kind = anim.get("kind")
        if kind not in VALID_ANIM_KINDS:
            errors.append(f"{aid}: invalid animation kind '{kind}'")
        else:
            kind_counts[kind] += 1

        dur = anim.get("duration_ms")
        if not isinstance(dur, int) or dur <= 0:
            errors.append(f"{aid}: invalid duration_ms {dur!r}")

        fps = anim.get("target_fps")
        if not isinstance(fps, int) or fps <= 0 or fps > 60:
            errors.append(f"{aid}: invalid target_fps {fps!r}")

        for ref in anim.get("icon_refs", []):
            if ref not in seen_ids:
                errors.append(f"{aid}: unresolved icon_ref '{ref}'")

    expected_kinds = {"eye_procedural": 12, "micro_reaction": 12, "mini_scene": 16}
    for k, expected in expected_kinds.items():
        if kind_counts[k] != expected:
            errors.append(f"Expected {expected} '{k}' animations, found {kind_counts[k]}")

    # Validate any authored motion clips present under motion/clips/
    clips_dir = root / "motion" / "clips"
    if clips_dir.is_dir():
        for clip_path in sorted(clips_dir.glob("*.json")):
            clip = json.loads(clip_path.read_text(encoding="utf-8"))
            icon_id = clip.get("icon_id")
            if icon_id not in seen_ids:
                errors.append(f"{clip_path.name}: unknown icon_id '{icon_id}'")
            fps = clip.get("fps", 0)
            dur = clip.get("duration_ms", 0)
            if not isinstance(fps, int) or fps <= 0 or fps > 60:
                errors.append(f"{clip_path.name}: invalid fps {fps!r}")
            if not isinstance(dur, int) or dur <= 0:
                errors.append(f"{clip_path.name}: invalid duration_ms {dur!r}")
            canvas_px = clip.get("canvas_px", 0)
            if not isinstance(canvas_px, int) or canvas_px < 16 or canvas_px > 466 or canvas_px % 2 != 0:
                errors.append(f"{clip_path.name}: invalid canvas_px {canvas_px!r}")

    return errors


def select_icons(
    catalog: dict[str, Any],
    *,
    ids: list[str] | None = None,
    priority: str | None = None,
    approved_only: bool = False,
) -> list[dict[str, Any]]:
    icons = list(catalog.get("icons", []))
    if ids:
        id_set = set(ids)
        icons = [i for i in icons if i["id"] in id_set]
        found = {i["id"] for i in icons}
        missing = [i for i in ids if i not in found]
        if missing:
            raise ValueError(f"Unknown icon ID(s): {', '.join(missing)}")
    if priority:
        if priority not in VALID_PRIORITIES:
            raise ValueError(f"Invalid priority '{priority}'")
        icons = [i for i in icons if i["priority"] == priority]
    if approved_only:
        icons = [i for i in icons if i["review_status"] in ("approved", "packed", "sim_verified", "device_verified")]
    return icons
