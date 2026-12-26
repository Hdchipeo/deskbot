# Nemo Unified Integration — U3 DB-001 Bench Report (Attempt 1 Rollback & U2.2 Fix)

- **Branch:** `integration/nemo-voice-graphics-v2` (**NO merge `main`, NO production deploy, NO OTA fleet**)
- **Current DB-001 Healthy State:** **`ota_0`** (rolled back cleanly via official `otatool.py switch_ota_partition --slot 0`, **`OTA0_RECOVERED`**, `uptime_s=15`, `psram=796,532 B`, `dma_free=28,415 B`, `scenarios=50`, `sd_mounted=true`, `Library50` intact)
- **Attempt 1 Candidate (FAILED BOOT → ROLLED BACK):** `nemo-u2-1-rc1` (`xiaozhi_u2_1_1593d9cc.bin`, `4,674,400 B`, SHA-256 `1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0`)
- **Fixed Replacement Candidate (READY, AWAITING SHA APPROVAL — NOT FLASHED):**
  - Candidate ID: **`nemo-u2-2-rc1`** (`2.6.0-nemo.18`, ESP-IDF **`v6.0.2`**, `esp32s3`)
  - Fix Commit: **`6b236a18700c39dbce65d6ae56e7028bd1d4ee0d`** — `fix(u2.2-fw): eliminate 8.3 KiB main_task stack overflow in V2 timeline init`
  - Binary: `scenarios/dist/nemo_u2_2_candidate/xiaozhi_u2_2_2ad9781b.bin` (**`4,673,440 B`** / `0x474fa0`, **`-960 B`** vs U2.1)
  - **NEW Candidate SHA-256:** **`2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`**
  - Candidate `SHA256SUMS` digest: `6b9c4c64d78689097feae08edc886e3b17e92b17539c72caaf22d5248715fb0e`
- **Approved-6 Pack (`u2-approved6-v1`, unchanged):** `21` files, `10,254,507 B`, digest **`3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`**, `21/21 EXACT_MATCH` vs firmware allowlist
- **Backup Rev.12.1 (soak-verified fallback):** `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d` (OK)
- **Decision:** **U3 Attempt 1 (`U2.1 1593d9cc…`) = `FAIL (boot IWDT) → ROLLBACK PASS`** · **U2.2 Fix (`2ad9781b…`) Offline/Stack/Build = `PASS`** · **DB-001 Re-Flash & U3 Phase-2 Bench = `HOLD` (chờ Bro duyệt SHA mới `2ad9781b…`)** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

---

## 1. U3 Attempt 1 Timeline (`U2.1 1593d9cc…`)

| Bước | Kết quả | Bằng chứng thực tế |
| --- | --- | --- |
| Read `otadata` before | **PASS** | `0x14 (20)` / `0x13 (19)` → active `ota_1` |
| Switch & verify `ota_0` boot | **PASS** | `0x14` / `0x15` → `OTA0_CLOUD_ONLINE` (`uptime_s=13`, `sd_mounted=true`, `scenarios=50`, `dma_free=26,875 B`) |
| Flash `ota_1 @ 0x5a0000` | **PASS** | `4,674,400 B` (`2,797,884` compressed) @ `460800` baud |
| Read-back SHA-256 verify | **PASS** | `READ_SHA == EXP_SHA == 1593d9cc128b2036a076f1f527f712e497d3aa4e88b0fc4440a5fb0282e194c0` (`EXACT_MATCH`) |
| Activate `ota_1` & cold boot | **FAIL** | (1) Warm RTS reset gây kẹt bus `I2C_NUM_0` (`TCA9554/AXP2101/PCF85063/QMI8658` = `ESP_ERR_INVALID_RESPONSE`); (2) sau cold cycle `uhubctl -l 2-1 -p 2 -a cycle -d 5`, U2.1 **crash-loop** với `Core 0 panic'ed (Interrupt wdt timeout on CPU0)` ngay sau `I (3608) DeskbotGfxV2: CRC32 self-test: PASS` |
| Immediate Safe Rollback to `ota_0` | **PASS** | `otatool.py switch_ota_partition --slot 0` → **`OTA0_RECOVERED`** (`uptime_s=15`, `psram=796,532 B`, `dma_free=28,415 B`, `scenarios=50`, `sd_mounted=true`) |

---

## 2. Exact Root Cause (100% Proven by ELF + Compiler)

- **Backtrace decoded (`xtensa-esp32s3-elf-addr2line` on `xiaozhi.elf`):**
  - Core 0: `DeskbotLcdDisplay::SetupUI()` (`deskbot_display.cc:632`, `ESP_LOGI`) → `esp_log_va` → `vprintf` → `vfprintf` → `__flockfile` → `xQueueTakeMutexRecursive` → `spinlock_acquire(A2=0x3fcb5428)` → **IWDT timeout** (`A3=0xb33fffff`).
  - Core 1: `prvIdleTask` → `esp_cpu_wait_for_intr` (idle).
- **Stack analysis (`CONFIG_ESP_MAIN_TASK_STACK_SIZE = 8,192 B`):**
  - `GraphicsV2Director::RegisterBuiltinPilotTimelines()` (`components/deskbot_scenarios/src/deskbot_graphics_v2_director.cpp:92`) created local `std::array<V2SceneTimeline, 6> catalog{};` = **`8,304 B` on the stack** (`> 8,192 B`!), overflowing `main_task` and corrupting the `stdout` recursive mutex spinlock.
  - `NgaPackManifest::LoadFromFile()` (`components/deskbot_scenarios/src/deskbot_nga1_reader.cpp:664`) created local `V2SceneTimeline tl{};` = **`2,128 B` on the stack**.
- **Secondary operational finding:** On this board, warm RTS resets after `esptool`/`otatool` can leave an I2C slave holding SDA low (`ESP_ERR_INVALID_RESPONSE` on all 4 devices). Always perform a clean cold power cycle after flashing/switching OTA slots if I2C probe fails.

---

## 3. U2.2 Fix & Verification (`6b236a1`)

- **Minimal surgical fix (`+8/-4` lines):**
  1. `deskbot_graphics_v2_director.cpp`: replaced stack `std::array<V2SceneTimeline, 6> catalog{};` with in-place `std::memset(scenes_.data(), 0, sizeof(scenes_)); auto& catalog = scenes_;` and `scene_count_ = 6U; SyncStatus(); return true;`.
  2. `deskbot_nga1_reader.cpp`: replaced local `V2SceneTimeline tl{};` with in-place `V2SceneTimeline& tl = scenes[scene_count]; std::memset(&tl, 0, sizeof(V2SceneTimeline));` (guarded by existing `scene_count < kMaxScenes` at line `708`).

| Check | Before (U2.1 `1593d9cc…`) | After (U2.2 `2ad9781b…`) | Result |
| --- | ---: | ---: | --- |
| `RegisterBuiltinPilotTimelines()` stack (`-Wstack-usage`) | **`8,304 B`** (`> 8,192 B`!) | **`<= 512 B`** (**>16× smaller**) | **PASS** |
| `NgaPackManifest::LoadFromFile()` stack (`-Wstack-usage`) | `2,128 B` | **`768 B`** | **PASS** |
| `deskbot_graphics_v2_compositor.cpp` max stack | `1,424 B` | `1,424 B` (`<= 1,536 B`) | **PASS** |
| `xiaozhi.bin` size / `ota_1` free (`5,767,168 B`) | `4,674,400 B` (`18.95%`) | **`4,673,440 B`** (`18.96%` / `19%` free) | **PASS (`-960 B`)** |
| DIRAM used | `175,871 B` (`51.46%`) | **`175,871 B` (`51.46%`)** | **PASS (`+0 B`)** |
| Host Release `deskbot_graphics_v2_test` (incl. U2.1 9 scenarios) | `[ALL PASS]` | **`[ALL PASS]`** | **PASS** |
| Host ASan+UBSan `deskbot_graphics_v2_test` | `[ALL PASS]` | **`[ALL PASS]` (`0` errors; `build_asan` cleaned, `10Gi` free)** | **PASS** |
| Native Simulator (`deskbot_sim --smoke-test`) | `18/18` PASS | **`18/18` PASS** | **PASS** |
| `Library50` (`deskbot_voice_test`, read-only) | `50/50` (`88` voices) | **`50/50` (`88` voices, `10,192,052 B`)** | **PASS** |
| Cloud `151/151` & Flutter `42/42` (from U3 preflight) | `PASS` | Carried (no Cloud/Flutter edits) | **PASS (carried)** |
| DB-001 Re-Flash U2.2 / `pull_approved6` / 6-Scene / 12 FPS / Soak | `FAIL (boot IWDT)` | **`NOT_RUN (HOLD)`** | **Awaiting SHA approval** |
| Physical Speaker / Eye / Servo Visual QA / Loud Alarm | `NOT_RUN` | **`NOT_RUN (HOLD)`** | No camera / 5V rail confirmation |

---

## 4. Next Step — Ready to Resume U3 Bench Once Bro Approves U2.2 SHA

- **Prepared bench script:** `scenarios/dist/nemo_u3_bench/run_u3_bench.py` (already written, ready to run after U2.2 boot!).
- **Approval requested from Bro:**
  1. Duyệt flash **`xiaozhi_u2_2_2ad9781b.bin`** — SHA-256: **`2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`** vào **`ota_1 @ 0x5a0000`** (DB-001 hiện đang chạy sạch trên `ota_0`, giữ nguyên `ota_0`/`NVS`/`Library50`).
  2. Sau khi flash + read-back SHA + kích hoạt `ota_1`, thực hiện cold power cycle `uhubctl -l 2-1 -p 2 -a cycle -d 5` (để tránh kẹt I2C do warm reset), xác minh boot sạch **`V2 = OFF`**, LAN pull `u2-approved6-v1` (`21/21` SHA), chạy `run_u3_bench.py` (6 scenes, preemption, Jukebox, `Library50`, 12 FPS gate, soak 10m/30m), rồi khôi phục **`V2 = OFF`**.
- **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**.
