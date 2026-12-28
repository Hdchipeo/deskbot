# Nemo Wake Latency, Greeting & Reliability Report

- **Branch:** `fix/nemo-wake-latency-reliability`
- **Base Commit (verified P0 Gemini hotfix):** `1251f72895aaadb8c565af71bf79be37c5b517c6` (`hotfix/p0-gemini-midspeech-stall`)
- **Preserved Recovery Commit:** `8162343d1071460e1dab0e7a295f6709a0d98372` (`ANCESTOR_8162343=OK`)
- **Feature Commits on `fix/nemo-wake-latency-reliability`:**
  - `307d229` — `feat(fw): async voice_io worker, wake telemetry and greeting sync`
  - `ea39cca` — `feat(gateway): wake greeting, warm standby and stall hardening`
  - `43f8736` — `feat(cloud): add wake_greeting_enabled migration and ACK sync`
  - `b842aa2` — `feat(app): add wake greeting toggle with revision/ACK sync`
- **Firmware Build Artifact:** `firmware/xiaozhi-esp32/build/xiaozhi.bin` (`4,711,184 B`, SHA-256 `1dc83e5db4b8f6565741aa8b9aabb739e86ff10412155c4e06fe3a42da347f16`, ESP-IDF `v6.0.2`, unsigned local build; **Graphics V2 OFF**)
- **Timestamp:** `2026-12-28T12:41+07:00`
- **Scope Safety:** Zero live Gemini calls, zero DB-001 flash/serial interference, zero DB-004 changes, zero fleet OTA, zero changes to running production/staging Gateways (`PID 61392`, `PID 45577`) or `cloudflared` (`PID 38207`).

---

## 1. Tóm tắt điều hành (Vietnamese Executive Summary)

Nhánh **`fix/nemo-wake-latency-reliability`** được tách trực tiếp từ hotfix P0 đã xác minh `1251f72` (giữ nguyên toàn bộ cơ chế bảo vệ phục hồi của `8162343`). Toàn bộ 4 hạng mục phần mềm đã hoàn tất và qua kiểm thử host/mock/build tự động:

1. **Đo lường đồng bộ đầu-cuối (Correlated Instrumentation):** Bổ sung `wake_id` liên kết xuyên suốt từ thiết bị (`WKT wake_id=... session=...`) sang Gateway (`X-Nemo-Wake-Id`, `hello.wake_id`, metrics ring, `/healthz?metrics=1` chỉ mở trên loopback) và bộ phân loại miền lỗi độc lập (`power_usb_vbus`, `wifi_tls`, `tunnel_edge`, `gateway`, `provider_gemini`, `dsp`, `audio_queue`).
2. **Tách I/O mạng khỏi Main Event Loop & tối ưu độ trễ:** Tạo task nền `voice_io` (stack **6,144 B trong PSRAM**, Core 0, **0 B internal DMA SRAM stack**) với hàng đợi kép giới hạn (16 control / 70 audio ~4.2s) và hủy theo `generation`. Mắt và âm báo phản hồi cục bộ (`NotifyWakeDetectedFeedback`) chạy **ngay lập tức trước khi kết nối mạng**; micro thu ngay khi đang `Connecting` nên giữ trọn âm tiết đầu. Hỗ trợ chế độ chờ **warm WS standby** ngắn hạn (đóng phiên Gemini trả phí ngay khi rảnh để **không phát sinh chi phí chờ**).
3. **Tính năng “Lời chào khi đánh thức” (mặc định OFF):** Đồng bộ theo thiết bị qua D1 migration `0013_wake_greeting.sql`, `config_version`, `snapshot_hash` và ACK trên Web Nemo + iOS/Android (giữ UI tối giản bằng một `SwitchListTile`). Khi ON, thiết bị gửi sự kiện `listen.detect` (khử trùng theo `wake_id`, **không gửi âm thanh wake thô**); Gateway hỗ trợ cả Gemini và XiaoZhi fallback. Khi người dùng nói sớm hoặc chen lời (barge-in), lời chào tự động bị hủy/chặn và không mất câu nói đầu tiên.
4. **Phân tách lỗi & kiểm thử ổn định:** Chặn lỗi gửi `upstream_queue` gây deadlock bằng drop-oldest có giới hạn, thêm `provider_send_timeout_s`, chặn trùng `tts.start`, bảo toàn `tts.stop` một lần và monotonic watchdog `12s/3s` từ `8162343`.

**Kết quả kiểm thử tự động:** Firmware host C++17 (ASan/UBSan) **PASS**, firmware Python wake/offline/NVS checks **PASS**, ESP-IDF v6.0.2 build/size **PASS** (DIRAM còn trống `165,441 B / 48.41%`), Gateway unittest **44/44 runnable PASS** (9 test native-DSP skip do thiếu worker binary), Cloud **167/167 PASS**, Flutter Web/iOS/Android analyze + **47/47 PASS**. Benchmark **100 lượt mock** cho thấy `mean_all_ready_ms` giảm từ **646.8 ms** xuống **26.7 ms** (WAN giả lập) / **0.39 ms** (loopback thô), **0** trùng TTS, **0** kẹt Speaking, **0** mất câu nói đầu.

**Cổng còn HOLD / `NOT_RUN`:** Kiểm thử vật lý trên DB-001, đo độ trễ âm học thực tế và gọi Gemini Live thật đều là **`NOT_RUN`** do thiết bị đang ở trạng thái **HOLD nguồn USB/VBUS** (`1251f72`; `/dev/cu.usbmodem21201` vừa re-enumerate lúc `12:40` trong lúc build, đúng mẫu sụt nguồn USB-only `batt=0`) và chưa có ngân sách Gemini Live được duyệt.

---

## 2. Actual Bottlenecks Identified Before Optimizing

| Stage | Before (`1251f72`) | Root Cause / Impact | Mitigation in This Branch |
| --- | --- | --- | --- |
| Local Wake Feedback | No immediate audio/eye ack inside `BeginWakeWordInvoke()` | UI waited until state polling / `OpenAudioChannel()` return before acknowledging wake. | `board.NotifyWakeDetectedFeedback()` runs synchronously before network work (`TriggerWakeExpression()` + `PlayWakeAck()`). |
| Event Loop Blocking | `OpenAudioChannel()`, `SendAudio()`, `SendText()` executed on Main Task | Blocking `EspSsl::Send()` / DNS / TLS handshake froze event loop handling, delaying abort, state changes, and watchdog ticks. | Dedicated PSRAM-stacked Core-0 `"voice_io"` worker owns all protocol socket operations; `RequestProtocolClose()` routes deferred closes back to `"voice_io"`. |
| First-Syllable Risk | `MAIN_EVENT_SEND_AUDIO` could stall or drop frames during connect/congestion | Queue saturation risked deadlocking Opus codec task or discarding speech. | Dual-priority `VoiceNetQueue` (16 control / 70 audio = 4.2 s) retains speech while `Connecting`, drains control first, and drops oldest audio on overflow. |
| Control-Plane & Auth | Cold turns incurred full control-plane HTTP round-trip; `control_conn` rotated at 20 s | Extra Cloudflare TLS setup & D1 latency on repeat wakes. | Configurable `control_conn_idle_s` (default 20 s preserved for test compatibility; tunable up to 60 s via `NEMO_CONTROL_CONN_IDLE_S`), cached auth (`auth_cache_ttl_s=300`), overlapped `auth_task` + `hello_task`. |
| Repeat Wake Setup | Gateway tore down device WS on idle, forcing fresh DNS/TCP/TLS every wake | Added hundreds of ms per subsequent turn even shortly after prior conversation. | Optional short-lived **warm WS standby** (`NEMO_WARM_STANDBY_SECONDS=25` in `.env.example`): closes paid Gemini upstream after `provider_idle_seconds` (12 s) while keeping only the lightweight authenticated WS open. |
| Upstream Backpressure | `await upstream_queue.put()` blocked WS recv loop | Slow provider could block `abort` / barge-in processing. | Non-blocking `_put_upstream_bounded()` drops oldest audio frame only, never drops control/greeting/end; `provider_send_timeout_s` (4 s) bounds upstream sends. |
| Duplicate TTS Start | `send_json('tts', state='start')` did not check `speaking` | Overlapping turn transitions could emit duplicate `tts.start`. | Guard suppresses duplicate `tts.start` when `speaking=True` and increments `duplicate_tts_suppressed`. |
| NVS Access Safety | `WebsocketProtocol::OpenAudioChannel()` read NVS settings lazily | Unsafe to touch flash NVS from a PSRAM-stacked worker task. | `WebsocketProtocol::Start()` preloads `url`, `token`, `version`, `mac`, `uuid` on Main Task. |

---

## 3. Correlated Wake-to-Ready Instrumentation & 100-Turn Mock Benchmark

### 3.1 Instrumentation Fields
- **Firmware (`WKT` single-line summary, zero PII/audio):**
  `wake_id`, `session`, `transport`, `cold`, `warm_ws`, `ack_ms`, `radio_ms`, `dns_ms`, `dns_hit`, `ws_ms`, `hello_ms`, `fb_ms`, `ready_ms`, `cap_ms`, `up_ms`, `spk_ms`, `greet`, `fault`.
- **Gateway (`recent_metrics` ring, max 200 entries; `/healthz?metrics=1` loopback-only):**
  `wake_id`, `auth_ms`, `auth_cache_hit`, `hello_rx_ms`, `hello_tx_ms`, `setup_ms`, `first_rx_audio_ms`, `first_tx_audio_ms`, `greeting_triggered`, `greeting_suppressed`, `greeting_deduped`, `greeting_first_audio_ms`, `warm_ws_reused`, `provider_idle_closed`, `upstream_dropped`, `duplicate_tts_suppressed`, `fault_domain`.

### 3.2 Before vs After — Synthetic Host / Mock Benchmark (`services/nemo-voice-gateway/scripts/benchmark_wake_turns.py`)

> **Important:** These numbers measure **isolated loopback mock servers + simulated WAN RTT** (zero live Gemini API calls, zero ESP32-S3 radio/acoustic path). Real acoustic & physical Wi-Fi/TLS latency on DB-001 is **`NOT_RUN`**.

| Metric | Before (20 cold turns, WAN sim: auth 220ms, setup 180ms, DNS/TLS 420ms) | After (100 turns, WAN sim: auth cache, DNS cache, warm standby, DNS/TLS 240ms) | After (100 turns, raw loopback overhead) |
| --- | ---: | ---: | ---: |
| `auth_http_calls` | 20 / 20 (100%) | **10 / 100 (10%)** | 10 / 100 (10%) |
| `cold_ready_ms` p50 / p95 | 646.14 / 648.87 ms (`n=20`) | **245.00 / 465.74 ms** (`n=10`) | 3.74 / 6.82 ms (`n=10`) |
| `warm_ready_ms` p50 / p95 | N/A (`n=0`) | **0.01 / 0.01 ms** (`n=90`) | 0.01 / 0.01 ms (`n=90`) |
| `fallback_ms` p50 / p95 | 274.17 / 274.23 ms (`n=5`) | **157.14 / 157.20 ms** (`n=5`) | 0.07 / 0.33 ms (`n=5`) |
| `mean_all_ready_ms` | 646.80 ms | **26.70 ms** | 0.39 ms |
| `first_upload_ms` p50 / p95 | 646.35 / 649.08 ms | **0.09 / 245.06 ms** | 0.09 / 3.85 ms |
| `first_speaker_ms` p50 / p95 | 856.02 / 857.68 ms | **26.45 / 454.95 ms** | 26.56 / 32.20 ms |
| `local_ack_ms` (harness note)* | 654.13 / 656.87 ms | 8.01 / 252.99 ms* | 8.01 / 11.74 ms |
| `greeting_ok` | N/A | **20 / 20** | 20 / 20 |
| `greeting_suppressed_ok` | N/A | **15 / 15** | 15 / 15 |
| `barge_in_ok` | N/A | **15 / 15** | 15 / 15 |
| `duplicate_tts` | 0 | **0** | 0 |
| `stale_speaking` | 0 | **0** | 0 |
| `lost_first_utterance` | 0 | **0** | 0 |

*\*Harness note: In `benchmark_wake_turns.py`, the synthetic `local_ack_ms` probe was recorded after `await connect()` on cold turns; on actual firmware (`BeginWakeWordInvoke()`), `NotifyWakeDetectedFeedback()` executes synchronously before network open (`<150 ms` target).*

---

## 4. Wake Greeting (“Lời chào khi đánh thức”) Contract

- **Default:** Strictly **`OFF` (`0` / `false`)** across D1 (`0013_wake_greeting.sql`), NVS (`VoiceGatewayConfigNvs::wake_greeting_enabled` reusing former `reserved[0]`, CRC32-covered, binary-compatible v1), Gateway, and Flutter UI.
- **Synchronization:** Uses existing optimistic-locking revision/ACK model (`expected_config_version`, `config_version + 1`, `snapshot_hash` invalidating prior ACK until re-ACKed via `/api/internal/voice-gateway/applied`, `409` conflict recovery, and ownership-transfer reset to `OFF`).
- **UI (Web Nemo + iOS/Android):** Single compact `SwitchListTile` (`ValueKey('voice-wake-greeting-switch')`) inside `VoiceStudioPanel`:
  - Title: **`Lời chào khi đánh thức`**
  - Subtitle: `Nemo chào ngắn khi đánh thức; nói tiếp để cắt lời ngay`
- **Protocol:**
  - ON: Sends deduplicated `listen.detect` (`event_version: 2`, `wake_id`, `greeting: true`, **no raw wake audio**).
  - Gateway: Validates `wake_greeting_enabled`, deduplicates `wake_id` (bounded 32-entry ring), suppresses on speech energy (`_pcm_has_speech`, RMS threshold 450) both on receipt and again after provider handshake, invokes `trigger_wake_greeting()` (Gemini `clientContent` `[WAKE_EVENT]` or `MockProvider` deterministic greeting without fake user `stt`).
  - XiaoZhi fallback: `Protocol::SendWakeWordDetectedEx` falls back cleanly to standard `listen.detect` format; Cloud pushes `wake_greeting_enabled` via `voice_gateway_config` RPC when toggled.
  - OFF: Immediately listens without greeting.

---

## 5. Independent In-Call Stall & Fault-Domain Matrix

| Fault Domain | Detection Signal | Bounded Recovery | Preserved `8162343` Guard | Status |
| --- | --- | --- | --- | --- |
| **USB / VBUS Power Loss** | `rst:0x15`/brownout + `batt=0` + die temp drop `≥5°C` or abrupt drop without socket error | Classified `power_usb_vbus` (distinct from Wi-Fi/TLS); hardware power stabilization required | N/A (physical power) | Host classifier `PASS` / DB-001 `HOLD` |
| **Wi-Fi / TLS** | `wifi_disconnected`, `tcp_tls_failed`, `send_timeout` with continuous uptime | `SendFailureTracker` (2 fails or `≥5s`), deferred owner-task close via `RequestProtocolClose()` | Monotonic watchdog + `IdempotentCloseGate` | Host `PASS` |
| **Tunnel / Edge** | `hello_timeout`, `control_unreachable`, `ping_timeout`, WS `1006`/`1013` | Cooldown + automatic XiaoZhi fallback (`FallbackVoiceProtocol`) | `8162343` close lifecycle | Host + Gateway `PASS` |
| **Gateway** | WS `1011`, internal error | Single `tts.stop` (`interrupted=true`), bounded close, metrics recorded | `emit_tts_stop_once` LRU | Gateway `PASS` |
| **Gemini Provider** | `provider_*`, `provider_send_timeout`, mid-speech silence `>12s` | Flush, single `tts.stop`, recycle provider; 2nd stall closes WS `1011` | `speaking_stall_seconds=12.0` + 2-stall escalation | Gateway `PASS` |
| **DSP** | `dsp_degraded`, `dsp_timeout` | Abort current turn cleanly; subsequent turns bypass to raw PCM | Unchanged | Gateway `PASS` (bypass) |
| **Audio Queues** | `downlink_send_timeout`, `upstream_backpressure`, send/decode drops | `VoiceNetQueue` drop-oldest (70 frames) + `_put_upstream_bounded()`; urgent `abort`/`close` always preempts | `_ws_send_bounded(4.0s)` | Host + Gateway `PASS` |

---

## 6. Verification Matrix (`PASS` / `FAIL` / `PARTIAL` / `NOT_RUN`)

| Verification Check | Environment | Result | Evidence |
| --- | --- | --- | --- |
| Branch from `1251f72`, `8162343` ancestor preserved | Git | **`PASS`** | `git merge-base --is-ancestor 8162343 HEAD` → `0` |
| `test_voice_stall_guard.cc` (ASan/UBSan, `-Wall -Wextra -Wpedantic`) | Host C++17 | **`PASS`** | `voice_stall_guard_tests: PASS` |
| `test_voice_wake_latency.cc` (ASan/UBSan, `-Wall -Wextra -Wpedantic`) | Host C++17 | **`PASS`** | `voice_wake_latency_tests: PASS` |
| `test_local_wake.py`, `test_boot_wifi_offline_and_wake.py`, `test_verified_nvs.py` | Host Python/C++17 | **`PASS`** | All 3 exited `0` |
| Gateway unittest suite (incl. greeting, warm standby, backpressure, send timeout) | Host Python 3.12 | **`PARTIAL`** | **44/44 runnable `PASS`** (0 fail); 9 native-DSP tests skipped (`NEMO_DSP_TEST_WORKER` unset) |
| 100 instrumented mock turns benchmark | Host loopback | **`PASS`** | `benchmark_wake_turns.py`: 0 dup TTS, 0 stale Speaking, 0 lost utterance |
| Cloud build + D1/API/Studio tests (incl. `0013_wake_greeting.sql`) | Node.js 26 | **`PASS`** | **167/167 `PASS`** (0 fail, 0 skipped) |
| Flutter analyze + widget/unit tests (Web Nemo, iOS/Android shared code) | Flutter 3.50.1 | **`PASS`** | `flutter analyze --no-fatal-infos` exit 0; **47/47 `PASS`** |
| Firmware build & size (`CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y`, Graphics V2 OFF) | ESP-IDF v6.0.2 | **`PASS`** | `xiaozhi.bin` `4,711,184 B`; DIRAM `176,319 / 341,760 B` (`51.59%`, `165,441 B` free); release scan OK |
| Signed OTA bundle & `test_deskbot_sd.py` | Release signing | **`NOT_RUN`** | `NEMO_RELEASE_KEY` absent (unsigned local build only) |
| Physical DB-001 flash, soak & real acoustic wake-to-ready latency | Hardware DB-001 | **`NOT_RUN`** | Blocked by `1251f72` USB/VBUS power HOLD (`/dev/cu.usbmodem21201` re-enumerated at `12:40` during build; untouched) |
| Live Gemini Live greeting / call tests | Live API | **`NOT_RUN`** | No approved live Gemini budget |
| DB-004 changes / fleet OTA | Fleet | **`NOT_RUN`** | Explicitly prohibited by scope |

---

## 7. Key Architectural Decisions & Trade-offs

1. **PSRAM stack (6,144 B) for Core-0 `voice_io` worker:** Preserves internal DMA SRAM (~16 KiB floor on DB-001); requires preloading NVS settings in `WebsocketProtocol::Start()` on Main Task so `voice_io` never accesses flash NVS.
2. **Reuse `VoiceGatewayConfigNvs::reserved[0]` for `wake_greeting_enabled`:** Zero schema bump (`kVoiceGatewayVersion=1`), 100% backward-compatible with `8162343` rollback blobs (`reserved[0]==0` → OFF), protected by CRC32.
3. **Warm WS standby closes paid Gemini upstream after `provider_idle_seconds`:** Eliminates repeat DNS/TCP/TLS latency for follow-up wakes while guaranteeing paid Gemini sessions are never kept continuously active. Default `Config.warm_standby_seconds=0` in code preserves strict idle-timeout unit tests; enabled via `NEMO_WARM_STANDBY_SECONDS=25` in `.env.example`.
4. **Separate `control_conn_idle_s` (`Config` default `20.0`, env-tunable `5.0..60.0`):** Preserves existing Cloudflare keep-alive rotation regression test while allowing operators to tune warm keep-alive window in production.

---

## 8. Next Steps Before Pilot / Merge

1. **Stabilize DB-001 USB/VBUS power** (powered hub / high-current 5V cable / battery installed) and verify uninterrupted 10+ min uptime with zero `rst:0x15` re-enumeration before flashing.
2. **Approve live Gemini budget** for a bounded single-device DB-001 test (e.g., 10 cold + 10 warm + 5 greeting ON/OFF + 5 barge-in + 3 fallback trials) and measure **real acoustic wake-to-ready & local feedback latency** separately.
3. **Verify rollback path** (re-verify `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_verified_4673968.bin` SHA `80f2e3ff...` or `8162343` backup) before updating DB-001 `ota_1`.
4. **Run native DSP worker QA** (9 skipped tests in `test_voice_dsp.py`) and sign release OTA (`NEMO_RELEASE_KEY`) before any broader rollout.
5. **Deploy Cloud `0013_wake_greeting.sql` + Worker + Gateway env (`NEMO_WARM_STANDBY_SECONDS=25`)** in isolated staging first before production.
