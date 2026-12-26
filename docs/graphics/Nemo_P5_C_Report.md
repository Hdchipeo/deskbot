# Nemo Graphics V2 — P5-B.1 Final Closure & P5-C Daily Companion Report

- **Branch:** `feat/nemo-graphics-v2`
- **P5-B.1 Closure Commit:** `932469c` (`20` props + `6` signature scenes **`approved`**)
- **P5-C Scope:** Offline on Mac mini M4 — `30` new Daily Companion props (`p003..p010, p013, p016..p020, p022..p034, p036..p038`), `+24` original Foley clips (`57` authored / `80` catalog), `2` daily mini-scenes (`s07_weather_rain`, `s09_alarm_wakeup`), `5` core micro-reactions (`m01, m03, m05, m09, m10`), `12` core eye procedural animations (`e01..e12`).
- **Review Bundle ZIP:** `Nemo_P5_C_Review_Bundle.zip` (`6,154,535 B`, SHA256 `58d2d36be7290cd7e9417f8846f58f31de1b2c814200e246c11d9cdc31f0fdef`)
- **Carried Hardware State (unchanged):** DB-001 on `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), **`V2 = OFF`**, **`Gate 12 FPS = FAIL`**, **`Rev.12.2 Soak = PARTIAL`**, fallback verified Rev.12.1 (`cb0640ca…`, `602 s / 146 tr`). `ota_0`, NVS, `Library50`, and Rev.4/Rev.5/Rev.12 packs untouched. **NO firmware edits, NO flash, NO deploy, NO FPS tuning.**

---

## 1. P5-B.1 Final 4 Refinements & Closure (`932469c`)

| Scene | Fix Applied | NGP1 (B) | PSRAM r2 (KiB) | `worst_r` / Out | Peak Eye Occ | Mix Peak / RMS / DC | Status |
| --- | --- | ---: | ---: | --- | ---: | --- | --- |
| `s03_coding` | Laptop `rot_z=108°`, lid `-112°` clearly facing Nemo 3/4; dual hands approach from palm-rest side pressing keycaps (`z≈-0.095`); gaze follows screen | `1,677,743` (`-50.6%`) | `222.0` | `186.9` / `0` | `6.8%` (`-17.5 pp`) | `-8.63 / -27.23 dBFS / 0.0` | `approved` |
| `s06_sketch` | Canvas interior contact `y=0.095, z∈[-0.14,+0.18]` (`max_contact_err=0.00000`), progressive wave/sun/heart reveal, Foley locked to ms, `-168°` reveal | `2,475,403` | `247.8` | `177.9` / `0` | `6.7%` (`-4.3 pp`) | `-14.50 / -30.59 dBFS / 0.0` | `approved` |
| `s08_bedtime` | **Removed bed (`p081`), pillow (`p082`), and blanket (`p083`) completely** (`scene_refs=[]` on all 3). Native SDF eyes (awake → yawn → droop → close) + small `p080 Zzz` `[346,118]` | `64,080` (`-97.0%`) | `26.0` | `194.5` / `0` | `0.0%` | `-15.52 / -31.46 dBFS / 2e-6` | `approved` |
| `s17_workout` | **ONE centered hand (`W_Center`)** gripping exact dead-middle of balanced dumbbell; second hand deleted completely; weighty dip–press–hold–lower | `932,267` | `176.6` | `190.6` / `0` | `14.9%` (`-2.8 pp`) | `-10.50 / -28.97 dBFS / 0.0` | `approved` |

*(Unchanged approved pilots: `s01_morning_coffee` `1,116,776 B`, `r2=157.2 KiB`, `out=0`, `l_occ=2.0%`; `s02_drink_water` `1,555,191 B`, `r2=163.5 KiB`, `out=0`, `l_occ=0.3%`.)*

---

## 2. P5-C Daily Companion Deliverables (`review_required`)

### 2.1 Props (`30` New Props — `20 approved + 30 review_required + 50 planned = 100`)
- **20 Blender 5.3.1 props (`256×256` RGBA, `samples=16`, Rev.4 camera & lighting):** `p003..p010`, `p013`, `p017..p020`, `p031..p034`, `p036..p038`.
- **10 sanitized SVG vector props (zero `<text>`, zero `<script>`):** `p016`, `p022..p030`.
- **Prop QA:** **`30/30` `edge_opaque_px == 0`**, **`30/30` `qa_ok == True`**, **`30/30` `eye_occ_pct <= 0.5%`** (in fact `0.0%` across all 30 after upper-right badge clearance polish!).
- **Approved props preserved:** `p001..p089` (P5-B/B.1) untouched; zero redesign.

### 2.2 Foley Library (`57` Authored / `80` Catalog)
- Added **`24` original deterministic NumPy DSP clips** (`48 kHz / 24-bit` mono WAV masters + `24 kHz` mono Opus `.ogg` runtime): `21` P5-C prop clips + `3` eye/micro SFX (`fx_nemo_blink_tick`, `fx_nemo_curious`, `fx_nemo_wink`).
- All `57` clips verified `peak <= -1.0 dBFS`, `DC < 1e-4`, RFC 7845 Opus codec OK.
- Checksums recorded in `assets/graphics/v2/foley/licenses/PROVENANCE.md`.

### 2.3 19 New P5-C Animations (`30 FPS` Master + `12 FPS` Device Preview AAC MP4)

| ID | Kind | Dur (ms) | NGP1 (B) | PSRAM r2 (KiB) | `worst_r` / Out | Peak L-Occ | 12 FPS MP4 (B / frames) | Mix Peak (dBFS) | Status |
| --- | --- | ---: | ---: | ---: | --- | ---: | --- | ---: | --- |
| `s07_weather_rain` | `mini_scene` | `4200` | `273,232` | `96.7` | `177.5` / `0` | `0.0%` | `107,712` / `50f` | `-15.40` | `review_required` |
| `s09_alarm_wakeup` | `mini_scene` | `4000` | `1,209,512` | `122.6` | `186.7` / `0` | `0.0%` | `131,307` / `48f` | `-9.45` | `review_required` |
| `m01_wake_ack` | `micro_reaction` | `1300` | `45,060` | `17.1` | `173.4` / `0` | `0.0%` | `26,145` / `15f` | `-16.00` | `review_required` |
| `m03_sneaky_wink` | `micro_reaction` | `900` | `45,060` | `17.1` | `173.4` / `0` | `0.0%` | `21,928` / `10f` | `-16.00` | `review_required` |
| `m05_shock` | `micro_reaction` | `950` | `39,054` | `13.9` | `187.5` / `0` | `0.0%` | `29,497` / `11f` | `-13.50` | `review_required` |
| `m09_task_success` | `micro_reaction` | `1800` | `151,383` | `45.8` | `167.2` / `0` | `0.0%` | `38,229` / `21f` | `-12.00` | `review_required` |
| `m10_notify` | `micro_reaction` | `1100` | `95,945` | `31.2` | `193.4` / `0` | `0.0%` | `29,727` / `13f` | `-14.50` | `review_required` |
| `e01..e12` (12 eye) | `eye_procedural` | `200–2400` | eye-only | `0.0` | eye-only | `0.0%` | Reel `237,978 B` | `-140` (silent) to `-14.5` | `review_required` |

*(Strict silence enforced on `e01_idle_breathe`, `e10_thinking`, `e11_listening`, `e12_speaking` — zero prop/audio masking during mic active or TTS speech.)*

---

## 3. Verification Matrix (PASS / FAIL / PARTIAL / NOT_RUN)

| Check | Result | Evidence |
| --- | --- | --- |
| P5-B.1 4 fixes visual & QA closure | **PASS** | Commit `932469c`; `0` frames outside `r=200`, `max_contact_err=0.00000`, `20/20` `edge_opaque_px=0` |
| `nemo-assets p5c-build` | **PASS** | `ok: true`, `30` props, `57` Foley clips, `19` animations, `NGP1`/`LZ4`/`SHA256SUMS` |
| Native LVGL 9.5 `4×2` RGB565A8 fixture | **PASS** | `pass=16 fail=0`, strict stride reject |
| Python unit tests (`unittest discover`) | **PASS** | **`51/51 OK (8.071 s)`** |
| `nemo-assets p5-validate` | **PASS** | `ok: true`, `0` errors (`20 approved + 30 review_required + 50 planned = 100`, `25` timelines) |
| C++ `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS]` (SDF parity `0/30` mismatch, `CRC32`, `R12Bench`, `OtaDefer`) |
| Visual inspection (`read_file`) | **PASS** | Inspected all 4 fixed P5-B.1 storyboards, A/B sheet, 3 P5-C group sheets, multisize sheet, `s07`, `s09`, `micro5`, `eyes12` |
| Firmware build / DB-001 flash / servo HW | **NOT_RUN** | Out of scope (offline P5-C) |
| DB-001 `Gate 12 FPS` (carried Rev.12.2) | **FAIL** | Carried truthfully (`p95 114–122 ms`, not chased during P5) |
| DB-001 `Rev.12.2 Soak` (carried) | **PARTIAL** | False wakeword from Jukebox; fallback Rev.12.1 (`cb0640ca…`) verified |

---

## 4. Schema & Pipeline Refinements
- `assets/graphics/v2/schemas/scene_timeline.schema.json`: relaxed `tracks.prop.minItems` (`1 → 0`), `tracks.motion.minItems` (`1 → 0`), and added `"eye_only"` to `prop_runtime` enum so pure eye procedural animations (`e01..e12`, including `e03_blink_soft` with `motion: []`) validate cleanly.
- `tools/asset_pipeline/deskbot_assets/p5_studio.py`: split `counts` accurately into `props_approved`, `props_review_required`, and `props_planned`, plus `timelines_total`, `timelines_mini_scene`, `timelines_micro`, and `timelines_eye`.
- `m10_notify` visual polish: scaled swinging Blender bell frames to `0.62×` (`74.8 → 31.2 KiB` PSRAM r2, `-58.3%`) and shifted to `[350, 114]` for crisp black separation above the curious right eye.

---

## 5. Rollback & Next Gate (STOP before P5-D)
- **Rollback:** Revert P5-C commit to `932469c` (P5-B.1 closure). All packs are isolated under `scenarios/dist/nemo_p5_c/`. No robot state modified.
- **STOP at P5-C Art & Sound Review Gate.** Pending user approval before starting **P5-D Playful Nemo** (`30` props `p039..p041, p043, p046..p060, p064..p067, p069, p070, p091..p095` + remaining mini-scenes/micros):
  1. Approve **30 P5-C Daily Companion props** (groups 1–3 + multisize 64/96/128).
  2. Approve **`s07_weather_rain`, `s09_alarm_wakeup`, 5 micro-reactions, and `e01..e12` eye reel** @ `12 FPS` with Foley.
  3. Approve opening **P5-D Playful Nemo**.
