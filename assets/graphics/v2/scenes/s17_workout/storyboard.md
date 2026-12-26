# Storyboard — `s17_workout` (Tập thể dục)

- **Pilot Anchor:** `stage_25d_rev4/workout_rev4.json` (`wrk_l2` `208×160`, single-layer Rev.4 approved; reconciled from missing ID in original 16-scene list)
- **Duration:** `4400 ms` *(pair manifest pads exit tail to `4600 ms`)*
- **Clock / FPS:** `scene_monotonic_ms`, master `30 fps`, device `~12 fps`
- **Interrupt:** `voice_preempts_scene`
- **Story (4 Beats):** Khóa mắt nghiêm túc → hai tay bám tạ nhúng lấy đà → nâng nặng có độ run nhẹ, cố thêm nhịp → hạ gọn êm ái, cười tự hào!

| Time (ms) | Beat | Eyes (L1) | Prop (L2) | Pan/Tilt (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–750 | Anticipation | Lock forward & narrow focus | `p089` barbell + dual hands `[233, 335]` | Slight chin dip `(-0.14)` | `fx_weight_grip` |
| 750–2650 | Action (Weighted Lift) | Focused straining narrow eyes | Heavy dip → slow lift + micro effort tremor | Effort rise `(0.0, 0.14)` | `fx_nemo_effort` |
| 2650–3650 | Twist / Lower | Relief & proud smile | Controlled gravity lower, damped stop | Damped dip `(-0.08)` | `fx_weight_thump`, `fx_nemo_happy` |
| 3650–4400 | Settle / Exit | Soft blink neutral | Barbell exits cleanly (`400 ms`) | Return `(0.0, 0.0)` | silence |
