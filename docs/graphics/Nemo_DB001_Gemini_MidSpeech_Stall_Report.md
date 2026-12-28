# P0 Incident & Hotfix Report — DB-001 Gemini Live Mid-Speech Stall & App Stuck “Đang nói…”

- **Ngày sự cố:** `2026-12-28` (`~09:39–09:46 ICT` / `02:39–02:46 UTC`), user báo `09:53 ICT`
- **Nhánh hotfix riêng:** `hotfix/p0-gemini-midspeech-stall` (tách từ `beta/db001-private-prod` @ `b521185`)
- **Nhánh không đổi:** `origin/main` (`a00e56b`) · `origin/release/nemo-unified-rc1` (`149e405`) · `origin/beta/db001-private-prod` (`b521185`)
- **Ràng buộc thực thi:** **CHƯA** deploy production Worker, **CHƯA** restart prod Voice Gateway (`PID 25127`), **CHƯA** flash DB-001, **CHƯA** chạm DB-004 (`deskbot-04`), giữ `V2=OFF`, giữ nguyên `firmware/xiaozhi-esp32/build/xiaozhi.elf` (`60,089,112 B`), **KHÔNG** mở cổng serial thứ hai, **KHÔNG** gọi Gemini Live.
- **Trạng thái:** **`HOTFIX_READY_OFFLINE_VERIFIED`** *(Đợi Bro duyệt cửa sổ deploy/flash).*

---

## 1. Timeline tương quan (2 sự cố giống hệt nhau)

Bằng chứng đã che secret/nội dung thoại được lưu nguyên bản tại `scenarios/dist/p0_midspeech_stall/{serial_0935_0957_ict.log,gateway_0805_0957_ict.log,d1_sessions_meta.json,live_snapshot.json}`.

### Sự cố #1 — Session `6a5b05a25f1d47cba589a368c75c53b3` (`09:39:42 – 09:42:03 ICT`)
| Giờ (ICT) | Nguồn | Sự kiện |
| --- | --- | --- |
| `09:39:42.912` | Serial `L4401` | `StateMachine: State: listening -> speaking` (bắt đầu lượt trả lời thứ 4) |
| `09:39:45.467` | Serial `L4402` | `<< <REDACTED_SPEECH_TEXT>` (đang nói dở giữa câu) |
| `09:39:48.133` | Gateway `L256` | `usage session=6a5b05a2… input=1125 output=139` (Gemini trả đủ usage!) |
| `09:39:57.449` | Serial `L4405` | `E EspSsl: SSL send timeout, sent 0 of 170 bytes` (bắt đầu treo socket half-open) |
| `09:40:07–09:41:57` | Serial `L4407–4455` | Lặp `SSL send timeout` **13 lần** mỗi 10s + `Cloud pong timeout` + `getaddrinfo() returns 202` |
| `09:40:13.326` | Gateway `L257` | Gateway **đã kết thúc bình thường** bằng `idle timeout after 25.2s` (`dsp_degraded=False`, `preroll_dropped=0`) |
| `09:42:03.822` | Serial `L4456` | Ngắt cổng USB `[Errno 6]` (2 phút 21 giây sau khi kẹt `state=6`) |

### Sự cố #2 — Session `f567a284ae63431eb86e27aae65a1a68` (`09:43:04 – 09:46:10 ICT`)
| Giờ (ICT) | Nguồn | Sự kiện |
| --- | --- | --- |
| `09:43:04.635` | Serial `L4846` | `StateMachine: State: listening -> speaking` (lượt 3) |
| `09:43:11.243` | Gateway `L261` | `usage session=f567a284… input=761 output=174` |
| `09:43:18.713` | Serial `L4849` | `E EspSsl: SSL send timeout, sent 0 of 173 bytes` |
| `09:43:28–09:46:09` | Serial `L4851–4915` | Lặp `SSL send timeout` **18 lần** mỗi 10s + `Cloud pong timeout` + `esp-tls select() timeout` |
| `09:43:36.313` | Gateway `L262` | Gateway đóng phiên `idle timeout after 25.1s` (`dsp_degraded=False`, `preroll_dropped=0`) |
| `09:46:09.238` | Serial `L4916` | `Application: Abort speaking (reason=0, state=6)` — user bấm thoát nhưng vẫn kẹt `state=6`! |
| `09:46:10.380` | Serial `L4918` | Ngắt cổng USB `[Errno 6]` (3 phút 05 giây sau khi kẹt `state=6`) |

*Ghi chú sức khỏe phần cứng:* `panic_count=0`, `guard_breach_count=0`, `dma_min_seen=13,211 B` (> `4 KiB`), `psram_largest_min_seen=516,096 B` (> `160 KiB`), `music_drops=0` → **loại trừ** OOM, WDT panic, DSP crash hoặc cạn heap.

---

## 2. Phân tách Nguyên nhân Gốc rễ (Multi-Layer RCA)

| Lớp | Phân loại | Bằng chứng kỹ thuật |
| --- | --- | --- |
| **Provider (Gemini Live)** | **Không phải thủ phạm chính trong 2 sự cố `09:39`/`09:43`**, nhưng có khe hở phòng thủ | Cả 2 phiên đều ghi đủ `usage` & `idle_timeout` trên Gateway (`dsp_degraded=False`). Tuy nhiên nếu Gemini ngắt/không gửi `turn_complete` trong tương lai thì Gateway vẫn bị deadlock (xem Lớp 2). |
| **Firmware (`DB-001`)** | **`ROOT CAUSE CHÍNH` (P0)** | (1) `EspSsl::ReceiveTask()` (`esp_ssl.cc`) kẹt vô hạn trong `select(..., -1)` khi TCP/Wi-Fi half-open → `OnDisconnected()` không bao giờ bắn. (2) `WebsocketProtocol::SendAudio()` (`websocket_protocol.cc:30–59`) block `10s`/frame nhưng **không đóng socket chết**. (3) `MAIN_EVENT_CLOCK_TICK` (`application.cc:375–393`) có timeout `30s` cho `Listening` nhưng **0 watchdog cho `kDeviceStateSpeaking`**. (4) `AbortSpeaking()` gửi `SendText()` qua socket chết và không ép thoát `state=6`. |
| **Voice Gateway** | **`CO-CONTRIBUTING P0`** | (1) `server.py`: `idle_timeout` yêu cầu `not speaking`, nên nếu Gemini stall giữa câu thiếu `turn_complete`, phiên treo tới `max_seconds=300s`. (2) `ws.send()` thiếu timeout trên socket half-open. (3) `except ProviderError:` gọi `ws.close()` **trước** khi gửi `tts stop interrupted=True` (bắt được trực tiếp nhờ test P0 mới!). (4) `finally:` gán cứng `interrupted=False`; `transcript_sender` không retry `final=True`. |
| **Flutter App** | **`CO-CONTRIBUTING P0`** | `voice_chat_controller.dart` không có staleness watchdog cho bubble `partial: true` (`"Đang nói…"`) và không nghe `ws.connectionStates` để resync sau khi reconnect → mất terminal event là UI treo `"Đang nói…"` vô thời hạn. |

---

## 3. Ảnh hưởng tới Soak & Trạng thái Monitor Nền

- **M4 48h Staging Dwell (`task-6571`):** **`KHÔNG BỊ ẢNH HƯỞNG`** — hiện **`219/576`**, `failures_total=2` (`[55, 184]` cũ, **35 chu kỳ sạch liên tiếp `185..219`**).
- **M5 72h DB-001 Continuous Observation (`task-7093`):** **`KHÔNG HỢP LỆ CHO PASS LIÊN TỤC 72H`** — do `reconnect_count=6` (USB/reboot sau chuỗi `SSL send timeout` và thao tác kiểm tra của user). Vẫn giữ `task-7093` chạy để thu bằng chứng đến khi duyệt flash hotfix; sau khi flash hotfix phải reset đồng hồ 72h mới.
- **DB-001 hiện tại:** U2.3 (`V2=OFF`, `crc_selftest_ok=true`, `active_transport=idle`, `fallback_count=0`, `0` panic, `0` breach).
- **DB-004 (`deskbot-04`):** **`UNTOUCHED`** (`mode=xiaozhi`, `config_version=2`, `0` dòng `voice_studio_applied`).

---

## 4. Nội dung Hotfix (Tối thiểu, Idempotent, Không giả ACK, Không lặp lời nói)

1. **Voice Gateway (`services/nemo-voice-gateway/nemo_gateway/server.py`):**
   - Thêm `speaking_stall_seconds=12.0` (`NEMO_SPEAKING_STALL_SECONDS`) & `ws_send_timeout_s=4.0` (`NEMO_WS_SEND_TIMEOUT_S`).
   - Bọc `ws.send()` bằng `asyncio.wait_for(..., timeout=ws_send_timeout_s)`; timeout sẽ đóng socket half-open và thoát sạch (`downlink_send_timeout`).
   - Thêm **Speaking Stall Watchdog** trong vòng lặp phiên: nếu `speaking` & `downlink_queue.empty()` & quá `speaking_stall_seconds` không có output mới → flush transcript `interrupted=True`, gửi `tts stop (interrupted=True)`, tăng `mid_speech_stalls`, reset upstream turn (đóng hẳn nếu `mid_speech_stalls >= 2`).
   - Trong `except ProviderError:` gửi best-effort `tts stop (interrupted=True)` **trước** `ws.close(1011, ...)`.
   - Trong `finally:` đánh dấu `interrupted=True` cho mọi lần thoát bất thường hoặc đang `speaking`; tăng drain timeout `transcript_task` lên `3.5s` và retry `final=True` tối đa `3` lần (`0.3s` backoff).
2. **Firmware (`websocket_protocol.{h,cc}`, `application.{h,cc}`):**
   - Đếm `audio_send_fail_streak_`; lỗi liên tiếp `>= 2` trong `SendAudio()` (hoặc lỗi `SendText()`) sẽ lập tức đóng socket chết (`CloseAudioChannel(false)`) để kích hoạt `OnAudioChannelClosed()`. Reset về `0` khi mở kênh / gửi thành công / nhận dữ liệu.
   - Thêm `std::atomic<int> speaking_stall_ticks_{0}` + **watchdog `12s`** trong `MAIN_EVENT_CLOCK_TICK` cho `kDeviceStateSpeaking && deskbot_fw::IsNemoPilotTransportActive()` khi `IsPlaybackIdle()` (reset an toàn ở `OnIncomingAudio`, `tts start`, `sentence_start`).
   - Trong `AbortSpeaking()`, nếu `!protocol_ || !protocol_->IsAudioChannelOpened()` thì chuyển ngay về `kDeviceStateIdle` để chạm/bấm nút luôn thoát được `state=6`.
3. **Flutter App (`app/nemo_app/lib/features/voice_chat/voice_chat_controller.dart`):**
   - Thêm `partialStaleTimeout = Duration(seconds: 25)` dựa trên `_partialEpoch` (an toàn cả real clock lẫn fake-async test): hết timeout mà không có chunk/final mới sẽ reconcile server rồi tự chuyển bubble còn treo sang `partial: false, interrupted: true` (`Đã ngắt lời`, xóa `"Đang nói…"`).
   - Lắng nghe `ws.connectionStates`: khi reconnect thành công sẽ tự gọi `_reconcileFromServer()` nếu từng ngắt kết nối hoặc còn bubble `partial`.

---

## 5. Kết quả Kiểm thử & Build (Offline Verification Matrix)

| Hạng mục | Kết quả | Chi tiết |
| --- | --- | --- |
| Gateway `test_mid_speech_provider_stall_recovers_to_listening_without_repeating` | **`PASS`** | Provider omit `done` → `mid-speech stall` trigger sau `1.2s`, gửi `tts stop interrupted=True`, không lặp audio, flush transcript `final=True, interrupted=True` |
| Gateway `test_mid_speech_provider_disconnect_flushes_interrupted_terminal_events` | **`PASS`** | Bắt & sửa được bug `ws.close()` trước `tts stop`; giờ gửi đủ `tts stop interrupted=True` + transcript final interrupted |
| Gateway `test_half_open_client_send_timeout_closes_cleanly` | **`PASS`** | `SlowWs.send` timeout đúng `0.5s`, đóng sạch socket half-open |
| Gateway full suite + Native DSP (`test_gateway.py`, `test_voice_dsp.py`) | **`PASS`** | **`44/44`** (gồm `100` mock turns + `20/20` barge-ins) |
| Flutter `test/voice_chat_screen_test.dart` | **`PASS`** | **`8/8`** (gồm 2 test P0 mới: auto-finalize stale `"Đang nói…"` & WS reconnect reconcile) |
| Flutter full suite (`flutter test`) | **`PASS`** | **`45/45`** |
| Firmware compile isolated (`/tmp/deskbot_p0_hotfix_build`, ESP-IDF v6.0.2) | **`PASS`** | `xiaozhi.bin` **`4,674,720 B` (`0x4754a0`, `19%` free)**, SHA-256 **`67570e142f26fdbd3187ed1f081518eac42497c70df18abaec6207b096169bff`**. ELF gốc U2.3 **không đổi** (`60,089,112 B`). |
| Live Prod Deploy / Flash DB-001 | **`NOT_RUN`** | Đợi Bro duyệt cửa sổ deploy/flash |

---

## 6. Đề xuất Triển khai có Kiểm soát (Chờ Bro Duyệt)
1. **Bước A (an toàn nhất, zero-flash):** Deploy Gateway hotfix (`restart com.deskbot.nemo-voice-gateway` trỏ vào commit hotfix) → giải quyết ngay provider stall, disconnect `tts stop`, `ws.send` timeout và final transcript retry.
2. **Bước B (song song hoặc sau Bước A):** Build unsigned Prod Beta iOS IPA từ `hotfix/p0-gemini-midspeech-stall` cho Sideloadly → đóng hẳn lỗi UI treo `"Đang nói…"`.
3. **Bước C (cần Bro xác nhận nguồn USB-only & duyệt SHA):** Flash `xiaozhi.bin` SHA **`67570e142f26fdbd3187ed1f081518eac42497c70df18abaec6207b096169bff`** vào `ota_1` (giữ `ota_0` làm rollback), verify read-back + reset đồng hồ soak 72h.
4. **Hạng mục tách riêng (khuyến nghị điều tra thêm):** Xác minh nguyên nhân Wi-Fi AP/NAT rớt đồng thời cả Cloud WS (`pong timeout` + `DNS failed 202`) và Voice Gateway socket (`SSL send timeout`) quanh `09:39` & `09:43` (có thể do nhiễu RF/power-save Wi-Fi hoặc router reconnect).
