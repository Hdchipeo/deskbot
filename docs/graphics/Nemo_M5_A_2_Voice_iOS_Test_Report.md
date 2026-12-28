# Nemo M5-A.2 — DB-001 Real Voice & iOS Nemo Voice Internal Test Report

> **Trạng thái tổng thể:** **`PARTIAL`** (DB-001 **`0` panic/fault** qua `420` dòng USB serial liên tục; **Part C staging Voice Studio `5/5 PASS`**; **Part B root cause đã xác định**, native iOS build **`BLOCKED`** vì Mac mini chưa cài `Xcode.app`).  
> **An toàn:** Chỉ nhắm **DB-001 (`deskbot-01`)**, không chạm DB-004, **0** reflash/erase/reboot, **0** Gemini Live call, **0** production deploy, **0** diff source / `M4_RC1_Manifest.json`, **`V2=OFF`**, **`Library50` nguyên vẹn**, giữ nguyên `task-6513` & `task-6571`.

---

## 1. Part A — DB-001 Hardware Real Voice + Continuous USB Serial Logger

- **Identity & Port:** `/dev/cu.usbmodem21201` (Hub `2-1` Port 2, `303a:1001`, `90:70:69:FD:BE:EC`), ELF U2.3 sẵn sàng (`firmware/xiaozhi-esp32/build/xiaozhi.elf`, `57M`, khớp SHA `80f2e3ff…`, `xtensa-esp32s3-elf-addr2line` sẵn sàng).
- **Serial logger liên tục (`6m27s`, `420` dòng):** [m5_a2_serial.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_2/m5_a2_serial.log) — **`0` panic, `0` WDT, `0` brownout, `0` Backtrace**, `uptime_s: 1517 → 1901 s` (monotonic, `reset_reason="power-on"`).
- **Bằng chứng đầy đủ:** [m5_a2_voice_results.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_2/m5_a2_voice_results.json) · [gateway_stderr.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_2/gateway_stderr.log) · [gateway_events.jsonl](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_2/gateway_events.jsonl).

### 1.1. Native DSP & Gateway counters trên toàn bộ session thật (`idle_seconds=8`, `wait_real_idle=45s`)
- Tất cả session thật đều stream Opus từ mic ES7210 DB-001 (`301,440 – 305,280 B` / `157 – 159` frames cho turn `800 ms` tone; `40,320 B` / `14` downlink frames).
- **`dsp_profile='zephyr-38-8-p2-f103-v1'`**, **`dsp_degraded=False`**, **`dsp_limited_samples=0`**, **`downlink_underruns=0`**, **`preroll_dropped=0`**, **`setup_ms = 0.8 – 2.2 ms`**.
- Serial xác nhận DB-001 nhận text & TTS thật: `Application: << MOCK M5-A.2: đã nhận âm thanh từ micro DB-001.` và `TTS stop received (playback_idle=0), draining audio before listening`.
- `CustomWakeWord` (`"NEMO"`, threshold `0.18`) trên các lần detect: **`prob = 0.198 – 0.716`**, **`open_ms = 157 – 1,517 ms`** (đa số `157 – 598 ms`).

### 1.2. Kết quả từng bài test Part A

| Bài test | Trạng thái | Số liệu thực tế | Ghi chú trung thực |
| --- | --- | --- | --- |
| Continuous USB Serial Logger + ELF U2.3 | **`PASS`** | `420` dòng, `0` fault/panic, `uptime_s: 1517→1901` | Sẵn `addr2line` nếu panic tái diễn |
| Wake Word (`10x`, `wait_real_idle=45s`) | **`PARTIAL`** (`6/10`) | `p50=2163.5 ms`, `p95=2582.3 ms`; **10/10 `pre_idle_ok=True`**, 6/6 khớp serial `Opened Nemo Voice Gateway` | 4/10 miss do độ nhạy acoustic thật từ `Loa Mac mini` ở `vol=68` (`Nemo` đơn âm tiết) |
| 6 thanh tiếng Việt (`say -v Linh`) | **`PARTIAL`** (`3/6`) | `ngang`: `131.8 ms` (`-15.6 dBFS`), `huyen`: `196.8 ms` (`-44.5 dBFS`), `nang`: `-154.4 ms`* (`-44.0 dBFS`); 3/6 khớp serial `speaking` | *Giá trị âm do auto-trigger `12` frames (`0.72s`) nổ giữa câu `say -v Linh`; 3 thanh miss do wake trước câu không trigger |
| Multi-turn liên tiếp (`5x`) | **`PARTIAL`** (`3/5`) | `TURN 2`: `323.7 ms`, `TURN 3`: `-211.3 ms`*, `TURN 5`: `394.9 ms` (`p50=323.7 ms`, `p95=394.9 ms`) | 2/5 miss ở bước wake |
| Reconnect (`2x` restart `:18081`) | **`PARTIAL`** (`1/2`) | `RECONNECT 2/2: ok=True` (kết hợp M5-A.1 `2/2` ⇒ tổng `3/4`) | Cycle 1 miss ở bước wake |
| Real Acoustic Barge-in (`3x`, `3000 ms` tone) | **`FAIL`** (`0/3`) | Attempt 3 vào được `speaking` (`3s` tone) nhưng `ser_abort=False`, `gw_int=False` | Cần kiểm tra thêm AEC/wake-word threshold khi loa DB-001 đang phát `vol=100` (`speaker_volume=100`) át tiếng `"Nemo"` từ Mac mini `vol=78` |
| XiaoZhi Timeout Fallback (`:18082` TCP stall) | **`FAIL / UNTRIGGERED`** | `tcp_stall_accepted=0`, `fallback_count=0` | Lượt wake đơn lẻ trước `:18082` không trigger nên DB-001 chưa kết nối thử `:18082` (cần thử với `2–3` lần wake liên tiếp hoặc nút nhấn vật lý) |
| Restore & Read-back | **`PASS`** | Serial `Voice transport: Nemo pilot (v2, timeout=6000ms, fallback=1)` + `Pre-resolved voice.chotdiy.store in 882 ms`; Mac vol **`3%`** | Khớp 100% preflight |
| Loa DB-001 & chất lượng 6 thanh (Bro quan sát) | **`NOT_RUN`** | Mac mini M4 không có mic vật lý | Chờ Bro nghe & xác nhận trực tiếp |
| Gemini Live E2E | **`HOLD`** | Không gọi API | Chờ Bro duyệt budget/quota |

### 1.3. Heap / PSRAM / DMA & Stack High-Water suốt phiên
- Cuối phiên (`uptime_s=1893s`): **`FreeHeap=621,892 B`** (`MinHeap=534,164 B`), **`PSRAM=605,664 B`**, **`PSRAMLargest=573,440 B`**, **`DMAFree=27,835 B`**, **`dma_min=6,515 B`** (> `4 KiB`), **`dma_largest=15,872 B`**, **`drops=0`**.
- Stack free còn dư: `MotionStackFree=2,360`, `SfxStackFree=15,452`, `MusicStackFree=3,032`.

---

## 2. Part B — Điều tra lỗi iOS `"Máy chủ này chưa hỗ trợ Giọng của Nemo."` & Build/Signing

### 2.1. Root Cause xác nhận bằng code & HTTP probe thật
1. **Nguồn thông báo trong app:** [voice_studio_panel.dart](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/app/nemo_app/lib/features/customize/voice_studio_panel.dart#L207-L208) hiển thị `"Máy chủ này chưa hỗ trợ Giọng của Nemo."` khi `GET /api/v1/voice/presets` hoặc `GET /api/v1/devices/<id>/voice-config/studio` trả **`HTTP 404`**.
2. **API Base URL mặc định trên native iOS:** [app_config.dart](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/app/nemo_app/lib/core/config/app_config.dart#L10-L13) trỏ cứng mặc định về **production `https://deskbot-api.chotdiy.store`** (chỉ PWA trên `staging-nemo.chotdiy.store` mới dùng same-origin staging).
3. **Production vs Staging:**
   - **Production (`main` `a00e56b`):** Chưa merge M1/Voice Studio ⇒ **KHÔNG có** `cloud/deskbot-cloud/src/voice_studio.mjs` và **KHÔNG có** migration `0011_voice_studio.sql` → sau khi Bearer JWT hợp lệ sẽ trả `404` (unauth trả `401`).
   - **Staging (`release/nemo-unified-rc1`, D1 `0001..0012`):** `GET /api/v1/voice/presets` và `GET /api/v1/devices/stg-bot-01/voice-config/studio` trả **`HTTP 200`** thật!
4. **Build SHA / Signing trên Mac mini:**
   - **`NO_XCODE_APP_INSTALLED`** (`/Library/Developer/CommandLineTools` only — thiếu `Xcode.app` và `xcrun devicectl`).
   - **`0 valid identities found`** (`security find-identity -v -p codesigning`).
   - iPhone không cắm vào Mac mini tại thời điểm kiểm tra.
   - ⇒ Build native iOS RC1 bằng Personal Team trên Mac mini hiện **`BLOCKED / HOLD`** (không mua ADP).
5. **Thao tác cần Bro để build native iOS internal (không cần ADP):**
   1. Cài **Xcode** từ App Store (miễn phí), chạy `sudo xcode-select -s /Applications/Xcode.app/Contents/Developer`.
   2. Đăng nhập **Apple ID (Personal Team)** trong Xcode → *Settings → Accounts*, cắm iPhone qua USB.
   3. Bật **Developer Mode** trên iPhone (*Settings → Privacy & Security → Developer Mode*) và bấm **Trust** Mac mini + **Trust Developer** certificate sau khi cài.
   4. Build trỏ staging (không sửa default prod): `flutter build ios --debug --dart-define=NEMO_API_URL=https://staging-api.chotdiy.store --dart-define=NEMO_WS_URL=wss://staging-api.chotdiy.store` (hoặc đổi `PRODUCT_BUNDLE_IDENTIFIER` tạm nếu cần avoid collision Personal Team).

---

## 3. Part C — Staging Voice Studio UI/API (`Nemo Thân Thiện` / `Nemo Điềm Tĩnh`)

Bằng chứng: [staging_voice_studio_test.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_2/staging_voice_studio_test.json) (**`5 / 5 PASS`** trên staging `stg-bot-01`, **0** đụng production, **0** fake ACK):

| Kiểm thử Staging | Kết quả | Chi tiết |
| --- | --- | --- |
| Publish curated presets (Admin API) | **`PASS`** | **`zephyr-b`** (*Nemo Thân Thiện*, `Zephyr`, `vi-VN`, `zephyr-38-8-p2-f103-v1`, rev `1`) và **`sadachbia-06`** (*Nemo Điềm Tĩnh*, `Sadachbia`, `vi-VN`, `bypass`, rev `1`) |
| Owner catalog (`GET /api/v1/voice/presets`) | **`PASS`** | Trả đủ `2` preset `Nemo Thân Thiện` & `Nemo Điềm Tĩnh` |
| Fail-safe khi legacy `preset = "english_practice"` | **`PASS`** | Tự ép `desired.dsp_profile = "bypass"` (không áp DSP tiếng Việt lên giọng tiếng Anh!) |
| Chọn/Apply `zephyr-b` & `sadachbia-06` + Sync Web/App (`2` tokens) | **`PASS`** | `zephyr-b` → `zephyr-38-8-p2-f103-v1`; `sadachbia-06` → `bypass`; read-back từ token thứ 2 khớp tức thì |
| Preview endpoint fail-closed | **`PASS`** | Trả `404` trên staging (không có raw preview / Gemini synth) |
| Chống ghi đè stale `expected_config_version` | **`PASS`** | Trả **`409`** |
| ACK thiết bị trung thực (NO fake ACK) | **`PASS`** | **`applied = null`** (`Chờ áp dụng`) vì chưa có robot thật nối vào staging |
| Rollback `stg-bot-01` | **`PASS`** | Khôi phục `sound_preset_id = null`, `legacy preset = "english_practice"`, `final_version = 19` |

- **Screenshot `PWA_FALLBACK` (KHÔNG tính native iOS PASS):** [pwa_staging_app.png](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_2/pwa_staging_app.png) (`166 KB`, `390×844` headless Chrome render màn hình đăng nhập thật `https://staging-nemo.chotdiy.store/app/`; màn hình Voice Studio sau đăng nhập & screenshot iPhone thật giữ **`NOT_RUN`** chờ Bro).
- *Ghi chú nhỏ:* trong script test, URL admin kiểm tra trạng thái trả `404` do route đúng không phải `/api/admin/voice-gateway/devices/<id>/studio` (chỉ là probe phụ, không ảnh hưởng `5/5` gate).

### 3.1. Đề xuất 2 phương án backend pilot cô lập để test trực tiếp DB-001 (**`HOLD` chờ Bro duyệt**)
Vì DB-001 frozen U2.3 hardcode Cloud Control Plane `wss://deskbot-api.chotdiy.store/ws/device`:
1. **Phương án 1 (Khuyến nghị — an toàn nhất, không chạm production):** Giữ DB-001 trên U2.3 gốc cho wave-1; **chỉ sau khi duyệt nhánh firmware pilot riêng** (`feat/bench-staging-endpoint`), cho phép override URL sang `wss://staging-api.chotdiy.store/ws/device` + identity `stg-db001` riêng, rồi test App/PWA → staging → DB-001 → real ACK `applied` end-to-end.
2. **Phương án 2 (Không cần flash):** Tiếp tục test **Control Plane + Voice Studio trên staging** bằng thiết bị synthetic (`stg-bot-01`), và test **Audio/Voice Data Plane trên DB-001** bằng `voice_gateway_config` runtime trỏ LAN Mock Gateway (`:18081`) như M5-A.2 — tách bạch 2 nửa cho đến khi RC1 sẵn sàng rollout production.

---

## 4. M4 Dwell 48h, Teardown & Bảng Gate Matrix

- **M4 Dwell 48h (`task-6571`, giữ nguyên không reset):** **`190 / 576` cycles**, **`failures_total = 2`** (`[55, 184]` — cùng client-side TLS handshake timeout `>15s` vào Cloudflare edge, đã tự hồi phục ngay; `last_ts=2026-12-28T00:37:00Z`). `task-6513` (`localhost:18080`) ổn định.
- **Teardown & Kiểm tra cuối:**
  - [x] `voice_gateway_config` khôi phục đúng preflight (`nemo_pilot`, `wss://voice.chotdiy.store/voice`, `v2`, `6000 ms`, `30s`, `has_token=true`, serial xác nhận).
  - [x] `uptime_s=1901` (`reset_reason="power-on"`), `V2=OFF`, `scenarios=50`, `psram_largest=573,440 B`, `dma_min=6,515 B`.
  - [x] Mac vol khôi phục **`3%`**, xoá `m5a2_gw_token`, nhả `/tmp/deskbot_db001_bench.lock`, `NO_SERIAL_HOLDERS`, `PORTS_18081_18082_FREE`, `0` diff source/manifest.
  - [x] Redaction audit data files: **`M5_A_2_DATA_REDACTION_CLEAN`**.

| Gate | Trạng thái | Tóm tắt |
| --- | --- | --- |
| DB-001 USB Identity + Continuous Serial (`420` lines) | **`PASS`** | `0` panic/WDT/brownout, U2.3 ELF sẵn |
| Real Acoustic Wake `10x` / 6 thanh / Multi-turn | **`PARTIAL`** | Wake `6/10` (`p95=2582 ms`), 6 thanh `3/6`, multi-turn `3/5`; `100%` session `dsp_degraded=False`, `0` underrun |
| Real Acoustic Barge-in `3x` | **`FAIL`** | `0/3` (cần hạ `speaker_volume` DB-001 hoặc test người nói gần để AEC/wake nghe rõ) |
| Reconnect `2x` | **`PARTIAL`** | `1/2` (tổng M5-A.1 + M5-A.2 = `3/4`) |
| `:18082` Timeout Fallback | **`FAIL / UNTRIGGERED`** | `tcp_stall_accepted=0` do lượt wake đơn không trigger |
| iOS error `"chưa hỗ trợ Giọng của Nemo"` RCA | **`PASS`** | Prod `main` thiếu `voice_studio.mjs` / `0011` (`404`); staging `200` |
| Native iOS Personal Team build trên Mac mini | **`BLOCKED / HOLD`** | Thiếu `Xcode.app`, `0 valid identities`, chưa cắm iPhone |
| Staging Voice Studio (`Nemo Thân Thiện` / `Điềm Tĩnh`) | **`PASS`** | `5/5`, `409`, `en-US` bypass, honest `applied=null`, rollback sạch |
| PWA Staging screenshot (`390×844`) | **`PASS` (Fallback)** | Màn hình đăng nhập; không tính native iOS `PASS` |
| Bro speaker/6-tone ear check & iPhone screenshots | **`NOT_RUN`** | Chờ Bro quan sát & thao tác iPhone |
| Gemini Live E2E | **`HOLD`** | Chờ duyệt budget/quota |
| DB-001 pilot staging backend | **`HOLD`** | Chờ duyệt Phương án 1 hoặc 2 |
| **M5 72h Gate** | **`HOLD`** | Chờ đóng barge-in, timeout fallback có serial, observer, `48h` dwell (`190→576`) |
