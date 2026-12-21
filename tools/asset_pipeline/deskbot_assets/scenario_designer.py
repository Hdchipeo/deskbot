"""Curated 216-scenario (.dbs v3) multi-variant generator for Deskbot-2 microSD."""

from __future__ import annotations

import json
import os
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .manifest_builder import load_scenario_codec


@dataclass(frozen=True)
class FamilySpec:
    subdir: str
    family: str
    category: str
    context_mode: str
    tags: str
    idle_weight: int
    priority: int
    loop: bool
    emotions: tuple[str, str, str, str]
    mouths: tuple[str, str, str, str]
    icons: tuple[str, str, str, str]
    particles: tuple[str, str, str, str]
    cues: tuple[str, str, str, str]
    audio_assets: tuple[str, str, str, str]
    media_assets: tuple[str, str, str, str]
    bg_media_assets: tuple[str, str, str, str]
    colors: tuple[tuple[str, str], tuple[str, str], tuple[str, str], tuple[str, str]]
    badge_text: str = ""


FAMILIES: tuple[FamilySpec, ...] = (
    # ==================== CONVERSATION (18 families x 4 = 72) ====================
    FamilySpec(
        "conversation", "greet_hello", "idle_play", "talk_overlay",
        "hello,xin chao,hi,morning", 0, 26, False,
        ("happy", "winking", "loving", "excited" if False else "laughing"),
        ("smile_arc", "cat_w", "open_laugh", "smile_arc"),
        ("wave", "pix_cat", "neon_star", "sun"),
        ("sparkles", "sakura_petals", "stars_drift", "hearts"),
        ("boot_greeting", "wake_ack", "giggle", "emo_happy"),
        ("notify/chime_soft_01.ogg", "sfx/pop_bubble.ogg", "notify/chime_crystal_01.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/emotion/happy_bounce.gif", "eyes/overlays/crown_mini.bin", "gifs/meme/yes_thumbs_up.gif", "sprites/kawaii/heart.bin"),
        ("gifs/bg/neon_stars.gif", "gifs/bg/sakura_falling.gif", "", "gifs/bg/sunset_clouds_drift.gif"),
        (("#35DCFF", "#FFD166"), ("#FF77B7", "#FFF3B0"), ("#00FFA3", "#FFFFFF"), ("#FFB347", "#35DCFF")),
    ),
    FamilySpec(
        "conversation", "say_goodbye", "idle_play", "talk_overlay",
        "bye,tam biet,goodbye,later", 0, 25, False,
        ("winking", "loving", "relaxed", "sleepy"),
        ("smile_arc", "kissy", "cat_w", "smile_arc"),
        ("wave", "neon_moon", "pix_heart", "butterfly"),
        ("stars_drift", "hearts", "sakura_petals", "sparkles"),
        ("sleep_sigh", "emo_winking", "sigh_relief", "zen_chime"),
        ("notify/chime_soft_02.ogg", "notify/goodnight_lullaby_01.ogg", "sfx/whoosh_swipe.ogg", "notify/chime_crystal_02.ogg"),
        ("gifs/emotion/kiss_blow.gif", "sprites/kawaii/moon.bin", "gifs/meme/slow_clap.gif", "sprites/neon/star.bin"),
        ("gifs/bg/sakura_falling.gif", "", "gifs/bg/aurora_wave.gif", ""),
        (("#A8F9FF", "#FF77B7"), ("#FFB3C6", "#FFFFFF"), ("#FFD166", "#FF9F1C"), ("#7209B7", "#4CC9F0")),
    ),
    FamilySpec(
        "conversation", "agree_yes", "utility", "talk_overlay",
        "yes,ok,dong y,chuan", 0, 25, False,
        ("happy", "confident", "winking", "cool"),
        ("smile_arc", "open_laugh", "cat_w", "smile_arc"),
        ("neon_star", "lightbulb", "pix_heart", "neon_bolt"),
        ("sparkles", "beat_rings", "stars_drift", "sparkles"),
        ("ack_yes", "idea_ding", "emo_confident", "ta_da"),
        ("notify/chime_crystal_01.ogg", "sfx/level_up.ogg", "sfx/pop_bubble.ogg", "sfx/fanfare_win.ogg"),
        ("gifs/meme/yes_thumbs_up.gif", "gifs/meme/chef_kiss.gif", "sprites/flat/star.bin", "gifs/emotion/happy_bounce.gif"),
        ("", "gifs/bg/confetti_party_bg.gif", "", "gifs/bg/neon_stars.gif"),
        (("#00FFA3", "#FFFFFF"), ("#FFD166", "#35DCFF"), ("#35DCFF", "#00FFA3"), ("#FF77B7", "#FFE66D")),
    ),
    FamilySpec(
        "conversation", "disagree_no", "utility", "talk_overlay",
        "no,khong,nope,sai roi", 0, 25, False,
        ("confused", "angry", "silly", "sad"),
        ("wavy_squiggle", "sad_frown", "surprised_o", "wavy_squiggle"),
        ("kawaii_anger", "cloud", "pix_ghost", "dizzy_stars"),
        ("question_marks", "sweat_drops", "question_marks", "embers"),
        ("ack_no", "error", "boing_cartoon" if False else "bounce_boing", "emo_confused"),
        ("sfx/boing_cartoon.ogg", "notify/message_pop_02.ogg", "sfx/rimshot_joke.ogg", "sfx/alarm_snooze.ogg"),
        ("gifs/meme/no_nope.gif", "gifs/meme/facepalm.gif", "gifs/explain/warning_alert.gif", "sprites/pixel/lightning.bin"),
        ("", "", "gifs/bg/lightning_storm.gif", ""),
        (("#FF595E", "#FFCA3A"), ("#FF77B7", "#FFFFFF"), ("#A8DADC", "#FF595E"), ("#FFB703", "#FB8500")),
    ),
    FamilySpec(
        "conversation", "think_deep", "work_search", "talk_overlay",
        "think,suy nghi,hmm,tinh toan", 0, 25, False,
        ("thinking", "confused", "curious" if False else "thinking", "winking"),
        ("wavy_squiggle", "none", "cat_w", "smile_arc"),
        ("thought_bubbles", "hourglass", "pix_magnifier", "laptop"),
        ("question_marks", "sparkles", "matrix_rain", "stars_drift"),
        ("curious", "data_scan", "emo_thinking", "zen_chime"),
        ("sfx/radar_ping.ogg", "sfx/typing_keyboard.ogg", "notify/chime_soft_03.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/emotion/thinking_dots.gif", "gifs/explain/gears_thinking.gif", "gifs/meme/loading_brain.gif", "sprites/scifi/laptop.bin"),
        ("gifs/bg/radar_scanner.gif", "gifs/bg/matrix_code_rain.gif", "", ""),
        (("#4CC9F0", "#FFD166"), ("#B56BFF", "#35DCFF"), ("#00F5D4", "#FFFFFF"), ("#FFD166", "#4CC9F0")),
    ),
    FamilySpec(
        "conversation", "eureka_idea", "work_search", "talk_overlay",
        "idea,y tuong,eureka,sang kien", 0, 27, False,
        ("surprised", "happy", "confident", "shocked"),
        ("surprised_o", "open_laugh", "smile_arc", "cat_w"),
        ("lightbulb", "neon_bolt", "neon_star", "pix_magnifier"),
        ("sparkles", "fireworks", "stars_drift", "beat_rings"),
        ("idea_ding", "ta_da", "gasp_wow", "power_up"),
        ("sfx/level_up.ogg", "sfx/magic_sparkle.ogg", "sfx/fanfare_win.ogg", "notify/chime_crystal_01.ogg"),
        ("gifs/explain/lightbulb_idea.gif", "gifs/meme/galaxy_brain.gif", "sprites/neon/lightning.bin", "gifs/meme/mind_blown.gif"),
        ("gifs/bg/neon_stars.gif", "gifs/bg/galaxy_warp.gif", "", "gifs/bg/confetti_party_bg.gif"),
        (("#FFE66D", "#FFFFFF"), ("#35DCFF", "#FFD166"), ("#FF77B7", "#FFE66D"), ("#00FFA3", "#FFF3B0")),
    ),
    FamilySpec(
        "conversation", "explain_tech", "work_search", "talk_overlay",
        "code,tech,lap trinh,giai thich", 0, 26, False,
        ("confident", "thinking", "cool", "happy"),
        ("smile_arc", "cat_w", "none", "smile_arc"),
        ("laptop", "pix_laptop", "neon_wifi", "lightbulb"),
        ("matrix_rain", "sparkles", "stars_drift", "beat_rings"),
        ("data_scan", "arcade_beep", "idea_ding", "power_up"),
        ("sfx/typing_keyboard.ogg", "sfx/laser_zap.ogg", "sfx/radar_ping.ogg", "notify/wifi_connected_01.ogg"),
        ("gifs/explain/gears_thinking.gif", "gifs/explain/cloud_sync.gif", "sprites/scifi/code_bug.bin", "gifs/explain/rocket_launch.gif"),
        ("gifs/bg/matrix_code_rain.gif", "gifs/bg/cyber_tunnel.gif", "gifs/bg/radar_scanner.gif", ""),
        (("#00FFA3", "#35DCFF"), ("#4CC9F0", "#FFFFFF"), ("#39FF14", "#00FFA3"), ("#B56BFF", "#4CC9F0")),
    ),
    FamilySpec(
        "conversation", "explain_search", "work_search", "talk_overlay",
        "search,tim kiem,web,tra cuu", 0, 26, False,
        ("thinking", "surprised", "happy", "winking"),
        ("none", "surprised_o", "smile_arc", "cat_w"),
        ("magnifier", "pix_magnifier", "neon_wifi", "laptop"),
        ("stars_drift", "sparkles", "matrix_rain", "question_marks"),
        ("curious", "data_scan", "wake_ack", "notify_chime"),
        ("sfx/radar_ping.ogg", "sfx/typing_keyboard.ogg", "notify/wifi_connected_02.ogg", "sfx/pop_bubble.ogg"),
        ("gifs/explain/globe_spinning.gif", "gifs/emotion/curious_radar.gif", "sprites/neon/planet.bin", "gifs/explain/cloud_sync.gif"),
        ("gifs/bg/radar_scanner.gif", "gifs/bg/galaxy_warp.gif", "", ""),
        (("#35DCFF", "#FFFFFF"), ("#FFD166", "#35DCFF"), ("#00F5D4", "#7B2CBF"), ("#4895EF", "#FFD166")),
    ),
    FamilySpec(
        "conversation", "tell_joke", "idle_play", "talk_overlay",
        "joke,hai,funny,cuoi,dua", 0, 26, False,
        ("funny", "laughing", "silly", "winking"),
        ("open_laugh", "cat_w", "wavy_squiggle", "smile_arc"),
        ("dizzy_stars", "pix_ghost", "neon_star", "toy_ball"),
        ("disco_confetti", "sparkles", "hearts", "bubbles"),
        ("giggle", "emo_funny", "emo_laughing", "bounce_boing"),
        ("sfx/rimshot_joke.ogg", "sfx/boing_cartoon.ogg", "sfx/pop_bubble.ogg", "sfx/fanfare_win.ogg"),
        ("gifs/meme/crying_laugh.gif", "gifs/emotion/laughing_tears.gif", "gifs/meme/sus_eyes.gif", "gifs/meme/deal_with_it.gif"),
        ("gifs/bg/confetti_party_bg.gif", "gifs/bg/disco_lights.gif", "", ""),
        (("#FFD166", "#FF5E9C"), ("#35DCFF", "#FFE66D"), ("#FF77B7", "#00FFA3"), ("#FFB703", "#FFFFFF")),
    ),
    FamilySpec(
        "conversation", "praise_user", "idle_play", "talk_overlay",
        "praise,khen,gioi,tuyet voi", 0, 26, False,
        ("loving", "happy", "laughing", "confident"),
        ("smile_arc", "open_laugh", "cat_w", "kissy"),
        ("neon_heart", "neon_star", "pix_heart", "butterfly"),
        ("hearts", "sparkles", "sakura_petals", "fireworks"),
        ("ta_da", "emo_loving", "gasp_wow", "giggle"),
        ("sfx/fanfare_win.ogg", "sfx/heartbeat_love.ogg", "sfx/magic_sparkle.ogg", "notify/chime_crystal_02.ogg"),
        ("gifs/meme/chef_kiss.gif", "gifs/emotion/proud_sparkles.gif", "eyes/overlays/crown_mini.bin", "gifs/meme/slow_clap.gif"),
        ("gifs/bg/heart_bokeh_float.gif", "gifs/bg/sakura_falling.gif", "", "gifs/bg/neon_stars.gif"),
        (("#FF77B7", "#FFD166"), ("#FFD700", "#FFFFFF"), ("#FF4D8D", "#35DCFF"), ("#00FFA3", "#FF77B7")),
    ),
    FamilySpec(
        "conversation", "comfort_empathy", "relax", "talk_overlay",
        "comfort,an ui,buon,chia se", 0, 26, False,
        ("sad", "loving", "relaxed", "crying"),
        ("sad_frown", "smile_arc", "kissy", "cat_w"),
        ("neon_heart", "umbrella", "coffee_cup", "pix_heart"),
        ("hearts", "rain", "sakura_petals", "steam"),
        ("sigh_relief", "pet_purr", "zen_chime", "emo_loving"),
        ("sfx/heartbeat_love.ogg", "notify/chime_soft_01.ogg", "notify/goodnight_lullaby_02.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/emotion/sad_rain_cloud.gif", "gifs/emotion/kiss_blow.gif", "sprites/kawaii/umbrella.bin", "sprites/kawaii/coffee_cup.bin"),
        ("gifs/bg/rain_drops_window.gif", "gifs/bg/heart_bokeh_float.gif", "gifs/bg/campfire_sparks.gif", ""),
        (("#90E0EF", "#FF77B7"), ("#FFB3C6", "#FFFFFF"), ("#FFD166", "#FF85A1"), ("#A8DADC", "#FFD166")),
    ),
    FamilySpec(
        "conversation", "celebrate_win", "idle_play", "talk_overlay",
        "win,chuc mung,chien thang,gg", 0, 28, False,
        ("laughing", "happy", "cool", "surprised"),
        ("open_laugh", "smile_arc", "cat_w", "open_laugh"),
        ("neon_star", "neon_bolt", "pix_cake", "birthday_cake"),
        ("fireworks", "disco_confetti", "sparkles", "beat_rings"),
        ("ta_da", "firework_pop", "drumroll", "birthday_tune"),
        ("sfx/fanfare_win.ogg", "sfx/level_up.ogg", "notify/chime_crystal_03.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/meme/big_win_gg.gif", "gifs/meme/confetti_blast.gif", "gifs/emotion/excited_stars.gif", "sprites/neon/trophy.bin"),
        ("gifs/bg/fireworks_night.gif", "gifs/bg/confetti_party_bg.gif", "gifs/bg/disco_lights.gif", ""),
        (("#FFD700", "#FF4D8D"), ("#35DCFF", "#FFD166"), ("#00FFA3", "#FF5E9C"), ("#FFB703", "#FFFFFF")),
    ),
    FamilySpec(
        "conversation", "apologize_oops", "utility", "talk_overlay",
        "sorry,xin loi,oops,nham", 0, 25, False,
        ("embarrassed", "sad", "confused", "winking"),
        ("wavy_squiggle", "sad_frown", "surprised_o", "cat_w"),
        ("dizzy_stars", "cloud", "neon_heart", "pix_cat"),
        ("sweat_drops", "hearts", "question_marks", "sparkles"),
        ("poke_react", "sigh_relief", "emo_embarrassed", "ack_no"),
        ("sfx/boing_cartoon.ogg", "notify/chime_soft_03.ogg", "sfx/pop_bubble.ogg", "sfx/rimshot_joke.ogg"),
        ("gifs/meme/facepalm.gif", "gifs/meme/sweating_nervous.gif", "gifs/meme/this_is_fine.gif", "sprites/kawaii/heart.bin"),
        ("", "gifs/bg/sakura_falling.gif", "", ""),
        (("#FF77B7", "#90E0EF"), ("#FFB347", "#FFFFFF"), ("#B56BFF", "#FF77B7"), ("#4CC9F0", "#FFE66D")),
    ),
    FamilySpec(
        "conversation", "mind_blown_wow", "idle_play", "talk_overlay",
        "wow,shock,no nao,bat ngo", 0, 27, False,
        ("shocked", "surprised", "laughing", "cool"),
        ("surprised_o", "open_laugh", "surprised_o", "smile_arc"),
        ("neon_bolt", "dizzy_stars", "neon_star", "lightbulb"),
        ("fireworks", "sparkles", "stars_drift", "beat_rings"),
        ("gasp_wow", "emo_shocked", "drumroll", "firework_pop"),
        ("sfx/laser_zap.ogg", "sfx/thunder_crack.ogg", "sfx/fanfare_win.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/meme/mind_blown.gif", "gifs/meme/galaxy_brain.gif", "gifs/emotion/shocked_bolt.gif", "gifs/meme/stonks_up.gif"),
        ("gifs/bg/galaxy_warp.gif", "gifs/bg/fireworks_night.gif", "gifs/bg/lightning_storm.gif", ""),
        (("#35DCFF", "#FF4D8D"), ("#FFE600", "#FFFFFF"), ("#B56BFF", "#00FFA3"), ("#FF5E9C", "#FFE66D")),
    ),
    FamilySpec(
        "conversation", "listen_attentive", "utility", "listen_quiet",
        "listen,nghe,chu y,mic", 0, 24, False,
        ("neutral", "thinking", "happy", "winking"),
        ("none", "cat_w", "smile_arc", "none"),
        ("thought_bubbles", "neon_wifi", "wave", "none"),
        ("none", "sparkles", "none", "stars_drift"),
        ("none", "none", "none", "none"),
        ("", "", "", ""),
        ("gifs/emotion/curious_radar.gif", "", "sprites/scifi/headphones.bin", ""),
        ("gifs/bg/radar_scanner.gif", "", "gifs/bg/aurora_wave.gif", ""),
        (("#35DCFF", "#A8F9FF"), ("#00FFA3", "#35DCFF"), ("#FF77B7", "#FFFFFF"), ("#4CC9F0", "#FFD166")),
    ),
    FamilySpec(
        "conversation", "curious_ask", "work_search", "talk_overlay",
        "curious,hoi,to mo,tai sao", 0, 25, False,
        ("thinking", "confused", "surprised", "winking"),
        ("surprised_o", "wavy_squiggle", "cat_w", "none"),
        ("magnifier", "thought_bubbles", "pix_magnifier", "neon_star"),
        ("question_marks", "stars_drift", "sparkles", "question_marks"),
        ("curious", "emo_confused", "idea_ding", "bubble_blip"),
        ("sfx/radar_ping.ogg", "sfx/pop_bubble.ogg", "notify/message_pop_01.ogg", "notify/chime_crystal_03.ogg"),
        ("gifs/emotion/curious_radar.gif", "gifs/emotion/thinking_dots.gif", "sprites/kawaii/book.bin", "gifs/meme/sus_eyes.gif"),
        ("", "gifs/bg/neon_stars.gif", "", ""),
        (("#FFD166", "#35DCFF"), ("#B56BFF", "#FFFFFF"), ("#00FFA3", "#FFD166"), ("#FF77B7", "#4CC9F0")),
    ),
    FamilySpec(
        "conversation", "motivate_cheer", "idle_play", "talk_overlay",
        "cheer,co len,dong luc,fight", 0, 26, False,
        ("confident", "happy", "cool", "loving"),
        ("open_laugh", "smile_arc", "cat_w", "smile_arc"),
        ("neon_bolt", "neon_star", "neon_heart", "pix_gamepad"),
        ("fireworks", "sparkles", "embers", "hearts"),
        ("power_up", "ta_da", "emo_confident", "emo_happy"),
        ("sfx/level_up.ogg", "sfx/fanfare_win.ogg", "notify/focus_start_01.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/explain/rocket_launch.gif", "gifs/emotion/excited_stars.gif", "gifs/meme/stonks_up.gif", "sprites/neon/trophy.bin"),
        ("gifs/bg/campfire_sparks.gif", "gifs/bg/confetti_party_bg.gif", "", "gifs/bg/cyber_tunnel.gif"),
        (("#FF5400", "#FFD60A"), ("#00FFA3", "#FFFFFF"), ("#35DCFF", "#FF4D8D"), ("#FFD700", "#FF9E00")),
    ),
    FamilySpec(
        "conversation", "sarcastic_sus", "idle_play", "talk_overlay",
        "sus,nghi ngo,ca khia,cool", 0, 24, False,
        ("silly", "cool", "winking", "confused"),
        ("wavy_squiggle", "cat_w", "smile_arc", "none"),
        ("dizzy_stars", "pix_cat", "neon_moon", "kawaii_anger"),
        ("question_marks", "sparkles", "sweat_drops", "stars_drift"),
        ("poke_react", "emo_silly", "emo_cool", "giggle"),
        ("sfx/rimshot_joke.ogg", "sfx/pop_bubble.ogg", "sfx/camera_shutter.ogg", "sfx/boing_cartoon.ogg"),
        ("gifs/meme/sus_eyes.gif", "gifs/meme/sip_tea.gif", "gifs/meme/dramatic_zoom.gif", "eyes/overlays/monocle_gold.bin"),
        ("", "gifs/bg/neon_stars.gif", "", ""),
        (("#B56BFF", "#FFD166"), ("#35DCFF", "#FF5E9C"), ("#00FFA3", "#FFFFFF"), ("#FFB347", "#B56BFF")),
    ),

    # ==================== DAILY LIFE (10 families x 4 = 40) ====================
    FamilySpec(
        "daily", "morning_wakeup", "utility", "full",
        "morning,chao buoi sang,thuc day", 8, 24, False,
        ("sleepy", "happy", "winking", "relaxed"),
        ("surprised_o", "smile_arc", "open_laugh", "cat_w"),
        ("sun", "pix_sun", "coffee_cup", "butterfly"),
        ("sparkles", "sakura_petals", "stars_drift", "steam"),
        ("boot_greeting", "yawn_stretch", "emo_happy", "zen_chime"),
        ("notify/chime_crystal_01.ogg", "notify/chime_soft_01.ogg", "notify/stretch_bell_01.ogg", "sfx/magic_sparkle.ogg"),
        ("sprites/kawaii/sun.bin", "gifs/emotion/happy_bounce.gif", "sprites/neon/coffee_cup.bin", "gifs/bg/sunset_clouds_drift.gif"),
        ("gifs/bg/sunset_clouds_drift.gif", "gifs/bg/sakura_falling.gif", "", ""),
        (("#FFD166", "#FF9F1C"), ("#FFB347", "#FFFFFF"), ("#35DCFF", "#FFE66D"), ("#FF77B7", "#FFF3B0")),
        "GOOD MORNING",
    ),
    FamilySpec(
        "daily", "coffee_break", "food", "full",
        "coffee,ca phe,tea,tra sua", 12, 22, True,
        ("delicious", "relaxed", "happy", "loving"),
        ("cat_w", "smile_arc", "open_laugh", "kissy"),
        ("coffee_cup", "pix_coffee", "butterfly", "neon_heart"),
        ("steam", "sakura_petals", "sparkles", "hearts"),
        ("steam_sip", "emo_delicious", "emo_relaxed", "zen_chime"),
        ("notify/chime_soft_02.ogg", "sfx/pop_bubble.ogg", "notify/chime_crystal_02.ogg", "notify/stretch_bell_02.ogg"),
        ("sprites/kawaii/coffee_cup.bin", "sprites/neon/boba_tea.bin", "gifs/meme/sip_tea.gif", "sprites/pixel/coffee_cup.bin"),
        ("gifs/bg/lofi_vinyl_spin.gif", "gifs/bg/campfire_sparks.gif", "gifs/bg/rain_drops_window.gif", ""),
        (("#C68B59", "#FFF3E0"), ("#FF85B3", "#FFE66D"), ("#FFB347", "#FFFFFF"), ("#35DCFF", "#C68B59")),
        "COFFEE TIME",
    ),
    FamilySpec(
        "daily", "drink_water", "utility", "full",
        "water,uong nuoc,hydrate", 8, 25, False,
        ("happy", "winking", "delicious", "loving"),
        ("smile_arc", "cat_w", "open_laugh", "smile_arc"),
        ("wave", "pix_fish", "umbrella", "neon_heart"),
        ("bubbles", "sparkles", "rain", "hearts"),
        ("water_remind", "bubble_blip", "emo_happy", "notify_chime"),
        ("notify/water_drop_01.ogg", "notify/water_drop_02.ogg", "notify/water_drop_03.ogg", "sfx/pop_bubble.ogg"),
        ("sprites/kawaii/rain_cloud.bin", "sprites/neon/umbrella.bin", "gifs/bg/bubble_underwater.gif", "sprites/flat/rain_cloud.bin"),
        ("gifs/bg/bubble_underwater.gif", "gifs/bg/ocean_waves_glow.gif", "", ""),
        (("#35DCFF", "#FFFFFF"), ("#48CAE4", "#90E0EF"), ("#00FFA3", "#A8F9FF"), ("#4CC9F0", "#FF77B7")),
        "HYDRATE!",
    ),
    FamilySpec(
        "daily", "meal_time", "food", "full",
        "eat,an com,ramen,pizza,doi", 10, 22, True,
        ("delicious", "happy", "loving", "laughing"),
        ("open_laugh", "cat_w", "smile_arc", "kissy"),
        ("food_bowl", "pix_ramen", "pix_cake", "popcorn"),
        ("steam", "hearts", "sparkles", "bubbles"),
        ("yummy_munch", "emo_delicious", "popcorn_pop", "giggle"),
        ("sfx/pop_bubble.ogg", "notify/chime_soft_03.ogg", "sfx/boing_cartoon.ogg", "notify/chime_crystal_03.ogg"),
        ("sprites/kawaii/ramen_bowl.bin", "sprites/neon/pizza_slice.bin", "sprites/pixel/ramen_bowl.bin", "sprites/kawaii/cake_slice.bin"),
        ("", "gifs/bg/campfire_sparks.gif", "", "gifs/bg/confetti_party_bg.gif"),
        (("#FFD166", "#EF476F"), ("#FF85A1", "#FFF0F5"), ("#FFB703", "#FFFFFF"), ("#FF5E9C", "#FFE66D")),
        "YUMMY!",
    ),
    FamilySpec(
        "daily", "pomodoro_focus", "work_search", "full",
        "focus,pomodoro,tap trung,hoc", 7, 25, True,
        ("thinking", "confident", "cool", "neutral"),
        ("none", "smile_arc", "cat_w", "none"),
        ("hourglass", "laptop", "pix_laptop", "lightbulb"),
        ("stars_drift", "matrix_rain", "sparkles", "none"),
        ("zen_chime", "data_scan", "notify_chime", "idea_ding"),
        ("notify/focus_start_01.ogg", "notify/focus_start_02.ogg", "notify/timer_finish_01.ogg", "sfx/typing_keyboard.ogg"),
        ("gifs/explain/gears_thinking.gif", "sprites/scifi/laptop.bin", "sprites/flat/alarm_clock.bin", "sprites/neon/book.bin"),
        ("gifs/bg/lofi_vinyl_spin.gif", "gifs/bg/matrix_code_rain.gif", "gifs/bg/aurora_wave.gif", ""),
        (("#4CC9F0", "#FFFFFF"), ("#00FFA3", "#35DCFF"), ("#FFB347", "#4CC9F0"), ("#B56BFF", "#A8F9FF")),
        "FOCUS 25m",
    ),
    FamilySpec(
        "daily", "stretch_break", "relax", "full",
        "stretch,van dong,relax", 9, 23, False,
        ("relaxed", "happy", "winking", "sleepy"),
        ("smile_arc", "open_laugh", "cat_w", "surprised_o"),
        ("butterfly", "sun", "pix_butterfly", "wave"),
        ("sakura_petals", "bubbles", "sparkles", "stars_drift"),
        ("yawn_stretch", "sigh_relief", "bounce_boing", "zen_chime"),
        ("notify/stretch_bell_01.ogg", "notify/stretch_bell_02.ogg", "notify/stretch_bell_03.ogg", "notify/chime_soft_01.ogg"),
        ("gifs/emotion/happy_bounce.gif", "sprites/kawaii/sun.bin", "sprites/neon/umbrella.bin", "sprites/flat/cake_slice.bin"),
        ("gifs/bg/sakura_falling.gif", "gifs/bg/autumn_leaves.gif", "", ""),
        (("#00FFA3", "#FFE66D"), ("#FF77B7", "#FFFFFF"), ("#A8F9FF", "#FFD166"), ("#FFB347", "#00FFA3")),
        "STRETCH!",
    ),
    FamilySpec(
        "daily", "weather_sunny", "weather", "full",
        "sunny,nang,thoi tiet,warm", 8, 22, True,
        ("happy", "cool", "relaxed", "winking"),
        ("smile_arc", "cat_w", "open_laugh", "smile_arc"),
        ("sun", "pix_sun", "butterfly", "wave"),
        ("sparkles", "sakura_petals", "stars_drift", "sparkles"),
        ("emo_happy", "zen_chime", "emo_cool", "giggle"),
        ("notify/chime_crystal_01.ogg", "notify/chime_soft_02.ogg", "sfx/magic_sparkle.ogg", "notify/chime_crystal_03.ogg"),
        ("sprites/neon/sun.bin", "eyes/overlays/star_glasses.bin", "sprites/kawaii/sun.bin", "sprites/flat/sun.bin"),
        ("gifs/bg/sunset_clouds_drift.gif", "", "gifs/bg/neon_stars.gif", ""),
        (("#FFB703", "#FFE66D"), ("#FFD166", "#FFFFFF"), ("#FF9F1C", "#35DCFF"), ("#FFE66D", "#FF77B7")),
        "SUNNY DAY",
    ),
    FamilySpec(
        "daily", "weather_rainy", "weather", "full",
        "rain,mua,bao,thoi tiet,lofi", 8, 22, True,
        ("relaxed", "sad", "sleepy", "thinking"),
        ("cat_w", "sad_frown", "none", "wavy_squiggle"),
        ("umbrella", "cloud", "pix_rain_cloud", "coffee_cup"),
        ("rain", "steam", "bubbles", "rain"),
        ("rain_plink", "thunder_rumble", "ocean_wave", "sigh_relief"),
        ("sfx/thunder_crack.ogg", "notify/water_drop_01.ogg", "notify/chime_soft_03.ogg", "notify/water_drop_02.ogg"),
        ("gifs/emotion/sad_rain_cloud.gif", "sprites/kawaii/umbrella.bin", "sprites/neon/rain_cloud.bin", "gifs/explain/cloud_sync.gif"),
        ("gifs/bg/rain_drops_window.gif", "gifs/bg/lightning_storm.gif", "gifs/bg/lofi_vinyl_spin.gif", ""),
        (("#48CAE4", "#FFFFFF"), ("#90E0EF", "#FFD166"), ("#4CC9F0", "#B56BFF"), ("#A8F9FF", "#35DCFF")),
        "RAINY MOOD",
    ),
    FamilySpec(
        "daily", "goodnight_sleep", "relax", "full",
        "sleep,goodnight,ngu ngon,khuya", 6, 24, True,
        ("sleepy", "relaxed", "loving", "sleepy"),
        ("none", "smile_arc", "kissy", "surprised_o"),
        ("neon_moon", "cloud", "pix_cat", "none"),
        ("zzz_float", "stars_drift", "zzz_float", "sparkles"),
        ("sleep_sigh", "yawn_stretch", "zen_chime", "emo_sleepy"),
        ("notify/goodnight_lullaby_01.ogg", "notify/goodnight_lullaby_02.ogg", "notify/goodnight_lullaby_03.ogg", "notify/chime_soft_02.ogg"),
        ("gifs/emotion/yawn_moon.gif", "sprites/neon/moon.bin", "sprites/kawaii/moon.bin", "sprites/pixel/moon.bin"),
        ("gifs/bg/aurora_wave.gif", "gifs/bg/snowfall_gentle.gif", "gifs/bg/neon_stars.gif", ""),
        (("#7209B7", "#4CC9F0"), ("#35DCFF", "#A8F9FF"), ("#FF77B7", "#B56BFF"), ("#4895EF", "#FFFFFF")),
        "GOOD NIGHT",
    ),
    FamilySpec(
        "daily", "battery_charge", "utility", "full",
        "battery,pin,sac,nang luong", 5, 25, False,
        ("happy", "shocked", "cool", "relaxed"),
        ("smile_arc", "surprised_o", "cat_w", "smile_arc"),
        ("battery_bolt", "neon_bolt", "lightning", "pix_laptop"),
        ("sparkles", "beat_rings", "embers", "stars_drift"),
        ("power_up", "emo_confident", "emo_happy", "notify_chime"),
        ("notify/charging_start_01.ogg", "notify/charging_start_02.ogg", "notify/battery_low_01.ogg", "sfx/level_up.ogg"),
        ("sprites/neon/lightning.bin", "sprites/scifi/lightning.bin", "gifs/emotion/shocked_bolt.gif", "sprites/flat/lightning.bin"),
        ("gifs/bg/cyber_tunnel.gif", "", "gifs/bg/matrix_code_rain.gif", ""),
        (("#00FFA3", "#FFE66D"), ("#FFE600", "#FFFFFF"), ("#35DCFF", "#00FFA3"), ("#FF595E", "#FFCA3A")),
        "CHARGING",
    ),

    # ==================== EMOTION EXPR (10 families x 4 = 40) ====================
    FamilySpec(
        "emotion_expr", "emo_joy_burst", "idle_play", "full",
        "joy,vui,hanh phuc,cuoi", 14, 24, False,
        ("happy", "laughing", "loving", "winking"),
        ("open_laugh", "smile_arc", "cat_w", "open_laugh"),
        ("neon_star", "butterfly", "pix_heart", "sun"),
        ("sparkles", "fireworks", "hearts", "sakura_petals"),
        ("emo_happy", "emo_laughing", "giggle", "ta_da"),
        ("sfx/fanfare_win.ogg", "sfx/magic_sparkle.ogg", "sfx/pop_bubble.ogg", "notify/chime_crystal_01.ogg"),
        ("gifs/emotion/happy_bounce.gif", "gifs/emotion/laughing_tears.gif", "gifs/emotion/excited_stars.gif", "sprites/kawaii/star.bin"),
        ("gifs/bg/confetti_party_bg.gif", "gifs/bg/neon_stars.gif", "", "gifs/bg/sakura_falling.gif"),
        (("#FFD166", "#FF77B7"), ("#35DCFF", "#FFE66D"), ("#00FFA3", "#FFFFFF"), ("#FF5E9C", "#FFD166")),
    ),
    FamilySpec(
        "emotion_expr", "emo_love_mode", "idle_play", "full",
        "love,yeu,tim,dang yeu,crush", 12, 25, False,
        ("loving", "kissy", "embarrassed", "happy"),
        ("kissy", "cat_w", "smile_arc", "kissy"),
        ("neon_heart", "pix_heart", "butterfly", "neon_star"),
        ("hearts", "sakura_petals", "sparkles", "hearts"),
        ("emo_loving", "emo_kissy", "pet_purr", "giggle"),
        ("sfx/heartbeat_love.ogg", "sfx/magic_sparkle.ogg", "notify/chime_crystal_02.ogg", "sfx/pop_bubble.ogg"),
        ("gifs/emotion/kiss_blow.gif", "eyes/overlays/heart_glasses.bin", "sprites/kawaii/heart.bin", "sprites/neon/heart.bin"),
        ("gifs/bg/heart_bokeh_float.gif", "gifs/bg/sakura_falling.gif", "", ""),
        (("#FF4D8D", "#FFB3C6"), ("#FF77B7", "#FFFFFF"), ("#FF5E9C", "#FFD166"), ("#FFB3C6", "#FF4D8D")),
    ),
    FamilySpec(
        "emotion_expr", "emo_shy_blush", "idle_play", "full",
        "shy,ngai,do mat,mac co", 10, 23, False,
        ("embarrassed", "loving", "winking", "silly"),
        ("wavy_squiggle", "cat_w", "kissy", "smile_arc"),
        ("neon_heart", "butterfly", "pix_cat", "none"),
        ("sweat_drops", "sakura_petals", "hearts", "sparkles"),
        ("emo_embarrassed", "giggle", "pet_start", "emo_winking"),
        ("sfx/pop_bubble.ogg", "notify/chime_soft_01.ogg", "sfx/heartbeat_love.ogg", "sfx/boing_cartoon.ogg"),
        ("sprites/kawaii/cake_slice.bin", "eyes/overlays/cat_ears_pink.bin", "sprites/kawaii/heart.bin", "gifs/emotion/kiss_blow.gif"),
        ("gifs/bg/sakura_falling.gif", "gifs/bg/heart_bokeh_float.gif", "", ""),
        (("#FF77B7", "#FFD166"), ("#FFB3C6", "#FF5C93"), ("#FF85A1", "#FFFFFF"), ("#FFD166", "#FF77B7")),
    ),
    FamilySpec(
        "emotion_expr", "emo_sad_blues", "relax", "full",
        "sad,buon,khoc,mua,co don", 6, 23, False,
        ("sad", "crying", "sleepy", "confused"),
        ("sad_frown", "wavy_squiggle", "sad_frown", "none"),
        ("cloud", "umbrella", "pix_rain_cloud", "wave"),
        ("rain", "sweat_drops", "rain", "bubbles"),
        ("emo_sad", "emo_crying", "rain_plink", "sigh_relief"),
        ("notify/water_drop_02.ogg", "notify/chime_soft_03.ogg", "notify/water_drop_03.ogg", "sfx/alarm_snooze.ogg"),
        ("gifs/emotion/sad_rain_cloud.gif", "eyes/overlays/teardrop_fall.gif", "sprites/kawaii/rain_cloud.bin", "sprites/flat/umbrella.bin"),
        ("gifs/bg/rain_drops_window.gif", "", "gifs/bg/snowfall_gentle.gif", ""),
        (("#90E0EF", "#48CAE4"), ("#4CC9F0", "#FFFFFF"), ("#A8DADC", "#7209B7"), ("#4895EF", "#90E0EF")),
    ),
    FamilySpec(
        "emotion_expr", "emo_angry_puff", "idle_play", "full",
        "angry,gian,tuc,cay,nong", 5, 24, False,
        ("angry", "shocked", "silly", "confused"),
        ("sad_frown", "wavy_squiggle", "surprised_o", "sad_frown"),
        ("kawaii_anger", "lightning", "neon_bolt", "pix_ghost"),
        ("embers", "sweat_drops", "fireworks", "embers"),
        ("emo_angry", "thunder_rumble", "poke_react", "ack_no"),
        ("sfx/thunder_crack.ogg", "sfx/laser_zap.ogg", "sfx/boing_cartoon.ogg", "sfx/alarm_snooze.ogg"),
        ("gifs/meme/angry_table_flip.gif", "gifs/emotion/grumpy_thunder.gif", "eyes/overlays/devil_horns.bin", "sprites/neon/fire.bin"),
        ("gifs/bg/lightning_storm.gif", "gifs/bg/campfire_sparks.gif", "", ""),
        (("#FF4D4D", "#FFCA3A"), ("#FF5400", "#FFD60A"), ("#EF233C", "#FFFFFF"), ("#FF0054", "#FFB703")),
    ),
    FamilySpec(
        "emotion_expr", "emo_scared_spook", "idle_play", "full",
        "scared,so,giat minh,ma", 5, 24, False,
        ("shocked", "surprised", "crying", "confused"),
        ("surprised_o", "wavy_squiggle", "sad_frown", "surprised_o"),
        ("pix_ghost", "lightning", "dizzy_stars", "neon_moon"),
        ("sweat_drops", "question_marks", "embers", "stars_drift"),
        ("shiver_brrr", "gasp_wow", "emo_shocked", "thunder_rumble"),
        ("sfx/thunder_crack.ogg", "sfx/boing_cartoon.ogg", "sfx/laser_zap.ogg", "notify/battery_low_02.ogg"),
        ("gifs/emotion/scared_shiver.gif", "gifs/meme/ghost_boo.gif", "gifs/emotion/shocked_bolt.gif", "gifs/meme/sweating_nervous.gif"),
        ("gifs/bg/lightning_storm.gif", "", "gifs/bg/aurora_wave.gif", ""),
        (("#B56BFF", "#FFFFFF"), ("#35DCFF", "#FF4D4D"), ("#90E0EF", "#FFE66D"), ("#7209B7", "#FF77B7")),
    ),
    FamilySpec(
        "emotion_expr", "emo_cool_swagger", "idle_play", "full",
        "cool,ngau,chat,tu tin", 12, 24, False,
        ("cool", "confident", "winking", "smirk" if False else "happy"),
        ("cat_w", "smile_arc", "none", "cat_w"),
        ("headphones", "neon_bolt", "pix_boombox", "neon_star"),
        ("sparkles", "beat_rings", "stars_drift", "disco_confetti"),
        ("emo_cool", "groove_beat", "emo_confident", "arcade_beep"),
        ("sfx/laser_zap.ogg", "sfx/camera_shutter.ogg", "sfx/level_up.ogg", "sfx/whoosh_swipe.ogg"),
        ("eyes/overlays/star_glasses.bin", "gifs/meme/deal_with_it.gif", "gifs/meme/mic_drop.gif", "sprites/neon/headphones.bin"),
        ("gifs/bg/cyber_tunnel.gif", "gifs/bg/neon_stars.gif", "gifs/bg/disco_lights.gif", ""),
        (("#35DCFF", "#FF5E9C"), ("#00FFA3", "#FFD166"), ("#FFD700", "#35DCFF"), ("#B56BFF", "#FFFFFF")),
    ),
    FamilySpec(
        "emotion_expr", "emo_silly_goof", "idle_play", "full",
        "silly,ngoc,troll,vui nhon", 11, 23, False,
        ("silly", "funny", "winking", "laughing"),
        ("wavy_squiggle", "cat_w", "open_laugh", "surprised_o"),
        ("dizzy_stars", "toy_ball", "pix_dog", "pix_cat"),
        ("bubbles", "disco_confetti", "question_marks", "sparkles"),
        ("emo_silly", "bounce_boing", "dizzy_spin", "giggle"),
        ("sfx/boing_cartoon.ogg", "sfx/rimshot_joke.ogg", "sfx/pop_bubble.ogg", "sfx/dice_roll.ogg"),
        ("gifs/meme/this_is_fine.gif", "gifs/meme/sus_eyes.gif", "sprites/pixel/gamepad.bin", "sprites/kawaii/boba_tea.bin"),
        ("gifs/bg/bubble_underwater.gif", "gifs/bg/confetti_party_bg.gif", "", ""),
        (("#FF77B7", "#00FFA3"), ("#FFD166", "#B56BFF"), ("#35DCFF", "#FF5E9C"), ("#00F5D4", "#FFE66D")),
    ),
    FamilySpec(
        "emotion_expr", "emo_bored_wait", "idle_play", "full",
        "bored,chan,doi,buon ngu", 7, 20, False,
        ("sleepy", "confused", "neutral", "silly"),
        ("none", "wavy_squiggle", "sad_frown", "none"),
        ("hourglass", "toy_ball", "cloud", "none"),
        ("zzz_float", "question_marks", "stars_drift", "bubbles"),
        ("yawn_stretch", "emo_sleepy", "bubble_blip", "sigh_relief"),
        ("notify/chime_soft_02.ogg", "sfx/alarm_snooze.ogg", "sfx/pop_bubble.ogg", "notify/water_drop_03.ogg"),
        ("gifs/meme/loading_brain.gif", "gifs/emotion/yawn_moon.gif", "sprites/flat/alarm_clock.bin", "sprites/pixel/alarm_clock.bin"),
        ("", "gifs/bg/rain_drops_window.gif", "", ""),
        (("#A8DADC", "#FFD166"), ("#90E0EF", "#FFFFFF"), ("#FFB347", "#A8F9FF"), ("#B56BFF", "#90E0EF")),
    ),
    FamilySpec(
        "emotion_expr", "emo_zen_chill", "relax", "full",
        "zen,chill,thu gian,yen tinh", 14, 21, True,
        ("relaxed", "loving", "happy", "sleepy"),
        ("smile_arc", "cat_w", "none", "smile_arc"),
        ("butterfly", "neon_moon", "wave", "pix_butterfly"),
        ("sakura_petals", "stars_drift", "sparkles", "bubbles"),
        ("zen_chime", "emo_relaxed", "ocean_wave", "sigh_relief"),
        ("notify/chime_crystal_02.ogg", "notify/chime_soft_01.ogg", "notify/goodnight_lullaby_03.ogg", "notify/stretch_bell_03.ogg"),
        ("sprites/kawaii/book.bin", "sprites/neon/moon.bin", "sprites/flat/planet.bin", "sprites/kawaii/boba_tea.bin"),
        ("gifs/bg/aurora_wave.gif", "gifs/bg/ocean_waves_glow.gif", "gifs/bg/sakura_falling.gif", "gifs/bg/lofi_vinyl_spin.gif"),
        (("#00FFA3", "#A8F9FF"), ("#FF77B7", "#FFE66D"), ("#48CAE4", "#FFFFFF"), ("#7209B7", "#35DCFF")),
    ),

    # ==================== GAMES & PET PLAY (6 families x 4 = 24) ====================
    FamilySpec(
        "games", "game_dice_roll", "idle_play", "full",
        "dice,xuc xac,game,do may", 0, 27, False,
        ("thinking", "surprised", "happy", "cool"),
        ("surprised_o", "open_laugh", "cat_w", "smile_arc"),
        ("toy_ball", "pix_gamepad", "neon_star", "dizzy_stars"),
        ("sparkles", "disco_confetti", "stars_drift", "fireworks"),
        ("drumroll", "arcade_beep", "ta_da", "bounce_boing"),
        ("sfx/dice_roll.ogg", "sfx/fanfare_win.ogg", "sfx/level_up.ogg", "sfx/pop_bubble.ogg"),
        ("sprites/pixel/gamepad.bin", "gifs/meme/big_win_gg.gif", "sprites/neon/star.bin", "gifs/meme/confetti_blast.gif"),
        ("gifs/bg/neon_stars.gif", "gifs/bg/confetti_party_bg.gif", "", ""),
        (("#FFD166", "#35DCFF"), ("#FF5E9C", "#FFE66D"), ("#00FFA3", "#FFFFFF"), ("#B56BFF", "#FFD166")),
        "ROLL DICE",
    ),
    FamilySpec(
        "games", "game_coin_flip", "idle_play", "full",
        "coin,tung dong xu,sap ngua", 0, 27, False,
        ("curious" if False else "surprised", "winking", "happy", "confident"),
        ("surprised_o", "cat_w", "smile_arc", "open_laugh"),
        ("neon_star", "toy_ball", "neon_bolt", "pix_gamepad"),
        ("sparkles", "stars_drift", "fireworks", "beat_rings"),
        ("arcade_beep", "ta_da", "idea_ding", "giggle"),
        ("sfx/coin_flip.ogg", "sfx/level_up.ogg", "sfx/fanfare_win.ogg", "notify/chime_crystal_01.ogg"),
        ("sprites/neon/crown.bin", "gifs/meme/stonks_up.gif", "gifs/meme/money_rain.gif", "sprites/flat/trophy.bin"),
        ("", "gifs/bg/neon_stars.gif", "", ""),
        (("#FFD700", "#FFFFFF"), ("#35DCFF", "#FFD700"), ("#00FFA3", "#FFE66D"), ("#FFB703", "#FF4D8D")),
        "COIN FLIP",
    ),
    FamilySpec(
        "games", "game_rps_play", "idle_play", "full",
        "rps,oan tu ti,keo bua bao", 0, 27, False,
        ("confident", "funny", "surprised", "laughing"),
        ("cat_w", "open_laugh", "surprised_o", "smile_arc"),
        ("pix_gamepad", "lightning", "neon_star", "toy_ball"),
        ("disco_confetti", "sparkles", "fireworks", "beat_rings"),
        ("drumroll", "arcade_beep", "ta_da", "emo_laughing"),
        ("sfx/whoosh_swipe.ogg", "sfx/fanfare_win.ogg", "sfx/rimshot_joke.ogg", "sfx/boing_cartoon.ogg"),
        ("sprites/neon/gamepad.bin", "gifs/meme/yes_thumbs_up.gif", "gifs/meme/no_nope.gif", "gifs/meme/big_win_gg.gif"),
        ("gifs/bg/disco_lights.gif", "", "gifs/bg/confetti_party_bg.gif", ""),
        (("#35DCFF", "#FF4D8D"), ("#00FFA3", "#FFE66D"), ("#FF5E9C", "#FFFFFF"), ("#FFD166", "#7209B7")),
        "ROCK PAPER!",
    ),
    FamilySpec(
        "games", "game_peekaboo", "idle_play", "full",
        "peekaboo,u a,choi dua,emo", 6, 26, False,
        ("shy" if False else "embarrassed", "surprised", "laughing", "winking"),
        ("none", "surprised_o", "open_laugh", "cat_w"),
        ("mini_cat", "pix_cat", "toy_ball", "butterfly"),
        ("sparkles", "hearts", "sakura_petals", "bubbles"),
        ("peekaboo_hide", "peekaboo_boo", "giggle", "cat_meow"),
        ("sfx/boing_cartoon.ogg", "sfx/pop_bubble.ogg", "sfx/magic_sparkle.ogg", "notify/chime_soft_01.ogg"),
        ("gifs/emotion/happy_bounce.gif", "eyes/overlays/cat_ears_pink.bin", "sprites/kawaii/star.bin", "gifs/meme/ghost_boo.gif"),
        ("", "gifs/bg/sakura_falling.gif", "", ""),
        (("#FF77B7", "#35DCFF"), ("#FFE66D", "#FF5E9C"), ("#00FFA3", "#FFFFFF"), ("#A8F9FF", "#FF77B7")),
        "PEEKABOO!",
    ),
    FamilySpec(
        "games", "game_lucky_draw", "idle_play", "full",
        "lucky,boc tham,may man,qua", 0, 27, False,
        ("thinking", "excited" if False else "surprised", "happy", "loving"),
        ("surprised_o", "open_laugh", "smile_arc", "cat_w"),
        ("neon_star", "pix_cake", "neon_heart", "lantern"),
        ("fireworks", "sparkles", "disco_confetti", "stars_drift"),
        ("drumroll", "ta_da", "firework_pop", "emo_happy"),
        ("sfx/dice_roll.ogg", "sfx/fanfare_win.ogg", "sfx/magic_sparkle.ogg", "notify/chime_crystal_03.ogg"),
        ("sprites/neon/gift_box.bin", "gifs/emotion/excited_stars.gif", "gifs/meme/confetti_blast.gif", "sprites/kawaii/trophy.bin"),
        ("gifs/bg/fireworks_night.gif", "gifs/bg/confetti_party_bg.gif", "", ""),
        (("#FFD700", "#FF4D8D"), ("#FF5E9C", "#FFE66D"), ("#35DCFF", "#00FFA3"), ("#FFB703", "#FFFFFF")),
        "LUCKY DRAW",
    ),
    FamilySpec(
        "games", "game_pet_play", "idle_play", "full",
        "pet,vuot ve,thu cung,meo,cho", 8, 26, False,
        ("loving", "happy", "relaxed", "winking"),
        ("cat_w", "smile_arc", "kissy", "open_laugh"),
        ("mini_cat", "pix_cat", "pix_dog", "toy_ball"),
        ("hearts", "sparkles", "sakura_petals", "bubbles"),
        ("pet_start", "pet_purr", "cat_meow", "dog_bark"),
        ("sfx/heartbeat_love.ogg", "sfx/magic_sparkle.ogg", "sfx/pop_bubble.ogg", "notify/chime_soft_02.ogg"),
        ("eyes/overlays/cat_ears_pink.bin", "gifs/emotion/kiss_blow.gif", "sprites/kawaii/heart.bin", "gifs/emotion/happy_bounce.gif"),
        ("gifs/bg/heart_bokeh_float.gif", "gifs/bg/sakura_falling.gif", "", ""),
        (("#FF77B7", "#FFF3B0"), ("#FFB347", "#FFFFFF"), ("#35DCFF", "#FF77B7"), ("#00FFA3", "#FFD166")),
        "PET ME!",
    ),

    # ==================== HOLIDAYS (6 families x 4 = 24) ====================
    FamilySpec(
        "holiday", "hol_tet_vn", "holiday", "full",
        "tet,li xi,nam moi,hoa mai", 0, 29, True,
        ("happy", "laughing", "loving", "confident"),
        ("open_laugh", "smile_arc", "cat_w", "open_laugh"),
        ("lantern", "neon_star", "pix_cake", "neon_heart"),
        ("fireworks", "sakura_petals", "disco_confetti", "sparkles"),
        ("firework_pop", "holiday_jingle", "ta_da", "emo_happy"),
        ("sfx/fanfare_win.ogg", "sfx/magic_sparkle.ogg", "notify/chime_crystal_02.ogg", "sfx/level_up.ogg"),
        ("gifs/bg/fireworks_night.gif", "gifs/bg/lanterns_floating.gif", "eyes/overlays/crown_mini.bin", "sprites/neon/gift_box.bin"),
        ("gifs/holiday/tet_apricot_blossom.gif", "gifs/holiday/tet_lucky_envelope.gif", "gifs/bg/fireworks_night.gif", "gifs/holiday/new_year_fireworks.gif"),
        (("#FF3B30", "#FFD700"), ("#FFD700", "#FF3B30"), ("#FF77B7", "#FFE66D"), ("#FFB703", "#FFFFFF")),
        "CHUC MUNG NAM MOI",
    ),
    FamilySpec(
        "holiday", "hol_christmas", "holiday", "full",
        "noel,christmas,giang sinh,santa", 0, 29, True,
        ("happy", "loving", "surprised", "winking"),
        ("smile_arc", "open_laugh", "cat_w", "smile_arc"),
        ("christmas_tree", "santa_hat", "pix_santa", "pix_cake"),
        ("snow", "sparkles", "snow", "fireworks"),
        ("holiday_jingle", "ta_da", "emo_happy", "giggle"),
        ("sfx/magic_sparkle.ogg", "notify/chime_crystal_01.ogg", "sfx/fanfare_win.ogg", "notify/chime_soft_01.ogg"),
        ("sprites/neon/gift_box.bin", "eyes/overlays/party_hat.bin", "gifs/meme/confetti_blast.gif", "sprites/kawaii/cake_slice.bin"),
        ("gifs/holiday/christmas_tree_lights.gif", "gifs/holiday/santa_sleigh_snow.gif", "gifs/bg/snowfall_gentle.gif", "gifs/holiday/christmas_tree_lights.gif"),
        (("#FF4D4D", "#00FFA3"), ("#00FFA3", "#FFD700"), ("#FFFFFF", "#FF4D4D"), ("#35DCFF", "#FFE66D")),
        "MERRY XMAS",
    ),
    FamilySpec(
        "holiday", "hol_birthday", "holiday", "full",
        "birthday,sinh nhat,banh kem", 0, 29, True,
        ("laughing", "happy", "loving", "surprised"),
        ("open_laugh", "smile_arc", "kissy", "cat_w"),
        ("birthday_cake", "pix_cake", "neon_star", "neon_heart"),
        ("disco_confetti", "fireworks", "sparkles", "hearts"),
        ("birthday_tune", "ta_da", "firework_pop", "giggle"),
        ("sfx/fanfare_win.ogg", "notify/chime_crystal_03.ogg", "sfx/magic_sparkle.ogg", "sfx/level_up.ogg"),
        ("sprites/kawaii/cake_slice.bin", "eyes/overlays/party_hat.bin", "gifs/meme/confetti_blast.gif", "sprites/neon/gift_box.bin"),
        ("gifs/holiday/birthday_cake_candles.gif", "gifs/bg/confetti_party_bg.gif", "gifs/bg/fireworks_night.gif", ""),
        (("#FF77B7", "#FFD166"), ("#FFD700", "#35DCFF"), ("#FF5E9C", "#FFFFFF"), ("#00FFA3", "#FF77B7")),
        "HAPPY BIRTHDAY",
    ),
    FamilySpec(
        "holiday", "hol_mid_autumn", "holiday", "full",
        "trung thu,den long,mat trang", 0, 28, True,
        ("happy", "loving", "relaxed", "winking"),
        ("smile_arc", "cat_w", "open_laugh", "smile_arc"),
        ("lantern", "neon_moon", "pix_cake", "neon_star"),
        ("stars_drift", "sparkles", "fireworks", "sakura_petals"),
        ("zen_chime", "holiday_jingle", "emo_loving", "giggle"),
        ("notify/chime_crystal_03.ogg", "sfx/magic_sparkle.ogg", "notify/chime_soft_02.ogg", "sfx/fanfare_win.ogg"),
        ("gifs/bg/lanterns_floating.gif", "sprites/kawaii/moon.bin", "sprites/neon/star.bin", "sprites/kawaii/cake_slice.bin"),
        ("gifs/holiday/mid_autumn_lantern.gif", "gifs/bg/lanterns_floating.gif", "gifs/bg/neon_stars.gif", ""),
        (("#FFD166", "#FF595E"), ("#FF9F1C", "#FFF3B0"), ("#FFB703", "#FFFFFF"), ("#7209B7", "#FFD166")),
        "TRUNG THU VUI",
    ),
    FamilySpec(
        "holiday", "hol_halloween", "holiday", "full",
        "halloween,bi ngo,ma,spooky", 0, 28, True,
        ("silly", "shocked", "funny", "cool"),
        ("surprised_o", "wavy_squiggle", "cat_w", "open_laugh"),
        ("pix_ghost", "dizzy_stars", "neon_moon", "lightning"),
        ("embers", "stars_drift", "question_marks", "sparkles"),
        ("peekaboo_boo", "thunder_rumble", "gasp_wow", "emo_silly"),
        ("sfx/thunder_crack.ogg", "sfx/boing_cartoon.ogg", "sfx/laser_zap.ogg", "sfx/magic_sparkle.ogg"),
        ("gifs/meme/ghost_boo.gif", "eyes/overlays/devil_horns.bin", "gifs/emotion/scared_shiver.gif", "sprites/pixel/fire.bin"),
        ("gifs/holiday/halloween_pumpkin_glow.gif", "gifs/bg/lightning_storm.gif", "", ""),
        (("#FF6D00", "#9D4EDD"), ("#9D4EDD", "#FFE66D"), ("#FF5400", "#FFFFFF"), ("#39FF14", "#7209B7")),
        "TRICK OR TREAT",
    ),
    FamilySpec(
        "holiday", "hol_valentine", "holiday", "full",
        "valentine,tinh yeu,14/2,love", 0, 28, True,
        ("loving", "kissy", "embarrassed", "happy"),
        ("kissy", "smile_arc", "cat_w", "kissy"),
        ("neon_heart", "pix_heart", "butterfly", "neon_star"),
        ("hearts", "sakura_petals", "sparkles", "hearts"),
        ("emo_loving", "emo_kissy", "pet_purr", "ta_da"),
        ("sfx/heartbeat_love.ogg", "sfx/magic_sparkle.ogg", "notify/chime_crystal_02.ogg", "sfx/pop_bubble.ogg"),
        ("eyes/overlays/heart_glasses.bin", "gifs/emotion/kiss_blow.gif", "sprites/kawaii/heart.bin", "sprites/neon/heart.bin"),
        ("gifs/holiday/valentine_heart_arrow.gif", "gifs/bg/heart_bokeh_float.gif", "gifs/bg/sakura_falling.gif", ""),
        (("#FF4D8D", "#FFB3C6"), ("#FF77B7", "#FFFFFF"), ("#E63946", "#FFD166"), ("#FF5E9C", "#A8F9FF")),
        "BE MY VALENTINE",
    ),

    # ==================== MUSIC SHOWCASES (4 families x 4 = 16) ====================
    FamilySpec(
        "music", "mus_lofi_study", "music", "full",
        "lofi,nhac,chill,hoc bai", 14, 22, True,
        ("relaxed", "happy", "cool", "sleepy"),
        ("cat_w", "smile_arc", "none", "smile_arc"),
        ("vinyl_disc", "headphones", "coffee_cup", "pix_vinyl"),
        ("music_notes", "steam", "stars_drift", "sakura_petals"),
        ("zen_chime", "groove_beat", "emo_relaxed", "steam_sip"),
        ("notify/chime_soft_01.ogg", "notify/focus_start_02.ogg", "notify/chime_crystal_03.ogg", "notify/goodnight_lullaby_01.ogg"),
        ("sprites/kawaii/headphones.bin", "sprites/neon/music_note.bin", "sprites/kawaii/coffee_cup.bin", "sprites/pixel/headphones.bin"),
        ("gifs/bg/lofi_vinyl_spin.gif", "gifs/bg/rain_drops_window.gif", "gifs/bg/aurora_wave.gif", "gifs/bg/sunset_clouds_drift.gif"),
        (("#B56BFF", "#35DCFF"), ("#FF85A1", "#FFE66D"), ("#4CC9F0", "#A8F9FF"), ("#FFB347", "#FFFFFF")),
        "LOFI BEATS",
    ),
    FamilySpec(
        "music", "mus_edm_rave", "music", "full",
        "edm,dance,nhay,disco,party", 10, 24, True,
        ("cool", "laughing", "happy", "winking"),
        ("open_laugh", "cat_w", "smile_arc", "open_laugh"),
        ("disco_ball", "equalizer", "neon_spotlight", "pix_disco_ball"),
        ("beat_rings", "disco_confetti", "music_notes", "fireworks"),
        ("groove_beat", "emo_cool", "power_up", "firework_pop"),
        ("sfx/laser_zap.ogg", "sfx/level_up.ogg", "sfx/fanfare_win.ogg", "sfx/magic_sparkle.ogg"),
        ("sprites/neon/lightning.bin", "sprites/neon/headphones.bin", "gifs/meme/deal_with_it.gif", "sprites/scifi/music_note.bin"),
        ("gifs/bg/disco_lights.gif", "gifs/bg/equalizer_pulse.gif", "gifs/bg/confetti_party_bg.gif", "gifs/bg/cyber_tunnel.gif"),
        (("#35DCFF", "#FF2E93"), ("#39FF14", "#FF5E9C"), ("#FFD700", "#7209B7"), ("#00FFA3", "#FFFFFF")),
        "DANCE PARTY",
    ),
    FamilySpec(
        "music", "mus_synthwave", "music", "full",
        "synthwave,retro,neon,80s", 9, 23, True,
        ("cool", "confident", "winking", "happy"),
        ("cat_w", "smile_arc", "none", "smile_arc"),
        ("pix_dj_deck", "speaker_sub", "sound_wave", "neon_bolt"),
        ("beat_rings", "stars_drift", "music_notes", "matrix_rain"),
        ("groove_beat", "arcade_beep", "emo_cool", "power_up"),
        ("sfx/laser_zap.ogg", "sfx/whoosh_swipe.ogg", "sfx/radar_ping.ogg", "notify/chime_crystal_01.ogg"),
        ("sprites/scifi/headphones.bin", "sprites/neon/planet.bin", "sprites/pixel/music_note.bin", "sprites/scifi/rocket.bin"),
        ("gifs/bg/cyber_tunnel.gif", "gifs/bg/galaxy_warp.gif", "gifs/bg/neon_stars.gif", "gifs/bg/equalizer_pulse.gif"),
        (("#FF2E93", "#35DCFF"), ("#7209B7", "#FFD166"), ("#00F5D4", "#FF006E"), ("#4CC9F0", "#FFE66D")),
        "SYNTHWAVE",
    ),
    FamilySpec(
        "music", "mus_acoustic", "music", "full",
        "acoustic,guitar,nhe nhang,chill", 10, 22, True,
        ("relaxed", "loving", "happy", "winking"),
        ("smile_arc", "cat_w", "kissy", "smile_arc"),
        ("pix_guitar", "music_note", "equalizer", "butterfly"),
        ("music_notes", "sakura_petals", "sparkles", "hearts"),
        ("zen_chime", "emo_relaxed", "emo_loving", "sigh_relief"),
        ("notify/chime_crystal_02.ogg", "notify/chime_soft_02.ogg", "notify/stretch_bell_01.ogg", "notify/chime_crystal_03.ogg"),
        ("sprites/kawaii/music_note.bin", "sprites/flat/headphones.bin", "sprites/kawaii/coffee_cup.bin", "sprites/neon/heart.bin"),
        ("gifs/bg/campfire_sparks.gif", "gifs/bg/sakura_falling.gif", "gifs/bg/sunset_clouds_drift.gif", "gifs/bg/autumn_leaves.gif"),
        (("#FFB347", "#FFF3B0"), ("#FF77B7", "#FFE66D"), ("#A8F9FF", "#FFD166"), ("#00FFA3", "#FFFFFF")),
        "ACOUSTIC",
    ),
)

_PATHS_ROTATION = (
    ("bob_vertical", "sway_horizontal", "orbit", "figure8"),
    ("pulse_only", "bob_vertical", "beat_sway", "rise_loop"),
    ("sway_horizontal", "orbit", "figure8", "beat_bounce"),
    ("orbit", "bob_vertical", "pulse_only", "sway_horizontal"),
)


def _motion_variant(v: int, context_mode: str) -> list[dict[str, Any]]:
    if context_mode == "listen_quiet":
        plans = [
            [{"t_ms": 0, "pan_deg": 0.0, "tilt_deg": 5.0, "duration_ms": 650, "ease": "min_jerk"}],
            [{"t_ms": 0, "pan_deg": -5.0, "tilt_deg": 4.0, "duration_ms": 700, "ease": "min_jerk"}],
            [{"t_ms": 0, "pan_deg": 5.0, "tilt_deg": 4.0, "duration_ms": 700, "ease": "min_jerk"}],
            [{"t_ms": 0, "pan_deg": 0.0, "tilt_deg": 7.0, "duration_ms": 680, "ease": "min_jerk"}],
        ]
        return plans[v]
    plans = [
        [
            {"t_ms": 0, "pan_deg": -10.0, "tilt_deg": 6.0, "duration_ms": 380, "ease": "ease_out_back"},
            {"t_ms": 1800, "pan_deg": 8.0, "tilt_deg": 3.0, "duration_ms": 420, "ease": "min_jerk"},
            {"t_ms": 3600, "pan_deg": 0.0, "tilt_deg": 0.0, "duration_ms": 380, "ease": "min_jerk"},
        ],
        [
            {"t_ms": 0, "pan_deg": 12.0, "tilt_deg": -4.0, "duration_ms": 360, "ease": "spring_damped"},
            {"t_ms": 2000, "pan_deg": -12.0, "tilt_deg": 7.0, "duration_ms": 400, "ease": "ease_out_back"},
            {"t_ms": 4000, "pan_deg": 0.0, "tilt_deg": 2.0, "duration_ms": 360, "ease": "min_jerk"},
        ],
        [
            {"t_ms": 0, "pan_deg": 0.0, "tilt_deg": 10.0, "duration_ms": 340, "ease": "ease_out_back"},
            {"t_ms": 1600, "pan_deg": -14.0, "tilt_deg": -3.0, "duration_ms": 380, "ease": "min_jerk"},
            {"t_ms": 3400, "pan_deg": 10.0, "tilt_deg": 4.0, "duration_ms": 380, "ease": "min_jerk"},
        ],
        [
            {"t_ms": 0, "pan_deg": 8.0, "tilt_deg": 8.0, "duration_ms": 420, "ease": "spring_damped"},
            {"t_ms": 2200, "pan_deg": -8.0, "tilt_deg": -5.0, "duration_ms": 440, "ease": "min_jerk"},
            {"t_ms": 4400, "pan_deg": 0.0, "tilt_deg": 0.0, "duration_ms": 380, "ease": "min_jerk"},
        ],
    ]
    return plans[v]


def generate_scenarios_library(
    scenarios_dir: Path,
    bundle_dir: Path,
    force: bool = False,
) -> dict[str, Any]:
    """Generates 54 scenario families x 4 variants = 216 validated .deskbot.json files."""
    catalog_path = Path(__file__).resolve().parents[3] / "scenarios/catalog.library50.json"
    if scenarios_dir.resolve() == catalog_path.parent and catalog_path.exists():
        catalog=json.loads(catalog_path.read_text())
        if catalog.get("status")=="active":
            # Production scenes are authored; the old variant generator cannot overwrite them.
            return {"created":0,"skipped":50,"total_generated":50,"profile":"library50"}
    codec = load_scenario_codec()
    created = 0
    skipped = 0
    per_subdir: dict[str, int] = {}

    for fam in FAMILIES:
        assert len(fam.family) <= 23, f"Family name too long (>23): {fam.family}"
        assert len(fam.tags) <= 31, f"Tags too long (>31): {fam.tags}"
        assert len(fam.badge_text) <= 31, f"Badge text too long (>31): {fam.badge_text}"

        out_sub = scenarios_dir / fam.subdir
        out_sub.mkdir(parents=True, exist_ok=True)

        for v in range(4):
            sc_name = f"{fam.family}__v{v + 1}"
            assert len(sc_name) <= 31, f"Scenario name too long (>31): {sc_name}"

            dst = out_sub / f"{sc_name}.deskbot.json"
            if not force and dst.is_file() and dst.stat().st_size > 100:
                skipped += 1
                per_subdir[fam.subdir] = per_subdir.get(fam.subdir, 0) + 1
                continue

            emo_main = fam.emotions[v]
            emo_alt = fam.emotions[(v + 1) % 4]
            emo_end = fam.emotions[(v + 2) % 4]
            mouth_main = fam.mouths[v]
            icon_main = fam.icons[v]
            part_main = fam.particles[v]
            cue_main = fam.cues[v]
            aud_asset = fam.audio_assets[v]
            media_fg = fam.media_assets[v]
            media_bg = fam.bg_media_assets[v]
            col_pri, col_acc = fam.colors[v]

            # Strict byte-budget & SD file existence validation
            if media_fg:
                assert len(media_fg) <= 31, f"{sc_name}: media_asset '{media_fg}' exceeds 31 chars"
                assert (bundle_dir / "media" / media_fg).is_file(), f"{sc_name}: missing media {media_fg}"
            if media_bg:
                assert len(media_bg) <= 39, f"{sc_name}: bg_media_asset '{media_bg}' exceeds 39 chars"
                assert (bundle_dir / "media" / media_bg).is_file(), f"{sc_name}: missing bg media {media_bg}"
            if aud_asset:
                assert len(aud_asset) <= 31, f"{sc_name}: audio asset '{aud_asset}' exceeds 31 chars"
                assert (bundle_dir / "sounds" / aud_asset).is_file(), f"{sc_name}: missing sound {aud_asset}"

            dur_ms = (4800 + v * 450) if fam.context_mode == "talk_overlay" else (5500 if fam.context_mode == "listen_quiet" else (6500 + v * 500))

            eye_keys: list[dict[str, Any]] = [
                {
                    "t_ms": 0,
                    "emotion": emo_main,
                    "override_gaze": (v == 1),
                    "gaze_x": -0.22 if v == 1 else 0.0,
                    "gaze_y": -0.10 if v == 1 else 0.0,
                    "follow_prop_idx": 0 if (icon_main != "none" and v == 2) else -1,
                    "use_mouth_override": mouth_main != "none",
                    "mouth_override": mouth_main,
                },
                {
                    "t_ms": 1700 + v * 250,
                    "emotion": emo_alt,
                    "override_gaze": (v == 3),
                    "gaze_x": 0.24 if v == 3 else 0.0,
                    "gaze_y": 0.12 if v == 3 else 0.0,
                    "follow_prop_idx": -1,
                    "use_mouth_override": fam.mouths[(v + 1) % 4] != "none",
                    "mouth_override": fam.mouths[(v + 1) % 4],
                },
            ]
            if v in (1, 3):
                eye_keys.append({
                    "t_ms": dur_ms - 1400,
                    "emotion": emo_end,
                    "override_gaze": False,
                    "gaze_x": 0.0,
                    "gaze_y": 0.0,
                    "follow_prop_idx": -1,
                    "use_mouth_override": mouth_main != "none",
                    "mouth_override": mouth_main,
                })

            props: list[dict[str, Any]] = []
            if icon_main != "none":
                cx_opts = (356.0, 112.0, 352.0, 233.0)
                cy_opts = (118.0, 126.0, 336.0, 96.0)
                props.append({
                    "icon": icon_main,
                    "foreground": (v != 2),
                    "color_hex": col_pri,
                    "accent_hex": col_acc,
                    "path": _PATHS_ROTATION[v][v % 4],
                    "cx": cx_opts[v],
                    "cy": cy_opts[v],
                    "amp_x": 10.0 + v * 3.0,
                    "amp_y": 8.0 + v * 2.0,
                    "freq_hz": round(0.45 + 0.15 * v, 2),
                    "phase": round(0.4 * v, 2),
                    "scale": round(0.90 + 0.10 * (v % 3), 2),
                    "start_ms": 0,
                    "end_ms": 0,
                })
                if v >= 2 and fam.icons[(v + 1) % 4] != "none":
                    props.append({
                        "icon": fam.icons[(v + 1) % 4],
                        "foreground": False,
                        "color_hex": col_acc,
                        "accent_hex": col_pri,
                        "path": _PATHS_ROTATION[(v + 1) % 4][v],
                        "cx": 116.0 if v == 2 else 350.0,
                        "cy": 334.0 if v == 2 else 342.0,
                        "amp_x": 8.0,
                        "amp_y": 6.0,
                        "freq_hz": 0.5,
                        "phase": 1.2,
                        "scale": 0.85,
                        "start_ms": 200,
                        "end_ms": 0,
                    })

            emitters: list[dict[str, Any]] = []
            if part_main != "none":
                emitters.append({
                    "type": part_main,
                    "count": 6 if fam.context_mode != "full" else (8 + (v % 3) * 2),
                    "color_hex": col_pri,
                    "accent_hex": col_acc,
                    "origin_x": 233.0,
                    "origin_y": 110.0 if part_main not in ("steam", "bubbles", "embers") else 340.0,
                    "spread_x": 160.0,
                    "speed_y": 54.0,
                    "attach_prop_idx": -1,
                })

            audio_keys: list[dict[str, Any]] = []
            if fam.context_mode != "listen_quiet" and cue_main != "none":
                vol = 60 if fam.context_mode == "talk_overlay" else 82
                audio_keys.append({
                    "t_ms": 120 if v % 2 == 0 else 450,
                    "cue": cue_main,
                    "volume_pct": vol,
                    "pitch_semitones": (-2, 0, 2, -1)[v],
                    "asset": aud_asset,
                })

            sc: dict[str, Any] = {
                "schema_version": 3,
                "name": sc_name,
                "family": fam.family,
                "category": fam.category,
                "context_mode": fam.context_mode,
                "duration_ms": dur_ms,
                "loop": fam.loop,
                "priority": fam.priority,
                "idle_weight": fam.idle_weight,
                "show_weather_badge": bool(fam.badge_text),
                "badge_text": fam.badge_text,
                "tags": fam.tags,
                "eye_keys": eye_keys,
                "motion_keys": _motion_variant(v, fam.context_mode),
                "props": props,
                "emitters": emitters,
                "audio_keys": audio_keys,
            }
            if media_fg:
                sc["media_asset"] = media_fg
                sc["media_placement"] = "top" if fam.context_mode == "talk_overlay" else ("top" if v % 2 == 0 else "bottom")
            if media_bg:
                sc["bg_media_asset"] = media_bg
                sc["bg_media_opacity"] = 145 if fam.context_mode == "talk_overlay" else 175

            # Immediate binary round-trip verification before touching disk
            raw_dbs = codec.encode_dbs(sc, version=codec.DBS_VERSION)
            dec = codec.decode_dbs(raw_dbs)
            assert dec["name"] == sc_name, f"Decoded name mismatch: {dec['name']} vs {sc_name}"
            assert dec.get("family") == fam.family, f"Decoded family mismatch: {dec.get('family')} vs {fam.family}"
            if media_fg:
                assert dec.get("media_asset") == media_fg
            if media_bg:
                assert dec.get("bg_media_asset") == media_bg

            tmp = dst.with_name(f".{dst.stem}.tmp.json")
            try:
                tmp.write_text(json.dumps(sc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
                os.replace(tmp, dst)
            finally:
                if tmp.exists():
                    tmp.unlink(missing_ok=True)
            created += 1
            per_subdir[fam.subdir] = per_subdir.get(fam.subdir, 0) + 1

    return {
        "families": len(FAMILIES),
        "created": created,
        "skipped": skipped,
        "total_generated": created + skipped,
        "breakdown": per_subdir,
    }
