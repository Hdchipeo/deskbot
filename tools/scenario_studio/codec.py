#!/usr/bin/env python3
"""
Deskbot-2 Scenario Binary Codec (.dbs), UDP Control Encoder, and C++17 Header Exporter.
Zero external dependencies — uses Python 3 standard library only.
Matches components/deskbot_scenarios/src/deskbot_scenario_codec.cpp byte-for-byte.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import struct
import subprocess
import zlib
import tempfile
from pathlib import Path
from typing import Any

DBS_MAGIC = 0x53424432  # "2DBS" little-endian
DBS_VERSION_V1 = 1
DBS_VERSION_V2 = 2
DBS_VERSION = 3
DBS_V2_FLAG_HAS_MEDIA = 0x01
DBS_V3_FLAG_HAS_EXT = 0x02
CMD_MAGIC = 0x434D4432  # "2CMD" little-endian
CUSTOM_SCENARIO_ID = 254

MEDIA_PLACEMENTS = ["top", "center", "bottom"]
CONTEXT_MODES = ["full", "talk_overlay", "listen_quiet"]

CATEGORIES = [
    "holiday", "music", "food", "relax",
    "work_search", "weather", "idle_play", "utility",
]

EMOTIONS = [
    "neutral", "happy", "laughing", "funny", "sad", "angry", "crying",
    "loving", "embarrassed", "surprised", "shocked", "thinking", "winking",
    "cool", "relaxed", "delicious", "kissy", "confident", "sleepy", "silly",
    "confused",
]

MOUTHS = [
    "none", "cat_w", "smile_arc", "open_laugh",
    "kissy", "surprised_o", "wavy_squiggle", "sad_frown",
]

ICONS = [
    "none",
    # Vector & Glowing Neon
    "christmas_tree", "santa_hat", "lantern", "birthday_cake",
    "music_note", "equalizer", "headphones", "coffee_cup", "food_bowl",
    "sun", "cloud", "lightning", "umbrella", "fan", "wave", "popcorn",
    "magnifier", "laptop", "thought_bubbles", "lightbulb", "butterfly",
    "mini_cat", "toy_ball", "hourglass", "battery_bolt", "dizzy_stars",
    "neon_heart", "neon_bolt", "neon_star", "neon_wifi", "neon_moon", "kawaii_anger",
    # 16x16 2-Frame Pixel Art Sprites
    "pix_santa", "pix_cat", "pix_dog", "pix_butterfly", "pix_ghost",
    "pix_coffee", "pix_ramen", "pix_music_note", "pix_magnifier", "pix_laptop",
    "pix_sun", "pix_rain_cloud", "pix_cake", "pix_gamepad", "pix_fish", "pix_heart",
    # Music-Reactive Vector & Glowing Neon
    "vinyl_disc", "disco_ball", "speaker_sub", "sound_wave", "neon_spotlight",
    # Music-Reactive 16x16 2-Frame Pixel Art Sprites
    "pix_vinyl", "pix_boombox", "pix_guitar", "pix_disco_ball", "pix_dj_deck",
]

ICON_GROUPS = {
    "Pixel Art (16x16 2-Frame)": [i for i in ICONS if i.startswith("pix_")],
    "Glowing Neon": [
        "neon_heart", "neon_bolt", "neon_star", "neon_wifi", "neon_moon", "kawaii_anger",
        "equalizer", "headphones", "lightbulb", "fan", "umbrella",
        "vinyl_disc", "disco_ball", "speaker_sub", "sound_wave", "neon_spotlight",
    ],
    "Vector Props": [
        i for i in ICONS
        if i != "none" and not i.startswith("pix_") and i not in {
            "neon_heart", "neon_bolt", "neon_star", "neon_wifi", "neon_moon", "kawaii_anger",
            "equalizer", "headphones", "lightbulb", "fan", "umbrella",
            "vinyl_disc", "disco_ball", "speaker_sub", "sound_wave", "neon_spotlight",
        }
    ],
}

PATHS = [
    "static", "bob_vertical", "sway_horizontal", "orbit", "figure8",
    "traverse_lr", "bounce_physics", "scan_lr", "pulse_only", "rise_loop",
    "beat_bounce", "beat_sway",
]

PARTICLES = [
    "none", "snow", "rain", "music_notes", "steam",
    "bubbles", "sparkles", "sweat_drops", "hearts", "fireworks",
    "beat_rings", "disco_confetti",
    "sakura_petals", "embers", "stars_drift", "matrix_rain", "question_marks", "zzz_float",
]

EASES = ["min_jerk", "ease_out_back", "spring_damped", "linear_clamped"]

WEATHERS = ["unknown", "sunny", "hot", "cloudy", "rain", "storm", "snow", "cold"]

SOUND_CUES = [
    "none",
    "emo_neutral", "emo_happy", "emo_laughing", "emo_funny", "emo_sad", "emo_angry", "emo_crying",
    "emo_loving", "emo_embarrassed", "emo_surprised", "emo_shocked", "emo_thinking", "emo_winking",
    "emo_cool", "emo_relaxed", "emo_delicious", "emo_kissy", "emo_confident", "emo_sleepy",
    "emo_silly", "emo_confused",
    "boot_greeting", "wake_ack", "pet_start", "pet_purr", "poke_react",
    "ack_yes", "ack_no", "curious", "error", "power_up", "sleep_sigh",
    "holiday_jingle", "firework_pop", "birthday_tune", "groove_beat", "steam_sip", "yummy_munch",
    "ocean_wave", "popcorn_pop", "data_scan", "rain_plink", "thunder_rumble", "shiver_brrr",
    "hot_pant", "bounce_boing", "peekaboo_hide", "peekaboo_boo", "yawn_stretch", "cat_meow",
    "dog_bark", "bubble_blip", "arcade_beep", "zen_chime", "dizzy_spin",
    "eye_blink", "eye_wink", "eye_look", "sneeze", "giggle", "sigh_relief",
    "gasp_wow", "idea_ding", "drumroll", "ta_da", "fail_trombone",
    "notify_chime", "alarm_gentle", "water_remind",
]


def parse_hex_color(value: Any, default: int = 0xFFFFFF) -> int:
    if isinstance(value, int):
        return value & 0xFFFFFF
    if isinstance(value, str):
        s = value.strip().lstrip("#")
        if s.lower().startswith("0x"):
            s = s[2:]
        if s:
            try:
                return int(s, 16) & 0xFFFFFF
            except ValueError:
                pass
    return default


def format_hex_color(val: int) -> str:
    return f"#{val & 0xFFFFFF:06X}"


def enum_idx(table: list[str], name: Any, default: int = 0) -> int:
    if isinstance(name, int):
        return name if 0 <= name < len(table) else default
    if isinstance(name, str):
        try:
            return table.index(name)
        except ValueError:
            return default
    return default


def pack_fixed_str(s: str, size: int = 32) -> bytes:
    raw = (s or "").encode("utf-8")[: size - 1]
    return raw + b"\x00" * (size - len(raw))


def unpack_fixed_str(raw: bytes) -> str:
    return raw.split(b"\x00", 1)[0].decode("utf-8", errors="replace")


def encode_dbs(sc: dict[str, Any], version: int = DBS_VERSION) -> bytes:
    if version not in (DBS_VERSION_V1, DBS_VERSION_V2, DBS_VERSION):
        raise ValueError(f"Unsupported dbs version: {version}")
    eye_keys = (sc.get("eye_keys") or [])[:8]
    motion_keys = (sc.get("motion_keys") or [])[:8]
    props = (sc.get("props") or [])[:6]
    emitters = (sc.get("emitters") or [])[:2]
    audio_keys = (sc.get("audio_keys") or [])[:8] if version >= DBS_VERSION_V2 else []

    sc_id = int(sc.get("id", CUSTOM_SCENARIO_ID)) & 0xFF
    if sc_id == 0:
        sc_id = CUSTOM_SCENARIO_ID

    payload = bytearray()
    payload += struct.pack(
        "<B32sBIBBBB32sBBBB",
        sc_id,
        pack_fixed_str(str(sc.get("name", "custom_scenario")), 32),
        enum_idx(CATEGORIES, sc.get("category", "idle_play"), 6),
        max(500, int(sc.get("duration_ms", 7000))),
        1 if sc.get("loop", True) else 0,
        min(255, max(0, int(sc.get("priority", 25)))),
        min(255, max(0, int(sc.get("idle_weight", 15)))),
        1 if sc.get("show_weather_badge", False) else 0,
        pack_fixed_str(str(sc.get("badge_text", "")), 32),
        len(eye_keys),
        len(motion_keys),
        len(props),
        len(emitters),
    )

    for ek in eye_keys:
        payload += struct.pack(
            "<IBBbBB3sff",
            max(0, int(ek.get("t_ms", 0))),
            enum_idx(EMOTIONS, ek.get("emotion", "neutral"), 0),
            1 if ek.get("override_gaze", False) else 0,
            max(-1, min(5, int(ek.get("follow_prop_idx", -1)))),
            1 if ek.get("use_mouth_override", False) else 0,
            enum_idx(MOUTHS, ek.get("mouth_override", "none"), 0),
            b"\x00\x00\x00",
            float(ek.get("gaze_x", 0.0)),
            float(ek.get("gaze_y", 0.0)),
        )

    for mk in motion_keys:
        payload += struct.pack(
            "<IffHBB",
            max(0, int(mk.get("t_ms", 0))),
            float(mk.get("pan_deg", 0.0)),
            float(mk.get("tilt_deg", 0.0)),
            max(40, min(5000, int(mk.get("duration_ms", 400)))),
            enum_idx(EASES, mk.get("ease", "min_jerk"), 0),
            0,
        )

    for pr in props:
        payload += struct.pack(
            "<BBBBIIfffffffII",
            enum_idx(ICONS, pr.get("icon", "none"), 0),
            1 if pr.get("foreground", True) else 0,
            enum_idx(PATHS, pr.get("path", "static"), 0),
            0,
            parse_hex_color(pr.get("color_hex", "#FFFFFF"), 0xFFFFFF),
            parse_hex_color(pr.get("accent_hex", "#4CF2FF"), 0x4CF2FF),
            float(pr.get("cx", 233.0)),
            float(pr.get("cy", 233.0)),
            float(pr.get("amp_x", 0.0)),
            float(pr.get("amp_y", 0.0)),
            float(pr.get("freq_hz", 0.5)),
            float(pr.get("phase", 0.0)),
            float(pr.get("scale", 1.0)),
            max(0, int(pr.get("start_ms", 0))),
            max(0, int(pr.get("end_ms", 0))),
        )

    for em in emitters:
        payload += struct.pack(
            "<BBbBIIffff",
            enum_idx(PARTICLES, em.get("type", "none"), 0),
            min(16, max(0, int(em.get("count", 8)))),
            max(-1, min(5, int(em.get("attach_prop_idx", -1)))),
            0,
            parse_hex_color(em.get("color_hex", "#FFFFFF"), 0xFFFFFF),
            parse_hex_color(em.get("accent_hex", "#4CF2FF"), 0x4CF2FF),
            float(em.get("origin_x", 233.0)),
            float(em.get("origin_y", 120.0)),
            float(em.get("spread_x", 160.0)),
            float(em.get("speed_y", 60.0)),
        )

    eff_version = version
    if version >= DBS_VERSION_V2:
        tags_val = sc.get("tags", "")
        if isinstance(tags_val, list):
            tags_str = ",".join(str(t).strip() for t in tags_val if str(t).strip())
        else:
            tags_str = str(tags_val or "")
        media_asset = str(sc.get("media_asset", "") or "").strip()
        family_str = str(sc.get("family", "") or "").strip()
        bg_media_asset = str(sc.get("bg_media_asset", "") or "").strip()
        ctx_idx = enum_idx(CONTEXT_MODES, sc.get("context_mode", "full"), 0)
        bg_opacity = min(255, max(0, int(sc.get("bg_media_opacity", 255))))
        has_v3_ext = (version >= DBS_VERSION) and bool(
            family_str or bg_media_asset or ctx_idx != 0 or bg_opacity != 255
        )
        if version == DBS_VERSION and not has_v3_ext:
            eff_version = DBS_VERSION_V2
        flags_v2 = (DBS_V2_FLAG_HAS_MEDIA if media_asset else 0) | (
            DBS_V3_FLAG_HAS_EXT if has_v3_ext else 0
        )
        payload += struct.pack("<32sBBH", pack_fixed_str(tags_str, 32), len(audio_keys), flags_v2, 0)
        for ak in audio_keys:
            payload += struct.pack(
                "<IBBbB32s",
                max(0, int(ak.get("t_ms", 0))),
                enum_idx(SOUND_CUES, ak.get("cue", "none"), 0),
                min(100, max(0, int(ak.get("volume_pct", 90)))),
                max(-24, min(24, int(ak.get("pitch_semitones", 0)))),
                0,
                pack_fixed_str(str(ak.get("asset", "")), 32),
            )
        if media_asset:
            mp = sc.get("media_placement", "center")
            mp_idx = enum_idx(MEDIA_PLACEMENTS, mp, 1) if isinstance(mp, str) else min(2, max(0, int(mp)))
            payload += struct.pack("<32sBBBB", pack_fixed_str(media_asset, 32), mp_idx, 0, 0, 0)
        if has_v3_ext:
            payload += struct.pack(
                "<24s40sBBH",
                pack_fixed_str(family_str, 24),
                pack_fixed_str(bg_media_asset, 40),
                ctx_idx,
                bg_opacity,
                0,
            )

    crc = zlib.crc32(payload) & 0xFFFFFFFF
    header = struct.pack("<IHHII", DBS_MAGIC, eff_version, 0, len(payload), crc)
    return header + bytes(payload)


def decode_dbs(data: bytes) -> dict[str, Any]:
    if len(data) < 16 + 78:
        raise ValueError("Packet too short")
    magic, version, _flags, payload_len, crc = struct.unpack_from("<IHHII", data, 0)
    if magic != DBS_MAGIC or version not in (DBS_VERSION_V1, DBS_VERSION_V2, DBS_VERSION):
        raise ValueError("Bad magic/version")
    if 16 + payload_len > len(data):
        raise ValueError("Truncated payload")
    payload = data[16 : 16 + payload_len]
    if (zlib.crc32(payload) & 0xFFFFFFFF) != crc:
        raise ValueError("CRC32 mismatch")

    pos = 0
    (
        sc_id, name_raw, cat_i, dur_ms, loop_u8, prio, idle_w, badge_u8, badge_raw,
        ek_cnt, mk_cnt, pr_cnt, em_cnt,
    ) = struct.unpack_from("<B32sBIBBBB32sBBBB", payload, pos)
    pos += 78

    eye_keys = []
    for _ in range(ek_cnt):
        t_ms, emo_i, og, fpi, umo, mo_i, _res, gx, gy = struct.unpack_from("<IBBbBB3sff", payload, pos)
        pos += 20
        eye_keys.append({
            "t_ms": t_ms,
            "emotion": EMOTIONS[emo_i] if emo_i < len(EMOTIONS) else "neutral",
            "override_gaze": bool(og),
            "gaze_x": round(gx, 3),
            "gaze_y": round(gy, 3),
            "follow_prop_idx": fpi,
            "use_mouth_override": bool(umo),
            "mouth_override": MOUTHS[mo_i] if mo_i < len(MOUTHS) else "none",
        })

    motion_keys = []
    for _ in range(mk_cnt):
        t_ms, pan, tilt, mdur, ease_i, _res = struct.unpack_from("<IffHBB", payload, pos)
        pos += 16
        motion_keys.append({
            "t_ms": t_ms,
            "pan_deg": round(pan, 2),
            "tilt_deg": round(tilt, 2),
            "duration_ms": mdur,
            "ease": EASES[ease_i] if ease_i < len(EASES) else "min_jerk",
        })

    props = []
    for _ in range(pr_cnt):
        icon_i, fg, path_i, _res, col, acc, cx, cy, ax, ay, freq, ph, sc, sm, em = struct.unpack_from(
            "<BBBBIIfffffffII", payload, pos
        )
        pos += 48
        props.append({
            "icon": ICONS[icon_i] if icon_i < len(ICONS) else "none",
            "foreground": bool(fg),
            "color_hex": format_hex_color(col),
            "accent_hex": format_hex_color(acc),
            "path": PATHS[path_i] if path_i < len(PATHS) else "static",
            "cx": round(cx, 2),
            "cy": round(cy, 2),
            "amp_x": round(ax, 2),
            "amp_y": round(ay, 2),
            "freq_hz": round(freq, 3),
            "phase": round(ph, 3),
            "scale": round(sc, 3),
            "start_ms": sm,
            "end_ms": em,
        })

    emitters = []
    for _ in range(em_cnt):
        tp, cnt, api, _res, col, acc, ox, oy, sx, sy = struct.unpack_from("<BBbBIIffff", payload, pos)
        pos += 28
        emitters.append({
            "type": PARTICLES[tp] if tp < len(PARTICLES) else "none",
            "color_hex": format_hex_color(col),
            "accent_hex": format_hex_color(acc),
            "origin_x": round(ox, 2),
            "origin_y": round(oy, 2),
            "spread_x": round(sx, 2),
            "speed_y": round(sy, 2),
            "count": cnt,
            "attach_prop_idx": api,
        })

    tags_str = ""
    audio_keys: list[dict[str, Any]] = []
    media_asset = ""
    media_placement = "top"
    family_str = ""
    bg_media_asset = ""
    context_mode = "full"
    bg_media_opacity = 255
    if version >= DBS_VERSION_V2:
        if pos + 36 > len(payload):
            raise ValueError("Missing v2 trailer")
        tags_raw, ak_cnt, fv2, _rv2 = struct.unpack_from("<32sBBH", payload, pos)
        pos += 36
        tags_str = unpack_fixed_str(tags_raw)
        has_media = (fv2 & DBS_V2_FLAG_HAS_MEDIA) != 0
        has_v3_ext = (version >= DBS_VERSION) and ((fv2 & DBS_V3_FLAG_HAS_EXT) != 0)
        expected_end = pos + ak_cnt * 40 + (36 if has_media else 0) + (68 if has_v3_ext else 0)
        if ak_cnt > 8 or expected_end != len(payload):
            raise ValueError("Invalid audio_key_count / length")
        for _ in range(ak_cnt):
            t_ms, cue_i, vol_pct, pitch_semi, _res, asset_raw = struct.unpack_from("<IBBbB32s", payload, pos)
            pos += 40
            audio_keys.append({
                "t_ms": t_ms,
                "cue": SOUND_CUES[cue_i] if cue_i < len(SOUND_CUES) else "none",
                "volume_pct": vol_pct,
                "pitch_semitones": pitch_semi,
                "asset": unpack_fixed_str(asset_raw),
            })
        if has_media:
            ma_raw, mp_idx, _m0, _m1, _m2 = struct.unpack_from("<32sBBBB", payload, pos)
            pos += 36
            media_asset = unpack_fixed_str(ma_raw)
            media_placement = MEDIA_PLACEMENTS[mp_idx] if mp_idx < len(MEDIA_PLACEMENTS) else "center"
        if has_v3_ext:
            fam_raw, bg_raw, ctx_i, bg_opa, _rext = struct.unpack_from("<24s40sBBH", payload, pos)
            pos += 68
            family_str = unpack_fixed_str(fam_raw)
            bg_media_asset = unpack_fixed_str(bg_raw)
            context_mode = CONTEXT_MODES[ctx_i] if ctx_i < len(CONTEXT_MODES) else "full"
            bg_media_opacity = bg_opa

    out = {
        "schema_version": version,
        "id": sc_id,
        "name": unpack_fixed_str(name_raw),
        "category": CATEGORIES[cat_i] if cat_i < len(CATEGORIES) else "idle_play",
        "duration_ms": dur_ms,
        "loop": bool(loop_u8),
        "priority": prio,
        "idle_weight": idle_w,
        "show_weather_badge": bool(badge_u8),
        "badge_text": unpack_fixed_str(badge_raw),
        "tags": tags_str,
        "eye_keys": eye_keys,
        "motion_keys": motion_keys,
        "props": props,
        "emitters": emitters,
        "audio_keys": audio_keys,
    }
    if media_asset:
        out["media_asset"] = media_asset
        out["media_placement"] = media_placement
    if family_str:
        out["family"] = family_str
    if bg_media_asset:
        out["bg_media_asset"] = bg_media_asset
        out["bg_media_opacity"] = bg_media_opacity
    if context_mode != "full":
        out["context_mode"] = context_mode
    return out


def encode_cmd(cmd: int, arg1: int = 0, arg2: int = 0, arg3: int = 0) -> bytes:
    return struct.pack("<IBBbBI", CMD_MAGIC, cmd & 0xFF, arg1 & 0xFF, max(-128, min(127, arg2)), arg3 & 0xFF, 0)


def _cpp_pascal(s: str) -> str:
    parts = [p for p in re.split(r"[^a-zA-Z0-9]+", s) if p]
    return "".join(p[:1].upper() + p[1:] for p in parts) or "Custom"


def export_cpp_header(sc: dict[str, Any]) -> str:
    name = re.sub(r"[^a-zA-Z0-9_]", "_", str(sc.get("name", "custom_scenario")))
    fn_name = f"MakeCustomScenario_{_cpp_pascal(name)}"

    cat_map = {
        "holiday": "ScenarioCategory::kHoliday",
        "music": "ScenarioCategory::kMusic",
        "food": "ScenarioCategory::kFood",
        "relax": "ScenarioCategory::kRelax",
        "work_search": "ScenarioCategory::kWorkSearch",
        "weather": "ScenarioCategory::kWeather",
        "idle_play": "ScenarioCategory::kIdlePlay",
        "utility": "ScenarioCategory::kUtility",
    }
    emo_map = {e: f"EmotionId::k{_cpp_pascal(e)}" for e in EMOTIONS}
    mouth_map = {m: f"KawaiiMouthType::k{_cpp_pascal(m)}" for m in MOUTHS}
    mouth_map["cat_w"] = "KawaiiMouthType::kCatW"
    mouth_map["surprised_o"] = "KawaiiMouthType::kSurprisedO"
    ease_map = {
        "min_jerk": "EaseType::kMinJerk",
        "ease_out_back": "EaseType::kEaseOutBack",
        "spring_damped": "EaseType::kSpringDamped",
        "linear_clamped": "EaseType::kLinearClamped",
    }
    icon_map = {ic: f"IconType::k{_cpp_pascal(ic)}" for ic in ICONS}
    icon_map["pix_gamepad"] = "IconType::kPixGamePad"
    icon_map["pix_rain_cloud"] = "IconType::kPixRainCloud"
    icon_map["pix_music_note"] = "IconType::kPixMusicNote"
    path_map = {p: f"PropPathType::k{_cpp_pascal(p)}" for p in PATHS}
    path_map["traverse_lr"] = "PropPathType::kTraverseLR"
    path_map["scan_lr"] = "PropPathType::kScanLR"
    part_map = {p: f"ParticleType::k{_cpp_pascal(p)}" for p in PARTICLES}

    eye_keys = (sc.get("eye_keys") or [])[:8]
    motion_keys = (sc.get("motion_keys") or [])[:8]
    props = (sc.get("props") or [])[:6]
    emitters = (sc.get("emitters") or [])[:2]

    lines = [
        "#pragma once",
        "",
        '#include "deskbot_scenario_types.h"',
        "#include <cstdio>",
        "",
        "namespace deskbot {",
        "",
        f"inline ScenarioDef {fn_name}() {{",
        "    ScenarioDef s{};",
        "    s.id = kCustomScenarioId;",
        f'    std::snprintf(s.name, sizeof(s.name), "%s", "{name[:31]}");',
        f'    s.category = {cat_map.get(sc.get("category", "idle_play"), "ScenarioCategory::kIdlePlay")};',
        f'    s.duration_ms = {max(500, int(sc.get("duration_ms", 7000)))}U;',
        f'    s.loop = {"true" if sc.get("loop", True) else "false"};',
        f'    s.priority = {min(255, max(0, int(sc.get("priority", 25))))}U;',
        f'    s.idle_weight = {min(255, max(0, int(sc.get("idle_weight", 15))))}U;',
        f'    s.show_weather_badge = {"true" if sc.get("show_weather_badge", False) else "false"};',
        f'    std::snprintf(s.badge_text, sizeof(s.badge_text), "%s", "{str(sc.get("badge_text", ""))[:31]}");',
    ]

    for idx, ek in enumerate(eye_keys):
        lines.append(
            f'    s.eye_keys[{idx}] = {{{int(ek.get("t_ms", 0))}U, '
            f'{emo_map.get(ek.get("emotion", "neutral"), "EmotionId::kNeutral")}, '
            f'{"true" if ek.get("override_gaze", False) else "false"}, '
            f'{float(ek.get("gaze_x", 0.0)):.3f}f, {float(ek.get("gaze_y", 0.0)):.3f}f, '
            f'{int(ek.get("follow_prop_idx", -1))}, '
            f'{"true" if ek.get("use_mouth_override", False) else "false"}, '
            f'{mouth_map.get(ek.get("mouth_override", "none"), "KawaiiMouthType::kNone")}}};'
        )
    lines.append(f"    s.eye_key_count = {len(eye_keys)}U;")

    for idx, mk in enumerate(motion_keys):
        lines.append(
            f'    s.motion_keys[{idx}] = {{{int(mk.get("t_ms", 0))}U, '
            f'{float(mk.get("pan_deg", 0.0)):.2f}f, {float(mk.get("tilt_deg", 0.0)):.2f}f, '
            f'{int(mk.get("duration_ms", 400))}U, '
            f'{ease_map.get(mk.get("ease", "min_jerk"), "EaseType::kMinJerk")}}};'
        )
    lines.append(f"    s.motion_key_count = {len(motion_keys)}U;")

    for idx, pr in enumerate(props):
        col = parse_hex_color(pr.get("color_hex", "#FFFFFF"))
        acc = parse_hex_color(pr.get("accent_hex", "#4CF2FF"))
        lines.append(
            f'    s.props[{idx}] = {{{icon_map.get(pr.get("icon", "none"), "IconType::kNone")}, '
            f'{"true" if pr.get("foreground", True) else "false"}, '
            f'0x{col:06X}U, 0x{acc:06X}U, '
            f'{path_map.get(pr.get("path", "static"), "PropPathType::kStatic")}, '
            f'{float(pr.get("cx", 233.0)):.2f}f, {float(pr.get("cy", 233.0)):.2f}f, '
            f'{float(pr.get("amp_x", 0.0)):.2f}f, {float(pr.get("amp_y", 0.0)):.2f}f, '
            f'{float(pr.get("freq_hz", 0.5)):.3f}f, {float(pr.get("phase", 0.0)):.3f}f, '
            f'{float(pr.get("scale", 1.0)):.3f}f, {int(pr.get("start_ms", 0))}U, {int(pr.get("end_ms", 0))}U}};'
        )
    lines.append(f"    s.prop_count = {len(props)}U;")

    for idx, em in enumerate(emitters):
        col = parse_hex_color(em.get("color_hex", "#FFFFFF"))
        acc = parse_hex_color(em.get("accent_hex", "#4CF2FF"))
        lines.append(
            f'    s.emitters[{idx}] = {{{part_map.get(em.get("type", "none"), "ParticleType::kNone")}, '
            f'0x{col:06X}U, 0x{acc:06X}U, '
            f'{float(em.get("origin_x", 233.0)):.2f}f, {float(em.get("origin_y", 120.0)):.2f}f, '
            f'{float(em.get("spread_x", 160.0)):.2f}f, {float(em.get("speed_y", 60.0)):.2f}f, '
            f'{int(em.get("count", 8))}U, {int(em.get("attach_prop_idx", -1))}}};'
        )
    lines.append(f"    s.emitter_count = {len(emitters)}U;")
    lines.append("    return s;")
    lines.append("}")
    lines.append("")
    lines.append("} // namespace deskbot")
    lines.append("")
    return "\n".join(lines)


def get_schema() -> dict[str, Any]:
    return {
        "dbs_version": DBS_VERSION,
        "categories": CATEGORIES,
        "context_modes": CONTEXT_MODES,
        "emotions": EMOTIONS,
        "mouths": MOUTHS,
        "icons": ICONS,
        "icon_groups": ICON_GROUPS,
        "paths": PATHS,
        "particles": PARTICLES,
        "eases": EASES,
        "weathers": WEATHERS,
        "sound_cues": SOUND_CUES,
    }


def _category_sd_subdir(cat: str) -> str:
    if cat == "holiday":
        return "holiday"
    if cat == "music":
        return "music"
    if cat in ("relax", "weather", "food"):
        return "mood"
    return "custom"


def resolve_bundle_asset(sd_dir: Path, rel: str) -> Path | None:
    """Resolve a relative asset inside the bundle, including symlink containment."""
    if not rel or Path(rel).is_absolute() or ".." in Path(rel).parts:
        return None
    root = sd_dir.resolve()
    for prefix in ("", "media", "sounds"):
        candidate = (root / prefix / rel).resolve()
        if candidate.is_relative_to(root) and candidate.is_file():
            return candidate
    return None


def write_bundle_manifest(sd_out_dir: Path, scenarios_meta: list[dict[str, Any]]) -> dict[str, Any]:
    """Single stdlib manifest writer used by Studio exports and the asset pipeline."""
    audio_files = sorted(
        p.relative_to(sd_out_dir).as_posix()
        for p in (sd_out_dir / "sounds").rglob("*")
        if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in (".ogg", ".wav")
    )
    packs_dir = sd_out_dir / "sounds" / "packs"
    sound_packs = sorted(p.name for p in packs_dir.iterdir() if p.is_dir() and not p.name.startswith(".")) if packs_dir.is_dir() else []

    missing_refs: list[str] = []
    for sc in scenarios_meta:
        for rel in [sc.get("media_asset", ""), sc.get("bg_media_asset", ""), *sc.get("audio_assets", [])]:
            if not rel:
                continue
            if not resolve_bundle_asset(sd_out_dir, rel):
                missing_refs.append(f"{sc['name']} -> {rel}")

    # Exclude the manifest itself to keep repeated exports idempotent.
    total_bytes = sum(p.stat().st_size for p in sd_out_dir.rglob("*") if p.is_file() and p != sd_out_dir / "deskbot.json")
    sprite_count = sum(
        1 for p in (sd_out_dir / "media" / "sprites").rglob("*")
        if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in (".bin", ".png")
    ) if (sd_out_dir / "media" / "sprites").is_dir() else 0
    wallpaper_count = sum(
        1 for p in (sd_out_dir / "media" / "wallpapers").rglob("*")
        if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in (".bin", ".png")
    ) if (sd_out_dir / "media" / "wallpapers").is_dir() else 0
    eye_overlay_count = sum(
        1 for p in (sd_out_dir / "media" / "eyes").rglob("*")
        if p.is_file() and not p.name.startswith(".") and p.suffix.lower() in (".bin", ".png", ".gif")
    ) if (sd_out_dir / "media" / "eyes").is_dir() else 0
    family_count = len({s.get("family", "") for s in scenarios_meta if s.get("family")})
    manifest = {
        "schema_version": 3,
        "scenario_count": len(scenarios_meta),
        "family_count": family_count,
        "gif_count": sum(1 for p in (sd_out_dir / "media" / "gifs").rglob("*.gif") if p.is_file()),
        "sprite_count": sprite_count,
        "wallpaper_count": wallpaper_count,
        "eye_overlay_count": eye_overlay_count,
        "music_count": sum(1 for p in (sd_out_dir / "music").rglob("*") if p.is_file() and p.suffix.lower() in (".ogg", ".wav")),
        "sound_file_count": len(audio_files),
        "sound_packs": sound_packs,
        "total_bytes": total_bytes,
        "missing_refs": missing_refs,
        "scenarios": [
            {
                "name": s["name"],
                "family": s["family"],
                "path": s["path"],
                "category": s["category"],
                "context_mode": s["context_mode"],
                "tags": s["tags"],
                "bytes": s["bytes"],
            }
            for s in scenarios_meta
        ],
        "audio_files": audio_files,
    }
    catalog_path = Path(__file__).resolve().parents[2] / "scenarios/catalog.library50.json"
    if catalog_path.is_file():
        catalog = json.loads(catalog_path.read_text())
        expected = {e["canonical_id"] for e in catalog["entries"]}
        if catalog.get("status") == "active" and {s["name"] for s in scenarios_meta} == expected and len(scenarios_meta) == 50:
            manifest["library"] = "library50"
            manifest["rig_registry_version"] = catalog["rig_registry_version"]
            manifest["rig_registry_sha256"] = catalog["rig_registry_sha256"]
            aliases_path = catalog_path.parent / "library50-aliases.json"
            manifest["compatibility"] = json.loads(aliases_path.read_text())
            (sd_out_dir / "config").mkdir(parents=True, exist_ok=True)
            (sd_out_dir / "config/rig-registry.txt").write_text(f"{catalog['rig_registry_version']} {catalog['rig_registry_sha256']}\n")
    manifest["total_bytes"] = sum(p.stat().st_size for p in sd_out_dir.rglob("*") if p.is_file() and p != sd_out_dir / "deskbot.json")
    (sd_out_dir / "deskbot.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    return manifest


def export_sd_bundle(
    scenarios_dir: Path,
    out_dir: Path,
    audio_src_dir: Path | None = None,
    convert_audio: bool = True,
) -> dict[str, Any]:
    standard_dirs = [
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
    for rel in standard_dirs:
        (out_dir / rel).mkdir(parents=True, exist_ok=True)

    known_subdirs = {
        "conversation", "daily", "emotion_expr", "games",
        "holiday", "mood", "music", "custom",
    }
    exported_scenarios: list[dict[str, Any]] = []
    json_files = sorted(
        p for p in scenarios_dir.rglob("*.deskbot.json")
        if "dist" not in p.relative_to(scenarios_dir).parts and not p.name.startswith(".")
    )
    for jf in json_files:
        src = json.loads(jf.read_text(encoding="utf-8"))
        name = re.sub(r"[^a-zA-Z0-9_-]", "_", str(src.get("name", jf.stem.replace(".deskbot", ""))).strip())[:31]
        if not name:
            continue
        src["name"] = name
        dbs_bytes = encode_dbs(src, version=DBS_VERSION)
        dec = decode_dbs(dbs_bytes)
        if dec["name"] != name:
            raise AssertionError(f"Round-trip verification failed for {jf.name}")
        rel_parts = jf.relative_to(scenarios_dir).parts
        subdir = rel_parts[0] if len(rel_parts) >= 2 and rel_parts[0] in known_subdirs else _category_sd_subdir(str(src.get("category", "idle_play")))
        rel_path = f"scenarios/{subdir}/{name}.dbs"
        (out_dir / rel_path).write_bytes(dbs_bytes)
        exported_scenarios.append({
            "name": name,
            "family": dec.get("family", name.split("__v")[0]),
            "path": rel_path,
            "category": dec["category"],
            "context_mode": dec.get("context_mode", "full"),
            "tags": dec.get("tags", ""),
            "bytes": len(dbs_bytes),
            "media_asset": dec.get("media_asset", ""),
            "bg_media_asset": dec.get("bg_media_asset", ""),
            "audio_assets": [ak["asset"] for ak in dec.get("audio_keys", []) if ak.get("asset")],
        })

    converted_audio: list[str] = []
    if audio_src_dir is not None and audio_src_dir.is_dir():
        ffmpeg_bin = shutil.which("ffmpeg") if convert_audio else None
        for af in sorted(audio_src_dir.rglob("*")):
            if not af.is_file() or af.name.startswith("."):
                continue
            rel_af = af.relative_to(audio_src_dir)
            ext = af.suffix.lower()
            if ext in (".ogg", ".wav"):
                dst = out_dir / "sounds" / rel_af
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(af, dst)
                converted_audio.append(str(dst.relative_to(out_dir)))
            elif ffmpeg_bin and ext in (".mp3", ".m4a", ".flac", ".aac"):
                dst = (out_dir / "sounds" / rel_af).with_suffix(".ogg")
                dst.parent.mkdir(parents=True, exist_ok=True)
                subprocess.run(
                    [
                        ffmpeg_bin, "-y", "-i", str(af),
                        "-ac", "1", "-ar", "24000",
                        "-c:a", "libopus", "-b:a", "32k", "-vbr", "on",
                        str(dst),
                    ],
                    check=True,
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                )
                converted_audio.append(str(dst.relative_to(out_dir)))

    write_bundle_manifest(out_dir, exported_scenarios)
    return {
        "out_dir": str(out_dir),
        "scenario_count": len(exported_scenarios),
        "audio_count": len(converted_audio),
        "manifest": str(out_dir / "deskbot.json"),
    }


def _run_self_test_in(dist_dir: Path) -> int:
    repo_root = Path(__file__).resolve().parents[2]
    scen_dir = repo_root / "scenarios"
    dist_dir.mkdir(parents=True, exist_ok=True)

    # Verify any existing v1 .dbs files remain readable
    for old_dbs in sorted(dist_dir.glob("*.dbs")):
        dec_old = decode_dbs(old_dbs.read_bytes())
        assert dec_old["name"], f"Empty name in {old_dbs.name}"

    json_files = sorted(p for p in scen_dir.rglob("*.deskbot.json") if "dist" not in p.relative_to(scen_dir).parts)
    if not json_files:
        raise RuntimeError("No .deskbot.json files found in scenarios/")

    for jf in json_files:
        src = json.loads(jf.read_text(encoding="utf-8"))
        dbs = encode_dbs(src, version=DBS_VERSION)
        dec = decode_dbs(dbs)
        assert dec["name"] == src["name"], f"name mismatch in {jf.name}"
        assert dec["schema_version"] in (DBS_VERSION_V2, DBS_VERSION)
        assert len(dec["props"]) == len(src["props"]), f"props mismatch in {jf.name}"
        assert len(dec["eye_keys"]) == len(src["eye_keys"]), f"eye_keys mismatch in {jf.name}"

        dbs_v1 = encode_dbs(src, version=DBS_VERSION_V1)
        dec_v1 = decode_dbs(dbs_v1)
        assert dec_v1["schema_version"] == DBS_VERSION_V1
        assert dec_v1["name"] == src["name"]

        out_dbs = dist_dir / f"{src['name']}.dbs"
        out_dbs.write_bytes(dbs)
        out_hdr = dist_dir / f"{src['name']}.h"
        out_hdr.write_text(export_cpp_header(src), encoding="utf-8")
        print(f"[PASS] {jf.name}: v2={len(dbs)}B v1={len(dbs_v1)}B -> {out_dbs.name} + {out_hdr.name}")

    # Verify v2 tags + audio_keys + optional media_asset round-trip
    sample = json.loads(json_files[0].read_text(encoding="utf-8"))
    sample["tags"] = "sd,holiday,test"
    sample["audio_keys"] = [{"t_ms": 250, "cue": "holiday_jingle", "volume_pct": 88, "pitch_semitones": -2, "asset": "sfx/jingle.ogg"}]
    sample["media_asset"] = "gifs/santa.gif"
    sample["media_placement"] = "center"
    dec2 = decode_dbs(encode_dbs(sample, version=DBS_VERSION))
    assert dec2["tags"] == "sd,holiday,test"
    assert len(dec2["audio_keys"]) == 1 and dec2["audio_keys"][0]["asset"] == "sfx/jingle.ogg"
    assert dec2.get("media_asset") == "gifs/santa.gif" and dec2.get("media_placement") == "center"
    print("[PASS] Python .dbs v2 tags + audio_keys + media_asset round-trip")

    # Verify CRC corruption rejection
    sample_dbs = bytearray(encode_dbs(sample, version=DBS_VERSION))
    sample_dbs[-1] ^= 0x5A
    try:
        decode_dbs(bytes(sample_dbs))
        raise AssertionError("Corrupted .dbs was not rejected")
    except ValueError:
        print("[PASS] Python codec CRC32 corruption rejection")

    bundle_res = export_sd_bundle(scen_dir, dist_dir / "sdcard_bundle")
    print(f"[PASS] SD bundle exported: {bundle_res['scenario_count']} scenarios -> {bundle_res['out_dir']}")
    return 0


def _run_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="deskbot_codec_test_") as tmp:
        return _run_self_test_in(Path(tmp))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Deskbot-2 Scenario Codec CLI")
    parser.add_argument("--self-test", action="store_true", help="Verify round-trip and export .dbs/.h")
    parser.add_argument("--export-sd", type=Path, help="Export SD card directory bundle to target path")
    parser.add_argument("--audio-src", type=Path, default=None, help="Optional source folder of audio files to bundle/convert")
    args = parser.parse_args()
    if args.self_test:
        raise SystemExit(_run_self_test())
    if args.export_sd:
        repo_root = Path(__file__).resolve().parents[2]
        res = export_sd_bundle(repo_root / "scenarios", args.export_sd, args.audio_src)
        print(json.dumps(res, indent=2))
