# Storyboard — `s08_bedtime` (Đi ngủ êm dịu, P5-B.1)

- **Revision:** `P5-B.1` (`review_required`)
- **Duration:** `5500 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** **Bỏ giường khỏi scene** (giữ `p081` trong catalog và `props/p081/card.json`). Dùng **gối mềm `p082`** ở đáy foreground (`[233, 360]`). Diễn tiến cảm xúc rõ: **tỉnh → ngáp → mí rũ → nhắm êm → `Zzz` nhỏ góc phải trên** (`[336, 128]`, 0% đè mắt).

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–900 | Awake | Neutral open, soft blink | Soft pillow `p082` gently appears | `p=0.00, t=0.00` | `amb_night_quiet` |
| 900–2300 | Yawn | Wide → cozy squint yawn | Pillow gently squashes (`1180 ms`) | `p=-0.04, t=+0.08 → -0.06` | `fx_nemo_yawn`, `fx_pillow_thump` |
| 2300–3800 | Drooping Lids | `sleepy` drooping slow blink | Pillow rests calmly with soft breath | `p=-0.12, t=-0.16` | silence |
| 3800–5500 | Peaceful Sleep | Closed resting lids | Small `p080 Zzz` drifts up-right (off eyes) | `p=-0.14, t=-0.20` | intentional silence |
