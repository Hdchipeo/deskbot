# Agent.md — Hướng dẫn làm việc với Deskbot-2 / Nemo

Deskbot-2 gồm robot ESP32-S3, simulator macOS và MuJoCo, thư viện kịch bản, dịch vụ Cloudflare và ứng dụng Flutter Nemo. Mục tiêu là giữ hành vi nhất quán giữa các môi trường và bảo vệ dữ liệu, cơ khí của từng robot.

## 1. Bắt đầu phiên

1. Đọc file này và phần liên quan trong [Readme.md](Readme.md). Chạy `git status --short`, `git log -5 --oneline`, xem cả `git diff` và `git diff --cached` theo đường dẫn. Đọc cả file mới chưa được Git theo dõi nếu tác vụ phụ thuộc vào chúng.
2. Giữ nguyên thay đổi có sẵn, kể cả file đã xóa hoặc đang stage. Không tự dọn workspace, khôi phục kịch bản cũ, ghi đè bundle hay định dạng lại file ngoài phạm vi.
3. Đối chiếu tài liệu với mã đang chạy, cấu hình build và test. Báo cáo trong `docs/fleet/` ghi nhận từng phiên. Xác minh lại thiết bị, phiên bản và trạng thái trước khi thao tác.
4. Với tính năng mới hoặc refactor nhiều module, nêu trước mục tiêu, hiện trạng, luồng dữ liệu, rủi ro, cách kiểm thử và quay lui. Ghi quyết định quan trọng vào `docs/` cùng lý do, phương án đã cân nhắc và đánh đổi.
5. Chọn các phép kiểm tra ở mục 4 theo phạm vi. Luôn bàn giao kết quả theo mục 6. Yêu cầu review, build hoặc test cục bộ không tự cho phép nạp bo, cài app, triển khai, commit hay push.

## 2. Phần cứng và giới hạn vận hành

- **Bo mạch mục tiêu:** Waveshare **`ESP32-S3-Touch-AMOLED-1.75` bản chuẩn** (SKU `31261` / `31262 -B`).
  - **MCU:** ESP32-S3R8 (Dual-core Xtensa LX7 240 MHz, 8 MB PSRAM, 16 MB Flash, Wi-Fi/BLE).
  - **Màn hình:** 1.75" Round AMOLED **466 × 466**, IC **CO5300** (QSPI: `CLK=38, D0..D3=4..7, CS=12, RST=39, TE=13`), `set_gap(0x06, 0)`, **bắt buộc `rounder_event_cb` căn chẵn 2px** (`x1,y1` xuống `2M`; `x2,y2` lên `2N+1`), độ sáng qua lệnh DCS `0x51` (không có chân PWM backlight).
  - **Cảm ứng:** **CST9217** 2 điểm chạm (I2C `SDA=15, SCL=14, INT=11, RST=40`).
  - **Âm thanh:** **ES8311** DAC + **NS4150B** PA (`GPIO46`, do driver ES8311 quản lý — **không toggle trực tiếp**) + **ES7210** 4-slot TDM ADC (2 mic trước + MIC3 playback echo reference; I2S: `MCLK=42, BCLK=9, WS=45, DOUT=8, DIN=10`, 24 kHz 16-bit).
  - **Cảm biến & Nguồn:** **AXP2101** PMIC (`0x34`), **QMI8658** 6-axis IMU (`0x6B`, `INT2=21`), **PCF85063** RTC (`0x51`), **TCA9554** IO Expander.
  - **Thẻ nhớ:** microSD 1-bit SDMMC (`CMD=1, CLK=2, D0=3`). Giữ D3/CS (GPIO41) ở mức cao trước khi mount. Không tái sử dụng các chân này khi bật SD.
- **Phân bổ Servo 2× MG90S trên Header mở rộng 8-pin `H2` (chỉ áp dụng cho bản chuẩn `1.75` / `1.75-B`):**
  - **`GPIO16` (H2 Pin 8):** Pan / Yaw (trục xoay ngang) — LEDC 50 Hz 14-bit (`-65° .. +65°` mặc định).
  - **`GPIO17` (H2 Pin 6):** Tilt / Pitch (trục gật đầu) — LEDC 50 Hz 14-bit (`-20° .. +30°` mặc định).
  - **`GPIO18` (H2 Pin 7):** Dự phòng (cảm biến/LED/UART debug).
  - **Cảnh báo điện học bắt buộc:** 2× MG90S có dòng kẹt lên tới `1.5–1.8 A @ 5V`. **TUYỆT ĐỐI KHÔNG** cấp nguồn servo từ `3V3` (H2 Pin 3). Phải dùng nguồn `5V ≥ 2.5A` tách riêng + tụ lọc `470–1000 µF Low-ESR + 100 nF` sát chân servo + nối chung `GND` với H2 Pin 2 + điện trở bảo vệ `330 Ω` trên dây tín hiệu.

Giới hạn trên là mặc định. Đọc `config.h` của board, sơ đồ đúng phiên bản và hiệu chuẩn từng máy trước khi đổi chân hoặc điều khiển servo. Bản 1.75C có xung đột MCLK với GPIO16.

- Kẹp góc theo giới hạn mềm NVS, sau đó kẹp xung trong 500–2500 µs. Giữ giới hạn vận tốc, gia tốc và nội suy mượt. Với Quiet-Listen bật, giữ cơ chế nhả PWM sau 250 ms ổn định khi đủ điều kiện trong `MotionEngine`.
- Nếu có `servo_stall`, `tilted_side`, rung hoặc kẹt, dừng kịch bản, đưa servo về trạng thái an toàn và kiểm tra tư thế, nguồn, cơ khí trước khi thử lại. Không tự phát lại để thu thêm mẫu.
- Giữ kiểm tra magic, version và CRC32 của dữ liệu hiệu chuẩn. Kiểm tra dữ liệu trước khi áp dụng, dùng mặc định an toàn nếu hỏng. Khi đổi schema, thử cả dữ liệu cũ, ghi thất bại và khởi động lại. Đối chiếu `deskbot_nvs.h` để xác nhận ghi và đọc lại.

## 3. Chọn nơi sửa

| Phạm vi | Nguồn và trách nhiệm |
| --- | --- |
| C++17 dùng chung | `components/deskbot_eyes` xử lý mắt và chạm, `deskbot_motion` điều khiển hai trục, `deskbot_imu` xử lý cảm biến, `deskbot_wifi_ui` chứa UI dùng chung. `deskbot_audio`, `deskbot_music` và `deskbot_scenarios` phụ trách âm thanh, nhịp, timeline, autoplay và điều phối cue. |
| Firmware | `firmware/xiaozhi-esp32/` là snapshot Xiaozhi v2.6.0 đã tùy biến. Đặt driver, HAL và tích hợp thiết bị tại [board Deskbot](firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/). Giới hạn sửa lõi Application, AudioService, MCP và OTA ở phần cần thiết cho luồng chung. |
| Mô phỏng | `sim/macos_deskbot_sim/` dùng SDL2, LVGL 9.5 RGB565 và FFmpeg. `sim/mujoco_sim/` nạp motion qua C ABI. Dùng `uv` với môi trường riêng từng dự án Python. Git lưu CAD gốc ở `3D model/DeskBot-2.iges.gz`, chỉ giải nén khi cần. |
| Kịch bản và media | Đối chiếu `scenarios/**/*.deskbot.json`, `scenarios/catalog.library50.json`, `scenarios/library50-aliases.json` và registry C++. Giữ ID cũ qua alias khi đổi tên. Codec ở `tools/scenario_studio/`, công cụ tạo và kiểm tra ở `tools/asset_pipeline/`. Sửa nguồn rồi sinh lại output liên quan, tránh sửa tay `*_generated.inc` và `scenarios/dist/`. |
| Cloud | `cloud/deskbot-cloud/` gồm Worker, Durable Object, D1, R2 và dashboard. Sửa `public/index.html`, `public/assets/studio.js`, `public/assets/studio.css`. Build sinh `src/dashboard_ui.mjs`. Kiểm tra migration D1 khi đổi schema. |
| Nemo App | `app/nemo_app/` chứa Flutter, tích hợp Android và iOS. Theo luồng từ `lib/features/pairing/device_controller.dart` đến màn hình liên quan. Kiểm tra cả quyền truy cập và dữ liệu hiển thị khi đổi robot. Đọc [NEMO_UI_UX_STANDARD.md](docs/design/NEMO_UI_UX_STANDARD.md) (v1.1) và [app/nemo_app/AGENTS.md](app/nemo_app/AGENTS.md) trước mọi thay đổi UI/UX. |

### Quy tắc UI/UX bắt buộc (v1.1)

> Before any user-facing UI/UX change, read `docs/design/NEMO_UI_UX_STANDARD.md` and inspect existing shared theme/components. Follow its semantic colors, typography, spacing, assets, layout and state contracts. Do not change the approved style or navigation without explicit owner approval. Reuse components, add responsive/accessibility tests, and attach before/after screenshots. If requirements conflict, stop that design decision and ask the owner; continue independent compliant work. Never overwrite other AGENTS.md rules.

### Các ràng buộc khi sửa mã

- Giữ hai nhánh CMake cho ESP-IDF và host. Đặt logic dùng chung trong component, tách phụ thuộc ESP, SDL và I/O theo nền tảng. Khi đổi API công khai, cập nhật mọi nơi sử dụng, kể cả C ABI và binding MuJoCo nếu có.
- Cấp phát trước và tái sử dụng buffer trong Tick, callback LVGL, I2S và audio. Tránh I/O chặn, cấp phát lặp, tạo lại widget và tăng kích thước vector trong vòng lặp. Từ task khác, dùng `DisplayLockGuard` hoặc `lvgl_port_lock()` khi truy cập LVGL, nhả khóa trước khi chờ mạng hay SD.
- Khi thêm task hoặc buffer, đo heap nội bộ, khối DMA liên tục lớn nhất, PSRAM và stack tối thiểu còn dư dưới tải. Kiểm tra cue còn hạn trước khi đọc SD hoặc tính CRC tốn thời gian. Thử dừng cảnh, chuyển sang nghe và thiếu file khi đang phát.
- Khi đổi API, WebSocket hoặc OTA, đối chiếu firmware, Worker, dashboard và app. Thử mất mạng, resume, hết phiên, chuyển thiết bị và ACK trễ. Không để dữ liệu, lệnh hoặc tiến độ của robot trước lọt sang robot mới. Phân biệt tải lên R2 với ghi xong SD bằng ACK khớp `file_id` và `dst_path`.

## 4. Kiểm tra theo phạm vi

Chạy từ gốc repo. Các hướng dẫn bao gồm cả công cụ đang phát triển cục bộ. Trên checkout mới, đối chiếu script, target CMake và lệnh trong `package.json` với phiên bản đang dùng. Nếu thiếu, ghi rõ phần phụ thuộc chưa có. Thay các tham số trong dấu `<…>` bằng giá trị thực trước khi chạy. Áp dụng tất cả các hàng liên quan. Với thay đổi chỉ ở tài liệu, kiểm tra đường dẫn, lệnh, liên kết và `git diff --check` trên file đã sửa. Không cần build sản phẩm.

### Simulator và lõi dùng chung

Chuẩn bị LVGL v9.5.0 và môi trường MuJoCo theo [Readme.md](Readme.md). Cần SDL2 và thư viện phát triển FFmpeg cho simulator. Chạy khối sau nếu sửa simulator macOS hoặc component dùng chung. Với component, chạy thêm build firmware ở phần dưới.

```sh
SIM=sim/macos_deskbot_sim/build
cmake -S sim/macos_deskbot_sim -B "$SIM" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "$SIM" -j4
"$SIM/deskbot_sim" --smoke-test
```

Giữ biến `SIM` trong cùng shell cho bảng sau. Kiểm tra cảnh báo với `-Wall -Wextra -Wpedantic`, xử lý cảnh báo mới và ghi rõ cảnh báo còn tồn tại. Smoke test phải qua các kiểm tra mắt, chạm, flush, motion, codec và audio.

| Thay đổi | Kiểm tra bổ sung |
| --- | --- |
| Motion, C ABI, MuJoCo | `./sim/mujoco_sim/run_mujoco.sh --verify` phải build lại thư viện trước khi nạp, không NaN, sai số từng trục ≤ 2°. Nếu sửa launcher, chạy trước `bash -n sim/mujoco_sim/run_mujoco.sh`. |
| Nhạc, dance, servo | Chạy `"$SIM/deskbot_music_test"` cho DSP và dance, `"$SIM/deskbot_servo_test"` cho choreography. Kiểm tra ưu tiên nghe, dừng và hồi phục. |
| Kịch bản, Studio, codec | `python3 tools/scenario_studio/codec.py --self-test` kiểm tra round-trip và CRC trong thư mục tạm. Xuất riêng bằng `--export-sd <thư-mục-mới>`, chạy `"$SIM/deskbot_sim" --verify-dbs <file.dbs>` cho từng cảnh thay đổi. Thử mở, lưu và preview khi sửa UI. |
| Library50, diễn xuất, autoplay | Theo phần sửa, chạy `python3 tools/asset_pipeline/verify_library50.py --native-eye-contract`, `"$SIM/deskbot_sim" --verify-acting` và `"$SIM/deskbot_autoplay_test"`. |
| Voice và media SD | Dùng `"$SIM/deskbot_voice_test" scenarios/dist/library50_voice_v5` với bundle voice v5 đã chuẩn bị. Dùng `"$SIM/deskbot_sim" --verify-sd-media <bundle-dir>` cho hình ảnh. Xem [hướng dẫn simulator](sim/macos_deskbot_sim/README.md) và [tích hợp voice](docs/voice-integration-implementation.md). |
| Pipeline asset | Cần FFmpeg và ffprobe. Chạy `./tools/asset_pipeline/build_sd_pack.sh self-test` và `(cd tools/asset_pipeline && uv run python -m unittest discover -s tests)`. Khi thay bundle, chạy `./tools/asset_pipeline/build_sd_pack.sh verify-bundle --bundle-dir <bundle-dir>` trên chính đầu ra cần giao. |

### Firmware, Cloud và app

- **Firmware và mọi component dùng chung** — Chạy `./firmware/build_deskbot.sh build size`. Wrapper dùng ESP-IDF v6.0.2 tại `~/esp/esp-idf-v6.0.2` hoặc `IDF_V6_PATH`. Giữ riêng SDK 5.x. Sửa `firmware/sdkconfig.defaults.deskbot` cho cấu hình dự án. Wrapper có thể tạo lại `sdkconfig`. Kiểm tra board `CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y`, phân vùng, kích thước app và RAM.
- **Kiểm tra firmware trên host** — Chạy trực tiếp script phù hợp trong `tools/firmware_checks/`, ví dụ `python3 tools/firmware_checks/test_verified_nvs.py`. Với SD OTA hoặc layout, chạy `python3 tools/firmware_checks/test_deskbot_sd.py` sau build chuẩn **đã ký**. Script đọc trực tiếp `build/sdcard/firmware/update.manifest` và `update.sig` cùng bản với binary. Cần C++17, pkg-config và libcrypto. Nếu thiếu gói đã ký, báo rõ bài này chưa chạy.
- **Cloud** — Dùng Node.js 26 theo [hướng dẫn Cloud](cloud/deskbot-cloud/README.md). Cài bằng `npm --prefix cloud/deskbot-cloud ci` khi cần. Chạy `npm --prefix cloud/deskbot-cloud run build` và `npm --prefix cloud/deskbot-cloud test`. Khi đổi đồng bộ cấu hình, chạy thêm `npm --prefix cloud/deskbot-cloud run test:runtime:config`. Lệnh `npm --prefix cloud/deskbot-cloud run preview` dùng dữ liệu giả lập. Xác minh riêng auth, WebSocket hoặc upload trên môi trường được phép nếu sửa luồng đó.
- **Nemo App** — Chạy `(cd app/nemo_app && flutter pub get && flutter analyze --no-fatal-infos && flutter test)` như CI. Kiểm tra hồi quy ở `test/` cho cách ly thiết bị, phục hồi WebSocket, phiên, quyền riêng tư và OTA. Nếu sửa native, build nền tảng tương ứng theo [.github/workflows](.github/workflows/) và thử tính năng trên thiết bị khi được phép.

## 5. Thao tác trên thiết bị và phát hành

1. **Xác định đích.** Đối chiếu ID robot, cổng USB, phiên bản đang chạy, layout, khe OTA và môi trường Cloud. Xác định phương án phục hồi. Không chọn bo hoặc điện thoại đầu tiên chỉ vì đang kết nối. Cấp khóa riêng qua USB theo [hướng dẫn provisioning](docs/fleet/provisioning.md).
2. **Kiểm tra gói.** Build chuẩn tạo `firmware/xiaozhi-esp32/build/xiaozhi.bin`, đóng `deskbot-sd.zip` và chạy `tools/fleet/check_release.py`. Build với thư mục riêng `-B` bỏ qua hai bước sau. Số build lấy từ `firmware/nemo-build-number` hoặc biến `NEMO_BUILD_NUMBER`. Chỉ tăng khi cần phát hành.
3. **Chọn đúng cách cập nhật.**
   - **USB** — Kiểm tra `build/flash_args` và [bảng phân vùng](firmware/xiaozhi-esp32/partitions/v2/deskbot-16m.csv). Khi chuyển layout, sao lưu và xác minh đủ 16 MiB ngoài Git trước khi nạp đầy đủ bằng `./firmware/build_deskbot.sh -p <port> flash`. Xem [quy trình chuyển layout](docs/deskbot-sd-ota.md). Tránh xóa Flash hoặc ghi riêng NVS và otadata.
   - **OTA** — Dùng build cao hơn, đúng board và layout hai khe 5,5 MiB. Khi thiếu `NEMO_RELEASE_KEY`, gói build chưa ký. Build chuẩn không có khóa còn xóa manifest và chữ ký cũ trong thư mục đóng gói. Giữ riêng bản phát hành cần bảo toàn. Với OTA qua SD, cần đủ `firmware/update.bin`, `update.manifest` và `update.sig` cùng bản trong thư mục firmware trên thẻ. Kiểm tra theo [checklist OTA](docs/fleet/nemo-ota-physical-checklist.md). Giới hạn triển khai theo danh sách thiết bị đã được phép.
   - **Tài nguyên SD** — Sao lưu file bị thay, kiểm tra dung lượng, manifest và hash sau ghi theo [quy trình cập nhật SD](docs/sd-in-place-deployment-plan.md). Tách cập nhật tài nguyên khỏi cập nhật firmware.
4. **Nghiệm thu.** Tránh mở serial gây reset khi ảnh mới đang chờ xác nhận. Với OTA, kiểm tra trạng thái `VALID`, build thực sau reboot, kết nối lại và dữ liệu ghép đôi, lịch, hiệu chuẩn. Nếu rollback hoặc lỗi cơ khí, dừng mở rộng triển khai. Kiểm tra log 115200 baud, brownout, panic, boot loop, heap, màn hình, cảm ứng, từ khóa Nemo (MultiNet6), hội thoại hai chiều, servo và Cloud theo phạm vi.
5. **Cài app khi được yêu cầu.** Đối chiếu `flutter devices` với máy đích. Từ `app/nemo_app/`, dùng `flutter run --release -d <device-id>` với môi trường ký phù hợp. Kiểm tra mở lại app, kết nối và đúng robot. Bản iOS CI dùng `--no-codesign`, cần ký trước khi cài lên máy thật.

## 6. Git và bàn giao

- Xem lại diff theo đường dẫn, kiểm tra cả file mới cần cho checkout sạch. Khi được yêu cầu commit, stage đúng phần việc, kể cả khi cùng file có thay đổi từ trước. Kiểm tra `git diff --cached` và `git diff --cached --check`. Mỗi commit có một mục tiêu. Trước khi push, xác nhận nhánh, remote và điều kiện kích hoạt CI trong workflow.
- Dùng `<type>(<scope>): <mô tả>`, tiêu đề tối đa 72 ký tự. Chọn `feat`, `fix`, `refactor`, `perf`, `test`, `docs`, `build`, `ci` hoặc `chore` và phạm vi tương ứng, ví dụ `fix(app): isolate OTA progress by device`.
- Loại khỏi Git các thư mục build, `managed_components/`, `third_party/lvgl/`, `.venv/`, `assets/raw_parts/`, `.cache/`, `node_modules/`, `.wrangler/`, `scenarios/dist/`, `sdkconfig`, `sdkconfig.old` và `.DS_Store`. Không đưa khóa ký, token, thông tin Wi-Fi, MAC thật, bản sao Flash/NVS, log riêng tư vào Git hoặc báo cáo công khai.
- Khi bàn giao, nêu thay đổi, phép thử đã chạy và kết quả, phần chưa xác minh cùng lý do, rủi ro còn lại. Phân biệt kết quả host, build, thiết bị thật và dịch vụ đã triển khai. Nếu có phát hành, ghi phiên bản, hash, đích và trạng thái sau cập nhật. Cập nhật tài liệu liên quan khi đổi kiến trúc, pinout, giao thức hoặc cách chạy.
