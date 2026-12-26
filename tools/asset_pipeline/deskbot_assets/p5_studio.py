"""P5 Performance Studio generator, Draft 2020-12 subset validator, inventory & preview sheets."""

from __future__ import annotations

import csv
import json
import math
import re
from pathlib import Path
from typing import Any

from PIL import Image, ImageDraw, ImageFont

# Disjoint 4-batch split covering all 100 props: 20 + 30 + 30 + 20 = 100
BATCH_P5_B: tuple[str, ...] = (
    "p001", "p002", "p011", "p012", "p014", "p015", "p021", "p035", "p042", "p044",
    "p045", "p061", "p062", "p063", "p068", "p080", "p081", "p082", "p083", "p089",
)
BATCH_P5_C: tuple[str, ...] = (
    "p003", "p004", "p005", "p006", "p007", "p008", "p009", "p010",
    "p013", "p016", "p017", "p018", "p019", "p020",
    "p022", "p023", "p024", "p025", "p026", "p027", "p028", "p029", "p030",
    "p031", "p032", "p033", "p034", "p036", "p037", "p038",
)
BATCH_P5_D: tuple[str, ...] = (
    "p039", "p040", "p041", "p043",
    "p046", "p047", "p048", "p049", "p050", "p051", "p052", "p053", "p054", "p055",
    "p056", "p057", "p058", "p059", "p060",
    "p064", "p065", "p066", "p067", "p069", "p070",
    "p091", "p092", "p093", "p094", "p095",
)
BATCH_P5_E: tuple[str, ...] = (
    "p071", "p072", "p073", "p074", "p075", "p076", "p077", "p078", "p079",
    "p084", "p085", "p086", "p087", "p088",
    "p090", "p096", "p097", "p098", "p099", "p100",
)

BATCH_MAP: dict[str, str] = {}
for _bname, _bids in (("P5-B", BATCH_P5_B), ("P5-C", BATCH_P5_C), ("P5-D", BATCH_P5_D), ("P5-E", BATCH_P5_E)):
    for _id in _bids:
        if _id in BATCH_MAP:
            raise RuntimeError(f"Duplicate batch assignment for {_id}")
        BATCH_MAP[_id] = _bname

assert len(BATCH_P5_B) == 20 and len(BATCH_P5_C) == 30 and len(BATCH_P5_D) == 30 and len(BATCH_P5_E) == 20
assert set(BATCH_MAP.keys()) == {f"p{i:03d}" for i in range(1, 101)}

# Pilot-backed approved props anchored to Rev.4
APPROVED_PILOT_PROPS: dict[str, dict[str, Any]] = {
    "p001": {
        "anchor": "stage_25d_rev4/coffee_rev4.json",
        "source_type": "blender",
        "source_path": "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py",
        "scale_class": "hero_160_208",
        "w": 174, "h": 162, "l3_w": 68, "l3_h": 120,
        "anchor_xy": [264, 301], "l3_anchor_xy": [234, 231],
        "anchor_norm": [0.57, 0.65],
        "eyes_min_pct": 85,
        "bytes_l2": 84564, "bytes_l3": 24480,
        "rig_refs": ["rig_stage_ortho_v1", "rig_hand_grip_r", "rig_cup_liquid", "rig_steam_ribbon"],
        "layer_split": "dual_l2_l3",
        "layers": ["body", "handle", "liquid", "hand", "steam"],
        "roles": ["foreground_hero", "foreground_fx"],
        "poses": ["idle", "look", "raise", "sip", "lower", "settle"],
        "palette": ["cream_matte", "mug_ceramic", "espresso", "steam_mist"],
        "material": "matte_ceramic",
        "silhouette": "Rounded cream-glazed matte ceramic mug with clear viewer-right handle and 2-3 translucent steam ribbons.",
        "action_arc": "Eyes lead down -> weighted hand lift -> gentle tilt sip -> cozy steam startle/smile -> lower settle.",
        "occlusion_rule": "Foreground low center; both eyes remain readable during sip and smile.",
        "sound": {"lift": "fx_ceramic_lift", "sip": "fx_sip", "steam": "fx_steam_puff", "set": "fx_ceramic_set"},
        "qa_notes": "Anchored to verified Rev.4 cof_l2 (174x162, 68f@20fps) and cof_l3 (68x120, 68f@20fps). Dual-layer admitted on DB-001.",
    },
    "p044": {
        "anchor": "stage_25d_rev4/art_studio_rev4.json",
        "source_type": "blender",
        "source_path": "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py",
        "scale_class": "hero_160_208",
        "w": 192, "h": 158, "l3_w": 100, "l3_h": 136,
        "anchor_xy": [206, 328], "l3_anchor_xy": [261, 220],
        "anchor_norm": [0.44, 0.70],
        "eyes_min_pct": 80,
        "bytes_l2": 91008, "bytes_l3": 40800,
        "rig_refs": ["rig_stage_ortho_v1", "rig_hand_grip_r", "rig_easel_canvas"],
        "layer_split": "dual_l2_l3",
        "layers": ["handle", "ferrule", "bristles", "hand", "easel_canvas"],
        "roles": ["foreground_tool", "foreground_hero"],
        "poses": ["idle", "dip", "stroke_1", "stroke_2", "pull_back", "reveal"],
        "palette": ["brush_handle", "robot_hand", "slate_teal_main", "canvas_sky"],
        "material": "matte_wood_and_bristle",
        "silhouette": "Tapered slate/cyan brush held firmly by shared 3-finger Nemo robot hand making true 3D canvas contact.",
        "action_arc": "Eyes glance down-left -> 2 crisp contact strokes -> pull away -> admire -> easel reveals painting.",
        "occlusion_rule": "Rev.4 Art Studio target: left eye occluded 10-25%, right eye >=95% visible (Rev.5 >=85%).",
        "sound": {"stroke": "fx_brush_stroke", "reveal": "fx_easel_turn"},
        "qa_notes": "Anchored to verified Rev.4 art_l2 (192x158, 92f@20fps) and art_l3 (100x136, 46f@20fps). Highest dual-layer PSRAM/SD load in pilot.",
    },
    "p045": {
        "anchor": "stage_25d_rev4/art_studio_rev4.json",
        "source_type": "blender",
        "source_path": "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py",
        "scale_class": "prop_96_128",
        "w": 112, "h": 96, "l3_w": None, "l3_h": None,
        "anchor_xy": [206, 328], "l3_anchor_xy": None,
        "anchor_norm": [0.44, 0.70],
        "eyes_min_pct": 85,
        "bytes_l2": 32256, "bytes_l3": 0,
        "rig_refs": ["rig_stage_ortho_v1", "rig_easel_canvas"],
        "layer_split": "single_l2",
        "layers": ["board", "pigment_dots"],
        "roles": ["foreground_prop"],
        "poses": ["idle", "hold", "dab", "settle"],
        "palette": ["cream_matte", "sun_gold", "coral_accent", "wave_teal"],
        "material": "matte_wood_and_paint",
        "silhouette": "Compact rounded palette board with 3-4 distinct chunky matte pigment blobs.",
        "action_arc": "Rests inside Art Studio scene; quick brush dab anticipation before stroke.",
        "occlusion_rule": "Co-staged with easel below left eye; never blocks right eye.",
        "sound": {"dab": "fx_palette_dab"},
        "qa_notes": "Paired inside approved Rev.4 Art Studio scene context; standalone card export scheduled in P5-B.",
    },
    "p089": {
        "anchor": "stage_25d_rev4/workout_rev4.json",
        "source_type": "blender",
        "source_path": "assets/graphics/v2/stage_25d_rev4/blender/nemo_stage_rev4_builder.py",
        "scale_class": "hero_160_208",
        "w": 208, "h": 160, "l3_w": None, "l3_h": None,
        "anchor_xy": [233, 335], "l3_anchor_xy": None,
        "anchor_norm": [0.50, 0.72],
        "eyes_min_pct": 90,
        "bytes_l2": 99840, "bytes_l3": 0,
        "rig_refs": ["rig_stage_ortho_v1", "rig_hand_grip_l", "rig_hand_grip_r"],
        "layer_split": "single_l2",
        "layers": ["bar", "plates_l", "plates_r", "hand_l", "hand_r"],
        "roles": ["foreground_hero"],
        "poses": ["idle", "grip", "dip", "lift_strain", "lower", "relax"],
        "palette": ["weight_dark", "brushed_metal", "robot_hand", "nemo_cyan"],
        "material": "matte_rubber_and_satin_metal",
        "silhouette": "Wide matte dark barbell with twin robot hands gripping symmetrically across low foreground.",
        "action_arc": "Focus eyes -> heavy dip -> straining lift with tiny hold tremor -> damped gravity lower -> proud smile.",
        "occlusion_rule": "Barbell stays below eye line at all heights; full both-eye acting.",
        "sound": {"grip": "fx_weight_grip", "effort": "fx_nemo_effort", "set": "fx_weight_thump"},
        "qa_notes": "Anchored to verified Rev.4 wrk_l2 (208x160, 76f@20fps, single-layer). Best pacing reference on DB-001.",
    },
}

# Concise curated specs (source_type, material, palette, scale_class, silhouette, sound_events, rig_refs, scene_refs)
_CATEGORY_DEFAULTS: dict[str, dict[str, Any]] = {
    "food_drink": {
        "source_type": "blender",
        "material": "matte_ceramic_or_food",
        "palette": ["cream_matte", "crema", "coral_accent"],
        "scale_class": "prop_96_128",
        "roles": ["foreground_prop"],
        "rig_refs": ["rig_stage_ortho_v1", "rig_tabletop_edge"],
        "sound": {"interact": "fx_soft_bite", "set": "fx_ceramic_set"},
    },
    "work_technology": {
        "source_type": "blender",
        "material": "matte_polymer_and_metal",
        "palette": ["slate_teal_main", "cream_matte", "nemo_cyan"],
        "scale_class": "prop_96_128",
        "roles": ["foreground_prop"],
        "rig_refs": ["rig_stage_ortho_v1", "rig_tabletop_edge"],
        "sound": {"interact": "fx_keys_01", "done": "fx_nemo_pip"},
    },
    "weather_space": {
        "source_type": "svg",
        "material": "stylized_2p5d_vector",
        "palette": ["canvas_sky", "sun_gold", "wave_teal"],
        "scale_class": "prop_96_128",
        "roles": ["ambient_accent"],
        "rig_refs": ["rig_stage_ortho_v1"],
        "sound": {"enter": "fx_whoosh_soft"},
    },
    "reminders_time": {
        "source_type": "blender",
        "material": "matte_enamel_and_metal",
        "palette": ["cream_matte", "slate_teal_main", "amber_accent"],
        "scale_class": "prop_96_128",
        "roles": ["status_marker", "foreground_prop"],
        "rig_refs": ["rig_stage_ortho_v1"],
        "sound": {"trigger": "fx_clock_tick", "done": "fx_nemo_success"},
    },
    "learning_creative": {
        "source_type": "blender",
        "material": "matte_paper_and_wood",
        "palette": ["cream_matte", "slate_teal_main", "amber_accent"],
        "scale_class": "prop_96_128",
        "roles": ["foreground_prop"],
        "rig_refs": ["rig_stage_ortho_v1"],
        "sound": {"interact": "fx_paper_rustle"},
    },
    "play_music": {
        "source_type": "blender",
        "material": "matte_toy_polymer",
        "palette": ["cream_matte", "slate_teal_main", "coral_accent"],
        "scale_class": "prop_96_128",
        "roles": ["foreground_prop"],
        "rig_refs": ["rig_stage_ortho_v1"],
        "sound": {"interact": "fx_gamepad_btn"},
    },
    "emotions_symbols": {
        "source_type": "svg",
        "material": "clean_vector_overlay",
        "palette": ["nemo_cyan", "sun_gold", "coral_accent"],
        "scale_class": "badge_64_80",
        "roles": ["eye_overlay"],
        "rig_refs": [],
        "sound": {"pop": "fx_nemo_pip"},
    },
    "system_status": {
        "source_type": "svg",
        "material": "clean_vector_marker",
        "palette": ["nemo_cyan", "slate_teal_main", "cream_matte"],
        "scale_class": "badge_64_80",
        "roles": ["status_marker"],
        "rig_refs": [],
        "sound": {"notice": "fx_nemo_notice"},
    },
    "home_care": {
        "source_type": "blender",
        "material": "matte_fabric_and_ceramic",
        "palette": ["cream_matte", "slate_teal_mid", "canvas_sky"],
        "scale_class": "prop_96_128",
        "roles": ["foreground_prop"],
        "rig_refs": ["rig_stage_ortho_v1"],
        "sound": {"interact": "fx_fabric_swish"},
    },
    "nature_pets": {
        "source_type": "blender",
        "material": "soft_matte_character",
        "palette": ["cream_matte", "crema", "wave_teal"],
        "scale_class": "prop_96_128",
        "roles": ["companion_character"],
        "rig_refs": ["rig_stage_ortho_v1"],
        "sound": {"react": "fx_bounce_soft"},
    },
}

_PROP_OVERRIDES: dict[str, dict[str, Any]] = {
    "p002": {"silhouette": "Clear stylized glass tumbler with visible horizontal water meniscus that tilts cleanly while drinking.", "sound": {"lift": "fx_ceramic_lift", "slosh": "fx_water_slosh", "gulp": "fx_gulp", "set": "fx_ceramic_set"}, "rig_refs": ["rig_stage_ortho_v1", "rig_hand_grip_r", "rig_cup_liquid"], "palette": ["canvas_sky", "wave_teal", "robot_hand"]},
    "p003": {"sound": {"sip": "fx_straw_sip", "shake": "fx_ice_clink"}, "silhouette": "Rounded sealed boba cup with thick straw and oversized legible tapioca pearls."},
    "p004": {"sound": {"slurp": "fx_noodle_slurp", "set": "fx_ceramic_set"}, "rig_refs": ["rig_stage_ortho_v1", "rig_steam_ribbon", "rig_chopsticks"], "silhouette": "Deep matte ceramic ramen bowl with noodle mound, steam ribbons, and helper chopsticks rig."},
    "p005": {"sound": {"bite": "fx_crisp_bite"}, "silhouette": "Chunky triangular pizza slice with thick crust and minimal matte cheese stretch."},
    "p006": {"sound": {"bite": "fx_soft_bite"}, "silhouette": "Layered cream cake slice with clean matte berry topping."},
    "p007": {"sound": {"set": "fx_ceramic_set", "bite": "fx_soft_bite"}, "silhouette": "Plump matte ring donut with glossy-restrained icing."},
    "p008": {"sound": {"bite": "fx_crisp_bite"}, "silhouette": "Single-scoop waffle cone with subtle tilting melt."},
    "p009": {"sound": {"bite": "fx_crisp_bite"}, "silhouette": "Rounded apple with stem and leaf that reveals clean bite cutout."},
    "p010": {"sound": {"squeeze": "fx_box_squeeze", "sip": "fx_straw_sip"}, "silhouette": "Compact juice carton with bent straw and gentle squeeze squash."},
    "p011": {"scale_class": "hero_160_208", "w": 184, "h": 144, "rig_refs": ["rig_stage_ortho_v1", "rig_laptop_hinge", "rig_tabletop_edge"], "palette": ["slate_teal_main", "cream_matte", "nemo_cyan"], "silhouette": "Sleek matte slate/cream laptop shell with visible keyboard plane and hinged screen.", "sound": {"open": "fx_laptop_open", "close": "fx_laptop_close", "click": "fx_keys_01"}},
    "p012": {"sound": {"type": "fx_keys_01", "enter": "fx_key_enter"}, "silhouette": "Chunky minimal keycap rows designed to read at 96-128px without tiny letters."},
    "p013": {"sound": {"click": "fx_mouse_click"}, "silhouette": "Smooth pebble mouse with readable wheel notch and glide arc."},
    "p014": {"source_type": "svg", "silhouette": "Minimal floating code pane with bold color-block lines attached to coding scene.", "sound": {"type": "fx_keys_01", "confirm": "fx_nemo_success"}},
    "p015": {"scale_class": "badge_64_80", "source_type": "blender", "palette": ["coral_accent", "weight_dark", "amber_accent"], "silhouette": "Playful geometric little bug with twitching legs and clear silhouette against dark AMOLED.", "sound": {"skitter": "fx_bug_skitter", "flee": "fx_bug_flee", "startle": "fx_nemo_surprise"}},
    "p016": {"source_type": "svg", "silhouette": "Compact dark-slate terminal window with bold cursor bar.", "sound": {"type": "fx_keys_01", "confirm": "fx_nemo_pip"}},
    "p017": {"sound": {"turn": "fx_gear_ratchet"}, "silhouette": "Chunky 6-8 tooth matte gear with beveled hub."},
    "p018": {"sound": {"tap": "fx_metal_tick"}, "silhouette": "Open-end satin metal wrench with distinct grip neck."},
    "p019": {"sound": {"plug": "fx_connector_click"}, "silhouette": "Chunky USB-C plug head and short cable arc showing clean insertion orientation."},
    "p020": {"scale_class": "hero_160_208", "w": 168, "h": 132, "sound": {"open": "fx_latch_open", "clink": "fx_metal_tick"}, "silhouette": "Rounded compact toolbox with hinged lid and top handle."},
    "p021": {"scale_class": "badge_64_80", "palette": ["sun_gold", "amber_accent"], "silhouette": "Warm rounded sun disk with chunky separated rays and restrained glow.", "sound": {"mode": "intentional_silence", "events": {"shine": "silence"}, "notes": "Silent warm visual cue unless explicitly paired with morning chime."}},
    "p022": {"sound": {"drift": "fx_whoosh_soft"}, "silhouette": "Soft layered matte cloud cluster that drifts horizontally."},
    "p023": {"rig_refs": ["rig_stage_ortho_v1", "rig_water_drops"], "sound": {"drop": "fx_rain_patter", "bed": "amb_rain_soft"}, "silhouette": "Slate rain cloud emitting bold readable teardrop accents."},
    "p024": {"sound": {"zap": "fx_thunder_tiny"}, "silhouette": "Clean bold geometric bolt with brief restrained flash."},
    "p025": {"sound": {"tinkle": "fx_nemo_sparkle"}, "silhouette": "6-point chunky snowflake silhouette legible at 64px."},
    "p026": {"sound": {"whoosh": "fx_whoosh_soft", "bed": "amb_breeze_soft"}, "silhouette": "Tapered flowing wind ribbons curving around eye zone."},
    "p027": {"sound": {"mode": "intentional_silence", "events": {"idle": "silence"}, "notes": "Quiet nighttime crescent moon."}},
    "p028": {"sound": {"orbit": "fx_nemo_orbit"}, "silhouette": "Rounded ringed planet rotating slowly around tilted axis."},
    "p029": {"sound": {"lift": "fx_whoosh_soft"}, "silhouette": "Chunky stylized toy rocket with gentle puff lift."},
    "p030": {"sound": {"appear": "fx_nemo_sparkle"}, "silhouette": "Limited-palette rainbow arch framed inside safe circle."},
    "p031": {"sound": {"ring": "fx_alarm_ring"}, "silhouette": "Twin-bell matte alarm clock with readable vibrating hammers."},
    "p032": {"sound": {"ring": "fx_bell_ring"}, "silhouette": "Simple matte desk bell with swinging clapper."},
    "p033": {"rig_refs": ["rig_stage_ortho_v1", "rig_book_hinge"], "sound": {"flip": "fx_page_flip"}, "silhouette": "Thick tear-off desk calendar block without unreadable tiny text."},
    "p034": {"sound": {"sand": "fx_sand_trickle"}, "silhouette": "Two-bulb stylized hourglass with clear flowing amber sand."},
    "p035": {"source_type": "svg", "scale_class": "badge_64_80", "palette": ["nemo_cyan", "sun_gold"], "silhouette": "Chunky rounded checkmark badge that pops and settles cleanly.", "sound": {"pop": "fx_nemo_success"}},
    "p036": {"sound": {"check": "fx_pencil_scratch"}, "silhouette": "Clipboard with chunky clip and 3 abstract checklist bars."},
    "p037": {"sound": {"tick": "fx_clock_tick", "finish": "fx_nemo_success"}, "silhouette": "Compact circular focus timer with bold progress wedge."},
    "p038": {"sound": {"tick": "fx_clock_tick"}, "silhouette": "Analog clock with chunky hour/minute hands and zero tiny numerals."},
    "p039": {"rig_refs": ["rig_stage_ortho_v1", "rig_fabric_fold"], "sound": {"flutter": "fx_fabric_swish"}, "silhouette": "Small waving matte cloth flag on simple pole."},
    "p040": {"sound": {"open": "fx_ribbon_pull"}, "silhouette": "Matte gift box with separable bow lid revealing payoff."},
    "p041": {"rig_refs": ["rig_stage_ortho_v1", "rig_book_hinge"], "sound": {"flip": "fx_page_flip", "rustle": "fx_paper_rustle"}, "silhouette": "Thick open book with curling page turn and clear spine pivot."},
    "p042": {"sound": {"sketch": "fx_pencil_scratch"}, "silhouette": "Chunky stylized pencil with clear tip-to-paper contact."},
    "p043": {"rig_refs": ["rig_stage_ortho_v1", "rig_book_hinge"], "sound": {"rustle": "fx_paper_rustle"}, "silhouette": "Rounded matte notebook with elastic strap."},
    "p046": {"sound": {"inspect": "fx_nemo_curious", "slide": "fx_whoosh_soft"}, "silhouette": "Slate-rimmed magnifying glass tracking smoothly over target."},
    "p047": {"sound": {"on": "fx_switch_click", "idea": "fx_nemo_idea"}, "silhouette": "Rounded lightbulb and metal base with restrained warm filament glow."},
    "p048": {"sound": {"spin": "fx_nemo_orbit"}, "silhouette": "Simplified matte globe tilted on compact desk stand."},
    "p049": {"source_type": "svg", "scale_class": "badge_64_80", "sound": {"pop": "fx_bubble_pop"}, "silhouette": "Clean rounded speech bubble with 3 bold typing dots."},
    "p050": {"sound": {"sway": "fx_fabric_swish"}, "silhouette": "Compact square graduation cap with swaying amber tassel."},
    "p051": {"sound": {"press": "fx_gamepad_btn"}, "silhouette": "Chunky cream/slate handheld controller with readable buttons."},
    "p052": {"sound": {"roll": "fx_dice_roll"}, "silhouette": "Beveled rounded die with unmistakable pip faces matching real result."},
    "p053": {"sound": {"flip": "fx_card_flick"}, "silhouette": "Original unbranded geometric playing card with crisp flip arc."},
    "p054": {"sound": {"snap": "fx_puzzle_snap"}, "silhouette": "Single bold interlocking puzzle piece with clear tab direction."},
    "p055": {"sound": {"tap": "fx_wood_tap"}, "silhouette": "Recognizable rounded wooden chess knight silhouette."},
    "p056": {"sound": {"click": "fx_connector_click"}, "silhouette": "Cushioned matte over-ear headphones with simple arc."},
    "p057": {"sound": {"spin": "fx_vinyl_spin"}, "silhouette": "Minimal matte vinyl disc with subtle highlight groove rotation."},
    "p058": {"sound": {"tap": "fx_nemo_pip"}, "silhouette": "Rounded desk/stage microphone with clean grille silhouette."},
    "p059": {"sound": {"shutter": "fx_camera_shutter"}, "silhouette": "Compact retro-stylized camera with clear lens ring."},
    "p060": {"sound": {"win": "fx_nemo_success"}, "silhouette": "Matte amber trophy cup with readable twin handles."},
    "p061": {"palette": ["coral_accent", "cream_matte"], "sound": {"pulse": "fx_nemo_heartbeat"}, "silhouette": "Plump rounded coral heart with gentle elastic double-beat."},
    "p062": {"palette": ["sun_gold", "cream_matte"], "sound": {"twinkle": "fx_nemo_sparkle"}, "silhouette": "Rounded 5-point star with clean bevel and twinkle pop."},
    "p063": {"palette": ["nemo_cyan", "sun_gold"], "sound": {"twinkle": "fx_nemo_sparkle"}, "silhouette": "Cluster of 3 crisp 4-point sparkles that never obscure eyes."},
    "p064": {"palette": ["coral_accent", "cream_matte"], "sound": {"mode": "intentional_silence", "events": {"show": "silence"}, "notes": "Soft cheek blush overlay; intentionally silent by default."}},
    "p065": {"rig_refs": ["rig_water_drops"], "palette": ["canvas_sky", "wave_teal"], "sound": {"drop": "fx_water_plop"}, "silhouette": "Single large stylized tear droplet falling along clean gravity arc."},
    "p066": {"rig_refs": ["rig_water_drops"], "palette": ["canvas_sky", "nemo_cyan"], "sound": {"appear": "fx_nemo_nervous"}, "silhouette": "Tiny rounded sweat drop beside outer eye corner."},
    "p067": {"palette": ["sun_gold", "cream_matte"], "sound": {"ask": "fx_nemo_curious"}, "silhouette": "Bold rounded question mark that sways above outer eye."},
    "p068": {"palette": ["amber_accent", "coral_accent"], "sound": {"pop": "fx_nemo_surprise"}, "silhouette": "Crisp rounded exclamation mark that pops straight up and settles."},
    "p069": {"source_type": "svg", "scale_class": "prop_96_128", "palette": ["slate_teal_deep", "canvas_sky"], "sound": {"slide": "fx_whoosh_soft"}, "silhouette": "Clean frames matched to Nemo eye spacing without blocking pupil acting."},
    "p070": {"sound": {"rustle": "fx_paper_rustle"}, "silhouette": "Compact striped matte paper party hat with soft pom-pom."},
    "p071": {"sound": {"notice": "fx_nemo_notice"}, "silhouette": "Stylized battery cell whose fill bar reflects real state."},
    "p072": {"sound": {"connect": "fx_nemo_pip"}, "silhouette": "Bold Wi-Fi arc bars guaranteed legible at 64px."},
    "p073": {"sound": {"plug": "fx_connector_click"}, "silhouette": "Chunky charging plug aligned cleanly with contact target."},
    "p074": {"sound": {"state": "fx_nemo_pip"}, "silhouette": "Crisp Bluetooth glyph marker without morphing distortion."},
    "p075": {"sound": {"insert": "fx_connector_click"}, "silhouette": "Stylized microSD card with clear side notch."},
    "p076": {"sound": {"toggle": "fx_nemo_notice"}, "silhouette": "Compact mic icon with bold unmistakable mute slash."},
    "p077": {"sound": {"toggle": "fx_nemo_pip"}, "silhouette": "Rounded speaker cone with clear volume wave arcs."},
    "p078": {"sound": {"sync": "fx_nemo_notice"}, "silhouette": "Simple cloud + directional sync arc used only during real sync."},
    "p079": {"sound": {"notice": "fx_nemo_notice"}, "silhouette": "Compact thermometer bulb with bold legible fill level."},
    "p080": {"source_type": "svg", "scale_class": "badge_64_80", "palette": ["canvas_sky", "nemo_cyan"], "sound": {"mode": "intentional_silence", "events": {"drift": "silence"}, "notes": "Soft drifting Zzz overlay; optional breath handled by scene e09_sleepy."}},
    "p081": {"scale_class": "hero_160_208", "w": 188, "h": 124, "rig_refs": ["rig_stage_ortho_v1", "rig_fabric_fold"], "sound": {"settle": "fx_pillow_thump", "blanket": "fx_fabric_swish"}, "silhouette": "Compact 2.5D bed base with headboard and folded matte blanket."},
    "p082": {"rig_refs": ["rig_stage_ortho_v1", "rig_fabric_fold"], "sound": {"squash": "fx_pillow_thump"}, "silhouette": "Plump matte cream pillow that squashes softly under resting tilt."},
    "p083": {"rig_refs": ["rig_stage_ortho_v1", "rig_fabric_fold"], "sound": {"pull": "fx_fabric_swish"}, "silhouette": "Slate matte blanket fold that slides smoothly upward during bedtime."},
    "p084": {"sound": {"brush": "fx_toothbrush"}, "silhouette": "Rounded toothbrush with chunky bristle block."},
    "p085": {"sound": {"pop": "fx_bubble_pop"}, "silhouette": "Cluster of 2-3 translucent soap bubbles with clean pop."},
    "p086": {"rig_refs": ["rig_stage_ortho_v1", "rig_fabric_fold"], "sound": {"rustle": "fx_fabric_swish"}, "silhouette": "Neatly folded matte cotton towel stack."},
    "p087": {"sound": {"click": "fx_switch_click"}, "silhouette": "Articulated mini desk lamp with warm matte shade cone."},
    "p088": {"sound": {"whirr": "fx_fan_whirr"}, "silhouette": "Compact desk fan with legible guard rings and spinning blades."},
    "p090": {"sound": {"open": "fx_latch_open"}, "silhouette": "Neutral rounded first-aid box with simple latch."},
    "p091": {"rig_refs": ["rig_stage_ortho_v1", "rig_water_drops"], "sound": {"water": "fx_water_plop", "leaf": "fx_leaf_rustle"}, "silhouette": "Terracotta-amber pot with broad soft leaves that perk up after watering."},
    "p092": {"palette": ["cream_matte", "crema", "coral_accent"], "sound": {"meow": "fx_cat_meow", "paw": "fx_bounce_soft"}, "silhouette": "Original Nemo geometric cat silhouette with expressive ears, blink, and tail wag."},
    "p093": {"palette": ["crema", "cream_matte", "espresso"], "sound": {"woof": "fx_dog_woof", "paw": "fx_bounce_soft"}, "silhouette": "Original Nemo friendly puppy silhouette with floppy ears and wagging tail."},
    "p094": {"sound": {"flutter": "fx_wing_flutter"}, "silhouette": "Delicate matte butterfly with separated flapping wings."},
    "p095": {"rig_refs": ["rig_stage_ortho_v1", "rig_water_drops"], "sound": {"plop": "fx_water_plop"}, "silhouette": "Compact rounded fish with wagging tail and tiny water bubble."},
    "p096": {"sound": {"chirp": "fx_bird_chirp"}, "silhouette": "Small rounded bird with distinct wing flap and tail tilt."},
    "p097": {"sound": {"bloom": "fx_bounce_soft"}, "silhouette": "Bold large-petal stylized flower with gentle bloom unfold."},
    "p098": {"sound": {"rustle": "fx_leaf_rustle"}, "silhouette": "Single matte leaf gliding down on soft S-curve."},
    "p099": {"sound": {"bounce": "fx_bounce_soft"}, "silhouette": "Chubby rounded mushroom with playful squash-pop bounce."},
    "p100": {"sound": {"bob": "fx_water_plop", "fold": "fx_paper_rustle"}, "silhouette": "Crisp origami paper boat bobbing gently on stylized ripple."},
}


def _scale_dims(scale_class: str, override: dict[str, Any]) -> tuple[int, int]:
    if "w" in override and "h" in override:
        return int(override["w"]), int(override["h"])
    if scale_class == "badge_64_80":
        return 72, 72
    if scale_class == "hero_160_208":
        return 176, 144
    return 112, 112


def _build_prop_card(item: dict[str, Any], anim_doc: dict[str, Any]) -> dict[str, Any]:
    iid = item["id"]
    batch = BATCH_MAP[iid]
    cat_def = _CATEGORY_DEFAULTS.get(item["category"], _CATEGORY_DEFAULTS["home_care"])
    scene_refs = sorted(
        a["id"] for a in anim_doc["animations"] if iid in a.get("icon_refs", [])
    )

    if iid in APPROVED_PILOT_PROPS:
        p = APPROVED_PILOT_PROPS[iid]
        l2_bytes = int(p["bytes_l2"])
        l3_bytes = int(p["bytes_l3"])
        ring2_kib = round((l2_bytes + l3_bytes) * 2 / 1024.0, 1)
        return {
            "schema_version": 1,
            "id": iid,
            "slug": item["slug"],
            "title_vi": item["title_vi"],
            "category": item["category"],
            "priority": item["priority"],
            "batch": batch,
            "style": "stylized_2p5d_stage_v1",
            "version": "1.0-p5a",
            "review_state": "approved",
            "source": {
                "type": p["source_type"],
                "path": p["source_path"],
                "provenance": "original_nemo",
                "license": "original_nemo",
                "pilot_anchor": p["anchor"],
            },
            "material": p["material"],
            "palette": p["palette"],
            "camera": "stage_ortho_v1",
            "brief": {
                "silhouette": p["silhouette"],
                "action_arc": p["action_arc"],
                "key_light": "Rev.4 key #FFF7EB 265 / fill #C8EEFC 122 / rim #35DCFF 135",
                "occlusion_rule": p["occlusion_rule"],
            },
            "dimensions": {
                "scale_class": p["scale_class"],
                "native_w_px": p["w"],
                "native_h_px": p["h"],
                "even_aligned": True,
                "l3_w_px": p["l3_w"],
                "l3_h_px": p["l3_h"],
            },
            "placement_466": {
                "anchor_xy_px": p["anchor_xy"],
                "anchor_norm": p["anchor_norm"],
                "safe_circle_r_px": 200,
                "eyes_visible_min_pct": p["eyes_min_pct"],
                "l3_anchor_xy_px": p["l3_anchor_xy"],
            },
            "layers": p["layers"],
            "roles": p["roles"],
            "rig_refs": p["rig_refs"],
            "poses": p["poses"],
            "motion_spec": {
                "default_motion": item["default_motion"],
                "master_fps": 30,
                "device_fps": 12,
                "fade_in_ms": 300,
                "fade_out_ms": 350,
                "easing": "cubic_ease_in_out",
                "layer_split": p["layer_split"],
            },
            "budget": {
                "bytes_per_frame_l2": l2_bytes,
                "bytes_per_frame_l3": l3_bytes,
                "psram_ring2_kib": ring2_kib,
                "psram_reserve_kib": 160,
                "codec_target": "ngp1_lz4" if p["l3_w"] else "nga1_lz4",
            },
            "sound_profile": {
                "mode": "foley_actions",
                "events": p["sound"],
                "notes": "Mapped to assets/graphics/v2/foley/catalog.json (planned audio masters for P5-B).",
            },
            "scene_refs": scene_refs,
            "legacy_aliases": item.get("legacy_aliases", []),
            "fallback": "static_prop",
            "qa_notes": p["qa_notes"],
            "reviewer_feedback": "Rev.4 pilot visual direction approved; audio/card metadata queued for P5-A gate.",
        }

    ov = _PROP_OVERRIDES.get(iid, {})
    scale_class = ov.get("scale_class", cat_def["scale_class"])
    w, h = _scale_dims(scale_class, ov)
    src_type = ov.get("source_type", cat_def["source_type"])
    palette = ov.get("palette", cat_def["palette"])
    rig_refs = ov.get("rig_refs", cat_def["rig_refs"])
    l2_bytes = w * h * 3
    ring2_kib = round(l2_bytes * 2 / 1024.0, 1)

    if "sound" in ov and isinstance(ov["sound"], dict) and "mode" in ov["sound"]:
        sound_profile = ov["sound"]
    else:
        sound_events = ov.get("sound", cat_def["sound"])
        sound_profile = {
            "mode": "foley_actions",
            "events": sound_events,
            "notes": "No audio fired while static; cues trigger only on explicit action onset.",
        }

    src_ext = "svg" if src_type == "svg" else "blend"
    cam = "vector_2d_ortho_v1" if src_type == "svg" else "stage_ortho_v1"
    anchor_xy = [233, 316] if scale_class != "badge_64_80" else [312, 168]
    anchor_norm = [round(anchor_xy[0] / 466.0, 2), round(anchor_xy[1] / 466.0, 2)]

    return {
        "schema_version": 1,
        "id": iid,
        "slug": item["slug"],
        "title_vi": item["title_vi"],
        "category": item["category"],
        "priority": item["priority"],
        "batch": batch,
        "style": "stylized_2p5d_stage_v1",
        "version": "1.0-p5a",
        "review_state": "planned",
        "source": {
            "type": src_type,
            "path": f"planned:assets/graphics/v2/props/{iid}/source.{src_ext}",
            "provenance": "original_nemo",
            "license": "original_nemo",
            "pilot_anchor": None,
        },
        "material": ov.get("material", cat_def["material"]),
        "palette": palette,
        "camera": cam,
        "brief": {
            "silhouette": ov.get(
                "silhouette",
                f"Simple matte stylized 2.5D {item['slug'].replace('_', ' ')} readable at 64-128px without text.",
            ),
            "action_arc": f"Eyes lead toward {item['slug'].replace('_', ' ')} -> {item['default_motion']} action beat -> damped settle/exit.",
            "key_light": "Rev.4 key #FFF7EB 265 / fill #C8EEFC 122 / rim #35DCFF 135" if src_type != "svg" else "Flat directional top-left key tint matched to Rev.4.",
            "occlusion_rule": "Respect r=200 safe circle; never cover both Nemo eyes simultaneously.",
        },
        "dimensions": {
            "scale_class": scale_class,
            "native_w_px": w,
            "native_h_px": h,
            "even_aligned": True,
            "l3_w_px": None,
            "l3_h_px": None,
        },
        "placement_466": {
            "anchor_xy_px": anchor_xy,
            "anchor_norm": anchor_norm,
            "safe_circle_r_px": 200,
            "eyes_visible_min_pct": 90,
            "l3_anchor_xy_px": None,
        },
        "layers": ["body", "accent"],
        "roles": ov.get("roles", cat_def["roles"]),
        "rig_refs": rig_refs,
        "poses": ["idle", "enter", "action", "exit"],
        "motion_spec": {
            "default_motion": item["default_motion"],
            "master_fps": 30,
            "device_fps": 12,
            "fade_in_ms": 280,
            "fade_out_ms": 320,
            "easing": "cubic_ease_in_out",
            "layer_split": "overlay_l3" if scale_class == "badge_64_80" else "single_l2",
        },
        "budget": {
            "bytes_per_frame_l2": l2_bytes,
            "bytes_per_frame_l3": 0,
            "psram_ring2_kib": ring2_kib,
            "psram_reserve_kib": 160,
            "codec_target": "static_rgb565a8" if scale_class == "badge_64_80" else "nga1_lz4",
        },
        "sound_profile": sound_profile,
        "scene_refs": scene_refs,
        "legacy_aliases": item.get("legacy_aliases", []),
        "fallback": "static_prop",
        "qa_notes": f"P5-A planned design card assigned to batch {batch}; no batch render executed yet.",
        "reviewer_feedback": None,
    }


def generate_prop_cards(graphics_root: Path) -> int:
    cat = json.loads((graphics_root / "catalog.json").read_text(encoding="utf-8"))
    anim_doc = json.loads((graphics_root / "animation_catalog.json").read_text(encoding="utf-8"))
    props_dir = graphics_root / "props"
    props_dir.mkdir(parents=True, exist_ok=True)
    for item in cat["icons"]:
        card = _build_prop_card(item, anim_doc)
        card_dir = props_dir / item["id"]
        card_dir.mkdir(parents=True, exist_ok=True)
        (card_dir / "card.json").write_text(json.dumps(card, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return len(cat["icons"])


# ---------------------------------------------------------------------------
# Lightweight zero-dependency Draft 2020-12 JSON Schema subset validator
# ---------------------------------------------------------------------------
def _type_matches(value: Any, expected: str) -> bool:
    if expected == "null":
        return value is None
    if expected == "boolean":
        return isinstance(value, bool)
    if expected == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if expected == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    if expected == "string":
        return isinstance(value, str)
    if expected == "array":
        return isinstance(value, list)
    if expected == "object":
        return isinstance(value, dict)
    return True


def validate_against_schema(value: Any, schema: dict[str, Any], path: str = "$") -> list[str]:
    errs: list[str] = []
    if "const" in schema and value != schema["const"]:
        errs.append(f"{path}: expected const {schema['const']!r}, got {value!r}")
        return errs
    if "enum" in schema and value not in schema["enum"]:
        errs.append(f"{path}: value {value!r} not in enum {schema['enum']!r}")
        return errs
    if "type" in schema:
        allowed = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
        if not any(_type_matches(value, t) for t in allowed):
            errs.append(f"{path}: expected type {allowed}, got {type(value).__name__}")
            return errs
    if isinstance(value, str):
        if "minLength" in schema and len(value) < schema["minLength"]:
            errs.append(f"{path}: string shorter than {schema['minLength']}")
        if "pattern" in schema and not re.match(schema["pattern"], value):
            errs.append(f"{path}: {value!r} does not match pattern {schema['pattern']!r}")
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        if "minimum" in schema and value < schema["minimum"]:
            errs.append(f"{path}: {value} < minimum {schema['minimum']}")
        if "maximum" in schema and value > schema["maximum"]:
            errs.append(f"{path}: {value} > maximum {schema['maximum']}")
    if isinstance(value, list):
        if "minItems" in schema and len(value) < schema["minItems"]:
            errs.append(f"{path}: list length {len(value)} < minItems {schema['minItems']}")
        if "maxItems" in schema and len(value) > schema["maxItems"]:
            errs.append(f"{path}: list length {len(value)} > maxItems {schema['maxItems']}")
        if "items" in schema and isinstance(schema["items"], dict):
            for idx, elem in enumerate(value):
                errs.extend(validate_against_schema(elem, schema["items"], f"{path}[{idx}]"))
    if isinstance(value, dict):
        for req in schema.get("required", []):
            if req not in value:
                errs.append(f"{path}: missing required key '{req}'")
        props = schema.get("properties", {})
        add_props = schema.get("additionalProperties", True)
        for k, v in value.items():
            if k in props:
                errs.extend(validate_against_schema(v, props[k], f"{path}.{k}"))
            elif add_props is False:
                errs.append(f"{path}: unexpected additional property '{k}'")
            elif isinstance(add_props, dict):
                errs.extend(validate_against_schema(v, add_props, f"{path}.{k}"))
    return errs


def validate_p5_studio(graphics_root: Path) -> dict[str, Any]:
    """Validates Art Bible, rigs, 4 schemas, Foley catalog, 100 prop cards, 40 animations & 6 timelines."""
    errors: list[str] = []
    schemas_dir = graphics_root / "schemas"
    prop_schema = json.loads((schemas_dir / "prop_card.schema.json").read_text(encoding="utf-8"))
    tl_schema = json.loads((schemas_dir / "scene_timeline.schema.json").read_text(encoding="utf-8"))
    snd_schema = json.loads((schemas_dir / "sound_cue.schema.json").read_text(encoding="utf-8"))

    # 1. Art Bible & Rigs
    if not (graphics_root / "art_bible.md").is_file():
        errors.append("Missing art_bible.md")
    rig_doc = json.loads((graphics_root / "rigs" / "rig_registry.json").read_text(encoding="utf-8"))
    rig_ids: set[str] = set()
    for r in rig_doc.get("rigs", []):
        if r.get("counted_as_prop") is not False:
            errors.append(f"Rig '{r.get('id')}' must have counted_as_prop == false")
        rid = r.get("id", "")
        if rid in rig_ids:
            errors.append(f"Duplicate rig id '{rid}'")
        rig_ids.add(rid)

    # 2. Foley catalog
    foley_doc = json.loads((graphics_root / "foley" / "catalog.json").read_text(encoding="utf-8"))
    errors.extend(validate_against_schema(foley_doc, snd_schema, "foley/catalog.json"))
    foley_ids: set[str] = set()
    for c in foley_doc.get("clips", []):
        cid = c["id"]
        if cid in foley_ids:
            errors.append(f"Duplicate foley clip id '{cid}'")
        foley_ids.add(cid)

    # 3. Animation reconciliation (40 active + s16 reserved, s17_workout active)
    anim_doc = json.loads((graphics_root / "animation_catalog.json").read_text(encoding="utf-8"))
    anims = anim_doc.get("animations", [])
    active_ids = [a["id"] for a in anims]
    reserved = anim_doc.get("reserved_animations", [])
    reserved_ids = [r["id"] for r in reserved]
    if len(active_ids) != 40:
        errors.append(f"Expected 40 active animations, got {len(active_ids)}")
    if len(set(active_ids)) != len(active_ids):
        errors.append("Duplicate active animation IDs detected")
    overlap = set(active_ids) & set(reserved_ids)
    if overlap:
        errors.append(f"Active/reserved animation ID collision: {sorted(overlap)}")
    if "s17_workout" not in active_ids:
        errors.append("Missing reconciled active scene 's17_workout'")
    if "s16_focus_timer" not in reserved_ids:
        errors.append("Expected 's16_focus_timer' in reserved_animations")

    # 4. 100 Prop Design Cards
    prop_ids_seen: set[str] = set()
    batch_counts: dict[str, int] = {"P5-B": 0, "P5-C": 0, "P5-D": 0, "P5-E": 0}
    approved_props: list[str] = []
    review_required_props: list[str] = []
    planned_props: list[str] = []
    props_dir = graphics_root / "props"
    for idx in range(1, 101):
        expected_id = f"p{idx:03d}"
        card_path = props_dir / expected_id / "card.json"
        if not card_path.is_file():
            errors.append(f"Missing prop card: {card_path.relative_to(graphics_root)}")
            continue
        card = json.loads(card_path.read_text(encoding="utf-8"))
        errors.extend(validate_against_schema(card, prop_schema, f"props/{expected_id}/card.json"))
        cid = card.get("id")
        if cid in prop_ids_seen:
            errors.append(f"Duplicate prop card id '{cid}'")
        prop_ids_seen.add(cid)
        if cid != expected_id:
            errors.append(f"Card folder {expected_id} holds mismatched id {cid}")
        b = card.get("batch")
        if b in batch_counts:
            batch_counts[b] += 1
        rstate = card.get("review_state")
        if rstate == "approved":
            approved_props.append(cid)
        elif rstate == "review_required":
            review_required_props.append(cid)
        else:
            planned_props.append(cid)
        for rr in card.get("rig_refs", []):
            if rr not in rig_ids:
                errors.append(f"{cid}: unknown rig_ref '{rr}'")
        for ev_k, clip_id in card.get("sound_profile", {}).get("events", {}).items():
            if clip_id != "silence" and clip_id not in foley_ids:
                errors.append(f"{cid}: sound event '{ev_k}' references unknown clip '{clip_id}'")
        if card.get("dimensions", {}).get("native_w_px", 1) % 2 != 0 or card.get("dimensions", {}).get("native_h_px", 1) % 2 != 0:
            errors.append(f"{cid}: dimensions must be even")

    if batch_counts != {"P5-B": 20, "P5-C": 30, "P5-D": 30, "P5-E": 20}:
        errors.append(f"Unexpected batch split: {batch_counts}")

    # 5. Scene / Micro / Eye Timelines
    scenes_dir = graphics_root / "scenes"
    tl_files = sorted(scenes_dir.glob("*/timeline.json")) if scenes_dir.is_dir() else []
    validated_scenes: list[str] = []
    mini_scenes: list[str] = []
    micro_scenes: list[str] = []
    eye_scenes: list[str] = []
    for tl_path in tl_files:
        tl = json.loads(tl_path.read_text(encoding="utf-8"))
        rel = str(tl_path.relative_to(graphics_root))
        errors.extend(validate_against_schema(tl, tl_schema, rel))
        sid = tl.get("scene_id", "")
        validated_scenes.append(sid)
        if sid.startswith("s"):
            mini_scenes.append(sid)
        elif sid.startswith("m"):
            micro_scenes.append(sid)
        elif sid.startswith("e"):
            eye_scenes.append(sid)
        dur = tl.get("duration_ms", 0)
        for pr in tl.get("prop_refs", []):
            if pr not in prop_ids_seen:
                errors.append(f"{rel}: unknown prop_ref '{pr}'")
        for rr in tl.get("rig_refs", []):
            if rr not in rig_ids:
                errors.append(f"{rel}: unknown rig_ref '{rr}'")
        for track_name, cues in tl.get("tracks", {}).items():
            if not isinstance(cues, list):
                continue
            prev_t = -1
            seen_ev: set[str] = set()
            for idx, cue in enumerate(cues):
                at = cue.get("at_ms", -1)
                if at < prev_t:
                    errors.append(f"{rel}: track '{track_name}' non-monotonic at_ms {at} < {prev_t}")
                prev_t = at
                if at > dur:
                    errors.append(f"{rel}: track '{track_name}'[{idx}] at_ms {at} > duration_ms {dur}")
                if "stop_ms" in cue and cue["stop_ms"] > dur:
                    errors.append(f"{rel}: track '{track_name}'[{idx}] stop_ms {cue['stop_ms']} > duration_ms {dur}")
                if "stop_ms" in cue and cue["stop_ms"] < at:
                    errors.append(f"{rel}: track '{track_name}'[{idx}] stop_ms {cue['stop_ms']} < at_ms {at}")
                ev_id = cue.get("event_id")
                if ev_id:
                    if ev_id in seen_ev:
                        errors.append(f"{rel}: duplicate event_id '{ev_id}' in '{track_name}'")
                    seen_ev.add(ev_id)
                if track_name in ("foley", "character_sfx", "ambience"):
                    clip = cue.get("clip", "")
                    if clip != "silence" and clip not in foley_ids:
                        errors.append(f"{rel}: track '{track_name}' unknown audio clip '{clip}'")
        sb_path = tl_path.parent / "storyboard.md"
        if not sb_path.is_file():
            errors.append(f"{rel}: missing sibling storyboard.md")

    return {
        "ok": len(errors) == 0,
        "errors": errors,
        "counts": {
            "props_total": len(prop_ids_seen),
            "props_approved": len(approved_props),
            "props_review_required": len(review_required_props),
            "props_planned": len(planned_props),
            "rigs_not_counted": len(rig_ids),
            "animations_active": len(active_ids),
            "animations_reserved": len(reserved_ids),
            "foley_clips": len(foley_ids),
            "signature_timelines": len(mini_scenes),
            "timelines_total": len(validated_scenes),
            "timelines_mini_scene": len(mini_scenes),
            "timelines_micro": len(micro_scenes),
            "timelines_eye": len(eye_scenes),
        },
        "batch_counts": batch_counts,
        "approved_props": sorted(approved_props),
        "review_required_props": sorted(review_required_props),
        "signature_scenes": mini_scenes,
    }


def export_p5_inventory(graphics_root: Path, out_dir: Path, *, baseline_commit: str = "0302c31") -> dict[str, Any]:
    out_dir.mkdir(parents=True, exist_ok=True)
    manifests_dir = out_dir / "manifests"
    manifests_dir.mkdir(parents=True, exist_ok=True)

    check = validate_p5_studio(graphics_root)
    cat = json.loads((graphics_root / "catalog.json").read_text(encoding="utf-8"))
    anim_doc = json.loads((graphics_root / "animation_catalog.json").read_text(encoding="utf-8"))
    props: list[dict[str, Any]] = []
    for idx in range(1, 101):
        card = json.loads((graphics_root / "props" / f"p{idx:03d}" / "card.json").read_text(encoding="utf-8"))
        props.append({
            "id": card["id"],
            "slug": card["slug"],
            "title_vi": card["title_vi"],
            "category": card["category"],
            "priority": card["priority"],
            "batch": card["batch"],
            "review_state": card["review_state"],
            "source_type": card["source"]["type"],
            "scale_class": card["dimensions"]["scale_class"],
            "native_wh": [card["dimensions"]["native_w_px"], card["dimensions"]["native_h_px"]],
            "psram_ring2_kib": card["budget"]["psram_ring2_kib"],
            "sound_mode": card["sound_profile"]["mode"],
            "scene_refs": card["scene_refs"],
            "legacy_aliases": card["legacy_aliases"],
        })

    manifest = {
        "schema_version": 1,
        "milestone": "P5-A",
        "baseline_commit": baseline_commit,
        "art_direction": "stylized_2p5d_stage_v1",
        "counts": {
            "props_total": len(props),
            "props_p0": sum(1 for p in props if p["priority"] == "P0"),
            "props_p1": sum(1 for p in props if p["priority"] == "P1"),
            "props_approved": sum(1 for p in props if p["review_state"] == "approved"),
            "props_planned": sum(1 for p in props if p["review_state"] == "planned"),
            "rigs_not_counted": check["counts"]["rigs_not_counted"],
            "animations_active": len(anim_doc["animations"]),
            "animations_reserved": len(anim_doc.get("reserved_animations", [])),
            "foley_clips": check["counts"]["foley_clips"],
        },
        "batch_counts": check["batch_counts"],
        "pilot_anchors": [
            {
                "scene_id": "s06_sketch", "pilot_id": "art_studio",
                "prop_refs": ["p044", "p045"], "l2_wh": [192, 158], "l3_wh": [100, 136],
                "duration_ms": 4800,
                "source_manifest": "scenarios/dist/nemo_graphics_v2_rev12_hybrid/staging_pack_pair/manifest.json",
            },
            {
                "scene_id": "s01_morning_coffee", "pilot_id": "coffee",
                "prop_refs": ["p001"], "l2_wh": [174, 162], "l3_wh": [68, 120],
                "duration_ms": 4200,
                "source_manifest": "scenarios/dist/nemo_graphics_v2_rev12_hybrid/staging_pack_pair/manifest.json",
            },
            {
                "scene_id": "s17_workout", "pilot_id": "workout",
                "prop_refs": ["p089"], "l2_wh": [208, 160], "l3_wh": None,
                "duration_ms": 4400,
                "source_manifest": "scenarios/dist/nemo_graphics_v2_rev12_hybrid/staging_pack_pair/manifest.json",
            },
        ],
        "runtime_gates": {
            "v2_default": "OFF",
            "gate_12fps": "FAIL",
            "rev12_2_soak": "PARTIAL",
            "rev12_1_fallback_sha256": "cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d",
            "psram_reserve_kib": 160,
            "psram_dma_direct": False,
            "full_crc32": True,
        },
        "props": props,
        "animations": anim_doc["animations"],
    }

    manifest_schema = json.loads((graphics_root / "schemas" / "manifest.schema.json").read_text(encoding="utf-8"))
    schema_errs = validate_against_schema(manifest, manifest_schema, "p5a_inventory_manifest.json")
    if schema_errs:
        raise ValueError(f"Generated manifest failed schema check: {schema_errs}")

    (manifests_dir / "p5a_inventory_manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    with (manifests_dir / "p5a_props.csv").open("w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["id", "slug", "category", "priority", "batch", "review_state", "source_type", "scale_class", "native_w", "native_h", "psram_ring2_kib", "sound_mode", "scene_refs", "legacy_aliases"])
        for p in props:
            w.writerow([
                p["id"], p["slug"], p["category"], p["priority"], p["batch"], p["review_state"],
                p["source_type"], p["scale_class"], p["native_wh"][0], p["native_wh"][1],
                p["psram_ring2_kib"], p["sound_mode"], ";".join(p["scene_refs"]), ";".join(p["legacy_aliases"]),
            ])

    with (manifests_dir / "p5a_animations.csv").open("w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["id", "kind", "duration_ms", "target_fps", "review_status", "icon_refs", "legacy_aliases", "pilot_anchor"])
        for a in anim_doc["animations"]:
            w.writerow([
                a["id"], a["kind"], a["duration_ms"], a["target_fps"], a["review_status"],
                ";".join(a.get("icon_refs", [])), ";".join(a.get("legacy_aliases", [])), a.get("pilot_anchor", ""),
            ])

    return manifest


# ---------------------------------------------------------------------------
# Offline visual review sheets (uses Pillow — zero hardware/firmware changes)
# ---------------------------------------------------------------------------
def _load_font(size: int) -> ImageFont.ImageFont:
    for candidate in (
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
        "/System/Library/Fonts/Menlo.ttc",
    ):
        if Path(candidate).is_file():
            try:
                return ImageFont.truetype(candidate, size=size)
            except OSError:
                pass
    return ImageFont.load_default()


def _draw_nemo_eyes(draw: ImageDraw.ImageDraw, cx: int, cy: int, emotion: str, gx: float, gy: float, blink: int) -> None:
    eye_col = (53, 220, 255)
    off_x = int(gx * 22)
    off_y = int(gy * 18)
    for side in (-1, 1):
        ex = cx + side * 66 + off_x
        ey = cy - 38 + off_y
        if blink == 1:
            draw.rounded_rectangle([ex - 36, ey - 5, ex + 36, ey + 5], radius=5, fill=eye_col)
            continue
        ew, eh = 38, 44
        if emotion in ("happy", "smile", "proud"):
            draw.pieslice([ex - ew, ey - 28, ex + ew, ey + 46], start=190, end=350, fill=eye_col)
            draw.pieslice([ex - ew + 10, ey - 10, ex + ew - 10, ey + 48], start=190, end=350, fill=(0, 0, 0))
        elif emotion in ("sleepy", "drowsy"):
            draw.rounded_rectangle([ex - ew, ey + 4, ex + ew, ey + 24], radius=12, fill=eye_col)
        elif emotion in ("focused", "determined"):
            draw.rounded_rectangle([ex - ew, ey - 22, ex + ew, ey + 26], radius=16, fill=eye_col)
        elif emotion in ("surprise", "shock"):
            draw.rounded_rectangle([ex - ew - 4, ey - eh - 6, ex + ew + 4, ey + eh + 6], radius=24, fill=eye_col)
        else:
            draw.rounded_rectangle([ex - ew, ey - eh + 6, ex + ew, ey + eh - 6], radius=22, fill=eye_col)


def render_p5a_preview_sheets(graphics_root: Path, out_dir: Path) -> list[str]:
    previews_dir = out_dir / "previews"
    previews_dir.mkdir(parents=True, exist_ok=True)
    f_title = _load_font(22)
    f_sub = _load_font(14)
    f_sm = _load_font(12)
    outputs: list[str] = []

    # 1. Pilot anchors 466x466 spatial envelope sheet
    anchors = [
        ("s06_sketch (art_studio)", [206, 328, 192, 158], [261, 220, 100, 136], "4800 ms | L2 91KB + L3 41KB", "focused"),
        ("s01_morning_coffee (coffee)", [264, 301, 174, 162], [234, 231, 68, 120], "4200 ms | L2 85KB + L3 24KB", "happy"),
        ("s17_workout (workout)", [233, 335, 208, 160], None, "4400 ms | L2 100KB (single)", "focused"),
    ]
    cw, ch = 466 * 3 + 64, 586
    sheet1 = Image.new("RGB", (cw, ch), (12, 16, 22))
    d1 = ImageDraw.Draw(sheet1)
    d1.text((20, 16), "Nemo P5-A — Rev.4 Pilot Anchors on 466x466 Stage (r=200 QA Safe Circle)", fill=(242, 236, 224), font=f_title)
    for idx, (label, l2, l3, meta, emo) in enumerate(anchors):
        ox, oy = 16 + idx * (466 + 16), 54
        d1.ellipse([ox, oy, ox + 466, oy + 466], fill=(0, 0, 0), outline=(43, 96, 118), width=2)
        d1.ellipse([ox + 33, oy + 33, ox + 433, oy + 433], outline=(53, 220, 255), width=1)
        _draw_nemo_eyes(d1, ox + 233, oy + 233, emo, 0.0, 0.2, 0)
        ax, ay, lw, lh = l2
        d1.rectangle([ox + ax - lw // 2, oy + ay - lh // 2, ox + ax + lw // 2, oy + ay + lh // 2], outline=(244, 182, 61), width=3)
        d1.text((ox + ax - lw // 2 + 6, oy + ay - lh // 2 + 6), f"L2 {lw}x{lh}", fill=(244, 182, 61), font=f_sm)
        if l3:
            lx, ly, lw3, lh3 = l3
            d1.rectangle([ox + lx - lw3 // 2, oy + ly - lh3 // 2, ox + lx + lw3 // 2, oy + ly + lh3 // 2], outline=(234, 94, 118), width=2)
            d1.text((ox + lx - lw3 // 2 + 4, oy + ly - lh3 // 2 + 4), f"L3 {lw3}x{lh3}", fill=(234, 94, 118), font=f_sm)
        d1.text((ox + 16, oy + 474), label, fill=(223, 242, 250), font=f_sub)
        d1.text((ox + 16, oy + 494), meta, fill=(140, 175, 192), font=f_sm)
    p1 = previews_dir / "p5a_pilot_anchors_466.png"
    sheet1.save(p1, format="PNG")
    outputs.append(str(p1))

    # 2. 6 Signature Scenes Multi-Track Timeline Overview
    scenes_dir = graphics_root / "scenes"
    tl_paths = sorted(scenes_dir.glob("*/timeline.json"))
    sh2_h = 84 + len(tl_paths) * 142
    sh2_w = 1360
    sheet2 = Image.new("RGB", (sh2_w, sh2_h), (12, 16, 22))
    d2 = ImageDraw.Draw(sheet2)
    d2.text((24, 18), "Nemo P5-A — 6 Signature Scene Timelines (scene_monotonic_ms | voice_preempts_scene)", fill=(242, 236, 224), font=f_title)
    d2.text((24, 48), "Tracks: EYE (cyan) | PROP (gold) | MOTION (teal) | FOLEY (coral) | CHAR SFX (cream) | AMBIENCE (slate)", fill=(150, 185, 200), font=f_sub)
    track_cols = [
        ("eye", (53, 220, 255)),
        ("prop", (244, 182, 61)),
        ("motion", (43, 140, 168)),
        ("foley", (234, 94, 118)),
        ("character_sfx", (242, 236, 224)),
        ("ambience", (92, 115, 130)),
    ]
    bar_x0, bar_w = 300, 1020
    for r_idx, tlp in enumerate(tl_paths):
        tl = json.loads(tlp.read_text(encoding="utf-8"))
        y0 = 84 + r_idx * 142
        dur = max(1, tl["duration_ms"])
        d2.rounded_rectangle([18, y0, sh2_w - 18, y0 + 130], radius=10, fill=(20, 27, 36), outline=(43, 96, 118), width=1)
        d2.text((34, y0 + 12), tl["scene_id"], fill=(242, 236, 224), font=f_sub)
        d2.text((34, y0 + 34), f"{dur} ms | {tl['status']}", fill=(53, 220, 255), font=f_sm)
        d2.text((34, y0 + 54), f"props: {','.join(tl['prop_refs'])}", fill=(244, 182, 61), font=f_sm)
        d2.text((34, y0 + 74), f"rigs: {len(tl['rig_refs'])}", fill=(150, 185, 200), font=f_sm)
        d2.text((34, y0 + 94), f"gaps: {len(tl['runtime_mapping']['gaps'])}", fill=(234, 94, 118), font=f_sm)
        for ti, (tname, col) in enumerate(track_cols):
            ty = y0 + 16 + ti * 18
            d2.line([bar_x0, ty + 6, bar_x0 + bar_w, ty + 6], fill=(38, 52, 68), width=2)
            for cue in tl["tracks"].get(tname, []):
                x_s = bar_x0 + int(bar_w * cue["at_ms"] / dur)
                x_e = bar_x0 + int(bar_w * cue.get("stop_ms", cue.get("end_ms", cue["at_ms"] + 160)) / dur)
                x_e = max(x_s + 8, min(bar_x0 + bar_w, x_e))
                d2.rounded_rectangle([x_s, ty + 1, x_e, ty + 12], radius=3, fill=col)
    p2 = previews_dir / "p5a_signature_6scenes_storyboard.png"
    sheet2.save(p2, format="PNG")
    outputs.append(str(p2))

    # 3. 100-Prop Batch Roadmap Grid
    batch_colors = {
        "P5-B": (53, 220, 255),
        "P5-C": (244, 182, 61),
        "P5-D": (234, 94, 118),
        "P5-E": (92, 115, 130),
    }
    cols, rows = 10, 10
    cell_w, cell_h = 122, 62
    sw, sh = 40 + cols * cell_w, 120 + rows * cell_h
    sheet3 = Image.new("RGB", (sw, sh), (12, 16, 22))
    d3 = ImageDraw.Draw(sheet3)
    d3.text((20, 16), "Nemo P5-A — 100-Prop Batch Roadmap (P5-B:20 | P5-C:30 | P5-D:30 | P5-E:20)", fill=(242, 236, 224), font=f_title)
    lx = 20
    for bname, col in batch_colors.items():
        d3.rectangle([lx, 52, lx + 18, 68], fill=col)
        cnt = sum(1 for v in BATCH_MAP.values() if v == bname)
        d3.text((lx + 24, 52), f"{bname} ({cnt})", fill=(223, 242, 250), font=f_sub)
        lx += 135
    d3.text((lx + 30, 52), "GREEN BORDER = Rev.4 approved anchor (p001, p044, p045, p089)", fill=(95, 220, 160), font=f_sub)
    for idx in range(1, 101):
        pid = f"p{idx:03d}"
        card = json.loads((graphics_root / "props" / pid / "card.json").read_text(encoding="utf-8"))
        r, c = divmod(idx - 1, cols)
        x0 = 20 + c * cell_w
        y0 = 90 + r * cell_h
        col = batch_colors[card["batch"]]
        is_app = card["review_state"] == "approved"
        border = (95, 220, 160) if is_app else col
        d3.rounded_rectangle([x0 + 3, y0 + 3, x0 + cell_w - 3, y0 + cell_h - 3], radius=6, fill=(22, 30, 40), outline=border, width=3 if is_app else 1)
        d3.text((x0 + 10, y0 + 9), f"{pid}  {card['batch']}", fill=col, font=f_sm)
        slug_short = card["slug"][:15]
        d3.text((x0 + 10, y0 + 27), slug_short, fill=(242, 236, 224), font=f_sm)
        d3.text((x0 + 10, y0 + 43), f"{card['source']['type']} {card['dimensions']['native_w_px']}px", fill=(135, 165, 180), font=f_sm)
    p3 = previews_dir / "p5a_batch_roadmap_100props.png"
    sheet3.save(p3, format="PNG")
    outputs.append(str(p3))

    return outputs
