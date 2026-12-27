# Nemo Voice Studio P4.2 — Final UX Polish & Unified Handoff

**Release và PR: HOLD.** Bản UI duyệt cuối `51256506d02be4ed4e2e6c8f319d52d61a1b89b1` kế thừa `e5ffc7d`, trên nhánh local `codex/nemo-voice-studio-p42-review`. Chờ duyệt ảnh mobile trước khi mở PR.

## UX và đồng bộ

- Customize chỉ dùng một danh sách giọng. Mỗi hàng có tên, một dòng mô tả, Play/Pause và trạng thái của chính hàng đó. Preset có ACK hiện hành hiển thị **Đang dùng**. Trong lúc chuyển giọng, hàng ACK trước có thể hiển thị **Đã xác nhận**, còn preset đã lưu mới hiển thị **Chờ áp dụng**. Dấu chọn chỉ dành cho bản nháp.
- **Áp dụng** chỉ xuất hiện khi có thay đổi chưa lưu và ẩn sau khi ghi thành công. Trạng thái đồng bộ dùng chung dòng mô tả. Kiểm thử widget và Chrome đo vị trí trước/sau ACK, các hàng không đổi vị trí. A/B, reset, revision, DSP và các thao tác nâng cao giữ cơ chế mở theo yêu cầu.
- Tiêu đề, danh sách và **Tùy chọn giọng** nằm trong cùng card trắng với lề 16 dp, hàng ≥56 dp và divider nhẹ. **Đang dùng** là nhãn nhỏ. Play/Pause dùng cam Nemo, vùng chạm ≥48 × 48 dp. **Cách Nemo trò chuyện** dùng accordion cùng kiểu trên card trắng. Preset ID, Zephyr B, Sadachbia bypass, khóa cao độ/EQ, API, DSP, cache và ownership giữ theo P4.1.

## Kết quả

| Gate | Kết quả | Bằng chứng |
| --- | --- | --- |
| Flutter và API nhánh review | **PASS** | Flutter **41/41**, Cloud API **143/143**. Analyzer thành công với 89 thông tin lint kế thừa. |
| Layout và khả năng tiếp cận | **PASS** | Web Customize thực ở **390 / 768 / 1320 px**. Widget kiểm chữ **200%** ở mobile, theme sáng/tối, lề 16 dp, hàng 56 dp và vùng chạm Play/Pause ít nhất 48 × 48 dp. |
| Preview, offline, 409, reconnect và ACK | **PASS** | Chrome loopback phát/tạm dừng, mở A/B và mở/đóng accordion Cách Nemo trò chuyện. PATCH cũ trả `409`, bản nháp giữ qua ngắt và nối lại robot fixture. ACK thực từ Gateway cục bộ chuyển hàng sang Đang dùng. Hình học hai hàng trước/sau ACK trùng nhau. |
| Regression tích hợp dry-run | **PASS** | HEAD integration đã đối chiếu **`4c212aa`**. Merge tree cục bộ không xung đột, Flutter **43/43**, Cloud API **151/151**. Chạy lại trên HEAD thực tế sau khi mở PR. |
| Staging loopback và rollback | **PASS** | Worker tích hợp chạy migration **0001–0012** trên D1 mới, R2 private, DO, auth riêng và Gateway native DSP với provider mock. Hai owner/hai robot giả lập, 10 lượt REST/WS mỗi chiều và **20/20 ACK** đúng revision/hash sau Opus. Không có sự kiện cross-owner. Publish/rollback, ACK cũ `409`, đổi chủ, bypass, cache hit và quota miss `429` đều qua. |
| Staging từ xa | **HOLD / NOT_RUN** | Các binding D1/R2/DO, endpoint Gateway và auth staging riêng chưa xác minh được. Fixture loopback đủ để lặp smoke bằng dữ liệu giả lập. |
| Android debug | **PASS build** | APK arm64 từ merge tree tích hợp `898a1b5`, `apksigner` xác thực chữ ký Android Debug v2. Gói trỏ loopback `127.0.0.1:53742`. Nghiệm thu trên điện thoại thật **NOT_RUN**. |
| iOS signing và thiết bị thật | **HOLD / NOT_RUN** | Keychain máy hiện có 0 identity ký iOS hợp lệ. Workflow hiện tạo IPA unsigned. Cần provisioning hợp lệ và bản trỏ staging trước nghiệm thu. |
| U3 và Voice DB-001 | **HOLD / NOT_RUN cho Voice** | U3 Attempt 3 đang chạy với U2.3. Yêu cầu bàn giao Voice đã xếp hàng để U3 xác nhận sau teardown và nhả khóa. P4.2 không mở cổng serial hay gửi RPC đến DB-001. [Báo cáo U2.3](https://github.com/Hdchipeo/deskbot/blob/4c212aabd54ab2b668907f5dbdc17a6dc04cbb03/docs/graphics/Nemo_Unified_U2_3_Report.md) |
| P5 pilot | **HOLD** | Các gate duyệt UI, staging từ xa, native phone, nghiệm thu DB-001 và rollback thực tế còn mở. Không phát sinh lượt Gemini Live trong P4.2. |

## Media review

- `Nemo_Voice_Studio_P4_2_Final_Mobile.png` chụp Customize trên PWA. Các ảnh `Final_Comparison.png`, `Final_Pending.png` và `Final_Applied.png` ghi lại A/B, thời điểm chờ và sau ACK trên cùng bản UI. `Nemo_Voice_Studio_P4_2_Final_Interaction.mp4` là screencast 390×844, **7,42 giây**.
- `Nemo_Voice_Studio_P4_2_Final_Debug.apk` là gói thử của bản UI duyệt cuối. SHA-256 `d32d413d69080ef026494b1245ed5997379938c5be6b650a1d4d560c183cd8a8`. Khi thử qua USB trên thiết bị được chọn, ánh xạ `adb reverse tcp:53742 tcp:53742` tới fixture loopback của host.

## Unified handoff và rollback

1. Sau khi chỉnh và duyệt UI, lấy HEAD mới nhất của `integration/nemo-voice-graphics-v2`, mở PR vào nhánh đó và chạy Flutter/Cloud regression trên kết quả tích hợp. Gắn build Android và iOS với đúng SHA được nghiệm thu.
2. Khi có môi trường từ xa, đối chiếu D1/R2/DO, Gateway và issuer/secret độc lập. Áp migration trên staging bằng hai owner/hai robot fixture. Chạy Web ↔ App trên thiết bị đã ký và đối chiếu ACK revision/hash/epoch. Thử đổi chủ, reconnect, xung đột, cache và rollback trước khi dùng DB-001.
3. Chỉ bắt đầu Voice sau khi U3 bàn giao DB-001. Kiểm tra quota dự án/model trước Live. Đo DSP p95 ≤80 ms, E2E p95 ≤2,5 s, ngắt lời <250 ms, clipping, độ rõ sáu thanh, fallback XiaoZhi và độ ổn định. Ghi riêng kết quả tiêm WAV và nghiệm thu loa/mic.
4. Rollback preset sang revision đã xác minh hoặc bật bypass cho robot thử, rồi mở phiên mới và kiểm ACK. Giữ quyền thao tác firmware riêng cho U3. Chỉ vào P5 với 3–5 người sau khi các gate staging, native, hardware và rollback đạt yêu cầu.
