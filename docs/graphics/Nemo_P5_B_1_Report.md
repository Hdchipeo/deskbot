# Nemo Graphics V2 — P5-B.1 Spatial & Acting Refinement Report

**Milestone:** `P5-B.1` (Spatial, Geometry, Rig, Acting & Foley Refinement across 6 Signature Scenes + Refined Props)
**Branch / Baseline Commit:** `feat/nemo-graphics-v2` @ `00d75e8` (P5-B) / Firmware Rev.12.2 (`0302c31`)
**Execution Mode:** 100% offline on Mac mini M4 (zero firmware C++ edits, zero DB-001 flash, zero deploy, zero P5-C work)
**Eye Style Lock:** **100% unchanged Nemo SDF eyes** (`emo_classic` theme, original geometry/proportions/presets rendered via native C++ `libdeskbot_eyes.a` + LVGL 9.5)
**Art Direction Lock:** **Nemo Stylized 2.5D Stage (Rev.4)** (`ORTHO dist=6.5, pitch=12°, yaw=14°`, `Standard`/`None`, `seed=42`, Rev.4 3-point lights, 20-color matte palette, shared `build_nemo_robot_hand`)
**Gate Status:** **`review_required` — STOP at P5-B.1 Art & Sound Review Gate before P5-C**

---

## 1. Gate Summary

| Gate / Verification | Status | Evidence |
| --- | --- | --- |
| Zero Eye Redesign (real C++ SDF + LVGL 9.5) | **PASS** | All 6 scenes (`12/30 fps`) and 20-prop stage tiles rendered via `host_lvgl_rework_runner` (`emo_classic`) |
| Native LVGL 9.5 `4×2` RGB565A8 Alpha Fixture | **PASS** | `16/16 PASS` on `#000000` & `#204080`; Python strict stride reject OK |
| `20/20` Props Edge Check (`edge_opaque_px`) | **PASS** | **`20/20` `edge_opaque_px = 0`** (previous `p044` Rev.4 edge clip eliminated cleanly) |
| Non-Eye-Overlapping Badge Check | **PASS** | `p021=0.00%`, `p035=0.00%`, `p080=0.00%`, `p015=0.23%`, `p068=0.34%`, `p063=0.93%` |
| `6/6` Scenes `r=200` Safe Circle (`30 FPS`) | **PASS** | **`0` frames outside `r=200`** across all 6 scenes (`r_max = 157.0–191.3 px`) |
| Dedicated Glass Foley & `33` Authored Clips | **PASS** | Added `fx_glass_lift` & `fx_glass_set`; `48 kHz/24-bit` WAV masters (`peak ≤ -1.0 dBFS`, `DC < 1e-4`) + `24 kHz` Opus `.ogg` |
| `p081` Bed Removed from Scene / Kept in Catalog | **PASS** | `s08_bedtime` uses `["p082", "p080"]` only; `p081` preserved in `catalog.json` & `props/p081/card.json` (`scene_refs: []`) |
| Python Tests / `p5-validate` / C++ Host Test | **PASS** | **`48/48 OK (4.825 s)`**, `p5-validate ok: true` (`0` errors, `80` catalog clips), `deskbot_graphics_v2_test [ALL PASS]` |
| Card Review Split | **INFO** | `20 review_required` (P5-B.1 awaiting Bro gate) + `80 planned` (`P5-C/D/E`); `catalog.json` untouched |
| Firmware Build / DB-001 Flash | **NOT_RUN** | Out of scope for offline P5-B.1 |
| Carried Firmware Gates | **HELD** | `Gate 12 FPS = FAIL`, `Rev.12.2 Soak = PARTIAL`, `V2 = OFF`, `Rev.12.1 (cb0640ca…)` fallback intact |

---

## 2. Refinement Summary (Before P5-B → After P5-B.1)

| Target | P5-B Issue | P5-B.1 Real Fix (Geometry / Rig / Acting / Audio) |
| --- | --- | --- |
| `s03_coding` | Front-facing laptop, no hands, big bug overlapping right eye, `386.6 KiB` r2 | 3/4 laptop facing Nemo, **dual robot hands typing on keys**, right hand presses Enter, compact bug + matte checkmark on right rim (`0%` eye overlap), PSRAM r2 **`386.6 → 252.8 KiB` (`-34.6%`)** |
| `s06_sketch` | Separate L2/L3 crops introduced offset; brush appeared to float | Easel faces Nemo while painting; **shared `300×300` camera frame** + `L2.is_holdout=True` guarantees **`0.0 px` alignment & `0.000` canvas contact**, then smooth `180°` reveal |
| `s08_bedtime` | Bed crowded scene; static sleepy eyes; `237.5 KiB` r2 | **Removed bed from scene** (`p081` kept in catalog); soft organic cream pillow only; **awake → yawn → drooping lids → closed → small `Zzz` upper-right** (`0%` eye overlap), PSRAM r2 **`237.5 → 138.1 KiB` (`-41.9%`)** |
| `s02_drink_water` | Solid-looking tumbler, generic ceramic Foley, cloudy boolean clip | True **hollow open-rim clear glass**, exterior right-hand grip, fixed `WaterGravityClip` origin `(0,0,0)` so vivid teal water stays **world-horizontal and visibly drains after gulp**, dedicated `fx_glass_lift`/`fx_glass_set` Foley |
| `s01_morning_coffee` | Sparse dot-sphere steam | **3 smooth curved translucent S-ribbon NURBS steam wisps (`SteamCurve_0..2`)** + deliberate `22°` sip tilt + `180.1 → 157.2 KiB` r2 |
| `s17_workout` | Modest vertical travel | Expanded weighted barbell travel (`z: -0.42 → -0.52 dip → +0.44 hold w/ tremor → -0.42 damped drop`), synced eyes/servo/Foley |
| `p061` heart | 3-sphere seam | Single-mesh sculpted seamless parametric `bmesh` heart |
| `p062` star | Puffy rounded lobes | Crisp 5-point beveled `bmesh` star with raised apex |
| `p035` checkmark | Circular app badge | Standalone chunky matte cyan checkmark + tiny gold glint (**no circular badge**) |
| `p082` / `p083` | Boxy pillow/blanket | Sculpted organic soft puffed cushion & wavy folded cloth drape + rolled cuff |

---

## 3. Six Signature Scenes — QA, Budget, Video & Audio Metrics

| Scene ID | Duration | NGP1 Bytes (ratio) | PSRAM r2 (`160 KiB` res.) | `r_max` (`out>200`) | Peak L-occ | `12 FPS` MP4 (`frames`, SHA prefix) | `30 FPS` MP4 (`frames`, SHA prefix) | Mix Peak / RMS / DC |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- | --- |
| `s01_morning_coffee` | `4500 ms` | `1,116,776` (`0.203`) | **`157.2 KiB`** | `157.0` (`0`) | `2.0%` | `181,991 B` (`54f`, `f5191a71a330`) | `212,770 B` (`135f`, `66e691405497`) | `-11.45 / -30.39 dBFS / 0.0` |
| `s06_sketch` | `4800 ms` | `2,396,448` (`0.222`) | **`228.3 KiB`** | `180.2` (`0`) | `11.0%` | `153,326 B` (`57f`, `462dde583392`) | `174,400 B` (`144f`, `385ce39febdc`) | `-12.79 / -30.60 dBFS / 0.0` |
| `s17_workout` | `4400 ms` | `1,115,210` (`0.146`) | **`205.9 KiB`** | `191.0` (`0`) | `17.7%` | `123,787 B` (`52f`, `03869c4cbe49`) | `145,710 B` (`132f`, `5e17d62c1a88`) | `-10.50 / -28.97 dBFS / 0.0` |
| `s03_coding` | `6000 ms` | `3,395,872` (`0.243`) | **`252.8 KiB`** | `189.9` (`0`) | `24.3%` | `214,490 B` (`72f`, `d686716562b6`) | `240,108 B` (`180f`, `b6307b2ac0d4`) | `-8.63 / -27.23 dBFS / 0.0` |
| `s08_bedtime` | `5500 ms` | `2,150,557` (`0.300`) | **`138.1 KiB`** | `191.3` (`0`) | `0.0%` | `181,894 B` (`66f`, `75363ba069f2`) | `203,124 B` (`165f`, `f949acef5381`) | `-11.54 / -31.18 dBFS / 2e-6` |
| `s02_drink_water` | `3600 ms` | `1,555,191` (`0.309`) | **`163.5 KiB`** | `183.6` (`0`) | `0.3%` | `134,907 B` (`43f`, `5baa505edef5`) | `156,144 B` (`108f`, `6eee158c206c`) | `-12.00 / -28.89 dBFS / 0.0` |

*(Note: `s03_coding` `l_occ = 24.3%` reflects Nemo's typing hands/laptop silhouette briefly approaching the lower rim of the left eye during the downward gaze — zero badge/bug/check overlap!)*

---

## 4. Review Bundle & Actual Deliverables

- **ZIP Bundle (`9,223,414 B`):** `Nemo_P5_B_1_Review_Bundle.zip` (`SHA256: 47200eb505af1130d6afb1831cc35cdddbe0945646b494891d71f98ee6914650`)
- Includes: `ab_p5b_vs_p5b1_props.png`, `ab_p5b_vs_p5b1_6scenes.png`, `contact_sheet_p5b1_20props_466.png`, `contact_sheet_p5b1_20props_multisize.png`, `6` per-scene storyboards + combined storyboard, `6 × 12 FPS` + `6 × 30 FPS` AAC-muxed MP4 videos, `6` Foley scene stem folders (`foley.wav`, `character_sfx.wav`, `ambience.wav`, `mix.wav`, `cue_sheet.json`), `staging_pack/{manifest.json,SHA256SUMS}`, and `p5b1_report_metrics.json`.

---

## 5. P5-B.1 Art & Sound Review Gate (Before P5-C)

1. **A/B Refined Props (`p061`, `p062`, `p035`, `p082`, `p083`, `p002`, `p011`, `p044`):** Confirm silhouette, surface quality, and non-eye-overlap placements.
2. **6 Refined Signature Scenes (`12 FPS` w/ Foley):** Confirm acting, hand/brush/glass contacts, water gravity drain, curved coffee steam, bedtime arc, and workout weight feel.
3. **Go/No-Go for `P5-C`:** Daily Companion (`30` props) + core eye/micro animations.
