# Nemo Wake Latency, Greeting & Reliability — Integration QA Audit Report

- **Review Branch:** `fix/nemo-wake-latency-reliability`
- **Base Hotfix SHA:** `1251f72` (`origin/hotfix/p0-gemini-midspeech-stall`, verified ancestor `8162343`)
- **Integration Target (dry-run only, NOT modified):** `origin/integration/nemo-voice-graphics-v2` at `46c64c5` (PR #5: Quick Start v1.2)
- **Phase 1 Commits:** `307d229` (fw), `ea39cca` (gateway), `43f8736` (cloud), `b842aa2` (app), `8e5a42c` (docs)
- **Phase 2 QA Audit Commits:** `dec9cbc` (cloud `0014` reconciliation), `a01c480` (fw PSRAM/ownership/cancel/standby), `ca11258` (gateway warm standby re-auth & fair benchmark)
- **Graphics V2:** Strictly **`OFF`** (`GRAPHICS_V2_ENABLED = "false"`)
- **Recommendation:** **`GO`** for review PR & isolated staging integration · **`HOLD`** for physical DB-001 pilot flash & production release

---

## 1. Tóm tắt điều hành (Vietnamese Executive Summary)

Bản kiểm toán chất lượng phát hành (release-quality QA audit) trên nhánh `fix/nemo-wake-latency-reliability` đã rà soát toàn diện firmware, Voice Gateway, Cloud D1/API và ứng dụng Web/iOS/Android trước khi tích hợp vào `integration/nemo-voice-graphics-v2` (`46c64c5`). Tất cả lỗi tái lập được đã được sửa, kiểm thử hồi quy và xác minh trên worktree tích hợp tách biệt (merge sạch **0 xung đột**).

### Các điểm đã sửa và xác minh
1. **An toàn bộ nhớ PSRAM & sở hữu `voice_io` (Firmware):** Phát hiện lỗi nghiêm trọng — `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y` đang bật trong khi `CONFIG_SPI_FLASH_AUTO_SUSPEND` tắt, nên việc `MqttProtocol::OpenAudioChannel()` gọi `nvs_open` trực tiếp trên stack PSRAM của `voice_io` có thể gây panic `esp_task_stack_is_sane_cache_disabled()`. Đã bổ sung `PreloadSettings()` chạy trước trên Main Task, chuyển `protocol_` sang `std::shared_ptr<Protocol>` có bảo vệ mutex, thêm `CancelPendingIo()` để ngắt ngay kết nối/chờ hello/fallback/standby khi người dùng hủy hoặc đổi phiên, và chặn callback `OnAudioChannelClosed` cũ theo `active_channel_gen_`.
2. **Warm standby thật sự đầu-cuối & thu hồi quyền tức thì:** Firmware giữ WebSocket đã xác thực ở trạng thái `standby`, upstream provider (Gemini/Mock) đóng khi nghỉ, và khi wake lại sẽ gửi `session.resume`. Gateway **gọi đồng bộ control-plane `/api/internal/voice-gateway/authorize`** mỗi lần resume và fail-closed (`1008`/`1013`) khi bị thu hồi token, đổi cấu hình, đổi chủ sở hữu hoặc hết quota mà không khởi tạo provider. Không tuyên bố “chi phí Gemini idle bằng 0” khi chưa có số liệu billing thực tế.
3. **Toàn bộ 9 bài test DSP native đã chạy:** Dùng worker có sẵn `nemo-voice-dsp`, đạt **55/55 PASS, 0 lỗi, 0 bỏ qua** (bao gồm `gateway_stress` 100 lượt và `gateway_barge_in` 20/20 sạch, `mock_stop_p95_ms=2.891 ms`).
4. **Benchmark công bằng cùng điều kiện mạng (đã sửa probe `local_ack_ms`):** Tách rõ `local_ack_ms`, `transport_ready_ms`, `provider_ready_ms`, `first_upload_ms`, `first_speaker_ms`, `fallback_ms` và đánh dấu trung thực `acoustic_latency_ms: NOT_RUN`. Warm standby có re-auth đồng bộ giảm `transport_ready_ms` p50 từ **424.53 ms → 181.39 ms (-57.3%)** và `first_speaker_ms` p50 từ **610.44 ms → 364.60 ms (-40.3%)**.
5. **Hoà giải migration `0013`/`0014` với Quick Start:** Do `origin/integration/nemo-voice-graphics-v2` đã có `0013_nemo_quick_start.sql`, migration lời chào được đổi tên sang **`0014_wake_greeting.sql`**. Kiểm thử đạt trên DB mới, nâng cấp từ `0012`, **cả hai thứ tự migration** (`0013→0014` và `0014→0013`), chuyển chủ sở hữu và rollback độc lập.
6. **Dung lượng firmware & CI tích hợp:** `xiaozhi.bin` đạt **4,722,368 B** (còn trống **1,044,800 B / 18.12%** trong phân vùng `ota_0`/`ota_1` 5,767,168 B; DIRAM trống **165,425 B**). Trên worktree tích hợp tách biệt (`46c64c5` + `ca11258`): Cloud build/drift, staging validator, rollback drill, Wrangler dry-run, Cloud tests (**173/173**), Gateway+DSP (**55/55**), Flutter analyze+test (**55/55**), `test_u3_bench_eval.py` (**9/9**) và isolated staging loopback smoke đều **PASS**.

### Khuyến nghị
- **`GO`** cho việc đẩy nhánh review `fix/nemo-wake-latency-reliability` (không merge) và tiến hành PR/staging integration.
- **`HOLD`** cho việc flash DB-001 và phát hành pilot/production cho tới khi nguồn USB/VBUS của DB-001 ổn định (loại bỏ lỗi `rst:0x15` từ `1251f72`), xác nhận binary rollback, được duyệt ngân sách live Gemini để đo độ trễ âm thanh thật (`acoustic_latency_ms`) và hoàn tất ký release.

---

## 2. Audit Defects Found & Fixed

| ID | Component | Severity | Defect | Fix & Commit |
| --- | --- | --- | --- | --- |
| **AUD-01** | Firmware (`mqtt_protocol.cc`, `websocket_protocol.cc`, `deskbot_voice_gateway.cc`) | **Critical** | `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y` with `CONFIG_SPI_FLASH_AUTO_SUSPEND` unset (`sdkconfig:4214`). `MqttProtocol::OpenAudioChannel()` lazily called `Settings("mqtt", false)` (`nvs_open`) on the `voice_io` PSRAM stack, risking `esp_task_stack_is_sane_cache_disabled()` panic during XiaoZhi MQTT fallback. | Added `Protocol::PreloadSettings()` called on Main Task; cached MQTT settings behind `settings_mutex_`; guarded non-preloaded WS fallback under `#if CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY` (`a01c480`). |
| **AUD-02** | Firmware (`application.h/.cc`) | **High** | Raw `std::unique_ptr<Protocol>` risked use-after-free across `voice_io` worker and Main Task; stopping `voice_io` or aborting/closing could wait behind blocked DNS/TLS/hello/fallback. | Migrated to `std::shared_ptr<Protocol>` protected by `protocol_mutex_` (`GetProtocolCopy()` / `SetProtocolPtr()`); added `CancelPendingIo()`/`ClearCancelPendingIo()`, cancel event bits in MQTT/WS, `voice_io_exit_group_` bounded wait (15s), and immediate `CancelPendingIo()` in `AbortSpeaking()`/`EnqueueCloseChannel()` (`a01c480`). |
| **AUD-03** | Firmware (`application.cc`) | **High** | Late `OnAudioChannelClosed` callbacks from superseded channel generations could tear down a newly connecting/listening session. | Added `active_channel_gen_` guard ignoring stale close callbacks (`a01c480`). |
| **AUD-04** | Firmware & Gateway (`server.py`, `websocket_protocol.cc`, `application.cc`) | **High** | Warm WS standby was only partially wired end-to-end; idle standby needed guaranteed upstream close and fail-closed re-authorization on resume. | Implemented `session.standby` / `session.resume` / `session.resumed`, advertised `provider_idle_sec`, added synchronous `/api/internal/voice-gateway/authorize` check on every resume (closes `1008`/`1013` with zero provider start on revoke/quota/config/ownership mismatch), and firmware fallback to fresh `OpenAudioChannel()` if resume rejected/expired (`a01c480`, `ca11258`). |
| **AUD-05** | Cloud (`migrations/`) | **High** | Collision with `origin/integration/nemo-voice-graphics-v2` (`46c64c5`), which already uses `0013_nemo_quick_start.sql`. | Renamed `0013_wake_greeting.sql` → `0014_wake_greeting.sql`; updated `nemo_voice.test.mjs`; added `wake_greeting_migration.test.mjs` testing fresh DB, `0012` upgrade, both orders (`0013→0014`, `0014→0013`), owner transfer, and independent rollback (`dec9cbc`). |
| **AUD-06** | Gateway Benchmark (`benchmark_wake_turns.py`) | **Medium** | Phase 1 recorded `local_ack_ms` after `await connect()` on cold turns instead of immediately at `t_wake`, mixing network RTT into local feedback. | Fixed probe to capture `local_ack_ms` immediately at wake before network I/O; rewrote suite for identical simulated WAN conditions (`dns_tls=240ms`, `auth=180ms`, `provider_setup=160ms`) comparing cold-vs-cold, warm-vs-warm, and 100 mixed turns (`ca11258`). |
| **AUD-07** | Gateway (`server.py`) | **Medium** | Earlier `control_conn` idle rotation bump (20s → 55s) broke `test_control_conn_rotates_after_idle` expecting rotation after 25s. | Exposed `Config.control_conn_idle_s = 20.0` (`NEMO_CONTROL_CONN_IDLE_S`, clamped `5.0..60.0`) so test expectation and production tunability are both preserved. |

---

## 3. Fair Latency Benchmark (Identical Simulated WAN Conditions)

All profiles ran against isolated ephemeral loopback mock servers (`services/nemo-voice-gateway/scripts/benchmark_wake_turns.py`) with **identical simulated network delays**: `dns_tls=240.0 ms`, `auth=180.0 ms`, `provider_setup=160.0 ms` (zero live Gemini calls).

| Profile | Turns | `auth_http_calls` | `local_ack_ms` p50 / p95 | `transport_ready_ms` p50 / p95 (mean) | `provider_ready_ms` p50 / p95 | `first_upload_ms` p50 / p95 | `first_speaker_ms` p50 / p95 | `fallback_ms` p50 / p95 | `acoustic_latency_ms` |
| --- | ---: | ---: | --- | --- | --- | --- | --- | --- | --- |
| `cold_before_no_cache` | 20 | 20 | 12.0 / 12.0 | 426.16 / 433.28 (426.81) | 161.2 / 161.4 | 426.31 / 433.42 | 613.37 / 619.54 | 157.14 / 157.17 | `NOT_RUN` |
| `cold_after_auth_cache` | 20 | 20 | 12.0 / 12.0 | **242.77 / 246.29** (252.16) | 161.1 / 161.2 | 242.79 / 246.33 | **428.55 / 432.35** | 157.17 / 157.27 | `NOT_RUN` |
| `warm_before_no_standby` | 20 | 20 | 12.0 / 12.0 | 424.53 / 431.35 (426.24) | 161.1 / 161.7 | 424.55 / 431.46 | 610.44 / 623.04 | 157.10 / 157.11 | `NOT_RUN` |
| `warm_after_standby_sync_reauth` | 20 | 20 | 12.0 / 12.0 | **181.39 / 187.64** (194.00) | 161.1 / 161.1 | 181.42 / 187.71 | **364.60 / 381.48** | 157.07 / 157.16 | `NOT_RUN` |
| `mixed_100_turns_same_wan` | 100 | 100 | 12.0 / 12.0 | 181.68 / 244.17 (193.51) | 161.2 / 161.2 | 181.75 / 244.24 | 366.26 / 430.45 | 157.17 / 157.18 | `NOT_RUN` |

### Key Takeaways & Billing Honesty
- **Cold-vs-cold:** Auth cache with asynchronous background re-verification reduced `transport_ready_ms` p50 by **183.39 ms (-43.0%)** and `first_speaker_ms` p50 by **184.82 ms (-30.1%)**. Turn 1 pays the blocking miss (`mean=252.16 ms` vs `p50=242.77 ms`).
- **Warm-vs-warm:** Persistent WS standby with **synchronous fail-closed re-auth** reduced `transport_ready_ms` p50 by **243.14 ms (-57.3%)** and `first_speaker_ms` p50 by **245.84 ms (-40.3%)**.
- **Fresh provider readiness on every resume:** `provider_ready_ms` stays ~`161.1 ms` on every `warm_after` turn because the upstream provider was closed during standby and re-initialized fresh after authorization succeeded.
- **Mixed 100 turns safety counters:** `greeting_ok=20/20`, `greeting_suppressed_ok=15/15`, `barge_in_ok=15/15`, `duplicate_tts=0`, `stale_speaking=0`, `lost_first_utterance=0`.
- **Zero-cost idle claim caveat:** While Gateway closes the upstream provider socket upon entering warm standby (mock verified), **zero live Gemini idle billing is NOT claimed** without metered billing/usage evidence from live Gemini sessions.
- **Local ACK & acoustic latency:** `local_ack_ms` (`12.0 ms`) is a synthetic host floor confirming the probe executes strictly before network I/O; real on-device eye/chime and speaker/mic acoustic latency remain **`NOT_RUN`**.

---

## 4. Verification Matrix

### Branch Checks (`fix/nemo-wake-latency-reliability` at `ca11258`)

| Check | Result | Evidence |
| --- | --- | --- |
| Firmware host C++17 (ASan/UBSan, `-Wall -Wextra -Wpedantic`) + Python checks | **`PASS`** | `voice_stall_guard_tests`, `voice_wake_latency_tests` (incl. `TestCancelPreemptionSharedLifetimeAndStandbyState`), `test_local_wake.py`, `test_boot_wifi_offline_and_wake.py`, `test_verified_nvs.py` |
| ESP-IDF v6.0.2 build & size (`./firmware/build_deskbot.sh build size`) | **`PASS`** | `xiaozhi.bin` **4,722,368 B** · SHA-256 `68ff051ec380a25984dedfb931e3c3d96f0ec0a5abb06887487cf757dd7be512` · DIRAM `176,335 / 341,760 B` (`51.6%`, free `165,425 B`) · Bootloader `0x4120 B` (`49%` free) · unsigned bootstrap |
| Partition headroom (`deskbot-16m.csv`, `ota_0`/`ota_1 = 0x580000`) | **`PASS`** | `4,722,368 / 5,767,168 B` — **`1,044,800 B` (`18.12%`) free** |
| Gateway + **ALL 9 native DSP tests** (`nemo-voice-dsp`) | **`PASS`** | **55/55 OK**, 0 fail, 0 skipped (`gateway_stress sessions=1/5/10 turns=10/30/60`, `gateway_barge_in clean=20/20`) |
| Cloud test suite (incl. `0014_wake_greeting.sql` + `wake_greeting_migration.test.mjs`) | **`PASS`** | **169/169 PASS**, 0 fail, 0 skipped |
| Fair latency benchmark (cold/cold, warm/warm, 100 mixed) | **`PASS`** | Exact JSON in Section 3; `acoustic_latency_ms: NOT_RUN` |

### Integration Worktree Checks (`origin/integration/nemo-voice-graphics-v2` `46c64c5` + `ca11258`)

Dry-run merge executed in a separate detached worktree (removed after verification): **automatic merge succeeded with 0 conflicts**, preserving Quick Start v1.2, Voice Studio, legacy clients, and `8162343` guards.

| CI Gate (`.github/workflows/ci-unified-gates.yml`) | Result | Evidence |
| --- | --- | --- |
| Cloud build & zero UI drift (`dashboard_ui.mjs`) | **`PASS`** | `Synced dashboard_ui.mjs (208287 bytes HTML)`, `git diff --exit-code` clean |
| Staging validator (`validate_staging_config.mjs --dry-run`) | **`PASS`** | `ok: true`, 0 errors, 1 expected warning (`CF_ACCESS_AUD` pending approval) |
| Staging rollback drill (`staging_rollback_drill.mjs --dry-run`) | **`PASS`** | Safe dry-run plan emitted; production targets refused |
| Wrangler staging bundle (`wrangler@4.173.1 --dry-run --env staging`) | **`PASS`** | `630.47 KiB` / gzip `140.12 KiB`, `GRAPHICS_V2_ENABLED = "false"` |
| Cloud full test suite (merged tree) | **`PASS`** | **173/173 PASS**, 0 fail, 0 skipped (incl. `0013_nemo_quick_start` + `0014_wake_greeting` both orders & rollback) |
| Gateway + ALL 9 native DSP tests (merged tree) | **`PASS`** | **55/55 OK**, 0 fail, 0 skipped (`gateway_barge_in clean=20/20 mock_stop_p95_ms=2.891`) |
| Flutter analyze (`--no-fatal-infos`) + tests (merged tree) | **`PASS`** | Exit 0; **55/55 All tests passed!** (incl. `quick_start_test.dart`, `voice_studio_panel_test.dart`, `voice_chat_screen_test.dart`) |
| Strict evaluator unit tests (`test_u3_bench_eval.py`) | **`PASS`** | **9/9 OK** |
| Isolated staging loopback smoke (mock control + mock provider) | **`PASS`** | `auth_calls=4`, `providers_created=3`; greeting ON once without STT leak; standby closed provider; resume re-authed synchronously; revoked resume failed closed (`1008`, no provider started); greeting OFF emitted no TTS |
| Native LVGL/SDL2 host simulator (`deskbot_graphics_v2_test`) | **`NOT_RUN`** | No graphics changes; Graphics V2 remains `OFF` |
| Physical DB-001 flash / acoustic latency / 24h soak | **`NOT_RUN`** | Blocked by `1251f72` USB/VBUS power drop HOLD (`/dev/cu.usbmodem21201` untouched) |
| Live Gemini calls / DB-004 / fleet OTA | **`NOT_RUN`** | Prohibited without approved budget / explicit authorization |

---

## 5. Migration Reconciliation (`0013` + `0014`)

- `origin/integration/nemo-voice-graphics-v2` owns `0013_nemo_quick_start.sql` (`nemo_quick_start` table + `clear_quick_start_on_owner_change` trigger).
- This branch now ships additive `0014_wake_greeting.sql` (`wake_greeting_enabled` default `0`).
- Verified in `cloud/deskbot-cloud/tests/wake_greeting_migration.test.mjs`:
  1. Fresh database applying `0001..0014`.
  2. Upgrade from `0012` preserving existing owner/device settings.
  3. Both migration orders: `0013 → 0014` and `0014 → 0013`.
  4. Owner transfer clears both Quick Start state and `wake_greeting_enabled`.
  5. Independent rollback preserves Quick Start and legacy voice settings.

---

## 6. Remaining Blockers & Safety Confirmation

1. **DB-001 USB/VBUS power stability (Pilot Blocker):** Confirm stable power (battery or powered hub, zero `rst:0x15` drops for 10+ min) before flashing DB-001.
2. **Rollback binary check:** Verify `ota1_u2_3_verified_4673968.bin` (SHA `80f2e3ff...` / `8162343`) before pilot flash.
3. **Live Gemini budget & acoustic measurement:** Approve bounded budget to measure real acoustic wake-to-ready, local eye/chime ack, AEC barge-in, and actual Gemini idle billing behavior.
4. **Release signing & staging secrets:** `CF_ACCESS_AUD` for remote staging remains pending approval; firmware release OTA requires `NEMO_RELEASE_KEY`.
5. **Untouched active services & hardware:** Prod Gateway (`PID 61392`), staging Gateway (`PID 45577`), `cloudflared` (`PID 38207`), `ota_server` (`PID 935`), DB-001, DB-004, and fleet OTA were **not touched**.

---

## 7. GO / HOLD Recommendation

| Gate | Decision | Rationale |
| --- | --- | --- |
| Publish review branch & open PR (no merge) | **`GO`** | All reproducible audit defects fixed; 0 merge conflicts with `46c64c5`; Cloud 173/173, Gateway+9 DSP 55/55, Flutter 55/55, loopback smoke, and partition headroom all `PASS`. |
| Isolated staging deployment (mock provider, `0014_wake_greeting.sql`) | **`GO`** | Migration order & rollback validated; `GRAPHICS_V2_ENABLED = "false"`; `CF_ACCESS_AUD` must be finalized for remote staging. |
| Physical DB-001 flash / pilot rollout | **`HOLD`** | Pending stable USB/VBUS power, rollback verification, release signing, and approved live Gemini test budget. |
| Production / DB-004 / fleet OTA | **`HOLD`** | Explicitly out of scope until staging & DB-001 physical acceptance pass. |
