# Nemo Graphics V2 — P5-A Audit, Art Bible & Performance Studio Report

**Milestone:** `P5-A` (Audit, Art Bible, Schemas, 100 Prop Cards, 40 Animation Reconciliation, Foley Catalog, 6 Signature Storyboards)
**Branch / Baseline Commit:** `feat/nemo-graphics-v2` @ `0302c31` (Rev.12.2)
**Execution Mode:** 100% offline on Mac mini M4 (no firmware C++ edits, no flash, no batch rendering of 100 props)
**Art Direction Lock:** **Nemo Stylized 2.5D Stage** (`stage_25d_rev4` anchored)
**Gate Status:** **`review_required` — STOP at P5-A Art & Mapping Review Gate before P5-B**

---

## 1. Executive Summary & Gate Status

| Gate / Check | Status | Evidence |
| --- | --- | --- |
| P5-A Toolchain & Baseline Audit | **PASS** | Blender `5.3.1`, FFmpeg `8.1.1`, Pillow `13.0.0`, NumPy `2.5.5`, `inkscape` absent (use `resvg-py`/Blender) |
| Art Bible v1 & Shared Rig Registry | **PASS** | `assets/graphics/v2/art_bible.md` + `12` rigs (`counted_as_prop: false`) |
| 4 Draft 2020-12 JSON Schemas | **PASS** | `prop_card`, `scene_timeline`, `sound_cue`, `manifest` (`jsonschema` not in `.venv`; zero-dep subset validator implemented) |
| 100 Prop Design Cards (`p001`–`p100`) | **PASS** | `4 approved` (`p001, p044, p045, p089` Rev.4 anchors), `96 planned`; disjoint split `20/30/30/20` |
| 40 Active Animations Reconciliation | **PASS** | `12 eye + 12 micro + 16 mini_scene`; `s17_workout` active, `s16_focus_timer` → `reserved_animations` |
| Foley Library Metadata & Provenance | **PASS** | `78` planned clips across 5 logical buses (`original_nemo_*` / `cc0_verified` policy) |
| 6 Signature Storyboards & Timelines | **PASS** | `s01_morning_coffee`, `s06_sketch`, `s17_workout`, `s03_coding`, `s08_bedtime`, `s02_drink_water` |
| Python Unit & Negative Tests | **PASS** | `44/44 OK` (`tools/asset_pipeline/tests`), `nemo-assets p5-validate` `ok: true` (`0` errors) |
| Inventory Manifest & Visual Sheets | **PASS** | JSON/CSV manifests + 3 PNG sheets generated under `scenarios/dist/nemo_p5_a/` |
| Firmware Build / DB-001 Flash | **NOT_RUN** | Out of scope for P5-A offline milestone |
| Release Gate: `12 FPS` (carried Rev.12.2) | **FAIL** | `p95 = 114–122 ms > 95 ms`, `underruns > 0` (backlog; not chased in P5) |
| Rev.12.2 Board Soak (carried) | **PARTIAL** | Aborted safely at `167.6 s / 32 tr` on false wake word during Jukebox |
| `V2` Default Flag | **OFF** | Preserved (`kMinPsramReserveBytes = 160 KiB`, full ROM CRC32, `psram_dma_direct = false`) |

---

## 2. Asset Counts & Batch Roadmap

| Category | Total | Approved (Rev.4) | Planned | Notes |
| --- | ---: | ---: | ---: | --- |
| Props (`p001`–`p100`) | `100` | `4` | `96` | `20` P0 + `80` P1; zero rig helpers counted as props |
| Reusable Rigs (`rig_*`) | `12` | — | — | `counted_as_prop: false` enforced by validator |
| Active Animations | `40` | `3` | `37` | `12 eye_procedural + 12 micro_reaction + 16 mini_scene` |
| Reserved Animations | `1` | — | — | `s16_focus_timer` (`published_in_library50: false`) |
| Foley & Audio Clips | `78` | `0` | `78` | Planned metadata specs; WAV authoring starts P5-B |
| Signature Storyboards | `6` | `3` | `3` | `3` pilot anchors (`approved`) + `3` canary (`card_ready`) |

**Disjoint Prop Batch Split (`20 + 30 + 30 + 20 = 100`):**
- **`P5-B` (20):** `p001, p002, p011, p012, p014, p015, p021, p035, p042, p044, p045, p061, p062, p063, p068, p080, p081, p082, p083, p089`
- **`P5-C` (30):** `p003–p010, p013, p016–p020, p022–p034, p036–p038`
- **`P5-D` (30):** `p039–p041, p043, p046–p060, p064–p067, p069–p070, p091–p095`
- **`P5-E` (20):** `p071–p079, p084–p088, p090, p096–p100`

*(Note: Verified no alias collision in `scenarios/library50-aliases.json` for `s16_focus_timer` or `s17_workout`. `coffee_break*` maps cleanly to `act_breakfast`.)*

---

## 3. Runtime Capability & Gap Matrix (Verified From Source)

| Subsystem | Source File | Current Capability | P5-A Gap / Constraint |
| --- | --- | --- | --- |
| Graphics V2 Director | `deskbot_graphics_v2_director.h` | `kMaxScenes = 4`, monotonic clock, `NGP1`/`NGA1` prop adapter, voice preemption | `V2SceneId` only covers `art_studio`, `coffee`, `workout`; no audio or servo cue tracks yet |
| Prop Layers & Codec | `deskbot_graphics_v2_types.h` | `L2` + `L3` RGB565A8, RAW/LZ4/NGP1, full ROM CRC32, `pair_ring2` default | `kMinPsramReserveBytes = 160 KiB`, `psram_dma_direct = false` |
| SD Audio Streamer | `deskbot_sd_audio.h` | **2 hardware channels** (`sfx_ch_` one-shot + `bgm_ch_` loop), **24 kHz mono** `.ogg` Opus / `.wav` PCM | Not 5 concurrent SD decoders; 5 logical buses must pre-mix overlapping Foley+ambience or share channels |
| DSP Synth Audio | `deskbot_audio_engine.h` | Zero-alloc `AudioEngine` / `R2D2Synth`, mono 24 kHz, cooldown & sleep gating | Separate from SD streamer; voice/alert always highest priority |
| Servo HAL / Plan | `deskbot_servo_hal.h`, `deskbot_servo_plan.h` | LEDC `50 Hz`, `14-bit` (`~1.22 µs`), NVS CRC32 cal, Quiet-Listen PWM detach | **Not wired into `GraphicsV2Director`**; requires separate `5V ≥ 2.5A` bench power for physical tests |

---

## 4. Visual Review Sheets

- Pilot anchors on `466×466` AMOLED stage with `r=200` QA safe circle: `scenarios/dist/nemo_p5_a/previews/p5a_pilot_anchors_466.png`
- 6 signature multi-track timelines (`scene_monotonic_ms`, `voice_preempts_scene`): `scenarios/dist/nemo_p5_a/previews/p5a_signature_6scenes_storyboard.png`
- 100-prop disjoint batch roadmap (`P5-B:20 / P5-C:30 / P5-D:30 / P5-E:20`): `scenarios/dist/nemo_p5_a/previews/p5a_batch_roadmap_100props.png`

---

## 5. Key File SHA256 Checksums

| File | SHA256 |
| --- | --- |
| `assets/graphics/v2/art_bible.md` | `f5f92809aae2f4bd8d74aacde4d058a359b087791a744876bb5ddcdc3fa13216` |
| `assets/graphics/v2/rigs/rig_registry.json` | `040f94081dfe52be11f2073b0ed99039480c0d0955927ecf84edc49634389fd6` |
| `assets/graphics/v2/animation_catalog.json` | `2ab0aaf71ef90aaccc09c6e1b9610b1b22b14402e876e0468648240c95a2c64d` |
| `assets/graphics/v2/foley/catalog.json` | `ca306f2057720dd8f7b68db0c5f0acd4faf8de349ed54a363e8175ae4a99b315` |
| `scenarios/dist/nemo_p5_a/manifests/p5a_inventory_manifest.json` | `406e6962720262900ea57c5822f1ca918ba225413f4b595b151fc67927168236` |
| `scenarios/dist/nemo_p5_a/previews/p5a_pilot_anchors_466.png` | `51da1a22bb23c61aee03b5be998546daa995f6390291c34eb7db2406ed9da574` |
| `scenarios/dist/nemo_p5_a/previews/p5a_signature_6scenes_storyboard.png` | `233a40945385880483552801a30151aac8570a81c9f77f27ae66bde08d219046` |
| `scenarios/dist/nemo_p5_a/previews/p5a_batch_roadmap_100props.png` | `86ffbfbd135f03191003ceee2089018a4f0c3e7942035a7a356f883482bf7fe5` |

---

## 6. Device State & Rollback Baseline

- **DB-001:** Untouched in P5-A. Last known state: `ota_1` Rev.12.2 (`0302c31`, SHA256 `a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147`), `V2 OFF`, `jukebox` stopped.
- **Fallback:** `ota_0` intact; Rev.12.1 (`145a023`, SHA256 `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`) is the last full `602 s / 146 tr` soak-verified backup.
- **Preserved:** `Library50`, `NVS`, RAW/LZ4/NGP1 pilot packs, and Rev.4 Blender masters.

---

## 7. P5-A Review Gate — 3 Decisions Needed Before P5-B

1. **Art Bible v1.0:** Approve `assets/graphics/v2/art_bible.md` (Rev.4 camera/lighting/20-color palette, `r=200`, 5 logical buses → 2 hw SD channels + DSP synth mapping, `12` non-prop rigs).
2. **40-Animation Reconciliation:** Approve promoting `s17_workout` as the 16th active `mini_scene` and moving `s16_focus_timer` into `reserved_animations`.
3. **6 Signature Storyboards & `P5-B` Canary Batch:** Approve `s01_morning_coffee`, `s06_sketch`, `s17_workout`, `s03_coding`, `s08_bedtime`, `s02_drink_water` and the 20-prop `P5-B` authoring/render batch.
