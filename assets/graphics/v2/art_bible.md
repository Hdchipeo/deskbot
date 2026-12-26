# Nemo Stylized 2.5D Stage — Art Bible v1.0

**Status:** `review_required` (P5-A Art & Mapping Gate)
**Baseline Commit:** `0302c31` (Rev.12.2, `feat/nemo-graphics-v2`)
**Anchored Pilot Revision:** `stage_25d_rev4` (`art_studio`, `coffee`, `workout`) — see [design_tokens.json](stage_25d_rev4/design_tokens.json) and frozen pilot reference [stage_25d_rev5/design_tokens.json](stage_25d_rev5/design_tokens.json)
**Scope:** Canonical style, composition, motion, audio, rig, and runtime-mapping specification for 100 original Nemo props (`p001`–`p100`) and 40 active animations (`12 eye_procedural + 12 micro_reaction + 16 mini_scene`).

> **Originality Rule:** All geometry, textures, animation curves, and audio cues are **original Nemo creations** (`provenance: "original_nemo"`). LivingAI EMO serves strictly as a general acting reference (anticipation, gaze lead, settle, everyday humor). Zero commercial sprites, meshes, audio clips, faces, or trademarks may be copied or traced.

---

## 1. Display & Stage Geometry

| Parameter | Canonical Value | Notes |
| --- | --- | --- |
| Panel resolution | `466 × 466 px` round AMOLED | Center `(233, 233)` |
| Background (`L0`) | `#000000` pure black | Zero HUD rings in production preview |
| Safe design circle | `r = 200 px` around `(233, 233)` | Every pose including overshoot must remain inside `r=200` (exceptions require explicit crop/mask exit) |
| Edge margin rule | `0 px` opaque touching cropped frame edges | Validated per frame in pilot QA |
| Offset alignment | Even coordinates (`x % 2 == 0`, `y % 2 == 0`) | Panel / RGB565A8 alignment safety |
| Alpha representation | Straight RGBA (master), RGB565 + A8 (runtime) | Downsample without premultiplied dark fringe |

### 4-Layer Composition Contract

| Layer | Role | Engine / Format | Max Pilot Budget Reference |
| --- | --- | --- | --- |
| `L0` | Pure black stage background | LVGL `#000000`, no HUD | `0 B` |
| `L1` | Nemo eyes (primary actor) | Real-time SDF Engine (`deskbot_eye_sdf.cpp`) | Independent; `eye_fps_cap = 60 Hz` (authored cues @ `30 fps`) |
| `L2` | Foreground hero prop | `NGA1` (RAW/LZ4) or paired `NGP1` / static `.bin` fallback | `≤ 208 × 162 px` reference (`≤ 99,840 B/frame` decoded) |
| `L3` | Secondary hand/tool/FX overlay | `NGA1` / paired `NGP1` / static `.bin` fallback | `≤ 100 × 136 px` reference (`≤ 40,800 B/frame` decoded) |

- **Default rule:** `1` hero prop (`L2`) + optional small accent (`L3`). Two independently animated layers (`art_studio`-class) require explicit admission and memory budget verification.
- **No full-screen `466 × 466` RGBA sequences.** Bake rigidly attached elements into a single sprite layer when independent motion is not needed.
- **Never bake eyes into prop assets.** Eyes (`L1`) always react independently and remain preemptible by voice/wake.

### Reference Scale Guide (Non-rigid; follow geometry & budget)

| Class | Typical Envelope | Examples |
| --- | --- | --- |
| Micro badge / overlay | `64–80 px` | `p063 sparkle`, `p067 question_mark`, `p068 exclamation`, `p072 wifi` |
| Standard prop | `96–128 px` | `p002 water_glass`, `p031 alarm_clock`, `p052 dice`, `p092 cat` |
| Hero staged prop | `160–208 px` | `p001 coffee_mug` (`174×162`), `p044/p045 easel` (`192×158`), `p089 exercise_weight` (`208×160`) |

---

## 2. Camera, Lighting & Material Language (Locked to Rev.4)

Exact values inherited from `assets/graphics/v2/stage_25d_rev4/design_tokens.json`:

| Group | Parameter | Value |
| --- | --- | --- |
| Camera | Type / Dist | `ORTHO`, `dist = 6.5` |
| Camera | Angle | `pitch = 12.0°`, `yaw = 14.0°` |
| Camera | Color management | `view_transform = "Standard"`, `look = "None"`, `film_transparent = true`, `seed = 42` |
| Key Light | Warm soft area | `#FFF7EB`, energy `265.0`, size `3.0`, loc `[-3.2, -3.5, 4.1]` |
| Fill Light | Cool sky area | `#C8EEFC`, energy `122.0`, size `4.0`, loc `[3.6, -2.5, 2.0]` |
| Rim Light | Subtle Nemo cyan | `#35DCFF`, energy `135.0`, size `2.2`, loc `[2.2, 3.0, 2.8]` |
| World | Ambient strength | `0.56` |

- **Materials:** Matte stylized ceramic, soft rubber, brushed satin metal, woven matte fabric, and crisp cream paper. Avoid photorealism, noisy micro-textures, heavy specular chrome, or white app-badge borders with outer neon glow.
- **2D vs 2.5D Authoring:** Use clean SVG vector masters (`resvg-py`, no `<text>`, `<script>`, `<image>`, or external URLs) for flat graphic badges/icons (`sparkle`, `wifi`, `checkmark`, etc.). Use headless **Blender `5.3.1`** (`stage_ortho_v1`) for props requiring real thickness, hinges, handles, or 3D rotation (`laptop`, `coffee_mug`, `easel`, `barbell`, `open_book`, `gift_box`).

### Rev.4 Canonical 20-Color Palette (2–4 dominant colors per prop)

| Token | Hex | Typical Use |
| --- | --- | --- |
| `nemo_cyan` | `#35DCFF` | Eye accent, subtle rim, UI confirm glint |
| `slate_teal_main` | `#2B6076` | Primary prop body / easel / tech chassis |
| `slate_teal_mid` | `#234E61` | Secondary bevels, recessed panels |
| `slate_teal_deep` | `#183B4A` | Deep inner shadows, hinges, dark trim |
| `mug_ceramic` | `#24667E` | Glazed ceramic base teal |
| `robot_hand` | `#DFF2FA` | Shared Nemo robot hand palm/fingers |
| `robot_cuff` | `#185E78` | Shared Nemo robot hand cuff |
| `cream_matte` | `#F2ECE0` | Paper, ceramic cream, soft highlights, pillows |
| `canvas_sky` | `#DCEEF5` | Painting canvas, glass tint, cool cloth |
| `sun_gold` | `#F4B63D` | Sun, trophy, star, warm payoff accent |
| `amber_accent` | `#EAA236` | Warm highlights, caution (sparingly) |
| `coral_accent` | `#EA5E76` | Heart, party/berry/bug accent (sparingly) |
| `wave_teal` | `#2B8CA8` | Water, breeze, calm energy |
| `brushed_metal` | `#5C7382` | Clips, bars, USB-C, tools |
| `weight_dark` | `#2B3B46` | Barbell plates, heavy hardware |
| `weight_deep` | `#1E2C36` | Cast shadows, recessed tires/plates |
| `espresso` | `#56311E` | Coffee liquid, chocolate, wood dark |
| `crema` | `#D8A878` | Coffee crema, crust, cardboard, warm wood |
| `steam_mist` | `#E6F6FC` | Translucent steam ribbons, vapor wisps |
| `brush_handle` | `#2589A8` | Brush/pencil/stylus grip accent |

*(Note: Rev.5 frozen pilot slightly brightened `slate_teal_main` `#2B6076→#3D809B`, `mug_ceramic` `#24667E→#327A95` for AMOLED readability. Both hex values remain traceable; Rev.4 is the baseline Art Bible lock pending P5-A/B approval of any minor brightness lift.)*

---

## 3. Pilot Anchor Reference (Verified From `staging_pack_pair/manifest.json`)

| Scene ID | Rev.4 Pilot ID | Duration (Rev.4 / Pair) | `L2` (W×H, B/frame, Anchor, Frames@20fps) | `L3` (W×H, B/frame, Anchor, Frames@20fps) | Occlusion Policy |
| --- | --- | --- | --- | --- | --- |
| `s06_sketch` | `art_studio` | `4800 ms` / `4800 ms` | `192×158`, `91,008 B`, `[206, 328]`, `92f` | `100×136`, `40,800 B`, `[261, 220]`, `46f` | Left eye `10–25%`, right eye `≥95%` (Rev.5 `≥85%`) |
| `s01_morning_coffee` | `coffee` | `4200 ms` / `4200 ms` *(P5 target `4500 ms`)* | `174×162`, `84,564 B`, `[264, 301]`, `68f` | `68×120`, `24,480 B`, `[234, 231]`, `68f` | Low foreground grip; both eyes clear during sip/smile |
| `s17_workout` | `workout` | `4400 ms` / `4600 ms` | `208×160`, `99,840 B`, `[233, 335]`, `76f` | `null` (single-layer) | Barbell stays below eye line; eyes track lift/effort |

---

## 4. Shared Sub-Rigs Policy

Reusable mechanical and organic helpers live in [rigs/rig_registry.json](rigs/rig_registry.json) with `"counted_as_prop": false`. Never count a rig part (`hand_grip_l`, `easel_frame`, `steam_ribbon`, `laptop_hinge`, etc.) or a recolor variant as one of the 100 props (`p001`–`p100`).

- **Canonical Nemo Robot Hand (`build_nemo_robot_hand`):** `3` fingers + `1` thumb, `robot_hand` (`#DFF2FA`) palm, `robot_cuff` (`#185E78`) cuff, subtle `nemo_cyan` (`#35DCFF`) ring accent. Preserve pilot grip silhouette across all hand-held scenes.

---

## 5. Scene Direction, Motion & Pacing Language

Every mini-scene (`3.5–6.0 s` typical) tells **one clear, playful, everyday moment** with **4 beats**:
1. **Anticipation** — Eyes lead (`gaze` shifts before prop/head moves).
2. **Action** — Primary physical interaction (true surface contact, weighted lift, hinge open, typing).
3. **Twist / Payoff** — The humorous surprise, reaction, or reveal (hot steam startle, bug skitter, easel flip, extra rep).
4. **Settle / Exit** — Context-appropriate exit (mug lowers, laptop closes, book shuts, cloud drifts) + soft blink back to neutral idle.

### Timing, Easing & Interrupt Rules
- **Authoring vs Device Profiles:** Author timelines on a **monotonic millisecond clock (`scene_monotonic_ms`)** with master preview at `30 fps` and device preview/profile at `~12 fps` from the **same source**. Never key cues by display frame index.
- **Fade-in / Fade-out:** Soft eased opacity paired with small contextual translate/scale (`250–500 ms` typical). At `12 fps`, `250 ms` ≈ `3` useful frames and `500 ms` ≈ `6` frames — keep key silhouettes crisp.
- **No robotic jitter or infinite shake.** Use slight overshoot and damped settle. Avoid looping idle SFX continuously.
- **Voice / Wake Preemption (`interrupt_policy: "voice_preempts_scene"`):** Wake word, listening, speaking, error, and sleep immediately preempt active scenes. Cancel scene `generation`, stop/fade scene audio buses, return pan/tilt safely toward neutral, and switch eyes to Listening **without waiting for fade-out to finish**.
- **Late frame policy:** Cosmetic prop frames may drop by sequence; **never** burst-replay overdue audio cues or servo commands to "catch up".

---

## 6. Head Pan/Tilt Acting Rules

- **Eyes lead head:** Eye saccade starts `60–140 ms` before pan/tilt initiates.
- **Normalized authoring:** Timelines author relative acting labels (`pan_norm` in `[-1, 1]`, `tilt_norm` in `[-1, 1]`) and semantic verbs (`look_down`, `small_nod`, `curious_tilt`, `recoil`, `settle_neutral`). Do **not** hardcode absolute PWM angles in portable scenes.
- **Hardware limits (verified from `deskbot_servo_hal.h` & `deskbot_servo_plan.h`):** LEDC `50 Hz`, `14-bit` (`~1.22 µs` resolution), NVS CRC32 calibration + Quiet-Listen PWM detach. Pan/tilt hardware tests require separate `5V ≥ 2.5A` bench power and are **NOT** yet integrated into `GraphicsV2Director`. Keep eye-only fallback mandatory.

---

## 7. Audio & Foley Language (5 Logical Buses → Truthful Runtime Mapping)

- **Signature:** Small, tactile, playful, soft-transient sounds readable on DB-001's miniature speaker without harsh high frequencies.
- **Repetitive actions:** `2–4` deterministic variations (`typing`, `brush_stroke`, `page_flip`, `step_skitter`, `weight_thump`) with seeded selection for reproducible QA.
- **Intentional silence:** Static props, `e01_idle_breathe`, `e10_thinking`, `e11_listening`, and quiet states (`p064 blush`, `p080 sleep_zzz`) explicitly declare `silence` or ultra-soft breath.
- **Authoring master:** Lossless WAV PCM `48 kHz / 24-bit` mono (or stereo for offline ambience preview), `5–30 ms` edge fades to prevent clicks, zero DC offset, offline preview mix peak `≤ -1.0 dBFS`.
- **Runtime target:** `DeskbotSdAudioStreamer` (`deskbot_sd_audio.h`) supports **24 kHz mono** `.ogg` Opus and `.wav` PCM across **2 hardware stream channels** (`sfx_ch_` one-shot + `bgm_ch_` looping) plus DSP synth (`AudioEngine` / `R2D2Synth`, `deskbot_audio_engine.h`).

| Logical Bus | Priority | Default Policy | Current Runtime Mapping |
| --- | -: | --- | --- |
| `voice` / safety alert | `100` | Never blocked; preempts scene | Xiaozhi voice/TTS + I2S pipeline |
| `foley` (action) | `70` | Clear contact cues; duck/stop on voice | Maps to `sfx_ch_` (or pre-mixed scene stem when multi-cue overlaps) |
| `character_sfx` | `50` | Subtle acting accents; cooldown-gated | Maps to `AudioEngine` DSP synth or `sfx_ch_` (no concurrent decoder claim) |
| `ambience` | `30` | Gentle loop/fade; droppable under load | Maps to `bgm_ch_` when Jukebox idle, else pre-mixed or muted |
| `bgm` (optional/Jukebox) | `20` | Duck/stop during conversation | Maps to `bgm_ch_` (mutually exclusive with ambience stream) |

> **Honest Gap Statement:** Firmware does **not** have 5 simultaneous SD decoders. Multi-bus mixes are rendered offline on Mac mini M4 for preview QA; runtime playback uses `sfx_ch_` + `bgm_ch_` + DSP synth, or pre-mixed non-interactive scene Foley stems keeping `voice` strictly independent.

---

## 8. Provenance, Memory & Gate Boundaries

- **Original provenance only:** Every prop card, scene timeline, and Foley clip records `provenance` and license metadata (`foley/licenses/PROVENANCE.md`).
- **Memory & safety locks (unchanged in P5):** `kMinPsramReserveBytes = 160 KiB`, full ROM CRC32, `psram_dma_direct = false`, `NGP1 pair_ring2` default, `V2` default `OFF`.
- **Current hardware status (carried from Rev.12.2):** `Gate 12 FPS = FAIL` (`p95 = 114–122 ms`), `Rev.12.2 Soak = PARTIAL` (false wake word during Jukebox), `Rev.12.1` (`cb0640ca…`) is the last full `602 s / 146 tr` soak-verified fallback. P5 proceeds offline without chasing FPS.
