"""Author the final P5-E animation timeline & storyboard (`m11_low_battery`).

Brings active catalog animations to 40/40 (6 approved + 34 review_required;
`s16_focus_timer` stays reserved). Triggers only on real low-battery state.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from .p5c_timelines import _e, _m, _mk, _tl


def build_p5e_timelines_spec() -> dict[str, tuple[dict[str, Any], str]]:
    return {
        "m11_low_battery": (
            _tl(
                "m11_low_battery", "Pin yếu", 1800,
                prop_refs=["p071"],
                rig_refs=[],
                prop_runtime="planned_p5e",
                audio_runtime="offline_multibus_plus_2ch_sd_target",
                gaps=["Micro-reaction staged offline; trigger ONLY on real low-battery state"],
                eye=[
                    _e(0, "neutral", 0.0, 0.0, 0, "Idle start"),
                    _e(220, "sleepy", 0.0, 0.16, 2, "Heavy tired eyelids droop", variant=1),
                    _e(680, "sad", 0.18, -0.14, 0, "Glance weakly up-right at low battery icon"),
                    _e(1260, "sleepy", 0.0, 0.18, 2, "Tired sigh hold", variant=1),
                    _e(1620, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
                ],
                prop=[
                    {
                        "at_ms": 140, "end_ms": 1560, "layer": "L2", "ref": "p071",
                        "action": "battery_low_tilt_pulse_upper_right",
                        "anchor_xy_px": [348, 120], "opacity": 1.0,
                        "easing": "cubic_ease_in_out",
                        "note": "Matte battery cell with pulsing low coral bar in clear upper-right margin (0% eye overlap)",
                    },
                ],
                motion=[
                    _m(240, "tired_droop", 0.0, -0.14, "Gentle low-energy droop"),
                    _m(720, "peek_batt", 0.12, 0.06, "Weak glance toward battery notice"),
                    _m(1320, "low_sigh", -0.04, -0.16, "Slow tired droop"),
                    _m(1640, "settle_neutral", 0.0, 0.0, "Return neutral"),
                ],
                foley=[],
                character_sfx=[
                    {"at_ms": 200, "event_id": "batt_notice", "clip": "fx_nemo_notice", "bus": "character_sfx", "gain_db": -10, "loop": False},
                    {"at_ms": 900, "event_id": "batt_sigh", "clip": "fx_nemo_yawn", "bus": "character_sfx", "gain_db": -14, "loop": False},
                ],
                ambience=[],
                markers=[
                    _mk(120, "1_notice", "anticipation", "System notice chimes softly"),
                    _mk(360, "2_droop", "action", "Sleepy eyelids droop as battery enters"),
                    _mk(820, "3_low_pulse", "payoff", "Glance at pulsing coral bar"),
                    _mk(1600, "4_settle", "settle", "Soft blink settle"),
                ],
                voice_note="Voice/charging safety alert always preempts micro-reaction",
            ),
            "Low battery micro-reaction (real state only): tired droop + upper-right pulsing coral battery cell + fx_nemo_notice.",
        ),
    }


def write_p5e_timelines(graphics_root: Path) -> list[str]:
    specs = build_p5e_timelines_spec()
    scenes_dir = graphics_root / "scenes"
    written: list[str] = []
    for sid, (tl, summary) in sorted(specs.items()):
        sdir = scenes_dir / sid
        sdir.mkdir(parents=True, exist_ok=True)
        (sdir / "timeline.json").write_text(json.dumps(tl, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        lines = [
            f"# Storyboard — `{sid}` ({tl['title_vi']}, P5-E)",
            "",
            "- **Revision:** `P5-E Catalog Completion` (`review_required`)",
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

    anim_p = graphics_root / "animation_catalog.json"
    anim_doc = json.loads(anim_p.read_text(encoding="utf-8"))
    for a in anim_doc["animations"]:
        if a["id"] in specs:
            a["review_status"] = "review_required"
    anim_p.write_text(json.dumps(anim_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return written
