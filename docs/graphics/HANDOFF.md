# Nemo Unified Release — M5-A `PARTIAL / BLOCKED` (DB-001 Unplugged) · 48h Dwell `42/576 PASS`

- **Active RC1 Branch:** `release/nemo-unified-rc1` (M5 report `fac94a2`, CI [`52086531118`](https://github.com/Hdchipeo/deskbot/actions/runs/52086531118) `success`)
- **M5-A Real Voice & Fallback Report:** `docs/graphics/Nemo_Release_M5_A_Voice_Report.md` (evidence: `scenarios/dist/nemo_m5_a_voice/`, redacted clean)
  - **PASS (Offline):** Native DSP 6-tone Vietnamese 24 kHz (`1 sess: p95=60.274 ms`, `5 sess: p95=65.818 ms`, `10 sess: 89.658 ms`); segregated `SIMULATOR_ONLY` `pilot_client.py` v2 + native DSP (`5/5` turns, `p50=52.7 ms`, `p95=53.1 ms`, barge-in `3` frames, `dsp_degraded=False`, `0` underrun).
  - **BLOCKED / PENDING RESTORE:** DB-001 was physically picked up & unplugged at `2026-12-27T12:02:51Z` (`IMU picked_up` → `tilted_side -52.0°` → `Errno 6`, `USB_UNPLUGGED`, `Deskbot offline`) right after switching `voice_gateway_config` to LAN mock `:18081` (`fallback_to_xiaozhi=true, hello_timeout_ms=3000`). **Restore immediately to live preflight `mode="xiaozhi"` (`~/.nemo_bench_backups/db001_m5_early_smoke/voice_gateway_m5a_orig.json`) when DB-001 reconnects**, then run real wake/6-tone/multi-turn/barge-in/reconnect/`:18082` timeout fallback & `run_jukebox_rpc_audit.py` (10 cycles `0 ms` settle).
  - **Host Clean:** Lock released, `m5a_gw_token` & temp WAV deleted, ports `:18081`/`:18082` free, Mac volume `6`, `0` diff on `M4_RC1_Manifest.json`/`firmware/`/`cloud/`/`services/`/`app/`.
- **M5 Early Smoke Report:** `docs/graphics/Nemo_M5_Early_Smoke_Report.md` (evidence: `scenarios/dist/nemo_m5_early_smoke/`, redacted clean)
  - **DB-001 Read-Only Verification:** `ota_1` SHA-256 = `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` (**exact frozen U2.3, 0 reflash**), `otadata` active `ota_1` (`seq=30`, CRC OK), private backup in `~/.nemo_bench_backups/db001_m5_early_smoke/` (`chmod 600`).
  - **Staging Cloud Synthetic Smoke:** **`PASS`** (unauth `401`, admin `["stg-bot-01","stg-bot-02"]`, temp `stg-smk-882c` picker/403/Voice preset sync + stale `409`, cleaned & `device_credentials` revoked). DB-001 Cloud Control Plane URL redirect = **`HOLD`** (hardcoded in `deskbot_cloud_bridge.cc` on frozen U2.3).
  - **Phase A/B (RPC ACK & Voice Gateway Switch):** **`PASS`** (exact `req_id` ACK, invalid RPC rejected, LAN mock `:18081` + `pilot_client.py` v2 barge-in `48.5 ms`, `reset` → XiaoZhi MQTT `api.tenclass.net:8883`, original `wss://voice.chotdiy.store/voice` restored; `:18081` closed).
  - **Phase C (11-min Smoke, `V2=OFF`):** **`PASS`** (`664.5 s`, `19` samples, `0` transient events on run 2 — run 1 logged 1× `12s` `jukebox stop` timeout — `13/13` `Library50` play/stop OK, Jukebox coexist OK, `bench_mode` `enable`/`disable` OK, WS reconnect OK, `psram_l≥557,056 B`, `dma_min=9,135 B`, `dma_largest=16,384 B`, `0` serial faults). Acoustic/mic/speaker/wake-word, physical visual/servo & battery auto-sleep = **`NOT_RUN`** (USB-only, no observer).
  - **Teardown:** `voice_gateway_config` restored, `V2=OFF`, `bench_mode=OFF`, `jukebox=stopped`, `scenarios=50`, `uptime_s=1143`, `/tmp/deskbot_db001_bench.lock` released, `NO_SERIAL_HOLDERS`, `PORT_18081_CLOSED`.
- **M4 & M4.1 Reports / Manifest (UNTOUCHED):** `docs/graphics/Nemo_Release_M4_1_CI_Fix_Report.md` · `docs/graphics/Nemo_Release_M4_RC1_Report.md` · `docs/release/M4_RC1_Manifest.json` (`0` diff)
- **Live Isolated Staging (zero prod data, zero paid upgrade):**
  - Studio: `https://staging-deskbot.chotdiy.store` · API: `https://staging-api.chotdiy.store` · Flutter Web PWA: `https://staging-nemo.chotdiy.store/app/`
  - Worker: `deskbot-cloud-staging` (active post-rollback **`3c8bb987-0fb0-4922-8334-ace7633014f0`**) · D1: `deskbot-nemo-db-staging` (`0c1d4a47-5ca0-4292-a070-545e8f63672f`, `0001..0012`) · R2: `deskbot-sd-staging-stg`, `deskbot-voice-previews-stg`
  - Mock Gateway: `http://127.0.0.1:18080` (`task-6513` running) · 48h dwell daemon **`IN_PROGRESS`** (`task-6571`, cycles **`42/576 PASS`**, `failures_total=0`, end `2026-12-29T08:37:17Z`, `scenarios/dist/nemo_m4_rc1/dwell_48h_log.jsonl`)
- **Live Gates:** **G1** `PASS` *(CF Access app `CF_ACCESS_AUD` dashboard pending)* · **G2** `PASS` · **G6** `PASS` (D1 backup `25K` `1efdefd4…` + `wrangler rollback` `fb0547df→3c8bb987` + `8/8` re-verified) · **G5** `HOLD` (no local keystore / no ADP — PWA active) · **G8** `HOLD` (`V2=OFF`).
- **CI (all `SUCCESS`):** RC1 M4.1 Unified [`52083294670`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670) (`4/4` on `ca766f5`) · Integration Unified [`52075178447`](https://github.com/Hdchipeo/deskbot/actions/runs/52075178447) · Android unsigned [`52075113018`](https://github.com/Hdchipeo/deskbot/actions/runs/52075113018) · iOS unsigned [`52075113034`](https://github.com/Hdchipeo/deskbot/actions/runs/52075113034).
- **Merged PRs:** **PR #3 (M0)** `0f355b6` · **PR #1 (M1)** `26b586b` · **PR #2 (M2)** `676b7c6` · **PR #4 (M3/M3.1)** `0f1f3cb`
- **Preserved Backlog Branch:** `origin/backlog/v2-psram-slab-exp` (`8bce3be8b990b1d7865e4d1aab365b10d145ee20`)
- **Frozen Wave-1 Firmware Baseline:** **U2.3** (`f88adecae1433fc81dd2160df35f99ab3e656736`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `4,673,968 B`, `V2=OFF`, **`0 B` diff**)
- **Next Gate — M5 DB-001 Internal = `HOLD` awaiting Bro:** (1) Cloudflare Zero Trust Access app `CF_ACCESS_AUD` (optional for M5, required for prod parity), (2) Android keystore secrets if signed APK needed, (3) DB-001 exclusive lock/power/observer & Gemini budget approval. **`main` / Production / OTA Fleet / Graphics V2 ON = `HOLD`**.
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
