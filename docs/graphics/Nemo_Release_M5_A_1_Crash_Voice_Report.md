# Nemo Release M5-A.1 — Crash Investigation & Resume Real Voice (`PARTIAL` · M5 72h `HOLD`)

> **Phạm vi:** Chỉ nhắm **DB-001 (`deskbot-01`)** trên `release/nemo-unified-rc1` (HEAD `720bc0a6fd4ccc0324c7ee0268f93ae33dca0486`). **KHÔNG chạm DB-004** hoặc iPhone đang cắm Hub `2-1` Port 2.  
> **An toàn:** **0** reboot/flash/erase, **0** sửa RC1 source / `docs/release/M4_RC1_Manifest.json`, **0** Gemini Live call, **0** reset `task-6571` / `task-6513`, **`V2=OFF`**, **`Library50` nguyên vẹn**.

---

## 1. Hiểu bài toán & Kết quả điều tra crash `~04:33 +07:00` (`ROOT_CAUSE_UNKNOWN`)

| Hạng mục điều tra | Bằng chứng thực tế đã kiểm chứng | Kết luận |
| --- | --- | --- |
| `reset_reason` sáng 28/12 lúc `07:01 +07:00` | `"reset_reason": "panic or exception"` (`ESP_RST_PANIC`, `board.cc:66`), `"uptime_s": 8913` (~`04:33 +07:00` / `21:33Z`) | **Xác nhận có panic/exception qua đêm** |
| Partition `coredump` | [deskbot-16m.csv](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/firmware/xiaozhi-esp32/partitions/v2/deskbot-16m.csv) chỉ có: `nvs`, `otadata`, `phy_init`, `ota_0`, `ota_1`, `assets` (**KHÔNG có `coredump`**) | Không lưu được coredump vào flash |
| `sdkconfig` panic/coredump | `CONFIG_ESP_SYSTEM_PANIC_PRINT_REBOOT=y`, **`0` dòng `COREDUMP`**, `CONFIG_ESP_TASK_WDT_TIMEOUT_S=10`, `CONFIG_ESP_INT_WDT_TIMEOUT_MS=300` | Panic chỉ in UART/USB rồi reboot ngay |
| SD / NVS crash dump | `sd_list` root & `rg` board code xác nhận không có cơ chế ghi crash dump ra SD/NVS/RTC | Không có bản dump sau reboot |
| ELF đối chiếu U2.3 | `firmware/xiaozhi-esp32/build/xiaozhi.elf` (`60,089,112 B`), khớp `xiaozhi.bin` SHA **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`** | ELF sẵn sàng để decode khi bắt được backtrace |
| Serial logger liên tục trong M5-A.1 | `ioreg` & `/dev/cu.usbmodem*`: **`NO_ESPRESSIF_USB_ATTACHED`** (Hub `2-1` Port 2 đang cắm iPhone — không chạm hub) | **`NOT_RUN / BLOCKED`** (chỉ correlate qua Cloud RPC + Gateway JSONL) |
| **Nguyên nhân gốc crash 04:33** | Thiếu backtrace & coredump | **`ROOT_CAUSE_UNKNOWN`** |

> **Khuyến nghị kỹ thuật (chờ gate sau freeze U2.3):** Để không mất bằng chứng nếu panic tái diễn ở M5 72h, cân nhắc (a) cắm USB DB-001 gắn serial logger nền 24/7 trong suốt M5 72h, hoặc (b) ở nhánh firmware tiếp theo bật `RTC_NOINIT` ring/exception summary hoặc `coredump` partition.

---

## 2. Real Voice & Fallback trên DB-001 (Wi-Fi/LAN Mode, Acoustic thật từ `Loa Mac mini`)

**KHÔNG dùng `pilot_client.py` simulator.** Toàn bộ số liệu dưới đây là **session thật từ mic ES7210 DB-001 → Opus → LAN Mock Gateway (`:18081`) kèm native `nemo-voice-dsp` (`zephyr-38-8-p2-f103-v1`) → downlink DB-001**.  
Bằng chứng: [m5_a1_voice_results.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_1/m5_a1_voice_results.json) · [gateway_events.jsonl](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_1/gateway_events.jsonl) · [gateway_stderr.log](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_1/gateway_stderr.log).

### 2.1. Tổng hợp Gateway & Native DSP trên 10 session phần cứng thật
- **`10 / 10` session thật** từ DB-001 (mỗi session nhận **`994,560 – 1,050,240 B`**, tức **`518 – 547` Opus frames** từ mic ES7210 thật; phát lại `28,800 B / 10 frames` cho `600 ms` tone và `115,200 B / 40 frames` cho `2400 ms` tone).
- **`dsp_profile='zephyr-38-8-p2-f103-v1'`**, **`dsp_degraded=False`**, **`dsp_limited_samples=0`**, **`downlink_underruns=0`**, **`preroll_dropped=0`**, **`setup_ms = 0.5 – 2.2 ms`**.
- **Lưu ý vận hành thực tế:** 9/10 session đóng sạch bằng `idle_timeout` (`30.0–30.2s`), **1/10 session (`07:18:05`)** đóng bất thường `ws_err_1006` sau `31.03s` (vẫn `0` underrun, không ảnh hưởng DB-001 `uptime_s` monotonic).

### 2.2. Kết quả từng bài test (tách rõ nguyên nhân lượt miss)

| Bài test | Kết quả | Timing / Metrics thực tế | Ghi chú trung thực |
| --- | --- | --- | --- |
| Acoustic calibration (`Loa Mac mini`) | **`PASS`** | **`PROBE 1/6`** (`vol=65`, `Samantha "Nemo"`) trigger ngay (`gw=True`, `vs=listening`, `dbfs=-18.7`) | Mac mini đặt đủ gần DB-001 |
| Wake word (`10x`) | **`PARTIAL`** (`5/10`) | `WAKE 2/4/6/8/10` hit: `1949.5, 2457.0, 2553.7, 1949.5, 2199.9 ms` (**`p50=2199.9 ms`**, **`p95=2553.7 ms`**) | Pattern xen kẽ `F,T,F,T,F,T,F,T,F,T` vì mỗi session giữ mở **`33.2s` (`idle_timeout=30s`)** còn `wait_idle(10s)` chỉ đợi 10s; `CONFIG_WAKE_WORD_DETECTION_IN_LISTENING` đang tắt |
| 6 thanh tiếng Việt (`say -v Linh`) | **`PARTIAL`** (`2/6` input OK) | `hoi`: **`105.4 ms`** (`rms=202.77`, `dbfs=-44.2`, `peak=3,115`, `10/11` nonzero frames); `nang`: **`523.1 ms`** (`rms=1,878.75`, `dbfs=-24.8`, `peak=13,970`, `12/12` nonzero frames) | 4 thanh khác miss do session trước chưa hết `30s idle_timeout`; **chỉ chứng minh mic input → Gateway → DSP**, đánh giá loa/6 thanh qua tai người/mic ngoài giữ **`NOT_RUN`** |
| Multi-turn liên tiếp (`5x`) | **`PARTIAL`** (`1/5`) | `TURN 3/5`: **`625.7 ms`** | 4 lượt miss cùng nguyên nhân `idle_timeout=30s` |
| Reconnect (`2x` restart `:18081`) | **`PASS`** (`2/2`) | `RECONNECT 1/2: True`, `RECONNECT 2/2: True` | DB-001 kết nối lại sạch sau restart Gateway |
| Acoustic Barge-in (`3x`) | **`FAIL / BLOCKED_HARNESS`** (`0/3`) | `reached_turn=False` cả 3 lần | Cùng nguyên nhân session trước chưa hết `30s idle_timeout` (chưa vào `turn_emit` nên chưa thể phát câu ngắt) |
| XiaoZhi Timeout Fallback (`:18082` TCP stall) | **`PARTIAL`** | `tcp_stall_accepted=1`, `fallback_count=0`, `in_cooldown=False` tại `+6.5s` | DB-001 đã kết nối vào TCP stall `:18082`; chưa thấy `fallback_count>=1` ở `+6.5s` (không có serial để xác nhận thời điểm timeout/cooldown) |
| `voice_gateway_config reset` | **`PASS`** | `CONFIG_CONTROL_ONLY`: `mode="xiaozhi"` | Sau đó đã khôi phục lại preflight gốc |
| Gemini Live E2E | **`HOLD`** | Không gọi API | Chờ Bro duyệt budget/quota |
| Loa DB-001 & chất lượng 6 thanh (observer/mic ngoài) | **`NOT_RUN`** | Mac mini M4 không có micro vật lý / không có observer | Không suy diễn `PASS` từ log Gateway |

---

## 3. Stress 10 chu kỳ `stop_scenario` + `jukebox stop` (`0 ms` settle)

Bằng chứng: [jukebox_rpc_audit.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_1/jukebox_rpc_audit.json) (`completed = 10/10`, **`timeouts = 0`**, **`violations = []`**, **`retried = False`** cả 10 chu kỳ).

| RPC (`n=10`, `0 ms` settle) | `p50_ms` | `p95_ms` | `max_ms` |
| --- | ---: | ---: | ---: |
| `jukebox_play` (`vol=15`) | `436.9` | `589.4` | `589.4` |
| `play_scenario` (`mus_lofi_study__v1`) | `485.1` | `632.6` | `632.6` |
| `stop_scenario` | `556.3` | `762.0` | `762.0` |
| `jukebox_stop` (ngay sau `stop_scenario`) | `492.5` | `682.2` | `682.2` |
| `jukebox_status` (`playing=false`) | `472.8` | `691.8` | `691.8` |
| `graphics_v2_status` | `700.5` | `1,117.9` | `1,117.9` |
| `get_status` | `522.5` | `562.0` | `562.0` |

- **Memory / Guard drift suốt 10 chu kỳ:** `uptime_s: 871 → 942 s` (monotonic, `reset_reason="power-on"`), `v2_enabled=False`, `scenarios=50`, `psram_largest = 573,440 B` (phẳng tuyệt đối, `0` leak), `dma_largest = 15,872 B`, **`dma_min = 6,515 B`** (giảm từ `9,907 B` trước stress xuống `6,515 B` khi chạy Jukebox + scenario đồng thời — vẫn `> 4,096 B` nhưng khá sát giới hạn khi kết hợp Voice dài hạn!).
- **Nhận định root cause (giữ nguyên đánh giá M5-A):** Static audit xác nhận `StopSdMusic()` gọi `StopBgm()` **2 lần liên tiếp** + `DeinitChannel()` đồng bộ dưới `api_mutex_`, kèm Cloudflare edge WS tail latency; không tái hiện timeout `12s` trong 10 chu kỳ `0 ms` settle này, nhưng **tăng RPC timeout không phải root-cause fix** — cần ghi backlog sửa `StopSdMusic()` dư thừa ở nhánh firmware tiếp theo.

---

## 4. M4 Staging Dwell 48h (`cycle 55` & phát hiện mới `cycle 184`)

Giữ nguyên daemon `task-6571` (`PID 53931`) và `task-6513` (`localhost:18080`), **không reset hay che lỗi**:
- Tiến độ: **`187 / 576` cycles (`15.74h`)**, **`failures_total = 2`** (`cycle 55` & `cycle 184`), `rss_kib = 30,224` (phẳng, không leak).
- `staging_api_health`: **`187/187 OK`** (`p50=870.3 ms`, `p95=4,395.4 ms`, `max=16,287.2 ms`)
- `staging_nemo_pwa`: `185/187 OK` (`p50=1,110.2 ms`, `p95=4,089.9 ms`, `max=17,545.0 ms`)
- `staging_deskbot_auth_gate`: `186/187 OK` (`p50=1,061.5 ms`, `p95=5,288.7 ms`, `max=16,383.5 ms`)
- `staging_gw_mock_healthz`: **`187/187 OK`** (`p50=2.0 ms`, `p95=5.2 ms`, `max=7.1 ms`)
- **Phân tích lỗi:**
  - **`cycle 55` (`2026-12-27T13:12:21Z`):** `staging_nemo_pwa` (`16.35 s`) và `staging_deskbot_auth_gate` (`16.38 s`) lỗi client-side `_ssl.c:1063: The handshake operation timed out` (timeout `15s`); `staging_api_health` (`1.26 s`) vẫn `200`.
  - **`cycle 184` (`2026-12-28T00:06:21Z`):** `staging_nemo_pwa` (`15.09 s`) cùng lỗi TLS handshake timeout; `staging_deskbot_auth_gate` (`7.60 s`) và `staging_api_health` (`1.54 s`) vẫn `200`/`401`.
  - **Hồi phục:** `cycle 185–187` trở về bình thường ngay lập tức (`266–5,208 ms OK`). Đây là spike TLS handshake thoáng qua giữa Mac mini và Cloudflare edge, không phải Worker crash; cần tiếp tục theo dõi đến hết `576` cycles.

---

## 5. Rollback, Teardown & Trạng thái DB-001 cuối phiên

Bằng chứng: [final_verify_rpc.json](file:///Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/nemo_m5_a_1/final_verify_rpc.json).
- [x] **`voice_gateway_config` khôi phục đúng 100% preflight:** `mode="nemo_pilot"`, `url="wss://voice.chotdiy.store/voice"`, `v2`, `hello_timeout_ms=6000`, `cooldown_sec=30`, `fallback_to_xiaozhi=true`, `has_token=true`.
- [x] `uptime_s=960` (monotonic từ `387`, **0** reboot trong suốt M5-A.1), `reset_reason="power-on"`, `ext_pwr=true`, `sd_mounted=true`, `scenarios=50`, `scenario="none"`, `v2_enabled=false`, `crc_selftest_ok=true`, `jukebox_playing=false`, `bench_mode_active=false`, `psram_largest=573,440 B`, `dma_min=6,515 B`, `dma_largest=15,872 B`.
- [x] Mac output volume khôi phục đúng **`3%`**.
- [x] Xoá `m5a1_gw_token`, nhả `/tmp/deskbot_db001_bench.lock` (`BENCH_LOCK_RELEASED`), `PORTS_18081_18082_FREE`.
- [x] `task-6513` (`localhost:18080`) & `task-6571` (`dwell 187/576`) giữ nguyên chạy nền.
- [x] `git diff docs/release/M4_RC1_Manifest.json firmware/ cloud/ services/ app/` = **`0` dòng**.
- [x] Redaction audit sạch trên toàn bộ JSON/log data trong `scenarios/dist/nemo_m5_a_1/` (0 LAN IP, SSID, BSSID, token, API key, JWT).

---

## 6. Bảng Gate Matrix & Quyết định `GO / HOLD` cho M5 72h

| Gate | Trạng thái | Ghi chú |
| --- | --- | --- |
| Panic ~04:33 investigation | **`ROOT_CAUSE_UNKNOWN`** | Thiếu partition `coredump` & serial logger; ELF U2.3 sẵn sàng |
| Live USB serial logger | **`NOT_RUN`** | `NO_ESPRESSIF_USB_ATTACHED` (iPhone đang cắm Hub `2-1` Port 2) |
| Real acoustic wake + mic→GW→DSP | **`PARTIAL`** | `PROBE 1/6` hit, wake `5/10`, `6` thanh `2/6`, multi-turn `1/5`, `10/10` session thật (`dsp_degraded=False`, `0` underrun) |
| Reconnect (`2x` restart Gateway) | **`PASS`** | `2/2` |
| Real acoustic barge-in (`< 250 ms`) | **`FAIL / BLOCKED_HARNESS`** | `0/3` do harness chỉ `wait_idle(10s)` < `idle_timeout=30s` |
| XiaoZhi timeout fallback (`:18082`) | **`PARTIAL`** | TCP stall accepted (`1`), `fallback_count=0` ở `+6.5s` |
| `stop_scenario` + `jukebox stop` 10 cycles (`0 ms`) | **`PASS`** | `10/10`, `0` timeout, `stop p95=762 ms`, `jbox_stop p95=682 ms`, `dma_min=6,515 B` |
| Loa DB-001 / tai người nghe 6 thanh | **`NOT_RUN`** | Không có micro ngoài / observer |
| Gemini Live E2E | **`HOLD`** | Chờ Bro duyệt budget/quota |
| M4 Dwell 48h | **`IN_PROGRESS`** | `187/576`, `2` TLS handshake timeout thoáng qua (`cycle 55, 184`) |
| **Quyết định M5 72h** | **`HOLD`** | **Chưa `GO` cho M5 72h** |

### Điều kiện bắt buộc trước khi `GO` M5 72h
1. Cắm lại USB DB-001 vào Mac mini (gỡ/dời iPhone khỏi cổng debug) và gắn **serial logger liên tục** để bắt backtrace nếu panic `ESP_RST_PANIC` tái diễn.
2. Chạy lại bài acoustic ngắn **sau khi sửa `wait_idle` lên `35s`** (hoặc `NEMO_IDLE_SECONDS=6` ở mock harness) để đóng nốt **wake `≥7/10`**, **6 thanh `6/6`**, **barge-in `< 250 ms`**, và **`:18082` timeout fallback** kèm serial log.
3. Có **người quan sát vật lý / micro ngoài** nghiệm thu loa DB-001 & 6 thanh tiếng Việt.
4. Theo dõi sát `dma_min` (`6,515 B` trong Jukebox stress, chỉ còn `~2.4 KiB` trên ngưỡng `4 KiB`).
5. M4 dwell 48h hoàn tất sạch đến `576/576` (`2026-12-29 15:37 +07:00`) và Bro chốt budget Gemini Live nếu cần test live.
