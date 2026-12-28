# Nemo Release M5-A — DB-001 Real Voice & Fallback Validation (`PARTIAL / BLOCKED`)

> **Trạng thái tổng thể:** **`PARTIAL / BLOCKED`** — phần offline (CI, dwell 48h, native DSP 6 thanh tiếng Việt, `SIMULATOR_ONLY` 5 turns + barge-in, static root-cause audit `StopSdMusic()`) đã **PASS**; phần phần cứng **DB-001 Real Voice / Acoustic / Timeout Fallback / 10-cycle Jukebox RPC** bị chặn do **DB-001 bị rút USB vật lý lúc `2026-12-27T12:02:51Z`** (`IMU picked_up` → `tilted_side -52.0°` → `Errno 6`).  
> **Lưu ý:** Không reflash firmware, không sửa RC1 source / `docs/release/M4_RC1_Manifest.json`, không dừng/reset `task-6513` hoặc `task-6571`, không gọi Gemini Live, không deploy production.

---

## 1. Hiểu bài toán & Phạm vi thực thi

Mục tiêu M5-A (song song với M4 dwell 48h trên `release/nemo-unified-rc1` @ `fac94a2ecb52920ecd037dff5504ccb41f335827`):
1. Kiểm tra RC1 CI, dwell 48h, trạng thái & SHA-256 DB-001 U2.3 (`80f2e3ff…`), nguồn USB, exclusive bench lock, backup cấu hình trước test.
2. Đo native DSP 24 kHz trên mẫu 6 thanh tiếng Việt (`≤ 80 ms`).
3. Test đường âm thanh thật mic → DB-001 → LAN Mock Gateway (+ native DSP) → loa (`wake`, 6 thanh, multi-turn, barge-in `< 250 ms`, reconnect, XiaoZhi fallback khi Gateway timeout), tách biệt tuyệt đối với `pilot_client.py` simulator (`SIMULATOR_ONLY`).
4. Audit nguyên nhân gốc RPC `jukebox stop` + `stop_scenario` (`0` crash/WDT, `V2=OFF`, `Library50` nguyên vẹn) — không coi tăng timeout là đã sửa root cause.

---

## 2. Phân tích nguyên nhân gốc (Sự cố rút USB & `StopSdMusic()`)

### 2.1. DB-001 mất kết nối vật lý trong Step 3A
Bằng chứng serial thực tế ([m5_a_serial.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/m5_a_serial.log)):
```text
[12:02:49.037] I (11318608) DeskbotDisplay: Perf | ... DMAFree=10151
[12:02:49.590] I (11319165) MQTT: MqttProtocol deinit
[12:02:49.785] I (11319358) VoiceGw: Voice transport: Nemo pilot (v2, timeout=3000ms, fallback=1)
[12:02:49.981] I (11319555) Deskbot2Board: IMU event: picked_up (intensity=0.16, angle=0.0)
[12:02:51.202] I (11320775) Deskbot2Board: IMU event: tilted_side (intensity=51.96, angle=-52.0)
[SERIAL_ERR] SerialException: read failed: [Errno 6] Device not configured
```
- Xác minh USB (`uhubctl -l 2-1 -p 2`): `0100 power` (không còn thiết bị enumerate trên `/dev/cu.usbmodem*`).
- Xác minh Cloud RPC: `{"type":"rpc_reply","ok":false,"error":"Deskbot offline"}`.
- **Trạng thái cấu hình NVS pending restore (AN TOÀN):** `nemo_voice/cfg_v1` đang tạm trỏ vào LAN mock `:18081` với **`fallback_to_xiaozhi=true`, `hello_timeout_ms=3000`**, nên khi bật lại DB-001 sẽ tự fallback về XiaoZhi sau 3s. **Cần khôi phục ngay về trạng thái preflight `mode="xiaozhi"`** từ backup riêng `~/.nemo_bench_backups/db001_m5_early_smoke/voice_gateway_m5a_orig.json` ngay khi Bro cắm lại robot.

### 2.2. Phân tích static root cause cho `jukebox stop` + `stop_scenario`
Qua audit source code trên frozen U2.3 (`firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/`):
- `StopSdMusic()` (`esp32-s3-touch-amoled-1.75-deskbot.cc:451–462`) gọi `jukebox_.Stop()` (bên trong `deskbot_music_jukebox.cc:497` gọi `audio_mgr_->StopBgm()`), **sau đó lại gọi thừa `audio_mgr_.StopBgm()` lần thứ hai**.
- `DeskbotAudioManager::StopBgm()` (`deskbot_audio_manager.cc:684–696`) lấy `api_mutex_` với timeout `150 ms`, và `DeskbotSdAudioStreamer::DeinitChannel()` (`deskbot_sd_audio.cc:165–184`) thực thi `esp_opus_dec_close()` + `free()` **đồng bộ ngay trong luồng `deskbot_cloud` RPC** rồi gọi `Schedule(...)` vào LVGL (`DisplayLockGuard`).
- Kết hợp với occasional Cloudflare edge WS stalls (như lúc preflight quan sát được handshake timeout 1 lần trên WS nhưng `/health` vẫn `200 / 1.15s`), cả overhead đồng bộ firmware lẫn tail latency mạng đều đóng góp vào timeout `12s` thoáng qua ở M5 Early Smoke.
- **Kết luận:** Tăng RPC timeout **KHÔNG** phải root-cause fix. Bài stress repro 10 chu kỳ (`0 ms` settle) đã viết sẵn tại [run_jukebox_rpc_audit.py](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/run_jukebox_rpc_audit.py) và giữ **`NOT_RUN`** chờ DB-001 cắm lại.

---

## 3. Kế hoạch & Bảo toàn hệ thống

- **CI `release/nemo-unified-rc1` (`fac94a2`):** Run [`52086531118`](https://github.com/Hdchipeo/deskbot/actions/runs/52086531118) — **`success`** (`4/4`).
- **Dwell 48h (`task-6571`, không reset/chạm):** **`42 / 576` cycles `PASS`, `failures_total=0`, `rss_kib=30224`** (`scenarios/dist/nemo_m4_rc1/dwell_48h_log.jsonl`).
- **RC1 Mock Gateway (`task-6513`):** Vẫn lắng nghe ổn định tại `localhost:18080`.
- **Backup riêng (`~/.nemo_bench_backups/db001_m5_early_smoke/`, `chmod 600`):**
  - `otadata_backup.bin` (`ccc04ed3d86ada9ee55b15cf02f09a9a484e26e23cebbb6b52e7a69e973814f5`)
  - `nvs_backup.bin` (`094cc199d67397739ec5d113433f8c50ba7559caed3df3b49071058c6a367974`)
  - `voice_gateway_orig.json` (`241 B`) — gốc M5 Early Smoke (`mode="nemo_pilot"`)
  - `voice_gateway_m5a_orig.json` (`238 B`) — **gốc preflight M5-A (`mode="xiaozhi"`, `wss://voice.chotdiy.store/voice`, `v2`, `timeout=6000ms`, `cooldown=30s`)**
- **Khác biệt preflight đáng chú ý:** Trước M5-A, DB-001 đang ở **`mode="xiaozhi"`** (`uptime_s=10973`, `psram_largest=524,288 B`, `dma_min=8,915 B`, `dma_largest=10,240 B`, `scenarios=50`, `V2=OFF`, `mic_debug.input_active=true`, `mic1_dbfs=-35.8`, `speaker_volume=100`, `aec_enabled=true`). Wake word cấu hình trong `sdkconfig`: `CONFIG_USE_CUSTOM_WAKE_WORD=y`, `CONFIG_CUSTOM_WAKE_WORD="NEMO"`, `THRESHOLD=18`.
- **Ranh giới phần cứng Mac mini M4:** Có loa tích hợp `Loa Mac mini` (volume gốc `6%`, đã xác minh khôi phục đúng `6%`), **KHÔNG có micro vật lý** (chỉ có virtual `Microsoft Teams Audio`), nên chất lượng âm thanh phát từ loa DB-001 & đánh giá 6 thanh tiếng Việt qua tai người / mic ngoài bắt buộc giữ **`NOT_RUN`**.

---

## 4. Kết quả kiểm thử định lượng

### 4.1. Native DSP Benchmark — 6 thanh tiếng Việt (24 kHz mono PCM16, `nemo-voice-dsp` SHA `6a67b51e…`)
Nguồn: [dsp_benchmark.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/dsp_benchmark.json), câu thử `say -v Linh`: *"Ma, má, mà, mả, mã, mạ. Xin chào Nemo, hôm nay trời đẹp lắm."* (`313,516 B`).

| Số sessions đồng thời | Turns | `worst_case_p95_ms` | `rtf_p95` | `peak_pcm` | Mục tiêu `≤ 80 ms` |
| ---: | ---: | ---: | ---: | ---: | --- |
| `1` | `5` | **`60.274 ms`** | `0.00653` | `17,923` | **`PASS`** |
| `5` | `25` | **`65.818 ms`** | `0.01770` | `17,923` | **`PASS`** |
| `10` | `50` | `89.658 ms` | `0.02707` | `17,923` | Vượt ngưỡng (saturation ceiling) |

### 4.2. `SIMULATOR_ONLY` — `pilot_client.py` v2 + Native DSP (`127.0.0.1:18081`, **KHÔNG phải bằng chứng acoustic thật**)
Nguồn: [simulator_dsp_results.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/simulator_dsp_results.json).
- `HELLO`: `0.2 ms` (`opus 24 kHz, 60 ms`).
- **Barge-in turn 1 (simulator):** abort sạch sau `3` frames (`8,640` PCM B, `barge_in_count: 1`).
- **5 lượt liên tiếp (simulator):** **`5 / 5 PASS`** (`28,800` PCM B / `0.60 s` / `10` frames mỗi lượt).
- **Độ trễ `stop-to-first-packet` (simulator only):** `p50 = 52.7 ms`, **`p95 = 53.1 ms`**, `max = 53.1 ms` (`[53.1, 52.9, 52.3, 52.7, 52.5]`).
- **Native DSP counters trên Gateway:** `dsp_profile='zephyr-38-8-p2-f103-v1'`, **`dsp_degraded=False`**, **`dsp_limited_samples=0`**, `downlink_underruns=0`, `preroll_dropped=0`, `setup_ms=0.3`.

---

## 5. Bảng Gate Matrix (Trung thực, tách biệt Simulator vs Phần cứng thật)

| Hạng mục | Loại bằng chứng | Trạng thái | Kết quả / Lý do |
| --- | --- | --- | --- |
| RC1 CI (`fac94a2`, `52086531118`) | CI | **`PASS`** | `4/4 success` |
| M4 Dwell 48h (`task-6571`) | Live staging | **`PASS` (đang chạy)** | `42/576` cycles, `failures_total=0` |
| DB-001 preflight (U2.3 `80f2e3ff`, `V2=OFF`, `Library50`, `backup`) | Hardware | **`PASS`** | `uptime_s=10973`, `psram_l=524 KiB`, `dma_min=8,915 B`, `mode="xiaozhi"`, `0` reflash |
| Native DSP 6 thanh tiếng Việt (`1` & `5` sessions) | Host M4 binary | **`PASS`** | `p95 = 60.27 / 65.82 ms` (≤ `80 ms`); `10` sessions = `89.66 ms` |
| `pilot_client.py` v2 + native DSP (`5` turns + barge-in) | **`SIMULATOR_ONLY`** | **`PASS`** | `p50=52.7 ms`, `p95=53.1 ms`, `dsp_degraded=False`, `0` underrun |
| `voice_gateway_config` switch sang LAN mock `:18081` | Hardware | **`PARTIAL`** | Serial xác nhận `timeout=3000ms, fallback=1` trước khi bị rút USB |
| Real acoustic wake word (`"NEMO"`, `10x`) | Hardware acoustic | **`NOT_RUN`** | DB-001 rút USB lúc `12:02:51Z` |
| Real 6 thanh tiếng Việt mic → Gateway → loa | Hardware acoustic | **`NOT_RUN`** | DB-001 rút USB + Mac mini không có mic ngoài |
| Real hội thoại liên tiếp (`5x`) & barge-in (`< 250 ms`) | Hardware acoustic | **`NOT_RUN`** | DB-001 rút USB |
| Real Gateway reconnect (`2x`) & XiaoZhi timeout fallback (`:18082`) | Hardware | **`NOT_RUN`** | DB-001 rút USB |
| External room-mic clarity & tai người nghe 6 thanh | Physical observer | **`NOT_RUN`** | Không có micro vật lý trên Mac mini / chưa có observer |
| Gemini Live E2E (`p95 ≤ 2.5s`) | Paid API | **`HOLD`** | Chờ Bro duyệt quota & ngân sách |
| 10-cycle `stop_scenario` + `jukebox stop` RPC stress (`0 ms` settle) | Hardware RPC | **`NOT_RUN`** | Static root-cause audit xong; live repro chờ DB-001 cắm lại |
| Restore DB-001 `voice_gateway_config` về `mode="xiaozhi"` | Hardware | **`PENDING`** | Chờ DB-001 online lại (backup sẵn tại `voice_gateway_m5a_orig.json`) |

---

## 6. Lỗi, Rủi ro & Teardown đã xác minh

1. **Pending restore trên DB-001:** Do rút USB giữa Step 3A, NVS `nemo_voice/cfg_v1` còn `ws://<MAC_LAN_IP>:18081/voice` (`fallback_to_xiaozhi=true, hello_timeout_ms=3000`). Chạy khôi phục về `voice_gateway_m5a_orig.json` (`mode="xiaozhi"`) ngay khi robot online lại.
2. **Sự cố harness đã tự sửa trong phiên (không đụng code repo):**
   - `run_m5_a_gateway.py`: sửa `GatewayServer` → `Gateway(cfg, provider_factory=factory)` + `async with ...serve()`, loại `GEMINI_API_KEY` khỏi env subprocess, sửa `MockProvider` hooks (`audio`/`end`/`cancel_turn`, `('text', ...)`/`('done', None)`), bỏ duplicate kwarg `inst`.
3. **DMA headroom giảm theo uptime:** Lúc preflight `uptime_s=10,973 s` (~3h), `dma_free=10,763 B`, `dma_min=8,915 B`, `dma_largest=10,240 B` (vẫn `> 4 KiB` nhưng thấp hơn nhiều so với `35 KiB` lúc mới boot) — cần theo dõi chặt ở M5 72h.
4. **Teardown Host đã hoàn tất:**
   - [x] Xoá `m5a_gw_token` và `/tmp/m5a_vi6tones_24k.wav` (giữ nguyên backups gốc `chmod 600`).
   - [x] Nhả `/tmp/deskbot_db001_bench.lock` (`BENCH_LOCK_RELEASED`).
   - [x] `PORTS_18081_18082_FREE`, Mac `output volume:6` (khôi phục đúng gốc).
   - [x] `task-6513` (`localhost:18080`) & `task-6571` (`dwell 42/576, failures_total=0`) nguyên vẹn.
   - [x] `git diff docs/release/M4_RC1_Manifest.json firmware/ cloud/ services/ app/` = **`0` dòng**.
   - [x] Redaction audit: **`DATA_FILES_REDACTION_CLEAN`**, **`SCRIPTS_CLEAN`**.

---

## 7. Việc cần Bro thực hiện & Điều kiện bắt đầu M5 72h

1. **Cắm lại USB DB-001** vào Hub `2-1` Port 2 (đặt gần loa Mac mini nếu muốn test acoustic tự động bằng `say`). Ngay khi online lại, agent sẽ:
   - (a) Khôi phục `voice_gateway_config` về đúng `mode="xiaozhi"`,
   - (b) Chạy nốt Step 3 (real wake/6-tone/multi-turn/barge-in/reconnect/`:18082` timeout fallback),
   - (c) Chạy nốt Step 4 (`run_jukebox_rpc_audit.py` 10 chu kỳ `0 ms` settle),
   - (d) Restore sạch & cập nhật báo cáo M5-A hoàn chỉnh.
2. **Xác nhận người quan sát vật lý / micro ngoài** để nghiệm thu chất lượng loa & 6 thanh tiếng Việt (bắt buộc để chuyển từ `NOT_RUN` sang `PASS`).
3. **Duyệt ngân sách/quota Gemini Live** nếu muốn đo `p95 ≤ 2.5s` end-to-end với provider thật trong M5-A / M5 72h.
4. **Điều kiện bắt đầu M5 72h:** (1) M4 dwell 48h hoàn tất sạch (`failures_total=0`, mục tiêu `2026-12-29T08:37:17Z`), (2) DB-001 hoàn tất M5-A real voice/fallback + khôi phục sạch, (3) xác nhận không leak DMA dưới mốc `4 KiB` trong suốt bài Jukebox/Voice liên tiếp, (4) `V2=OFF` giữ nguyên và chốt `CF_ACCESS_AUD` / Android signing nếu yêu cầu parity production.

---

## 8. File bằng chứng (đã redacted)
- [preflight_rpc.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/preflight_rpc.json)
- [dsp_benchmark.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/dsp_benchmark.json) · [dsp_benchmark.csv](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/dsp_benchmark.csv)
- [simulator_dsp_results.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/simulator_dsp_results.json)
- [m5_a_serial.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/m5_a_serial.log)
- [run_m5_a_gateway.py](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/run_m5_a_gateway.py) · [run_m5_a_voice.py](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/run_m5_a_voice.py) · [run_jukebox_rpc_audit.py](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_voice/run_jukebox_rpc_audit.py)
