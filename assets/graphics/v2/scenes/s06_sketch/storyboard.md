# Storyboard — `s06_sketch` (Art Studio / Vẽ tranh — 10s 5 hồi)

- **Revision:** `P5-B.1 Coding/Sketch Polish` (`review_required`)
- **Duration:** `10000 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Khôi phục hướng mặt tranh **quay về Nemo** (`paint_euler z = +24°`), cọ `L3` tiếp xúc đúng lòng canvas (`y = 0.095`, `max_contact_err = 0.00000`, `is_holdout = True` chung camera `300×300`). Kể trọn 5 hồi trong `10 s`, tranh hình thành từng lớp thật (nền trời → sóng biển → mặt trời → trái tim → ngôi sao chi tiết), xoay `180°` ra khoe khán giả rồi fade out.

| Time (ms) | Act / Beat | Eyes (L1) | Canvas & Brush (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–1500 | 1. Ideation | Curious look up-right → aha smile | None → easel enters at `1300 ms` | `p=+0.14, t=+0.14` | `fx_nemo_idea` (`900 ms`), `fx_whoosh_soft` |
| 1500–3000 | 2. Thinking | Focused → curious down at blank canvas | Blank cream canvas; brush pauses poised | `p=-0.10, t=-0.10` | `fx_nemo_curious` (`1850 ms`), `fx_palette_dab` (`2800 ms`) |
| 3000–6000 | 3. Multi-Stroke Paint | Gaze tracks brush across 4 strokes | Sky (`3000`) → Wave (`3900`) → Sun (`4750`) → Heart (`5450`) | `p=-0.14 ↔ -0.06` | `fx_brush_stroke` ×4 (`3000, 3900, 4750, 5450 ms`) |
| 6000–8000 | 4. Inspect & Fix | Squint → determined → happy nod | Pull back inspect → touch-up star (`6800`) → brush exits | `p=-0.16 → -0.06` | `fx_palette_dab` (`6700`), `fx_brush_stroke` (`6800`), `fx_nemo_pip` (`7450`) |
| 8000–10000 | 5. Reveal & Fade | Proud beaming smile → soft blink | Easel flips `180°` (`-156°`), hold, smooth `450 ms` fade out | `p=+0.08, t=+0.08 → 0` | `fx_easel_turn` (`8000`), `fx_nemo_sparkle` (`8650`), `fx_nemo_happy` (`8850`) |
