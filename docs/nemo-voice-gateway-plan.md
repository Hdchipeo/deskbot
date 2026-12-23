# Nemo Voice Gateway — Plan Review & DB-001 Bench Runbook

**Nhánh phát triển:** `feat/nemo-voice-gateway` (tách từ `feat/codex/nemo-015-ios` tại commit `1269d4d258c39b7381cf0c7a9a58187d1839809b`, KHÔNG tách từ `main`).  
**Ngày review & triển khai:** 23/12/2026 (ICT).

---

## 1. Kết quả Review Plan (`nemo-voice-gateway.zip` vs mã nguồn `1269d4d258`)

Kiến trúc trong `PLAN.md` v0.1 hợp lý (tách control plane / data plane, giữ API key phía server, native `libopus`, mock trước khi gọi API thật, giữ XiaoZhi làm fallback độc lập, không ghi raw audio, không thêm công cụ MCP trong pilot). Tuy nhiên, khi đối chiếu chéo với firmware `1269d4d258` đã phát hiện **9 lỗ hổng kỹ thuật quan trọng** cần xử lý trước khi nạp và thử trên `DB-001`:

| # | Phát hiện khi review | Tác động trên `DB-001` | Cách đã xử lý trong nhánh này |
|---|---|---|---|
| 1 | Baseline nhánh: `PLAN.md` trỏ commit `1269d4d258` (`feat/codex/nemo-015-ios`, hơn `main` 22 commit) | Tách từ `main` sẽ thiếu Nemo 0.1.5, local wake word không gửi audio, OTA A/B, D1 `NEMO_DB`, `DeskbotCloudBridge` | Tạo `feat/nemo-voice-gateway` trực tiếp từ `1269d4d258` |
| 2 | `MAX_DECODE_PACKETS_IN_QUEUE = 1200 / 60 = 20` frame (`audio_service.h:40`) và `PushPacketToDecodeQueue(..., wait=false)` (`application.cc:640`) | `server.py` P0 đẩy Opus không giãn nhịp → cắt mất mọi câu trả lời dài hơn 1.2 s | Thêm hàng đợi downlink có pacing (`NEMO_PACING=1`, burst 3 frame = 180 ms, giãn tiếp theo `frame_duration`), chỉ gửi `tts.stop` sau khi drain xong |
| 3 | Race giữa `tts.start` và frame binary đầu tiên (`application.cc:709-713`, `1204`) | `SetDeviceState(kDeviceStateSpeaking)` chạy bất đồng bộ rồi gọi `ResetDecoder()`, làm rơi 60–120 ms đầu câu | Thêm `tts_start_lead_ms` (mặc định 40 ms) giữa `tts.start` và frame Opus đầu tiên |
| 4 | `abort` trong P0 đóng thẳng WebSocket | Trái ngược hợp đồng barge-in `"Nemo"` của `DB-001` (`application.cc:1016-1039`), đá robot về `Idle` thay vì nghe lượt tiếp theo | Implement generation-gated in-session `abort` (tăng `active_generation`, xóa queue phát, gửi `tts.stop`, reset lượt upstream, giữ WS mở); vẫn giữ tùy chọn `NEMO_ABORT_CLOSES_SESSION=1` |
| 5 | `MockProvider` P0 chỉ trả lời khi nhận `listen.stop` | `DB-001` mặc định `kListeningModeAutoStop` (`application.cc:1434`) và không gửi `listen.stop` → treo im lặng trong Mock mode | Hỗ trợ `listen_mode`: `manual` chờ `listen.stop`; `auto`/`realtime` tự trả lời sau `NEMO_MOCK_AUTO_TRIGGER_FRAMES=15` frame (900 ms) |
| 6 | P0 `await provider.start()` ngay trong vòng nhận ingress | Chặn `ws.recv()` 300–800 ms khi TLS/setup Gemini, dễ rớt audio đầu câu | Khởi động upstream bất đồng bộ ngay ở `listen.start` và đệm pre-roll có giới hạn (`NEMO_PREROLL_MAX_FRAMES=10`), flush đúng thứ tự qua task `upstream_sender` |
| 7 | `tts.sentence_start` chỉ gửi cuối lượt ngay trước `tts.stop` | Phụ đề trên màn AMOLED của `DB-001` trống suốt lúc robot nói | Gửi `tts.sentence_start` dần theo câu (`.?!。？！\n` hoặc >= 48 ký tự) trước/trong lúc phát và flush phần cuối trước `tts.stop` |
| 8 | `websocket_protocol.cc` cast thẳng `const char*` thành `BinaryProtocol2*`/`BinaryProtocol3*`, sửa tại chỗ, không kiểm tra độ dài; timeout hello cứng 10 s | Rủi ro đọc vượt buffer khi gặp gói hỏng và không đạt mục tiêu failover `< 5 s` (`PLAN.md` §11.2) | Dùng `memcpy` + kiểm tra bounds chặt chẽ, thêm `WebsocketOverrideConfig` có `hello_timeout_ms` cấu hình được (mặc định 3000 ms cho pilot) và header `X-Nemo-Device-Id` |
| 9 | Thiếu cơ chế P2 chuyển đổi transport side-by-side không ghi đè XiaoZhi NVS | Sửa thẳng NVS `"mqtt"`/`"websocket"` làm mất kết nối XiaoZhi gốc khi Gateway tắt | Lưu cấu hình riêng tại NVS `"nemo_voice"` / `"cfg_v1"` (`magic + version + CRC32`), bọc `FallbackVoiceProtocol` giữ XiaoZhi lazy, không thêm tool MCP, điều khiển qua Cloud RPC `voice_gateway_config` |

### Điểm cần lưu ý thêm ở phase sau (chưa mở rộng trong pilot P0–P2)
- `cloud/deskbot-cloud` hiện đã forward RPC tùy ý qua `DeskbotSessionDO`, nên không cần redeploy Worker để thử RPC `voice_gateway_config`.
- Chưa thêm OpenAI Realtime adapter (P3), UI điều khiển trên Nemo App + bảng D1 usage (P4), MCP tool bridge (P5), hoặc Cloudflare Tunnel / `launchd` / Docker production (P6).
- Bảo mật: chỉ cho phép `ws://` tới loopback (`127.x.x.x`/`localhost`), RFC1918 (`10.x`, `172.16-31.x`, `192.168.x`) hoặc `*.local`. Host công khai bắt buộc `wss://`. Token tối thiểu 24 ký tự ASCII in được, không khoảng trắng; **không bao giờ** trả token qua RPC hoặc ghi vào log.

---

## 2. Hợp đồng Cloud RPC `voice_gateway_config`

Không ghi đè NVS `"mqtt"` hay `"websocket"` của XiaoZhi. Không thêm MCP tool mới.

1. **Đọc trạng thái (không lộ token):**
   ```json
   {"type":"rpc","cmd":"voice_gateway_config","params":{"action":"get"}}
   ```
   Trả về: `ok`, `mode` (`xiaozhi` | `nemo_pilot`), `url`, `protocol_version`, `fallback_to_xiaozhi`, `hello_timeout_ms`, `cooldown_sec`, `has_token`, `active_transport`, `fallback_count`, `primary_fail_streak`, `in_cooldown`.

2. **Bật Nemo Voice Gateway LAN trên DB-001 (tự động fallback XiaoZhi nếu Gateway lỗi):**
   ```json
   {
     "type":"rpc",
     "cmd":"voice_gateway_config",
     "params":{
       "action":"set",
       "mode":"nemo_pilot",
       "url":"ws://<MAC_LAN_IP>:8080/voice",
       "token":"<NEMO_TOKEN_>=24_CHARS>",
       "protocol_version":2,
       "fallback_to_xiaozhi":true,
       "hello_timeout_ms":3000,
       "cooldown_sec":30
     }
   }
   ```

3. **Rollback tức thì về XiaoZhi gốc (không cần reboot):**
   ```json
   {"type":"rpc","cmd":"voice_gateway_config","params":{"action":"reset"}}
   ```
   (Hoặc `"action":"set","mode":"xiaozhi"` để giữ URL/token cho lần thử kế tiếp.)

---

## 3. Ranh giới kiểm thử & Quy trình thử nghiệm trên Mac mini M4 + DB-001

> **Trung thực trạng thái kiểm thử:** Phiên triển khai này chạy trên **Linux Cloud VM** không có USB nối với `DB-001`, không có mạng LAN của Mac mini M4, không có `~/esp/esp-idf-v6.0.2`, và không có `GEMINI_API_KEY`. Các kết quả test cục bộ trên VM **không** thay thế cho kiểm thử Mac ARM, API Gemini thật, hay phần cứng `DB-001`.

### Bước A — Chạy Mock & Live 1 lượt trên Mac mini M4 (P0 → P1)
```bash
git fetch origin
git checkout feat/nemo-voice-gateway
cd services/nemo-voice-gateway
brew install opus   # chỉ khi chưa cài
python3 -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt
python -m unittest discover -s tests -v

# Tạo token ngẫu nhiên (không commit)
umask 077
printf 'export NEMO_TOKEN=%s\n' "$(python -c 'import secrets; print(secrets.token_urlsafe(32))')" > .env
chmod 600 .env
source .env

# Mock test (v1/v2/v3, auto mode, barge-in)
export NEMO_PROVIDER=mock
python -m nemo_gateway.server
```
Terminal 2:
```bash
source .venv/bin/activate && source .env
curl -fsS http://127.0.0.1:8080/healthz
python pilot_client.py --version 1 --output mock.wav
python pilot_client.py --version 2 --mode auto
python pilot_client.py --version 3 --test-barge-in
afplay mock.wav
```

Khi Mock PASS và muốn thử Gemini thật (1 phiên, key nhập ẩn):
```bash
source .venv/bin/activate && source .env
printf 'Gemini API key: '; read -rs GEMINI_API_KEY; printf '\n'
export GEMINI_API_KEY NEMO_PROVIDER=gemini NEMO_LIVE_CONFIRM=YES NEMO_LANGUAGE=vi-VN
python -m nemo_gateway.server
```
```bash
say -o pilot.aiff 'Hello Nemo. What can a friendly robot do?'
afconvert -f WAVE -d LEI16@16000 -c 1 pilot.aiff pilot.wav
python pilot_client.py --input pilot.wav --output reply.wav
afplay reply.wav
# Xong: Ctrl+C server, `unset GEMINI_API_KEY NEMO_LIVE_CONFIRM`, xóa pilot.* / reply.wav
```

### Bước B — Build & nạp firmware nhánh `feat/nemo-voice-gateway` lên DB-001 (P2)
> Lưu ý an toàn: **tắt/rút nguồn servo** trong lần thử bench đầu tiên; backup cấu hình trước khi nạp; **không** erase NVS; **không** mở lại cổng serial trong lúc ESP32-S3 đang tự kiểm tra OTA.

```bash
cd /path/to/deskbot
./firmware/build_deskbot.sh build
# Kiểm tra kích thước app partition và xác nhận không có lỗi/warning
./firmware/build_deskbot.sh -p <serial-port-DB-001> flash monitor
```

### Bước C — Thử nghiệm LAN trên DB-001
1. Trên Mac mini M4:
   ```bash
   cd services/nemo-voice-gateway && source .venv/bin/activate && source .env
   export NEMO_HOST=0.0.0.0 NEMO_DEVICE_ALLOWLIST=DB-001
   export NEMO_PROVIDER=mock   # xác nhận đường âm thanh & phụ đề trước khi bật gemini
   python -m nemo_gateway.server
   ```
   Lấy IP LAN: `ipconfig getifaddr en0`.
2. Gửi Cloud RPC `voice_gateway_config` (`action: "set"`, `mode: "nemo_pilot"`, `url: "ws://<IP>:8080/voice"`, `token: "$NEMO_TOKEN"`, `protocol_version: 2`, `fallback_to_xiaozhi: true`, `hello_timeout_ms: 3000`).
3. Kiểm tra checklist P2 bắt buộc:
   - [ ] `voice_gateway_config` `get` báo `mode: "nemo_pilot"`, `has_token: true` (không lộ chuỗi token).
   - [ ] Gọi `"Nemo"` → nghe phản hồi Mock tone 440 Hz + thấy phụ đề `MOCK: đường âm thanh hoạt động.` trên AMOLED.
   - [ ] Chuyển `NEMO_PROVIDER=gemini` (có `GEMINI_API_KEY` + `NEMO_LIVE_CONFIRM=YES`) → thử **10 lượt nói liên tiếp** (có câu dài > 2 s để xác nhận pacing không cắt audio).
   - [ ] Thử gọi `"Nemo"` chen ngang khi đang phát âm thanh → xác nhận WS giữ mở, âm cũ ngắt ngay, không còn audio cũ rò rỉ.
   - [ ] Tắt server trên Mac mini → gọi `"Nemo"` **10/10 lần** phải fallback sạch về XiaoZhi trong `< 5 s`, không crash/reset, `fallback_count` tăng đúng.
   - [ ] Gửi RPC `action: "reset"` → xác nhận `mode: "xiaozhi"` và XiaoZhi hoạt động bình thường không cần flash lại.

### Mẫu báo cáo Bench (từ `PLAN.md`)
```text
Date / machine / commit / installed fw / provider / model / transport:
Input fixture or consented live test:
Result (PASS/FAIL), latency p50/p95, interruption, MCP success:
Audio frames / queue and memory / session usage + billed difference:
Failure signature / rollback status / next action:
```
