# Deskbot Studio — Kết nối thiết bị

**GO review PR · HOLD staging, DB-001 và production.** [Draft PR #2](https://github.com/Hdchipeo/deskbot/pull/2) từ `feat/nemo-studio-device-connection` vào `integration/nemo-voice-graphics-v2`. Base khi bắt đầu là `8bce3be8b990b1d7865e4d1aab365b10d145ee20`. Nhánh review đã cập nhật lên base `4aeca486ef7b37a49ddad7aa28ed96926354783c` trước lúc mở PR. Commit code kiểm thử `8c256d94435957ed296c9cb8eae13ca9780524e8`. Merge ref GitHub của commit code là `890c268d38b56a8cc8d41c92e9c319c22039941d`, với cùng tree sản phẩm đã kiểm thử. [Handoff Studio](../studio/HANDOFF.md)

## Bằng chứng và thay đổi

| Luồng | Trước, xác nhận trên source và preview cục bộ | Sau, xác nhận trên môi trường thử |
| --- | --- | --- |
| Sau khi đăng nhập | Ô mã trống. WebSocket chỉ mở sau khi nhập ID. Trang hiển thị “Mất kết nối cloud” khi chưa có socket, kể cả phiên đăng nhập hợp lệ. | **Chọn Deskbot** tải registry, dùng tên hiển thị, phân biệt chưa chọn, đang kết nối, robot ngoại tuyến, chưa rõ trạng thái và phiên hết hạn. Một robot được chọn tự động. Nhiều robot chỉ tự chọn khi có lựa chọn gần nhất còn được cấp quyền. |
| Trạng thái | Dashboard mặc định offline đến khi mở socket và có thể gọi `get_status` trong quá trình kết nối. | REST xác minh registry và quyền. WebSocket có phạm vi Studio. Presence online cần heartbeat hợp lệ; lệnh robot bị chặn khi trạng thái ngoại tuyến hoặc chưa rõ. Giá trị telemetry chưa có được để trống. |
| Quyền và chuyển robot | Dashboard admin chọn bằng ID. API owner và WebSocket owner dùng phiên riêng. | Admin đã qua Access hoặc phiên quản trị thấy robot đăng ký đang hoạt động trong registry quản trị. Chủ thiết bị dùng JWT xem đúng danh sách của mình qua API. Studio kiểm tra lại credential version và ownership epoch cho phiên WS, RPC và ACK. Khi đổi robot, Studio hỏi trước nếu có bản nháp, hủy request theo phiên cũ và loại frame cũ. |
| Tab và tính năng | Graphics catalog phía Studio có fallback ID mặc định. | Các tab dùng thiết bị đang chọn. Chặn lệnh khi thiết bị xác nhận capability không hỗ trợ. Graphics xóa catalog cũ và giữ cơ chế xác thực owner của API hiện hành. Voice Studio P4.2, API Voice, Gateway DSP và firmware giữ phạm vi phát hành riêng. |

Source hiện tại giải thích cách lỗi hiển thị có thể xuất hiện dù Access hợp lệ. Deployment SHA, HTTP/WS trace và registry production chưa được kiểm chứng trong lượt này. Nguyên nhân của sự cố production còn **NOT_RUN**. Không dùng production làm fixture.

## Kiểm thử

| Kiểm tra | Kết quả | Phạm vi |
| --- | --- | --- |
| Build dashboard | **PASS** | Chạy build liên tiếp hai lần, generated HTML khớp byte. |
| Cloud/Studio regression | **PASS** | **154/154**, gồm Voice/Graphics API, các tab Studio, 0/1/nhiều robot, mất phiên, `403`, `503`, lệch thiết bị và capability bị tắt. |
| REST và WebSocket | **PASS** | **20/20** kiểm tra Workerd với D1/R2/DO và hai robot giả lập. Hai owner chỉ thấy thiết bị của mình. Admin registry, `401/403/404`, RPC và ACK đúng robot, đóng socket owner cũ khi thu hồi quyền, reconnect sau thiết bị mô phỏng khởi động lại. |
| Chrome UI | **PASS** | 390 / 768 / 1440 px, focus bàn phím, vùng chạm ≥44 px. **10/10** đổi robot, **10/10** reconnect đường truyền, **10/10** offline/online của robot, **10/10** reload. Mỗi vòng phát hiện tối đa một socket đang mở và không gửi RPC khi robot offline. |
| Ghép thử Voice PR #1 | **PASS** | Tree ghép cục bộ `981cccfac0298aece65b3949497193a231236086` không xung đột. Cloud giống commit Studio đã test, Flutter giống bản P4 Final đã nghiệm thu và chạy lại **43/43**. [Voice PR #1](https://github.com/Hdchipeo/deskbot/pull/1) |
| Staging từ xa và DB-001 | **NOT_RUN / HOLD** | Chưa xác minh tài nguyên/auth staging độc lập. Smoke thiết bị thật và xác nhận deployment production cần phiên nghiệm thu riêng. Thiết bị, OTA, cấu hình Graphics và quota Gemini ở ngoài lượt test này. |

Ảnh và video được chụp từ Chrome với preview có nhãn fixture. `Studio_Before_390.png` chụp base trước sửa. Bộ ảnh sau sửa gồm `Studio_After_390.png`, `Studio_After_768.png`, `Studio_After_1440.png`, `Studio_Picker_390.png` và `Studio_Offline_390.png`. `Studio_Select_Reconnect_390.webm` ghi chuyển robot và phục hồi trạng thái. `Studio_Connection_Redacted_Log.txt` ghi tổng hợp điều kiện PASS.

## Rollback và bàn giao

- Thay đổi dùng các bảng registry/ownership đã có. Khi cần rollback, khôi phục Worker/UI build trước PR Studio hoặc revert PR Studio và regenerate dashboard. Các client cũ vẫn dùng endpoint hiện hành. Quy trình rollback production chưa chạy.
- Tích hợp tuần tự với Voice PR #1, đối chiếu lại merge HEAD rồi chạy regression vì cả hai PR còn mở. DB-001 cần bàn giao độc quyền và quyền nghiệm thu riêng theo kế hoạch Graphics. Gate production và P5 từ P4 Final tiếp tục HOLD.
