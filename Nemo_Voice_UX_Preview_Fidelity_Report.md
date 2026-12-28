# Nemo Voice Studio — UX và độ trung thực mẫu nghe

**PASS local · HOLD phát hành.** Nhánh `feat/nemo-voice-ux-preview-fidelity` tách tại `b52118599ef0e76d4ef684cd167abc30c3726465`, HEAD của `origin/beta/db001-private-prod` lúc bắt đầu và khi kiểm tra lại. Commit code `689a8342b33d554011977793ee4dedc31aac2bc0`. Sửa đổi giới hạn ở Flutter, Voice API và công cụ tạo mẫu. [HANDOFF](HANDOFF.md)

## UX và API cấu hình

- Customize hiện một card Giọng của Nemo với hai lựa chọn **Nemo Thân Thiện** và **Nemo Điềm Tĩnh**, Play riêng 48 dp, checkmark căn giữa và một nút **Áp dụng** cho mọi thay đổi chưa lưu. Cách Nemo trò chuyện gom Vai trò, Ngôn ngữ và Tính cách vào cùng cấu hình. Provider, model, giọng kỹ thuật, persona, revision, hash và DSP theo ACK nằm trong Tùy chọn giọng.
- Studio PATCH dùng một version cho lựa chọn giọng và thiết lập hội thoại. Khi robot ngoại tuyến UI chỉ hiện trạng thái ngoại tuyến. Khi đã lưu mà chưa có ACK khớp, UI hiện Chờ áp dụng. Nhãn Đang dùng yêu cầu kết nối và ACK khớp revision, hash, ownership epoch. Chi tiết profile chỉ có khi ACK khớp bản đã lưu. Một ACK cũ hoặc `null` không xác nhận preset. Xung đột `409` tải lại version và giữ bản nháp để chủ thiết bị xem lại.
- Client cũ giữ endpoint legacy. Với robot đang dùng preset Studio, owner GET trả giọng hiệu lực. Legacy PUT không version không ghi đè giọng, vai trò, ngôn ngữ, tính cách hoặc chế độ của preset Studio, kể cả khi gửi lại toàn bộ form cũ. Một PUT chỉ lặp lại các giá trị được bảo vệ giữ nguyên version. Legacy có CAS còn sửa được thiết lập hội thoại theo version, còn lựa chọn giọng đi qua Studio. Khi Studio bị tắt hoặc chưa có ở server, Customize dùng card legacy với preview tắt.

## Hai mẫu Gemini Live

Đã dùng đúng **hai lượt** được duyệt trên dự án **Nemo-Voice-Gateway**, model `gemini-live-1`, locale `vi-VN`, persona `nemo_youthful_v1`. Trước lúc chạy, AI Studio hiển thị **Tier 1** và peak 28 ngày **5/200 RPM**, **1,54K/250K TPM**, **31/Unlimited RPD** cho Gemini Live 1. Đã đối chiếu khóa cấu hình với hàng khóa đã che của dự án. [AI Studio Rate Limit](https://aistudio.google.com/rate-limit)

| Preset | RAW | Processed | Clipping PCM16 |
| --- | --- | --- | --- |
| `zephyr-b` / Zephyr | 7,360 s · 176.641 mẫu · peak 26.979 · SHA-256 `a745c3c95453ef455b90cb35de5af100b911b23fccf88d623d098c72ffaeec53` | Cùng 176.641 mẫu · peak 26.302 · SHA-256 `bd3561ec561388f26f75e3743737c07af370b81fb0cc32cafc8ce5b80627d444` | 0 / 176.641 mỗi bản |
| `sadachbia-06` / Sadachbia | 5,630 s · 135.120 mẫu · peak 26.413 · SHA-256 `8b3dd0daa5c34b37a1861930737e985d9875419daf3ffb18abd8f5e72ad5ff79` | Bypass, WAV giống byte với Raw | 0 / 135.120 mỗi bản |

Zephyr B xử lý PCM trước Opus bằng worker native từ cùng source Gateway, window 38 ms, hop 8 ms, pitch +2 st, formant ×1,03 có bù pitch, speed 1,0 và split computation OFF. Raw và Processed của từng preset đến từ cùng một lượt, số mẫu giữ nguyên. Cả hai dòng transcript trong manifest là phản hồi tự nhiên của model, khác câu gợi ý và khác nhau giữa hai giọng. Hai cặp thích hợp để so Raw/Processed trong từng giọng. Chưa có nghiệm thu chủ quan về giọng miền Nam hoặc playback qua loa robot.

Mỗi preset có `raw.wav`, `processed.wav` và `manifest.json` ghi voice/model/persona, transcript, SHA nguồn, SHA từng WAV, số mẫu, peak và SHA worker DSP. Cache owner chỉ phục vụ cặp đã nhập vào private R2 qua Admin, khớp cấu hình preset và qua xác minh checksum/clipping. Các file macOS TTS cũ vẫn có thể tồn tại trong draft hoặc storage cũ và không xuất hiện trong danh sách nghe thử owner. Flutter nạp trước RAW Zephyr, Processed Zephyr và RAW Sadachbia vào bộ nhớ theo preset, revision và sample version. Play/Pause và đổi A/B không mở request. Cache thiếu, mẫu chưa xác minh hoặc lựa chọn ngôn ngữ/model không khớp hiển thị **Chưa có mẫu nghe thử**.

## Kiểm thử và giới hạn

| Hạng mục | Kết quả | Bằng chứng |
| --- | --- | --- |
| Flutter | **PASS** | 44/44 widget/runtime tests, gồm chọn giọng, một Apply, đổi robot, trạng thái ACK null, offline, mất quyền, `409`, canh hàng và font 200% ở 390 px. Static analysis có 88 thông báo mức info. |
| Cloud | **PASS** | 167/167. D1 CAS, legacy, owner isolation, stale ACK, hash/clipping, nguồn R2 thiếu hoặc lỗi, beta gate và Graphics API regression. |
| Gateway | **PASS local** | 41/41 test với native DSP build từ beta. Hai WAV Gemini qua kiểm checksum và clipping; Gateway kiểm ACK chạy mock trên loopback. |
| Workerd + Flutter Web 390 px | **PASS** | D1 migrations 0001–0012, import hai cặp thật vào R2 cục bộ. Ba lượt đọc cache, không phát sinh request khi Play/Pause/A-B. Đối chiếu ACK revision/hash/epoch, pending, offline/reconnect, owner sai và sample/config `409`. |
| iOS/Android native và robot thật | **NOT_RUN** | Dùng chung Flutter component. Ảnh 390 px là Flutter Web trên viewport iPhone. Host hiện không có `simctl` hoặc iOS signing identity. |
| Staging từ xa, production và soak | **NOT_RUN** | Phiên test dùng fixture tách biệt. Không có deploy, import R2 từ xa, flash hay truy cập DB-001/DB-004. |

Ảnh review gồm `Nemo_Voice_UX_iPhone390_NoSample.png`, `Nemo_Voice_UX_iPhone390_Pending.png` và `Nemo_Voice_UX_iPhone390_Applied.png`. WAV, manifest, checksum và log đã che bí mật đi kèm bộ artifact local.

## Nhập cache và rollback

Sau khi được duyệt triển khai ở môi trường cô lập, Admin dùng `PUT /api/admin/voice-gateway/presets/:id/preview-pair`, header `If-Match` là **active revision**, và multipart `manifest`, `raw`, `processed`. Chỉ nhập file đúng preset/profile đang publish. Đọc lại catalog để lấy `has_preview` và `preview_version`, rồi kiểm lại hai WAV owner. Không có migration mới. Hoàn tác code/UI bằng revert trên nhánh tích hợp. Nếu cần rút một mẫu ở môi trường được phép, gỡ manifest cache của đúng danh tính preset để UI hiển thị Chưa có mẫu nghe thử; không đổi runtime preset hoặc xóa draft.
