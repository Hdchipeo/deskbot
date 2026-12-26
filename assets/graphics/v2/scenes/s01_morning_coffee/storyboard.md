# Storyboard — `s01_morning_coffee` (Cà phê sáng)

- **Pilot Anchor:** `stage_25d_rev4/coffee_rev4.json` (`cof_l2` `174×162`, `cof_l3` `68×120`, Rev.4 approved)
- **Duration:** `4500 ms` *(P5 target; Rev.4 pilot clip spans `4200 ms`, `300 ms` idle settle margin)*
- **Clock / FPS:** `scene_monotonic_ms`, master `30 fps`, device `~12 fps`
- **Interrupt:** `voice_preempts_scene`
- **Story (4 Beats):** Ngái ngủ buổi sáng → nhìn cốc cà phê → nhấp thử thấy hơi nóng giật nhẹ đáng yêu → nheo mắt hài lòng đặt cốc xuống.

| Time (ms) | Beat | Eyes (L1) | Prop (L2/L3) | Pan/Tilt (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–350 | Anticipation | Neutral → glance down-right `(0.04, 0.32)` | Empty black stage | Neutral → `(0.04, -0.10)` | `amb_morning_room` (soft) |
| 350–1750 | Action (Lift) | Focus warm `(0.02, 0.22)` | `p001` mug + hand enter `[264, 301]`, `L3` steam rises `[234, 231]` | Slight nod down `(-0.18)` | `fx_ceramic_lift`, `fx_steam_puff` |
| 1750–2900 | Twist / Payoff | Tiny startled open then cozy squint | Gentle tilt sip + warm steam curl | Tiny recoil `(0.0, 0.08)` then smile tilt | `fx_sip`, `fx_nemo_surprise` (tiny), `fx_nemo_happy` |
| 2900–4500 | Settle / Exit | Happy smile → soft blink neutral | Mug lowers & fades (`350 ms`), steam fades | Return `(0.0, 0.0)` | `fx_ceramic_set` |
