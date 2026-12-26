# Nemo Unified Integration — U2 / P7b Hardware Candidate Report

- **Branch:** `integration/nemo-voice-graphics-v2` (**NO merge to `main`, NO production deploy, NO DB-001 flash, `V2 = OFF` default**)
- **Candidate ID:** `nemo-u2-p7b-rc1` (`2.6.0-nemo.18`, ESP-IDF **`v6.0.2`**, `esp32s3`)
- **Base U1 Commit:** `81ec36d70d2331e6627f3a190013c76be75b4440`
- **U2/P7b Code Commits:**
  - Firmware & Host Tests: **`0c7105fa35f64fca5959a72e5b75940381235e6e`** — `feat(u2-fw): 6 approved scenes, pull_approved6 & servo/Foley cue sink`
  - Cloud Hardening & Flag Tests: **`da68e422892d926cdbf163b246f7b06d44889542`** — `feat(u2-cloud): production fail-closed D1 0012 & 4 feature-flag tests`
- **Staged Candidate Artifact (local, gitignored):** `scenarios/dist/nemo_u2_p7b_candidate/`
  - Binary: `xiaozhi_u2_p7b_398d2601.bin` (**`4,668,464` B** / `0x473c30`)
  - Binary SHA-256: **`398d260130811801599c9c948b7bff8ba35d2cd4a5efad3270fc57bba0a817bb`**
  - Candidate `SHA256SUMS` digest: `92a447bb991b4a9c1e6203ae2b151edec103073250b59f7f27647f377a2835d3`
- **Approved-6 Runtime Pack:** `scenarios/dist/nemo_p7_staging_approved6/` (`u2-approved6-v1`, **`21` files**, **`10,254,507` B**, cap `16 MiB`, `SHA256SUMS` digest **`3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`**, `0` `review_required`)
- **Decision:** **U2/P7b Offline Candidate & Build = `PASS`** · **DB-001 Physical Flash & Bench = `HOLD` (chờ Bro duyệt SHA-256 `398d2601…` + xác nhận nguồn USB-only/servo rail)** · **Merge `main` / Production Deploy / `V2` Default-ON = `HOLD`**

---

## 1. Technical Changes (U2/P7b)

### 1.1 Scene Registry Expansion (`3` pilot → `6` approved signature scenes)
- `components/deskbot_scenarios/include/deskbot_graphics_v2_types.h`, `deskbot_graphics_v2_director.{h,cpp}`, `deskbot_nga1_reader.{h,cpp}`:
  - Expanded `V2SceneId` & `NgaPackManifest::kMaxScenes = 6U`: `kArtStudio`, `kCoffee`, `kWorkout`, `kWater`, `kCoding`, `kBedtime` (aliases: `s01_morning_coffee`, `s02_drink_water`, `s03_coding`, `s06_sketch`/`sketch`, `s08_bedtime`, `s17_workout`).
  - Preserved `DeskbotEyes` classic style, legacy IDs, and `Library50` untouched.
  - `review_required` assets strictly excluded (`V2SceneFromName` returns `kNone`).
  - `s08_bedtime` uses approved `p080.bin` (`sleep_zzz`, no bed/pillow/blanket).

### 1.2 LAN `pull_approved6` (21 files, isolated staging, atomic activation)
- `components/deskbot_scenarios/include/deskbot_v2_pilot_pull_spec.h` & `firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_v2_pilot_pull.{h,cc}`:
  - Added `PackMode::kApproved6`, `kV2Approved6FileCount = 21U`, `kV2Approved6MaxTotalBytes = 16 MiB`, `kV2PilotMaxSumsBytes = 8192U`, and pinned SHA-256 allowlist (`kV2Approved6TrustedFiles[21]`).
  - Isolated SD directories `/sdcard/media/v2_approved6{,_stage,_prev}`; rejects bad hash/path/pack/size or missing `scene_count == 6U`; never overwrites active pack or `Library50`.
  - Atomic `_stage -> live -> _prev` swap with timeout, cancel, and rollback support.
  - Added `pull_approved6` and `pack_approved6` actions in `HandleGraphicsV2Command` (`esp32-s3-touch-amoled-1.75-deskbot.cc`).

### 1.3 Timeline Servo / Foley Cue Sink & Safety Guards
- Added `V2AudioBus`, `V2ServoCue`, `V2AudioCue`, `V2ServoMappedTarget`, `MapNormalizedServoCue(...)` (soft-limit clamp + vel/accel floor + **`hardware_feedback_available = false`** — never fakes MG90S position/stall feedback), and `IV2CueSink` (`servo_cues[8]`, `audio_cues[8]`).
- `BoardV2CueSink` wired via `display_->SetGraphicsV2CueSink(&v2_cue_sink_)` with:
  - `servo_confirmed_` & `!manual_detached_` safety gates + `motion_mutex_` timeout (`10 ms`).
  - Voice preemption: checks `kDeviceStateIdle` and `HasRecentTts(250 ms)`; immediate `OnAudioCancel` + `OnServoCancel` on cancel/barge-in (`IsVoiceEvent()`).
  - Preserves `v2_owns_bgm_` tracking and volume ducking without altering Jukebox BGM ownership.
- **Typo fixed prior to final build:** corrected `BoardV2CueSink` member/constructor type from `WaveshareEsp32s3TouchAmoled175Deskbot*` to `WaveshareAmoled175Deskbot*` (`2` lines in `esp32-s3-touch-amoled-1.75-deskbot.cc`).

### 1.4 Cloud Production Fail-Closed & Feature-Flag Hardening
- `cloud/deskbot-cloud/src/nemo_graphics_v2_api.mjs`: added `isProductionEnv(env)` returning **`HTTP 503 persistence_unavailable`** when D1 `0012` is missing in production (memory fallback restricted strictly to non-prod/test); gated `POST /graphics-v2/staging/publish` on `GRAPHICS_V2_ENABLED` (`403 graphics_v2_disabled` when OFF).
- `cloud/deskbot-cloud/tests/nemo_graphics_v2.test.mjs`: added prod `503` fail-closed test and behavioral checks across all 4 `VOICE_GATEWAY_ENABLED` × `GRAPHICS_V2_ENABLED` combinations.

---

## 2. Firmware Build & Memory Comparison (ESP-IDF v6.0.2)

- Config verified: `CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y`, `CONFIG_IDF_TARGET="esp32s3"`, `idf_ver = v6.0.2`, `app_ver = 2.6.0-nemo.18`, compiled `Dec 27 2026 04:31:33`.
- Partition table verified: `ota_0 @ 0x20000 (5632K)`, **`ota_1 @ 0x5a0000 (5632K / 5,767,168 B)`**, `nvs @ 0x9000 (16K)`, `otadata @ 0xd000 (8K)`, `assets @ 0xb20000 (4992K)`.
- Runtime invariants kept: **`V2 = OFF` default**, PSRAM reserve `≥ 160 KiB`, DMA headroom `≥ 4 KiB`, full ROM CRC32, `psram_dma_direct = false`.

| Metric | Rev.12.2 (`0302c31`) | U2/P7b (`0c7105f`) | Delta | Headroom |
| --- | ---: | ---: | ---: | --- |
| `xiaozhi.bin` size | `4,659,808 B` | **`4,668,464 B`** (`0x473c30`) | `+8,656 B` (`+0.19%`) | **`1,098,704 B` (`19.05%` free)** |
| DIRAM used | `175,871 B` (`51.46%`) | **`175,871 B` (`51.46%`)** | **`+0 B`** | `165,889 B` free / `341,760 B` |
| Flash Code (`.text`) | — | `3,175,152 B` | — | — |
| Flash Data (`.rodata+.appdesc+.tdata`) | — | `1,350,032 B` | — | — |
| RTC FAST / SLOW | — | `40 B` (`0.49%`) / `36 B` (`0.44%`) | — | `8,152 B` / `8,156 B` free |
| Signed OTA | Unsigned bootstrap | Unsigned bootstrap (`NEMO_RELEASE_KEY` unset) | — | Release scan OK (`0` known keys) |

---

## 3. Verification Matrix (Honest `PASS / FAIL / PARTIAL / NOT_RUN`)

| Suite / Gate | Status | Evidence / Notes |
| --- | --- | --- |
| `u2-approved6-v1` Flat 21-File Pack (`SHA256SUMS`) | **PASS** | `21/21` OK, `10,254,507 B` (`< 16 MiB`), `0` `review_required`, digest `3667f044…` |
| Host Release `deskbot_graphics_v2_test` (incl. U2 6-scene, cues, `SHA256SUMS` +/-) | **PASS** | `[ALL PASS]` (incl. `TestU2Approved6AndCueSink`, `review_required` rejected, `kBargeIn` preemption) |
| Host ASan+UBSan `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS]`, `0` sanitizer errors (`build_asan` cleaned after pass; `12 GiB` disk free) |
| Native Simulator (`deskbot_sim --smoke-test`) | **PASS** | `18/18` sections PASS |
| `Library50` Voice Regression (`deskbot_voice_test`, read-only) | **PASS** | `50 timelines / 88 decoded voices` PASS |
| Cloud `deskbot-cloud` (incl. prod fail-closed `503` + 4 flag combos) | **PASS** | **`151/151` pass**, `0` fail |
| Flutter `app/nemo_app` (`analyze` + `test`) | **PASS** | `0` analyze errors, **`42/42` pass** |
| Scenario Studio (`test_studio_p6.py`) | **PASS** | **`7/7` OK** |
| Asset Pipeline (`tools/asset_pipeline/tests`) | **PASS** | **`59/59` OK** |
| Voice Gateway Python (`tests.test_gateway`) | **PASS** | **`31/31` OK** (venv read-only from `feat-nemo-voice-gateway`) |
| ESP-IDF v6.0.2 Build + Size (`xiaozhi.bin`) | **PASS** | Exit `0`, **`398d2601…`**, `+0 B` DIRAM, `19%` OTA slot free |
| Native Voice DSP Worker (`nemo-voice-dsp`) | **NOT_RUN (U2)** | Verified `10/10` PASS in U1 (`81ec36d`); no DSP code modified in U2/P7b |
| GitHub Actions Native App Build (on U2/P7b push) | **PENDING** | To be checked right after `git push origin integration/nemo-voice-graphics-v2` |
| DB-001 Flash / `pull_approved6` / Physical Servo & Speaker Bench | **NOT_RUN (`HOLD`)** | Blocked pending Bro's approval of SHA `398d2601…` + USB/servo power confirmation |
| DB-001 12 FPS Benchmark / 10m & 30m Soak / Carried Rev.12.2 | **NOT_RUN (`HOLD`)** | Carried Rev.12.2 (`a735cf8a…`, `V2 OFF`) remains `Gate 12 FPS = FAIL`, `Soak = PARTIAL` |
| Production D1 `0012` / Cloud Deploy / Merge `main` | **NOT_RUN** | Out of scope — review branch only |

---

## 4. Rollback Plan & Carried DB-001 State

- **Active DB-001 (unchanged in U2/P7b):** `ota_1 @ 0x5a0000` Rev.12.2 (`0302c31`, `a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147`, **`V2 = OFF`**).
- **Verified Local Backup (SHA re-verified on disk):**
  - **Rev.12.1 (soak-verified `602 s / 146 tr`, known-good fallback):** `~/.nemo_bench_backups/db001_rev12_1_145a023/ota1_rev12_1_cb0640ca.bin` — SHA-256 **`cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`**.
  - **Rev.12:** `~/.nemo_bench_backups/db001_rev12_842d472/ota1_rev12_5a80053b.bin`.
- **Rules for next step (DB-001 Bench):**
  1. Never overwrite `ota_0`, NVS, or `Library50`.
  2. Boot/verify `ota_0` known-good before writing `ota_1 @ 0x5a0000`.
  3. Flash `xiaozhi_u2_p7b_398d2601.bin` **only after** Bro approves SHA-256 `398d260130811801599c9c948b7bff8ba35d2cd4a5efad3270fc57bba0a817bb` and confirms power rail (USB-only for safe flash; external 5V only for physical servo test).
  4. Verify read-back SHA-256, boot with `V2 = OFF`, pull `u2-approved6-v1` over LAN, test 6 scenes + voice preemption + rollback, end with **`V2 = OFF`**.
  5. If any crash/underrun/DMA `< 4 KiB` occurs, restore `ota1_rev12_1_cb0640ca.bin` to `ota_1` or switch boot slot to `ota_0`.

---

## 5. Subtle Edge Cases / Risks to Watch on DB-001 Bench
1. **`BoardV2CueSink::OnAudioCancel(voice_preempt=true)`** calls `audio_mgr_.StopAll()` — confirm during bench that concurrent Jukebox BGM behavior matches expectations when voice interrupts a V2 scene with SFX/Foley.
2. **MG90S Open-Loop Actuation:** `hardware_feedback_available = false` — physical servo travel must be visually/camera-verified within calibrated soft-limits on DB-001; do not treat software target pose as measured position.
3. **Unsigned Bootstrap Image:** Candidate is unsigned (`NEMO_RELEASE_KEY` not set); suitable for bench USB flash only, not production OTA distribution.
4. **Carried Rev.12.2 12 FPS Pacing:** U2/P7b intentionally did not perform extra FPS tuning; measure actual 6-scene steady-state FPS/p95/DMA on DB-001 before considering Rev.13 optimization or V2 default-ON.

---

## 6. GO / HOLD Decision
- **Host / Build / Staging Gate:** **`GO`** (ready for Bro SHA review)
- **DB-001 Flash & Physical Bench:** **`HOLD`** — awaiting explicit approval of SHA-256 **`398d260130811801599c9c948b7bff8ba35d2cd4a5efad3270fc57bba0a817bb`** and power confirmation.
- **Merge `main` / Production Deploy / `V2` Default-ON:** **`HOLD`**
