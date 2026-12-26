# Storyboard — `s03_coding` (Lập trình — Bug khó chịu, P5-B.1)

- **Revision:** `P5-B.1` (`review_required`)
- **Duration:** `6000 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Laptop xoay **3/4 hướng màn hình về Nemo** ở thấp phía dưới (`[233, 354]`); **hai tay robot Nemo** gõ trực tiếp lên phím; bug (`p015`) và dấu tick matte không vòng tròn (`p035`) thu nhỏ ở **mép phải laptop** (`[328, 286]`), **0% che mắt**.

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–800 | Anticipation | Curious look down `(0.0, 0.30)` | Laptop 3/4 rises & lid opens facing Nemo | `p=0.00, t=-0.14` | `fx_whoosh_soft`, `fx_laptop_open` |
| 800–2200 | Typing | Focused left/right scan | Dual robot hands tap keys cleanly | `p=0.04, t=-0.10` | `fx_keys_01` (4-var) |
| 2200–3200 | Bug Twist | Wide surprise tracking right-down | Small `p015` bug crawls on laptop right rim | `p=+0.14, t=+0.06` | `fx_bug_skitter`, `fx_nemo_surprise` |
| 3200–4800 | Enter & Fix | Determined squint → happy smile | Right hand presses Enter; bug flees; matte `p035` check pops on rim | `p=0.00, t=-0.16` | `fx_key_enter`, `fx_bug_flee`, `fx_nemo_success` |
| 4800–6000 | Settle | Soft blink neutral | Laptop closes & lowers (`360 ms`) | `p=0.00, t=0.00` | `fx_laptop_close` |
