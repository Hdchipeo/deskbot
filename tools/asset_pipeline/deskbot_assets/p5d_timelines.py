"""Author and maintain the 14 P5-D Playful Nemo timelines & storyboards.

Includes:
  - 8 Mini-Scenes: s04_debug_bug, s05_read_book, s10_game_dice, s11_puzzle,
                   s12_birthday, s13_plant_care, s14_butterfly_visit, s15_cat_friend
  - 6 Micro-Reactions: m02_pet_happy, m04_confused, m06_sad_tear,
                       m07_nervous, m08_idea, m12_search

All 14 entries are marked `review_required` (never self-approved) with strict
`interrupt_policy: "voice_preempts_scene"`, monotonic timestamps, >=4 beat markers,
and zero badge-over-eye placement.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from .p5c_timelines import _e, _m, _mk, _tl


def build_p5d_timelines_spec() -> dict[str, tuple[dict[str, Any], str]]:
    specs: dict[str, tuple[dict[str, Any], str]] = {}

    # ------------------------------------------------------------------
    # 8 P5-D Playful Nemo Mini-Scenes
    # ------------------------------------------------------------------
    specs["s04_debug_bug"] = (
        _tl(
            "s04_debug_bug", "Săn bug bằng kính lúp", 4500,
            prop_refs=["p015", "p046", "p035"],
            rig_refs=["rig_stage_ortho_v1"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion and offline NGP1 staging"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle start"),
                _e(320, "curious", -0.22, 0.24, 0, "Spot cheeky bug movement"),
                _e(1050, "focused", 0.16, 0.30, 0, "Sweep magnifier right"),
                _e(2150, "surprise", -0.14, 0.28, 0, "Bug dashes left under lens!"),
                _e(3080, "happy", 0.08, 0.22, 0, "Caught it! Satisfied grin", variant=1),
                _e(4050, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {
                    "at_ms": 280, "end_ms": 4050, "layer": "L2", "ref": "p046",
                    "action": "magnifier_sweep_catch_bug",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "3D magnifier sweeps left-right over dodging p015 bug in low foreground",
                },
                {
                    "at_ms": 2980, "end_ms": 3980, "layer": "L3", "ref": "p035",
                    "action": "matte_check_pop_lower_right",
                    "anchor_xy_px": [346, 296], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Matte checkmark (no circle) pops lower-right after bug is caught",
                },
            ],
            motion=[
                _m(340, "lean_search_l", -0.12, -0.12, "Lean following magnifier"),
                _m(1120, "pan_search_r", 0.14, -0.14, "Track right sweep"),
                _m(2220, "snap_left", -0.10, -0.16, "Double-take as bug darts"),
                _m(3120, "proud_nod", 0.0, -0.10, "Satisfied nod"),
                _m(4080, "settle_neutral", 0.0, 0.0, "Return neutral"),
            ],
            foley=[
                {"at_ms": 320, "event_id": "lens_in", "clip": "fx_whoosh_soft", "bus": "foley", "gain_db": -16, "loop": False},
                {"at_ms": 960, "event_id": "bug_dart_1", "clip": "fx_bug_skitter", "bus": "foley", "gain_db": -11, "loop": False},
                {"at_ms": 2080, "event_id": "bug_dart_2", "clip": "fx_bug_skitter", "bus": "foley", "gain_db": -10, "loop": False},
                {"at_ms": 2920, "event_id": "bug_caught", "clip": "fx_puzzle_snap", "bus": "foley", "gain_db": -9, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2180, "event_id": "found_surprise", "clip": "fx_nemo_surprise", "bus": "character_sfx", "gain_db": -11, "loop": False},
                {"at_ms": 3080, "event_id": "fix_success", "clip": "fx_nemo_success", "bus": "character_sfx", "gain_db": -9, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(320, "1_spot_bug", "anticipation", "Eyes lock low-left as lens rises"),
                _mk(1100, "2_sweep_chase", "action", "Magnifier tracks dodging bug"),
                _mk(2980, "3_caught_payoff", "payoff", "Bug trapped, matte p035 check pops"),
                _mk(4050, "4_settle", "settle", "Blink back to idle"),
            ],
        ),
        "Playful bug hunt: 3D magnifier sweeps over dodging coral bug, snaps when caught, matte check pops lower-right.",
    )

    specs["s05_read_book"] = (
        _tl(
            "s05_read_book", "Đọc sách cùng kính", 5000,
            prop_refs=["p041", "p069"],
            rig_refs=["rig_stage_ortho_v1", "rig_book_hinge"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(340, "curious", 0.0, 0.28, 0, "Look down at angled book"),
                _e(820, "focused", -0.22, 0.32, 0, "Scan line 1 left"),
                _e(1320, "focused", 0.22, 0.32, 0, "Scan line 1 right"),
                _e(1800, "focused", -0.18, 0.36, 0, "Scan line 2 left"),
                _e(2350, "curious", 0.16, 0.30, 0, "Watch curved page turn"),
                _e(2920, "surprise", 0.04, 0.28, 0, "Fun plot twist on new page!"),
                _e(3520, "happy", 0.0, 0.24, 0, "Laughing smile reading", variant=1),
                _e(4480, "neutral", 0.0, 0.0, 1, "Close book settle blink"),
            ],
            prop=[
                {
                    "at_ms": 260, "end_ms": 4620, "layer": "L2", "ref": "p041",
                    "action": "open_book_page_turn_toward_nemo",
                    "anchor_xy_px": [233, 348], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "3D open book tilted clearly toward Nemo (rot_x=24 deg) with coral bookmark & 170-deg page turn",
                },
                {
                    "at_ms": 580, "end_ms": 4380, "layer": "L3", "ref": "p069",
                    "action": "glasses_static_roi_frame_eyes",
                    "anchor_xy_px": [233, 240], "opacity": 0.96,
                    "easing": "ease_out",
                    "note": "1-frame static compact ROI reading spectacles (keeps s05_read_book ring2 <= 250 KiB under Rev.12.2 budget)",
                },
            ],
            motion=[
                _m(420, "tilt_read", 0.0, -0.14, "Lower head to read"),
                _m(1880, "page_pan", 0.08, -0.12, "Subtle shift across pages"),
                _m(2780, "twist_perk", 0.0, 0.08, "Perk up at twist"),
                _m(3480, "chuckle_nod", 0.04, -0.06, "Happy nod"),
                _m(4500, "settle_neutral", 0.0, 0.0, "Return neutral"),
            ],
            foley=[
                {"at_ms": 340, "event_id": "book_open", "clip": "fx_paper_rustle", "bus": "foley", "gain_db": -12, "loop": False},
                {"at_ms": 2350, "event_id": "page_flip", "clip": "fx_paper_rustle", "bus": "foley", "gain_db": -10, "loop": False},
                {"at_ms": 4280, "event_id": "book_close", "clip": "fx_paper_rustle", "bus": "foley", "gain_db": -13, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2820, "event_id": "plot_surprise", "clip": "fx_nemo_curious", "bus": "character_sfx", "gain_db": -12, "loop": False},
                {"at_ms": 3520, "event_id": "story_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -11, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(400, "1_open_book", "anticipation", "Book opens & thin glasses settle"),
                _mk(1850, "2_reading_scan", "action", "Left-to-right eye scan + page turn"),
                _mk(2800, "3_twist_payoff", "payoff", "Surprised delight at new page"),
                _mk(4480, "4_settle", "settle", "Close book & blink idle"),
            ],
        ),
        "Cozy reading: 3D open book facing Nemo turns a real page while thin slate glasses frame his eyes cleanly.",
    )

    specs["s10_game_dice"] = (
        _tl(
            "s10_game_dice", "Tung xúc xắc", 3500,
            prop_refs=["p052"],
            rig_refs=["rig_stage_ortho_v1", "rig_tabletop_edge"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: bind to real RNG roll result in game runtime"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(240, "curious", 0.0, 0.24, 0, "Eager glance down before roll"),
                _e(760, "surprise", -0.10, 0.16, 0, "Track airborne tumble!"),
                _e(1420, "focused", 0.04, 0.34, 0, "Squint waiting for settle"),
                _e(2080, "happy", 0.0, 0.24, 0, "Big celebratory grin!", variant=1),
                _e(3050, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {
                    "at_ms": 220, "end_ms": 3180, "layer": "L2", "ref": "p052",
                    "action": "dice_tumble_bounce_settle",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "3D rounded die tumbles, bounces twice, and lands squarely on 5-pip face",
                },
            ],
            motion=[
                _m(260, "lean_toss", 0.0, 0.10, "Prep toss"),
                _m(780, "track_bounce", -0.10, -0.12, "Eyes track bounce"),
                _m(2120, "win_bounce", 0.0, 0.12, "Cheerful bounce"),
                _m(3060, "settle_neutral", 0.0, 0.0, "Neutral"),
            ],
            foley=[
                {"at_ms": 580, "event_id": "dice_clacks", "clip": "fx_dice_roll", "bus": "foley", "gain_db": -9, "loop": False},
                {"at_ms": 1460, "event_id": "dice_land", "clip": "fx_wood_tap", "bus": "foley", "gain_db": -12, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2120, "event_id": "roll_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -10, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(240, "1_anticipation", "anticipation", "Eyes focus on ready die"),
                _mk(800, "2_roll_bounce", "action", "3D die tumbles & bounces with clacks"),
                _mk(2080, "3_result_payoff", "payoff", "Lands cleanly; Nemo cheers"),
                _mk(3050, "4_settle", "settle", "Settle neutral blink"),
            ],
        ),
        "Playful tabletop die roll: tumbling bounce synchronized with multi-tap dice Foley.",
    )

    specs["s11_puzzle"] = (
        _tl(
            "s11_puzzle", "Ghép mảnh puzzle", 4500,
            prop_refs=["p054", "p035"],
            rig_refs=["rig_stage_ortho_v1"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(300, "curious", 0.0, 0.28, 0, "Inspect mismatched pieces"),
                _e(1200, "focused", -0.06, 0.32, 0, "Try wrong angle, tilt head"),
                _e(2150, "curious", 0.08, 0.28, 0, "Aha! Rotate piece right!"),
                _e(2980, "happy", 0.0, 0.22, 0, "Crisp snap fit! Beaming smile", variant=2),
                _e(4050, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {
                    "at_ms": 260, "end_ms": 4080, "layer": "L2", "ref": "p054",
                    "action": "puzzle_rotate_wrong_then_snap",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Two-tone interlocking puzzle pieces: try misaligned -> rotate -> crisp snap fit",
                },
                {
                    "at_ms": 2980, "end_ms": 3980, "layer": "L3", "ref": "p035",
                    "action": "matte_check_pop_lower_right",
                    "anchor_xy_px": [346, 296], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Matte checkmark pops cleanly on snap",
                },
            ],
            motion=[
                _m(340, "tilt_think", -0.14, -0.08, "Head tilts examining piece"),
                _m(1320, "shake_wrong", 0.10, -0.12, "Try opposite angle"),
                _m(2200, "aha_tilt", 0.0, 0.06, "Rotate aha!"),
                _m(3000, "proud_nod", 0.0, -0.10, "Satisfied snap nod"),
                _m(4080, "settle_neutral", 0.0, 0.0, "Neutral"),
            ],
            foley=[
                {"at_ms": 1160, "event_id": "try_bump", "clip": "fx_wood_tap", "bus": "foley", "gain_db": -14, "loop": False},
                {"at_ms": 2900, "event_id": "snap_fit", "clip": "fx_puzzle_snap", "bus": "foley", "gain_db": -8, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2180, "event_id": "aha_idea", "clip": "fx_nemo_idea", "bus": "character_sfx", "gain_db": -11, "loop": False},
                {"at_ms": 3080, "event_id": "fit_success", "clip": "fx_nemo_success", "bus": "character_sfx", "gain_db": -10, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(300, "1_inspect", "anticipation", "Examine floating puzzle piece"),
                _mk(1250, "2_wrong_try", "action", "Misaligned try + gentle bump"),
                _mk(2960, "3_snap_payoff", "payoff", "Rotate & crisp snap + matte check"),
                _mk(4050, "4_settle", "settle", "Blink back to idle"),
            ],
        ),
        "Clever puzzle beat: try wrong orientation, aha tilt, rotate & crisp interlocking snap with check pop.",
    )

    specs["s12_birthday"] = (
        _tl(
            "s12_birthday", "Sinh nhật bất ngờ", 5000,
            prop_refs=["p040", "p006", "p070", "p062"],
            rig_refs=["rig_stage_ortho_v1"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(360, "curious", 0.0, 0.28, 0, "Spot mysterious matte gift box"),
                _e(1550, "surprise", 0.0, 0.14, 0, "Ribbon pulls & lid pops open!"),
                _e(2380, "happy", 0.0, 0.20, 0, "Cake slice revealed! Huge smile", variant=2),
                _e(3650, "wink", 0.08, -0.06, 0, "Playful birthday wink"),
                _e(4520, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {
                    "at_ms": 260, "end_ms": 4620, "layer": "L2", "ref": "p040",
                    "action": "gift_lid_pop_reveal_cake",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Matte gift box opens lid revealing cream cake slice inside",
                },
                {
                    "at_ms": 2250, "end_ms": 4250, "layer": "L3", "ref": "p062",
                    "action": "star_twinkle_upper_right",
                    "anchor_xy_px": [346, 122], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Celebration star in clear upper-right zone (0% eye overlap)",
                },
            ],
            motion=[
                _m(380, "peek_box", 0.0, -0.10, "Look curiously at gift"),
                _m(1580, "pop_recoil", 0.0, 0.16, "Joyful jump as lid pops"),
                _m(2450, "party_sway", 0.10, 0.08, "Happy sway"),
                _m(3680, "wink_tilt", -0.08, 0.06, "Cheeky wink tilt"),
                _m(4540, "settle_neutral", 0.0, 0.0, "Neutral"),
            ],
            foley=[
                {"at_ms": 1150, "event_id": "ribbon_open", "clip": "fx_ribbon_pull", "bus": "foley", "gain_db": -10, "loop": False},
                {"at_ms": 1580, "event_id": "lid_bounce", "clip": "fx_bounce_soft", "bus": "foley", "gain_db": -11, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 1620, "event_id": "box_surprise", "clip": "fx_nemo_surprise", "bus": "character_sfx", "gain_db": -12, "loop": False},
                {"at_ms": 2380, "event_id": "cake_sparkle", "clip": "fx_nemo_sparkle", "bus": "character_sfx", "gain_db": -13, "loop": False},
                {"at_ms": 2620, "event_id": "bday_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -9, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(360, "1_gift_arrives", "anticipation", "Curious gaze at gift box"),
                _mk(1580, "2_lid_pop", "action", "Ribbon pulls & lid pops open"),
                _mk(2380, "3_cake_payoff", "payoff", "Cake revealed + star twinkle"),
                _mk(4520, "4_settle", "settle", "Soft blink settle"),
            ],
        ),
        "Original birthday surprise: gift lid pops revealing cake slice with twinkling star & original chime (no copyrighted song).",
    )

    specs["s13_plant_care"] = (
        _tl(
            "s13_plant_care", "Tưới cây vui vẻ", 4200,
            prop_refs=["p091", "p002", "p063"],
            rig_refs=["rig_stage_ortho_v1", "rig_water_drops"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(280, "sad", 0.0, 0.28, 0, "Oh no, droopy little sprout"),
                _e(1250, "focused", 0.08, 0.24, 0, "Pour gentle water drops"),
                _e(2380, "happy", 0.0, 0.16, 0, "Leaves perk up fresh & bright!", variant=1),
                _e(3720, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {
                    "at_ms": 240, "end_ms": 3880, "layer": "L2", "ref": "p091",
                    "action": "potted_plant_droop_water_perk",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Small matte watering can tilts to pour a 5-droplet arched stream into soil; wilted plant revives & sways",
                },
                {
                    "at_ms": 2360, "end_ms": 3620, "layer": "L3", "ref": "p063",
                    "action": "sparkle_upper_right_fresh",
                    "anchor_xy_px": [344, 134], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Tiny fresh sparkle clear of eyes",
                },
            ],
            motion=[
                _m(300, "sad_tilt", -0.10, -0.12, "Sympathetic droop tilt"),
                _m(1320, "pour_lean", 0.08, -0.10, "Gentle care lean"),
                _m(2420, "perk_nod", 0.0, 0.10, "Joyful nod as plant perks up"),
                _m(3740, "settle_neutral", 0.0, 0.0, "Neutral"),
            ],
            foley=[
                {"at_ms": 1180, "event_id": "drop_1", "clip": "fx_water_plop", "bus": "foley", "gain_db": -11, "loop": False},
                {"at_ms": 1560, "event_id": "drop_2", "clip": "fx_water_plop", "bus": "foley", "gain_db": -13, "loop": False},
                {"at_ms": 2260, "event_id": "leaf_perk", "clip": "fx_leaf_rustle", "bus": "foley", "gain_db": -11, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2440, "event_id": "fresh_sparkle", "clip": "fx_nemo_sparkle", "bus": "character_sfx", "gain_db": -14, "loop": False},
                {"at_ms": 2650, "event_id": "plant_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -11, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(280, "1_droopy", "anticipation", "Notice droopy little plant"),
                _mk(1250, "2_water_drops", "action", "Falling water drops hydrate soil"),
                _mk(2380, "3_perk_payoff", "payoff", "Leaves spring up + sparkle"),
                _mk(3720, "4_settle", "settle", "Blink idle"),
            ],
        ),
        "Gentle plant care: droopy sprout receives water plops, springs upright & sways with fresh sparkle.",
    )

    specs["s14_butterfly_visit"] = (
        _tl(
            "s14_butterfly_visit", "Bướm ghé thăm", 4000,
            prop_refs=["p094", "p063"],
            rig_refs=["rig_stage_ortho_v1"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(340, "curious", 0.30, -0.26, 0, "Spot fluttering visitor up-right"),
                _e(1180, "curious", -0.22, -0.18, 0, "Follow glide arc left"),
                _e(2050, "happy", 0.0, -0.14, 0, "Gentle pause hover — fascinated smile", variant=1),
                _e(3050, "curious", 0.28, -0.28, 1, "Watch butterfly flutter away"),
                _e(3620, "neutral", 0.0, 0.0, 0, "Idle"),
            ],
            prop=[
                {
                    "at_ms": 280, "end_ms": 3560, "layer": "L2", "ref": "p094",
                    "action": "butterfly_hinged_flap_arc_upper",
                    "anchor_xy_px": [233, 114], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Original 3D butterfly with hinged flapping wings hovering strictly in upper clear zone",
                },
                {
                    "at_ms": 1950, "end_ms": 3020, "layer": "L3", "ref": "p063",
                    "action": "sparkle_upper_left",
                    "anchor_xy_px": [132, 134], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Soft sparkle accent in clear upper-left margin",
                },
            ],
            motion=[
                _m(380, "track_r", 0.16, 0.14, "Eyes lead head up-right"),
                _m(1220, "track_l", -0.14, 0.10, "Follow butterfly arc"),
                _m(2080, "gentle_smile", 0.0, 0.08, "Hold delighted gaze"),
                _m(3580, "settle_neutral", 0.0, 0.0, "Neutral"),
            ],
            foley=[
                {"at_ms": 320, "event_id": "wing_in", "clip": "fx_wing_flutter", "bus": "foley", "gain_db": -12, "loop": False},
                {"at_ms": 1820, "event_id": "wing_hover", "clip": "fx_wing_flutter", "bus": "foley", "gain_db": -15, "loop": False},
                {"at_ms": 2920, "event_id": "wing_out", "clip": "fx_wing_flutter", "bus": "foley", "gain_db": -14, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2120, "event_id": "butter_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -13, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(340, "1_enter_right", "anticipation", "Eyes snap up-right to fluttering wing"),
                _mk(1180, "2_arc_glide", "action", "Smooth upper-margin glide"),
                _mk(2050, "3_pause_payoff", "payoff", "Hover pause + happy sparkle"),
                _mk(3560, "4_exit", "settle", "Flutters away cleanly"),
            ],
        ),
        "Delicate butterfly visit: hinged 3D flapping wings arc across clear upper margin while Nemo tracks in delight.",
    )

    specs["s15_cat_friend"] = (
        _tl(
            "s15_cat_friend", "Mèo bạn thân", 4400,
            prop_refs=["p092", "p061"],
            rig_refs=["rig_stage_ortho_v1"],
            prop_runtime="planned_p5d",
            audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["New P5-D scene: requires V2SceneId expansion"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(340, "curious", 0.0, 0.28, 0, "Peek down at little cat friend"),
                _e(1380, "curious", -0.10, 0.30, 1, "Mutual slow-blink & watch head-nuzzle left"),
                _e(1980, "happy", 0.10, 0.26, 0, "Mirror cat nuzzle right with warm grin!", variant=1),
                _e(2550, "happy", 0.0, 0.20, 0, "Heart pops — totally charmed!", variant=1),
                _e(3850, "neutral", 0.0, 0.0, 1, "Warm blink settle"),
            ],
            prop=[
                {
                    "at_ms": 260, "end_ms": 4050, "layer": "L2", "ref": "p092",
                    "action": "cat_head_nuzzle_wag_tail_ear_twitch",
                    "anchor_xy_px": [233, 344], "opacity": 1.0,
                    "easing": "cubic_ease_in_out",
                    "note": "Original matte stylized Nemo cat peeks low foreground, nuzzles head +/-18 deg, wags tail & twitches ear",
                },
                {
                    "at_ms": 2250, "end_ms": 3620, "layer": "L3", "ref": "p061",
                    "action": "heart_pop_upper_right",
                    "anchor_xy_px": [344, 134], "opacity": 1.0,
                    "easing": "ease_out",
                    "note": "Solid matte coral heart pops in clear upper-right zone (0% eye overlap)",
                },
            ],
            motion=[
                _m(380, "cat_tilt", -0.10, -0.10, "Affectionate tilt"),
                _m(1400, "nuzzle_l", -0.12, -0.06, "Mirror cat head-nuzzle left"),
                _m(1980, "nuzzle_r", 0.12, 0.04, "Mirror cat head-nuzzle right"),
                _m(2580, "charmed_sway", 0.06, 0.08, "Warm happy sway"),
                _m(3860, "settle_neutral", 0.0, 0.0, "Neutral"),
            ],
            foley=[
                {"at_ms": 720, "event_id": "cat_hi", "clip": "fx_cat_meow", "bus": "foley", "gain_db": -10, "loop": False},
                {"at_ms": 2650, "event_id": "cat_purr", "clip": "fx_cat_meow", "bus": "foley", "gain_db": -13, "loop": False},
            ],
            character_sfx=[
                {"at_ms": 2300, "event_id": "heart_beat", "clip": "fx_nemo_heartbeat", "bus": "character_sfx", "gain_db": -12, "loop": False},
                {"at_ms": 2520, "event_id": "nemo_love", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -11, "loop": False},
            ],
            ambience=[],
            markers=[
                _mk(340, "1_cat_peek", "anticipation", "Little cat peeks up curiously"),
                _mk(1380, "2_tail_wag", "action", "Tail wags, ear twitches, mutual blink"),
                _mk(2280, "3_heart_payoff", "payoff", "Coral heart pops upper-right"),
                _mk(3850, "4_settle", "settle", "Soft blink settle"),
            ],
        ),
        "Sweet cat friend: original Nemo cat wags tail & twitches ear with soft synth meow and heart pop.",
    )

    # ------------------------------------------------------------------
    # 6 P5-D Micro-Reactions (zero badge-over-eye)
    # ------------------------------------------------------------------
    specs["m02_pet_happy"] = (
        _tl(
            "m02_pet_happy", "Được vuốt ve", 1300,
            prop_refs=["p064", "p061"], rig_refs=[],
            prop_runtime="planned_p5d", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(160, "happy", 0.0, -0.04, 0, "Melted happy smile", variant=2),
                _e(1020, "neutral", 0.0, 0.0, 1, "Settle blink"),
            ],
            prop=[
                {"at_ms": 140, "end_ms": 1120, "layer": "L2", "ref": "p064", "action": "soft_cheek_blush_low", "anchor_xy_px": [233, 336], "opacity": 0.90, "easing": "ease_out", "note": "Soft cheek blush strictly below eyes (0% pupil overlap)"},
                {"at_ms": 220, "end_ms": 1100, "layer": "L3", "ref": "p061", "action": "heart_pop_upper_right", "anchor_xy_px": [346, 130], "opacity": 1.0, "easing": "ease_out", "note": "Compact matte heart in clear upper-right corner"},
            ],
            motion=[_m(180, "pet_lean", 0.10, 0.06, "Cozy lean"), _m(980, "settle", 0.0, 0.0, "Neutral")],
            foley=[],
            character_sfx=[
                {"at_ms": 180, "event_id": "pet_happy", "clip": "fx_nemo_happy", "bus": "character_sfx", "gain_db": -10, "loop": False},
                {"at_ms": 420, "event_id": "pet_heart", "clip": "fx_nemo_heartbeat", "bus": "character_sfx", "gain_db": -13, "loop": False},
            ],
            ambience=[],
            markers=[_mk(80, "1_idle", "anticipation", "Start"), _mk(240, "2_blush_heart", "action", "Blush & heart pop"), _mk(700, "3_hold", "payoff", "Happy hold"), _mk(1060, "4_settle", "settle", "Settle")],
        ),
        "Petting affection micro-reaction with soft blush below eyes and coral heart upper-right.",
    )

    specs["m04_confused"] = (
        _tl(
            "m04_confused", "Bối rối", 1500,
            prop_refs=["p067"], rig_refs=[],
            prop_runtime="planned_p5d", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(180, "curious", 0.22, -0.20, 0, "Asymmetric puzzled glance"),
                _e(1160, "neutral", 0.0, 0.0, 1, "Blink settle"),
            ],
            prop=[{"at_ms": 140, "end_ms": 1240, "layer": "L2", "ref": "p067", "action": "question_sway_upper_right", "anchor_xy_px": [354, 128], "opacity": 1.0, "easing": "ease_out", "note": "Matte question mark upper-right clear zone"}],
            motion=[_m(200, "confused_tilt", 0.16, 0.04, "Head tilt"), _m(1140, "settle", 0.0, 0.0, "Neutral")],
            foley=[],
            character_sfx=[{"at_ms": 200, "event_id": "q_chirp", "clip": "fx_nemo_curious", "bus": "character_sfx", "gain_db": -10, "loop": False}],
            ambience=[],
            markers=[_mk(80, "1_idle", "anticipation", "Start"), _mk(260, "2_q_sway", "action", "Question mark pops"), _mk(780, "3_hold", "payoff", "Puzzled hold"), _mk(1220, "4_settle", "settle", "Settle")],
        ),
        "Confused micro-reaction with swaying p067 question mark in clear upper-right margin.",
    )

    specs["m06_sad_tear"] = (
        _tl(
            "m06_sad_tear", "Buồn nhỏ giọt", 1800,
            prop_refs=["p065"], rig_refs=[],
            prop_runtime="planned_p5d", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(220, "sad", 0.0, 0.18, 0, "Droopy sad gaze"),
                _e(1380, "neutral", 0.0, 0.0, 1, "Recover blink"),
            ],
            prop=[{"at_ms": 340, "end_ms": 1460, "layer": "L2", "ref": "p065", "action": "tear_fall_outer_left_cheek", "anchor_xy_px": [112, 314], "opacity": 0.96, "easing": "ease_in", "note": "Single tear falls cleanly down outer-left cheek clear of eyes"}],
            motion=[_m(260, "sad_droop", -0.06, -0.14, "Soft droop"), _m(1360, "recover", 0.0, 0.0, "Neutral")],
            foley=[{"at_ms": 880, "event_id": "tear_plop", "clip": "fx_water_plop", "bus": "foley", "gain_db": -14, "loop": False}],
            character_sfx=[],
            ambience=[],
            markers=[_mk(120, "1_idle", "anticipation", "Start"), _mk(420, "2_tear_drop", "action", "Tear drops down outer cheek"), _mk(1000, "3_plop", "payoff", "Soft plop"), _mk(1450, "4_settle", "settle", "Recover")],
        ),
        "Gentle sad micro-reaction with single gravity-falling cyan tear outside eye region.",
    )

    specs["m07_nervous"] = (
        _tl(
            "m07_nervous", "Lo lắng / bối rối", 1400,
            prop_refs=["p066"], rig_refs=[],
            prop_runtime="planned_p5d", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(180, "curious", -0.26, 0.08, 0, "Shifty glance left"),
                _e(640, "curious", 0.26, 0.08, 0, "Shifty glance right"),
                _e(1120, "neutral", 0.0, 0.0, 1, "Relieved blink"),
            ],
            prop=[{"at_ms": 180, "end_ms": 1160, "layer": "L2", "ref": "p066", "action": "sweat_drop_outer_right", "anchor_xy_px": [356, 134], "opacity": 1.0, "easing": "ease_out", "note": "Compact sweat drop clear upper-right margin"}],
            motion=[_m(220, "nervous_l", -0.08, -0.04, "Tiny dart left"), _m(660, "nervous_r", 0.08, -0.04, "Tiny dart right"), _m(1100, "settle", 0.0, 0.0, "Neutral")],
            foley=[],
            character_sfx=[{"at_ms": 220, "event_id": "nervous_pip", "clip": "fx_nemo_nervous", "bus": "character_sfx", "gain_db": -11, "loop": False}],
            ambience=[],
            markers=[_mk(100, "1_idle", "anticipation", "Start"), _mk(260, "2_sweat", "action", "Sweat drop slides upper-right"), _mk(760, "3_dart", "payoff", "Shifty left-right dart"), _mk(1160, "4_settle", "settle", "Settle")],
        ),
        "Nervous micro-reaction with shifty eyes and sweat drop cleanly outside eye region.",
    )

    specs["m08_idea"] = (
        _tl(
            "m08_idea", "Nảy ý tưởng", 1200,
            prop_refs=["p047", "p063"], rig_refs=[],
            prop_runtime="planned_p5d", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(180, "surprise", 0.0, -0.22, 0, "Aha! Look up brightly"),
                _e(560, "happy", 0.0, -0.08, 0, "Excited lightbulb smile", variant=1),
                _e(960, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[
                {"at_ms": 140, "end_ms": 1020, "layer": "L2", "ref": "p047", "action": "lightbulb_pop_upper_right", "anchor_xy_px": [348, 122], "opacity": 1.0, "easing": "ease_out", "note": "Warm matte lightbulb pops clear upper-right"},
                {"at_ms": 280, "end_ms": 960, "layer": "L3", "ref": "p063", "action": "sparkle_upper_left", "anchor_xy_px": [132, 134], "opacity": 1.0, "easing": "ease_out", "note": "Balanced sparkle upper-left"},
            ],
            motion=[_m(180, "aha_up", 0.0, 0.14, "Perk upward"), _m(920, "settle", 0.0, 0.0, "Neutral")],
            foley=[{"at_ms": 160, "event_id": "bulb_click", "clip": "fx_switch_click", "bus": "foley", "gain_db": -12, "loop": False}],
            character_sfx=[{"at_ms": 220, "event_id": "idea_ding", "clip": "fx_nemo_idea", "bus": "character_sfx", "gain_db": -9, "loop": False}],
            ambience=[],
            markers=[_mk(80, "1_idle", "anticipation", "Start"), _mk(240, "2_bulb_on", "action", "Lightbulb clicks on"), _mk(640, "3_smile", "payoff", "Sparkle + bright smile"), _mk(980, "4_settle", "settle", "Settle")],
        ),
        "Eureka lightbulb micro-reaction with switch click + bright fx_nemo_idea chime.",
    )

    specs["m12_search"] = (
        _tl(
            "m12_search", "Dò tìm", 1600,
            prop_refs=["p046"], rig_refs=[],
            prop_runtime="planned_p5d", audio_runtime="offline_multibus_plus_2ch_sd_target",
            gaps=["Micro-reaction staged offline"],
            eye=[
                _e(0, "neutral", 0.0, 0.0, 0, "Idle"),
                _e(180, "focused", -0.26, 0.24, 0, "Scan left"),
                _e(820, "focused", 0.26, 0.24, 0, "Scan right"),
                _e(1320, "neutral", 0.0, 0.0, 1, "Soft blink settle"),
            ],
            prop=[{"at_ms": 120, "end_ms": 1380, "layer": "L2", "ref": "p046", "action": "magnifier_scan_low", "anchor_xy_px": [233, 344], "opacity": 1.0, "easing": "cubic_ease_in_out", "note": "Magnifier scans smoothly left-to-right below eyes"}],
            motion=[_m(200, "scan_l", -0.14, -0.08, "Lean left"), _m(840, "scan_r", 0.14, -0.08, "Lean right"), _m(1320, "settle", 0.0, 0.0, "Neutral")],
            foley=[{"at_ms": 140, "event_id": "scan_swish", "clip": "fx_whoosh_soft", "bus": "foley", "gain_db": -16, "loop": False}],
            character_sfx=[{"at_ms": 840, "event_id": "search_pip", "clip": "fx_nemo_curious", "bus": "character_sfx", "gain_db": -14, "loop": False}],
            ambience=[],
            markers=[_mk(80, "1_idle", "anticipation", "Start"), _mk(320, "2_scan_l", "action", "Scan left"), _mk(920, "3_scan_r", "payoff", "Scan right"), _mk(1360, "4_settle", "settle", "Settle")],
        ),
        "Curious search micro-reaction with low-foreground sweeping magnifier.",
    )

    return specs


def write_p5d_timelines(graphics_root: Path) -> list[str]:
    specs = build_p5d_timelines_spec()
    scenes_dir = graphics_root / "scenes"
    written: list[str] = []
    for sid, (tl, summary) in sorted(specs.items()):
        sdir = scenes_dir / sid
        sdir.mkdir(parents=True, exist_ok=True)
        (sdir / "timeline.json").write_text(json.dumps(tl, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        lines = [
            f"# Storyboard — `{sid}` ({tl['title_vi']}, P5-D)",
            "",
            "- **Revision:** `P5-D Playful Nemo` (`review_required`)",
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

    # Mark ONLY the 14 P5-D animations review_required (keep 6 P5-B.1 approved, 19 P5-C review_required, m11_low_battery planned)
    anim_p = graphics_root / "animation_catalog.json"
    anim_doc = json.loads(anim_p.read_text(encoding="utf-8"))
    for a in anim_doc["animations"]:
        if a["id"] in specs:
            a["review_status"] = "review_required"
    anim_p.write_text(json.dumps(anim_doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return written
