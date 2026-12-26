# Storyboard — `s08_bedtime` (Đi ngủ êm dịu)

- **Target Batch:** `P5-B` (canary new scene)
- **Duration:** `5500 ms`
- **Clock / FPS:** `scene_monotonic_ms`, master `30 fps`, device `~12 fps`
- **Interrupt:** `voice_preempts_scene`
- **Story (4 Beats):** Mí rũ mệt mỏi → gối cream và giường gọn hiện lên, Nemo kéo chăn lên → ngáp dài mềm mại → mí nhắm êm, `Zzz` trôi nhẹ lên trong im lặng ấm áp.

| Time (ms) | Beat | Eyes (L1) | Prop (L2/L3) | Pan/Tilt (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–900 | Anticipation | Heavy sleepy lids droop | `p081` bed & `p082` pillow enter `[233, 338]` | Slow tilt droop `(-0.10)` | `amb_night_quiet` |
| 900–2500 | Action (Tuck in) | Soft glance down-center | `p083` blanket slides upward smoothly | Gentle settle down `(-0.18)` | `fx_pillow_thump`, `fx_fabric_swish` |
| 2500–3900 | Twist / Yawn | Slow cute yawn squint | Blanket breathes gently | Tiny head dip + lean | `fx_nemo_yawn` |
| 3900–5500 | Settle / Sleep | Peaceful closed curve | `p080` Zzz floats upward (`L3`) | Still resting pose | intentional silence |
