# Nemo Voice Gateway — pilot v0.2

Phiên bản đã review và cứng hóa từ bản pilot v0.1 để sẵn sàng thử nghiệm trên **Mac mini M4** và robot **DB-001** (nhánh `feat/nemo-voice-gateway`, tách từ `feat/codex/nemo-015-ios` / `1269d4d258`).

Mặc định chạy **mock** (tạo tone tổng hợp 440 Hz, không gọi Internet, không mất credit) và chỉ lắng nghe loopback `127.0.0.1:8080`. Xem tài liệu review + bench runbook đầy đủ tại [`../../docs/nemo-voice-gateway-plan.md`](../../docs/nemo-voice-gateway-plan.md).

## Những điểm đã cứng hóa so với bản zip v0.1
- **Paced downlink** (`NEMO_PACING=1`, burst 3 frame = 180 ms, sau đó giãn theo `frame_duration`) tránh tràn hàng đợi decode 1.2 s (`MAX_DECODE_PACKETS_IN_QUEUE=20`) trên ESP32-S3.
- **TTS start lead** (`NEMO_TTS_START_LEAD_MS=40`) tránh race khi firmware nhận binary frame trước khi `SetDeviceState(kDeviceStateSpeaking)` chạy xong.
- **In-session barge-in** khi nhận `abort` (mặc định giữ WebSocket mở, tăng generation, xóa queue phát, phát `tts.stop`, reset lượt upstream) để tương thích lệnh gọi `"Nemo"` khi đang nói trên DB-001.
- **Hỗ trợ `listen.start` mode `auto`** trong `MockProvider` (tự phản hồi sau `NEMO_MOCK_AUTO_TRIGGER_FRAMES=15` frame = 900 ms) vì DB-001 mặc định dùng `kListeningModeAutoStop` và không gửi `listen.stop`.
- **Pre-roll bất đồng bộ** (`NEMO_PREROLL_MAX_FRAMES=10`): khởi động handshake upstream ở background khi `listen.start`, không block vòng nhận `ws.recv()`.
- **Phụ đề streaming** (`tts.sentence_start` phát dần khi đang nói thay vì chờ đến `turnComplete`).
- **Allowlist thiết bị** (`NEMO_DEVICE_ALLOWLIST=DB-001`) kiểm tra `X-Nemo-Device-Id` / `Device-Id`.
- **Xác thực Gemini qua header** `x-goog-api-key` (không đặt API key lên query string URL).

## macOS Apple Silicon (Mac mini M4) — 3 bước turnkey

```bash
git fetch origin && git checkout feat/nemo-voice-gateway
cd services/nemo-voice-gateway

# 1) P0: Cài libopus + .venv + unit test + tạo ~/.config/nemo-voice-gateway/env + mock smoke test
./scripts/mac_setup.sh

# 2) P1: Thử 1 lượt Gemini Live thật bằng giọng tổng hợp macOS (nhập key ẩn, tự dọn key/file tạm)
./scripts/mac_p1_gemini_trial.sh

# 3) P2: Chạy LAN bench cho DB-001 (thử mock trước, sau đó đổi --provider gemini)
./scripts/mac_p2_lan_bench.sh --provider mock --device-id DB-001
# ./scripts/mac_p2_lan_bench.sh --provider gemini --device-id DB-001
```

Tùy chọn chạy nền sau khi P1 & P2 PASS (plist **không** chứa token/API key; bí mật nằm riêng trong `~/.config/nemo-voice-gateway/env` `chmod 600`):

```bash
./scripts/mac_launchd.sh install
./scripts/mac_launchd.sh status
./scripts/mac_launchd.sh logs
# Gỡ: ./scripts/mac_launchd.sh uninstall
```

## Chạy thủ công từng bước (tham khảo)

```bash
cd services/nemo-voice-gateway
brew install opus  # chỉ nếu chưa cài
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
python -m unittest discover -s tests -v

umask 077
printf 'export NEMO_TOKEN=%s\n' "$(python -c 'import secrets; print(secrets.token_urlsafe(32))')" > .env
chmod 600 .env
source .env
export NEMO_PROVIDER=mock
python -m nemo_gateway.server
```

Terminal thứ hai:

```bash
source .venv/bin/activate
source .env
curl -fsS http://127.0.0.1:8080/healthz
python pilot_client.py --version 1 --output mock.wav
python pilot_client.py --version 2 --mode auto
python pilot_client.py --version 3 --test-barge-in
afplay mock.wav
```

## Gemini Live thật (1 phiên thử nghiệm, key chỉ trên server)

```bash
source .venv/bin/activate
source .env
printf 'Gemini API key: '
read -rs GEMINI_API_KEY; printf '\n'
export GEMINI_API_KEY
export NEMO_PROVIDER=gemini NEMO_LIVE_CONFIRM=YES NEMO_LANGUAGE=vi-VN
python -m nemo_gateway.server
```

Tạo WAV tổng hợp 16 kHz và thử 1 lượt:

```bash
source .venv/bin/activate
source .env
say -o pilot.aiff 'Hello Nemo. What can a friendly robot do?'
afconvert -f WAVE -d LEI16@16000 -c 1 pilot.aiff pilot.wav
python pilot_client.py --input pilot.wav --output reply.wav
afplay reply.wav
```

Kết thúc: Ctrl+C server, `unset GEMINI_API_KEY NEMO_LIVE_CONFIRM`, xóa các file WAV tạm.

## Nghe thử Voice Studio P0B

Chạy từ thư mục Gateway để xem ma trận tám mẫu vi-VN. Mỗi giọng dùng cùng một câu với hai persona.

```bash
python -m scripts.voice_studio_audition --output-dir /tmp/nemo-audition Leda Zephyr Autonoe Sadachbia
```

Sau khi xác nhận đúng dự án Gemini và còn quota, dùng cùng lệnh với `--live` trong môi trường đã nạp `GEMINI_API_KEY` và `NEMO_LIVE_CONFIRM=YES`. Script tạo mẫu tuần tự, bỏ qua WAV đã có và dừng khi provider báo lỗi. Chấm độ rõ thanh điệu, giọng miền Nam và chất Nemo trên cùng loa, cùng mức âm lượng.

Cloud chỉ phục vụ mẫu thử đã duyệt từ R2 tại `voice_previews/trial-v1/<voice>_<locale>.wav`. Một lượt nghe từ Web/App khi chưa có mẫu trả về trạng thái chưa sẵn sàng. Bản mẫu thử của app dùng persona `nemo_youthful_v1` như hội thoại.

## Thử nghiệm LAN với DB-001 (tạm thời, không expose Internet)

```bash
source .venv/bin/activate
source .env
export NEMO_HOST=0.0.0.0
export NEMO_DEVICE_ALLOWLIST=DB-001
export NEMO_PROVIDER=mock   # kiểm tra Mock trước, sau đó mới đổi sang gemini
python -m nemo_gateway.server
```

Lấy IP LAN của Mac mini (`ipconfig getifaddr en0`), cấu hình DB-001 qua Cloud RPC `voice_gateway_config` (xem [`../../docs/nemo-voice-gateway-plan.md`](../../docs/nemo-voice-gateway-plan.md)).

## Voice Studio P1B DSP pilot

Build the pinned MIT Signalsmith worker before opting in a test device.

```bash
cmake -S native -B build/voice-dsp -DCMAKE_BUILD_TYPE=Release
cmake --build build/voice-dsp --parallel
NEMO_DSP_TEST_WORKER="$PWD/build/voice-dsp/nemo-voice-dsp" python -m unittest discover -s tests -v
```

Set `NEMO_DSP_WORKER` to the absolute executable path and list specific devices in
`NEMO_DSP_DEVICES`. The Cloud route uses the authenticated device ID from the
voice token. A LAN-only pilot additionally requires that ID in
`NEMO_DEVICE_ALLOWLIST` and explicit local voice and persona settings. The
enabled profile covers Zephyr, Gemini Live 1, vi-VN, and `nemo_youthful_v1`.
Sadachbia, English practice, and devices outside the list use PCM bypass.

Each opted-in session uses one isolated worker with bounded PCM exchanges.
A failure before processed PCM has left the DSP stage replays its buffered
source once. A later failure interrupts that turn and leaves subsequent turns
on bypass. On barge-in the old generation is invalidated without flushing.
Only a natural completion flushes the lookahead tail.

The authenticated Gateway preview accepts an optional `X-Nemo-DSP-Device` header.
Its effect uses the same worker and flags as a session. It caches the raw
Gemini preview and processes that WAV locally when required. Device-scoped
responses use `private, no-store`. The existing owner preview catalog remains
under Cloud control.

```bash
python -m scripts.benchmark_voice_dsp --worker "$PWD/build/voice-dsp/nemo-voice-dsp" \
    --source /path/to/zephyr-01.wav --csv /path/to/benchmark-p1b.csv
```

## Voice Studio P2A control plane

Apply D1 migration `0011_voice_studio.sql` before starting the updated Worker.
The new Gateway requests a fresh snapshot for each session. It reports the
revision, snapshot hash, ownership epoch and actual DSP profile after setup.
Published changes and rollback take effect on the next session. A Studio bypass
override takes precedence over `NEMO_DSP_DEVICES`, and Zephyr DSP still requires
the device to be allowlisted. Migration leaves the default preset unset.

For processed previews, bind a private bucket as `VOICE_STUDIO_PREVIEWS` or use
the existing private `SD_STAGING` binding. Set `VOICE_STUDIO_PREVIEW_URL` in the
Cloud Worker to the trusted Gateway origin for that environment. The renderer
requires `VOICE_GATEWAY_SHARED_SECRET` to match the Gateway control secret.
Upload an existing PCM16 mono WAV (24 kHz, at most 10 seconds) to the admin
draft endpoint before publishing a preview source. Slider changes use this
PCM and the native worker. A pending response (`202`) can be retried and a
quota response (`429`) leaves cached previews available.
