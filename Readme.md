<div align="center">

# Nemo · Deskbot-2

### Robot để bàn biết lắng nghe, biểu cảm và chuyển động theo nhạc

**XiaoZhi · AMOLED 466 × 466 · Nemo App · Deskbot Studio · MuJoCo 3D**

![ESP32-S3](https://img.shields.io/badge/Target-ESP32--S3-E7352C?style=flat-square)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-6.0.2-E7352C?style=flat-square)
![LVGL](https://img.shields.io/badge/LVGL-9.5.0-00AE42?style=flat-square)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square)
![MuJoCo](https://img.shields.io/badge/MuJoCo-4.1.0-6464FF?style=flat-square)

**[Tính năng](#features) · [Bắt đầu](#quick-start) · [Firmware](#firmware) · [Nemo App](#nemo-app) · [Kiến trúc](#architecture) · [Phần cứng](#hardware) · [Kiểm thử](#testing) · [Tài liệu](#documentation)**

<p>
  <img src="cloud/deskbot-cloud/public/assets/deskbot/img_7437.webp" width="30%" alt="Nemo nhìn nghiêng, đầu ngẩng lên trên đế trắng" />
  <img src="cloud/deskbot-cloud/public/assets/deskbot/img_7439.webp" width="30%" alt="Nemo nhìn thẳng với đôi mắt hồng trên màn hình tròn" />
  <img src="cloud/deskbot-cloud/public/assets/deskbot/img_7442.webp" width="30%" alt="Nemo biểu cảm trên bàn làm việc" />
</p>

*Ảnh chụp Nemo thật · [Xem bộ 12 ảnh](cloud/deskbot-cloud/public/assets/deskbot/)*

</div>

---

## Tổng quan

**Nemo** là robot của dự án **Deskbot-2**. Robot kết hợp nền hội thoại [XiaoZhi ESP32](https://github.com/78/xiaozhi-esp32) với mắt procedural trên màn hình AMOLED tròn và cổ pan/tilt dùng hai servo MG90S. Mã mắt, chuyển động, âm thanh và kịch bản được dùng chung giữa firmware ESP32-S3 và simulator macOS để thử hành vi trước khi nạp thiết bị.

Dự án có **LVGL Studio**, mô phỏng cơ khí **MuJoCo**, bộ phân tích nhạc và chuyển động theo beat, công cụ biên tập timeline cùng pipeline đóng gói tài nguyên microSD. Thư mục `cloud/` chứa dashboard và dịch vụ Cloudflare điều khiển thiết bị, truyền file SD. Hội thoại AI và dịch vụ cloud cần được cấu hình riêng.

<a id="features"></a>

## 🌟 Tính năng

| Khả năng | Thành phần hiện có | Cách kiểm chứng / giới hạn |
| :--- | :--- | :--- |
| **Hội thoại AI** | XiaoZhi v2.6.0, wake word, AEC và công cụ MCP của board Deskbot | Cần Wi-Fi, server AI, kích hoạt thiết bị và thử mic/loa thật |
| **Mắt biểu cảm** | LVGL 9.5, 21 biểu cảm XiaoZhi, spring eyes, theme và blink | Simulator kiểm tra biểu cảm, sự kiện click và căn vùng flush 2 px |
| **Cổ hai trục** | Giới hạn góc mềm, nội suy minimum-jerk, calibration có CRC32 | MuJoCo dùng MotionEngine C++ qua C ABI; cần hiệu chỉnh servo và kiểm tra cơ khí thật |
| **Quiet-Listen** | Ngắt PWM khi đầu ổn định trong trạng thái nghe | Có kiểm thử trên host; độ giữ đầu và tiếng ồn cần đo trên robot |
| **Âm thanh biểu cảm** | Sound bank, tổng hợp DSP, phân xử cue và timeline audio | Smoke test kiểm tra CRC, cue và hành vi ưu tiên |
| **Music & Dance** | Phân tích tempo/beat, phân loại vibe, điều phối nhảy và giảm tải nhiệt theo logic | Bộ kiểm thử DSP/dance riêng; chất lượng thu âm thực phụ thuộc môi trường |
| **Scenario Studio** | Web UI cục bộ, JSON timeline, codec `.dbs`, preview qua UDP | Tạo kịch bản phối hợp mắt, motion, audio và đạo cụ |
| **microSD assets** | Chuẩn hóa Opus/GIF/sprite, tạo manifest và bundle | Self-test và trình kiểm tra bundle; cần FFmpeg/ffprobe |
| **Nemo App** | Flutter cho iOS và Android, ghép thiết bị, điều khiển và theo dõi OTA | Có thể chạy widget test cục bộ. Ghép đôi và BLE cần thiết bị phù hợp |
| **Cloud dashboard** | Worker, Durable Object, WebSocket và R2 staging | Cần cấu hình tài khoản, xác thực và thử đầu-cuối với thiết bị |

<a id="quick-start"></a>

## 🚀 Bắt đầu trên macOS

### 1. Tải mã nguồn và chuẩn bị công cụ

```sh
git clone --branch feat/cloud-studio-preview https://github.com/Hdchipeo/deskbot.git
cd deskbot
brew install cmake sdl2 uv ffmpeg pkg-config opus

# LVGL của simulator được tải riêng và không nằm trong Git của dự án.
git clone --branch v9.5.0 --depth 1 https://github.com/lvgl/lvgl.git sim/macos_deskbot_sim/third_party/lvgl

# Môi trường Python riêng; dùng phiên bản đã khóa trong uv.lock.
uv sync --project sim/mujoco_sim --python 3.12 --locked
uv sync --project tools/asset_pipeline --python 3.12 --locked
```

Firmware XiaoZhi cùng board Deskbot được lưu như một **snapshot mã nguồn** trong repo, gồm các thay đổi tích hợp của dự án. Không cần clone lại upstream hoặc khởi tạo submodule. `build/`, SDK tải về, `.venv` và cấu hình chứa thông tin riêng không được đưa vào Git.

### 2. Build và chạy LVGL Studio

```sh
cmake -S sim/macos_deskbot_sim -B sim/macos_deskbot_sim/build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build sim/macos_deskbot_sim/build --parallel
./sim/macos_deskbot_sim/build/deskbot_sim
```

Studio gồm màn hình tròn **466 × 466**, góc nhìn cơ khí 2.5D và bảng điều khiển biểu cảm, trạng thái, scenario, âm thanh và nhạc. Chuyển động được gửi tới MuJoCo ở **50 Hz** qua UDP `127.0.0.1:19876`.

### 3. Mở mô phỏng 3D

<img src="sim/mujoco_sim/assets/deskbot2_mujoco_preview.png" alt="Mô hình Deskbot-2 trong MuJoCo, dựng từ CAD cơ khí" width="640" />

*Preview mô phỏng cơ khí; kết quả mô phỏng không thay thế kiểm thử robot thật.*

```sh
# Chạy đồng thời LVGL Studio và MuJoCo.
./sim/run_all.sh

# Hoặc mở riêng viewer / demo chuyển động.
./sim/mujoco_sim/run_mujoco.sh
./sim/mujoco_sim/run_mujoco.sh --demo

# Kiểm tra vật lý không cần mở viewer.
./sim/mujoco_sim/run_mujoco.sh --verify
```

Launcher MuJoCo luôn gọi CMake configure/build cho `deskbot_motion_c` trước khi nạp thư viện. CMake biên dịch lại phần đã thay đổi; lỗi build sẽ dừng script để tránh kiểm thử bằng thư viện cũ. Viewer tương tác trên macOS dùng `mjpython` để đáp ứng yêu cầu luồng chính Cocoa.

Mesh và MJCF đã có trong repo nên không cần giải nén CAD để chạy mô phỏng. Nếu cần kiểm tra hoặc xuất lại hình học:

```sh
gzip -dk '3D model/DeskBot-2.iges.gz'
```

File CAD gốc được lưu bằng gzip không mất dữ liệu vì bản giải nén khoảng **140 MB**, vượt giới hạn file Git thông thường trên GitHub. Giữ file `.iges` ở chế độ chỉ đọc; các script chuyển đổi nằm trong `sim/mujoco_sim/scripts/`.

<a id="firmware"></a>

## 🔌 Build và nạp firmware

Chuẩn bị **ESP-IDF v6.0.2** trong `~/esp/esp-idf-v6.0.2` cùng toolchain ESP32-S3 theo [hướng dẫn ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/). Giữ cài đặt này riêng với SDK của các dự án khác. Nếu cài ở vị trí khác, đặt `IDF_V6_PATH` khi gọi script.

```sh
# Chạy từ thư mục gốc dự án.
./firmware/build_deskbot.sh build

# Chỉ nạp sau khi xác minh bo, sao lưu và đối chiếu layout theo hướng dẫn bên dưới.
./firmware/build_deskbot.sh -p /dev/cu.YOUR_ESP32_PORT flash

# Ví dụ dùng đường dẫn SDK riêng.
IDF_V6_PATH="$HOME/esp/esp-idf-v6.0.2" ./firmware/build_deskbot.sh build
```

Script nạp môi trường IDF riêng, áp dụng `firmware/sdkconfig.defaults.deskbot`, kiểm tra board **`WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT`** và cấu hình lại khi cần. Không dùng một lệnh `idf.py build` độc lập làm cổng kiểm thử Deskbot nếu chưa xác nhận board và defaults. Binary ứng dụng nằm tại `firmware/xiaozhi-esp32/build/xiaozhi.bin`.

Sau khi nạp, thiết lập Wi-Fi và kích hoạt theo luồng XiaoZhi/server đang dùng. Ngôn ngữ ASR/TTS, model AI và endpoint hội thoại được cấu hình phía dịch vụ tương ứng. Repo không đóng gói một server hội thoại AI hoàn chỉnh.

**[Chuyển bảng phân vùng và cập nhật firmware qua microSD](docs/deskbot-sd-ota.md)**. Deskbot dùng hai khe OTA 5,5 MiB. Khi chuyển từ bảng cũ, sao lưu Flash và nạp đầy đủ qua USB lần đầu. Bản build tạo thêm `build/deskbot-sd.zip` cho thẻ. Font cơ bản và MultiNet vẫn nằm trong Flash.

**Gói mặc định chưa ký** nếu thiếu `NEMO_RELEASE_KEY`. Để OTA, cần build cao hơn và bộ `update.bin`, `update.manifest`, `update.sig` khớp nhau. Giữ khóa riêng ngoài Git. Xem [checklist OTA](docs/fleet/nemo-ota-physical-checklist.md) trước khi thử trên bo. Tránh mở lại cổng serial trong lúc chờ xác nhận ảnh mới vì có thể làm bo reset.

## 🎬 Scenario Studio và tài nguyên SD

```sh
# Mở trình biên tập; chạy LVGL Studio để nhận preview.
./tools/scenario_studio/run_studio.sh

# Kiểm tra codec JSON ↔ .dbs và xuất bundle thử.
python3 tools/scenario_studio/codec.py --self-test

# Kiểm tra pipeline audio/GIF/sprite bằng dữ liệu tổng hợp.
./tools/asset_pipeline/build_sd_pack.sh self-test

# Trên checkout mới, sinh âm thanh trước để các cảnh tìm được SFX.
./tools/asset_pipeline/build_sd_pack.sh generate-audio-lib
./tools/asset_pipeline/build_sd_pack.sh build-bundle
./tools/asset_pipeline/build_sd_pack.sh verify-bundle
```

Web Studio mặc định tại `http://127.0.0.1:19880`, gửi lệnh preview qua UDP `19877`. Biến `STUDIO_PORT` đổi cổng HTTP; `--no-open` tắt tự mở trình duyệt. JSON nguồn nằm trong `scenarios/`; file sinh ra và bundle mặc định nằm trong `scenarios/dist/`.

Self-test Python kiểm tra đệ quy JSON trong `scenarios/` và xuất dữ liệu thử vào thư mục tạm. Bundle có tham chiếu media/audio riêng phải được cung cấp assets tương ứng; trình kiểm tra đối chiếu trực tiếp các tham chiếu trong `.dbs` với file hiện có. Studio web giữ đường dẫn thư mục con khi mở và lưu kịch bản.

### Thử một kịch bản

Mở tab **2. Built-in** trong simulator để xem 50 cảnh và dùng **Stop** để dừng. Thư viện gồm 40 cảnh chọn lọc và 10 cảnh diễn xuất dài. Cảnh dùng chung mắt, 12 tư thế tay, đạo cụ và chuyển động cổ. [Danh sách cảnh](docs/library50-selection.csv) và [ma trận servo](docs/servo-scenario-matrix.csv) cho biết từng cảnh sử dụng chuyển động nào.

Tab **4. SD Bundle** duyệt file `.dbs`, GIF, PNG và BIN. Bundle cơ bản tạo ở trên nằm tại `scenarios/dist/library50`. Chạy `./sim/macos_deskbot_sim/run.sh --sd-root scenarios/dist/library50` để mở riêng. Simulator mặc định tìm **Voice v5** tại `scenarios/dist/library50_voice_v5`. Xem [hướng dẫn simulator](sim/macos_deskbot_sim/README.md).

<details>
<summary>Dựng Voice v5 và kiểm tra 88 đoạn thoại</summary>

Các bản ghi âm nguồn, bản WAV gốc và bundle đã xuất được lưu riêng. Để tái tạo voice, cần bộ thu âm khớp [kịch bản thoại](assets/voice/deskbabble_v1/voice-scripts.json) trong `assets/voice/minion/`. Chạy sau khi tạo bundle cơ bản, trên checkout riêng vì bước đóng gói sinh lại registry C++ và catalog. Chọn thư mục đầu ra chưa tồn tại.

```sh
python3 tools/asset_pipeline/audit_voice_downloads.py assets/voice/minion
uv run --project tools/asset_pipeline python tools/asset_pipeline/prepare_voice_pack.py
uv run --project tools/asset_pipeline python -m deskbot_assets.library50 --base scenarios/dist/library50 --out-dir scenarios/dist/library50_voice_v5
cmake --build sim/macos_deskbot_sim/build --parallel
python3 tools/asset_pipeline/verify_library50.py --native-eye-contract
./sim/macos_deskbot_sim/build/deskbot_voice_test scenarios/dist/library50_voice_v5
./tools/asset_pipeline/run_voice_preview.sh eureka_idea__v1
```

Khi đổi âm thanh hoặc quỹ đạo, build lại firmware và simulator cùng registry. Đọc [báo cáo voice](docs/voice-integration-implementation.md) để phân biệt kiểm tra giải mã với nghiệm thu loa, micro và độ trễ thực tế.

</details>

<details>
<summary>Các bản thử đồ họa, diễn xuất và servo</summary>

- `./tools/asset_pipeline/run_story_preview.sh story_coding_rescue` mở một trong 10 câu chuyện neon. Lần chạy đầu cần tải thêm media. Các bản thử story được dựng riêng với thư viện 50 cảnh.
- `./tools/asset_pipeline/run_acting_preview.sh act_breakfast` mở cảnh ăn sáng. Dùng `./tools/asset_pipeline/run_servo_preview.sh celebrate_win__v1` để xem chuyển động cổ. Chuẩn bị bundle Voice v5 và đóng Studio cũ trước khi mở.
- 223 bản gốc được lưu trong [kho lưu trữ Library50](archive/library50-originals/). Công cụ kiểm tra dùng hash để đối chiếu nguồn. Xem [ánh xạ tên cũ](scenarios/library50-aliases.json) trước khi đổi ID.

</details>

<a id="nemo-app"></a>

## 📱 Nemo App

[Ứng dụng Flutter](app/nemo_app/) kết nối từng robot với tài khoản Nemo. Kiểm tra trên máy phát triển đã cài Flutter bằng các lệnh sau.

```sh
cd app/nemo_app
flutter pub get
flutter analyze --no-fatal-infos
flutter test
cd ../..
```

Xem [workflow Android](.github/workflows/build-nemo-android.yml) và [workflow iOS](.github/workflows/build-nemo-ios.yml) để build theo nền tảng. Bản iOS CI cần được ký trước khi cài lên thiết bị.

## ☁️ Cloud dashboard

Dùng Node.js 26 để chạy [Deskbot Studio](cloud/deskbot-cloud/README.md) với dữ liệu minh họa tại [localhost](http://127.0.0.1:19881). Preview chạy trên máy và không gửi lệnh tới robot.

`cloud/deskbot-cloud` chứa dashboard HTML, Cloudflare Worker, Durable Object quản lý phiên và R2 staging cho file SD. WebSocket nối dashboard với firmware; dịch vụ hỗ trợ xác thực thiết bị và phiên người dùng.

```sh
# Chạy từ gốc repo.
npm --prefix cloud/deskbot-cloud ci
npm --prefix cloud/deskbot-cloud run build
npm --prefix cloud/deskbot-cloud test
npm --prefix cloud/deskbot-cloud run preview
```

Lệnh build đồng bộ `public/index.html` sang module dashboard và kiểm tra cú pháp Worker. Để chạy dịch vụ riêng, cấu hình domain, D1, Durable Object, R2 và thông tin xác thực theo `wrangler.jsonc` và phần đọc biến môi trường trong Worker. Đăng ký từng bo trong D1 và cấp khóa qua USB theo [hướng dẫn P0 và P1](docs/fleet/provisioning.md). Firmware dùng chung không nhận khóa qua header, SD hoặc MCP.

<a id="architecture"></a>

## 🧩 Kiến trúc

```mermaid
flowchart LR
    AI["Server hội thoại AI"] <--> FW["XiaoZhi · Board Deskbot"]
    Shared["C++17 shared components"] --> FW
    Shared --> Studio["macOS · LVGL + SDL2"]
    Shared --> Native["MotionEngine · C ABI"]
    Native --> Physics["MuJoCo 3D"]
    Studio -->|"UDP 19876 · 50 Hz"| Physics
    Editor["Scenario Studio"] -->|"UDP 19877"| Studio
    JSON["Scenario JSON + media"] --> Pack["Asset pipeline"]
    Pack --> SD["microSD bundle"]
    SD --> FW
    Dashboard["Cloud dashboard"] <--> Worker["Worker · Durable Object · D1 · R2"]
    App["Nemo App · Flutter"] <--> Worker
    Worker <-->|"WebSocket / truyền file SD"| FW
```

| Module | Trách nhiệm |
| :--- | :--- |
| `deskbot_eyes` | Renderer mắt, biểu cảm, theme, blink và trạng thái UI |
| `deskbot_motion` | Quỹ đạo hai trục, giới hạn vận tốc/gia tốc, calibration và servo HAL |
| `deskbot_audio` | Sound bank, DSP, tổng hợp và phân xử âm thanh biểu cảm |
| `deskbot_music` | FFT/onset, tempo/beat, meter/vibe và dance engine |
| `deskbot_imu` | Tư thế, chuyển động và phát hiện bất thường |
| `deskbot_wifi_ui` | Bàn phím tròn, kết nối Wi-Fi và giao diện IMU |
| `deskbot_scenarios` | Codec `.dbs`, timeline phối hợp mắt/motion/audio và idle director |

Shared components có nhánh CMake cho host và ESP-IDF. Chi tiết phần cứng nằm trong board Deskbot; SDL và môi trường simulator nằm trong `sim/`. Các thao tác LVGL từ task firmware khác cần khóa hiển thị theo [Agent.md](Agent.md).

<a id="hardware"></a>

## 🔧 Phần cứng mục tiêu

| Thành phần | Cấu hình dự án |
| :--- | :--- |
| **Board** | Waveshare ESP32-S3-Touch-AMOLED-1.75 / 1.75-B bản chuẩn |
| **MCU / bộ nhớ** | ESP32-S3, flash 16 MB, PSRAM 8 MB |
| **Hiển thị / touch** | AMOLED tròn 466 × 466, CO5300 QSPI, CST9217 |
| **Âm thanh** | ES8311 + NS4150B, ES7210, I2S 24 kHz |
| **Pan / tilt** | Hai MG90S, GPIO16 / GPIO17, PWM 50 Hz |
| **Giới hạn góc mặc định** | Pan −65° đến +65°; tilt −20° đến +30° |
| **microSD** | SDMMC 1-bit: CMD=1, CLK=2, D0=3, D3/CS=41 giữ mức cao trước khi mount |
| **Cơ khí** | CAD IGES, các chi tiết in 3D `.3mf`, mesh MuJoCo |

Nguồn định nghĩa chân là [config.h của board Deskbot](firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/config.h). Cấp nguồn servo 5 V riêng và nối chung GND theo quy định điện học trong [Agent.md](Agent.md); không cấp servo từ chân 3V3. Pinout này chỉ áp dụng cho bản board mục tiêu đã nêu.

<a id="testing"></a>

## 🧪 Kiểm thử

```sh
# Sau bước cấu hình CMake ở trên.
cmake --build sim/macos_deskbot_sim/build --parallel
./sim/macos_deskbot_sim/build/deskbot_sim --smoke-test
./sim/macos_deskbot_sim/build/deskbot_music_test
./sim/macos_deskbot_sim/build/deskbot_servo_test
./sim/macos_deskbot_sim/build/deskbot_autoplay_test
./sim/macos_deskbot_sim/build/deskbot_sim --verify-acting

# Launcher luôn cập nhật thư viện motion trước khi verify.
bash -n sim/mujoco_sim/run_mujoco.sh
./sim/mujoco_sim/run_mujoco.sh --verify

python3 tools/scenario_studio/codec.py --self-test
./tools/asset_pipeline/build_sd_pack.sh self-test
(cd tools/asset_pipeline && uv run python -m unittest discover -s tests)
python3 tools/fleet/test_provision.py
npm --prefix cloud/deskbot-cloud ci
npm --prefix cloud/deskbot-cloud run build
npm --prefix cloud/deskbot-cloud test
./firmware/build_deskbot.sh build
```

Smoke test bao phủ CRC32, sự kiện click, biểu cảm, giới hạn chuyển động, Quiet-Listen, căn flush CO5300, codec/scenario và âm thanh. `deskbot_music_test` kiểm tra DSP, tempo/beat, chống kích hoạt giả, dance và ưu tiên nghe. MuJoCo kiểm tra trạng thái không NaN và sai số bám mục tiêu mỗi trục **≤ 2°**.

Các lệnh là cổng kiểm thử cần chạy theo phạm vi thay đổi, không phải chứng nhận mọi tính năng đã qua thử nghiệm phần cứng. Nạp thiết bị vẫn cần kiểm tra nguồn/brownout, heap/stack, touch, wake word, thu/phát âm thanh, servo và chạy dài. Ma trận chi tiết nằm trong [Agent.md](Agent.md).

| Công việc | Công cụ | Điều kiện |
| --- | --- | --- |
| Kiểm tra firmware trên máy | [Bộ test host](tools/firmware_checks/) | Chạy từng script bằng Python. Kiểm tra OTA cần bản build đã ký. Kiểm tra Opus cần `pkg-config` tìm thấy `opus` và thư mục có 88 file OGG |
| Kiểm tra cấp khóa | [test_provision.py](tools/fleet/test_provision.py) | Dùng SQLite trong bộ nhớ và migration D1, không chạm thiết bị |
| Tạo font tiếng Việt cho SD | [build_vi_fonts.py](tools/font_pack/build_vi_fonts.py) | Cần Node.js, Git và mạng. Font được tạo tại `assets/sd_fonts/`. Xem [giấy phép Noto Sans](tools/font_pack/NotoSans-OFL.txt) |
| Kiểm tra cấu hình dashboard | `npm --prefix cloud/deskbot-cloud run test:runtime:config` | Wrangler chạy cục bộ với thiết bị giả lập. Lần đầu cần tải phụ thuộc |

### Vận hành nhiều robot

- [Cấp khóa qua USB](docs/fleet/provisioning.md) theo từng thiết bị. Giữ khóa, bản sao Flash và cấu hình riêng ngoài repo.
- [Kiểm tra gói OTA](tools/fleet/publish_nemo_ota.py) cần Python có `cryptography`. Mặc định script chỉ xác minh chữ ký và danh sách máy đích. Cờ `--apply` ghi lên R2 và D1.
- Các script `check_fleet.mjs`, `inspect_fleet.mjs`, `soak_fleet.mjs`, `check_staging_scope.mjs` và `enroll_hub.mjs` trong [thư mục Cloud](cloud/deskbot-cloud/scripts/) dùng dịch vụ thật hoặc dữ liệu cấp phát. Chỉ chạy theo phạm vi được phép sau khi đối chiếu tài khoản và thiết bị.

## 📂 Cấu trúc dự án

```text
deskbot/
├── Agent.md                  # Chuẩn làm việc và ma trận kiểm thử
├── Readme.md                 # Thiết lập và sử dụng
├── 3D model/                 # CAD .iges.gz và các chi tiết .3mf
├── app/nemo_app/             # Ứng dụng Flutter
├── components/               # Lõi C++ dùng chung giữa simulator và firmware
├── sim/
│   ├── macos_deskbot_sim/     # LVGL/SDL2 Studio, smoke test, DSP test
│   ├── mujoco_sim/            # Vật lý 3D, mesh/MJCF, Python + uv.lock
│   └── run_all.sh            # Khởi chạy hai simulator
├── firmware/
│   ├── build_deskbot.sh       # Build/nạp đúng IDF và board
│   ├── sdkconfig.defaults.deskbot
│   └── xiaozhi-esp32/         # Snapshot upstream và board Deskbot
├── scenarios/                # Thư viện JSON nguồn
├── tools/
│   ├── scenario_studio/      # Web editor và codec Python
│   ├── asset_pipeline/       # Xử lý media và đóng gói SD
│   ├── firmware_checks/      # Kiểm thử firmware trên host
│   ├── fleet/                # Cấp khóa và kiểm tra gói phát hành
│   └── font_pack/            # Tạo font cho thẻ SD
└── cloud/deskbot-cloud/       # Dashboard, Worker và cấu hình Cloudflare
```

<a id="documentation"></a>

## 📚 Tài liệu và nguồn tham khảo

| Tài liệu | Nội dung |
| :--- | :--- |
| [Agent.md](Agent.md) | Baseline, kiến trúc, quy tắc chỉnh sửa và verification gates |
| [Board Deskbot](firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/) | Pinout, khởi tạo và tích hợp phần cứng |
| [XiaoZhi README](firmware/xiaozhi-esp32/README.md) | Nền firmware hội thoại và hướng dẫn upstream |
| [Cloud source](cloud/deskbot-cloud/) | Worker, dashboard và cấu hình dịch vụ |
| [Nạp bundle khi SD nằm trong robot](docs/sd-in-place-deployment-plan.md) | CLI staging/apply/resume, sao lưu và xác minh hash; phân biệt USB flash với truyền file SD |
| [Kiểm thử autoplay](sim/macos_deskbot_sim/src/deskbot_autoplay_test.cpp) | Kiểm tra lịch sử, chọn ngẫu nhiên theo nhóm và điều kiện phát cảnh |
| [Asset pipeline CLI](tools/asset_pipeline/deskbot_assets/cli.py) | Các lệnh chuyển đổi, sinh thư viện và kiểm tra bundle |

Firmware lấy từ [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32), tag **v2.6.0**, commit `4de00aed740595a8713b01f8332b9b2cf30685bc`, cùng các thay đổi tích hợp Deskbot. Giữ nguyên [giấy phép upstream](firmware/xiaozhi-esp32/LICENSE); LVGL, MuJoCo và các dependency áp dụng giấy phép tương ứng. Dự án chưa khai báo giấy phép riêng cho phần mã Deskbot bổ sung.
