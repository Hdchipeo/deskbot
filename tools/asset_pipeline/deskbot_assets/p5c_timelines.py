"""Author and maintain the 19 P5-C Daily Companion timelines & storyboards.

Includes:
  - 2 Daily Companion mini-scenes : s07_weather_rain, s09_alarm_wakeup
  - 5 Core micro-reactions        : m01_wake_ack, m03_sneaky_wink, m05_shock, m09_task_success, m10_notify
  - 12 Eye procedural animations  : e01_idle_breathe .. e12_speaking (eye_only, DeskbotEyes SDF)

All 19 entries are marked `review_required` (never self-approved) with strict
`interrupt_policy: "voice_preempts_scene"`, monotonic timestamps, >=4 beat markers,
and zero badge-over-eye placement.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any


def _tl(
    scene_id: str,
    title_vi: str,
    duration_ms: int,
    *,
    prop_refs: list[str],
    rig_refs: list[str],
    prop_runtime: str,
    audio_runtime: str,
    gaps: list[str],
    eye: list[dict[str, Any]],
    prop: list[dict[str, Any]],
    motion: list[dict[str, Any]],
    foley: list[dict[str, Any]],
    character_sfx: list[dict[str, Any]],
    ambience: list[dict[str, Any]],
    markers: list[dict[str, Any]],
    voice_note: str = "Voice immediately preempts scene",
) -> dict[str, Any]:
    return {
        "schema_version": 1,
        "scene_id": scene_id,
        "title_vi": title_vi,
        "status": "review_required",
        "clock": "scene_monotonic_ms",
        "duration_ms": duration_ms,
        "master_fps": 30,
        "device_fps": 12,
        "interrupt_policy": "voice_preempts_scene",
        "pilot_anchor": None,
        "prop_refs": prop_refs,
        "rig_refs": rig_refs,
        "runtime_mapping": {
            "director_scene_id": None,
            "prop_runtime": prop_runtime,
            "audio_runtime": audio_runtime,
            "servo_runtime": "normalized_cue_not_wired_to_director" if motion else "eye_only_fallback",
            "gaps": gaps,
        },
        "tracks": {
            "eye": eye,
            "prop": prop,
            "motion": motion,
            "foley": foley,
            "character_sfx": character_sfx,
            "ambience": ambience,
            "voice_state": [{"at_ms": 0, "state": "allow_wake", "preemptible": True, "note": voice_note}],
            "markers": markers,
        },
    }


def _e(at_ms: int, emotion: str, gx: float, gy: float, blink: int, note: str, variant: int = 0) -> dict[str, Any]:
    return {"at_ms": at_ms, "emotion": emotion, "variant": variant, "gaze_x": gx, "gaze_y": gy, "blink": blink, "note": note}


def _m(at_ms: int, verb: str, pan: float, tilt: float, note: str, easing: str = "ease_in_out") -> dict[str, Any]:
    return {"at_ms": at_ms, "verb": verb, "pan_norm": pan, "tilt_norm": tilt, "easing": easing, "note": note}


def _mk(at_ms: int, beat: str, kind: str, note: str) -> dict[str, Any]:
    return {"at_ms": at_ms, "beat": beat, "kind": kind, "note": note}


def build_p5c_timelines_spec() -> dict[str, tuple[dict[str, Any], str]]:
    specs: dict[str, tuple[dict[str, Any], str]] = {}

    # ------------------------------------------------------------------
    # 2 Daily Companion Mini-Scenes
    # ------------------------------------------------------------------
    specs["s07_weather_rain"] = (
        _tl(
            "s07_weather_rain", "Trời mưa", 4200,
            prop_refs=["p022", "p023"],
            rig_refs=["rig_stage_ortho_v1", "rig_water_drops"],
            prop_runtime="planned_p5c",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-C daily scene: requires V2SceneId expansion and weather state binding"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle start"),
                _e(260, "curious", 0.0, -0.34, 0, "Look up sensing sky"),
                _e(960, "sad", -0.06, -0.18, 0, "Mild squint as raindrop falls"),
                _e(1650, "funny", 0.08, 0.14, 1, "Shrug-blink off drizzle"),
                _e(2750, "happy", 0.0, -0.16, 0, "Soft cloud clears, cheerful smile", variant=1),
                _e(3720, "neutral", 0.0, 0.0, 1, "Return idle blink"),
            ],
            prop=[
                {
                    "at_ms": 340, "end_ms": 2650, "layer": "L2", "ref": "p023",
                    "action": "rain_cloud_drift_upper_clear_zone",
                    "anchor_xy_px": [233, 108], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Slate rain cloud floats in upper safe margin (zero eye overlap)",
                },
                {
                    "at_ms": 2480, "end_ms": 3950, "layer": "L3", "ref": "p022",
                    "action": "soft_cloud_clear_drift",
                    "anchor_xy_px": [310, 118], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Warm cream cloud drifts across clear upper-right margin",
                },
            ],
            motion=[
                _m(280, "look_sky", 0.0, 0.16, "Tilt up before rain cloud enters"),
                _m(1100, "rain_shrug", -0.08, -0.10, "Tiny dodge from raindrop"),
                _m(2780, "clear_smile", 0.06, 0.08, "Cheer up as cloud clears"),
                _m(3750, "settle_neutral", 0.0, 0.0, "Return neutral"),
            ],
            foley=[
                {"at_ms": 360, "event_id": "cloud_in", "clip": "fx_whoosh_soft", "bus": "foley", "gain_db": -16, "loop": False},
                {"at_ms": 920, "event_id": "rain_drop_1", "clip": "fx_rain_patter", "bus": "foley", "gain_db": -12, "loop": False},
                {"at_ms": 1680, "event_id": "rain_drop_2", "clip": "fx_rain_patter", "bus": "foley", "gain_db": -14, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2860, "event_id": "clear_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -12, "loop": False},
            ],
            ambience=[
                {"at_ms": 400, "stop_ms": 2600, "event_id": "rain_bed", "clip": "amb_rain_soft", "bus": "ambience", "gain_db": -22, "fade_ms": 400, "loop": True},
            ],
            markers=[
                _mk(260, "1_anticipation", "anticipation", "Eyes glance upward at sky"),
                _mk(1080, "2_rain_action", "action", "Rain cloud drops bold cyan droplets"),
                _mk(2780, "3_clear_payoff", "payoff", "Soft cream cloud replaces storm"),
                _mk(3720, "4_settle", "settle", "Warm smile blink back to idle"),
            ],
        ),
        "Weather rain scene: upper-margin slate rain cloud (0% eye overlap), drizzle shrug, clearing cloud smile.",
    )

    specs["s09_alarm_wakeup"] = (
        _tl(
            "s09_alarm_wakeup", "Chuông thức dậy", 4000,
            prop_refs=["p031", "p021"],
            rig_refs=["rig_stage_ortho_v1"],
            prop_runtime="planned_p5c",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-C daily scene: requires V2SceneId expansion and alarm event trigger"],
            eye=[
                _e(0, "sleepy", -0.04, 0.22, 2, "Still asleep peacefully", variant=2),
                _e(740, "surprise", 0.0, 0.16, 0, "Jolted awake by twin bells"),
                _e(1500, "curious", 0.0, 0.26, 1, "Double-blink groggy glance down"),
                _e(2280, "happy", 0.18, -0.18, 0, "Spot morning sun rising", variant=1),
                _e(3460, "neutral", 0.0, 0.0, 1, "Awake and ready blink"),
            ],
            prop=[
                {
                    "at_ms": 400, "end_ms": 3350, "layer": "L2", "ref": "p031",
                    "action": "twin_bell_ring_and_settle",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Ringing alarm clock low foreground (zero eye overlap)",
                },
                {
                    "at_ms": 2150, "end_ms": 3820, "layer": "L3", "ref": "p021",
                    "action": "morning_sun_rise_clear_corner",
                    "anchor_xy_px": [348, 120], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Warm p021 sun in upper-right clear zone (0% eye overlap)",
                },
            ],
            motion=[
                _m(720, "startle_pop", 0.0, 0.18, "Jump awake on alarm onset", easing="ease_out"),
                _m(1550, "groggy_tilt", -0.10, -0.08, "Shake off sleepiness"),
                _m(2350, "sun_greet", 0.12, 0.10, "Warm nod toward sun"),
                _m(3480, "settle_neutral", 0.0, 0.0, "Ready upright"),
            ],
            foley=[
                {"at_ms": 700, "event_id": "alarm_1", "clip": "fx_alarm_ring", "bus": "foley", "gain_db": -12, "loop": False},
                {"at_ms": 1400, "event_id": "alarm_2", "clip": "fx_alarm_ring", "bus": "foley", "gain_db": -13, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 760, "event_id": "wake_jolt", "clip": "fx_nemo_surprise", "bus": "character_sfx", "gain_db": -11, "loop": False},
                {"at_ms": 2400, "event_id": "morning_cheer", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -11, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(180, "1_asleep", "anticipation", "Closed sleepy lids before ring"),
                _mk(740, "2_alarm_jolt", "action", "Twin-bell clock rings, eyes snap wide"),
                _mk(2380, "3_sun_payoff", "payoff", "Morning sun greets happy Nemo"),
                _mk(3480, "4_settle", "settle", "Awake blink to idle"),
            ],
        ),
        "Alarm wake-up scene: sleeping eyes -> ringing twin-bell clock low center -> jolt -> morning sun upper-right.",
    )

    # ------------------------------------------------------------------
    # 5 Core Micro-Reactions
    # ------------------------------------------------------------------
    specs["m01_wake_ack"] = (
        _tl(
            "m01_wake_ack", "Chào khi được gọi", 1300,
            prop_refs=["p063"], rig_refs=[],
            prop_runtime="planned_p5c", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction asset staged offline; wire to wake ack slot in P6"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(180, "happy", 0.06, -0.06, 0, "Bright wake ack"),
                _e(960, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[{"at_ms": 140, "end_ms": 1120, "layer": "L2", "ref": "p063", "action": "sparkle_pop_upper_right", "anchor_xy_px": [344, 134], "opacity": 1.0, "easing": "ease_out", "note": "Clear corner sparkle"}],
            motion=[_m(180, "ack_nod", 0.04, 0.12, "Perk up nod"), _m(920, "settle", 0.0, 0.0, "Neutral")],
            foley=[],
            character_sfx=[{"at_ms": 190, "event_id": "wake_pip", "clip": "fx_nemo_pip", "bus": "character_sfx", "gain_db": -12, "loop": False}],
            ambience=[],
            markers=[_mk(120, "1_ready", "anticipation", "Alert start"), _mk(320, "2_sparkle", "action", "Sparkle pop"), _mk(680, "3_hold", "payoff", "Friendly nod"), _mk(1020, "4_settle", "settle", "Blink idle")],
        ),
        "Wake acknowledgment micro-reaction with p063 sparkle in upper-right clear zone.",
    )

    specs["m03_sneaky_wink"] = (
        _tl(
            "m03_sneaky_wink", "Tinh nghịch nháy mắt", 900,
            prop_refs=["p063"], rig_refs=[],
            prop_runtime="planned_p5c", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction asset staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Neutral"),
                _e(140, "wink", 0.14, -0.04, 0, "Cheeky wink"),
                _e(680, "neutral", 0.0, 0.0, 1, "Settle blink"),
            ],
            prop=[{"at_ms": 190, "end_ms": 780, "layer": "L2", "ref": "p063", "action": "twinkle_accent", "anchor_xy_px": [344, 134], "opacity": 1.0, "easing": "ease_out", "note": "Clear upper-right sparkle"}],
            motion=[_m(150, "cheeky_tilt", 0.14, 0.06, "Playful head tilt"), _m(660, "settle", 0.0, 0.0, "Return")],
            foley=[],
            character_sfx=[{"at_ms": 180, "event_id": "wink_sfx", "clip": "fx_nemo_wink", "bus": "character_sfx", "gain_db": -12, "loop": False}],
            ambience=[],
            markers=[_mk(80, "1_glance", "anticipation", "Side glance"), _mk(240, "2_wink", "action", "Wink + sparkle"), _mk(520, "3_hold", "payoff", "Cheeky grin hold"), _mk(760, "4_settle", "settle", "Blink idle")],
        ),
        "Playful sneaky wink micro-reaction with p063 sparkle and subtle fx_nemo_wink.",
    )

    specs["m05_shock"] = (
        _tl(
            "m05_shock", "Giật mình", 950,
            prop_refs=["p068"], rig_refs=[],
            prop_runtime="planned_p5c", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction asset staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Neutral"),
                _e(120, "shock", 0.0, -0.06, 0, "Wide shock eyes"),
                _e(680, "neutral", 0.0, 0.0, 1, "Recover blink"),
            ],
            prop=[{"at_ms": 100, "end_ms": 820, "layer": "L2", "ref": "p068", "action": "exclamation_pop_outer_right", "anchor_xy_px": [368, 134], "opacity": 1.0, "easing": "ease_out", "note": "Outer-right clear zone, 0% eye overlap"}],
            motion=[_m(110, "recoil", -0.04, 0.16, "Quick backward recoil", easing="ease_out"), _m(660, "settle", 0.0, 0.0, "Return")],
            foley=[],
            character_sfx=[{"at_ms": 120, "event_id": "shock_pip", "clip": "fx_nemo_surprise", "bus": "character_sfx", "gain_db": -10, "loop": False}],
            ambience=[],
            markers=[_mk(60, "1_neutral", "anticipation", "Calm before pop"), _mk(180, "2_shock_pop", "action", "Exclamation pops cleanly"), _mk(480, "3_hold", "payoff", "Wide stare hold"), _mk(760, "4_settle", "settle", "Settle blink")],
        ),
        "Startled shock micro-reaction with p068 exclamation outside eye zone.",
    )

    specs["m09_task_success"] = (
        _tl(
            "m09_task_success", "Hoàn thành việc", 1800,
            prop_refs=["p035", "p062"], rig_refs=[],
            prop_runtime="planned_p5c", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction asset staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Neutral"),
                _e(220, "happy", 0.0, 0.0, 0, "Big proud smile", variant=2),
                _e(1360, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {"at_ms": 180, "end_ms": 1580, "layer": "L2", "ref": "p035", "action": "matte_check_pop", "anchor_xy_px": [340, 296], "opacity": 1.0, "easing": "ease_out", "note": "Matte checkmark without circle badge"},
                {"at_ms": 340, "end_ms": 1520, "layer": "L3", "ref": "p062", "action": "star_twinkle_upper_left", "anchor_xy_px": [132, 134], "opacity": 1.0, "easing": "ease_out", "note": "Crisp 5-pt star upper-left clear zone"},
            ],
            motion=[_m(220, "proud_nod", 0.0, -0.10, "Satisfied nod"), _m(1320, "settle", 0.0, 0.0, "Neutral")],
            foley=[],
            character_sfx=[
                {"at_ms": 200, "event_id": "success_chime", "clip": "fx_nemo_success", "bus": "character_sfx", "gain_db": -9, "loop": False},
                {"at_ms": 420, "event_id": "star_sparkle", "clip": "fx_nemo_sparkle", "bus": "character_sfx", "gain_db": -14, "loop": False},
            ],
            ambience=[],
            markers=[_mk(120, "1_ready", "anticipation", "Cue start"), _mk(300, "2_check_pop", "action", "Check pops low-right"), _mk(760, "3_star_payoff", "payoff", "5-pt star twinkle + proud smile"), _mk(1450, "4_settle", "settle", "Blink idle")],
        ),
        "Task success micro-reaction pairing approved matte p035 check and crisp 5-pt p062 star.",
    )

    specs["m10_notify"] = (
        _tl(
            "m10_notify", "Thông báo mới", 1100,
            prop_refs=["p032"], rig_refs=[],
            prop_runtime="planned_p5c", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction asset staged offline; trigger only on real notification"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(160, "curious", 0.24, -0.26, 0, "Glance up-right toward bell"),
                _e(840, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[{"at_ms": 100, "end_ms": 960, "layer": "L2", "ref": "p032", "action": "bell_swing_upper_right", "anchor_xy_px": [350, 114], "opacity": 1.0, "easing": "ease_out", "note": "Compact Blender swinging matte bell + lagging clapper (clear margin above curious eye)"}],
            motion=[_m(180, "peek_bell", 0.14, 0.12, "Turn toward notification bell"), _m(820, "settle", 0.0, 0.0, "Return")],
            foley=[{"at_ms": 160, "event_id": "bell_ding", "clip": "fx_bell_ring", "bus": "foley", "gain_db": -11, "loop": False}],
            character_sfx=[],
            ambience=[],
            markers=[_mk(80, "1_idle", "anticipation", "Before ring"), _mk(240, "2_bell_swing", "action", "Bell swings & chimes"), _mk(580, "3_look_payoff", "payoff", "Curious look up-right"), _mk(880, "4_settle", "settle", "Blink idle")],
        ),
        "Notification micro-reaction using Blender-rendered swinging p032 matte bell.",
    )

    # ------------------------------------------------------------------
    # 12 Core Eye Procedural Animations (eye_only, DeskbotEyes SDF)
    # ------------------------------------------------------------------
    eye_defs: list[tuple[str, str, int, list[dict[str, Any]], list[dict[str, Any]], list[dict[str, Any]], str]] = [
        (
            "e01_idle_breathe", "Nhịp thở idle", 2400,
            [_e(0, "neutral", 0.0, 0.0, 0, "Neutral center"), _e(800, "neutral", 0.04, -0.04, 0, "Subtle drift up-right"), _e(1600, "neutral", -0.04, 0.02, 1, "Soft idle blink"), _e(2300, "neutral", 0.0, 0.0, 0, "Loop seam")],
            [_m(0, "breathe_in", 0.0, 0.02, "Subtle rise"), _m(1200, "breathe_out", 0.0, -0.02, "Subtle drop")],
            [], "Looping gentle idle breath with intentional silence.",
        ),
        (
            "e02_saccade", "Liếc trái/phải", 450,
            [_e(0, "neutral", 0.0, 0.0, 0, "Center"), _e(100, "curious", -0.34, 0.0, 0, "Snap left"), _e(250, "curious", 0.34, 0.0, 0, "Snap right"), _e(400, "neutral", 0.0, 0.0, 0, "Settle")],
            [_m(120, "pan_follow", 0.06, 0.0, "Tiny follow-through")],
            [{"at_ms": 90, "event_id": "saccade_air", "clip": "fx_whoosh_soft", "bus": "foley", "gain_db": -22, "loop": False}],
            "Crisp left-right saccade then center settle.",
        ),
        (
            "e03_blink_soft", "Chớp mắt mềm", 200,
            [_e(0, "neutral", 0.0, 0.0, 1, "Single blink start"), _e(180, "neutral", 0.0, 0.0, 0, "Open settle")],
            [],
            [{"at_ms": 20, "event_id": "blink_tick", "clip": "fx_nemo_blink_tick", "bus": "character_sfx", "gain_db": -22, "loop": False}],
            "Fast soft close, gentle open; ultra-quiet optional tick.",
        ),
        (
            "e04_double_blink", "Chớp kép", 480,
            [_e(0, "neutral", 0.0, 0.0, 0, "Open"), _e(30, "curious", 0.0, 0.0, 1, "Blink 1"), _e(230, "curious", 0.04, 0.0, 0, "Brief open between blinks"), _e(260, "curious", 0.04, 0.0, 1, "Blink 2"), _e(460, "neutral", 0.0, 0.0, 0, "Open")],
            [_m(120, "tilt_hint", 0.04, 0.02, "Subtle inquisitive hint")],
            [{"at_ms": 30, "event_id": "db_1", "clip": "fx_nemo_blink_tick", "bus": "character_sfx", "gain_db": -24, "loop": False}],
            "Asymmetric inquisitive double blink.",
        ),
        (
            "e05_wink", "Nháy mắt", 500,
            [_e(0, "neutral", 0.0, 0.0, 0, "Open"), _e(90, "wink", 0.10, -0.04, 0, "Wink hold"), _e(420, "neutral", 0.0, 0.0, 0, "Open settle")],
            [_m(100, "wink_tilt", 0.12, 0.05, "Cheeky tilt"), _m(400, "settle", 0.0, 0.0, "Neutral")],
            [{"at_ms": 90, "event_id": "wink_pop", "clip": "fx_nemo_wink", "bus": "character_sfx", "gain_db": -13, "loop": False}],
            "Single-eye cheeky wink with small head tilt.",
        ),
        (
            "e06_curious", "Tò mò", 900,
            [_e(0, "neutral", 0.0, 0.0, 0, "Neutral"), _e(120, "curious", -0.22, -0.10, 0, "Gaze leads tilt"), _e(720, "neutral", 0.0, 0.0, 1, "Settle blink")],
            [_m(180, "curious_tilt", -0.16, 0.06, "Tilt follows eyes"), _m(720, "settle", 0.0, 0.0, "Neutral")],
            [{"at_ms": 140, "event_id": "curious_chirp", "clip": "fx_nemo_curious", "bus": "character_sfx", "gain_db": -12, "loop": False}],
            "Asymmetric curious eyes; gaze leads head tilt.",
        ),
        (
            "e07_happy", "Cười rạng rỡ", 1000,
            [_e(0, "neutral", 0.0, 0.0, 0, "Neutral"), _e(140, "happy", 0.0, -0.04, 0, "Happy bounce", variant=1), _e(820, "neutral", 0.0, 0.0, 1, "Settle blink")],
            [_m(150, "happy_nod", 0.0, 0.10, "Cheerful bounce"), _m(780, "settle", 0.0, 0.0, "Neutral")],
            [{"at_ms": 160, "event_id": "happy_trill", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -12, "loop": False}],
            "Joyful crescent smile with soft bounce nod.",
        ),
        (
            "e08_surprise", "Bất ngờ", 850,
            [_e(0, "neutral", 0.0, 0.0, 0, "Neutral"), _e(100, "surprise", 0.0, -0.08, 0, "Wide eyes overshoot"), _e(660, "neutral", 0.0, 0.0, 1, "Settle blink")],
            [_m(110, "recoil_up", 0.0, 0.14, "Tiny recoil"), _m(640, "settle", 0.0, 0.0, "Neutral")],
            [{"at_ms": 110, "event_id": "surprise_pip", "clip": "fx_nemo_surprise", "bus": "character_sfx", "gain_db": -11, "loop": False}],
            "Quick anticipation + wide eye overshoot + settle.",
        ),
        (
            "e09_sleepy", "Buồn ngủ", 2000,
            [_e(0, "neutral", 0.0, 0.06, 0, "Drowsy start"), _e(450, "surprise", 0.0, -0.06, 0, "Yawn inhale"), _e(1000, "sleepy", -0.04, 0.18, 2, "Heavy drooping lids", variant=1), _e(1700, "sleepy", -0.06, 0.22, 2, "Closed hold", variant=2)],
            [_m(460, "yawn_up", -0.04, 0.08, "Lift inhaling"), _m(1080, "droop_down", -0.10, -0.16, "Slow sleepy droop")],
            [{"at_ms": 480, "event_id": "sleepy_yawn", "clip": "fx_nemo_yawn", "bus": "character_sfx", "gain_db": -13, "loop": False}],
            "Sleepy drooping lids + soft yawn (no prop clutter).",
        ),
        (
            "e10_thinking", "Đang suy nghĩ", 1800,
            [_e(0, "neutral", 0.0, 0.0, 0, "Neutral"), _e(220, "focused", 0.26, -0.24, 0, "Look up-right thinking", variant=0), _e(1050, "curious", -0.18, -0.16, 0, "Cross-check thought"), _e(1560, "neutral", 0.0, 0.0, 1, "Settle blink")],
            [_m(280, "ponder_tilt", 0.08, 0.08, "Thoughtful tilt"), _m(1520, "settle", 0.0, 0.0, "Neutral")],
            [], "Intentional silence during thoughtful pause.",
        ),
        (
            "e11_listening", "Đang nghe", 1000,
            [_e(0, "neutral", 0.0, 0.0, 0, "Idle"), _e(180, "curious", 0.0, -0.06, 0, "Attentive listening hold"), _e(820, "curious", 0.02, -0.04, 0, "Hold attentive")],
            [_m(200, "lean_listen", 0.04, 0.08, "Attentive slight forward tilt")],
            [], "Strict silence while microphone active — never masks user speech.",
        ),
        (
            "e12_speaking", "Đang nói", 1000,
            [_e(0, "neutral", 0.0, 0.0, 0, "Start"), _e(180, "happy", 0.0, -0.02, 0, "Cadence beat 1"), _e(480, "curious", 0.06, 0.02, 0, "Cadence beat 2"), _e(780, "happy", -0.04, 0.0, 0, "Cadence beat 3", variant=1)],
            [_m(200, "talk_nod_1", 0.04, 0.06, "Subtle expressive nod"), _m(620, "talk_nod_2", -0.04, -0.04, "Balanced follow-through")],
            [], "Strict silence — syncs directly to real TTS audio RMS in runtime.",
        ),
    ]

    for eid, title_vi, dur, eyes, mots, sfxs, summary in eye_defs:
        fols = [s for s in sfxs if s["bus"] == "foley"]
        csfxs = [s for s in sfxs if s["bus"] == "character_sfx"]
        t1, t2, t3 = int(dur * 0.2), int(dur * 0.55), int(dur * 0.85)
        specs[eid] = (
            _tl(
                eid, title_vi, dur,
                prop_refs=[], rig_refs=[],
                prop_runtime="eye_only",
                audio_runtime="silence" if not sfxs else "dsp_only",
                gaps=["Procedural eye animation uses existing DeskbotEyes SDF presets unchanged"],
                eye=eyes, prop=[], motion=mots, foley=fols, character_sfx=csfxs, ambience=[],
                markers=[
                    _mk(0, "1_entry", "anticipation", "Start state"),
                    _mk(t1, "2_peak", "action", "Primary eye pose"),
                    _mk(t2, "3_hold", "payoff", "Acting hold"),
                    _mk(t3, "4_settle", "settle", "Return / loop seam"),
                ],
                voice_note="Voice/listening state always takes priority",
            ),
            summary,
        )

    return specs


def write_p5c_timelines(graphics_root: Path) -> list[str]:
    specs = build_p5c_timelines_spec()
    scenes_dir = graphics_root / "scenes"
    written: list[str] = []
    for sid, (tl, summary) in sorted(specs.items()):
        sdir = scenes_dir / sid
        sdir.mkdir(parents=True, exist_ok=True)
        (sdir / "timeline.json").write_text(json.dumps(tl, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        lines = [
            f"# Storyboard — `{sid}` ({tl['title_vi']}, P5-C)",
            "",
            f"- **Revision:** `P5-C Daily Companion` (`review_required`)",
            f"- **Duration:** `{tl['duration_ms']} ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`",
            f"- **Summary:** {summary}",
            "",
            "| Time (ms) | Beat | Kind | Note |",
            "| ---: | --- | --- | --- |",
        ]
        for mk in tl["tracks"]["markers"]:
            lines.append(f"| {mk['at_ms']} | `{mk['beat']}` | `{mk['kind']}` | {mk['note']} |")
        (sdir / "storyboard.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
        written.append(sid)

    # Mark all 19 P5-C animations review_required in animation_catalog.json (leave 6 P5-B.1 approved, 15 P5-D/E planned)
    anim_p = graphics_root / "animation_catalog.json"
    anim_doc = json.loads(anim_p.read_text(encoding="utf-8"))
    for a in anim_doc["animations"]:
        if a["id"] in specs:
            a["review_status"] = "review_required"
    anim_p.write_text(json.dumps(anim_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return written
