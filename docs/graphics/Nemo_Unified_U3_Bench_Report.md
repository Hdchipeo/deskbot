# Nemo Unified Integration — U3 DB-001 Preflight & Acceptance Report

- **Branch:** `integration/nemo-voice-graphics-v2` (base `f5b9797850cf6a08d5bd9e8b0c9cd4214b197693`)
- **Candidate:** **`nemo-u2-1-rc1`** — `xiaozhi_u2_1_1593d9cc.bin` (`4,674,400 B` / `0x475360`, ESP-IDF `v6.0.2`, `2.6.0-nemo.18`)
- **Candidate SHA-256:** **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`**
- **Approved-6 Pack (`u2-approved6-v1`):** `21` files, `10,254,507 B`, `SHA256SUMS` digest **`3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`**, `0` `review_required`
- **Backup Rev.12.1 (soak-verified fallback):** `~/.nemo_bench_backups/db001_rev12_1_145a023/ota1_rev12_1_cb0640ca.bin` — SHA-256 **`cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`**
- **Redacted Preflight Evidence JSON:** `scenarios/dist/nemo_u3_bench/u3_preflight_readonly.json` (gitignored, artifact copy attached)
- **Safety Posture Enforced:** **NO flash, NO `esptool`/`otatool` reset, NO V2 enable on DB-001, NO merge `main`, NO production deploy, NO OTA fleet.**
- **Decision:** **U3 Read-Only Preflight & Independent Verification = `PASS`** · **U3 Flash, LAN `pull_approved6`, 6-Scene Preemption, 12 FPS Gate & 10m/30m Soak = `HOLD (NOT_RUN)`** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

---

## 1. Live DB-001 Read-Only Preflight (`2026-12-27T05:33:32+07:00`)

| Hạng mục | Giá trị thực đo (read-only) | Trạng thái |
| --- | --- | --- |
| USB Serial Port | `/dev/cu.usbmodem21201` (`0x303a:0x1001`, `loc 0x02120000`, `USB JTAG_serial debug unit`) | **PASS** |
| Serial Lock & Conflicting Procs | `NO_SERIAL_LOCKS`, không có `esptool`/`idf.py`/`miniterm`/`screen`/`nemo-voice` giữ cổng | **PASS** |
| Mac mini LAN IP / Disk / Tools | `192.168.1.7` · `12 GiB` trống (`49%`) · `otatool.py` có sẵn | **PASS** |
| Camera trên Mac mini | `system_profiler SPCameraDataType` **trống** (không có webcam quan sát vật lý) | **BLOCKER (visual QA)** |
| DB-001 Cloud RPC Online | **`online: true`** (`reset_reason: "power-on"`, **`uptime_s: 56,411`**, `voice_state: "idle"`) | **PASS** |
| Power / PMIC Telemetry | `ext_pwr: true`, `batt: 0`, `chg: false`, `discharging: false`, `bench_mode_active: false`, `ps_en: false` (`sleep=900 s`, `shutdown=1800 s`) | **CONSISTENT USB-ONLY (chờ xác nhận vật lý)** |
| PSRAM / Internal / DMA | `psram_free: 575,688 B` (`largest: 540,672 B`), `internal_free: 10,319 B`, `dma_free: 10,275 B`, **`dma_min: 5,135 B`**, **`dma_largest: 6,400 B`**, `music_drops: 15` | **PASS (`> 4 KiB`, `> 160 KiB`)** |
| SD / `Library50` / Rig Registry | `sd_mounted: true`, **`sd_free_mb: 7,446 MB`**, **`scenarios: 50`**, `pack: "nemo_cyber_future"`, `theme: "emo_classic"`, `rig_registry_version: 5` | **PASS** |
| Graphics V2 Runtime State | **`enabled: false`**, `state: "idle"`, `pack_slot: "raw"`, `crc_selftest_ok: true`, `pull_status.files_total: 11` (chưa flash U2.1 nên chưa có `pull_approved6`) | **PASS (Rev.12.2 intact)** |
| Jukebox / Alarm | `jukebox.track_count: 24` (`playing: false`, `vol: 15%`) · `alarm.ringing: false` (`rtc_present: true`, `time_valid: true`) | **PASS** |

---

## 2. Artifact Integrity & Firmware Allowlist Parity (Verified Read-Only)

- **Candidate Binary:** `xiaozhi_u2_1_1593d9cc.bin` = `4,674,400 B` · SHA-256 **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`** (`shasum -a 256 -c SHA256SUMS`: OK).
- **`V2` Default OFF:** `CONFIG_DESKBOT_GRAPHICS_V2_DEFAULT_ON` = **`NOT_SET`** trong `firmware/xiaozhi-esp32/sdkconfig` (mặc định compile `false`).
- **`kV2Approved6TrustedFiles[21]` vs `u2-approved6-v1/SHA256SUMS`:** **`21/21 EXACT_MATCH` (`0` mismatches, `0` extra)**; cả `21` file thực trên đĩa đều khớp SHA-256 từng byte.
- **Backup Rev.12.1:** `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d` (OK).
- **Carried `ota_1` Rev.12.2:** `a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147` (`V2 = OFF`, giữ nguyên chưa ghi đè).

---

## 3. Explicit HOLD Reasons (No Unauthorized Flash or Mocked Hardware PASS)

1. **Chưa có xác nhận quyền flash và cô lập nguồn vật lý:** AXP2101 telemetry (`ext_pwr=true, batt=0, chg=false, discharging=false`) phù hợp với USB-only, nhưng phần mềm **không thể xác minh** việc đã ngắt nguồn servo `5V`/boost hay khoảng hở cơ khí của 2× MG90S. Đồng thời, lệnh U3 yêu cầu *"chỉ flash sau khi có xác nhận nguồn an toàn và quyền flash"*.
2. **Không có quan sát vật lý (camera / loa / servo):** Mac mini không gắn webcam (`SPCameraDataType` trống) và chưa có người nghiệm thu tại bàn bench. Toàn bộ nghiệm thu loa, mắt AMOLED và chuyển động MG90S giữ **`NOT_RUN (HOLD)`**.

---

## 4. Verification Matrix (Honest `PASS / FAIL / PARTIAL / NOT_RUN`)

| Hạng mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| Live DB-001 Read-Only Preflight (USB, lock, power telemetry, PSRAM/DMA, SD, V2 OFF) | **PASS** | `/dev/cu.usbmodem21201`, `uptime=56,411 s`, `dma_min=5,135 B`, `sd_free=7,446 MB`, `V2=OFF` |
| Candidate SHA-256 & `V2=OFF` `sdkconfig` Check | **PASS** | `1593d9cc…` (`4,674,400 B`), `NOT_SET (defaults OFF)` |
| Firmware `kV2Approved6TrustedFiles[21]` vs `u2-approved6-v1` | **PASS** | **`21/21 EXACT_MATCH`**, `0` mismatches, `0` extra |
| Backup Rev.12.1 SHA-256 Re-verification | **PASS** | `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d` |
| Cloud `deskbot-cloud` Full Suite (U3 on `f5b9797`) | **PASS** | **`151/151` pass**, `0` fail, `0` skipped (`31.4 s`) |
| Flutter `app/nemo_app` (U3 on `f5b9797`) | **PASS** | `analyze`: **`0` errors** (`90` info lints); **`42/42` pass** |
| U2.1 Host Release + ASan/UBSan + Sim + `Library50` + Gateway (carried `f5b9797`) | **PASS** | `[ALL PASS]` (9 kịch bản U2.1), `18/18` Sim, `50/50` `Library50`, `41` Gateway OK (`9` skipped) |
| Flash `ota_1` / Verify `ota_0` / Read-back SHA | **NOT_RUN (`HOLD`)** | Chờ Bro xác nhận nguồn an toàn & quyền flash `1593d9cc…` |
| LAN `pull_approved6` (`192.168.1.7`) + Rollback Test | **NOT_RUN (`HOLD`)** | Chờ sau khi flash U2.1 |
| 6 Signature Scenes + Preemption (Voice / Jukebox / Alarm / `Library50`) + Foley + Servo | **NOT_RUN (`HOLD`)** | Chờ flash + xác nhận nguồn servo `5V` & người quan sát vật lý |
| 12 FPS Gate (`≥11.8`, `p95≤95 ms`, `0` underrun) + 10m/30m Soak | **NOT_RUN (`HOLD`)** | Carried Rev.12.2 (`a735cf8a…`) giữ nguyên `FAIL` (`p95=114–122 ms`, `und=30`), soak `PARTIAL` (`166.3 s`) |
| Merge `main` / Production Deploy / OTA Fleet | **NOT_RUN (`HOLD`)** | Ngoài phạm vi bench |

---

## 5. Ready-to-Execute U3 Phase-2 Runbook (Sau Khi Bro Duyệt Nguồn & Quyền Flash)

1. **Xác nhận từ Bro:** (a) đã ngắt pin + nguồn servo/boost (**USB-only** để flash an toàn), (b) cho phép flash **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`** vào **`ota_1 @ 0x5a0000`**, (c) có người/camera nghiệm thu vật lý (hoặc chấp nhận tách riêng servo/audio visual QA).
2. **Switch & verify `ota_0`:** Dùng `otatool.py` đọc slot hiện tại (không sửa `otadata` mù), chuyển boot sang `ota_0`, xác minh boot & `get_status` OK.
3. **Flash `ota_1 @ 0x5a0000` & Read-back SHA:** Ghi `xiaozhi_u2_1_1593d9cc.bin`, read-back đúng `4,674,400 B` verify SHA-256 `1593d9cc…`, kích hoạt `ota_1` qua `otatool.py`, xác minh boot **`V2 = OFF`**, `crc_selftest_ok = true`.
4. **LAN `pull_approved6` & Rollback:** Mở HTTP LAN tạm trên `192.168.1.7` chỉ serve `21` file `u2-approved6-v1`, gọi `graphics_v2(action="pull_approved6", url="http://192.168.1.7:8765")`, verify `21/21` SHA, tắt server LAN ngay sau đó, kiểm tra `pack_approved6` ↔ `pack_raw` fallback.
5. **Functional & Preemption Bench:** Bật V2 bench, chạy `coffee`, `water`, `coding`, `art_studio`, `bedtime`, `workout`; test `scene→voice`, `scene→scene`, `Jukebox+scene+voice`, `alarm+scene`, `Library50` concurrent, cancel lặp, Foley/servo (chỉ khi xác nhận nguồn 5V & calibration an toàn).
6. **12 FPS Gate & Soak:** Đo steady-state ≥60s/cảnh (`unique ≥11.8`, `p95 ≤95 ms`, `0` underrun, `dma_min ≥4 KiB`, `psram_reserve ≥160 KiB`), soak `10 phút / ≥100 transitions`, nếu ổn định mới chạy `30 phút`. Dừng và rollback Rev.12.1 (`cb0640ca…`) nếu vi phạm guard.
7. **Kết thúc:** Khôi phục **`V2 = OFF`** và xuất log/video cập nhật `Nemo_Unified_U3_Bench_Report.md`.

---

## 6. GO / HOLD Decision
- **U3 Read-Only Preflight & Independent Verification:** **`PASS`**
- **U3 DB-001 Flash & Physical Acceptance Bench:** **`HOLD (NOT_RUN)`** — chờ xác nhận nguồn an toàn, quyền flash SHA **`1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`** và phương tiện/người quan sát vật lý.
- **Release / Merge `main` / Production Deploy / OTA Fleet:** **`HOLD`**
