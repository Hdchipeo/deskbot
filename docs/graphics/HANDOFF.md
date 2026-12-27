# Nemo Unified Release — M0 (PR #3) & M1 (PR #1) Merged (`U2.3`, `V2=OFF`) · M2/M3 Ready

- **Active Branch:** `integration/nemo-voice-graphics-v2`
- **PR #3 (M0 Baseline Freeze):** **`MERGED`** → `0f355b6eaecfe3764168888e234b7a98dbe8bc9a` (`docs/graphics/Nemo_Release_M0_Baseline_Freeze_Report.md`)
- **PR #1 (M1 Voice Studio P4.2):** **`MERGED`** → `26b586b50c6f1ac9d8ad03075bb52a7c5dd2d192` (`docs/graphics/Nemo_Release_M1_Voice_Merge_Report.md`, exact tested tree `5a5c27a0449fc7930ae9a6fc718321865c46772d`: Flutter `43/43` + `90 info / 0 warn / 0 err`, Cloud `151/151`)
- **Release Readiness Plan v1.0:** `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md`
- **Preserved Backlog Branch:** `origin/backlog/v2-psram-slab-exp` (`8bce3be8b990b1d7865e4d1aab365b10d145ee20`) — contains experimental U2.3.1 (`d7b3841`), U2.3.2 (`ab90897`), traces, `u3_bench_eval.py`, tests & reports (no force-push)
- **Frozen Wave-1 Firmware Baseline:** **U2.3** (`f88adecae1433fc81dd2160df35f99ab3e656736`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `4,673,968 B`, `V2=OFF`)
- **Invariant Proof (post-M1):** `git diff f88adec -- firmware components sim` = **`0 B`** (`firmware` `630d088e…`, `components` `85fb0778…`); `pools_enabled_ = false`, `enabled_ = false`. Local Voice worktree `8d72` (`2083415`) is docs-only delta vs `09a69b0d`, untouched.
- **Next Active Lanes:**
  - **M2 — Agent Studio:** Rebase/update [PR #2](https://github.com/Hdchipeo/deskbot/pull/2) (`feat/nemo-studio-device-connection`, `a596a7a6…`) onto latest `integration/nemo-voice-graphics-v2`, rebuild `dashboard_ui.mjs`, run security/WS/UI checks (`V2=OFF`).
  - **M3 — Agent Cloud/DevOps:** **`PR #4 OPEN`** (`chore/staging-and-ci` @ `08e3a5d`, [PR #4](https://github.com/Hdchipeo/deskbot/pull/4), `docs/graphics/Nemo_Release_M3_Staging_CI_Report.md`, Runbook `docs/release/M3_Staging_Secrets_And_Signing_Runbook.md`). **Zero overlap with PR #2.** Local checks PASS (Cloud `155/155`, Gateway DSP `41/41`, Flutter `43/43`, YAML `3/3`). **Merge AFTER PR #2**; live provisioning & signing remain **`HOLD`** awaiting Bro approvals.
  - **M4 (`release/nemo-unified-rc1`) / `main` / Production / OTA:** **`HOLD`**.
- **U3.3 Report (prior):** `docs/graphics/Nemo_Unified_U3_3_Report.md` (prior: `Nemo_Unified_U2_3_2_Report.md`, `Nemo_Unified_U3_2_Report.md`, `Nemo_Unified_U3_1_Report.md`)
- **U3.3 Evidence:** `scenarios/dist/nemo_u3_bench/{u3_3_ota0_boot.log,u3_3_cold_boot.log,u3_3_idle_v2off.json,u3_3_bench_results.json,u3_3_bench_stdout.log,u3_3_rollback_u2_3_boot.log}` (boot logs redacted, `NO_NET_LEAKS`)
- **U2.3.2 (`ab90897`, SHA `90f929f5…`) Silicon Verdict (Archived in Backlog):**
  - **PSRAM Worker-Before-Slab: `PASS`** (`wrk_psram=T`, `before_slab=T`, `idle_free=T`, `wrk=1`; `coffee` `540,672 → 360,448 → 540,672 B` `lg_rec_d=0`; `art_studio + JB` **`180,224 B` / `gap=36,432 B`**; `water/coding/bedtime/workout` `286–458 KiB`, `lg_rec_d=0`, `sw12_lg_d=0`, `cs5_lg_d=0`).
  - **Hardware Acceptance: `FAIL / ROLLED BACK`** — `STEADY-6` suffered **`2.2×–2.7×` simultaneous slowdown** in `read/dec/crc` (`art_studio` `49.6/23.7/27.0 ms`), FPS fell to **`6.55–10.02 FPS`**, **`fft_drops=219/42/69/59/0/67`** (`JB+V2 aux=1`), and `30m soak` was skipped (`NOT_RUN`).
- **Open Voice PR (Verified Untouched):** PR #1 — `Nemo Voice Studio P4.2 · Final Customize UI` (`codex/nemo-voice-studio-p42-review` @ `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25`, `OPEN`, `MERGEABLE`, `CLEAN`).
- **DB-001 Current State (ROLLED BACK & CLEAN):** **`ota_1` running U2.3 (`f88adec`, SHA `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, exact read-back + cold boot clean)**, **`V2 = OFF`**, **`Bench Mode = OFF`**, **`Jukebox = stopped`**, `scenarios=50`, `crc_selftest_ok=true`, `music_drops=0`, `uptime_s=32`, `psram_free=593,656 B`, `psram_largest=557,056 B`, `dma_free=24,159 B`, `dma_min=9,051 B`, `dma_largest=11,776 B`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`. `ota_0`, NVS, SD `Library50`, and `v2_approved6` untouched.
- **Decision:** **FPS/PSRAM optimization loop `STOPPED`** · **Wave-1 baseline: `U2.3 (80f2e3ff)` with `V2=OFF`** · **Graphics V2 Gate G8 (`12 FPS`, `30m soak`, `FFT=0`, physical QA) = `HOLD`** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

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
- **Pending Release Gates:** (1) Separate diagnostic A/B trace (Core-0 load / CPU freq / Jukebox track / Wi-Fi PM) explaining U2.3.2's `2.2–2.7×` `read/dec/crc` slowdown while preserving its PSRAM fix, (2) 12 FPS pacing backlog (`p95 <= 95 ms`, `0 underrun`), (3) Bro physical visual/audio/servo sign-off + 80 props / 34 anims review.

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
