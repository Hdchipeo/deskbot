# Storyboard — `s03_coding` (Lập trình — Bug trên bàn phím)

- **Revision:** `P5-B.1 Coding/Sketch Polish` (`review_required`)
- **Duration:** `6000 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Cả laptop (màn hình + bàn phím) xoay rõ về phía Nemo (`rot_z = 128°`, mở nắp `-108°`), người xem chủ yếu thấy **mặt lưng matte có logo cyan và cạnh bên máy**. Hai tay robot Nemo gõ trực tiếp trên keycaps; **bug `p015` 3D bò trực tiếp trên bàn phím** (nằm trong `L2`, `scale=0.46`, **0% che mắt**); sau khi nhấn Enter, dấu tick matte `p035` bật ở góc dưới phải laptop.

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–800 | Anticipation | Curious look down `(0.0, 0.30)` | Laptop facing Nemo rises & opens (`-108°`) | `p=0.00, t=-0.14` | `fx_whoosh_soft`, `fx_laptop_open` |
| 840–2160 | Typing | Focused scan on screen `(-0.12..+0.06, 0.34)` | Dual hands press keycaps from Nemo's side | `p=0.04, t=-0.12` | `fx_keys_01` (4-var) |
| 2200–3210 | Bug on Keys | Surprise → track down-right `(0.12..0.16, 0.38)` | Compact 3D bug crawls on keyboard deck | `p=+0.10, t=-0.04` | `fx_bug_skitter`, `fx_nemo_surprise` |
| 3210–4800 | Enter & Fix | Determined squint → happy smile | Right hand hits Enter; bug leaps off; matte `p035` pops lower-right | `p=+0.06, t=-0.18` | `fx_key_enter`, `fx_bug_flee`, `fx_nemo_success` |
| 4800–6000 | Settle | Soft blink neutral | Laptop closes & lowers cleanly | `p=0.00, t=0.00` | `fx_laptop_close` |
