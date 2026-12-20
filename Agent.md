# Agent.md — Deskbot-2 Engineering Constitution & Working Standards

> **Mục đích tài liệu:** Đây là tài liệu chuẩn mực bắt buộc cho mọi phiên làm việc (AI Agent & Kỹ sư) trên dự án **Deskbot-2**. Mọi kế hoạch, thay đổi mã nguồn, kiểm thử và commit đều phải tuân thủ nghiêm ngặt các nguyên tắc dưới đây để đảm bảo hệ thống chạy bền bỉ 24/7, dễ bảo trì và nhất quán giữa macOS Simulator, MuJoCo 3D và phần cứng ESP32-S3.

---

## 1. Tổng Quan Dự Án (Project Identity & Ground Truth)

**Deskbot-2** là robot trợ lý AI để bàn đàm thoại thời gian thực, hiển thị biểu cảm mắt vector trên màn hình tròn AMOLED và cử động mượt 2 trục cổ (Pan/Tilt) đồng bộ với ngữ cảnh hội thoại.

### 1.1. Phần cứng đã khóa (Verified Hardware Baseline)
- **Bo mạch mục tiêu:** Waveshare **`ESP32-S3-Touch-AMOLED-1.75` bản chuẩn** (SKU `31261` / `31262 -B`).
  - **MCU:** ESP32-S3R8 (Dual-core Xtensa LX7 240 MHz, 8 MB PSRAM, 16 MB Flash, Wi-Fi/BLE).
  - **Màn hình:** 1.75" Round AMOLED **466 × 466**, IC **CO5300** (QSPI: `CLK=38, D0..D3=4..7, CS=12, RST=39, TE=13`), `set_gap(0x06, 0)`, **bắt buộc `rounder_event_cb` căn chẵn 2px** (`x1,y1` xuống `2M`; `x2,y2` lên `2N+1`), độ sáng qua lệnh DCS `0x51` (không có chân PWM backlight).
  - **Cảm ứng:** **CST9217** 2 điểm chạm (I2C `SDA=15, SCL=14, INT=11, RST=40`).
  - **Âm thanh:** **ES8311** DAC + **NS4150B** PA (`GPIO46`, do BSP quản lý — **không toggle trực tiếp**) + **ES7210** 4-slot TDM ADC (2 mic trước + MIC3 playback echo reference; I2S: `MCLK=42, BCLK=9, WS=45, DOUT=8, DIN=10`, 24 kHz 16-bit).
  - **Cảm biến & Nguồn:** **AXP2101** PMIC (`0x34`), **QMI8658** 6-axis IMU (`0x6B`, `INT2=21`), **PCF85063** RTC (`0x51`), **TCA9554** IO Expander.
  - **Thẻ nhớ:** microSD 1-bit SDMMC (`CMD=1, CLK=2, D0=3`). Không tái sử dụng các chân này khi bật SD.
- **Phân bổ Servo 2× MG90S trên Header mở rộng 8-pin `H2` (chỉ áp dụng cho bản chuẩn `1.75` / `1.75-B`):**
  - **`GPIO16` (H2 Pin 8):** Pan / Yaw (trục xoay ngang) — LEDC 50 Hz 14-bit (`-65° .. +65°` mặc định).
  - **`GPIO17` (H2 Pin 6):** Tilt / Pitch (trục gật đầu) — LEDC 50 Hz 14-bit (`-20° .. +30°` mặc định).
  - **`GPIO18` (H2 Pin 7):** Dự phòng (cảm biến/LED/UART debug).
  - **Cảnh báo điện học bắt buộc:** 2× MG90S có dòng kẹt lên tới `1.5–1.8 A @ 5V`. **TUYỆT ĐỐI KHÔNG** cấp nguồn servo từ `3V3` (H2 Pin 3). Phải dùng nguồn `5V ≥ 2.5A` tách riêng + tụ lọc `470–1000 µF Low-ESR + 100 nF` sát chân servo + nối chung `GND` với H2 Pin 2 + điện trở bảo vệ `330 Ω` trên dây tín hiệu.

### 1.2. Phần mềm & Toolchain đã khóa (Verified Software Baseline)
| Thành phần | Phiên bản / Đường dẫn | Ghi chú |
| --- | --- | --- |
| **Firmware AI Core** | `78/xiaozhi-esp32` tag **`v2.6.0`** (`firmware/xiaozhi-esp32`) | Hỗ trợ sẵn Waveshare 1.75, MCP Server, WakeNet, AEC, Opus |
| **ESP-IDF (Deskbot-2)** | **`v6.0.2`** cài tách biệt tại `~/esp/esp-idf-v6.0.2` | **Không ghi đè** `~/esp/esp-idf` (`v5.5.4`) của các dự án cũ |
| **LVGL** | **`v9.5.0`** (đồng bộ 100% giữa macOS Sim và `xiaozhi-esp32 v2.6.0`) | `LV_COLOR_DEPTH 16` (RGB565) |
| **macOS Simulator** | `sim/macos_deskbot_sim` (CMake + SDL2 + LVGL 9.5) | 3 panel + UDP 50 Hz `127.0.0.1:19876` |
| **MuJoCo 3D Sim** | `sim/mujoco_sim` (isolated `uv` `.venv`, Python 3.12, MuJoCo 4.1) | Mesh thực từ `3D model/DeskBot-2.iges` + `libdeskbot_motion_c.dylib` |

---

## 2. Kiến Trúc Kho Mã Nguồn (Repository Layout & Boundaries)

```text
Deskbot-2/
├── Agent.md                            # Tài liệu chuẩn mực này (đọc đầu mỗi phiên)
├── Readme.md                           # Tổng quan, thiết lập và lệnh sử dụng
├── 3D model/DeskBot-2.iges             # CAD cơ khí gốc (chỉ đọc, không sửa tay)
│                                      # Git lưu .iges.gz; giải nén theo Readme.md
├── components/                         # ★ SHARED PORTABLE CORE (C++17)
│   ├── deskbot_eyes/                   #   LVGL 9.5 procedural eyes — CẤM include esp_* / SDL_*
│   ├── deskbot_motion/                 #   2-DOF kinematics, Min-Jerk, NVS schema — CẤM include SDL_*
│   ├── deskbot_audio/                  #   Sound bank, DSP và phân xử âm thanh
│   ├── deskbot_music/                  #   Phân tích nhạc, beat/tempo và dance engine
│   └── deskbot_scenarios/              #   Timeline mắt/motion/audio, codec .dbs và idle director
├── scenarios/                         # Kịch bản nguồn .deskbot.json; dist/ là output sinh lại
├── tools/
│   ├── scenario_studio/               # Web Studio cục bộ + Python codec + UDP preview
│   └── asset_pipeline/                # uv: chuẩn hóa audio/GIF/sprite, tạo và kiểm tra SD bundle
├── cloud/deskbot-cloud/                # Dashboard + Cloudflare Worker/Durable Object/R2
├── sim/
│   ├── macos_deskbot_sim/              # Native macOS LVGL 466x466 + 2.5D Studio + UDP bridge
│   ├── mujoco_sim/                     # MuJoCo 3D physics viewer + IGES-to-MJCF pipeline
│   └── run_all.sh                      # Khởi chạy song song LVGL Studio + MuJoCo 3D
└── firmware/
    ├── build_deskbot.sh                # Entry point: IDF riêng + defaults + đúng board Deskbot
    ├── sdkconfig.defaults.deskbot      # Defaults riêng; không thay thế bằng sdkconfig cục bộ
    └── xiaozhi-esp32/                  # Xiaozhi v2.6.0 + custom board Deskbot-2
        └── main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/
```

### Quy tắc ranh giới kiến trúc (Hard Architectural Boundaries)
1. **Write Once, Run Everywhere:** Mọi thay đổi biểu cảm mắt hoặc quỹ đạo chuyển động phải viết trong `components/deskbot_eyes` hoặc `components/deskbot_motion` bằng C++17 thuần (chỉ phụ thuộc LVGL 9.5 và thư viện chuẩn C++). **Không viết code trùng lặp** giữa simulator và firmware.
2. **Dual-Target CMake:** Mọi `CMakeLists.txt` trong `components/` phải giữ nguyên nhánh `if(ESP_PLATFORM) idf_component_register(...) else() add_library(...) endif()`.
3. **Cách ly mã upstream `xiaozhi-esp32`:** Hạn chế tối đa sửa các file lõi của `xiaozhi-esp32`. Toàn bộ tùy biến phần cứng/UI/Servo/MCP phải đặt trong thư mục board riêng `main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/` và chỉ thêm tối thiểu phần đăng ký board (Kconfig / CMakeLists).

---

## 3. Nguyên Tắc Lên Kế Hoạch (Planning Principles)

Trước khi thực hiện bất kỳ tính năng mới hoặc refactor lớn nào (từ 2 module trở lên):
1. **Think First — Act Later:** Xác định rõ *Root Cause*, *Constraints* (RAM/PSRAM, stack, timing 50/60 Hz, GPIO, nguồn, phiên bản IDF/LVGL), *Side Effects* (mất điện đột ngột, reboot, brownout, OTA rollback).
2. **Không đoán mò (Zero Guessing):** Luôn đọc code, schematic, `config.h`, `idf_component.yml` hoặc chạy probe xác thực trước khi đưa ra giả định về pinout, API hay phiên bản.
3. **Xuất kế hoạch tường minh trước khi code:**
   - Goal, Current State, Desired State
   - Modules bị ảnh hưởng & Data/State Flow
   - Rủi ro & Edge Cases
   - Chiến lược kiểm thử xác định (Verification Strategy)
4. **Ghi nhận quyết định kiến trúc (ADR):** Với mọi quyết định quan trọng (chọn thuật toán, cấu trúc NVS, phân bổ GPIO, nâng phiên bản SDK), phải ghi rõ *Chọn gì / Tại sao / Phương án bị loại / Trade-offs*.

---

## 4. Nguyên Tắc Xây Dựng & Chỉnh Sửa Code (Coding & Editing Standards)

### 4.1. Chuẩn C/C++ Nhúng (ESP-IDF 6.x + LVGL 9.5)
- **Zero Dynamic Allocation trên Hot-Path:** Các hàm chạy định kỳ (`DeskbotEyes::Tick()`, `MotionEngine::Tick()`, LVGL flush/event callbacks, I2S/Audio callbacks) **tuyệt đối không** gọi `new`, `malloc`, `std::vector::push_back` gây cấp phát lại, hay tạo/xóa `lv_obj_t` liên tục. Cấp phát 1 lần trong `Init()`, cập nhật tại chỗ trong `Tick()`.
- **State Is King:** Không bao giờ giả định khởi động lại = sạch mới. Mọi cấu hình servo (`ServoCalibrationNvs`), giới hạn góc mềm, tùy chọn người dùng phải lưu NVS kèm `magic + version + CRC32`; khi boot nếu CRC sai hoặc mất điện giữa chừng phải rơi về mặc định an toàn và giữ servo ở trạng thái không giật cơ khí.
- **Bảo vệ Âm học & Cơ khí:**
  - Luôn kẹp góc theo giới hạn mềm NVS trước khi chuyển đổi ra độ rộng xung `µs` (`500..2500 µs`).
  - Luôn giới hạn vận tốc (`max_vel_dps`) và gia tốc (`max_acc_dps2`) qua bộ nội suy mượt (Minimum-Jerk / Spring-Damper).
  - Trong trạng thái `Listening`, luôn kích hoạt **Quiet-Listen Auto-Detach** (tự ngắt xung PWM sau khi đầu ổn định `250 ms`) để loại bỏ tiếng rè MG90S lọt vào micro ES7210.
- **Cảnh báo biên dịch sạch:** Mọi code trong `components/` và `sim/` phải biên dịch sạch dưới `-Wall -Wextra -Wpedantic` (0 error, 0 warning).
- **Quản lý phụ thuộc Python:** Trong `sim/mujoco_sim`, luôn dùng `uv` + `.venv` cô lập (`uv add` / `uv sync`). **Cấm** chạy `pip install` global.

### 4.2. Nguyên tắc chỉnh sửa code (Safe Editing Protocol)
- **Sửa tối thiểu, có chủ đích (Surgical Diffs):** Không định dạng lại cả file không liên quan; không đổi chữ ký hàm public trong `components/*/include/` nếu chưa cập nhật đồng thời cả `macos_deskbot_sim`, `mujoco_sim` (C ABI), và `firmware`.
- **An toàn khóa LVGL trên ESP32-S3:** Mọi thao tác chạm vào widget LVGL từ task khác (Audio/Network/MCP/Motion) **bắt buộc** đi qua `DisplayLockGuard` hoặc `lvgl_port_lock()`.
- **Chống tràn Stack / Fragmentation:** Theo dõi định kỳ `esp_get_free_heap_size()`, `esp_get_minimum_free_heap_size()`, `uxTaskGetStackHighWaterMark()` mỗi khi thêm task hoặc buffer mới.

---

## 5. Cổng Kiểm Thử Bắt Buộc (Mandatory Verification Gates)

Chạy các lệnh dưới đây từ thư mục gốc dự án. Không coi một thay đổi là "Hoàn thành" cho đến khi vượt qua toàn bộ cổng kiểm thử liên quan. Nếu thiếu toolchain/phần cứng, ghi rõ cổng chưa chạy và lý do; không suy diễn build thành công là đã xác minh phần cứng.

Trên checkout mới, tải LVGL và thiết lập `.venv` theo `Readme.md`, rồi cấu hình simulator bằng `cmake -S sim/macos_deskbot_sim -B sim/macos_deskbot_sim/build -DCMAKE_BUILD_TYPE=RelWithDebInfo` trước khi dùng `cmake --build`.

| Phạm vi thay đổi | Lệnh kiểm thử bắt buộc | Tiêu chí PASS |
| --- | --- | --- |
| `components/deskbot_eyes`, `components/deskbot_audio`, `components/deskbot_scenarios` hoặc `sim/macos_deskbot_sim` | `cmake --build sim/macos_deskbot_sim/build -j && ./sim/macos_deskbot_sim/build/deskbot_sim --smoke-test` | 0 warning/error; CRC32, fast-click, 21 emotions, Quiet-Listen Detach, CO5300 2px rounder, scenario codec/timeline và audio arbitration đều PASS |
| `components/deskbot_motion`, C ABI hoặc `sim/mujoco_sim` | `cmake --build sim/macos_deskbot_sim/build -j && ./sim/macos_deskbot_sim/build/deskbot_sim --smoke-test && ./sim/mujoco_sim/run_mujoco.sh --verify` | Script luôn gọi CMake configure/build target `deskbot_motion_c` trước khi nạp thư viện; build lỗi phải dừng. Không NaN; sai số bám góc mỗi trục `≤ 2.0°` |
| `components/deskbot_music` hoặc logic dance/motion dùng cho nhạc | `cmake --build sim/macos_deskbot_sim/build -j && ./sim/macos_deskbot_sim/build/deskbot_music_test && ./sim/macos_deskbot_sim/build/deskbot_sim --smoke-test` | DSP/tempo, chống kích hoạt giả, thermal derating, Quiet-Listen preemption và tích hợp scenario đều PASS |
| `tools/scenario_studio` hoặc `scenarios/` | `python3 tools/scenario_studio/codec.py --self-test` rồi build/chạy simulator smoke test như trên | Round-trip các phiên bản .dbs và từ chối CRC hỏng đều PASS; mở Studio để thử thao tác UI nếu sửa giao diện. Self-test quét đệ quy JSON trong `scenarios/` và xuất vào thư mục tạm; chạy `deskbot_sim --verify-dbs <file.dbs>` cho từng file bị sửa để kiểm tra codec C++ |
| `tools/asset_pipeline` hoặc định dạng asset/SD bundle | `./tools/asset_pipeline/build_sd_pack.sh self-test` và `./tools/asset_pipeline/build_sd_pack.sh verify-bundle --bundle-dir <bundle-dir>` khi thay bundle | Self-test đầu-cuối PASS; bundle thực không thiếu tham chiếu, đúng CRC32/định dạng/kích thước. Cần FFmpeg/ffprobe |
| `cloud/deskbot-cloud` | `npm --prefix cloud/deskbot-cloud run build` | Đồng bộ dashboard và kiểm tra cú pháp Worker thành công; thay đổi auth/WebSocket/upload phải thử luồng tương ứng trong môi trường Cloudflare đã cấu hình. Build chưa chứng minh luồng runtime hoạt động |
| `firmware/xiaozhi-esp32`, `firmware/build_deskbot.sh`, defaults hoặc `components/*` | `./firmware/build_deskbot.sh build` | Dùng IDF riêng, nạp defaults và chọn `CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y`; build ra `xiaozhi.bin` không lỗi, kiểm tra kích thước phân vùng app & RAM còn dư |
| Kiểm thử phần cứng thật (khi nạp mạch) | `./firmware/build_deskbot.sh -p <serial-port> flash monitor` | Không Brownout (`ESP_RST_BROWNOUT`), heap ổn định, WakeNet + Audio + Touch + CO5300 + Servo hoạt động đúng |

Các cổng áp dụng cộng dồn theo module bị ảnh hưởng. Thay đổi shared component phải qua cả kiểm thử hành vi trên host và build firmware. Riêng sửa tài liệu không yêu cầu build; sửa launcher MuJoCo phải chạy `bash -n sim/mujoco_sim/run_mujoco.sh` và `./sim/mujoco_sim/run_mujoco.sh --verify` để xác nhận thứ tự build → nạp thư viện → verify.

---

## 6. Nguyên Tắc Git & Commit Code (Git Workflow & Commit Standards)

### 6.1. Quy ước Commit Message (Conventional Commits)
Cấu trúc bắt buộc: `<type>(<scope>): <mô tả ngắn gọn mệnh lệnh, <= 72 ký tự>`

- **`type` cho phép:** `feat`, `fix`, `refactor`, `perf`, `test`, `docs`, `build`, `chore`.
- **`scope` chuẩn của dự án:**
  - `eyes` — `components/deskbot_eyes`
  - `motion` — `components/deskbot_motion`
  - `audio` — `components/deskbot_audio`
  - `music` — `components/deskbot_music`
  - `scenarios` — `components/deskbot_scenarios`, `scenarios/`
  - `tools` — `tools/scenario_studio`, `tools/asset_pipeline`
  - `cloud` — `cloud/deskbot-cloud`
  - `sim` — `sim/macos_deskbot_sim`
  - `mujoco` — `sim/mujoco_sim`
  - `fw` — `firmware/xiaozhi-esp32` (custom board & tích hợp Xiaozhi)
  - `docs` — `Agent.md`, `Readme.md`, `docs/`
- **Ví dụ chuẩn:**
  - `fix(sim): switch LVGL pointer indev to event mode to fix macOS fast clicks`
  - `feat(motion): add Minimum-Jerk 2-DOF trajectory planner and Quiet-Listen detach`
  - `feat(fw): add esp32-s3-touch-amoled-1.75-deskbot board on xiaozhi v2.6.0`
- **Thân commit (Body — khuyến khích cho thay đổi lớn):** Giải thích **WHY** (vì sao đổi), nêu rõ kiểm thử đã chạy (`Verified: --smoke-test, --verify, idf.py build`).

### 6.2. Quy tắc vệ sinh Commit (Hygiene Rules)
1. **Atomic Commits:** Mỗi commit chỉ giải quyết 1 mục tiêu logic rõ ràng (không trộn fix bug UI với nâng cấp SDK trong cùng 1 commit).
2. **Không bao giờ commit lên Git:**
   - Thư mục build & phụ thuộc tải về: `build/`, `managed_components/`, `third_party/lvgl/`, `.venv/`, `assets/raw_parts/`, `.cache/`, `node_modules/`, `.wrangler/`, `scenarios/dist/`.
   - File sinh tự động chứa cấu hình cục bộ: `sdkconfig`, `sdkconfig.old`, `.DS_Store`.
   - **Dữ liệu nhạy cảm:** Wi-Fi SSID/password, API key, token Xiaozhi, MAC address thật, serial log chứa thông tin riêng tư.
   - **CAD gốc:** Git lưu `3D model/DeskBot-2.iges.gz` nén không mất dữ liệu vì file `.iges` vượt giới hạn 100 MiB của GitHub. Không sửa file gốc; chỉ giải nén khi cần chạy lại pipeline CAD.
3. **Nhánh làm việc (Branching):**
   - `main`: Luôn ở trạng thái biên dịch xanh (buildable & smoke-tested).
   - Tính năng mới / Phase mới: `feat/phase4-xiaozhi-bringup`, `fix/servo-brownout-guard`, `refactor/eye-renderer`.

---

## 7. Giao Thức Bàn Giao Giữa Các Phiên Làm Việc (Session Handoff Protocol)

Mỗi khi bắt đầu một phiên làm việc mới trên dự án **Deskbot-2**, Agent phải:
1. Đọc `Agent.md` này trước tiên để nắm bối cảnh phần cứng, toolchain và ranh giới kiến trúc.
2. Kiểm tra trạng thái hiện tại của workspace (`git status` / `git log -n 5` nếu đã khởi tạo git, các thư mục `components/`, `sim/`, `firmware/`).
3. Kiểm tra đúng môi trường ESP-IDF (`~/esp/esp-idf-v6.0.2/export.sh`) trước khi chạy bất kỳ lệnh `idf.py` nào — tuyệt đối không nhầm sang `~/esp/esp-idf` (`v5.5.4`).
4. Sau khi hoàn tất một Phase hoặc thay đổi lớn, cập nhật lại bảng tiến độ / ghi chú kỹ thuật nếu kiến trúc hoặc pinout có điều chỉnh.

---

## 8. Quy Trình Kiểm Thử, Nạp Firmware, Cài App & Đẩy GitHub (Standard Release & Verification Workflow)

Khi người dùng yêu cầu kiểm thử, triển khai hoặc kết thúc một đợt thay đổi trong dự án **Deskbot-2**, thực hiện tuần tự các bước sau:
1. **Kiểm thử tự động:**
   - Flutter App (`app/nemo_app`): `flutter analyze --no-fatal-infos <changed files>` và `flutter test`.
   - Simulator macOS (khi sửa `components/*`): `cmake --build sim/macos_deskbot_sim/build -j4`.
2. **Build & nạp firmware ESP32-S3:**
   - Build bằng wrapper cô lập ESP-IDF v6.0.2: `./firmware/build_deskbot.sh build`.
   - Phát hiện cổng USB (`/dev/cu.usbmodem*`) và nạp: `./firmware/build_deskbot.sh -p <port> flash`.
3. **Kiểm tra log USB từ thiết bị thật:**
   - Đọc serial log (`115200` baud) sau khi nạp cho đến khi xác nhận khởi động sạch (không `Guru Meditation Error`, không `assert failed`, không boot loop) và các phân hệ chính (`display`, `eyes`, `audio`, `Wi-Fi/cloud`) hoạt động bình thường.
4. **Cài lại / cập nhật Nemo App:**
   - Kiểm tra thiết bị di động kết nối (`flutter devices` / `xcrun devicectl list devices`).
   - Nếu có điện thoại cắm/ghép nối, build và reinstall app trực tiếp (`flutter install` / `flutter run --release`); nếu chưa có thiết bị kết nối, thông báo rõ trạng thái để người dùng cắm máy và cài lại.
5. **Commit & đẩy lên GitHub:**
   - Chỉ stage đúng các file đã thay đổi thuộc phạm vi tác vụ (tuân thủ quy tắc vệ sinh mục 6.2).
   - Commit với thông điệp rõ ràng (`Conventional Commits`) và `git push` lên nhánh làm việc hiện tại.
