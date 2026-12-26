# Storyboard — `s01_morning_coffee` (Cà phê sáng, P5-B.1)

- **Revision:** `P5-B.1` (`review_required`)
- **Duration:** `4500 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** `L3` chuyển từ chấm hơi sang **3 dải cong NURBS mờ (`SteamCurve_0..2`, `#E6F6FC`)** bốc mượt từ miệng ly; ly và tay robot **nhấc → nghiêng nhấp `22°` → giật mình nhẹ vì nóng → đặt hạ gọn có chủ đích**.

| Time (ms) | Beat | Eyes (L1) | Props (L2/L3) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–600 | Look | Glance down-right | Mug rises; 3 curved steam ribbons fade in | `p=+0.04, t=-0.18` | `amb_morning_room`, `fx_ceramic_lift` |
| 600–1750 | Lift & Steam | Warm anticipation | Mug lifts deliberately to lip zone | `p=0.00, t=-0.10` | `fx_steam_puff` |
| 1750–2950 | Sip & Hot Oops | Tiny surprise → cozy squint | `22°` deliberate sip tilt, rising curved ribbons | `p=0.00, t=+0.08` | `fx_sip`, `fx_nemo_surprise`, `fx_nemo_happy` |
| 2950–4500 | Settle | Satisfied smile → blink | Controlled set-down & fade | `p=0.00, t=0.00` | `fx_ceramic_set` |
