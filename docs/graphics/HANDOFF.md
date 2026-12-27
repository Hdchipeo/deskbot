# Nemo Graphics V2 — U3.1 Complete · DB-001 RELEASED to Voice P4.2 · U2.3.1 SHA Gate HANDOFF

- **Active Review Branch:** `integration/nemo-voice-graphics-v2`
- **U3.1 Report:** `docs/graphics/Nemo_Unified_U3_1_Report.md` (prior: `Nemo_Unified_U3_Attempt3_Report.md`)
- **U3.1 Evidence:** `scenarios/dist/nemo_u3_bench/{u3_a3_reeval.json,u3_1_bench_results.json}` (`u3_a3_bench_results.json` preserved untouched)
- **DB-001 Current State (RELEASED & CLEAN for Voice P4.2):** **`ota_1` running U2.3 (`f88adec`, SHA `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)**, **`V2 = OFF`**, **`Bench Mode = OFF`**, **`Jukebox = stopped`**, `pack_revision="u2-approved6-v2"`, `pack_slot="approved6"`, `scenarios=50`, `uptime_s=3,503 s`, `psram_free=590,448 B`, `psram_largest=524,288 B`, `dma_free=11,931 B`, `dma_min=5,447 B`, `dma_largest=9,728 B`. Host locks: **`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`**. `ota_0`, NVS, SD `Library50` untouched.
- **U3.1 Verified Findings:**
  - **Strict evaluator (`u3_bench_eval.py`, `9/9` unit tests PASS):** checks exact `"sd_nga1"`, `paired_mode=True`, `u2-approved6-v2`, `approved6`, separates func/safety vs perf gate.
  - **Attempt 3 Re-eval (`u3_a3_reeval.json`):** `6/6` functional NGP1 PASS; `5/6` steady func/safety PASS (`art_studio` failed `159,744 B`); `0/6` perf gate (`p95 > 95 ms`); `soak_10m_hw_safety_guards_held=true` (strict flag `false` on old raw counter).
  - **U2.3 `Art Studio 60s` + Jukebox:** `func=PASS` (`sd_nga1`, `pair=True`, **`12.02 FPS`**, `psram_free=220,928–221,328 B`, **`psram_lg=188,416 B`**, `drops=0`, `dma_min=5,447 B`); `perf=FAIL` (`p95=112 ms`, `und=1`).
  - **U2.3 `30m Soak`:** safely aborted at **`447.5 s` (`76/76` live `sd_nga1`, `fb=0`, `drops=0`, `min_dma=5,447 B`)** on **`psram_largest=139,264 B` (`<160 KiB`) while `psram_free=221,752 B` (0-byte leak → pure PSRAM heap fragmentation!)**.
- **Candidate U2.3.1 (Offline Verified, NOT Flashed):** commit `d7b3841`, `scenarios/dist/nemo_u2_3_1_candidate/xiaozhi_u2_3_1_53d3973d.bin` (`4,674,032 B`, **SHA-256 `53d3973dcf8f3bffdf7da48eedd1a4473e6cc63e4fa2f37a0cdf3c08134f84a2`**, `DIRAM 51.46%` `+0 B`, `OTA free 18.95%`, Host Release + ASan/UBSan + `Library50` ALL PASS). Single contiguous PSRAM slab + `Close()` before alloc + `FreeSlotBuffers()` on `CancelScene`.
- **Decision:** **DB-001 handed off CLEAN to Voice P4.2** · **U2.3.1 = `HOLD` awaiting Bro's SHA approval** · **12 FPS Perf Gate (`p95 <= 95 ms`, `0 underrun`) = `FAIL` (backlog)** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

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

- **DB-001 Current:** `ota_1` running **U2.3 (`f88adec`, SHA `80f2e3ff…`)**, **`V2 = OFF`**, `Bench Mode = OFF`, `Jukebox = stopped`, **released to Voice P4.2** (`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`).
- **Known-good Fallback:** Rev.12.1 (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`) and U2.2 (`6b236a1`, `2ad9781b…`).
- **Pending Release Gates:** (1) Bro approval to flash **U2.3.1 (`53d3973d…`)** after Voice P4.2 finishes, then re-run `Art Studio 60s` + full `30m soak >= 300 tr`, (2) 12 FPS pacing backlog (`p95 <= 95 ms`, `0 underrun`), (3) Bro physical visual/audio/servo sign-off + 80 props / 34 anims review.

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
