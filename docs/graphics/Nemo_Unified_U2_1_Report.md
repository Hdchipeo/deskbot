# Nemo Unified Integration — U2.1 Owner-Scoped Cue Cancellation Report

- **Branch:** `integration/nemo-voice-graphics-v2` (**NO merge to `main`, NO production deploy, NO DB-001 flash, `V2 = OFF` default**)
- **Base Commit:** `9996c5fe22f2a34c1147ca9051e0ddad548336b9` (U2/P7b `nemo-u2-p7b-rc1`, SHA `398d2601…` — **superseded**)
- **U2.1 Code Commit:** **`50a5965a012fef4633e48a23620e8f1e809d3912`** — `fix(u2.1-fw): owner/generation-scoped V2 audio & servo cue cancellation`
- **Candidate ID:** **`nemo-u2-1-rc1`** (`2.6.0-nemo.18`, ESP-IDF **`v6.0.2`**, `esp32s3`)
- **Staged Candidate Artifact (local, gitignored):** `scenarios/dist/nemo_u2_1_candidate/`
  - Binary: `xiaozhi_u2_1_1593d9cc.bin` (**`4,674,400` B** / `0x475360`)
  - Binary SHA-256: **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`**
  - Candidate `SHA256SUMS` digest: `6387fe7976e7111305ae359f749e75bc1e3b393657c471300395ef10b147b30e`
- **Approved-6 Runtime Pack (unchanged):** `scenarios/dist/nemo_p7_staging_approved6/` (`u2-approved6-v1`, `21` files, `10,254,507 B`, digest **`3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`**, `0` `review_required`)
- **Decision:** **U2.1 Offline Audit, Host Sanitizer, Regressions & ESP-IDF v6.0.2 Build = `PASS`** · **DB-001 Flash & Physical Bench = `HOLD` (chờ Bro duyệt SHA-256 mới `1593d9cc…` + xác nhận nguồn an toàn)** · **Merge `main` / Production Deploy / `V2` Default-ON = `HOLD`**

---

## 1. Audit Findings (U2/P7b `9996c5f`)

1. **`BoardV2CueSink::OnAudioCancel(generation, voice_preempt)`** unconditionally called **`audio_mgr_.StopAll()`** when `voice_preempt == true`, which stopped Channel A (Jukebox / Alarm / manual BGM), Channel B (WakeAck / Alarm one-shot / Library50 / legacy audio), `engine_` synth cues, and deferred explicit audio.
2. **`BoardV2CueSink::OnAudioCue / OnAudioDuck / OnAudioCancel`** ignored `generation`, allowing stale cues/ducks/cancels from an earlier scene generation to mutate or stop the newly active scene or steal/restore volume on Channel A after Jukebox/Alarm took over.
3. **`BoardV2CueSink::OnServoCancel`** unconditionally commanded `motion_.SetTargetPose(0, 0, 320 ms)` whenever `servo_confirmed_ && !manual_detached_`, risking yanking the head away from **Quiet-Listen `(0, +9 deg)`**, **Library50 scene servo ownership**, or **touch/IMU/manual/auto-cal** poses even when V2 never owned the servo.

---

## 2. Changes Implemented (U2.1)

### 2.1 Portable `deskbot::V2CueArbiter`
- Added [deskbot_v2_cue_arbiter.h](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/components/deskbot_scenarios/include/deskbot_v2_cue_arbiter.h) (header-only, zero heap allocation, no ESP-IDF dependency).
- Maintains **separate watermarks** for audio and servo (`audio_high_gen_`/`audio_cancelled_gen_` vs `servo_high_gen_`/`servo_cancelled_gen_`), because `GraphicsV2Director::CancelActive()` calls `OnAudioCancel(gen)` and `OnServoCancel(gen)` back-to-back with the same `gen`.
- Strictly rejects `generation == 0`, old/cancelled generations (`stale_cues_ignored`, `stale_cancels_ignored`), and non-owner duck/cancel calls.
- Never calls `StopAll()`. On `OnAudioCancel(gen, vp)`: stops only `ambience_owner_gen_ == gen` and `sfx_owner_gen_ == gen`.
- On `OnServoCancel(gen, vp)`: no-op unless `servo_owner_gen_ == gen`; sets `return_to_neutral = !vp && !IsVoiceOrTtsBusy() && !IsAlarmRinging()`.

### 2.2 Owner/Generation-Scoped APIs in `DeskbotAudioManager`
- Updated `deskbot_audio_manager.{h,cc}` with `v2_sfx_owner_gen_` and `v2_bgm_owner_gen_` (both `std::atomic<uint32_t>`), all guarded by `api_mutex_`:
  - `PlayV2Sfx(gen, rel_path, vol, prio)` — idle/no-TTS/no-`voice_owner_`/no-`explicit_playing_`/no-`engine_.IsPlaying()` only; uses Channel B priority gating so Alarm/WakeAck/Explicit/Library50 always win.
  - `StopV2Sfx(gen)` — stops **only** `sd_audio_.Stop()` if `v2_sfx_owner_gen_ == gen`. Never touches Channel A, `engine_`, `voice_owner_`, or `pending_explicit_`.
  - `StartV2Ambience(gen, rel_path, vol, loop, sleep_ms)` — refuses to steal Channel A from non-V2 BGM (Jukebox/Alarm/manual).
  - `SetV2AmbienceVolume(gen, vol)` — only adjusts Channel A volume if `v2_bgm_owner_gen_ == gen && sd_audio_.IsBgmPlaying()`; otherwise clears stale ownership and returns `false`.
  - `StopV2Ambience(gen)` — stops **only** `sd_audio_.StopBgm()` if `v2_bgm_owner_gen_ == gen`.
  - `IsNonV2BgmActive()` — returns `bgm_playing_ && v2_bgm_owner_gen_ == 0`.
- **Mandatory ownership invalidation on every non-V2 mutation path:** `StartBgm`, `StopBgm`, `StopAll`, `stop_bgm_req_`, `stop_all_req_`, `TryStartSdCueLocked`, `PlayCue` (synth preempt), `PlayExplicitCueByName`, `PlayExplicitSdFile`, `PlaySdFile`, `ServiceSceneVoiceLocked`, `CancelSceneVoiceLocked`, `TryDispatchPendingExplicitLocked`, `PlayWakeAck`, `SetDeviceState(kListening/kSpeaking)`, `SetExternalMusicActive(true)`, `SetSoundPack`, `HasRecentTts` preempt in `RunTaskLoop`, and natural EOF in `RunTaskLoop`.

### 2.3 `BoardV2CueBackend` & Servo Ownership Invalidation
- Replaced `BoardV2CueSink`, `v2_owns_bgm_`, and `v2_bgm_base_vol_` in `esp32-s3-touch-amoled-1.75-deskbot.cc` with `BoardV2CueBackend` + `V2CueArbiter` + `v2_servo_owner_gen_`, wired into `display_->SetGraphicsV2CueSink(&v2_cue_arbiter_)`.
- Added `IsServoAvailableForV2Locked()` checking `servo_confirmed_`, `!manual_detached_`, `!manual_open_`, `!needs_rest_`, `!servo_test_hold_`, `!auto_panel_`, `!Auto::Running(auto_stage_)`, `!overlay_servos_detached_`, `!imu_was_detached_`, `imu_safety_detach_ticks_ == 0`, `esp_timer_get_time() >= resume_after_us_`, and `!motion_.IsSceneOwned()`.
- Bounded neutral return through `MapNormalizedServoCue(..., 90.0f, 240.0f)` (`hardware_feedback_available = false`).
- Cleared `v2_servo_owner_gen_` across **all** non-V2 `motion_` ownership paths (`EmergencyDetach`, `SetDeviceState`, `SetSceneReference`, legacy `SetTargetPose`, `PlayGesture`, `PlayEmotion`, `AutoCal`, touch/IMU reactions).

---

## 3. Firmware Build & Memory Delta (ESP-IDF v6.0.2)

- Config verified: `CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y`, `CONFIG_IDF_TARGET="esp32s3"`, `idf_ver = v6.0.2`, `app_ver = 2.6.0-nemo.18`, `Release scan OK, known keys checked: 0`.
- Note on `esp_app_desc` compile timestamp: incremental Ninja build kept the unchanged `app_desc` object timestamp (`Dec 27 2026 04:31:33`); the binary hash **`1593d9cc…`** reflects the newly linked U2.1 code (`deskbot_music_jukebox.cc.obj`, `deskbot_audio_manager.cc.obj`, `esp32-s3-touch-amoled-1.75-deskbot.cc.obj`).

| Metric | Rev.12.2 (`0302c31`) | U2/P7b (`0c7105f`) | U2.1 (`50a5965`) | Delta vs U2 / Headroom |
| --- | ---: | ---: | ---: | --- |
| `xiaozhi.bin` size | `4,659,808 B` | `4,668,464 B` | **`4,674,400 B`** (`0x475360`) | `+5,936 B` (`+0.13%`) · **`1,092,768 B` (`18.95%` / `19%` free)** in `ota_1` |
| DIRAM used | `175,871 B` (`51.46%`) | `175,871 B` (`51.46%`) | **`175,871 B` (`51.46%`)** | **`+0 B`** · `165,889 B` free / `341,760 B` |
| Flash Code (`.text`) | — | `3,175,152 B` | `3,181,012 B` | `+5,860 B` |
| Flash Data | — | `1,350,032 B` | `1,350,096 B` | `+64 B` |
| RTC FAST / SLOW | — | `40 B` / `36 B` | `40 B` (`0.49%`) / `36 B` (`0.44%`) | `8,152 B` / `8,156 B` free |
| Signed OTA | Unsigned bootstrap | Unsigned bootstrap | Unsigned bootstrap (`NEMO_RELEASE_KEY` unset) | Bench USB only |

---

## 4. Verification Matrix (Honest `PASS / FAIL / PARTIAL / NOT_RUN`)

| Suite / Gate | Status | Evidence / Notes |
| --- | --- | --- |
| Host Release `deskbot_graphics_v2_test` (incl. `TestU21OwnerScopedCueArbiter`: 9 scenarios) | **PASS** | `[ALL PASS]` — covers `scene→voice`, `scene→scene`, `Jukebox+scene+voice`, `alarm+scene` (before & mid-scene steal), `Library50` Ch B protection, duck/restore & stolen-Ch-A guard, repeated/`gen=0`/stale callbacks, servo soft-limit/no-fake-feedback/detached, `kFallback` |
| Host ASan+UBSan `deskbot_graphics_v2_test` (`build_asan`) | **PASS** | `[ALL PASS]`, `0` sanitizer errors (`build_asan` cleaned; `12Gi` disk free) |
| Native Simulator (`deskbot_sim --smoke-test`) | **PASS** | `18/18` sections PASS |
| `Library50` Voice Regression (`deskbot_voice_test`, read-only) | **PASS** | `PASS 50 timelines / 88 decoded voices; PCM cache 10192052 bytes` |
| Voice Gateway Python (`tests.test_gateway` + `tests.test_voice_dsp`) | **PASS (9 skipped)** | `Ran 41 tests in 10.575s, OK (skipped=9)` — 9 DSP worker tests skipped (worker binary not built in U2.1) |
| ESP-IDF v6.0.2 Build + Size (`xiaozhi.bin`) | **PASS** | Exit `0`, **`1593d9cc…`**, `+0 B` DIRAM, `18.95%` (`19%`) OTA free |
| `u2-approved6-v1` Flat Pack (`21/21 SHA256SUMS`) | **PASS** | Unchanged from U2 (`3667f044…`, `0` `review_required`) |
| Native Voice DSP Worker (`nemo-voice-dsp`) | **NOT_RUN (U2.1)** | Verified `10/10` PASS in U1 (`81ec36d`); no DSP code modified |
| Cloud / Flutter Suites | **NOT_RUN (U2.1)** | Verified in U2 (`151/151` Cloud, `42/42` Flutter); no Cloud/Flutter code modified |
| DB-001 Flash / `pull_approved6` / Physical Servo, Speaker & Preemption Bench | **NOT_RUN (`HOLD`)** | Awaiting Bro approval of SHA-256 **`1593d9cc…`** + USB/external 5V servo power confirmation |
| DB-001 12 FPS Benchmark / 10m & 30m Soak / Carried Rev.12.2 | **NOT_RUN (`HOLD`)** | Carried Rev.12.2 (`a735cf8a…`, `V2 OFF`) remains `Gate 12 FPS = FAIL`, `Soak = PARTIAL` |
| Production D1 `0012` / Cloud Deploy / Merge `main` | **NOT_RUN** | Out of scope — review branch only |

---

## 5. Rollback Plan & Carried DB-001 State

- **Active DB-001 (unchanged in U2.1):** `ota_1 @ 0x5a0000` Rev.12.2 (`0302c31`, `a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147`, **`V2 = OFF`**).
- **Verified Local Backup (SHA re-verified on disk):** `~/.nemo_bench_backups/db001_rev12_1_145a023/ota1_rev12_1_cb0640ca.bin` — **`cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`** (Rev.12.1, soak-verified `602 s / 146 tr`).
- **Flash/Bench Protocol (only after approval):**
  1. Never overwrite `ota_0`, NVS, or `Library50`.
  2. Boot/verify `ota_0` known-good before flashing `ota_1 @ 0x5a0000`.
  3. Flash `xiaozhi_u2_1_1593d9cc.bin` (`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`), verify read-back SHA-256, boot with **`V2 = OFF`**.
  4. Pull `u2-approved6-v1` over LAN, verify `21/21` SHA, test physical preemption (`scene→voice`, `Jukebox+scene+voice`, `alarm+scene`, `Library50`, servo limits), end with **`V2 = OFF`**.
  5. On any crash/underrun/DMA `< 4 KiB`, restore `ota1_rev12_1_cb0640ca.bin` to `ota_1` or switch boot slot back to `ota_0`.

---

## 6. Edge Cases & Remaining Physical Checks
1. **FreeRTOS mutex/race verification on real ESP32-S3:** Host tests cover `V2CueArbiter` + faithful Channel A/B state machine; real dual-core contention between `deskbot_sfx` (`Core 1`), `deskbot_motion`, LVGL timer, and `Application` voice task must be verified on DB-001.
2. **Audio/BGM restoration check on hardware:** Verify `OnAudioDuck`/`SetV2AmbienceVolume` and `SetBgmDucking` interaction during real TTS barge-in while both Jukebox and V2 Foley are active.
3. **MG90S Open-Loop Actuation:** `hardware_feedback_available = false` — confirm physical travel and Quiet-Listen pose by camera/eye.
4. **Unsigned Bootstrap Binary:** Bench USB flash only (`NEMO_RELEASE_KEY` not set).

---

## 7. GO / HOLD Decision
- **Host / Sanitizer / Regressions / Build / Staging:** **`GO`** (supersedes U2 `398d2601…`)
- **DB-001 Flash & Physical Bench:** **`HOLD`** — awaiting explicit approval of SHA-256 **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`** and safe power confirmation (USB-only for flash; external 5V for servo test).
- **Merge `main` / Production Deploy / `V2` Default-ON:** **`HOLD`**
