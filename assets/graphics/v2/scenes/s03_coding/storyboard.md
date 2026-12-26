# Storyboard — `s03_coding` (Lập trình — Bug khó chịu)

- **Target Batch:** `P5-B` (canary new scene)
- **Duration:** `6000 ms`
- **Clock / FPS:** `scene_monotonic_ms`, master `30 fps`, device `~12 fps`
- **Interrupt:** `voice_preempts_scene`
- **Story (4 Beats):** Mở laptop háo hức → gõ code tăng tốc → một con bug nhỏ bất ngờ bò ra màn hình → nheo mắt quyết tâm bấm Enter tiễn bug bay khỏi khung, tick xanh hoàn thành!

| Time (ms) | Beat | Eyes (L1) | Prop (L2/L3) | Pan/Tilt (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–800 | Anticipation | Look down curious `(0.0, 0.30)` | `p011` laptop rises `[233, 326]`, opens lid | Slight chin bow `(-0.14)` | `fx_whoosh_soft`, `fx_laptop_open` |
| 800–2200 | Action (Typing) | Focused saccade reading code | `p012` keyboard + `p014` code lines animate | Subtle focus nod | `fx_keys_01` (4-var pattern) |
| 2200–3200 | Twist (Bug!) | Wide surprised, gaze tracks bug | `p015` code bug crawls out of screen (`L3`) | Recoil tilt `(0.14, 0.08)` | `fx_bug_skitter`, `fx_nemo_surprise` |
| 3200–4800 | Payoff (Fix!) | Determined squint → happy laugh | Decisive Enter, bug flees, `p035` checkmark pops | Crisp small nod | `fx_key_enter`, `fx_bug_flee`, `fx_nemo_success` |
| 4800–6000 | Settle / Exit | Curved smile → soft blink neutral | Laptop closes & lowers (`350 ms`), check fades | Return `(0.0, 0.0)` | `fx_laptop_close` |
