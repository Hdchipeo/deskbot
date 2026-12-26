#!/usr/bin/env python3
"""Author Deskbot Babble TTS scripts against the active 50-scene cue registry.

Only writes voice preparation files and an offline review. Never changes runtime,
scenario source, SD bundle, cloud, voice settings, or existing audio.
"""
from __future__ import annotations

import csv
import hashlib
import html
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DEST = ROOT / "assets/voice/deskbabble_v1"
REVIEW = ROOT / "scenarios/dist/voice_review_v1"
FISH_URL = "https://fish.audio/app/text-to-speech/?modelId=a32d9b151ae044bf9b3472367bc8af7f"
# Event, words to synthesize, delivery direction, maximum clip length in ms.
# These are proposed timing budgets, not measured TTS durations.
LINES = {
    "greet_hello__v1": [("wave.begin", "Bello! Pata kiki, amigo!", "cheerful, playful", 3000)],
    "say_goodbye__v1": [("wave.begin", "Babai! Tiki toma, a presto!", "warm, cheerful", 3000)],
    "agree_yes__v1": [("like.hold", "Si si! Toma tiki!", "bright, confident", 2700)],
    "disagree_no__v1": [("refuse.right", "No no... piki poko.", "gentle, hesitant", 3000)],
    "listen_attentive__v1": [],
    "think_deep__v1": [("think.look", "Hmm... tika, taka... aha?", "thoughtful, curious", 3100)],
    "curious_ask__v1": [("question.look", "Eh? Kiki toma? Paka?", "curious, rising intonation", 2900)],
    "explain_search__v1": [("search.start", "Dove, dove... tiki trova!", "focused, then pleased", 3000)],
    "explain_tech__v1": [("explain.step1", "Primo tiki. Poi taka!", "clear, lightly confident", 3000)],
    "eureka_idea__v1": [("bulb.appear", "Aha! Luma kiki, bella idea!", "excited", 3100)],
    "comfort_empathy__v1": [("comfort.attend", "Oh... piano, piccolo. Toma.", "soft, reassuring", 3000)],
    "motivate_cheer__v1": [("cheer.prepare", "Dai dai! Pata kiki, bravo!", "encouraging, bouncy", 3200)],
    "tell_joke__v1": [("joke.setup", "Pota... potato? Banana moustache!", "mischievous, teasing", 3100)],
    "celebrate_win__v1": [("clap.open", "Bravissimo! Pata pata, yippee!", "delighted, celebrating", 3200)],
    "apologize_oops__v1": [("sorry.bow", "Oopsy... scusi, amiko.", "apologetic, small voice", 2700)],
    "morning_wakeup__v1": [("eyes.open", "Aaah... bello giorno, tiki!", "sleepy, then brighter", 2900)],
    "drink_water__v1": [("cup.lift", "Aqua tiki! Glu glu... ah!", "inviting, relieved", 3600)],
    "stretch_break__v1": [("stretch.left", "Lungo tiki... lungo taka!", "stretching, unhurried", 3500)],
    "pomodoro_focus__v1": [("prepare", "Foko, foko... tiki shh.", "quiet, focused", 2800)],
    "battery_charge__v1": [("charge.detect", "Bzz... energo tiki! Ahh.", "relieved, contented", 3100)],
    "weather_rainy__v1": [("rain.notice", "Plip plop! Ombra, ombrello!", "surprised, then relieved", 3200)],
    "weather_sunny__v1": [("sun.notice", "Sole sole! Fiu... fresco!", "warm, playful, relieved", 3200)],
    "game_coin_flip__v1": [("coin.prepare", "Upa tiki... hop!", "anticipating, playful", 2100),
                           ("coin.catch", "Ta-da! Koini!", "pleased, quick", 1700)],
    "game_dice_roll__v1": [("dice.shake", "Raka raka... rolla!", "playful, suspenseful", 2200),
                           ("dice.land", "Ta-da!", "surprised, quick", 1700)],
    "game_rps_play__v1": [("prepare", "Ki, ka, po!", "rhythmic, crisp, quick", 1550),
                          ("rps.reveal", "Ta-daaa!", "playful reveal", 1500)],
    "game_peekaboo__v1": [("peek.cover", "Dove kiki...?", "hushed, teasing", 2100),
                          ("peek.reveal", "Bello! Buu!", "bright, surprising", 1600)],
    "game_pet_play__v1": [("pet.enter", "Bello, piccolo! Vieni tiki!", "friendly, coaxing", 3300)],
    "emo_love_mode__v1": [("kiss.release", "Muah! Toma, amore.", "affectionate, gentle", 1800)],
    "emo_cool_swagger__v1": [("glasses.adjust", "Oho... bella figura, tiki!", "laid back, cheeky", 3400)],
    "emo_scared_spook__v1": [("scare.react", "Eep! ... Ah, piki poko.", "startled, then reassured", 3500)],
    "emo_silly_goof__v1": [("silly.point_eye", "Nya nya! Tiki winko!", "mischievous, teasing", 3000)],
    "mus_lofi_study__v1": [("bar", "Mmm... luma lofi.", "soft, relaxed", 2400)],
    "mus_acoustic__v1": [("prepare", "Dingi danga, bella chitarra!", "musical, lightly playful", 2600)],
    "mus_edm_rave__v1": [("prepare", "Duma duma! Tiki drop!", "energetic, crisp", 2500)],
    "mus_synthwave__v1": [("prepare", "Novi neon... luma tiki!", "dreamy, rhythmic", 2700)],
    "hol_tet_vn__v1": [("tet.greet", "Bello Tet! Lixi tiki, fortuna!", "festive, warm", 3400)],
    "hol_mid_autumn__v1": [("lantern.lift", "Luma luna! Tiki lanterna!", "wondering, delighted", 3300)],
    "hol_christmas__v1": [("gift.open", "Oho! Regalo, bella sorpresa!", "surprised, delighted", 3400)],
    "hol_halloween__v1": [("pumpkin.show", "Buu! Zuka tiki... ghosto!", "spooky but playful", 3300)],
    "pixel_pet_parade": [("parade.farewell", "Babai, piccoli!", "gentle, friendly", 1500)],
    "act_breakfast": [("cup.lift", "Bello mattina! Toma te tiki.", "sleepy, warming up", 3400),
                      ("tea.sip", "Mmm... te caldo, piano.", "contented, unhurried", 3100),
                      ("bread.take", "Pani piki! Toma toma.", "eager, playful", 2800),
                      ("tea.resip", "Glu glu... bella vita.", "relaxed, contented", 2900),
                      ("content", "Ahh... pancia felice!", "satisfied, soft", 1900)],
    "act_bartender": [("bottle.lift", "Bello! Tiki mixo, pronto?", "confident, welcoming", 2900),
                      ("bottle.adjust", "Piki poco... goccia goccia.", "focused, careful", 3000),
                      ("pour.second", "Mika maka, mela papaya!", "playful, rhythmic", 2900),
                      ("glass.offer", "Ta-da! Toma fresco, amiko!", "proud, inviting", 3100)],
    "act_fishing": [("cast.release", "Hopa! Peski, dove tiki?", "hopeful, playful", 2800),
                    ("float.wait", "Shh... piano, peski peski.", "hushed, patient", 3000),
                    ("line.tension", "Oh! Tira tiki, tira taka!", "excited, effortful", 3300),
                    ("fish.rise", "Oho! Piccolo peski!", "surprised, delighted", 2800),
                    ("fish.release", "Vai vai... babai, peski!", "gentle, affectionate", 2800)],
    "act_camping": [("hands.rub", "Brr... mani tiki, caldo!", "chilly, hopeful", 2800),
                    ("fire.light", "Fua! Luma fuoco!", "excited, brief", 2200),
                    ("hands.warm", "Ahh... bella caldina.", "relieved, relaxed", 2900),
                    ("skewer.turn", "Rosta rosta... piki paprika!", "focused, playful", 3000),
                    ("food.offer", "Mmm! Toma, amiko!", "pleased, inviting", 2800)],
    "act_gaming": [("game.play", "Tiki turbo! Pata pata!", "excited, rhythmic", 2800),
                   ("game.dodge.left", "Sinistra! Hopa tiki!", "quick, alert", 2400),
                   ("caught.look", "Eh...? Io? Piki innocento.", "caught, sheepish", 3200),
                   ("game.win", "Yippee! Tiki campione!", "triumphant, joyful", 2900)],
    "act_read_work": [("book.read", "Hmm... libro tiki, pagina.", "thoughtful, soft", 2600),
                      ("paper.read", "Mika nota... aha, capito!", "considering, then pleased", 3100),
                      ("keyboard.enter", "Taka taka, koda kiki!", "focused, rhythmic", 2800),
                      ("result.review", "Oho... fatto bene, tiki.", "satisfied, gentle", 3000)],
    "act_painting": [("brush.touch", "Piki pennello... blu tiki!", "careful, curious", 2900),
                     ("stroke.mountain", "Monta maka, luma stella.", "dreamy, lightly musical", 3000),
                     ("artwork.watch", "Hmm... manca piki cosa?", "thoughtful, curious", 2800),
                     ("artwork.reveal", "Ta-daaa! Bella pittura!", "proud, delighted", 3000)],
    "act_sleep_poke": [("sleep.begin", "Mmm... nanna tiki.", "sleepy, fading softly", 2400),
                       ("poke.wake", "Eh?! Chi tiki?!", "sleepy, startled", 2000),
                       ("protest.hold", "Poki poki... piano, amiko.", "mildly grumpy, gentle", 3200),
                       ("eyes.rub", "Uffa... occhi piki poko.", "drowsy, small voice", 2800),
                       ("sleep.resume", "Nanna... babai.", "sleepy, fading softly", 2500)],
    "act_birthday": [("cake.raise", "Oho! Torta tiki, festa!", "warm, celebratory", 3100),
                     ("blow.prepare", "Desi desi... bella stella.", "hushed, wishful", 3200),
                     ("blow.begin", "Fuuu...", "gentle blowing breath, unvoiced", 2200),
                     ("happy", "Yippee! Festa, amiko!", "joyful, celebratory", 3000),
                     ("cake.offer", "Toma torta! Piki porzione.", "warm, inviting", 3000)],
    "act_magic": [("wand.arc.start", "Mika maka... luma leviosa!", "mysterious, building excitement", 3200),
                  ("balloon.appear", "Oho! Balla ballooni!", "wondering, delighted", 3000),
                  ("pop.react", "Eep! ... Dove ballooni?", "startled, then puzzled", 2200),
                  ("star.reveal", "Ta-daaa! Stellina tiki!", "proud, sparkling delight", 3000)],
}


def main() -> None:
    catalog_path = ROOT / "scenarios/catalog.library50.json"
    catalog = json.loads(catalog_path.read_text())
    assert set(LINES) == {e["canonical_id"] for e in catalog["entries"]}
    DEST.mkdir(parents=True, exist_ok=True); REVIEW.mkdir(parents=True, exist_ok=True)
    scenes, clips = [], []
    for entry in catalog["entries"]:
        name = entry["canonical_id"]
        source = json.loads((ROOT / entry["source"]).read_text())
        events = {c["event"]: c["at_ms"] for c in source["servo_plan"]["cues"]}
        if name == "pixel_pet_parade": events["parade.farewell"] = 6300
        scene_clips = []
        for i, (event, text, style, budget) in enumerate(LINES[name], 1):
            assert event in events, (name, event)
            at = events[event]
            allowed = min(budget, source["duration_ms"]-at-200)
            if i < len(LINES[name]):
                allowed = min(allowed, events[LINES[name][i][0]]-at-150)
            assert allowed >= 600, (name, event, allowed)
            stem = f"{name}__{i:02d}"
            line = {"clip_id": stem, "scene_id": name, "scene_title": entry["title"],
                    "cue_event": event, "planned_start_ms": at, "max_duration_ms": allowed,
                    "text_plain": text, "direction": style, "text_tagged": f"[{style}] {text}",
                    "expected_source_filename": stem+".wav", "preferred_source_format": "wav",
                    "dbs_asset": f"voice/v{entry['order']:02d}_{i:02d}.ogg",
                    "expected_sd_relative_path": f"sounds/voice/v{entry['order']:02d}_{i:02d}.ogg",
                    "status": "script_ready_audio_not_imported", "measured_duration_ms": None}
            assert len(line["text_tagged"]) <= 500
            assert len(line["dbs_asset"].encode("ascii")) < 32
            scene_clips.append(line); clips.append(line)
        scenes.append({"canonical_id": name, "title": entry["title"],
                       "duration_ms": source["duration_ms"], "loop": source["loop"],
                       "context_mode": entry["context_mode"], "clips": scene_clips,
                       "play_scope": "silent_quiet_listen" if not scene_clips else "intro_once" if source["loop"] else "once_per_explicit_play",
                       "suppress_if": ["Listening", "assistant_TTS_active", "user_speech_active"],
                       "min_retrigger_interval_ms": 60000,
                       "notes": "Không phát tiếng để bảo toàn Quiet-Listen." if not scene_clips else
                                "Parade im lặng tới đoạn vẫy tay cuối; chỉ cue đồ họa, không thêm chuyển động cổ." if name == "pixel_pet_parade" else
                                "Cảnh loop chỉ phát lời ở lượt đầu, không nói lại mỗi vòng." if source["loop"] else "",
                       })
        assert len(scene_clips) <= 8
        for left, right in zip(scene_clips, scene_clips[1:]):
            assert left["planned_start_ms"] + left["max_duration_ms"] <= right["planned_start_ms"]-150
    assert len({line["clip_id"] for line in clips}) == len(clips)
    manifest = {"schema": "deskbot.voice-script.v1", "pack_id": "deskbabble_v1",
                "status": "TTS_scripts_ready_not_runtime_integrated", "voice_reference_url": FISH_URL,
                "voice_reference_id": "a32d9b151ae044bf9b3472367bc8af7f",
                "observed_fish_model": "Fish Audio Drama 3 Creative", "observed_speed": 1, "observed_volume": 0,
                "catalog_sha256": hashlib.sha256(catalog_path.read_bytes()).hexdigest(),
                "rig_registry_version": catalog["rig_registry_version"], "rig_registry_sha256": catalog["rig_registry_sha256"],
                "scene_count": len(scenes), "clip_count": len(clips),
                "duration_policy": "Budgets only; measure downloaded takes and listen before assigning runtime cues. Never compress servo timeline.",
                "scenes": scenes}
    (DEST/"voice-scripts.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False)+"\n")
    fields = list(clips[0])
    with (DEST/"voice-scripts.csv").open("w", newline="", encoding="utf-8-sig") as f:
        writer = csv.DictWriter(f, fieldnames=fields); writer.writeheader(); writer.writerows(clips)
    for tagged in (False, True):
        parts = [f"Deskbot Babble v1 — {len(scenes)} cảnh / {len(clips)} clip. Tạo MỖI CLIP riêng; không dán cả file vào Fish.",
                 "Các tiêu đề/tên file/mốc thời gian KHÔNG phải nội dung để đọc.\n"]
        for scene in scenes:
            parts.append(f"=== {scene['canonical_id']} | {scene['title']} ===")
            if not scene["clips"]: parts.append("IM LẶNG — không tạo TTS cho Quiet-Listen.")
            for line in scene["clips"]:
                parts.extend([f"FILE: {line['expected_source_filename']} | cue {line['cue_event']} @ {line['planned_start_ms']/1000:g}s | tối đa {line['max_duration_ms']/1000:g}s",
                              line["text_tagged" if tagged else "text_plain"], ""])
        (DEST/("fish-tagged.txt" if tagged else "fish-plain.txt")).write_text("\n".join(parts)+"\n")
    cards = []
    for scene in scenes:
        body = ""
        for line in scene["clips"]:
            body += f"<div class='clip'><code>{html.escape(line['expected_source_filename'])}</code><p>{html.escape(line['cue_event'])} · {line['planned_start_ms']/1000:g}s · ≤{line['max_duration_ms']/1000:g}s</p>"
            body += f"<label>Plain<textarea readonly>{html.escape(line['text_plain'])}</textarea></label><button data-copy>Copy plain</button>"
            body += f"<label>Drama 3 / S2+ direction<textarea readonly>{html.escape(line['text_tagged'])}</textarea></label><button data-copy>Copy tagged</button><p>{html.escape(line['direction'])}</p></div>"
        cards.append(f"<article data-search='{html.escape(scene['canonical_id']+' '+scene['title'], quote=True)}'><h2>{html.escape(scene['title'])}</h2><code>{scene['canonical_id']}</code><p>{scene['duration_ms']/1000:g}s · {scene['play_scope']}</p><p>{html.escape(scene['notes'])}</p>{body}</article>")
    page = """<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width"><title>Deskbot Babble — bộ lời TTS 50 cảnh</title><style>body{font:16px system-ui;background:#0e1420;color:#e9f5ff;max-width:1150px;margin:30px auto;padding:0 20px}a{color:#8eeaff}h2{font-size:20px}p{color:#b8cadd}article{border:1px solid #324557;padding:20px;border-radius:14px;margin:18px 0}.clip{background:#172332;padding:15px;margin-top:15px}code{color:#83e8c0;overflow-wrap:anywhere}textarea{display:block;box-sizing:border-box;width:100%;height:68px;background:#08101a;color:#fff;border:1px solid #456;padding:10px;margin:8px 0}button,input{padding:10px;border-radius:8px}label{display:block;margin-top:12px}button{margin-bottom:10px;cursor:pointer}input{width:80%;max-width:500px}</style><h1>Deskbot Babble — lời TTS cho 50 cảnh</h1><p>Voice reference: <a href="""+f'"{FISH_URL}"'+""">Fish Audio Minion</a>. Tạo từng clip riêng, đọc tên file và timing ngoài ô TTS. Có bản plain và tagged; timing là ngân sách đề xuất, chưa đo audio. Quiet-Listen im lặng, loop chỉ nói ở lượt đầu.</p><p>Đã thử 1 câu trên Fish và có 2 preview ~3s; Download yêu cầu nâng cấp. Bộ này chưa chứa audio TTS và chưa gắn vào firmware/SD. Mẫu reference chỉ đo tín hiệu; phiên này không nghe trực tiếp.</p><p><a href="reference-analysis.png">Đồ thị tín hiệu reference</a></p><input id="q" placeholder="Tìm cảnh / ID…"><span id="copy-status" role="status"></span>"""+"".join(cards)+"""<script>document.getElementById('q').oninput=e=>{let q=e.target.value.toLowerCase();document.querySelectorAll('article').forEach(a=>a.hidden=!a.dataset.search.toLowerCase().includes(q))};document.querySelectorAll('[data-copy]').forEach(b=>b.onclick=async()=>{let t=b.previousElementSibling.querySelector('textarea');t.focus();t.select();try{await navigator.clipboard.writeText(t.value);b.textContent='Đã copy'}catch{document.getElementById('copy-status').textContent='Đã chọn câu; nhấn Cmd+C để copy.'}})</script></html>"""
    (REVIEW/"index.html").write_text(page)
    validation = {"scene_count": len(scenes), "audible_scenes": sum(bool(s['clips']) for s in scenes),
                  "silent_scenes": [s['canonical_id'] for s in scenes if not s['clips']],
                  "clip_count": len(clips), "all_scene_ids_match_catalog": True,
                  "all_servo_cue_events_match_registry": True,
                  "visual_only_proposed_cues": [{"scene": "pixel_pet_parade", "event": "parade.farewell", "at_ms": 6300}],
                  "all_cues_fit_scene_and_do_not_overlap": True, "all_texts_under_500_characters": True,
                  "all_dbs_asset_paths_fit_32_byte_field": True,
                  "audio_imported": False, "runtime_modified": False, "sd_bundle_modified": False,
                  "deployed": False, "direct_listening_available": False}
    (DEST/"validation.json").write_text(json.dumps(validation, indent=2)+"\n")
    print(json.dumps(validation))


if __name__ == "__main__":
    main()
