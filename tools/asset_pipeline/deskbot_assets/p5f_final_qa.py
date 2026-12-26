"""P5-F Final QA Audit, Audio Review Pack & Versioned Candidate Asset Bundle.

Strictly offline: never modifies Library50, Rev.4/Rev.5/Rev.12 packs, firmware, or DB-001.
Produces deterministic JSON audit metrics, human-listening WAV/cue pack, and an isolated
versioned candidate bundle (`nemo-graphics-v2-p5f-rc1`) with SHA256SUMS, capability matrix,
and rollback manifest for P6 Scenario Studio / Web / App integration.
"""

from __future__ import annotations

import hashlib
import json
import math
import shutil
import struct
import wave
import zlib
from pathlib import Path
from typing import Any

import numpy as np

from .p5_studio import BATCH_P5_B, BATCH_P5_C, BATCH_P5_D, BATCH_P5_E, validate_p5_studio

REPO_ROOT = Path(__file__).resolve().parents[3]
GRAPHICS_ROOT = REPO_ROOT / "assets" / "graphics" / "v2"
DEFAULT_P5F_OUT = REPO_ROOT / "scenarios" / "dist" / "nemo_p5_f"

ART_STUDIO_RING2_CEILING_KIB = 271.5
PSRAM_RESERVE_KIB = 160
SILENT_EYE_ANIMS = ("e01_idle_breathe", "e10_thinking", "e11_listening", "e12_speaking")

BATCH_DIST_DIRS: dict[str, Path] = {
    "P5-B": REPO_ROOT / "scenarios" / "dist" / "nemo_p5_b1",
    "P5-C": REPO_ROOT / "scenarios" / "dist" / "nemo_p5_c",
    "P5-D": REPO_ROOT / "scenarios" / "dist" / "nemo_p5_d",
    "P5-E": REPO_ROOT / "scenarios" / "dist" / "nemo_p5_e",
}

AUDIO_REVIEW_SCENES: tuple[str, ...] = (
    "s01_morning_coffee", "s02_drink_water", "s03_coding", "s04_debug_bug",
    "s05_read_book", "s06_sketch", "s07_weather_rain", "s08_bedtime",
    "s09_alarm_wakeup", "s10_game_dice", "s11_puzzle", "s12_birthday",
    "s13_plant_care", "s14_butterfly_visit", "s15_cat_friend", "s17_workout",
    "m10_notify", "m11_low_battery",
)


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _analyze_wav_24bit(path: Path) -> dict[str, Any]:
    with wave.open(str(path), "rb") as wf:
        sr = wf.getframerate()
        sw = wf.getsampwidth()
        ch = wf.getnchannels()
        nf = wf.getnframes()
        raw = wf.readframes(nf)
    if sw == 3:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
        vals = (b[:, 0].astype(np.int32) | (b[:, 1].astype(np.int32) << 8) | (b[:, 2].astype(np.int32) << 16))
        vals = np.where(vals >= 0x800000, vals - 0x1000000, vals)
        f = vals.astype(np.float64) / 8388608.0
    elif sw == 2:
        f = np.frombuffer(raw, dtype=np.int16).astype(np.float64) / 32768.0
    else:
        raise ValueError(f"Unsupported WAV sample width {sw} in {path}")
    if len(f) == 0:
        return {"sr": sr, "sw": sw, "ch": ch, "frames": 0, "peak_dbfs": -120.0, "rms_dbfs": -120.0, "dc_offset": 0.0, "clipped_samples": 0}
    peak = float(np.max(np.abs(f)))
    rms = float(np.sqrt(np.mean(f * f)))
    dc = float(abs(np.mean(f)))
    clipped = int(np.sum(np.abs(f) >= 0.9999))
    peak_db = -120.0 if peak <= 1e-6 else round(20.0 * math.log10(peak), 2)
    rms_db = -120.0 if rms <= 1e-6 else round(20.0 * math.log10(rms), 2)
    return {"sr": sr, "sw": sw, "ch": ch, "frames": nf, "peak_dbfs": peak_db, "rms_dbfs": rms_db, "dc_offset": round(dc, 7), "clipped_samples": clipped}


def _verify_ngp1_crc(path: Path) -> dict[str, Any]:
    """Full canonical NGP1 header/entry/payload+CRC32 verification (or NGA1 header/CRC)."""
    from .clip_packer import verify_ngp1_bytes

    data = path.read_bytes()
    if len(data) < 16:
        raise ValueError(f"Truncated pack file: {path}")
    magic = data[:4]
    if magic not in (b"NGP1", b"NGA1"):
        raise ValueError(f"Unexpected magic {magic!r} in {path}")
    if magic == b"NGP1":
        info = verify_ngp1_bytes(data)
        return {
            "magic": "NGP1",
            "version": info["version"],
            "count": info["pair_count"],
            "timebase_ms": info["timebase_ms"],
            "duration_ms": info["duration_ms"],
            "l2_wh": info["l2_wh"],
            "l3_wh": info["l3_wh"],
            "max_pair_bytes": info["max_pair_bytes"],
            "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    ver, count = struct.unpack_from("<HH", data, 4)
    return {"magic": "NGA1", "version": ver, "count": count, "bytes": len(data), "crc32": f"0x{zlib.crc32(data) & 0xFFFFFFFF:08X}", "sha256": hashlib.sha256(data).hexdigest()}


def _verify_lvgl9_bin(path: Path) -> dict[str, Any]:
    data = path.read_bytes()
    if len(data) < 12:
        raise ValueError(f"Truncated LVGL9 .bin: {path}")
    magic, cf, flags, w, h, stride = struct.unpack_from("<BBHHHH", data, 0)
    if magic != 0x19 or cf != 0x14:
        raise ValueError(f"Invalid LVGL9 RGB565A8 header magic=0x{magic:02x} cf=0x{cf:02x} in {path}")
    if w % 2 != 0 or h % 2 != 0 or stride != w * 2:
        raise ValueError(f"Invalid dims/stride w={w} h={h} stride={stride} in {path}")
    expected_bytes = 12 + w * h * 3
    if len(data) != expected_bytes:
        raise ValueError(f"Size mismatch got={len(data)} expected={expected_bytes} in {path}")
    return {"w": w, "h": h, "stride": stride, "flags": flags, "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def _to_repo_relative(raw: str, repo_root: Path = REPO_ROOT) -> str:
    """Rewrite an absolute repo path to a portable repo-relative POSIX path."""
    if not raw or not raw.startswith("/"):
        return raw
    p = Path(raw)
    root = repo_root.resolve()
    try:
        return p.resolve().relative_to(root).as_posix()
    except ValueError:
        marker = "/scenarios/"
        idx = raw.find(marker)
        if idx >= 0:
            return raw[idx + 1:]
        return p.name


def _sanitize_cue_sheet_paths(cue_path: Path, repo_root: Path = REPO_ROOT) -> dict[str, Any]:
    """Return cue_sheet JSON with all file references converted to portable relative paths."""
    doc = json.loads(cue_path.read_text(encoding="utf-8"))
    if isinstance(doc.get("mix"), dict) and isinstance(doc["mix"].get("file"), str):
        # mix.wav is copied right alongside cue_sheet.json inside audio_review_pack/<scene>/
        doc["mix"]["source_file"] = _to_repo_relative(doc["mix"]["file"], repo_root)
        doc["mix"]["file"] = "mix.wav"
    stems = doc.get("stems")
    if isinstance(stems, dict):
        for stem_info in stems.values():
            if isinstance(stem_info, dict) and isinstance(stem_info.get("file"), str):
                stem_info["file"] = _to_repo_relative(stem_info["file"], repo_root)
    return doc


def run_p5f_audit(out_dir: Path = DEFAULT_P5F_OUT, graphics_root: Path = GRAPHICS_ROOT) -> dict[str, Any]:
    out_dir = out_dir.resolve()
    bundle_dir = out_dir / "candidate_bundle_v1.0"
    sprites_dst = bundle_dir / "sprites"
    clips_dst = bundle_dir / "clips"
    aud_dst = out_dir / "audio_review_pack"
    for d in (out_dir, sprites_dst, clips_dst, aud_dst):
        d.mkdir(parents=True, exist_ok=True)

    # 1. Exhaustive 100/40/80 Catalog & Timeline Audit
    val = validate_p5_studio(graphics_root)
    errors: list[str] = list(val["errors"])

    rig_doc = json.loads((graphics_root / "rigs" / "rig_registry.json").read_text(encoding="utf-8"))
    rig_ids = {r["id"] for r in rig_doc["rigs"]}
    if any(r.get("counted_as_prop") for r in rig_doc["rigs"]):
        errors.append("Rig registry contains counted_as_prop=true")

    foley_doc = json.loads((graphics_root / "foley" / "catalog.json").read_text(encoding="utf-8"))
    foley_ids = {c["id"] for c in foley_doc["clips"]}
    foley_planned = [c["id"] for c in foley_doc["clips"] if c.get("status") != "authored"]
    if len(foley_ids) != 80 or foley_planned:
        errors.append(f"Foley catalog expected 80 authored/0 planned, got {len(foley_ids)}/{len(foley_planned)} planned")

    seen_slugs: set[str] = set()
    prop_manifest_entries: list[dict[str, Any]] = []
    batch_of_pid: dict[str, str] = {}
    for bname, ids in (("P5-B", BATCH_P5_B), ("P5-C", BATCH_P5_C), ("P5-D", BATCH_P5_D), ("P5-E", BATCH_P5_E)):
        for pid in ids:
            batch_of_pid[pid] = bname

    # Copy & verify all 100 .bin sprites into isolated candidate bundle
    bin_ok = 0
    for idx in range(1, 101):
        pid = f"p{idx:03d}"
        card = json.loads((graphics_root / "props" / pid / "card.json").read_text(encoding="utf-8"))
        if card["slug"] in seen_slugs:
            errors.append(f"Duplicate prop slug: {card['slug']}")
        seen_slugs.add(card["slug"])
        if card["review_state"] not in ("approved", "review_required"):
            errors.append(f"{pid}: unexpected review_state={card['review_state']}")
        if "base_target_max_px" not in card["dimensions"]:
            errors.append(f"{pid}: missing base_target_max_px")
        src_bin = BATCH_DIST_DIRS[batch_of_pid[pid]] / "props" / f"{pid}.bin"
        if not src_bin.is_file():
            errors.append(f"{pid}: missing compiled sprite {src_bin}")
            continue
        dst_bin = sprites_dst / f"{pid}.bin"
        shutil.copy2(src_bin, dst_bin)
        binfo = _verify_lvgl9_bin(dst_bin)
        bin_ok += 1
        prop_manifest_entries.append({
            "id": pid,
            "slug": card["slug"],
            "batch": card["batch"],
            "category": card["category"],
            "review_state": card["review_state"],
            "source_type": card["source"]["type"],
            "bin_file": f"sprites/{pid}.bin",
            "w": binfo["w"],
            "h": binfo["h"],
            "bin_bytes": binfo["bytes"],
            "bin_sha256": binfo["sha256"],
        })

    # Verify all 40 active timelines + z-order + voice ducking + silence rules
    anim_doc = json.loads((graphics_root / "animation_catalog.json").read_text(encoding="utf-8"))
    reserved_ids = [r["id"] for r in anim_doc.get("reserved_animations", [])]
    if reserved_ids != ["s16_focus_timer"]:
        errors.append(f"Unexpected reserved animations: {reserved_ids}")

    tl_audit_entries: list[dict[str, Any]] = []
    for anim in anim_doc["animations"]:
        aid = anim["id"]
        tl_p = graphics_root / "scenes" / aid / "timeline.json"
        sb_p = graphics_root / "scenes" / aid / "storyboard.md"
        if not tl_p.is_file() or not sb_p.is_file():
            errors.append(f"{aid}: missing timeline.json or storyboard.md")
            continue
        tl = json.loads(tl_p.read_text(encoding="utf-8"))
        if tl.get("interrupt_policy") != "voice_preempts_scene":
            errors.append(f"{aid}: invalid interrupt_policy={tl.get('interrupt_policy')}")
        v_state = tl.get("tracks", {}).get("voice_state", [])
        if not v_state or not v_state[0].get("preemptible", False):
            errors.append(f"{aid}: voice_state must mark preemptible=true")
        layers = [p.get("layer") for p in tl.get("tracks", {}).get("prop", [])]
        if any(ly not in ("L2", "L3") for ly in layers):
            errors.append(f"{aid}: invalid prop layer in {layers}")
        if "L3" in layers and "L2" not in layers:
            errors.append(f"{aid}: L3 used without base L2")
        if aid in SILENT_EYE_ANIMS:
            for trk in ("foley", "character_sfx", "ambience"):
                if tl["tracks"].get(trk):
                    errors.append(f"{aid}: silent eye anim has cues on '{trk}'")
        tl_audit_entries.append({
            "id": aid,
            "kind": anim["kind"],
            "review_status": anim["review_status"],
            "duration_ms": tl["duration_ms"],
            "prop_refs": tl["prop_refs"],
            "layers": layers,
        })

    # 2. Collect & verify all 28 prop-bearing NGP1 packs + PSRAM admission ceiling
    ngp_entries: list[dict[str, Any]] = []
    admission_violations: list[dict[str, Any]] = []
    for bname, ddir in BATCH_DIST_DIRS.items():
        mpath = ddir / {
            "P5-B": "p5b1_report_metrics.json",
            "P5-C": "p5c_report_metrics.json",
            "P5-D": "p5d_report_metrics.json",
            "P5-E": "p5e_report_metrics.json",
        }[bname]
        rep = json.loads(mpath.read_text(encoding="utf-8"))
        for sc in rep.get("scenes", []):
            sid = sc["scene_id"]
            r2 = float(sc["psram_ring2_kib"])
            out_r200 = int(sc["audit_30fps"]["frames_outside_r200"])
            if r2 > ART_STUDIO_RING2_CEILING_KIB:
                admission_violations.append({"scene_id": sid, "ring2_kib": r2, "ceiling_kib": ART_STUDIO_RING2_CEILING_KIB})
            if out_r200 != 0:
                errors.append(f"{sid}: frames_outside_r200={out_r200}")
            ngp_name = sc["ngp1"]["file"]
            src_ngp = ddir / "staging_pack" / ngp_name
            if not src_ngp.is_file():
                errors.append(f"{sid}: missing pack {src_ngp}")
                continue
            dst_ngp = clips_dst / ngp_name
            shutil.copy2(src_ngp, dst_ngp)
            vinfo = _verify_ngp1_crc(dst_ngp)
            ngp_entries.append({
                "scene_id": sid,
                "batch": bname,
                "pack_file": f"clips/{ngp_name}",
                "psram_ring2_kib": r2,
                "worst_max_r_px": sc["audit_30fps"]["worst_max_r_px"],
                "frames_outside_r200": out_r200,
                **vinfo,
            })

    # 3. Audio QA: all 80 master WAVs + all 40 scene/micro/eye mixes + export audio review pack
    masters_dir = BATCH_DIST_DIRS["P5-E"] / "foley" / "masters"
    master_wavs = sorted(masters_dir.glob("*_v01.wav"))
    audio_master_issues: list[str] = []
    worst_master_peak = -120.0
    worst_master_dc = 0.0
    for wp in master_wavs:
        info = _analyze_wav_24bit(wp)
        worst_master_peak = max(worst_master_peak, info["peak_dbfs"])
        worst_master_dc = max(worst_master_dc, info["dc_offset"])
        if info["sr"] != 48000 or info["sw"] != 3 or info["ch"] != 1:
            audio_master_issues.append(f"{wp.name}: bad format {info}")
        if info["peak_dbfs"] > -1.0 or info["clipped_samples"] > 0:
            audio_master_issues.append(f"{wp.name}: peak={info['peak_dbfs']} clipped={info['clipped_samples']}")
        if info["dc_offset"] >= 1e-4:
            audio_master_issues.append(f"{wp.name}: dc={info['dc_offset']}")
    if len(master_wavs) != 80:
        errors.append(f"Expected 80 v01 master WAVs in P5-E, found {len(master_wavs)}")
    errors.extend(audio_master_issues)

    # Scene mix audit + export audio_review_pack for human listening QA
    mix_sources: dict[str, Path] = {}
    for ddir in BATCH_DIST_DIRS.values():
        aud_root = ddir / "foley" / "scenes"
        if aud_root.is_dir():
            for sd in aud_root.iterdir():
                if sd.is_dir() and (sd / "mix.wav").is_file():
                    mix_sources[sd.name] = sd
    audio_mix_issues: list[str] = []
    worst_mix_peak = -120.0
    silent_verified: list[str] = []
    exported_audio: list[str] = []
    for aid, sd in sorted(mix_sources.items()):
        minfo = _analyze_wav_24bit(sd / "mix.wav")
        worst_mix_peak = max(worst_mix_peak, minfo["peak_dbfs"])
        if minfo["peak_dbfs"] > -1.0 or minfo["clipped_samples"] > 0:
            audio_mix_issues.append(f"{aid}/mix.wav: peak={minfo['peak_dbfs']} clipped={minfo['clipped_samples']}")
        if aid in SILENT_EYE_ANIMS:
            if minfo["peak_dbfs"] > -80.0:
                audio_mix_issues.append(f"{aid}: expected silence, got peak={minfo['peak_dbfs']}")
            else:
                silent_verified.append(aid)
        if aid in AUDIO_REVIEW_SCENES:
            dst_s = aud_dst / aid
            dst_s.mkdir(parents=True, exist_ok=True)
            shutil.copy2(sd / "mix.wav", dst_s / "mix.wav")
            if (sd / "cue_sheet.json").is_file():
                sanitized = _sanitize_cue_sheet_paths(sd / "cue_sheet.json")
                (dst_s / "cue_sheet.json").write_text(
                    json.dumps(sanitized, indent=2, ensure_ascii=False) + "\n",
                    encoding="utf-8",
                )
            exported_audio.append(aid)
    errors.extend(audio_mix_issues)

    # Verify zero hardcoded /Users/ absolute paths anywhere in out_dir metadata
    abs_path_leaks: list[str] = []
    for meta in sorted(out_dir.rglob("*")):
        if meta.is_file() and meta.suffix in (".json", ".md", ".txt") and meta.name != "p5f_audit_metrics.json":
            txt = meta.read_text(encoding="utf-8", errors="ignore")
            if "/Users/" in txt:
                abs_path_leaks.append(meta.relative_to(out_dir).as_posix())
    if abs_path_leaks:
        errors.append(f"Absolute /Users/ paths leaked in: {abs_path_leaks}")

    # 4. Write Candidate Bundle manifests (catalog, capability matrix, rollback, SHA256SUMS)
    catalog_manifest = {
        "schema_version": 1,
        "bundle_id": "nemo-graphics-v2-p5f-rc1",
        "art_direction": "stylized_2p5d_stage_v1",
        "eye_engine": "DeskbotEyes SDF emo_classic (untouched)",
        "counts": {
            "props_total": len(prop_manifest_entries),
            "props_approved": sum(1 for p in prop_manifest_entries if p["review_state"] == "approved"),
            "props_review_required": sum(1 for p in prop_manifest_entries if p["review_state"] == "review_required"),
            "animations_active": len(tl_audit_entries),
            "animations_reserved": reserved_ids,
            "ngp1_packs": len(ngp_entries),
            "foley_authored": len(master_wavs),
            "rigs_not_counted": len(rig_ids),
        },
        "psram_policy": {
            "min_reserve_kib": PSRAM_RESERVE_KIB,
            "verified_ceiling_ring2_kib": ART_STUDIO_RING2_CEILING_KIB,
            "psram_dma_direct": False,
            "full_crc32": True,
        },
        "props": prop_manifest_entries,
        "animations": tl_audit_entries,
        "packs": ngp_entries,
    }
    (bundle_dir / "catalog_manifest.json").write_text(json.dumps(catalog_manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    cap_matrix = {
        "schema_version": 1,
        "target_phase": "P6_Scenario_Studio_Web_App",
        "capabilities": [
            {"feature": "100_prop_catalog_cards_and_bins", "status": "READY", "notes": "20 approved + 80 review_required; filter approved-only for device"},
            {"feature": "40_multitrack_timelines_storyboards", "status": "READY", "notes": "16 mini-scenes, 12 micros, 12 eye animations; s16_focus_timer reserved"},
            {"feature": "80_original_foley_masters_opus", "status": "READY", "notes": "48kHz/24-bit WAV masters + 24kHz mono Opus runtime; pending human listening QA"},
            {"feature": "voice_preemption_and_ducking_contract", "status": "SIM_VERIFIED", "notes": "interrupt_policy=voice_preempts_scene; Director mock + Library50 voice regression"},
            {"feature": "lvgl9_rgb565a8_ngp1_crc32", "status": "SIM_VERIFIED", "notes": "16/16 alpha blend parity; full CRC32; ASan/UBSan verified"},
            {"feature": "servo_normalized_motion_cues", "status": "PARTIAL_NOT_WIRED", "notes": "Authoring cues validated; runtime calibration/mapping deferred to P6/P7"},
            {"feature": "multi_bus_hardware_audio_mixer", "status": "PARTIAL_PREMIX_TARGET", "notes": "Offline 4-bus mixer verified; DB-001 uses compiled stem / 2ch SD streamer"},
            {"feature": "db001_12fps_dual_layer_hardware_gate", "status": "FAIL_HELD_TO_P7", "notes": "Rev.12.2 11.86-12.02 FPS, p95 114-122 ms, soak PARTIAL; V2 stays OFF by default"},
        ],
    }
    (bundle_dir / "capability_matrix_p6.json").write_text(json.dumps(cap_matrix, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    rollback = {
        "schema_version": 1,
        "default_runtime_v2": "OFF",
        "device_ota1_current": {"revision": "Rev.12.2", "commit": "0302c31", "sha256": "a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147"},
        "device_known_good_fallback": {"revision": "Rev.12.1", "commit": "145a023", "sha256": "cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d"},
        "preserved_partitions": ["ota_0", "nvs", "Library50"],
        "staging_policy": "Isolated staging path only; never overwrite Library50 or active pilot packs before P7 sign-off.",
    }
    (bundle_dir / "rollback_manifest.json").write_text(json.dumps(rollback, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    # Compute & verify SHA256SUMS inside candidate bundle
    sums = [
        f"{_sha256_file(p)}  {p.relative_to(bundle_dir).as_posix()}"
        for p in sorted(bundle_dir.rglob("*"))
        if p.is_file() and p.name != "SHA256SUMS"
    ]
    (bundle_dir / "SHA256SUMS").write_text("\n".join(sums) + "\n", encoding="utf-8")
    for line in sums:
        exp_sha, rel = line.split("  ", 1)
        got_sha = _sha256_file(bundle_dir / rel)
        if got_sha != exp_sha:
            errors.append(f"SHA256 mismatch on {rel}")

    summary = {
        "ok": len(errors) == 0 and len(admission_violations) == 0,
        "milestone": "P5-F",
        "bundle_id": "nemo-graphics-v2-p5f-rc1",
        "errors": errors,
        "admission_violations": admission_violations,
        "counts": {
            "props_verified": bin_ok,
            "ngp1_packs_verified": len(ngp_entries),
            "timelines_verified": len(tl_audit_entries),
            "master_wavs_verified": len(master_wavs),
            "mix_wavs_verified": len(mix_sources),
            "audio_review_scenes_exported": len(exported_audio),
            "bundle_files_hashed": len(sums),
            "absolute_path_leaks": len(abs_path_leaks),
        },
        "relative_paths_verified": len(abs_path_leaks) == 0,
        "audio_qa": {
            "worst_master_peak_dbfs": worst_master_peak,
            "worst_master_dc_offset": worst_master_dc,
            "worst_mix_peak_dbfs": worst_mix_peak,
            "silent_eye_anims_verified": silent_verified,
            "master_issues": audio_master_issues,
            "mix_issues": audio_mix_issues,
        },
        "gates": {
            "technical_asset_qa": "PASS" if (len(errors) == 0 and len(admission_violations) == 0) else "FAIL",
            "human_art_audio_acceptance": "NOT_RUN",
            "db001_hardware_flash": "NOT_RUN",
            "rev12_2_gate_12fps": "FAIL",
            "rev12_2_soak": "PARTIAL",
            "p6_offline_integration": "CONDITIONAL_GO" if (len(errors) == 0 and len(admission_violations) == 0) else "NO_GO",
            "production_db001_release": "NO_GO",
        },
    }
    (out_dir / "p5f_audit_metrics.json").write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return summary
