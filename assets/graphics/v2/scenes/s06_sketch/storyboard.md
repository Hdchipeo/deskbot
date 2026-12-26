# Storyboard — `s06_sketch` (Art Studio / Vẽ tranh, P5-B.1)

- **Revision:** `P5-B.1` (`review_required`)
- **Duration:** `4800 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Giá vẽ **hướng mặt tranh về Nemo lúc vẽ**, tay robot + cọ `L3` dùng **cùng khung camera `300×300`** với `L2` (`is_holdout=True`, `0.0 px` lệch trục!) để **đầu cọ thật sự chạm mặt canvas (`signed_dist = 0.000`)** theo 2 nét vẽ rõ ràng rồi rút tay, cuối cùng giá vẽ **xoay `180°` ra ngoài khoe tranh**.

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–750 | Anticipation | Glance down-left | Easel enters facing Nemo | `p=-0.18, t=-0.10` | `fx_whoosh_soft` |
| 750–2650 | Contact Paint | Focus tracks brush tip | Brush contacts canvas face (`0.000` gap), 2 crisp strokes | `p=-0.10, t=-0.08` | `fx_palette_dab`, `fx_brush_stroke` ×2 |
| 2650–4250 | Rotate Reveal | Warm smile watching flip | Brush withdraws; easel turns `180°` showing artwork | `p=+0.08, t=+0.06` | `fx_easel_turn`, `fx_nemo_sparkle`, `fx_nemo_happy` |
| 4250–4800 | Settle | Soft blink neutral | Easel fades cleanly | `p=0.00, t=0.00` | silence |
