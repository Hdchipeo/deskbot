# Voice Library50 v5 — triển khai và kiểm chứng

Ngày 14/12/2026. Đã chuẩn hóa **88 clip**, tích hợp voice cue vào **50 cảnh**, bổ sung playback Opus cho macOS và adapter firmware, xuất review có tiếng. **Chưa deploy cloud, flash hoặc thử robot thật.** Kế hoạch gốc: voice-integration-plan.md (tệp cục bộ `docs/voice-integration-plan.md`). Kết quả/hash: voice-integration-validation.json (tệp cục bộ `docs/voice-integration-validation.json`).

## Dữ liệu và artifact của lần kiểm chứng v5

- Nguồn người dùng: `assets/voice/minion`, 161 MP3; **không sửa/đổi tên**. 160 take khớp 88 câu; một file mẫu dài không dùng vào cảnh. Không cần tạo thêm câu.
- Staging: `assets/voice/prepared_v1/voice-pack.json`, 88 master WAV và 88 OGG Opus. Lưu take chọn/alternates, hash, crop, gain, thời lượng đo và cửa sổ phát.
- SD: `scenarios/dist/library50_voice_v5` và `.zip`, giữ nguyên bundle servo v4 ở `scenarios/dist/library50` / `library50_servo_v4.zip`.
- Review: `scenarios/dist/voice_review_v5/index.html`: 50 MP4 có âm thanh, 50 WAV mixed PCM, cue log, A/B các take nguồn; reel `pilot-voice-showreel.mp4` gồm 8 cảnh mẫu.
- Firmware build: `firmware/xiaozhi-esp32/build/xiaozhi.bin`. Bộ flash đầy đủ có bản chụp riêng trong `scenarios/dist/voice_firmware_v5`; chưa nạp/OTA.

Registry **v5**, DBS vẫn **v3**. Firmware/simulator/SD phải cùng identity:

```text
a6a198b343babe7394bf9428ee15db812ea811ad4a9ad3b3191021e1aa7b24f3
```

Không ghép SD v5 với firmware v4. Giữ SD v4 không đồng nghĩa đã lưu đủ firmware v4 để rollback sau một lần flash; hiện chưa flash nên robot không bị thay đổi.

## Chuẩn hóa và chọn take

Chọn theo tiêu chí kỹ thuật: take vừa cửa sổ với ít cắt cạnh nhất, rồi thứ tự tên ổn định; **không tuyên bố take ngắn hoặc có tag nghe tốt hơn**. Mọi lựa chọn là provisional. Phiên này không nghe trực tiếp/ASR xác nhận phát âm, cảm xúc, tag đọc thành lời hoặc độ giống Minion. Review A/B giữ các nguồn để nghe duyệt và thay take mà không mất bản gốc.

Edge detector dùng RMS -50dBFS, giữ 50ms đầu/100ms đuôi và fade ngắn. Chỉ tỉa khi cần vừa cửa sổ; không time-stretch hoặc đổi pitch. Detector không thay thế nghe xác nhận hơi thở/phụ âm nhỏ. Ngân sách tra cứu/ăn sáng/đọc sách điều chỉnh theo kế hoạch. Bảo toàn cạnh âm của câu ý tưởng cần thêm một offset: bắt đầu **1,34s**, sớm hơn `bulb.appear` 100ms, budget 3,26s; clip sau crop 3,21s. Scene/servo vẫn giữ nguyên.

Output: Opus OGG, mono, **đầu vào/OpusHead 24kHz, 32kbps**, host decode PCM 24kHz. ffprobe có thể báo clock giải mã Opus 48kHz; đây không phải bằng chứng encode sai 24kHz. Host decoder xử lý pre-skip/end trimming qua libavformat/libavcodec rồi resample; tham chiếu [RFC 7845](https://www.rfc-editor.org/rfc/rfc7845#section-4.2).

Profile lấy mục tiêu -16 LUFS, true peak -1,5dBTP. Sau encode lần đầu, **26 clip vượt trần true peak**, nên pipeline giảm gain và mã lại từ master, đo lại bản OGG cuối. Cả 88 bản cuối đạt trần; cao nhất **-1,51dBTP**. Integrated loudness thực tế **-22,73…-15,55 LUFS**: không khẳng định mọi câu đạt đúng -16 LUFS, nhất là câu có hơi/đỉnh mạnh. Cần nghe mức loa thật. Bitexact encode đã kiểm tra tái tạo đúng hash trên clip có/không giảm gain.

## Scheduler và ownership

`VoiceCue`/`VoicePlan` là bảng flash riêng trong `RigRecipe`, không cộng 4–5 câu dài vào giới hạn 8 SFX key. Hash registry bao phủ onset, thời lượng, event, path, CRC32, số byte và SHA-256 asset. Generator giữ 50 DBS, source duration/loop, mắt và servo.

Shared `ScenarioEngine` phát cue theo scene clock **sau pre-roll**, có generation, intro-once, cooldown 60s và bỏ cue trễ quá 120ms. Listening, Speaking AI, external music và Quiet chặn voice. Cue bị chặn được đánh dấu đã qua, không phát bù. Cảnh loop giữ fired mask qua 3 vòng; không nói lại mỗi 6,5/8s. Stop/replace/touch phát cancel riêng cho voice owner. SFX timeline chồng voice bị bỏ, không xếp hàng phát bù.

Weather voice dùng cùng ngữ cảnh hiệu dụng với rig: sunny/hot → câu nắng; rainy/storm → câu mưa. Snow/cold/cloudy chưa có lời phù hợp nên bỏ voice thay vì nói ô/nắng sai cảnh. Parade chỉ chào cuối, giữ chính sách cổ. Game không đọc kết quả thắng/thua hoặc số chưa biết.

Lip-sync nhận RMS từ PCM, chỉ tác động miệng theo cấu hình kawaii hiện hành. Không đặt toàn hệ thống thành Speaking vì babble, không thêm bob servo và không bật lại cấu hình mắt/miệng người dùng đã tắt.

## Backend host và firmware

**Host:** giải mã/CRC-verify 88 OGG một lần trước khi mở SDL callback; cache PCM thực tế **10.192.052 byte**. Giới hạn 88 file × tối đa 5s, không decode/I/O/alloc/lock chặn trong callback hoặc Tick. Render dùng atomic token chứa generation và chỉ số clip; cancel cũ không dừng clip của generation mới. Master volume/idle settings được áp dụng. Thiếu marker/file, CRC sai hoặc symlink thoát root bị từ chối. Cache host không mô phỏng độ trễ/hao RAM/SD removal của ESP32.

**Firmware:** display chỉ gửi command vào mailbox đầy đủ trạng thái mới nhất. Audio task lấy command dưới API mutex; đọc marker/kiểm CRC và mở stream ngoài LVGL/Tick. Start mới thay thế voice cũ kể cả khi cancel bị coalesce; nếu asset mới lỗi vẫn không để voice cũ rò sang cảnh mới. Serial/generation chặn pending cũ; request quá 120ms bị bỏ. Cancel chỉ dừng foreground đang thuộc voice, không dừng BGM/TTS/manual audio khác. AI, wake ack và touch vô hiệu hóa pending voice; BGM duck 0,25 khi voice sở hữu channel, phục hồi theo state khi kết thúc.

Firmware có watchdog theo thời lượng clip +80ms, kiểm CRC mỗi start, không fallback beep khi voice lỗi. Marker sai vô hiệu hóa đường SD tương ứng; một voice asset thiếu/hỏng được bỏ tiếng, mặt/rig vẫn dùng native. Chưa đo thời gian mở SD hoặc verify CRC trên board: nếu vượt deadline, voice sẽ bị skip; đây là gate phần cứng còn lại.

## Bảo toàn mắt, servo và NVS

- Config/theme native vẫn đúng các phần byte-identity với Git HEAD; NVS và calibration không đổi schema.
- **Trace servo 50 cảnh giống byte với v4**, gồm Quiet/Hold; music tests và MuJoCo gate đạt.
- Checkout đã có **biến thể preset native** và tối ưu SDF từ trước voice. `GetPresetPose` vì vậy khác Git HEAD lịch sử. Không sửa các preset này trong phần voice; hash làm việc được pin:

```text
d9308c5b346c0558700838f7e524dd1bb4ccf44d3c7b78dd353240e2bb624e69
```

Gate lịch sử nghiêm ngặt vẫn có thể FAIL byte-identity vì thay đổi có sẵn này. Lượt voice chạy `--native-eye-contract --native-preset-sha256 <hash trên>`: vẫn buộc config/theme nguyên bản, pin chính xác preset hiện hành, chạy 168 ca native và báo rõ **historical preset identity=false**. Không tuyên bố toàn bộ renderer/preset hiện hành giống byte HEAD. Smoke kiểm thêm các biến thể biểu cảm và 9 wake expression.

## Kiểm chứng đã chạy

| Cổng | Kết quả |
| --- | --- |
| Asset | 88 file đủ hash/CRC, mono, OpusHead 24k; decode được, thời lượng cuối nằm trong cảnh/không chồng, true peak đạt |
| Native voice | **50 timeline / 88 cue PASS**, PCM có năng lượng ở 49 cảnh; Quiet không voice; loop 3 vòng intro-once |
| Vòng đời | PASS cooldown, generation barrier/stale cancel, Stop/touch, Listening/Speaking, pre-roll, no catch-up, external music, weather, missing/CRC guard |
| Native regression | CMake không warning/error, smoke/music/servo PASS; config không bị đổi giữa voice |
| Library | 308 route, 50 DBS, 168 native cases, archive và negative packet/registry PASS với baseline variant được pin rõ |
| Review | 50 MP4 có cả video/audio và duration nguồn; PCM lấy từ native mixer, không chèn TTS vào video cũ |
| SDL/CoreAudio macOS | App native đọc SD mirror, mở driver `coreaudio`, callback phát đủ **77.040 mẫu voice PCM** của cảnh ý tưởng, tự thoát sạch sau 7,5s; không đổi system volume/mute |
| Codec/asset/bundle | PASS self-test và SD verification |
| MuJoCo | PASS gate hiện hành; servo trace giống v4 |
| Firmware | IDF 6.0.2, board Deskbot 1.75 build PASS; kích thước/hash cuối trong JSON validation |
| Chưa chạy | Nghe chất lượng take trực tiếp, thao tác GUI bằng tay và audio latency đo ngoài, robot thật, NVS sau reboot, nguồn/AEC/heap/stack/SD dài hạn |

Video 10fps phục vụ review diễn xuất; không chứng nhận jitter 50Hz, độ trễ loa hoặc lip-sync mức phoneme. Không có Deskbot USB trong phiên. Computer-use không khả dụng ở lượt triển khai này; không dùng ảnh GUI cũ để chứng minh GUI voice mới. Hình/video review là framebuffer LVGL/KinematicView native xuất trên macOS.

## Chạy lại

```sh
./tools/asset_pipeline/run_voice_preview.sh eureka_idea__v1
./tools/asset_pipeline/run_voice_preview.sh act_birthday
./sim/macos_deskbot_sim/build/deskbot_voice_test scenarios/dist/library50_voice_v5
python3 tools/asset_pipeline/render_voice.py
python3 tools/asset_pipeline/verify_library50.py --native-eye-contract --native-preset-sha256 d9308c5b346c0558700838f7e524dd1bb4ccf44d3c7b78dd353240e2bb624e69 --bundle-dir scenarios/dist/library50_voice_v5
```

Host cần SDL2 và headers/libraries FFmpeg (Homebrew `ffmpeg`); CMake tìm prefix Apple Silicon/Intel. Launcher tạo mirror SD tạm, kiểm marker và dọn sau khi đóng app. Đóng Studio cũ để tránh hai cửa sổ/UDP cùng lúc. Không thay system volume/mute hoặc xin quyền microphone.

Tái dựng pack từ nguồn: chạy audit → `prepare_voice_pack.py` → `python -m deskbot_assets.library50 --base <v4> --out-dir <thư mục mới>` trong môi trường asset pipeline → build native/firmware → kiểm chứng/render. Sau khi đổi take/crop/gain phải sinh lại hash và build đồng bộ trước dùng SD mới; bản v5 trong báo cáo đã đóng gói theo hash ở trên.
