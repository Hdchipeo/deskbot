# Storyboard — `s03_coding` (Lập trình — Bug khó chịu, P5-B.1 Final)

- **Revision:** `P5-B.1 Final` (`approved` sau QA)
- **Duration:** `6000 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** Laptop xoay **3/4 rõ hướng màn hình về Nemo** (`rot_z = 108°`, mở nắp `-112°`); **hai tay robot Nemo** từ phía palm-rest chạm trực tiếp lên mặt phím (`z_top ≈ -0.095`); ánh mắt gaze bám màn hình; bug (`p015`) và dấu tick matte không vòng tròn (`p035`) ở mép phải laptop, **0% che mắt**.

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–800 | Anticipation | Curious look down `(0.0, 0.30)` | Laptop 3/4 rises & lid opens facing Nemo (`-112°`) | `p=0.00, t=-0.14` | `fx_whoosh_soft`, `fx_laptop_open` |
| 800–2200 | Typing | Focused scan following screen `(-0.18..+0.02, 0.32..0.34)` | Dual robot hands press keycaps directly | `p=0.04, t=-0.10` | `fx_keys_01` (4-var) |
| 2200–3200 | Bug Twist | Wide surprise tracking right-down `(0.28, 0.26)` | Small `p015` bug crawls on laptop right rim | `p=+0.14, t=+0.06` | `fx_bug_skitter`, `fx_nemo_surprise` |
| 3200–4800 | Enter & Fix | Determined squint → happy smile | Right hand presses amber Enter key; bug flees; matte `p035` check pops | `p=0.00, t=-0.16` | `fx_key_enter`, `fx_bug_flee`, `fx_nemo_success` |
| 4800–6000 | Settle | Soft blink neutral | Laptop closes & lowers cleanly | `p=0.00, t=0.00` | `fx_laptop_close` |
