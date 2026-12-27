# Nemo Graphics V2 — U3 Attempt 3 DB-001 Results (U2.3 `f88adec` / `80f2e3ff…`) HANDOFF

- **Active Review Branch:** `integration/nemo-voice-graphics-v2`
- **U3 Attempt 3 Report:** `docs/graphics/Nemo_Unified_U3_Attempt3_Report.md` (evidence: `scenarios/dist/nemo_u3_bench/u3_a3_{ota0_boot.log,cold_boot.log,idle_v2off.json,pull_approved6.json,bench_results.json}`)
- **DB-001 Current State:** **`ota_1` running U2.3 (`f88adec`, SHA `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, read-back `EXACT_MATCH`)**, **`V2 = OFF`**, `jukebox=stopped`, `bench_mode=OFF`, `pack_revision="u2-approved6-v2"`, `pack_slot="approved6"`, `scenarios=50`, `uptime_s=1,651 s`, `psram_free=590,448 B`, `psram_largest=524,288 B`, `dma_free=20,939 B`, `dma_min=5,447 B`, `dma_largest=9,728 B`. `ota_0`, NVS, SD `Library50` untouched. Backup Rev.12.1 (`cb0640ca…`) & U2.2 (`2ad9781b…`) preserved.
- **Verified PASS on DB-001 (U3 Attempt 3):**
  - `ota_0` healthy boot (`PANIC=False`, `I2C_ERR=False`), U2.3 `ota_1` read-back `EXACT_MATCH`, cold boot (`PANIC_PRESENT=False`, `I2C_ERR=False`, `CRC32 self-test: PASS`, `sfx_stack_hwm=15,692 B`, `MusicStackFree=3,384 B`).
  - `150 s` `V2=OFF` idle soak (`dma_min=8,415 B`, `dma_lg=11,264 B`, `drops=0`).
  - LAN `pull_approved6` (`u2-approved6-v2`, `21/21` files, `10,254,507 B`, `261.9 s`), `PORT_8765_CLOSED`, `pack_slot="approved6"`, rollback `approved6 → raw → pair → approved6` OK.
  - **6/6 approved scenes live NGP1 (`source="sd_nga1"`, `paired_mode=true`, `11.89–12.01 FPS`, `0` fallback!)**, `review_required` reject `4/4`, rapid switch monotonic `[13,15,17,19,21,23]`, `Jukebox + V2 Coffee` (`survived=True`, `vol=15`, `drops=0`), `Library50` preemption (`pre=0→1`, `scenarios=50`).
  - **10m soak (`645.5 s`, `100/100` transitions, `5` `Library50` probes):** `0` reboots, `0` aborts, `min_dma=5,447 B`, `min_dma_lg=9,216 B`, `min_psram_lg=167,936 B`, `music_drops_delta=0`, teardown `psram_free=590,448 B`. *(Raw script JSON flagged `clean_pass=false` solely because script checked `"sd_nga1_stream"` instead of firmware's `"sd_nga1"`.)*
- **Open Backlog & `NOT_RUN`:**
  - **12 FPS Performance Gate = `FAIL` (backlog):** all 6 scenes `p95=112–120 ms` (`>95 ms`, `tick_slip_p95=34–46 ms`); `art_studio` steady + Jukebox had `9` underruns & `psram_lg=159,744 B` (`-4 KiB` vs `160 KiB`).
  - **30m Release Soak = `NOT_RUN`** (skipped due to `"sd_nga1_stream"` string typo).
  - **Physical visual / speaker / servo / alarm / live Gemini Voice = `NOT_RUN`**.
- **Decision:** **U2.3 Functional / NGP1 / 10m Stability = `PASS`** · **12 FPS Gate = `FAIL` (backlog)** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

---

## Asset Totals & Verification Snapshot

| Hạng mục | Số lượng | Trạng thái kỹ thuật | Trạng thái duyệt người dùng |
| --- | ---: | --- | --- |
| Props (`p001–p100`) | **100 / 100** | **PASS** (even dims, `edge_opaque=0`, LVGL9 `.bin` verified) | `20 approved` · `80 review_required` |
| Active Animations | **40 / 40** (`1` reserved `s16_focus_timer`) | **PASS** (`timeline.json` + `storyboard.md`, monotonic, `voice_preempts_scene`) | `6 approved` · `34 review_required` |
| NGP1 Compiled Packs | **28 / 28** | **PASS** (`out_r200=0`, `<= 271.5 KiB`, `s05=217.3 KiB`, reserve `160 KiB`) | Mixed (`6` approved scenes) |
| Foley Audio Library | **80 / 80** | **PASS** (`48kHz/24-bit` WAV `-2.5 dBFS`, `0` clip, Opus `.ogg`, relative paths verified) | `NOT_RUN` (chờ nghe `audio_review_pack/`) |
| Library50 Voice Regression | **50 / 50** (`88` voices) | **PASS** (`deskbot_voice_test` read-only on main checkout `scenarios/dist/library50_voice_v5`, PCM cache `10,192,052 B`) | Regression OK |
| Rigs (not counted as props) | `12` | **PASS** (shared Rev.4 ortho camera/lighting/grip) | Locked |

---

## P6 Integration Paths & Contracts (Scenario Studio / Web / App)

- **Catalog Manifest:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/catalog_manifest.json`
- **Capability Matrix:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/capability_matrix_p6.json`
- **Rollback Manifest:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/rollback_manifest.json`
- **Audio Listening Pack (`18` scenes):** `scenarios/dist/nemo_p5_f/audio_review_pack/`
- **Master Contact Sheet:** `scenarios/dist/nemo_p5_e/sheets/contact_sheet_all100_by_batch.png`
- **Final QA Report:** `docs/graphics/Nemo_P5_F_Final_QA_Report.md`

### Key P6 Integration Checklist
1. Load `catalog_manifest.json` as read-only source of truth; expose `review_state` badges (`approved` vs `review_required`).
2. Add **approved-only filter** before generating any device staging pack.
3. Respect `capability_matrix_p6.json`: mark `servo_normalized_motion_cues` and `multi_bus_hardware_audio_mixer` as `PARTIAL` (preview-only until P7 wiring).
4. Keep `V2 = OFF` default; never overwrite `Library50`, `ota_0`, NVS, or Rev.4/Rev.5/Rev.12 pilot packs.

---

## Carried Rollback & Hardware Gates (P7 Scope)

- **DB-001 Current:** `ota_1` running **U2.3 (`f88adec`, SHA `80f2e3ff…`)**, **`V2 = OFF`**, `u2-approved6-v2` (`pack_slot="approved6"`).
- **Known-good Fallback:** Rev.12.1 (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`) and U2.2 (`6b236a1`, `2ad9781b…`).
- **Pending Release Gates:** (1) 30m release soak (fix `"sd_nga1_stream"` → `"sd_nga1"` in bench script), (2) 12 FPS pacing / `art_studio` PSRAM backlog decision, (3) Bro physical visual/audio/servo sign-off + 80 props / 34 anims review.

---

## Unified Integration with `feat/nemo-voice-gateway`

- **Remote:** `https://github.com/Hdchipeo/deskbot.git`
- **Branch URL:** `https://github.com/Hdchipeo/deskbot/tree/feat/nemo-graphics-v2`
- **Base Ref:** `origin/feat/nemo-voice-gateway` (`8d169d7`)
- **GitHub Actions CI (`6aa2086`):** Android `52002667402` **`success`** · iOS `52002667435` **`success`**
- **Voice P4 Review Dry-Run (`origin/codex/nemo-voice-studio-p4-review`):** `0` conflict on `app/nemo_app/`, `components/`, `firmware/`, `tools/`, `scenarios/`; `3` overlapping cloud source files (`public/index.html`, `public/assets/studio.js`, `src/nemo_api.mjs`) auto-merged cleanly; **only `1` auto-generated conflict** in `cloud/deskbot-cloud/src/dashboard_ui.mjs` (rebuild via `npm --prefix cloud/deskbot-cloud run build`).
- **D1 Migration Reservation:** Voice P4 owns `0010`–`0011`; reserve **`0012_graphics_v2_staging.sql`** for Graphics V2 D1 persistence (with `DESKBOT_DO` event broadcast).
- **Physical Bench Report:** `docs/graphics/Nemo_P7_Physical_Bench_Report.md` (DB-001 physical bench **`HOLD / NOT_RUN`** — Rev.12.2 only supports 3 pilot `V2SceneId` & needs power/flash confirmation).
- **Integration Invariants:**
  - `V2 = OFF` default; never overwrite `Library50`, `ota_0`, NVS, or active Voice Gateway routes/D1 tables.
  - `kMinPsramReserveBytes = 160 KiB`, full ROM CRC32, `psram_dma_direct = false`.
  - Known-good soak-verified fallback: **Rev.12.1** (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`).
  - Do **NOT** merge `main` or deploy production until physical DB-001 bench acceptance & `review_required` sign-off complete.
