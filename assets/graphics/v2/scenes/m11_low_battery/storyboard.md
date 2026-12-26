# Storyboard — `m11_low_battery` (Pin yếu, P5-E)

- **Revision:** `P5-E Catalog Completion` (`review_required`)
- **Duration:** `1800 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Summary:** Low battery micro-reaction (real state only): tired droop + upper-right pulsing coral battery cell + fx_nemo_notice.

| Time (ms) | Beat | Kind | Note |
| ---: | --- | --- | --- |
| 120 | `1_notice` | `anticipation` | System notice chimes softly |
| 360 | `2_droop` | `action` | Sleepy eyelids droop as battery enters |
| 820 | `3_low_pulse` | `payoff` | Glance at pulsing coral bar |
| 1600 | `4_settle` | `settle` | Soft blink settle |
