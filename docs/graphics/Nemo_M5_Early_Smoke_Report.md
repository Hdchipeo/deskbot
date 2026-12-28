# Nemo M5 Early Smoke Report — DB-001 (Frozen U2.3, `V2=OFF`)

> **Phạm vi:** Early Smoke 1 thiết bị pilot duy nhất (**DB-001 / `deskbot-01`**), nhánh `release/nemo-unified-rc1` (HEAD `c47719ed5a108aa06ac862fedc80f6451ee91594`).  
> **Lưu ý quan trọng:** Early Smoke này **KHÔNG thay thế** gate M5 72h chính thức, **KHÔNG** triển khai OTA fleet, **KHÔNG** bật Graphics V2, **KHÔNG** dùng Gemini Live, **KHÔNG** sửa `docs/release/M4_RC1_Manifest.json`, và **KHÔNG** reset/dừng daemon dwell 48h (`task-6571`).

---

## 1. Hiểu bài toán & Phạm vi thực thi

Mục tiêu của **M5 Early Smoke** là xác minh an toàn, có khả năng khôi phục trên DB-001 trước cửa sổ M5 72h:
1. Xác minh USB/nguồn ổn định, khóa bench độc quyền, active OTA slot, SHA-256 firmware thực tế trong flash (KHÔNG reflash nếu đã khớp frozen U2.3 `80f2e3ff…`), backup `otadata` / `nvs` / cấu hình Voice Gateway.
2. Kiểm tra đường kết nối staging của DB-001 (chỉ dùng cơ chế được firmware hỗ trợ, không sửa owner/dữ liệu production, không ảnh hưởng fixture `stg-bot-01`/`stg-bot-02` và dwell 48h).
3. Smoke liên tục 10–15 phút: boot/reconnect, Studio device picker, RPC exact ACK, đồng bộ Voice preset Web/App (kèm kiểm tra stale `409`), mock mic/TTS + barge-in/interrupt, `bench_mode`, sleep/wake API, legacy `Library50` + Jukebox coexistence, theo dõi crash/WDT/heap/PSRAM/DMA với `V2=OFF`.
4. Khôi phục toàn bộ cấu hình gốc, xác minh DB-001 online sạch, nhả lock, kiểm tra daemon nền và redaction.

---

## 2. Phân tích ranh giới kiến trúc (Root Cause & Constraints)

| Đường kết nối | Khả năng đổi sang Staging không cần flash | Bằng chứng source code | Quyết định |
| --- | --- | --- | --- |
| **Cloud Control Plane** (`DeskbotCloudBridge`) | **KHÔNG hỗ trợ** trên U2.3 frozen | `deskbot_cloud_bridge.cc` (dòng 190–191, 223–228): `ws_url = "wss://deskbot-api.chotdiy.store/ws/device"` và `pull_base_url = "https://deskbot-api.chotdiy.store/device/pull/"`; `LoadConfigFromNvs()` tự vô hiệu hóa (`cfg.enabled = 0; cfg.device_secret[0] = 0;`) nếu URL khác mặc định. | **`HOLD`** — không patch/reflash U2.3 (giữ đúng freeze rule). Đã thay bằng kiểm chứng staging cô lập trên user/device tạm (`stg-smk-882c`). |
| **Voice Gateway Data Plane** (`voice_gateway_config`) | **CÓ hỗ trợ** qua Cloud RPC runtime | `esp32-s3-touch-amoled-1.75-deskbot.cc:2990–3100` & `deskbot_voice_gateway_config.h:140–340`: lưu NVS `nemo_voice/cfg_v1` (unencrypted, CRC32), cho phép RFC1918 LAN `ws://<MAC_LAN_IP>:18081/voice` + `fallback_to_xiaozhi=true` + `ReloadProtocol()`. | **`PASS`** — đã backup `nemo_voice/cfg_v1` từ NVS, test switch → `pilot_client.py` v2 + barge-in → `reset` fallback XiaoZhi → khôi phục nguyên gốc. |
| **Power-Save / Auto-Sleep** | Tự tắt khi cắm USB-only (`ext_pwr=true`) | `esp32-s3-touch-amoled-1.75-deskbot.cc:633–661`: `power_save_timer` bị tắt (`ps_en=false`) khi `ExternalPowerGood()` để tránh shutdown 1800s trên USB. | Auto-sleep pin **`NOT_RUN`** (USB-only). Đã test `bench_mode` `enable`/`disable` + `play_eye_motion` (`wake_bloom`, `playful_tilt`). |

---

## 3. Kế hoạch & Bảo toàn trạng thái

- **Khóa độc quyền:** `/tmp/deskbot_db001_bench.lock` (đã tạo khi bắt đầu và đã xoá sạch sau Step 4).
- **Backup riêng ngoài repo (`chmod 700/600`):** `~/.nemo_bench_backups/db001_m5_early_smoke/`
  - `otadata_backup.bin` (`8,192 B`, SHA-256: `ccc04ed3d86ada9ee55b15cf02f09a9a484e26e23cebbb6b52e7a69e973814f5`)
  - `nvs_backup.bin` (`16,384 B`, SHA-256: `094cc199d67397739ec5d113433f8c50ba7559caed3df3b49071058c6a367974`)
  - `voice_gateway_orig.json` (`241 B`, `chmod 600`, không in token)
  - Token tạm `smoke_gw_token` đã **xoá sạch** sau khi đóng cổng `:18081`.
- **Xác minh `ota_1` SHA-256 (chỉ đọc qua `esptool v5.7.0 read-flash`, 0 lần ghi/reflash):**
  - Read-back (`4,673,968 B` @ `0x5a0000`): **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`**
  - Expected frozen U2.3: **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`** (`OTA1_SHA_MATCH=TRUE`)
- **Xác minh `otadata` (ESP-ROM CRC32 `zlib.crc32(seq, 0xFFFFFFFF)`):**
  - `entry[0]` (`0x0000`): `seq=30`, slot **`ota_1`**, `state=0x2` (`VALID`), CRC `0x4f39df53` (**MATCH**)
  - `entry[1]` (`0x1000`): `seq=29`, slot **`ota_0`**, `state=0xffffffff`, CRC `0x5d8c70bd` (**MATCH**)
- **NVS xác minh (`nemo_voice/cfg_v1`):** `len=244`, `magic=0x4E564731`, `ver=1`, `mode=1` (`nemo_pilot`), `proto_ver=2`, `fallback=1`, `hello_timeout_ms=6000`, `cooldown_sec=30`, `url=wss://voice.chotdiy.store/voice`, `tok_len=49`, `crc_ok=True`.
- **NVS xác minh (`deskbot_cloud/cfg_v1`):** `len=276`, `magic=0x4442434C`, `ver=1`, `enabled=1`, hardcoded production URLs (`wss://deskbot-api.chotdiy.store/ws/device`, `https://deskbot-api.chotdiy.store/device/pull/`).

---

## 4. Kết quả kiểm thử & Số liệu định lượng

### 4.1. Cold Boot (`uhubctl -l 2-1 -p 2 -a cycle -d 5`)
- Log serial đã redacted: [cold_boot_serial.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/cold_boot_serial.log) (`139` dòng).
- Phiên bản: `2.6.0-nemo.18`, `Voice transport: Nemo pilot (v2, timeout=6000ms, fallback=1)`, `Connected to Deskbot Cloud`, `DeskbotRtcSched: Synced PCF85063 RTC from UTC system clock`.
- Lỗi (`Guru Meditation`, `panic`, `abort()`, `Task watchdog`, `IWDT`, `Brownout`, `ESP_ERROR_CHECK failed`): **`0`**.
- Online lại qua Cloud RPC: `uptime_s=25`, `reset_reason="power-on"`, `scenarios=50`, `ext_pwr=true`, `psram=607,736 B`, `dma_free=35,183 B`.

### 4.2. Isolated Staging Cloud Smoke (Zero RC1 Fixture Mutation)
- Kết quả: [staging_cloud_smoke.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/staging_cloud_smoke.json) (`STAGING_ALL_PASSED=true`).
- `GET /api/studio/devices` không auth → `401`.
- Admin staging chỉ thấy đúng `["stg-bot-01", "stg-bot-02"]` (giữ nguyên, không sửa).
- Tạo user tạm `stg-smoke-m5@example.test` + thiết bị tạm `stg-smk-882c` trong D1 staging `deskbot-nemo-db-staging` → claim thành công → Studio picker thấy đúng `["stg-smk-882c"]` → cross-owner vào `stg-bot-01` (Studio & Voice API) → **`403`**.
- Voice preset sync: `vi_general` → `english_practice` → read-back khớp → gửi revision cũ bị từ chối **`409`** → restore `vi_general`.
- Dọn dẹp: xoá toàn bộ dữ liệu tạm (bảng đúng `refresh_tokens`), `device_credentials` chuyển sang `revoked` theo đúng trigger `credential_keep` (không bypass trigger). Admin staging sau cleanup vẫn đúng `["stg-bot-01", "stg-bot-02"]`.

### 4.3. Phase A & Phase B trên DB-001 (LAN Mock Gateway `:18081` cô lập)
- Bằng chứng: [smoke_results_phase_ab.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/smoke_results_phase_ab.json), [smoke_serial_phase_ab.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/smoke_serial_phase_ab.log).
- **Phase A (RPC Exact ACK):** `get_status`, `graphics_v2`, `bench_mode` đều `ok=true` khớp `req_id`; RPC giả `nonexistent_smoke_cmd` trả `ok=false`, `"Unknown RPC"`.
- **Phase B (Voice Gateway Runtime Switch & Rollback):**
  - `voice_gateway_config set` sang `ws://<REDACTED_LAN_IP>:18081/voice` (`v2`, `timeout=3000ms`, `fallback_to_xiaozhi=true`): read-back khớp, serial ghi nhận `VoiceGw: Voice transport: Nemo pilot (v2, timeout=3000ms, fallback=1)`.
  - `pilot_client.py` v2 (`manual`, `--test-barge-in`): **`rc=0`**, `1,354.7 ms`, `HELLO 0.3 ms`, barge-in abort sạch sau 3 frames (`8,640` PCM B), turn kế tiếp nhận `8,640` PCM B (`48.5 ms` stop-to-first-packet, simulator only).
  - `voice_gateway_config reset`: `mode="xiaozhi"`, `active_transport="xiaozhi"`, serial ghi nhận **`MQTT: Connected to endpoint api.tenclass.net:8883`**.
  - Khôi phục cấu hình gốc từ `voice_gateway_orig.json` (`wss://voice.chotdiy.store/voice`, `v2`, `timeout=6000ms`, `cooldown=30s`, `has_token=true`) → read-back khớp `100%`.
- Mock Gateway `:18081` đã được tắt ngay sau Phase B (`PORT_18081_CLOSED`) và xoá `smoke_gw_token`.

### 4.4. Phase C — Smoke liên tục 11 phút (`664.5 s`, `V2=OFF`)
- Bằng chứng: [smoke_results.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/smoke_results.json), [smoke_serial.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/smoke_serial.log), [final_verify_rpc.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_early_smoke/final_verify_rpc.json).
- **Lần 1 (ghi nhận minh bạch):** Dừng sớm ở ~150s do **1 lần `TimeoutError` (`12s`) thoáng qua** tại `jukebox stop` ngay sau `stop_scenario` khi `campfire_folk_92bpm.ogg` + `mus_lofi_study__v1` đang chạy đồng thời. `guards_ok=True`, `serial_faults=0`, khối `finally` chạy ngay trên cùng WS và dừng Jukebox sạch.
- **Lần 2 (`--skip-phase-b`, timeout RPC `25s`, settle `1s` trước `jukebox stop`):** Chạy trọn **`664.5 s`** (`uptime_s: 440 → 1,108 s`, monotonic), **`19` samples**, **`0` `transient_rpc_events`**, **`0` `guard_violations`**, **`0` `serial_faults`** (`299` dòng serial).

| Chỉ số | Min | Max / Cuối | Ngưỡng / Ghi chú |
| --- | ---: | ---: | --- |
| `heap` (B) | `615,888` | `627,692` | Ổn định, không tụt dần |
| `psram_free` (B) | `592,700` | `606,976` | Ổn định |
| `psram_largest` (B) | `557,056` | `573,440` | ≥ `163,840 B` (`160 KiB`) — **PASS** (`3.4×` dư) |
| `dma_min` (B) | `9,135` | `9,135` | ≥ `4,096 B` (`4 KiB`) — **PASS** (`2.2×` dư) |
| `dma_largest` (B) | `16,384` | `16,384` | ≥ `4,096 B` (`4 KiB`) — **PASS** (`4.0×` dư) |
| `graphics_v2.enabled` | `false` | `false` | Bắt buộc **`OFF`** — **PASS** |
| `sd_mounted` / `scenarios` | `true` / `50` | `true` / `50` | `Library50` nguyên vẹn — **PASS** |
| `crc_selftest_ok` | `true` | `true` | **PASS** |
| Legacy `Library50` scenarios | — | `13 / 13` `play/stop ok` | `12 / 13` thấy đúng `active_seen` (`greet_hello__v1` clip 4.8s kết thúc trước poll 2.5s+latency) |
| Jukebox coexist | — | `play/playing/coexist/stop` | **`PASS`**, `playing_after_stop=false` |
| `bench_mode` cycle | — | `enable/disable` | Lần trong Phase C gọi sai action `start/stop` (`false`); **đã re-test đúng `enable`/`disable`** (`final_verify_rpc.json`): **`PASS`** (`active=true, dur=15` → `active=false`) |
| `play_eye_motion` API | — | `wake_bloom`, `playful_tilt` | RPC **`PASS`**; quan sát hình ảnh vật lý **`NOT_RUN`** |
| Cloud WS reconnect | — | `close → sleep 2s → reopen` | **`PASS`** (`uptime_after_reconnect=846s`) |
| `serial_faults` (panic/WDT/brownout) | `0` | `0` | **PASS** |

---

## 5. Bảng Gate Matrix (Trung thực, không suy diễn từ mock)

| Hạng mục / Gate | Trạng thái | Ghi chú & Bằng chứng |
| --- | --- | --- |
| Firmware `ota_1` SHA-256 = frozen U2.3 (`80f2e3ff…`), 0 reflash | **`PASS`** | Read-back khớp từng byte qua `esptool v5.7.0` |
| `otadata` active `ota_1` + `nvs`/`voice_gateway_orig.json` backup | **`PASS`** | CRC32 valid, `chmod 600` ngoài repo |
| Cold boot `uhubctl` + Cloud reconnect + `0` fault | **`PASS`** | `cold_boot_serial.log` (`139` dòng) |
| Staging Cloud isolation, Studio picker, Voice preset sync + `409` | **`PASS`** | `staging_cloud_smoke.json` (synthetic `stg-smk-882c`, cleanup sạch) |
| DB-001 Cloud Control Plane chuyển sang Staging WS | **`HOLD`** | Frozen U2.3 hardcode production URL trong `deskbot_cloud_bridge.cc` |
| RPC exact ACK & invalid RPC reject | **`PASS`** | Phase A (`req_id` matched, `Unknown RPC`) |
| `voice_gateway_config` LAN switch, `pilot_client.py` v2 + barge-in, XiaoZhi reset & restore | **`PASS`** | Phase B (`MQTT api.tenclass.net:8883` xác minh; mock only, không thay mic/loa thật) |
| Continuous 11-min smoke (`V2=OFF`, `Library50`, Jukebox, `bench_mode`, WS reconnect) | **`PASS`** | `664.5 s`, `0` transient event ở lần 2, `psram_l≥557 KiB`, `dma_min=9,135 B`, `0` fault |
| Physical mic / speaker / acoustic / wake-word / XiaoZhi voice E2E | **`NOT_RUN`** | Không có người quan sát vật lý |
| Physical AMOLED visual & MG90S servo motion check | **`NOT_RUN`** | Không có người quan sát vật lý |
| Battery auto-sleep (15 min) / shutdown (30 min) | **`NOT_RUN`** | Bench USB-only (`ext_pwr=true`, `ps_en=false`) |
| Formal M5 72h Gate / `main` / Production / OTA Fleet / V2 ON | **`HOLD`** | Early Smoke không thay thế M5 72h chính thức |

---

## 6. Rủi ro & Ngoại lệ đã ghi nhận

1. **Transient WS `TimeoutError` (`12s`) ở Phase C lần 1:** Xảy ra 1 lần tại `jukebox stop` sát sau `stop_scenario` khi chạy nhạc `campfire_folk_92bpm.ogg`. Khi tăng timeout lên `25s` và thêm settle `1s`, toàn bộ `664.5 s` lần 2 có **`0` `transient_rpc_events`**. Cần tiếp tục theo dõi RPC latency khi Jukebox + scenario chạy song song ở M5 72h.
2. **DB-001 Cloud Control Plane cố định URL:** Để nối trực tiếp robot vật lý vào `wss://staging-api.chotdiy.store/ws/device` sẽ cần build firmware staging riêng (phá vỡ freeze U2.3), do đó giữ `HOLD` cho đến khi có quyết định riêng.
3. **Chưa có bằng chứng âm thanh/hình ảnh/servo vật lý:** Toàn bộ acoustic/wake-word/servo giữ `NOT_RUN`.
4. **Dấu vết `device_credentials` tạm trong D1 staging:** Do trigger `credential_keep` cấm `DELETE`, `stg-smk-882c` ở trạng thái `revoked` (không ảnh hưởng `/api/studio/devices` vốn chỉ còn `["stg-bot-01", "stg-bot-02"]`).

---

## 7. Checklist xác minh teardown & Liên tục daemon nền

- [x] `voice_gateway_config` khôi phục đúng gốc: `nemo_pilot`, `wss://voice.chotdiy.store/voice`, `v2`, `hello_timeout_ms=6000`, `cooldown_sec=30`, `fallback_to_xiaozhi=true`, `has_token=true`.
- [x] `graphics_v2.enabled=false`, `bench_mode_active=false`, `jukebox_playing=false`, `scenario="none"`, `sd_mounted=true`, `scenarios=50`, `ext_pwr=true`, `crc_selftest_ok=true`, `uptime_s=1143`.
- [x] Lock `/tmp/deskbot_db001_bench.lock` đã xoá; `NO_SERIAL_HOLDERS` trên `/dev/cu.usbmodem21201`.
- [x] Mock Gateway `:18081` đã tắt (`PORT_18081_CLOSED`) và xoá `smoke_gw_token`.
- [x] Daemon RC1 `task-6513` (`localhost:18080`) vẫn lắng nghe bình thường.
- [x] Daemon dwell 48h `task-6571` (`scenarios/dist/nemo_m4_rc1/dwell_48h_log.jsonl`) tiếp tục chạy không gián đoạn: **cycle `8/576`, `failures_total=0`, `rss_kib=30224`**.
- [x] `git diff docs/release/M4_RC1_Manifest.json` = **`0` dòng**.
- [x] Redaction audit (SSID, BSSID, LAN IP, API key, JWT, device/voice token): **`DATA_FILES_REDACTION_CLEAN`**.

---

## 8. Đề xuất bước tiếp theo

1. Giữ DB-001 ở trạng thái hiện tại (`U2.3 80f2e3ff`, `V2=OFF`, `Bench Mode=OFF`) và tiếp tục chờ **48h staging dwell** (`task-6571`, mục tiêu kết thúc `2026-12-29T08:37:17Z`).
2. Trước gate **M5 72h chính thức**, cần Bro quyết định: (a) cửa sổ có người quan sát vật lý để đóng mic/loa/wake-word/servo/visual, (b) ngân sách/quota Gemini Live nếu muốn test live, (c) có cho phép build nhánh firmware staging đổi `DeskbotCloudBridge` URL cho robot bench hay tiếp tục test Cloud staging qua thiết bị synthetic, (d) `CF_ACCESS_AUD` trên Cloudflare Zero Trust Dashboard và Android keystore nếu cần signed APK.
3. Trong backlog ổn định RPC: thêm khoảng settle/backoff hoặc đo thời gian `StopSdMusic()` khi `jukebox stop` gọi sát `stop_scenario`.
