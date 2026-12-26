# Nemo Graphics V2 — Official U2.1 Unified Candidate → DB-001 Bench HANDOFF

- **Active Review Branch:** `integration/nemo-voice-graphics-v2` (branched from `origin/main` `a00e56b`)
- **Merged Sources (originals preserved untouched):**
  - Voice Studio P4 Review: `0d94b53a1b362e36eaae66f26e7c7c42a9c0e6ac` (`aa426b8`)
  - Graphics V2 P0–P7: `012dde7ca56e89335a4b86e07241b72bc94380c7` (`323e4fe`; `dashboard_ui.mjs` regenerated via `npm run build`)
  - D1 `0012` + `DESKBOT_DO` Persistence: `f05ffb2` (U1 report: `81ec36d`)
- **U2.1 Candidate (`nemo-u2-1-rc1`, `2.6.0-nemo.18`, ESP-IDF `v6.0.2`) — supersedes U2/P7b `398d2601…`:**
  - U2.1 Fix Commit: **`50a5965a012fef4633e48a23620e8f1e809d3912`** (`V2CueArbiter` + owner/generation-scoped `DeskbotAudioManager` & servo cancel; removed `StopAll()` from V2 voice preemption)
  - Staged Binary (local, gitignored): `scenarios/dist/nemo_u2_1_candidate/xiaozhi_u2_1_1593d9cc.bin` (`4,674,400 B`, `18.95%` / `19%` OTA free, DIRAM `175,871 B / 51.46%`, `+0 B` vs U2 & Rev.12.2)
  - Candidate SHA-256: **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`** (`SHA256SUMS` digest `6387fe7976e7111305ae359f749e75bc1e3b393657c471300395ef10b147b30e`)
- **U2.1 Report:** `docs/graphics/Nemo_Unified_U2_1_Report.md`
- **Previous U2/P7b Commits & Report (superseded):** `0c7105f`, `da68e42`, `9996c5f` (`docs/graphics/Nemo_Unified_U2_P7b_Report.md`)
- **U1 Report:** `docs/graphics/Nemo_Unified_U1_Report.md`
- **Candidate Bundle:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/` (`nemo-graphics-v2-p5f-rc1`, `131` files hashed, `0` absolute path leaks)
- **Approved-6 Runtime LAN Staging Pack:** `scenarios/dist/nemo_p7_staging_approved6/` (`u2-approved6-v1`, `21` files, `10,254,507 B`, cap `16 MiB`, `SHA256SUMS` digest **`3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`**, `0` `review_required`)
- **Decision:** **U2.1 Offline Candidate, Sanitizer, Regressions & ESP-IDF v6.0.2 Build = `PASS` (Host Release + ASan/UBSan `[ALL PASS]`, `18/18` Sim, `50/50` Library50, `41` Gateway tests OK / `9` skipped)** · **DB-001 Flash & Physical Bench = `HOLD` (chờ duyệt SHA-256 mới `1593d9cc…` + xác nhận nguồn)** · **Merge `main` / Production Deploy / V2-Default-ON = `HOLD`**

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
