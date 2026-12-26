# Storyboard — `s08_bedtime` (Đi ngủ êm dịu, P5-B.1 Final)

- **Revision:** `P5-B.1 Final` (`approved` sau QA)
- **Duration:** `5500 ms` | **Clock:** `scene_monotonic_ms` | **Interrupt:** `voice_preempts_scene`
- **Spatial Fix:** **Bỏ hoàn toàn giường (`p081`), gối (`p082`) và chăn (`p083`) khỏi cảnh** (cả 3 prop vẫn giữ nguyên trong catalog và `props/<id>/card.json` với `scene_refs: []`). Cảnh chỉ dùng **mắt Nemo SDF cũ** (tỉnh → ngáp → mí nhắm dần → ngủ êm, đầu nghiêng nhẹ) + **`Zzz` nhỏ (`p080`)** góc phải trên `[346, 118]`, **0% che mắt**.

| Time (ms) | Beat | Eyes (L1) | Props (L2) | Head (norm) | Audio Cue |
| ---: | --- | --- | --- | --- | --- |
| 0–950 | Awake | Neutral open, soft blink (500 ms) | None | `p=0.00, t=0.00` | `amb_night_quiet` (-28 dB) |
| 1050–2300 | Yawn | Wide surprise inhale → cozy relaxed squint exhale | None | `p=-0.04, t=+0.08 → -0.08` | `fx_nemo_yawn` (1100 ms) |
| 2350–3800 | Drooping Lids | `sleepy v0 → v1` slow heavy blinks | None | `p=-0.12, t=-0.16` | silence |
| 3850–5500 | Peaceful Sleep | `sleepy v2` closed resting lids | Compact `p080 Zzz` drifts upper-right `[346, 118]` | `p=-0.14, t=-0.20` | intentional silence |
