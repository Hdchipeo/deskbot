# Storyboard — `s02_drink_water` (Uống nước, P5-B.1)

- **Revision:** `P5-B.1` (`review_required`)
- **Duration:** `3600 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Ly thủy tinh rỗng **miệng mở trong suốt**, tay robot bám **mặt ngoài thành ly** (`0.000` trượt), mực nước luôn **giữ phương ngang theo trọng lực** và giảm mức rõ ràng sau `gulp`. Foley thủy tinh riêng (`fx_glass_lift` / `fx_glass_set`) + `fx_water_slosh` / `fx_gulp`.

| Time (ms) | Beat | Eyes (L1) | Props (L2) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–600 | Look | Curious glance down | Hollow glass lifts cleanly | `p=0.04, t=-0.12` | `fx_glass_lift` |
| 600–1850 | Tilt & Gulp | Happy sip squint | Tilts `26°`; gravity-horizontal water drains `78% → 38%` | `p=0.00, t=+0.12` | `fx_water_slosh`, `fx_gulp` |
| 1850–2700 | Cheers | Bright smile | Upright mini-toast lift | `p=+0.06, t=+0.04` | `fx_nemo_happy` |
| 2700–3600 | Set Down | Soft blink neutral | Controlled set-down & fade | `p=0.00, t=0.00` | `fx_glass_set` |
