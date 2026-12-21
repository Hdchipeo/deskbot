"""SD bundle compiler, bilingual gif_index/music_index/eye_themes generator, and verifier."""

from __future__ import annotations

import importlib.util
import json
import re
import shutil
import sys
from pathlib import Path
from typing import Any

from .audio_pipeline import SUPPORTED_AUDIO_EXTS, probe_audio, transcode_to_opus
from .gif_pipeline import MAX_CO5300_GIF_DIM, normalize_gif, probe_gif
from .sprite_pipeline import convert_sprite, decode_lvgl9_bin_header

STANDARD_SD_DIRS: list[str] = [
    "config",
    "scenarios",
    "scenarios/conversation",
    "scenarios/daily",
    "scenarios/emotion_expr",
    "scenarios/games",
    "scenarios/holiday",
    "scenarios/mood",
    "scenarios/music",
    "scenarios/custom",
    "sounds",
    "sounds/packs",
    "sounds/alarms",
    "sounds/relax",
    "sounds/notify",
    "sounds/sfx",
    "sounds/voice",
    "music",
    "media",
    "media/eyes",
    "media/eyes/overlays",
    "media/sprites",
    "media/sprites/neon",
    "media/sprites/pixel",
    "media/sprites/kawaii",
    "media/sprites/flat",
    "media/sprites/scifi",
    "media/gifs",
    "media/gifs/meme",
    "media/gifs/bg",
    "media/gifs/explain",
    "media/gifs/emotion",
    "media/gifs/holiday",
    "media/wallpapers",
    "models",
    "fonts",
    "backup",
    "logs",
]

DEFAULT_EYE_THEMES: list[dict[str, Any]] = [
    {"name": "emo_classic", "primary_hex": "#35DCFF", "glow_hex": "#00A8E8", "blush_hex": "#FF6B9D", "override_emotion_color": False, "corner_scale": 1.0, "scanline_fx": False, "blink_sound": True, "blink_vol_pct": 32},
    {"name": "warm_amber", "primary_hex": "#FFB347", "glow_hex": "#CC7018", "blush_hex": "#FF7B88", "override_emotion_color": True, "corner_scale": 1.0, "scanline_fx": False, "blink_sound": True, "blink_vol_pct": 32},
    {"name": "kawaii_sakura", "primary_hex": "#FF77B7", "glow_hex": "#D9458C", "blush_hex": "#FF5C93", "override_emotion_color": True, "corner_scale": 1.12, "scanline_fx": False, "blink_sound": True, "blink_vol_pct": 30},
    {"name": "cyber_mint", "primary_hex": "#00FFA3", "glow_hex": "#009960", "blush_hex": "#FF2E93", "override_emotion_color": True, "corner_scale": 0.55, "scanline_fx": False, "blink_sound": True, "blink_vol_pct": 32},
    {"name": "matrix_pixel", "primary_hex": "#39FF14", "glow_hex": "#188A08", "blush_hex": "#55FF77", "override_emotion_color": True, "corner_scale": 0.42, "scanline_fx": True, "blink_sound": True, "blink_vol_pct": 28},
    {"name": "golden_sunset", "primary_hex": "#FFD166", "glow_hex": "#E07A22", "blush_hex": "#FF6B8B", "override_emotion_color": True, "corner_scale": 1.0, "scanline_fx": False, "blink_sound": True, "blink_vol_pct": 32},
    {"name": "ice_crystal", "primary_hex": "#A8F9FF", "glow_hex": "#4EC5E6", "blush_hex": "#FF9EC4", "override_emotion_color": True, "corner_scale": 0.85, "scanline_fx": False, "blink_sound": True, "blink_vol_pct": 30},
    {"name": "night_red", "primary_hex": "#FF4D4D", "glow_hex": "#8A1818", "blush_hex": "#CC3355", "override_emotion_color": True, "corner_scale": 0.90, "scanline_fx": False, "blink_sound": False, "blink_vol_pct": 20},
]

_GIF_CAT_SYNONYMS: dict[str, str] = {
    "meme": "meme,hai huoc,funny,reaction,troll",
    "bg": "background,nen,wallpaper,ambient",
    "explain": "explain,giai thich,mo ta,minh hoa",
    "emotion": "emotion,cam xuc,mood,bieu cam",
    "holiday": "holiday,le hoi,chuc mung,party",
}

_KNOWN_SUBDIRS = {
    "conversation",
    "daily",
    "emotion_expr",
    "games",
    "holiday",
    "mood",
    "music",
    "custom",
}


def load_scenario_codec():
    repo_root = Path(__file__).resolve().parents[3]
    codec_path = repo_root / "tools" / "scenario_studio" / "codec.py"
    spec = importlib.util.spec_from_file_location("deskbot_scenario_codec", codec_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Cannot load scenario codec from {codec_path}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["deskbot_scenario_codec"] = mod
    spec.loader.exec_module(mod)
    return mod


def ensure_sd_tree(out_dir: Path) -> None:
    for rel in STANDARD_SD_DIRS:
        (out_dir / rel).mkdir(parents=True, exist_ok=True)


def _route_scenario_subdir(jf: Path, scenarios_root: Path, cat: str, codec: Any) -> str:
    try:
        rel_parts = jf.relative_to(scenarios_root).parts
        if len(rel_parts) >= 2 and rel_parts[0] in _KNOWN_SUBDIRS:
            return rel_parts[0]
    except ValueError:
        pass
    return codec._category_sd_subdir(cat)


def compile_scenarios_tree(scenarios_root: Path, sd_out_dir: Path) -> list[dict[str, Any]]:
    codec = load_scenario_codec()
    exported: list[dict[str, Any]] = []
    if not scenarios_root.is_dir():
        return exported

    json_files = sorted(
        p for p in scenarios_root.rglob("*.deskbot.json")
        if "dist" not in p.relative_to(scenarios_root).parts and not p.name.startswith(".")
    )
    for jf in json_files:
        src = json.loads(jf.read_text(encoding="utf-8"))
        name = re.sub(r"[^a-zA-Z0-9_-]", "_", str(src.get("name", jf.stem.replace(".deskbot", ""))).strip())[:31]
        if not name:
            continue
        src["name"] = name
        dbs_bytes = codec.encode_dbs(src, version=codec.DBS_VERSION)
        dec = codec.decode_dbs(dbs_bytes)
        if dec["name"] != name:
            raise AssertionError(f"Round-trip verification failed for {jf}")

        subdir = _route_scenario_subdir(jf, scenarios_root, str(dec.get("category", "idle_play")), codec)
        rel_path = f"scenarios/{subdir}/{name}.dbs"
        dst = sd_out_dir / rel_path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(dbs_bytes)
        exported.append({
            "name": name,
            "family": dec.get("family", name.split("__v")[0]),
            "path": rel_path,
            "category": dec["category"],
            "context_mode": dec.get("context_mode", "full"),
            "tags": dec.get("tags", ""),
            "bytes": len(dbs_bytes),
            "media_asset": dec.get("media_asset", ""),
            "bg_media_asset": dec.get("bg_media_asset", ""),
            "audio_assets": [ak.get("asset", "") for ak in dec.get("audio_keys", []) if ak.get("asset")],
        })
    return exported


def ingest_assets_directory(assets_src: Path, sd_out_dir: Path, force: bool = False) -> dict[str, int]:
    """Optional bulk ingestion from a structured raw assets folder into normalized SD outputs."""
    counts = {"audio": 0, "gifs": 0, "sprites": 0}
    if not assets_src.is_dir():
        return counts

    # 1. Audio folders
    audio_map = [
        ("sounds/packs", "sfx"),
        ("sounds/sfx", "sfx"),
        ("sounds/voice", "voice"),
        ("sounds/notify", "notify"),
        ("sounds/alarms", "alarm"),
        ("sounds/relax", "relax"),
        ("music", "music"),
    ]
    for rel_folder, profile in audio_map:
        src_sub = assets_src / rel_folder
        if not src_sub.is_dir():
            continue
        for f in sorted(src_sub.rglob("*")):
            if not f.is_file() or f.name.startswith(".") or f.suffix.lower() not in SUPPORTED_AUDIO_EXTS:
                continue
            rel = f.relative_to(src_sub)
            dst = (sd_out_dir / rel_folder / rel).with_suffix(".ogg")
            transcode_to_opus(f, dst, profile=profile, force=force)
            counts["audio"] += 1

    # 2. GIF folders
    gifs_src = assets_src / "media" / "gifs"
    if gifs_src.is_dir():
        for f in sorted(gifs_src.rglob("*")):
            if not f.is_file() or f.name.startswith(".") or f.suffix.lower() not in (".gif", ".webp"):
                continue
            rel = f.relative_to(gifs_src)
            preset = rel.parts[0] if len(rel.parts) >= 2 and rel.parts[0] in ("meme", "bg", "explain", "emotion", "holiday") else "meme"
            dst = (sd_out_dir / "media" / "gifs" / rel).with_suffix(".gif")
            normalize_gif(f, dst, preset=preset)
            counts["gifs"] += 1

    # 3. Eye overlays / sprites / wallpapers
    sprites_src = assets_src / "media" / "sprites"
    if sprites_src.is_dir():
        for f in sorted(sprites_src.rglob("*")):
            if not f.is_file() or f.name.startswith("."):
                continue
            ext = f.suffix.lower()
            rel = f.relative_to(sprites_src)
            if ext == ".bin":
                dst = sd_out_dir / "media" / "sprites" / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(f, dst)
                counts["sprites"] += 1
            elif ext in (".png", ".jpg", ".jpeg", ".webp"):
                dst = (sd_out_dir / "media" / "sprites" / rel).with_suffix(".bin")
                convert_sprite(f, dst, size=64, fmt="rgb565a8", circular_mask=False)
                counts["sprites"] += 1

    wall_src = assets_src / "media" / "wallpapers"
    if wall_src.is_dir():
        for f in sorted(wall_src.rglob("*")):
            if not f.is_file() or f.name.startswith("."):
                continue
            ext = f.suffix.lower()
            rel = f.relative_to(wall_src)
            if ext == ".bin":
                dst = sd_out_dir / "media" / "wallpapers" / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(f, dst)
                counts["sprites"] += 1
            elif ext in (".png", ".jpg", ".jpeg", ".webp"):
                dst = (sd_out_dir / "media" / "wallpapers" / rel).with_suffix(".bin")
                convert_sprite(f, dst, size=466, fmt="rgb565", circular_mask=True)
                counts["sprites"] += 1

    eyes_src = assets_src / "media" / "eyes"
    if eyes_src.is_dir():
        for f in sorted(eyes_src.rglob("*")):
            if not f.is_file() or f.name.startswith("."):
                continue
            ext = f.suffix.lower()
            rel = f.relative_to(eyes_src)
            if ext == ".gif":
                dst = sd_out_dir / "media" / "eyes" / rel
                normalize_gif(f, dst, preset="eye_overlay")
                counts["gifs"] += 1
            elif ext == ".bin":
                dst = sd_out_dir / "media" / "eyes" / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(f, dst)
                counts["sprites"] += 1
            elif ext in (".png", ".webp"):
                dst = (sd_out_dir / "media" / "eyes" / rel).with_suffix(".bin")
                convert_sprite(f, dst, size=120, fmt="rgb565a8", circular_mask=False)
                counts["sprites"] += 1

    return counts


def build_gif_index(sd_out_dir: Path, tags_override_path: Path | None = None) -> dict[str, Any]:
    gifs_dir = sd_out_dir / "media" / "gifs"
    gifs_dir.mkdir(parents=True, exist_ok=True)

    overrides: dict[str, str] = {}
    if tags_override_path is None:
        default_override = gifs_dir / "gif_tags_override.json"
        if default_override.is_file():
            tags_override_path = default_override
    if tags_override_path and tags_override_path.is_file():
        overrides = json.loads(tags_override_path.read_text(encoding="utf-8"))

    items: list[dict[str, Any]] = []
    for gf in sorted(gifs_dir.rglob("*.gif")):
        if gf.name.startswith("."):
            continue
        rel_media = f"gifs/{gf.relative_to(gifs_dir).as_posix()}"
        parts = gf.relative_to(gifs_dir).parts
        cat = parts[0] if len(parts) >= 2 else "general"
        info = probe_gif(gf)
        stem_words = [w for w in re.split(r"[_\-\s]+", gf.stem.lower()) if w]
        tag_tokens = list(dict.fromkeys(stem_words + [cat] + _GIF_CAT_SYNONYMS.get(cat, "").split(",")))
        if rel_media in overrides:
            extra = [t.strip().lower() for t in str(overrides[rel_media]).split(",") if t.strip()]
            tag_tokens = list(dict.fromkeys(tag_tokens + extra))
        items.append({
            "path": rel_media,
            "cat": cat,
            "w": info["width"],
            "h": info["height"],
            "frames": info["frames"],
            "bytes": info["bytes"],
            "tags": ",".join(t for t in tag_tokens if t),
        })

    doc = {"schema_version": 1, "count": len(items), "items": items}
    (gifs_dir / "gif_index.json").write_text(
        json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return doc


def build_music_index(sd_out_dir: Path) -> dict[str, Any]:
    music_dir = sd_out_dir / "music"
    music_dir.mkdir(parents=True, exist_ok=True)
    tracks: list[dict[str, Any]] = []

    for mf in sorted(music_dir.rglob("*")):
        if not mf.is_file() or mf.name.startswith(".") or mf.suffix.lower() not in (".ogg", ".wav"):
            continue
        rel = mf.relative_to(music_dir)
        genre = rel.parts[0] if len(rel.parts) >= 2 else "general"
        bpm = 0
        m_bpm = re.search(r"(\d{2,3})bpm", mf.stem.lower())
        if m_bpm:
            bpm = int(m_bpm.group(1))
        title = re.sub(r"[_-]\d{2,3}bpm$", "", mf.stem, flags=re.IGNORECASE).replace("_", " ").strip()
        try:
            info = probe_audio(mf)
            dur_s = info["duration_s"]
        except Exception:
            dur_s = 0.0
        tracks.append({
            "path": f"music/{rel.as_posix()}",
            "title": title or mf.stem,
            "genre": genre,
            "bpm": bpm,
            "duration_s": dur_s,
            "bytes": mf.stat().st_size,
        })

    doc = {"schema_version": 1, "count": len(tracks), "tracks": tracks}
    (music_dir / "music_index.json").write_text(
        json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return doc


def write_eye_themes_config(sd_out_dir: Path) -> dict[str, Any]:
    cfg_dir = sd_out_dir / "config"
    cfg_dir.mkdir(parents=True, exist_ok=True)
    doc = {"schema_version": 1, "themes": DEFAULT_EYE_THEMES}
    (cfg_dir / "eye_themes.json").write_text(
        json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return doc


def build_master_manifest(
    sd_out_dir: Path,
    scenarios_meta: list[dict[str, Any]],
    gif_index: dict[str, Any],
    music_index: dict[str, Any],
) -> dict[str, Any]:
    return load_scenario_codec().write_bundle_manifest(sd_out_dir, scenarios_meta)


def build_sd_bundle(
    scenarios_dir: Path,
    out_dir: Path,
    assets_src: Path | None = None,
    tags_override: Path | None = None,
    force: bool = False,
) -> dict[str, Any]:
    ensure_sd_tree(out_dir)
    if assets_src is not None:
        ingest_assets_directory(assets_src, out_dir, force=force)
    scenarios_meta = compile_scenarios_tree(scenarios_dir, out_dir)
    gif_index = build_gif_index(out_dir, tags_override_path=tags_override)
    music_index = build_music_index(out_dir)
    write_eye_themes_config(out_dir)
    return build_master_manifest(out_dir, scenarios_meta, gif_index, music_index)


def verify_sd_bundle(sd_dir: Path) -> tuple[bool, list[str]]:
    errors: list[str] = []
    if not sd_dir.is_dir():
        return False, [f"Bundle directory does not exist: {sd_dir}"]

    codec = load_scenario_codec()
    scenario_files: dict[str, dict[str, Any]] = {}
    for dbs_file in sorted((sd_dir / "scenarios").rglob("*.dbs")) if (sd_dir / "scenarios").is_dir() else []:
        try:
            sc = codec.decode_dbs(dbs_file.read_bytes())
            scenario_files[dbs_file.relative_to(sd_dir).as_posix()] = sc
            refs = [sc.get("media_asset", ""), sc.get("bg_media_asset", "")]
            refs += [ak.get("asset", "") for ak in sc.get("audio_keys", [])]
            for rel in refs:
                if rel and codec.resolve_bundle_asset(sd_dir, rel) is None:
                    errors.append(f"Missing/unsafe asset: {sc['name']} -> {rel}")
        except Exception as exc:
            errors.append(f"Corrupt .dbs {dbs_file.relative_to(sd_dir)}: {exc}")

    for gif_file in sorted((sd_dir / "media").rglob("*.gif")) if (sd_dir / "media").is_dir() else []:
        try:
            gi = probe_gif(gif_file)
            if (
                gi["width"] <= 0
                or gi["height"] <= 0
                or gi["width"] > MAX_CO5300_GIF_DIM
                or gi["height"] > MAX_CO5300_GIF_DIM
                or (gi["width"] % 2) != 0
                or (gi["height"] % 2) != 0
            ):
                errors.append(f"GIF out of CO5300 bounds/even ({gi['width']}x{gi['height']}): {gif_file.relative_to(sd_dir)}")
        except Exception as exc:
            errors.append(f"Invalid GIF {gif_file.relative_to(sd_dir)}: {exc}")

    for bin_file in sorted((sd_dir / "media").rglob("*.bin")) if (sd_dir / "media").is_dir() else []:
        try:
            decode_lvgl9_bin_header(bin_file.read_bytes())
        except Exception as exc:
            errors.append(f"Invalid LVGL9 .bin {bin_file.relative_to(sd_dir)}: {exc}")

    for audio_file in sorted(sd_dir.rglob("*.ogg")):
        if audio_file.name.startswith("."):
            continue
        try:
            ai = probe_audio(audio_file)
            if ai["codec"] != "opus" or ai["channels"] != 1 or ai["sample_rate"] not in (24000, 48000):
                errors.append(f"Non-compliant Opus {audio_file.relative_to(sd_dir)}: {ai}")
        except Exception as exc:
            errors.append(f"Unreadable audio {audio_file.relative_to(sd_dir)}: {exc}")

    for req_json in [
        sd_dir / "deskbot.json",
        sd_dir / "config" / "eye_themes.json",
        sd_dir / "media" / "gifs" / "gif_index.json",
        sd_dir / "music" / "music_index.json",
    ]:
        if not req_json.is_file():
            errors.append(f"Missing manifest: {req_json.relative_to(sd_dir)}")
        else:
            try:
                parsed = json.loads(req_json.read_text(encoding="utf-8"))
                if req_json.name == "deskbot.json":
                    rows = parsed.get("scenarios", [])
                    if parsed.get("scenario_count") != len(scenario_files) or len(rows) != len(scenario_files):
                        errors.append("deskbot.json scenario_count does not match .dbs files")
                    if {row["path"] for row in rows} != set(scenario_files) or len(rows) != len(scenario_files):
                        errors.append("deskbot.json scenario paths do not match .dbs files")
                    for row in rows:
                        sc = scenario_files.get(row["path"])
                        if sc and (row.get("name") != sc["name"] or row.get("bytes") != (sd_dir / row["path"]).stat().st_size):
                            errors.append(f"deskbot.json stale scenario metadata: {row['path']}")
                    for field, directory, exts in [
                        ("gif_count", "media/gifs", {".gif"}),
                        ("sound_file_count", "sounds", {".ogg", ".wav"}),
                        ("music_count", "music", {".ogg", ".wav"}),
                        ("sprite_count", "media/sprites", {".bin", ".png"}),
                        ("wallpaper_count", "media/wallpapers", {".bin", ".png"}),
                        ("eye_overlay_count", "media/eyes", {".bin", ".png", ".gif"}),
                    ]:
                        actual = sum(1 for p in (sd_dir / directory).rglob("*") if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in exts)
                        if parsed.get(field) != actual:
                            errors.append(f"deskbot.json stale {field}: expected {actual}")
                    actual_audio = {p.relative_to(sd_dir).as_posix() for p in (sd_dir / "sounds").rglob("*") if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in (".ogg", ".wav")}
                    if set(parsed.get("audio_files", [])) != actual_audio:
                        errors.append("deskbot.json audio_files do not match sound files")
                    families = {sc.get("family", sc["name"].split("__v")[0]) for sc in scenario_files.values()}
                    if parsed.get("family_count") != len(families):
                        errors.append("deskbot.json family_count does not match .dbs files")
                    actual_bytes = sum(p.stat().st_size for p in sd_dir.rglob("*") if p.is_file() and p != sd_dir / "deskbot.json")
                    if parsed.get("total_bytes") != actual_bytes:
                        errors.append("deskbot.json total_bytes does not match payload files")
                    m_refs = parsed.get("missing_refs") or []
                    if m_refs:
                        errors.append(f"deskbot.json reports {len(m_refs)} missing_refs: {m_refs[:5]}")
                elif req_json.name == "gif_index.json":
                    if req_json.stat().st_size > 131072:
                        errors.append(f"gif_index.json exceeds 131072B ({req_json.stat().st_size}B)")
                    actual_gifs = {"gifs/" + p.relative_to(sd_dir / "media" / "gifs").as_posix() for p in (sd_dir / "media" / "gifs").rglob("*.gif")}
                    rows = parsed.get("items", [])
                    if parsed.get("count") != len(rows) or len(rows) != len(actual_gifs) or {str(row.get("path", "")) for row in rows} != actual_gifs:
                        errors.append("gif_index.json count/paths do not match GIF files")
                    for item in parsed.get("items", []):
                        rel = str(item.get("path", ""))
                        target = codec.resolve_bundle_asset(sd_dir, rel)
                        if target is None:
                            errors.append(f"gif_index.json missing target: {rel}")
                        else:
                            info = probe_gif(target)
                            if any(item.get(k) != info[v] for k, v in [("w", "width"), ("h", "height"), ("frames", "frames"), ("bytes", "bytes")]):
                                errors.append(f"gif_index.json stale metadata: {rel}")
                elif req_json.name == "music_index.json":
                    if req_json.stat().st_size > 65536:
                        errors.append(f"music_index.json exceeds 65536B ({req_json.stat().st_size}B)")
                    tracks = parsed.get("tracks", [])
                    actual_music = {p.relative_to(sd_dir).as_posix() for p in (sd_dir / "music").rglob("*") if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in (".ogg", ".wav")}
                    if parsed.get("count") != len(tracks) or len(tracks) != len(actual_music) or {tr.get("path") for tr in tracks} != actual_music:
                        errors.append("music_index.json count/paths do not match music files")
                    for tr in parsed.get("tracks", []):
                        rel = str(tr.get("path", ""))
                        if codec.resolve_bundle_asset(sd_dir, rel) is None:
                            errors.append(f"music_index.json missing target: {rel}")
            except Exception as exc:
                errors.append(f"Invalid JSON {req_json.relative_to(sd_dir)}: {exc}")

    return len(errors) == 0, errors
