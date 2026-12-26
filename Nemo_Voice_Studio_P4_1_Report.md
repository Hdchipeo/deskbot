# Nemo Voice Studio P4.1 — UI Polish & Release Readiness

**HOLD phát hành. UI sẵn sàng để duyệt.** Bản review dùng `e5ffc7d4329f65075c040efd57d0ded9888d3b14` trên nhánh local `codex/nemo-voice-studio-p41-review`, kế thừa P4 `0d94b53a1b362e36eaae66f26e7c7c42a9c0e6ac`.

## UI và trạng thái

- Panel Flutter dùng chung trong Customize. Hero gọn, danh sách một cột có avatar, mô tả tối đa một dòng, dấu chọn và nút phát riêng 48 dp. Một nút chính **Áp dụng**. A/B xuất hiện khi nghe thử và mở theo yêu cầu. Reset, preset ID, revision, ACK và DSP nằm trong **Tùy chọn giọng**.
- UI ghi **Giọng hiện tại** khi có ACK phù hợp và robot online. Trước ACK, hiển thị giọng xác nhận gần nhất và giọng đã lưu đang chờ. Bản đang chỉnh có dòng **Chưa lưu**. Sau ACK, dòng chờ biến mất. Nếu PATCH thành công nhưng GET thất bại hoặc trả cấu hình cũ, panel giữ trạng thái chờ cho đến khi đọc được version thích hợp.
- Lần chạm nghe đầu tải PCM rồi thử phát ngay. Nếu trình duyệt chặn phát, nút phát lại dùng PCM đã tải. Chuyển giọng dừng mẫu đang phát. Zephyr B, Sadachbia bypass, DSP, cache, API, ownership và màn vai trò/ngôn ngữ giữ luồng P4. Cao độ và EQ owner vẫn khóa.

## Kết quả kiểm thử

| Gate | Trạng thái | Bằng chứng |
| --- | --- | --- |
| Flutter regressions | PASS | `flutter test` **41/41**. `flutter analyze --no-fatal-infos` hoàn tất với 89 thông tin lint kế thừa. |
| Cloud API/D1 | PASS | **143/143** test Worker. Fixture loopback chạy D1/R2/DO và Gateway với provider mock. Hai owner và hai robot fixture qua 10 lượt REST/WS mỗi chiều, không ghi nhận truy cập chéo. Cache R2 hit, quota miss `429`. |
| Responsive và accessibility | PASS | Chrome thực tại **390 / 768 / 1320 px**. Widget kiểm sáng/tối tại ba kích thước, chữ **200%** tại 390 px. Kiểm target Android/iOS và nhãn thao tác qua semantics. |
| Dark UI | PASS component | Build fixture dark 390 px dùng đúng panel và token Nemo. App hiện chỉ cấu hình theme sáng toàn cục. |
| Preview/A-B | PASS local | Chrome phát từ lần chạm đầu và tạm dừng, A/B thu gọn mặc định. Widget kiểm lần nghe kế tiếp dừng mẫu trước, raw/processed tái dùng bytes đã tải, thao tác nghe không ghi cấu hình. **0 lượt gọi Gemini Live.** |
| ACK, offline/reconnect, 409 | PASS local | Chrome: có bản nháp, PATCH → chờ → Gateway phát Opus và ACK đúng revision/hash/epoch → hết dòng chờ. Xung đột `409` giữ bản nháp. Flutter kiểm lại offline/reconnect, ACK cũ, lỗi GET sau PATCH và mất quyền khi đổi chủ. |
| Duyệt UI và PR | NOT_RUN | `git merge-tree` thử với integration `f799fe8` sạch xung đột. PR vào `integration/nemo-voice-graphics-v2` chờ duyệt UI. |
| Staging D1/R2/DO/Gateway/auth | NOT_RUN | P4.1 và U3 cùng đối chiếu, chưa có bằng chứng về binding, endpoint, auth riêng hoặc credential staging. Fixture loopback dùng namespace và auth giả lập. |
| Native phone và ký iOS | NOT_RUN | Chưa có kết quả P4.1 trên điện thoại thật. Keychain máy build có 0 identity ký iOS hợp lệ. Nghiệm thu Android emulator của P4 dùng SHA cũ. |
| U3 Graphics trên DB-001 | PARTIAL | U3 Attempt 2 cold boot, idle V2 OFF và pull 21/21 PASS. Gate 12 FPS và soak 10 phút **FAIL**. Soak dừng ở **18,3 s** khi khối PSRAM lớn nhất còn **77.824 B**. U3 xác nhận đã nhả khóa bench, teardown V2 OFF, Jukebox dừng và bench mode tắt. [Báo cáo U3 `f799fe8`](https://github.com/Hdchipeo/deskbot/blob/f799fe8ef29b26bd8004d44974f350d5569527c3/docs/graphics/Nemo_Unified_U3_Attempt2_Report.md) |
| Voice/DSP/DB-001 nghiệm thu thật | NOT_RUN | P4 ghi DSP host p95 **67,23 ms** bằng WAV injection. P4.1 giữ cùng DSP. Wake word, độ rõ sáu thanh, E2E, barge-in, clipping qua loa/mic và fallback XiaoZhi trên DB-001 chưa nghiệm thu. Kiểm tra quota đúng dự án/model ngay trước lượt live. |

## Bằng chứng review

- `Nemo_Voice_Studio_P4_1_Mobile.png`, `Nemo_Voice_Studio_P4_1_Tablet.png`, `Nemo_Voice_Studio_P4_1_Desktop.png` chụp Customize từ Web build cục bộ.
- `Nemo_Voice_Studio_P4_1_Mobile_Dark_Fixture.png` chụp panel thật với theme tối trong fixture. `Nemo_Voice_Studio_P4_1_Comparison.png`, `Nemo_Voice_Studio_P4_1_Pending.png` và `Nemo_Voice_Studio_P4_1_Applied.png` ghi lại các trạng thái tương ứng.
- `Nemo_Voice_Studio_P4_1_Interaction.mp4` là screencast Web 390×844, 6,33 giây. Video thể hiện phát/tạm dừng, mở A/B, chọn, lưu, chờ và cập nhật sau ACK từ Gateway loopback.

## Thứ tự bàn giao và P5

1. Sau khi duyệt UI, đối chiếu lại head integration và mở PR vào `integration/nemo-voice-graphics-v2`. Chạy Flutter/API regression trên kết quả tích hợp. Giữ phạm vi tại Customize và bàn giao cùng U3.
2. Trước smoke từ xa, xác minh namespace D1/R2/DO, Gateway, issuer/credential riêng và rollback bằng fixture. Chạy Web ↔ App hai chiều với hai owner/hai robot, gồm ACK, 409, isolation, reconnect, preview và rollback. Dùng APK/IPA có chữ ký thử hợp lệ trên điện thoại.
3. Chốt một khung nghiệm thu DB-001 với U3 sau khi thiết bị được bàn giao. Xác minh quota Gemini, đo DSP p95 ≤80 ms, E2E p95 ≤2,5 s, ngắt lời <250 ms, clipping, sáu thanh, fallback và ổn định. Ghi riêng số liệu tiêm WAV và kết quả loa/mic.
4. Chỉ mở P5 cho 3–5 người sau khi đạt staging, native, voice/hardware và gate phục hồi U3 bắt buộc của release tích hợp. Nếu cần quay lui Voice, dùng rollback preset hay bypass theo thiết bị và chờ ACK mới. P4.1 chỉ chạy fixture cục bộ, nhánh review và dry-run Git.
