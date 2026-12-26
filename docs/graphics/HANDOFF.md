# Nemo Graphics V2 — Official U3 DB-001 Attempt 1 Rollback & U2.2 Fix HANDOFF

- **Active Review Branch:** `integration/nemo-voice-graphics-v2`
- **U3 Report:** `docs/graphics/Nemo_Unified_U3_Bench_Report.md`
- **DB-001 Current Healthy State:** **`ota_0`** (`OTA0_RECOVERED` via official `otatool.py switch_ota_partition --slot 0`, `uptime_s=15`, `psram=796,532 B`, `dma_free=28,415 B`, `scenarios=50`, `sd_mounted=true`, `Library50` intact)
- **Attempt 1 Failure (ROLLED BACK):** U2.1 (`1593d9cc…`) passed `ota_1` flash + read-back SHA, **failed cold boot** with Core 0 IWDT panic inside `SetupUI():632` (`ESP_LOGI` → spinlock `0x3fcb5428`) caused by **`8,304 B` stack array** in `RegisterBuiltinPilotTimelines()` overflowing **`8,192 B` `main_task` stack** (plus `2,128 B` in `NgaPackManifest::LoadFromFile()`).
- **U2.2 Candidate Ready (NOT FLASHED — awaiting Bro SHA approval):**
  - Fix Commit: **`6b236a18700c39dbce65d6ae56e7028bd1d4ee0d`** (`director.cpp`: `8,304 B → <= 512 B`; `nga1_reader.cpp`: `2,128 B → 768 B`)
  - Binary: `scenarios/dist/nemo_u2_2_candidate/xiaozhi_u2_2_2ad9781b.bin` (`4,673,440 B`, **`-960 B` vs U2.1**, `18.96%` / `19%` OTA free, DIRAM `175,871 B / 51.46%` `+0 B`)
  - **NEW SHA-256:** **`2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`** (`SHA256SUMS` digest `6b9c4c64d78689097feae08edc886e3b17e92b17539c72caaf22d5248715fb0e`)
- **Approved-6 Pack (`u2-approved6-v1`):** `21` files, `10,254,507 B`, digest `3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`, `21/21 EXACT_MATCH` vs firmware allowlist
- **Backup Rev.12.1:** `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d` (OK)
- **Decision:** **U2.2 Offline / Stack / Sanitizer / `Library50` / ESP-IDF Build = `PASS`** · **DB-001 Re-Flash U2.2 & U3 Phase-2 Bench = `HOLD` (chờ Bro duyệt SHA `2ad9781b…`)** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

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

- **DB-001 Current:** `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), **`V2 = OFF`**, `Gate 12 FPS = FAIL`, `Rev.12.2 Soak = PARTIAL`.
- **Known-good Fallback:** Rev.12.1 (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`).
- **Pending P7 Gates:** (1) Bro art/audio listening sign-off, (2) DB-001 speaker/servo bench validation, (3) Rev.12.2/Rev.13 FPS & soak closure. *(Note: `Library50` binary `deskbot_voice_test` PASSED in P6-A read-only against main checkout `scenarios/dist/library50_voice_v5`.)*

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
