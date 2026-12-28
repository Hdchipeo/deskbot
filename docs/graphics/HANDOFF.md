# Nemo Unified Release — P0 Hotfix Recovery Validation **`HOLD` (Repeat USB/VBUS Drop `04:03:17Z`)** · Rollback U2.3 Verified (`80f2e3ff…`)

- **Latest Validation Report:** `docs/graphics/Nemo_P0_Hotfix_Recovery_Validation_Report.md` (`m5_72h_pin.json` = `HOLD_USB_DROP_REPEAT_040317Z`)
  - **Rollback Discrepancy Resolved:** `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_verified_4673968.bin` (`4,673,968 B`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, **`BYTE_IDENTICAL`** to canonical `xiaozhi_u2_3_80f2e3ff.bin`; original `4,674,720 B` backup had `752 B` trailing erased `0xFF` bytes).
  - **Repeat USB/VBUS Drop Evidence:** Attempt #2 10-min smoke reached `321.2 s` (`5m21s`) clean (`0` panic/WDT/brownout, `DMAFree=34,599 B`, `PSRAMLargest=540,672 B`), then dropped at `04:03:17.320Z` (`[Errno 6]`, preserved: `scenarios/dist/p0_hotfix_pilot/evidence_drop2_040317z_serial.log`). Auto-re-enumerated `5m40s` later (`04:08:57Z`, `rst:0x15`, `Saved PC: 0x40388a1e`, **`T=32.9°C` vs `~53°C` steady-state** — confirms physical power/VBUS cut on USB-only `batt=0` port `02120000`, separate from `09:40 ICT` Wi-Fi stall; same `rst:0x15` occurred `6×` on U2.3).
  - **Resume Suites:** `run_p0_hotfix_resume_suites.py` prepared with hard `ok-bench-mock` anti-Gemini guard, **`NOT_RUN`** (held per stop rule). No reflash, no power cycle, no fresh 72h PASS clock.
  - **Live State:** Single-owner logger `task-7614` (`PID=56219`, `lsof` verified) connected on `/dev/cu.usbmodem21201`; Gateway `PID=61392` (`200 ok` local & public); `DB004_IDENTICAL=True`; `V2=OFF`; `sc=50`; RC1 `STAGING_GW=200`; M4 48h dwell `task-6571` **`232/576`** (`ok=true`, `failures_total=2`).
  - **Next Actions:** Bro stabilizes USB cable/dedicated port (or battery buffer) -> rerun 10-min smoke + `run_p0_hotfix_resume_suites.py` -> start fresh 72h M5 clock -> Bro tests IPA `99ccb2df…`, speaker/acoustic barge-in, actual preset **`applied` ACK**, and approves Gemini budget before live soak.

---

# Nemo Unified Release — P0 Mid-Speech Hotfix Pilot **`8162343` FLASHED (`ota_1`)** · Fault/Fallback Verified · Smoke **`PARTIAL`** (DB-001 USB Drop `03:46:53Z`)

- **Active Hotfix Branch:** `hotfix/p0-gemini-midspeech-stall` @ **`8162343d1071460e1dab0e7a295f6709a0d98372`** (`origin/main` `a00e56b`, `release/nemo-unified-rc1` `149e405`, `beta/db001-private-prod` `b521185` untouched)
- **P0 Hotfix Pilot Report:** `docs/graphics/Nemo_P0_MidSpeech_Hotfix_Pilot_Report.md` (pin: `scenarios/dist/p0_hotfix_pilot/m5_72h_pin.json`)
  - **Firmware (`ota_1`):** `c9b280cc73964d5d949fa9985f609c2691413fc36d9ee0d32424672308f59db0` (`4,677,600 B`, `19%` free, ELF `fa63c219…`, **byte-for-byte readback match**); `ota_0` intact (`ver=2.6.0`), U2.3 full backup in `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_full_backup.bin` (`chmod 600`).
  - **Prod Gateway LaunchAgent:** `com.deskbot.nemo-voice-gateway` restored (`PID=61392`, local & public `/healthz` `200`, `NEMO_DSP_DEVICES="deskbot-01"`).
  - **Prod Beta Unsigned iOS IPA:** run [`52215856571`](https://github.com/Hdchipeo/deskbot/actions/runs/52215856571) **`success`**, SHA-256 **`99ccb2df7c12034ee3e656a83ba8a10476e9987ee080c7ad274bb8c940c7aa1e`**.
  - **DB-001 Real Hardware Acceptance (TLS `wss://voice.chotdiy.store/voice` → mock `:8080`, `deskbot-01` only):**
    - Offline suites: Host C++ ASan/UBSan `PASS`, Gateway+DSP `48/48 PASS` (`0` skipped), Flutter `46/46 PASS`, Cloud `165/165 PASS`.
    - Hardware: Gateway stall `5/5` (`2.18–2.80 s`), **firmware monotonic `SpeakingStallWatchdog` `3/3` (`12.29–12.72 s`, `0` deadlocks/reboots)**, barge-in `7/10` (`7/7` woken flushed cleanly), 6 Vietnamese tones **`6/6 PASS`**, real XiaoZhi fallback **`PASS`** (`fallback_count=2`, `in_cooldown=True`), Reconnect Suite 2 `0/10` (overlapped real XiaoZhi fallback; `21/21` TLS sessions closed cleanly).
    - **10-min smoke = `PARTIAL` (`1m25s` clean, then `/dev/cu.usbmodem21201` + Cloud dropped at `03:46:53Z` with no prior panic/WDT/brownout)**. Logger `task-7614` (`PID=56219`) alive waiting to reconnect.
    - **Invariants:** `DB004_IDENTICAL=True`, `V2=OFF`, `sc=50`, RC1 `STAGING_GW=200`, M4 48h dwell `task-6571` **`229/576`** (`ok=true`, `failures_total=2`).
  - **Next Gate:** Reconnect/inspect DB-001 USB power (`03:46:53Z`), finish uninterrupted 10-min smoke, restart fresh 72h M5 clock, Bro ear/live-Gemini checks. **Fleet / OTA Prod / `main` / V2 ON = `HOLD`.**

---

# Nemo Unified Release — M6-Pre DB-001 Private Production Beta **`READY_FOR_BRO`** · 72h Logger `0` Panic · 48h Dwell `197/576`

- **Active Private Beta Branch:** `beta/db001-private-prod` (code SHA `29474a52a2dcaed82d88f2eaeeb133234eae1bf6`; `origin/main` `a00e56b` & `origin/release/nemo-unified-rc1` `149e405` untouched)
- **M6-Pre Report:** `docs/graphics/Nemo_DB001_Private_Production_Beta_Report.md` (evidence: `scenarios/dist/nemo_m6_pre/live_beta_verify.json`)
  - **Scope:** **DB-001 (`deskbot-01`) + Bro's owner account ONLY** (`ownership_version=1`). DB-004 (`deskbot-04`) verified **byte-for-byte immutable** (`mode=xiaozhi`, `config_version=2`, `sound_preset_id=null`, `db004_applied_rows=0`). Graphics V2 **OFF** (`GRAPHICS_V2_ENABLED="false"`). `0` Gemini Live calls, `0` fake ACK.
  - **Production Deploy:** Additive D1 `0010..0012` applied (`577,536 B`, backup `~/.nemo_bench_backups/prod_m6_pre/deskbot-nemo-db-pre-m6pre.sql` `179 KiB` SHA `529269b1…`) · Default-OFF base Worker `7777c03c-0931-496c-bafe-bcbeeeaf66ea` (verified `404` on all Studio endpoints) · Active beta Worker **`e018f8ab-ab1e-49ae-9275-f7a5147b98aa`** (rollback pin **`41f06a92-57fe-47a8-b501-617f5bdf0fe8`**).
  - **Live Fail-Closed Isolation & DSP Preview:** `165/165` Cloud tests PASS (`voice_studio_beta_gate.test.mjs` `3/3`). Live prod: `deskbot-01` `200 OK` (`applied: null`), `deskbot-04/03/02` `404`, `/api/internal/voice-gateway/applied` `deskbot-04` `404`. Gateway RC1 upgraded (PID `25127`, `nemo-voice-dsp` SHA `6a67b51e…`, fixed `cwd` in `run.sh`); `zephyr-b` (`238,700 B`) & `sadachbia-06` (`217,270 B`) return **`200 audio/wav`** (`default_preset_id=null`).
  - **Unsigned iOS IPAs (Sideloadly):**
    - **Prod Beta (`beta/db001-private-prod` @ `29474a5`):** run [`52199480560`](https://github.com/Hdchipeo/deskbot/actions/runs/52199480560), artifact `18012116704`, SHA-256 **`2a7ca95f055e2f3ff2847885306b24f8fb9215a78474cde7fee69f050a47c34b`**, `scenarios/dist/nemo_m6_pre/ios_prod_beta/NemoApp-unsigned.ipa`.
    - **M5-A.3 Staging (`release/nemo-unified-rc1` @ `149e405`):** run [`52197404823`](https://github.com/Hdchipeo/deskbot/actions/runs/52197404823), artifact `18010962393`, SHA-256 **`6313b2bd967531d4c9e199b10e40d6a85fea5a6c279f231a9f3a284e5a7d45df`**, `scenarios/dist/nemo_m5_a_3/ios_sideload/NemoApp-unsigned.ipa`.
  - **Active Background Daemons:** DB-001 72h USB serial logger `task-7093` (PID `18065`, `51` health samples, `0` panic, `0` breach, `dma_min_seen=25,895 B`, `psram_largest_min_seen=557,056 B`, target `2026-12-31T00:47:37Z`) · M4 48h dwell `task-6571` (`197/576`, `failures_total=2` [`55, 184`]) · Staging mock Gateway `task-6513`.
  - **Bro Next Actions:** Sideload prod beta IPA → test `zephyr-b` / `sadachbia-06` preview/apply/sync/rollback → (after budget approval) Gemini Live talk for real `applied` ACK + optional `run_m5_a3_interactive.py`. **Fleet / OTA Prod / `main` / V2 ON = `HOLD`.**
- **Active RC1 Branch:** `release/nemo-unified-rc1` (HEAD `149e405`)
- **M5-A.2 Real Voice & iOS Test Report:** `docs/graphics/Nemo_M5_A_2_Voice_iOS_Test_Report.md` (evidence: `scenarios/dist/nemo_m5_a_2/`, redacted clean)
  - **Part A (DB-001 USB `/dev/cu.usbmodem21201`, `420` serial lines, `0` panic/WDT):** Wake `6/10` (`p50=2163.5 ms`, `p95=2582.3 ms`, `prob=0.198–0.716`, `open_ms=157–1517 ms`), 6-tone `3/6`, multi-turn `3/5` (`p50=323.7 ms`), reconnect `1/2` (total `3/4` w/ M5-A.1), barge-in `0/3` (speaker vol=100 vs Mac vol=78), `:18082` fallback untriggered (`wake` miss); ALL real sessions `dsp_degraded=False`, `0` underrun, `0` preroll drop. Restored `nemo_pilot` `wss://voice.chotdiy.store/voice` (`timeout=6000ms`, serial verified), `uptime_s=1901`, `V2=OFF`, `psram_l=573,440 B`, `dma_min=6,515 B`, Mac vol `3%`, lock released.
  - **Part B (iOS `"Máy chủ này chưa hỗ trợ Giọng của Nemo."`):** Root cause confirmed — iOS defaults to prod (`deskbot-api.chotdiy.store`, `main` `a00e56b` lacks `voice_studio.mjs`/`0011` → `404`); staging returns `200`. Native iOS build **`BLOCKED`** (`NO_XCODE_APP_INSTALLED`, `0 valid identities`, iPhone unplugged; NO ADP).
  - **Part C (Staging Voice Studio `5/5 PASS`):** Published `zephyr-b` (*Nemo Thân Thiện*) & `sadachbia-06` (*Nemo Điềm Tĩnh*), verified `english_practice` fail-safe `bypass`, dual-token Web/App sync, preview fail-closed `404`, stale `409`, honest `applied=null`, clean rollback `stg-bot-01`. PWA mobile login screenshot captured (`scenarios/dist/nemo_m5_a_2/pwa_staging_app.png`, fallback only). Isolated DB-001 pilot backend proposal **`HOLD`**.
  - **M4 Dwell 48h (`task-6571`):** **`190/576`**, `failures_total=2` (`[55, 184]`, transient TLS handshake timeout >15s).
- **M5-A.1 Crash & Real Voice Report (prior):** `docs/graphics/Nemo_Release_M5_A_1_Crash_Voice_Report.md` (evidence: `scenarios/dist/nemo_m5_a_1/`, redacted clean)
  - **Overnight ~04:33 Panic (`ESP_RST_PANIC`, `uptime_s=8913`):** **`ROOT_CAUSE_UNKNOWN`** (no `coredump` partition in `deskbot-16m.csv`, no `COREDUMP` in `sdkconfig`, no SD/NVS crash dump; U2.3 ELF ready on disk; `NO_ESPRESSIF_USB_ATTACHED` so live serial `NOT_RUN`).
  - **Real Acoustic Voice (NO simulator, DB-001 ES7210 mic → `:18081` + native DSP):** `10/10` real hardware sessions (`518–547` Opus frames each, `dsp_profile=zephyr-38-8-p2-f103-v1`, `dsp_degraded=False`, `0` underrun, `0` preroll drop). `PROBE 1/6` triggered (`vol=65`, `dbfs=-18.7`); wake `5/10` (`1949.5–2553.7 ms`), 6-tone `2/6` (`hoi=105.4 ms`, `nang=523.1 ms`, `-44.2/-24.8 dBFS`), multi-turn `1/5` (`625.7 ms`), reconnect **`2/2 PASS`**, barge-in `0/3` (harness `wait_idle(10s)` < `30s` session `idle_timeout`), `:18082` TCP stall `accepted=1` (`PARTIAL`). External speaker/6-tone observer **`NOT_RUN`**; Gemini Live **`HOLD`**.
  - **10-Cycle `stop_scenario` + `jukebox stop` (`0 ms` settle):** **`PASS`** (`10/10`, `0` timeouts, `0` violations, `stop p95=762.0 ms`, `jbox_stop p95=682.2 ms`, `psram_l=573,440 B`, **`dma_min=6,515 B`** > `4 KiB`).
  - **Final DB-001 State (Restored & Verified):** `mode="nemo_pilot"`, `wss://voice.chotdiy.store/voice`, `v2`, `timeout=6000ms`, `cooldown=30s`, `has_token=true`, `uptime_s=960` (`reset_reason="power-on"`, 0 reboots), `V2=OFF`, `jukebox=stopped`, `scenarios=50`, Mac vol `3%`, lock released, `0` diff on `M4_RC1_Manifest.json`/source.
  - **M4 Dwell 48h (`task-6571`):** **`187/576` (`15.74h`)**, **`failures_total=2`** (`cycle 55` & `cycle 184` client-side TLS handshake timeouts >15s against Cloudflare edge, recovered cleanly in `185–187`; `gw_mock_healthz 187/187 OK`).
  - **M5 72h Gate:** **`HOLD`** (re-attach USB serial logger, re-run acoustic barge-in/`:18082` fallback w/ `idle_timeout` aligned, observer/mic check, finish 48h dwell, watch `dma_min=6,515 B`).
- **M5-A Real Voice & Fallback Report (prior):** `docs/graphics/Nemo_Release_M5_A_Voice_Report.md` (evidence: `scenarios/dist/nemo_m5_a_voice/`, redacted clean)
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
  - Mock Gateway: `http://127.0.0.1:18080` (`task-6513` running) · 48h dwell daemon **`IN_PROGRESS`** (`task-6571`, cycles **`190/576`**, `failures_total=2` [`55, 184`], end `2026-12-29T08:37:17Z`, `scenarios/dist/nemo_m4_rc1/dwell_48h_log.jsonl`)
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
