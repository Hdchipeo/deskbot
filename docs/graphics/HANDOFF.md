# Nemo Graphics V2 — U2.3 Candidate Ready → U3 Attempt 3 Gate HANDOFF

- **Active Review Branch:** `integration/nemo-voice-graphics-v2`
- **U2.3 Report:** `docs/graphics/Nemo_Unified_U2_3_Report.md` (prior Attempt 2 report: `docs/graphics/Nemo_Unified_U3_Attempt2_Report.md`)
- **U2.3 Code Commit:** `f88adecae1433fc81dd2160df35f99ab3e656736` (`f88adec`)
- **U2.3 Firmware Candidate:** `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` (`4,673,968 B`, **SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`**, `ESP-IDF v6.0.2`, DIRAM `175,871 / 341,760 B` `51.46%` `+0 B`, OTA free `1,093,200 B` `18.96%`, stack `RegisterBuiltinPilotTimelines=176 B`, `LoadFromFile=816 B`, `OpenLayer=560 B`, `BeginScene=336 B`, `PackSlotName=48 B`)
- **Approved6 Pack:** **`u2-approved6-v2`** (`scenarios/dist/nemo_p7_staging_approved6/`, `21` files, `10,254,507 B`, `SHA256SUMS = b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51`, `0` `review_required`)
- **DB-001 Current State (untouched in U2.3):** **`ota_1` running U2.2 (`6b236a1`, SHA `2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`)**, **`V2 = OFF`**, `jukebox=stopped`, `scenarios=50`, `uptime_s=1,248 s`, `dma_min=5,123 B`, `dma_largest=9,216 B`, `music_drops_delta=0`. `ota_0` untouched. Backup Rev.12.1 (`cb0640ca…`) and SD `Library50` intact.
- **Verified PASS in U2.3 (Offline / Host / Build):**
  - Single canonical NGP1 serializer (`clip_packer.py`), Rev.12-C bit-for-bit match (`0` diff), **28/28 `.ngp` packs rebuilt & deterministic** (`19,382,139 B`), P5-F strict audit `ok=true` (`0` `/Users/` leaks).
  - Real C++ `Ngp1Reader --verify-ngp1-manifest` (Release + ASan/UBSan): **28/28 packs (`1,294` pairs, `886` L3 layers, 100% pixel/CRC/ts parity) + 14 malformed negative tests PASS**.
  - Host Release + ASan/UBSan `deskbot_graphics_v2_test`: **ALL PASS** incl. `120×` `OpenLayer` leak-free stress (`pools=0 workers=0 rss_delta=+16 KiB`, `.ngp` blocked from NGA1 reader), `PackSlotName="approved6"`, `6/6` `u2-approved6-v2` NGP1 playback (`0` errors, `21/21` SHA).
  - Regressions: `Library50` (`50/50`, `88` voices) **PASS**, Cloud **`151/151` PASS**, Flutter **`42/42` PASS**, Voice Gateway Python **`41` OK (`9` skipped)**.
- **Decision:** **`GO` for U3 Attempt 3 (awaiting Bro's approval of U2.3 SHA `80f2e3ff…` + USB-only power confirmation)** · **U3 Attempt 3 DB-001 Bench / 12 FPS / 10m & 30m Soak / Physical Visual-Audio-Servo = `NOT_RUN`** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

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

- **DB-001 Current:** `ota_1` running **U2.2 (`6b236a1`, SHA `2ad9781b…`)**, **`V2 = OFF`**, `U2.3` (`80f2e3ff…`) awaiting SHA approval before U3 Attempt 3 flash.
- **Known-good Fallback:** Rev.12.1 (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`) and U2.2 (`6b236a1`, `2ad9781b…`).
- **Pending U3 Attempt 3 / P7 Gates:** (1) Bro approval of U2.3 SHA `80f2e3ff…` + USB-only power confirmation, (2) DB-001 `u2-approved6-v2` 6-scene NGP1 + 12 FPS + 10m/30m soak, (3) Bro art/audio listening & physical speaker/servo sign-off. *(Note: `Library50` binary `deskbot_voice_test` PASSED read-only against main checkout `scenarios/dist/library50_voice_v5`.)*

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
