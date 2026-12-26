# Nemo Graphics V2 — Official U3 Attempt 2 DB-001 Results → U2.3 Fix HANDOFF

- **Active Review Branch:** `integration/nemo-voice-graphics-v2`
- **U3 Attempt 2 Report:** `docs/graphics/Nemo_Unified_U3_Attempt2_Report.md` (evidence: `scenarios/dist/nemo_u3_bench/u3_{a2_cold_boot.log,a2_idle_v2off.json,a2_pull_approved6.json,bench_results.json}`)
- **DB-001 Current State:** `ota_1` running **U2.2 (`6b236a1`, SHA `2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`)**, **`V2 = OFF`**, `jukebox=stopped`, `scenarios=50`, `uptime_s=1,248 s` (zero panics/IWDT/I2C errors), **`dma_min=5,123 B`**, **`dma_largest=9,216 B`**, `music_drops_delta=0`. `ota_0` untouched. Backup Rev.12.1 (`cb0640ca…`) intact.
- **Verified PASS on DB-001 (Attempt 2):**
  - Read-back SHA `EXACT_MATCH`, cold boot (`PANIC_PRESENT=False`, `crc_selftest_ok=true`, `sfx_stack_hwm=15,692 B`, `MusicStackFree=3,320 B`), `150 s` `V2=OFF` idle soak (`dma_min=8,127 B`, `drops=0`).
  - LAN `pull_approved6`: **`21/21` files**, `10,254,507 B`, `298.79 s`, `pack_revision="u2-approved6-v1"`, `PORT_8765_CLOSED`, pack rollback `approved6 ↔ raw ↔ pair` OK.
  - `review_required` reject `4/4`, rapid switch monotonic gens `[13,15,17,19,20,22]`, **`Jukebox + V2 Coffee + stop` (`survived=True`, `vol=15`)**, **`Library50` preemption (`pre=0→1`, `scenarios=50`)**.
- **2 Root Causes Caught (Blockers for 12 FPS & 10m Soak):**
  1. **`p5b_canary.py` NGP1 wire-format bug:** omitted `timebase_ms=1000` in `Ngp1Header` (and shifted `Ngp1Entry`), so **all 6 `.ngp` files in `u2-approved6-v1` fail `Ngp1Reader::Open` with `ngp1_bad_raw_cap`**, causing `source="sd_static_fallback"` (`0.00 FPS`).
  2. **`OpenLayer` PSRAM leak on fallback (`deskbot_graphics_v2_compositor.cpp:609`):** failed `OpenClip` never calls `slot.streamer.FreePool()`, trapping `225–437 KiB` PSRAM → `art_studio` `psram_admission_denied` & 10m soak abort at `18.3 s` (`psram_largest=77,824 B`).
- **Decision:** **U2.2 Firmware Stability & U2.1 Preemption = `PASS`** · **6-Scene NGP1 / 12 FPS Gate / 10m Soak = `FAIL` (fix in U2.3)** · **30m Soak & Physical Visual/Audio/Servo = `NOT_RUN`** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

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
