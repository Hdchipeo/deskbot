# Storyboard — `s06_sketch` (Art Studio / Vẽ tranh, P5-B.1 Final)

- **Revision:** `P5-B.1 Final` (`approved` sau QA)
- **Duration:** `4800 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Giá vẽ **3/4 hướng mặt tranh về Nemo lúc vẽ** (`rot_z = -114°`), cọ `L3` tiếp xúc **đúng trong lòng mặt canvas** (`y = 0.095`, `z ∈ [-0.14, +0.18]`, không chạm khung gỗ trên) xuyên suốt cả 2 nét vẽ với `is_holdout = True` chung camera `300×300`. Artwork hiện dần khớp với từng stroke, Foley khóa chính xác theo ms, rồi giá vẽ xoay ra `-168°` khoe tranh.

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–800 | Anticipation | Glance down-left `(-0.38, 0.34)` | Easel enters 3/4; brush approaches & dabs | `p=-0.18, t=-0.10` | `fx_whoosh_soft`, `fx_palette_dab` (700 ms) |
| 850–1500 | Stroke 1 | Focused tracking `(-0.22 → -0.06)` | Brush contacts canvas interior `(-0.40,-0.14)→(+0.36,-0.04)`, reveals wave + sun | `p=-0.10, t=-0.08` | `fx_brush_stroke` (850 ms) |
| 1800–2350 | Stroke 2 | Focused tracking `(-0.20 → -0.08)` | Brush contacts upper canvas `(-0.34,+0.18)→(+0.28,+0.12)`, reveals heart | `p=-0.10, t=-0.08` | `fx_brush_stroke` (1800 ms) |
| 2900–3800 | Rotate Reveal | Happy admiring smile | Brush withdraws; easel turns smoothly outward to `-168°` | `p=+0.08, t=+0.06` | `fx_easel_turn` (2900 ms), `fx_nemo_sparkle` (3500 ms), `fx_nemo_happy` (3680 ms) |
| 4200–4800 | Settle | Soft blink neutral | Easel fades cleanly | `p=0.00, t=0.00` | silence |
