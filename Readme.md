<div align="center">

# 🤖 Deskbot-2

### Robot trợ lý AI để bàn với mắt biểu cảm và chuyển động hai trục

**XiaoZhi · AMOLED 466 × 466 · LVGL Studio · MuJoCo 3D · Music & Dance · Scenario Studio**

![ESP32-S3](https://img.shields.io/badge/Target-ESP32--S3-E7352C?style=flat-square)
![ESP-IDF](https://img.shields.io/badge/ESP--IDF-6.0.2-E7352C?style=flat-square)
![LVGL](https://img.shields.io/badge/LVGL-9.5.0-00AE42?style=flat-square)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square)
![MuJoCo](https://img.shields.io/badge/MuJoCo-4.1.0-6464FF?style=flat-square)

**[Tính năng](#features) · [Bắt đầu](#quick-start) · [Firmware](#firmware) · [Kiến trúc](#architecture) · [Phần cứng](#hardware) · [Kiểm thử](#testing) · [Tài liệu](#documentation)**

<img src="sim/mujoco_sim/assets/deskbot2_mujoco_preview.png" alt="Mô hình Deskbot-2 trong MuJoCo, dựng từ CAD cơ khí" width="640" />

*Preview mô phỏng cơ khí; kết quả mô phỏng không thay thế kiểm thử robot thật.*

</div>

---

## Tổng quan

**Deskbot-2** kết hợp nền hội thoại [XiaoZhi ESP32](https://github.com/78/xiaozhi-esp32) với mắt procedural trên màn hình AMOLED tròn và cổ pan/tilt dùng hai servo MG90S. Mã mắt, chuyển động, âm thanh và kịch bản được dùng chung giữa firmware ESP32-S3 và simulator macOS để thử hành vi trước khi nạp thiết bị.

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
| **Cloud dashboard** | Worker, Durable Object, WebSocket và R2 staging | Cần cấu hình tài khoản, xác thực và thử đầu-cuối với thiết bị |

<a id="quick-start"></a>

## 🚀 Bắt đầu trên macOS

### 1. Tải mã nguồn và chuẩn bị công cụ

```sh
git clone https://github.com/Hdchipeo/deskbot.git
cd deskbot
brew install cmake sdl2 uv ffmpeg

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

# Thay cổng serial bằng cổng thật của board.
./firmware/build_deskbot.sh -p /dev/cu.YOUR_ESP32_PORT flash monitor

# Ví dụ dùng đường dẫn SDK riêng.
IDF_V6_PATH="$HOME/esp/esp-idf-v6.0.2" ./firmware/build_deskbot.sh build
```

Script nạp môi trường IDF riêng, áp dụng `firmware/sdkconfig.defaults.deskbot`, kiểm tra board **`WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT`** và cấu hình lại khi cần. Không dùng một lệnh `idf.py build` độc lập làm cổng kiểm thử Deskbot nếu chưa xác nhận board và defaults. Binary ứng dụng nằm tại `firmware/xiaozhi-esp32/build/xiaozhi.bin`.

Sau khi nạp, thiết lập Wi-Fi và kích hoạt theo luồng XiaoZhi/server đang dùng. Ngôn ngữ ASR/TTS, model AI và endpoint hội thoại được cấu hình phía dịch vụ tương ứng. Repo không đóng gói một server hội thoại AI hoàn chỉnh.

## 🎬 Scenario Studio và tài nguyên SD

```sh
# Mở trình biên tập; chạy LVGL Studio để nhận preview.
./tools/scenario_studio/run_studio.sh

# Kiểm tra codec JSON ↔ .dbs và xuất bundle thử.
python3 tools/scenario_studio/codec.py --self-test

# Kiểm tra pipeline audio/GIF/sprite bằng dữ liệu tổng hợp.
./tools/asset_pipeline/build_sd_pack.sh self-test

# Đóng gói các kịch bản nguồn rồi kiểm tra bundle đã tạo.
./tools/asset_pipeline/build_sd_pack.sh build-bundle
./tools/asset_pipeline/build_sd_pack.sh verify-bundle
```

Web Studio mặc định tại `http://127.0.0.1:19880`, gửi lệnh preview qua UDP `19877`. Biến `STUDIO_PORT` đổi cổng HTTP; `--no-open` tắt tự mở trình duyệt. JSON nguồn nằm trong `scenarios/`; file sinh ra và bundle mặc định nằm trong `scenarios/dist/`.

Self-test Python hiện kiểm tra JSON ở cấp gốc `scenarios/`. Khi sửa kịch bản trong thư mục con, cần encode file đó và kiểm tra thêm bằng `deskbot_sim --verify-dbs <file.dbs>`. Bundle có tham chiếu media/audio riêng phải được cung cấp assets tương ứng; không coi thiếu tham chiếu là bundle hoàn chỉnh.

## ☁️ Cloud dashboard

`cloud/deskbot-cloud` chứa dashboard HTML, Cloudflare Worker, Durable Object quản lý phiên và R2 staging cho file SD. WebSocket nối dashboard với firmware; dịch vụ hỗ trợ xác thực thiết bị và phiên người dùng.

```sh
# Cần Node.js và npm; bước này không triển khai dịch vụ.
npm --prefix cloud/deskbot-cloud run build
```

Lệnh trên đồng bộ `public/index.html` sang module dashboard và kiểm tra cú pháp Worker. Để chạy dịch vụ riêng, cấu hình domain, Durable Object, R2 và thông tin xác thực theo `wrangler.jsonc` và phần đọc biến môi trường trong Worker. Thiết lập bí mật qua môi trường cục bộ/Cloudflare Secrets; cấu hình thiết bị riêng ở header `deskbot_cloud_local.h` bị Git bỏ qua. Repo không kèm thông tin đăng nhập.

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
    Dashboard["Cloud dashboard"] <--> Worker["Worker · Durable Object · R2"]
    Worker <-->|"WebSocket / truyền file SD"| FW
```

| Module | Trách nhiệm |
| :--- | :--- |
| `deskbot_eyes` | Renderer mắt, biểu cảm, theme, blink và trạng thái UI |
| `deskbot_motion` | Quỹ đạo hai trục, giới hạn vận tốc/gia tốc, calibration và servo HAL |
| `deskbot_audio` | Sound bank, DSP, tổng hợp và phân xử âm thanh biểu cảm |
| `deskbot_music` | FFT/onset, tempo/beat, meter/vibe và dance engine |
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
| **microSD** | SDMMC 1-bit: CMD=1, CLK=2, D0=3 |
| **Cơ khí** | CAD IGES, các chi tiết in 3D `.3mf`, mesh MuJoCo |

Nguồn định nghĩa chân là [config.h của board Deskbot](firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/config.h). Cấp nguồn servo 5 V riêng và nối chung GND theo quy định điện học trong [Agent.md](Agent.md); không cấp servo từ chân 3V3. Pinout này chỉ áp dụng cho bản board mục tiêu đã nêu.

<a id="testing"></a>

## 🧪 Kiểm thử

```sh
# Sau bước cấu hình CMake ở trên.
cmake --build sim/macos_deskbot_sim/build --parallel
./sim/macos_deskbot_sim/build/deskbot_sim --smoke-test
./sim/macos_deskbot_sim/build/deskbot_music_test

# Launcher luôn cập nhật thư viện motion trước khi verify.
bash -n sim/mujoco_sim/run_mujoco.sh
./sim/mujoco_sim/run_mujoco.sh --verify

python3 tools/scenario_studio/codec.py --self-test
./tools/asset_pipeline/build_sd_pack.sh self-test
npm --prefix cloud/deskbot-cloud run build
./firmware/build_deskbot.sh build
```

Smoke test bao phủ CRC32, sự kiện click, biểu cảm, giới hạn chuyển động, Quiet-Listen, căn flush CO5300, codec/scenario và âm thanh. `deskbot_music_test` kiểm tra DSP, tempo/beat, chống kích hoạt giả, dance và ưu tiên nghe. MuJoCo kiểm tra trạng thái không NaN và sai số bám mục tiêu mỗi trục **≤ 2°**.

Các lệnh là cổng kiểm thử cần chạy theo phạm vi thay đổi, không phải chứng nhận mọi tính năng đã qua thử nghiệm phần cứng. Nạp thiết bị vẫn cần kiểm tra nguồn/brownout, heap/stack, touch, wake word, thu/phát âm thanh, servo và chạy dài. Ma trận chi tiết nằm trong [Agent.md](Agent.md).

Lượt kiểm tra ngày **11/12/2026** đã qua smoke test, DSP/dance, MuJoCo verify, Python codec, asset pipeline self-test, cloud build và firmware build. MuJoCo đo sai số pan **0,24°**, tilt **0,94°**; firmware còn **15%** phân vùng app. Build simulator có cảnh báo linker thư viện LVGL trùng; render preview offscreen bị bỏ qua do môi trường CoreGraphics. Chưa kiểm tra phần cứng thật hoặc luồng cloud đầu-cuối trong lượt này.

## 📂 Cấu trúc dự án

```text
deskbot/
├── Agent.md                  # Chuẩn làm việc và ma trận kiểm thử
├── Readme.md                 # Thiết lập và sử dụng
├── 3D model/                 # CAD .iges.gz và các chi tiết .3mf
├── components/               # eyes, motion, audio, music, scenarios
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
│   └── asset_pipeline/       # Xử lý media và đóng gói SD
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
| [Asset pipeline CLI](tools/asset_pipeline/deskbot_assets/cli.py) | Các lệnh chuyển đổi, sinh thư viện và kiểm tra bundle |

Firmware lấy từ [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32), tag **v2.6.0**, commit `4de00aed740595a8713b01f8332b9b2cf30685bc`, cùng các thay đổi tích hợp Deskbot. Giữ nguyên [giấy phép upstream](firmware/xiaozhi-esp32/LICENSE); LVGL, MuJoCo và các dependency áp dụng giấy phép tương ứng. Dự án chưa khai báo giấy phép riêng cho phần mã Deskbot bổ sung.
