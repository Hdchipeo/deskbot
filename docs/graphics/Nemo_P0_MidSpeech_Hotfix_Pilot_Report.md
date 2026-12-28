# Nemo P0 Mid-Speech Stall Hotfix & DB-001 Pilot Report

- **Branch:** `hotfix/p0-gemini-midspeech-stall`
- **Commit SHA (code/tests/firmware/IPA):** `8162343d1071460e1dab0e7a295f6709a0d98372`
- **Date:** 2026-12-28 (UTC `03:15–03:56` / ICT `10:15–10:56`)
- **Scope:** **DB-001 (`deskbot-01`) ONLY** · `Graphics V2 = OFF` · `DB-004` untouched · `RC1 staging` untouched · `origin/main` / fleet OTA untouched
- **Overall Decision:** **`HOLD` (Code/Unit/Fault-Injection/Fallback `PASS`, 10-min smoke `PARTIAL` due to USB/Cloud disconnect at `03:46:53Z`; DB-001 needs reconnect + clean 10-min smoke + Bro ear/live-Gemini checks before restarting 72h M5 clock)**

---

## 1. Root Cause Analysis (Network Trigger vs Recovery Defect Split)

| Layer | Finding | Evidence |
| --- | --- | --- |
| **Trigger (Network/STA-AP)** | DB-001's ESP32-S3 Wi-Fi STA suffered a **silent L2/L3 TX/RX stall** around `09:39–09:46 ICT` (`02:39–02:46 UTC`): remained associated (RSSI `-34 / -39`, zero deauth/disconnect events) while outbound TLS/DNS packets timed out simultaneously on both `voice.chotdiy.store` and `deskbot-api.chotdiy.store`. | Mac mini's M4 48h dwell (`cycles 213–218`) was **100% `ok=true`** during the exact same window — proving the router WAN / Mac mini / Cloudflare origin were NOT down. |
| **Firmware Defect** | `EspSsl::Send()` blocks the Main Task `10,000 ms` per failed send, coalescing `MAIN_EVENT_CLOCK_TICK` bits so a tick-counter watchdog (`12` ticks) would take ~120s instead of 12s. `audio_send_fail_streak_` was non-atomic across `ReceiveTask` / Main Task, and `CloseAudioChannel()` lacked owning-task serialization (risking 10s self-deadlock inside `EspSsl::Disconnect()`). | Audited `esp_ssl.cc`, `websocket_protocol.{h,cc}`, `deskbot_voice_gateway.cc`, `application.{h,cc}` (all fixes confined strictly to git-tracked `firmware/xiaozhi-esp32/main/`, never editing `managed_components/`). |
| **Gateway Defect** | Final transcript retry (`3 × 3.0s + 0.6s = 9.6s`) exceeded teardown drain wait (`3.5s`), risking mid-flight cancellation; `tts stop` lacked an idempotent per-turn guard across racing abort/error/stall/`finally` paths; early auth exits could hit `UnboundLocalError` on local stop helper. | Fixed in `services/nemo-voice-gateway/nemo_gateway/server.py` and verified by 4 new fault-injection tests. |
| **App Defect** | Needed verified reconnect reconciliation + honest `interrupted: true` termination without duplicate bubbles when WS final event and reconnect fetch race. | Verified in `app/nemo_app/test/voice_chat_screen_test.dart` (`46/46` Flutter tests PASS). |

---

## 2. Hardening Changes (`8162343`)

1. **Firmware (`firmware/xiaozhi-esp32/main/`):**
   - Added pure zero-allocation `protocols/voice_stall_guard.h`:
     - `SpeakingStallWatchdog`: monotonic `int64_t` microseconds (`12s` normal stall, `3s` post-abort timeout), immune to coalesced FreeRTOS tick bits.
     - `SendFailureTracker`: atomic streak counter tripping after `2` consecutive failures OR `1` blocking send `>= 5s`.
     - `IdempotentCloseGate`: atomic single-emit close notification and duplicate deferred-close guard.
   - Hardened `WebsocketProtocol` (`websocket_protocol.{h,cc}`): `std::shared_ptr<WebSocket>` protected by `websocket_mutex_` and released outside the lock; off-owner closes dispatched to Main Task via `Application::Schedule` with `weak_ptr<atomic<bool>>` alive guard; `NotifyAudioChannelClosedOnce()`.
   - Hardened `FallbackVoiceProtocol::CloseAudioChannel` (`deskbot_voice_gateway.cc`) to notify `on_audio_channel_closed_()` if the child did not fire synchronously.
   - Hardened `Application` (`application.{h,cc}`): monotonic `CheckSpeakingStallWatchdog()` executed in **both** `MAIN_EVENT_CLOCK_TICK` and immediately on `SendAudio()` failure inside `MAIN_EVENT_SEND_AUDIO`; full `ResetDecoder()` + send-queue drain in `OnAudioChannelClosed` and `RecoverFromStalledSpeaking`.
   - Added host C++20 ASan/UBSan suite `protocols/test_voice_stall_guard.cc`.
2. **Gateway (`services/nemo-voice-gateway/nemo_gateway/server.py`):**
   - Unified final transcript retry (`3 × 1.5s`, backoff `0.25s` -> worst-case `5.0s`) with derived teardown drain wait `max(6.5, budget + 1.5) = 6.5s`; full-queue eviction drops non-final snapshots first.
   - Added idempotent `emit_tts_stop_once(...)` with bounded `stop_sent_turns` across all 5 stop paths (initialized safely before early auth exits), bounded `ws.close()` (`<= 1.0s`), and bounded `provider.cancel_turn()` (`<= 2.0s`).
   - Added 4 deterministic fault-injection tests in `tests/test_gateway.py`.
3. **Flutter App (`app/nemo_app/test/voice_chat_screen_test.dart`):**
   - Added test for concurrent WS disconnect/reconnect fetch + duplicate final `interrupted: true` WS frame (single honest bubble, zero duplicates, no fake ACK).

---

## 3. Pinned Artifacts & Live Deployments

| Component | Identifier / SHA-256 | Notes |
| --- | --- | --- |
| **Git Commit** | `8162343d1071460e1dab0e7a295f6709a0d98372` | Pushed to `origin/hotfix/p0-gemini-midspeech-stall` (`ci-unified-gates.yml` only triggers on `main`/`integration/**`/`release/**`). |
| **Firmware Binary (`ota_1`)** | `c9b280cc73964d5d949fa9985f609c2691413fc36d9ee0d32424672308f59db0` | `4,677,600 B` (`0x475fe0`, `19%` free in `0x580000`), ESP-IDF `v6.0.2`. **Byte-for-byte readback MATCH (`OTA1_READBACK_SHA_MATCH=TRUE`)**. |
| **Firmware ELF** | `fa63c219c8d14803261bd84741e5338e43b22167709ec5c298b51e61b97ac6c6` | Confirmed in DB-001 boot banner (`ELF file SHA256: fa63c219c...`). |
| **Pre-Flash `ota_0` (Rollback)** | `ver=2.6.0`, `elf_sha=a1ddd87ddb3c9e0c...` | Verified intact header (`0xe9`, magic `0xabcd5432`); **UNTOUCHED**. |
| **Pre-Flash `ota_1` Backup** | `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_full_backup.bin` | `4,674,720 B`, U2.3 ELF backed up (`2ea47831…`), `chmod 600`. |
| **Prod Gateway LaunchAgent** | `com.deskbot.nemo-voice-gateway` (`PID=61392`) | Restored & healthy: local `http://127.0.0.1:8080/healthz` `200`, public `https://voice.chotdiy.store/healthz` `200`, `NEMO_DSP_DEVICES="deskbot-01"`. |
| **Unsigned Prod Beta iOS IPA** | `99ccb2df7c12034ee3e656a83ba8a10476e9987ee080c7ad274bb8c940c7aa1e` | GH Actions run [`52215856571`](https://github.com/Hdchipeo/deskbot/actions/runs/52215856571) **`success`** · `scenarios/dist/p0_hotfix_pilot/ios_prod_beta/NemoApp-iOS-unsigned-ipa/NemoApp-unsigned.ipa` (matches `ios-build-provenance.json`). |
| **Prod Worker (unchanged)** | `e018f8ab-ab1e-49ae-9275-f7a5147b98aa` | Rollback pin `41f06a92-57fe-47a8-b501-617f5bdf0fe8`. |

---

## 4. Offline Regression & Hardware Acceptance Results

### 4.1 Offline Test Suites
- **Host C++ ASan/UBSan (`test_voice_stall_guard.cc`):** `PASS` (`-Wall -Wextra -Werror`, zero findings)
- **Gateway + Native DSP (`test_gateway.py` + `test_voice_dsp.py`):** `48/48 PASS` (`38` Gateway + `10` DSP with `NEMO_DSP_TEST_WORKER`, `0` skipped; `gateway_barge_in clean=20/20 mock_stop_p95_ms=1.297`)
- **Flutter (`flutter test`):** `46/46 PASS`
- **Cloud (`npm test`):** `165/165 PASS`
- **ESP-IDF `v6.0.2` isolated build:** `PASS` (`0` warnings/errors on edited files)

### 4.2 DB-001 Real Hardware Acceptance (End-to-End TLS `wss://voice.chotdiy.store/voice` → Isolated Mock `:8080`, `deskbot-01` Only)
*Why `:8080` mock swap instead of LAN `ws://`?* Confirmed `cloud/deskbot-cloud/src/worker.mjs:938` intentionally blocks non-`get` `voice_gateway_config` on `/ws/client` (`"Reserved command"`), and remote D1 confirmed `deskbot-01` is the **only** device on `nemo_pilot` (`deskbot-04` is on `xiaozhi`). Zero access controls bypassed, zero NVS mutations, zero DB-004 impact.

> **Disclosure:** During the first bench attempt (`task-7638`), before discovering `worker.mjs:938` rejected `voice_gateway_config set`, DB-001 remained pointed at live Gemini for ~30s and completed **3 clean real Gemini turns** (`03:23:46–03:24:11 UTC`, `speaking -> listening -> idle`, `0` errors/panics). `task-7638` was immediately killed and macOS volume restored; **zero** further Gemini API calls occurred during the entire pilot.

| Suite | Result | Measured Evidence | Status |
| --- | --- | --- | --- |
| **Cold Boot (`ota_1`)** | Clean boot, `ELF SHA256 fa63c219c...` | `V2=OFF`, `crc_selftest_ok=True`, `sc=50`, `psram_largest=573,440 B`, `dma_min=16,647 B`, `0` panic/WDT | **`PASS`** |
| **Fault Recovery — Gateway Stall (`1–5`)** | `5/5` recovered | `2.18–2.80 s` (`Server barge-in interrupt received`, `speaking -> listening`, `0` reboots) | **`PASS`** |
| **Fault Recovery — Firmware Monotonic Watchdog (`6, 9, 10`)** | `3/3` recovered | `FAULT 6`: `12.72 s`; `FAULT 9`: `12.69 s`; `FAULT 10`: `12.29 s` (`Recovering from stalled speaking (speaking_stall)`, `WS: Websocket disconnected`, `speaking -> idle`, `0` deadlocks/reboots) | **`PASS`** |
| **Fault Recovery — Overall (`10` target)** | `8/10` (`p95=12,719.9 ms`) | `FAULT 7–8` missed wake because DB-001 entered real XiaoZhi fallback conversation (`03:28:43–03:39:26 UTC`) | **`PARTIAL`** |
| **Barge-In (server-injected `interrupted`)** | `7/10` (`7/7` woken) | All `7` woken trials logged `Server barge-in interrupt received, flushing speaker immediately` → `speaking -> listening`; `1–3` missed while on XiaoZhi fallback | **`PARTIAL`** |
| **6 Vietnamese Tones (`ma/má/mà/mả/mã/mạ`)** | `6/6` | `open=4635–5452 ms`, `sp=True`, `speaking -> listening` | **`PASS`** |
| **Real XiaoZhi Fallback (`:8080` down → `502`)** | Triggered cleanly | `serial_unavailable=True`, `serial_opening_fallback=True`, `serial_opened_fallback=True`, `fallback_count=2`, `primary_fail_streak=1`, `in_cooldown=True`, `active_transport='xiaozhi'` | **`PASS`** |
| **Reconnect Suite (`10` target)** | `0/10` in Suite 2 window | Suite 2 overlapped active XiaoZhi fallback (`03:28:43–03:39:26 UTC`). Separately, `21/21` mock sessions opened/spoke/closed cleanly (`providers_created=21`, `provider_close=21`, zero leaks). | **`PARTIAL`** |
| **Post-Flash 10-Min Clean Smoke** | `1m25s` clean before drop | Healthy up to `03:46:52Z` (`FreeHeap=629,476`, `DMAFree=35,195`, `PSRAMLargest=557,056`, `music_drops=0`, `sc=50`, `panic=0`, `guard_breach=0`); USB `/dev/cu.usbmodem21201` + Cloud disappeared at `03:46:53Z` with no prior panic/WDT/brownout | **`PARTIAL`** |
| **USB Stability Note (`rst:0x15`)** | `1` reset at `03:43:56–03:44:29Z` | `rst:0x15 (USB_UART_CHIP_RESET)`, `Saved PC: 0x40388a1e` (`esp_cpu_wait_for_intr` — idle task, NOT panic/WDT). Same `rst:0x15` pattern occurred `6×` on U2.3 prior to flash. | **`PARTIAL`** |
| **Speaker Ear Quality & Acoustic Barge-In** | Awaiting Bro | Needs physical human listening & spoken barge-in | **`NOT_RUN`** |
| **Live Gemini Soak (post-budget)** | Awaiting Bro | Only 3 accidental turns at `03:23:46–03:24:11Z` (all clean); no authorized live soak yet | **`NOT_RUN`** |
| **DB-004 & RC1 Staging Isolation** | Untouched | `DB004_IDENTICAL=True`; RC1 `STAGING_GW=200`; M4 48h dwell `229/576` (`ok=true`, `failures_total=2`) | **`PASS`** |

---

## 5. Rollback Plan

1. **Firmware `ota_1` rollback to U2.3:** Stop `task-7614` logger, flash `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_full_backup.bin` to `0x5a0000`, verify readback SHA, restore `xiaozhi_u2_3.elf`, restart logger.
2. **Standby `ota_0`:** Intact (`ver=2.6.0`, `elf_sha=a1ddd87ddb3c9e0c...`) if `ota_1` is ever invalidated.
3. **Gateway LaunchAgent:** Restore `~/.nemo_bench_backups/p0_hotfix_pilot/run.sh`, run `launchctl kickstart -k gui/$(id -u)/com.deskbot.nemo-voice-gateway`, verify `/healthz` `200`.
4. **Prod Worker:** Unchanged (`e018f8ab`); rollback pin `41f06a92-57fe-47a8-b501-617f5bdf0fe8` if ever needed.

---

## 6. Evidence Paths & Next Steps

- **Evidence (redacted/local):**
  - `scenarios/dist/p0_hotfix_pilot/p0_hotfix_hw_bench_results.json`
  - `scenarios/dist/p0_hotfix_pilot/bench_gateway_events.jsonl`
  - `scenarios/dist/p0_hotfix_pilot/bench_gateway_stderr.log`
  - `scenarios/dist/p0_hotfix_pilot/m5_72h_pin.json`
  - `scenarios/dist/p0_hotfix_pilot/ios_prod_beta/NemoApp-iOS-unsigned-ipa/NemoApp-unsigned.ipa`
  - `scenarios/dist/p0_hotfix_pilot/pre_flash_u2_3_serial_72h.log` (archived U2.3 forensic log)
- **Before moving `HOLD` → `GO`:**
  1. Check DB-001 USB cable/power (`03:46:53Z` disconnect; `/dev/cu.usbmodem21201` currently absent).
  2. Complete 10-min uninterrupted post-flash smoke and restart fresh 72h M5 clock (logger `task-7614` is alive and waiting to auto-reconnect).
  3. Bro sideloads updated IPA (`99ccb2df…`), checks speaker ear quality & acoustic barge-in, and approves Gemini Live budget for live soak.
  4. Do **NOT** OTA fleet, push/merge `main`, or enable `Graphics V2` yet.
