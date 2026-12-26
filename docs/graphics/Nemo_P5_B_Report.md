# Nemo Graphics V2 — P5-B Signature Canary Report

**Milestone:** `P5-B` (20 Canary Props, 6 Signature Scenes @ 30 FPS Master + 12 FPS Device Preview w/ Foley Audio, Multi-Bus Stems, Cue Sheets & Review Bundle)
**Branch / Baseline Commit:** `feat/nemo-graphics-v2` @ `dc6c5b4` (P5-A) / Firmware Rev.12.2 (`0302c31`)
**Execution Mode:** 100% offline on Mac mini M4 (zero firmware C++ edits, zero DB-001 flash, zero deploy, zero FPS chasing)
**Eye Style Lock:** **100% unchanged Nemo SDF eyes** (`emo_classic` theme, original geometry/proportions/presets rendered via native C++ `libdeskbot_eyes.a` + LVGL 9.5)
**Art Direction Lock:** **Nemo Stylized 2.5D Stage (Rev.4)** (`ORTHO dist=6.5, pitch=12°, yaw=14°`, `Standard`/`None`, `seed=42`, Rev.4 3-point lights, 20-color palette, `build_nemo_robot_hand`)
**Gate Status:** **`review_required` — STOP at P5-B Art & Sound Review Gate before P5-C**

---

## 1. Gate Summary

| Gate / Verification | Status | Evidence |
| --- | --- | --- |
| Zero Eye Redesign (real C++ SDF + LVGL 9.5) | **PASS** | All 6 scenes (`30/12 fps`) and 20-prop stage tiles rendered via `host_lvgl_rework_runner` (`emo_classic`) |
| Native LVGL 9.5 4×2 RGB565A8 Alpha Fixture | **PASS** | `pass=16 fail=0` on `#000000` & `#204080`; Python strict stride reject (`got 10, expected 8`) |
| 20 P5-B Props Rendered & Cards Updated | **PASS** | `4 approved` (Rev.4 anchors) + `16 review_required`; `80` `P5-C/D/E` stay `planned`; `catalog.json` untouched |
| `p044` Inherited Rev.4 Edge Check | **PARTIAL** | Reused untouched Rev.4 `rev4_s01_hand_brush_l3.png` (`edge_opaque_px=13`); all other 19 props `edge_opaque_px=0` |
| 6 Signature Scenes `r=200` Safe Circle (30 fps) | **PASS** | `6/6` scenes `safe_circle_all_frames_ok=true`, `0` frames outside `r=200` (`worst=195.6 px`) |
| 31 Original Procedural Foley Clips | **PASS** | `48 kHz / 24-bit PCM` WAV masters (`peak ≤ -1.0 dBFS`, `DC < 1e-4`, edge fade) + `24 kHz mono` Opus `.ogg` |
| 12 Muxed Videos (`6 × 30fps` + `6 × 12fps` w/ AAC) | **PASS** | All `466×466`, verified via `ffprobe` (`r_frame_rate`, `nb_frames`, `has_audio=true`) |
| Python Unit & Negative Tests | **PASS** | `47/47 OK (4.735 s)` (`test_graphics_v2.py` + `test_p5_studio.py` + `P5BCanaryTests`) |
| `nemo-assets p5-validate` | **PASS** | `ok: true`, `0` errors (`100` props, `12` rigs, `40` active + `1` reserved anim, `78` catalog clips) |
| Host C++ `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS]` (SDF parity `0/30` mismatch, `CRC32` self-test, `R12Bench`, `OtaDefer`) |
| Firmware Build / DB-001 Flash | **NOT_RUN** | Out of scope for offline P5-B |
| Release Gate `12 FPS` (carried Rev.12.2) | **FAIL** | Backlog; not chased in P5 (`V2` stays default `OFF`) |
| Rev.12.2 Board Soak (carried) | **PARTIAL** | `Rev.12.1` (`cb0640ca…`) stays full `602 s / 146 tr` soak fallback |

---

## 2. Six Signature Scenes — QA, Budget, Video & Audio Metrics

| Scene ID | Status | Duration | NGP1 Bytes (ratio) | PSRAM r2 (reserve `160 KiB`) | `r_max` (`out>200`) | Peak L-eye occ | `30 FPS` MP4 (`frames`, SHA prefix) | `12 FPS` MP4 (`frames`, SHA prefix) | Mix Peak / RMS / DC |
| --- | --- | ---: | ---: | ---: | ---: | ---: | --- | --- | --- |
| `s01_morning_coffee` | `approved` | `4500 ms` | `1,117,086` (`0.178`) | `180.1 KiB` | `178.6` (`0`) | `0.0%` | `188,088 B` (`135f`, `4f7ab2e453a8`) | `164,199 B` (`54f`, `8c17afe49fd4`) | `-11.45 / -30.39 dBFS / 0.0` |
| `s06_sketch` | `approved` | `4800 ms` | `2,202,149` (`0.213`) | `218.9 KiB` | `195.6` (`0`) | `9.2%` | `166,828 B` (`144f`, `682721131877`) | `143,474 B` (`57f`, `4f4f6a441565`) | `-12.79 / -30.60 dBFS / 0.0` |
| `s17_workout` | `approved` | `4400 ms` | `1,103,986` (`0.176`) | `169.7 KiB` | `182.7` (`0`) | `9.7%` | `125,755 B` (`132f`, `72119730d25a`) | `104,785 B` (`52f`, `fa62621a868e`) | `-10.50 / -28.97 dBFS / 0.0` |
| `s03_coding` | `review_required` | `6000 ms` | `4,124,105` (`0.193`) | `386.6 KiB` | `194.8` (`0`) | `12.4%` | `251,762 B` (`180f`, `a40d9bff7e64`) | `213,246 B` (`72f`, `e3a95c5a36dc`) | `-8.63 / -27.23 dBFS / 0.0` |
| `s08_bedtime` | `review_required` | `5500 ms` | `3,504,795` (`0.285`) | `237.5 KiB` | `187.3` (`0`) | `13.1%` | `198,581 B` (`165f`, `dff32594643b`) | `180,220 B` (`66f`, `6f9b5bd1c16b`) | `-17.40 / -32.68 dBFS / 2e-6` |
| `s02_drink_water` | `review_required` | `3600 ms` | `1,541,059` (`0.266`) | `188.3 KiB` | `182.6` (`0`) | `4.7%` | `181,432 B` (`108f`, `8b5791e5e8ea`) | `156,519 B` (`43f`, `8dc1dcdccf8c`) | `-13.00 / -29.83 dBFS / 0.0` |

> **Runtime Note:** `s03_coding` (`L2 224×174` + `L3 180×150`, `386.6 KiB` ring2) is the largest canary scene — when tested on DB-001 in P5-F/P7, check admission against `160 KiB` reserve (and tighten L3 crop to sequential bug/checkmark if needed).

---

## 3. Issues Caught & Fixed During Visual/QA Inspection

1. **`p011 laptop` lid hinge polarity:** Initial `+104°` opened the lid downward below the base. Fixed to `-104°` around `+X` so the lid opens upward with glowing cyan/gold/coral abstract code bars facing camera and Nemo.
2. **`s08_bedtime` & `s02_drink_water` `r=200` safe circle:** Initial renders peaked at `227.1 px` (`s08_bedtime`) and `201.6 px` (`s02_drink_water`). Adjusted `s08_bedtime` `ortho_scale 2.76 → 3.24` + `anchor_y=324` (`187.3 px`, `PSRAM r2: 303.8 → 237.5 KiB`) and `s02_drink_water` `anchor=(240, 314)` (`182.6 px`). Result: **`6/6` scenes, `0` frames outside `r=200`.**
3. **Vietnamese font glyph boxes:** Switched `_load_font()` preference order to `Arial.ttf` → `Helvetica.ttc` → `Menlo.ttc` so all Vietnamese scene titles render cleanly with zero missing glyphs.
4. **Storyboard header status:** Updated `timeline["status"]` to `review_required` before rendering the storyboard PNG strips.
5. **RFC 7845 Opus header clock:** `ffprobe` reports `48000` granule clock for 24 kHz Opus `.ogg` encodes; test assertion updated accordingly.
6. **`p044` untouched Rev.4 crop:** `rev4_s01_hand_brush_l3.png` had `edge_opaque_px=13` from Rev.4; kept untouched and logged honestly as `PARTIAL` rather than silently altering the approved Rev.4 pilot file.

---

## 4. Review Bundle & Actual Deliverables

- **Complete ZIP Bundle (`8,815,083 B`):** `Nemo_P5_B_Review_Bundle.zip` (SHA256 `ac03c1895905f229da330ffe259ba7198d231e6e585241126a5befeaa9c8971b`)
- Contains all `12` MP4 videos (`6 × 30fps` + `6 × 12fps` with AAC audio), all `9` PNG sheets (`2` contact sheets + `6` per-scene storyboards + `1` combined storyboard), all `6` scene Foley folders (`foley.wav`, `character_sfx.wav`, `ambience.wav`, `mix.wav`, `cue_sheet.json`), `staging_pack/{manifest.json,SHA256SUMS}`, and `p5b_report_metrics.json`.
- **Full staging pack on disk:** `scenarios/dist/nemo_p5_b/staging_pack/` (LZ4 `NGA1`, paired `NGP1`, static `.bin` fallbacks).
- **Audio masters & runtime `.ogg`:** `scenarios/dist/nemo_p5_b/foley/{masters,runtime_24k}/` (SHA256 recorded in `assets/graphics/v2/foley/licenses/PROVENANCE.md`).

---

## 5. P5-B Art & Sound Review Gate (Before P5-C)

Please review the contact sheets, storyboards, 12 videos (especially `30 FPS` vs `12 FPS` fades & audio sync), and Foley stems, then confirm:
1. **20 Canary Props (`16` new `review_required`):** Approve style, silhouette, `64/96/128` readability, and Rev.4 cohesion (or list props needing tweak).
2. **3 New Signature Scenes (`s03_coding`, `s08_bedtime`, `s02_drink_water`):** Approve storytelling, Nemo SDF eye acting/gaze timing, `12 FPS` fade feel, and Foley mix/volume balance.
3. **Go/No-Go for `P5-C`:** Daily Companion batch (`30` props) + remaining core eye/micro animations.
