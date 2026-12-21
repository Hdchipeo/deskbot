# Deskbot Studio trên macOS

**Hiện hành: voice registry v5.** Chạy `./tools/asset_pipeline/run_voice_preview.sh eureka_idea__v1`.
88 Opus được decode/CRC-verify một lần trước SDL audio callback; mixer phát cùng voice cue scheduler với firmware.
Mặc định hiện đọc `scenarios/dist/library50_voice_v5`; v4 vẫn giữ ở `scenarios/dist/library50`.
Review 50 cảnh **có tiếng** và A/B nguồn: `scenarios/dist/voice_review_v5/index.html`.
Xem [báo cáo voice](../../docs/voice-integration-implementation.md).

```sh
./sim/macos_deskbot_sim/build/deskbot_voice_test scenarios/dist/library50_voice_v5
python3 tools/asset_pipeline/render_voice.py
```

CMake cần FFmpeg headers/libraries tại prefix Homebrew `ffmpeg`, ngoài SDL2. Nội dung v4 và media-only bên dưới là các mốc trước playback Opus; voice v5 đã có adapter audio riêng.

Mốc trước voice: **servo registry v4**, 50 cảnh (48 track + Quiet + Hold), DBS vẫn v3;
rig đồ họa dùng lại pose tay v3. Xem báo cáo servo (tệp cục bộ `docs/servo-choreography-implementation.md`).
Mở bằng `./tools/asset_pipeline/run_servo_preview.sh celebrate_win__v1` hoặc canonical
ID khác. Launcher kiểm tra marker, tạo SD mirror riêng và dọn khi đóng app.
Gallery: `scenarios/dist/servo_review_v4/index.html`; video framebuffer LVGL +
KinematicView từ cùng MotionEngine, 10fps, không audio, không phải đo servo thật.

Kiểm chứng và tạo lại trace/review từ thư mục gốc repo:

```sh
cmake --build sim/macos_deskbot_sim/build --parallel
./sim/macos_deskbot_sim/build/deskbot_servo_test /tmp/deskbot-servo-traces.csv
cp /tmp/deskbot-servo-traces.csv scenarios/dist/servo_review_v4/servo-traces.csv
./sim/mujoco_sim/.venv/bin/python sim/mujoco_sim/scripts/verify_servo_tracks.py /tmp/deskbot-servo-traces.csv --out scenarios/dist/servo_review_v4/mujoco-tracks.json
python3 tools/asset_pipeline/verify_library50.py --native-eye-contract
python3 tools/asset_pipeline/render_acting.py --servo-review --all --out-dir scenarios/dist/servo_review_v4
(cd tools/asset_pipeline && uv run --with matplotlib python review_servo.py)
```

`--native-eye-contract` kiểm tra cấu hình/preset/theme và 168 ca runtime; không
chứng nhận file SDF đã tối ưu giống byte với renderer Git HEAD.

Rig v3: 12 pose tay SVG, 20 cảnh đã sửa theo feedback. Xem `docs/hand-poses-v3.md`.
Gallery/reel mới: `scenarios/dist/library50_review/index.html` và `hand-feedback-showreel.mp4`.

Diễn xuất EMO-reference mới: `./tools/asset_pipeline/run_acting_preview.sh`.
`--verify-acting` chạy hết 50 cảnh và kiểm tra Stop/nghe/nói/touch. Có thể xuất video
raw RGB24 bằng `--render-acting act_breakfast`, hoặc dùng
`python3 tools/asset_pipeline/render_acting.py --all` để tạo 50 MP4 theo duration nguồn và reel 60s cho 10 cảnh dài.
Đây là frame từ shared LVGL rig, dùng cùng eyes và geometry với firmware; video
xem trước không có audio. Xem `docs/emo-acting-analysis.md` để đối chiếu nguồn/mốc thời gian.

Chạy từ thư mục gốc repo:

```sh
./sim/macos_deskbot_sim/run.sh
./sim/macos_deskbot_sim/run.sh --sd-root /Volumes/YOUR_SD_CARD
./sim/macos_deskbot_sim/run.sh --play-sd scenarios/daily/weather_rainy__v1.dbs
```

Mặc định SD root là `scenarios/dist/library50_voice_v5` của checkout tại thời điểm build;
không phụ thuộc thư mục hiện tại khi mở ứng dụng. Có thể đổi bằng `--sd-root` hoặc
biến `DESKBOT_SD_ROOT`. File `.dbs` của `--play-sd` được tính từ SD root.
CMake tạo cả CLI `build/deskbot_sim` và `build/Deskbot Studio.app`, dùng cùng binary.

Tab **2. Built-in** có 50 cảnh canonical và hỗ trợ cuộn chuột. Registry, preset/theme gốc
và kiểm chứng được mô tả tại `docs/library50-implementation.md`.

Tab **4. SD Bundle** (phím F4) liệt kê đệ quy các `.dbs` trong `scenarios/` và
GIF/PNG/BIN trong `media/`. Chọn Scenarios hoặc Media: foreground/background,
dùng Previous/Next để đổi trang. Chọn media trực tiếp sẽ tắt Auto-IDLE để việc
kiểm tra không bị ngắt; bật lại ở tab Built-in khi cần. Stop / clear media hoặc
phím X xóa cả hai lớp. Kịch bản vẫn có thể nhận preview từ Web Studio qua UDP 19877.
Khi chọn kịch bản mới, các lớp của kịch bản trước được dọn trước khi nạp file mới.

GIF dùng ARGB8888 để giữ transparency, ảnh BIN dùng RGB565/RGB565A8 và PNG dùng
LODEPNG. Giống board firmware, nền được căn giữa, foreground hỗ trợ top/center/bottom
với khoảng cách mép 44px; GIF tối đa 466px mỗi chiều và kích thước chẵn. Foreground
GIF ở giữa được phóng cover toàn màn hình tròn (giữ tỉ lệ, crop phần thừa); icon GIF
ở top/bottom giữ kích thước nguồn. Background GIF cũng cover toàn màn hình. Nạp lỗi
thay thế sẽ ẩn lớp cũ. Đường dẫn tuyệt đối, `..` và symlink thoát SD root bị từ chối.
Giới hạn đường dẫn của LVGL stdio là 255 byte cho đường dẫn file trên host.

SFX của simulator dùng AudioEngine tổng hợp. Adapter media xử lý hình ảnh,
còn adapter voice v5 giải mã Opus riêng. Host có LVGL pool 8 MiB để kiểm tra
hai GIF và UI; đây không phải phép đo PSRAM, I/O thẻ SD hoặc FPS của ESP32-S3.

## Kiểm tra

Tạo lại các GIF/eye overlay sinh từ code và cập nhật manifest của bundle hiện có:

```sh
./tools/asset_pipeline/build_sd_pack.sh generate-media-lib --categories gifs,eyes --force
./tools/asset_pipeline/build_sd_pack.sh build-bundle
```

Các cổng kiểm tra:

```sh
cmake --build sim/macos_deskbot_sim/build -j8
./sim/macos_deskbot_sim/build/deskbot_sim --smoke-test
./sim/macos_deskbot_sim/build/deskbot_sim --verify-sd-media scenarios/dist/library50
python3 tools/scenario_studio/codec.py --self-test
./tools/asset_pipeline/build_sd_pack.sh self-test
./tools/asset_pipeline/build_sd_pack.sh verify-bundle
(cd tools/asset_pipeline && uv run python -m unittest discover -s tests -v)
```

`--verify-sd-media` giải mã một chu kỳ đầy đủ của mỗi GIF bằng LVGL, render ảnh,
thử callback của kịch bản weather_rainy và coffee_break, GIF hai lớp, chuyển/stop
và guard file thiếu/đường dẫn. Vì có ca tích hợp dùng hai kịch bản này, lệnh nhận
bundle Deskbot đầy đủ. `--verify-dbs <file>` vẫn là kiểm tra CRC và 240ms đầu của
một kịch bản, không chứng minh toàn bộ timeline.

`./tools/asset_pipeline/run_story_preview.sh` mở bộ 10 câu chuyện neon 64 giây.
Nguồn hành động/đồ họa/choreography: `assets/graphics/stories.json`; tài liệu chi tiết:
`docs/graphics-stories-v2.md`. Có thể truyền tên như `story_coding_rescue` hoặc
`meme_cat_work_preview` để xem GIF GIPHY 466×466. Đóng Studio cũ trước khi mở bundle khác.
`--verify-sd-media scenarios/dist/neon_stories_v2` chạy thêm toàn bộ 10 timeline, kiểm tra
80 key mắt/servo, góc hữu hạn, về trung tâm và gỡ media khi kết thúc.

## Quyết định triển khai: adapter I/O riêng cho host

Chọn adapter `SdBundleMedia` trong simulator, dùng cùng decoder LVGL 9.5 và cùng
parent layer của shared eyes. Mắt/timeline/motion vẫn nằm trong shared components.
Không dùng Pillow hoặc SDL để giả vẽ lại GIF: cách đó không kiểm tra được decoder
và transparency của LVGL. Không kéo storage/FreeRTOS của firmware vào host: phần
đó phụ thuộc SDMMC và PSRAM. Đổi lại, simulator không mô phỏng guard thiếu PSRAM
hoặc độ trễ thẻ thật; cần kiểm tra trên board trước khi kết luận về phần cứng.

Widgets media được tạo một lần. Chỉ thao tác đổi file mới mở/đóng decoder;
không quét thư viện hoặc tạo widget trong vòng Tick. LVGL giải mã frame đầu ngay
trong set_src; auto-pause được tạm tắt lúc nạp để không bỏ qua frame đầu khi widget
chưa có layout. Với story, reset frame index sau set_src vì LVGL 9.5 giữ index
của stream trước; sau restart phải đặt lại loop_count=1 (restart đổi nó thành -1).
