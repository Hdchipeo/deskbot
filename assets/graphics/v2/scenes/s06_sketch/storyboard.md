# Storyboard — `s06_sketch` (Art Studio / Vẽ tranh)

- **Pilot Anchor:** `stage_25d_rev4/art_studio_rev4.json` (`art_l2` `192×158`, `art_l3` `100×136`, dual-layer Rev.4 approved)
- **Duration:** `4800 ms`
- **Clock / FPS:** `scene_monotonic_ms`, master `30 fps`, device `~12 fps`
- **Interrupt:** `voice_preempts_scene`
- **Story (4 Beats):** Liếc xuống trái → giá vẽ xuất hiện, tay cọ vẽ 2 nét tiếp xúc thật → dừng lại ngắm nghía → xoay giá vẽ khoe tranh mặt trời/sóng/trái tim!

| Time (ms) | Beat | Eyes (L1) | Prop (L2/L3) | Pan/Tilt (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–750 | Anticipation | Glance down-left `(-0.38, 0.34)` | `rig_easel_canvas` enters `[206, 328]` | Tilt slight left `(-0.18, -0.10)` | `fx_whoosh_soft` |
| 750–2650 | Action (Paint) | Focused tracking strokes | `p044` brush + hand `[261, 220]` 2 contact strokes | Subtle rhythmic track | `fx_palette_dab`, `fx_brush_stroke` ×2 |
| 2650–4250 | Twist / Reveal | Warm smile, eyes widen slightly | Brush exits; easel swivels to reveal painted art | Proud tiny nod `(0.0, 0.06)` | `fx_easel_turn`, `fx_nemo_sparkle`, `fx_nemo_happy` |
| 4250–4800 | Settle / Exit | Blink back neutral | Easel fades/withdraws (`400 ms`) | Return `(0.0, 0.0)` | silence |
