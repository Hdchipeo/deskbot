# Storyboard — `s17_workout` (Tập thể dục, P5-B.1 Final)

- **Revision:** `P5-B.1 Final` (`approved` sau QA)
- **Duration:** `4400 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** **Chỉ dùng MỘT tay robot nắm đúng giữa thanh tạ đôi cân bằng** (`W_Center` tại `(0,0,0)`), bỏ hoàn toàn tay thứ hai. Nhịp nâng–giữ–hạ nặng tay rõ rệt (`z: -0.44 → -0.54 dip → +0.46 giữ rung nhẹ → -0.44 hạ`), đồng bộ mắt, servo và Foley.

| Time (ms) | Beat | Eyes (L1) | Props (L2) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–900 | Grip & Lock | Focused narrow lock down `(0.0, 0.28)` | Single centered hand grips balanced dumbbell low (`z=-0.44`) | `p=0.00, t=-0.14` | `fx_weight_grip` (580 ms) |
| 950–2250 | Dip & Heavy Press | Straining focus following bar `(0.0, 0.22→0.02)` | Anticipation dip (`-0.54`) → weighty press (`+0.46`) | `p=0.00, t=+0.16` | `fx_nemo_effort` (1550 ms) |
| 2300–2850 | Isometric Hold | Focused locked on peak | Balanced top hold with micro-tremor (`±0.016`) | `p=0.00, t=+0.16` | silence |
| 2900–3600 | Weighted Lower | Relief & proud smile | Damped gravity descent (`z=-0.44` touchdown @ 3300 ms) | `p=0.00, t=-0.08` | `fx_weight_thump` (3300 ms), `fx_nemo_happy` (3580 ms) |
| 3600–4400 | Settle | Soft blink neutral | Dumbbell exits cleanly | `p=0.00, t=0.00` | silence |
