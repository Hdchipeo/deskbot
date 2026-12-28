# Nemo P0 Hotfix Recovery Validation Report

- **Branch:** `hotfix/p0-gemini-midspeech-stall`
- **Firmware / Code Commit SHA:** `8162343d1071460e1dab0e7a295f6709a0d98372`
- **Report Timestamp:** `2026-12-28T04:10Z` (`11:10 ICT`)
- **Action Taken:** **NO reflash, NO rebuild, NO blind power cycling, NO fleet OTA, NO merge to `main`.**
- **Decision:** **`HOLD` (repeat physical USB/VBUS drop at `04:03:17Z` / `11:03:17 ICT` halted the uninterrupted 10-minute smoke at `321s / 5m21s`; resumed suites and fresh 72h M5 clock are `HOLD` pending USB power stabilization).**

---

## 1. Technical Findings (English)

### 1.1 DB-001 Identity, Single-Owner Logger & Service State
| Check | Verified Value | Status |
| --- | --- | --- |
| Serial Port & Exclusive Owner | `/dev/cu.usbmodem21201` (USB location `02120000`), sole owner `Python PID 56219` (`task-7614`, verified via `lsof`). Zero second serial openers. | **`PASS`** |
| Running Firmware (`ota_1`) | `ELF file SHA256: fa63c219c...` (`8162343`, bin SHA `c9b280cc73964d5d949fa9985f609c2691413fc36d9ee0d32424672308f59db0`, `ESP-IDF v6.0.2`). | **`PASS`** |
| Post-Reconnect Health (`04:09:3xZ`) | `uptime_s=39`, `reset_reason="USB peripheral"`, `ext_pwr=True`, `batt=0`, `chg=False`, `ps_en=False`, `ble_ios_connected=True`, `scenarios=50`, `pack=nemo_cyber_future`, `V2=OFF`, `crc_selftest_ok=True`, `psram_largest=557,056 B`, `dma_min=16,067 B`, `dma_largest=15,872 B`. | **`PASS`** |
| Prod Voice Gateway | `com.deskbot.nemo-voice-gateway` (`PID=61392`), local `http://127.0.0.1:8080/healthz` = `200 ok`, public `https://voice.chotdiy.store/healthz` = `200 ok`, DB-001 `mode=nemo_pilot`, `url=wss://voice.chotdiy.store/voice`, `v2`, `fallback_to_xiaozhi=true`, `hello_timeout_ms=6000`, `cooldown_sec=30`, `has_token=true`, `active_transport=idle`. | **`PASS`** |
| Isolation Invariants | `DB004_IDENTICAL=True` (D1 row unchanged, `mode=xiaozhi`), RC1 `STAGING_GW=200`, M4 48h dwell `task-6571` cycle `232/576` (`ok=true`, `failures_total=2`). | **`PASS`** |

### 1.2 Rollback Artifact Discrepancy Resolved
- **Discrepancy:** `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_full_backup.bin` measured `4,674,720 B` (`0x4754a0`) with SHA-256 `67c4217707346eb416b25c89f1ef74dbccf7bae2cc72d26302c2c0c8cffe6cd9`, vs frozen U2.3 length `4,673,968 B` (`0x4751b0`) and SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`.
- **Root Cause:** The pre-flash `esptool read-flash` call used `0x4754a0` (size of an intermediate build) instead of `0x4751b0`. The trailing **`752 B`** consist solely of erased NOR flash (`0xFF`).
- **Resolution:** Saved trimmed copy `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_verified_4673968.bin` (`chmod 600`):
  - `size = 4,673,968 B`
  - `sha256 = 80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`
  - `cmp -s` against `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin`: **`BYTE_IDENTICAL`** (`ota_0` also remains intact at `ver=2.6.0`).

### 1.3 Forensic Separation: `09:40 ICT` Wi-Fi Stall vs `10:46:53` & `11:03:17 ICT` USB/VBUS Drops
| Event | Timestamp (ICT / UTC) | Behavior | Diagnosis |
| --- | --- | --- | --- |
| **Event A (P0 Mid-Speech Stall)** | `09:39–09:46 ICT` (`02:39–02:46Z`) | USB & power remained continuous; Wi-Fi stayed associated (`RSSI -34/-39`, zero deauth) while TLS/DNS timed out; Mac mini M4 dwell `213–218` was `100% ok=true`. | **ESP32-S3 Wi-Fi STA silent L3 stall + firmware/Gateway/App recovery defect.** Fixed in `8162343` and verified on hardware (`5/5` Gateway stall `2.18–2.80 s`, `3/3` firmware monotonic watchdog `12.29–12.72 s`). |
| **Event B (USB Drop #1)** | `10:46:53 ICT` (`03:46:53Z`) | Healthy at `03:46:52.389Z` (`DMAFree=35,003 B`, `PSRAMLargest=557,056 B`, `music_drops=0`, `0` panic/WDT/brownout), then `1.4s` later `[Errno 6] Device not configured` + Cloud offline simultaneously. Absent `10m58s`, re-enumerated `03:57:51Z` (`rst:0x15`, `Saved PC: 0x40388a1e`). | **Physical USB/VBUS interruption on USB-only (`batt=0`) power path**, NOT a firmware crash. |
| **Event C (USB Drop #2 — Repeat)** | `11:03:17 ICT` (`04:03:17Z`) | During smoke attempt #2 (`uptime=321s / 5m21s`), healthy at `04:02:55Z` (`FreeHeap=629,760`, `DMAFree=34,599`, `PSRAMLargest=540,672`, `drops=0`, `0` panic/WDT/brownout), then `[Errno 6] Device not configured` right after `voice/v32_01.ogg` (`04:03:12.37Z`). Absent **`5m40s`**, re-enumerated `04:08:57Z` (`rst:0x15`, `Saved PC: 0x40388a1e = esp_cpu_wait_for_intr`, **`T=32.9°C` vs `~53°C` steady-state**!). | **Confirmed power/VBUS cut or cable/port drop** — cooling of the IMU die by ~`20°C` during the `5m40s` absence proves real power loss (not a soft reboot). Same `rst:0x15` pattern also occurred **`6×` on U2.3** before hotfix `8162343`. Sibling USB JTAG device (`/dev/cu.usbmodem21101`, location `02110000`) remained present. |

### 1.4 Acceptance Gate Matrix (Combined Run 1 + Resume Audit)
| Gate | Measured Result | Status |
| --- | --- | --- |
| Offline Regression (ASan/UBSan C++, Gateway+DSP, Flutter, Cloud, IDF build) | C++ `PASS`, Gateway+DSP `48/48`, Flutter `46/46`, Cloud `165/165`, IDF `v6.0.2` `PASS` | **`PASS`** |
| Rollback Artifact Audit (`4,673,968 B` U2.3) | `80f2e3ff…`, `BYTE_IDENTICAL` to canonical U2.3 | **`PASS`** |
| Uninterrupted 10-Min Clean Smoke (post-reconnect) | Attempt #2 reached **`321.2 s` (`5m21s`)** clean (`0` panic/WDT/guard breach), then hit USB/VBUS drop #2 at `04:03:17Z`. | **`PARTIAL` / `HOLD`** |
| Fault Recovery — Gateway Stall (`1–5`) | `5/5` recovered in `2.18–2.80 s` (Run 1, TLS mock, `0` reboots) | **`PASS`** |
| Fault Recovery — Firmware Monotonic Watchdog (`6, 9, 10`) | `3/3` recovered in `12.29–12.72 s` (Run 1, `Recovering from stalled speaking`, `0` deadlocks/reboots) | **`PASS`** |
| Fault Recovery — `7–8` (`provider_disconnect`) | Missed wake in Run 1 (XiaoZhi fallback active); **not rerun** after USB drop #2 per HOLD rule | **`NOT_RUN` (HOLD)** |
| Reconnect Suite (`10/10`) | `0/10` in Run 1 Suite 2 window (overlapped XiaoZhi fallback; `21/21` TLS sessions closed cleanly across other suites); **not rerun** after USB drop #2 | **`NOT_RUN` (HOLD)** |
| Barge-In (`server_injected_interrupted`) | `7/10` in Run 1 (`7/7` woken flushed cleanly via `ResetDecoder`); `#1–3` **not rerun** after USB drop #2 | **`PARTIAL` (HOLD)** |
| Acoustic Natural Speech Barge-In | Requires Bro speaking naturally while speaker plays | **`NOT_RUN`** |
| 6 Vietnamese Tones (`ma/má/mà/mả/mã/mạ`) | `6/6` in Run 1 (`open=4635–5452 ms`, `speaking -> listening`) | **`PASS`** |
| Real XiaoZhi Fallback (`:8080` down → `502`) | `PASS` in Run 1 (`fallback_count=2`, `in_cooldown=True`, `active_transport=xiaozhi`) | **`PASS`** |
| Bro Hotfix IPA (`99ccb2df…`), Speaker Quality & Actual Preset **`applied` ACK** | Requires Bro sideloading IPA and testing physically (preview ≠ `applied` ACK) | **`NOT_RUN`** |
| Live Gemini Soak (post-budget) | Awaiting explicit budget approval (only 3 unintended turns occurred in Run 1 `task-7638`, documented) | **`NOT_RUN`** |
| Fresh 72h M5 Observation Clock | **NOT started** as PASS (held due to repeat USB/VBUS drop #2) | **`HOLD`** |

- **Prepared & Ready Resume Harness (NOT executed due to HOLD):** `scenarios/dist/p0_hotfix_pilot/run_p0_hotfix_resume_suites.py` — includes strict pre-trial `GET /healthz == ok-bench-mock` check on both `127.0.0.1:8080` and `https://voice.chotdiy.store` before every audio injection (zero accidental Gemini calls), explicit cooldown/idle clearing (`active_transport=="idle"`, `in_cooldown==False`, `voice_state=="idle"`), `logging.basicConfig(level=logging.INFO)` for `dsp_degraded` metrics, and unconditional prod Gateway restore asserting `/healthz == ok`.
- **Preserved Evidence:**
  - `scenarios/dist/p0_hotfix_pilot/evidence_drop2_040317z_serial.log`
  - `scenarios/dist/p0_hotfix_pilot/m5_72h_pin.json`
  - `scenarios/dist/p0_hotfix_pilot/p0_hotfix_hw_bench_results.json`
  - `scenarios/dist/p0_hotfix_pilot/pre_flash_u2_3_serial_72h.log`
  - `scenarios/dist/p0_hotfix_pilot/ios_prod_beta/NemoApp-iOS-unsigned-ipa/NemoApp-unsigned.ipa` (SHA-256 `99ccb2df7c12034ee3e656a83ba8a10476e9987ee080c7ad274bb8c940c7aa1e`)
  - `~/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_verified_4673968.bin` (`4,673,968 B`, `80f2e3ff…`)

---

## 2. Tóm tắt & Bước tiếp theo cho Bro (Tiếng Việt)

- **Quyết định hiện tại:** **`HOLD`** — không reflash, không rebuild, không power cycle mù, không bật 72h M5 PASS clock.
- **Điều đã xong & sạch:**
  - Rollback U2.3 đã đối chiếu **khớp tuyệt đối từng byte** (`4,673,968 B`, SHA-256 `80f2e3ff…`; bản backup cũ dư đúng `752 B` byte `0xFF` flash trống).
  - Xác nhận nguyên nhân rơi lúc `10:46:53 ICT` và rơi lặp lại lúc `11:03:17 ICT` là **mất nguồn/cáp USB VBUS vật lý** (bo USB-only `batt=0`, nhiệt độ chip IMU giảm từ `~53°C` xuống `32.9°C` trong `5m40s` mất tín hiệu, `0` panic/WDT/brownout, `Saved PC: 0x40388a1e`, và lỗi `rst:0x15` này từng xảy ra `6×` ngay trên bản U2.3 trước đó) — **khác hẳn** lỗi Wi-Fi L3 stall lúc `09:40 ICT`.
  - Gateway sản xuất (`PID=61392`, `/healthz` = `200 ok`), logger duy nhất (`PID=56219`), `DB-004` (`DB004_IDENTICAL=True`), `V2=OFF`, `Library50=50`, RC1 staging (`STAGING_GW=200`) và M4 48h dwell (`232/576`) đều nguyên vẹn.
- **Việc Bro cần làm để gỡ `HOLD` → `GO`:**
  1. **Ổn định nguồn/cáp USB DB-001:** thay cáp USB-C chất lượng tốt, cắm trực tiếp vào cổng USB độc lập đủ dòng (tránh chia nguồn qua hub hoặc chung cụm cổng với `usbmodem21101` tại `02110000`), hoặc gắn pin dự phòng nếu test audio/servo liên tục.
  2. Khi DB-001 giữ online liên tục **>10 phút không rớt USB**: chạy lại script đã chuẩn bị sẵn `scenarios/dist/p0_hotfix_pilot/run_p0_hotfix_resume_suites.py` (đã có guard cứng `ok-bench-mock` chống gọi nhầm Gemini) để chốt nốt `fault 7–8`, `reconnect 10/10`, `barge-in 1–3`, rồi mới khởi động mốc M5 72h mới.
  3. **Kiểm tra thủ công trên thiết bị thật:** cài hotfix IPA (`99ccb2df…`), kiểm tra chất lượng loa, **tự nói ngắt lời (acoustic barge-in)** và xác nhận **ACK thật `applied`** của Voice Studio preset (không chỉ nghe preview). Chỉ chạy live Gemini soak sau khi Bro duyệt ngân sách rõ ràng.
