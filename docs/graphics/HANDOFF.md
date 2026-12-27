# Nemo Graphics V2 — U3.2 Complete · U2.3.1 Rolled Back to U2.3 · Exact TLSF Split Proven · Release HOLD

- **Active Review Branch:** `integration/nemo-voice-graphics-v2`
- **U3.2 Report:** `docs/graphics/Nemo_Unified_U3_2_Report.md` (prior: `Nemo_Unified_U3_1_Report.md`, `Nemo_Unified_U3_Attempt3_Report.md`)
- **U3.2 Evidence:** `scenarios/dist/nemo_u3_bench/{run_u3_2_bench.py,u3_2_ota0_boot.log,u3_2_cold_boot.log,u3_2_idle_v2off.json,u3_2_bench_results.json,u3_2_bench_stdout.log,u3_2_rollback_u2_3_boot.log}` (boot logs redacted)
- **Open Voice PR (Verified Untouched):** PR #1 — `Nemo Voice Studio P4.2 · Final Customize UI` (`codex/nemo-voice-studio-p42-review` @ `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25`, `OPEN`, `MERGEABLE`).
- **DB-001 Current State (ROLLED BACK & CLEAN):** **`ota_1` running U2.3 (`f88adec`, SHA `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, exact read-back + cold boot clean)**, **`V2 = OFF`**, **`Bench Mode = OFF`**, **`Jukebox = stopped`**, `pack_revision="none"`, `pack_slot="raw"` (default until bench selects `pack_approved6`; SD `/sdcard/media/v2_approved6` untouched), `scenarios=50`, `crc_selftest_ok=true`, `music_drops=0`, `uptime_s=37`, `psram_free=598,780 B`, `psram_largest=557,056 B`, `dma_free=25,775 B`, `dma_min=9,279 B`, `dma_largest=11,776 B`. Host locks: **`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`**. `ota_0`, NVS, SD `Library50` untouched.
- **U3.2 Verified Findings (U2.3.1 `53d3973d`):**
  - `ota_0` healthy, `ota_1` flash/read-back exact match, cold boot spotless (`CRC32 PASS`, `sfx_stack_hwm=15,692 B`, `MusicStackFree=3,384 B`), `150 s` `V2=OFF` idle soak PASS.
  - **Slab & stop-time reclaim PASS:** `water`/`coding`/`art_studio`/`bedtime`/`workout` + `12×` switch + `10×` cancel all had **`lg_rec_d = 0 B`** and **`l2_worker_starts = 1`**; `review_required` rejected `4/4`; `JB+V2` survived (`drops=0`); `Library50` preempted (`pre=0→1`, `scenarios=50`).
  - **Exact silicon root cause (FAIL / ROLLED BACK):** On scene #1 (`coffee`), `NgaPairedStreamer::OpenClip()` (`deskbot_nga1_streamer.cpp:1291-1336`) calls `EnsureWorkerStarted()` **after** `AllocatePool()`, pinning the persistent `4 KiB` `ngp1_stream` stack right above `coffee`'s `177 KiB` slab (`-196,608 B` split: `557,056 → 360,448 B` until `V2=OFF` `ShutdownWorker()` coalesces it back to `524,288 B`). Under Jukebox, `art_studio` dropped to `131,072 B` (`<160 KiB`), aborting 30m soak at `t=22.7 s` (`tr=4/4`).
- **Decision:** **`U2.3 (80f2e3ff)` retained on DB-001** · **12 FPS Perf Gate (`p95 <= 95 ms`, `0 underrun`) = `FAIL` (backlog)** · **Next options:** (1) targeted 1-line `U2.3.2` moving `EnsureWorkerStarted()` before `AllocatePool()` / into `SetEnabledPools(true)` (needs Bro approval), or (2) freeze PSRAM tuning on `U2.3` · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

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

- **DB-001 Current:** `ota_1` running **U2.3 (`f88adec`, SHA `80f2e3ff…`)**, **`V2 = OFF`**, `Bench Mode = OFF`, `Jukebox = stopped`, **clean & released** (`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`).
- **Known-good Fallback:** Rev.12.1 (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`) and U2.2 (`6b236a1`, `2ad9781b…`).
- **Pending Release Gates:** (1) Bro decision on Option 1 (targeted `U2.3.2` moving `EnsureWorkerStarted()` before `AllocatePool()` / into `SetEnabledPools(true)`) vs Option 2 (freeze PSRAM tuning on `U2.3`), (2) 12 FPS pacing backlog (`p95 <= 95 ms`, `0 underrun`), (3) Bro physical visual/audio/servo sign-off + 80 props / 34 anims review.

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
