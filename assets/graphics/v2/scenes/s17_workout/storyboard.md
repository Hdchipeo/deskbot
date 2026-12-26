# Storyboard — `s17_workout` (Tập thể dục, P5-B.1)

- **Revision:** `P5-B.1` (`review_required`)
- **Duration:** `4400 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Tăng biên độ nâng/hạ gần gấp đôi (`z: -0.42 → -0.52 dip → +0.44 gồng → -0.42 hạ`), rõ nhịp **gồng – giữ rung nhẹ – hạ có trọng lượng**, đồng bộ mắt/servo/Foley.

| Time (ms) | Beat | Eyes (L1) | Props (L2) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–750 | Grip & Lock | Focused narrow lock down | Dual hands grip barbell low (`z=-0.42`) | `p=0.00, t=-0.14` | `fx_weight_grip` |
| 750–2650 | Dip & Heavy Lift | Straining focus following bar | Deep dip → slow heavy lift (`z=+0.44`) + hold tremor | `p=0.00, t=+0.14` | `fx_nemo_effort` |
| 2650–3650 | Weighted Lower | Relief & proud smile | Damped gravity descent (`z=-0.42`, zero bounce) | `p=0.00, t=-0.08` | `fx_weight_thump`, `fx_nemo_happy` |
| 3650–4400 | Settle | Soft blink neutral | Barbell exits cleanly | `p=0.00, t=0.00` | silence |
