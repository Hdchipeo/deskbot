# Storyboard — `s02_drink_water` (Uống nước)

- **Target Batch:** `P5-B` (canary new scene)
- **Duration:** `3600 ms`
- **Clock / FPS:** `scene_monotonic_ms`, master `30 fps`, device `~12 fps`
- **Interrupt:** `voice_preempts_scene`
- **Story (4 Beats):** Khát nước nhìn xuống ly trong → nâng ly nghiêng mượt, mặt nước giữ ngang thật → uống một ngụm sảng khoái → nhấc ly "cheers" chào Bro rồi hạ gọn!

| Time (ms) | Beat | Eyes (L1) | Prop (L2) | Pan/Tilt (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–600 | Anticipation | Look down slightly thirsty | `p002` water glass enters `[246, 316]` | Small chin dip `(-0.12)` | `fx_ceramic_lift` |
| 600–1950 | Action (Drink) | Eyes widen happily then sip squint | Glass tilts; `rig_cup_liquid` meniscus stays horizontal & drains | Slight tilt back `(0.0, 0.12)` | `fx_water_slosh`, `fx_gulp` |
| 1950–2850 | Twist / Cheers | Bright happy smile | Tiny playful glass lift toast toward viewer | Happy nod `(0.06, 0.04)` | `fx_nemo_happy` |
| 2850–3600 | Settle / Exit | Soft blink neutral | Glass sets down & fades (`320 ms`) | Return `(0.0, 0.0)` | `fx_ceramic_set` |
