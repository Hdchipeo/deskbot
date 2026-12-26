# Danh sách nghiệm thu OTA cần thao tác trực tiếp

Trong đợt thử ban đầu, DB-002 là máy thử và DB-001 là máy đối chứng. Trước mỗi lượt mới, xác nhận lại thiết bị được phép thử, phiên bản và tình trạng cơ khí. Khi có cảnh báo kẹt servo hoặc nghiêng máy, dừng thử chuyển động cho đến khi kiểm tra thực tế. Các bước dưới đây dành cho phiên có người ở cạnh bo, sau khi thống nhất phiên bản thử và bảo đảm có phương án cứu qua USB.

| Bài kiểm thử | Thao tác tại bo | Tiêu chí đạt |
|---|---|---|
| OTA SD có chữ ký | Dùng gói có số build lớn hơn bản đang chạy. Chép update.bin, update.manifest và update.sig cùng bộ vào firmware/ trên SD. Reset, đợi khoảng 1 giây, giữ BOOT 2 giây rồi thả. | Log xác minh, ghi khe dự phòng, reboot và chuyển VALID sau tự kiểm tra. |
| Từ chối chữ ký sai trên bo | Dùng cùng gói thử nhưng thay đổi một byte của update.sig. Xác nhận BOOT. | Log báo OTA thất bại, khe đang chạy không đổi. Trả lại chữ ký thật sau thử. |
| Mất nguồn khi đang ghi | Khi có tiến độ ghi, cắt nguồn thật trên DB-002 rồi cấp lại. | Boot từ khe hợp lệ trước, không mất cấu hình. Update cuối báo lỗi hoặc rollback. |
| Mất nguồn ngay trước xác nhận | Cắt nguồn sau reboot và trước VALID. | Bootloader đánh dấu bản thử ABORTED, bản trước chạy ổn định. USB reset đã đạt trong phiên P1, thử cắt nguồn thật còn mở. |
| Mất Wi-Fi sau reboot | Tắt điểm phát Wi-Fi sau khi thiết bị đã chọn khe mới, quan sát reboot và khôi phục Wi-Fi. | Xác nhận offline khi kiểm tra cục bộ đạt, báo kết quả về Cloud khi nối lại. |
| Thiếu thẻ SD vật lý | Tắt nguồn, tháo thẻ, khởi động, thử OTA mạng trên DB-002. Gắn lại SD khi đã tắt nguồn. | Firmware, giao diện và model trong Flash vẫn khởi động. OTA mạng không phụ thuộc SD. |
| Quan sát cơ khí và âm thanh | Trước và trong OTA, quan sát cổ pan/tilt, màn hình, tiếng loa, lời gọi Nemo. Sau reboot thử hội thoại hai chiều. | Servo nhả an toàn khi cập nhật, màn hình báo trạng thái, không có rung, mất tiếng hoặc lỗi hội thoại. |
| Dữ liệu người dùng | So sánh lịch, Wi-Fi, ghép đôi, tên thiết bị, hiệu chuẩn, dữ liệu SD trước/sau. | Không bị mất hoặc thay đổi ngoài yêu cầu. |

Không giữ BOOT từ trước khi reset vì ESP32-S3 có thể vào chế độ tải qua USB. Không dùng ảnh phiên bản trùng hoặc thấp hơn bản đang chạy cho bài OTA thành công.

## Nghiệm thu từ xa còn lại trước khi mở rộng

- Hoàn thành đủ 10 lần OTA A/B liên tiếp theo tiêu chí đã đề xuất trong kế hoạch. Các lần nạp USB và đổi khe dùng để kiểm chứng bootloader không được tính là các lần OTA mạng hoàn chỉnh.
- Theo dõi tối thiểu 24 giờ sau bản pilot cuối cùng, đo SRAM/DMA, kết nối Cloud, trạng thái ứng dụng và lịch. Kiểm thử hội thoại có người quan sát là bài riêng.
- Chỉ mở rộng danh sách thiết bị được phép nhận release sau khi các bài thử trên đạt. Các bản phát hành pilot hiện được quản lý theo allowlist riêng cho deskbot-02.

## Chấm xanh micro (firmware 2.6.0-nemo.7)

- Bắt đầu voice chat và kiểm tra chấm xanh bên phải Dynamic Island khi Nemo thực sự nhận âm micro. Kết thúc voice chat và xác nhận chấm tắt.
- Thử Nemo đang trả lời ở chế độ realtime và chế độ ngắt micro khi phát tiếng. Chấm chỉ sáng khi voice processing đang chạy.
- Thử Dynamic Island thông báo (nhỏ, thường, lớn), Music Island và trạng thái không có thông báo. Chấm theo sát mép phải của pill, vẫn nằm trong màn tròn và không chặn cảm ứng. Bộ nhận từ khóa chờ Nemo không làm chấm xanh sáng.

## Icon thông báo ứng dụng (firmware 2.6.0-nemo.8)

- Dùng iPhone ANCS gửi thông báo Spotify, SoundCloud, YouTube Music, YouTube, Facebook/Messenger, Zalo, Messages/iMessage, Shopee, Lazada, TikTok, Gmail, Outlook, Bambu Handy, GitHub, Gemini, ChatGPT, Grab, Instagram, Techcombank, Teams và MoMo. Xác nhận mỗi badge đúng ứng dụng; nhấn thử khi Island nhỏ/thường/lớn.
- Android cần Nemo App có bộ package mới. Bật từng ứng dụng muốn chuyển thông báo trong Phone Bridge, đặc biệt ứng dụng tài chính. Kiểm tra lọc OTP theo cùng thiết lập hiện tại. Chưa có Android SDK trên máy build để tạo APK trong phiên này.
- Phát Spotify, SoundCloud và YouTube Music qua media session. Xác nhận biểu tượng ứng dụng riêng trong Music Island và màn hình nhạc, chấm xanh micro vẫn bám cạnh Island.
- Vector và ánh xạ app ID/bundle/package đã có kiểm thử host. Gói OTA đã ký số nemo.8 chưa được phát hành qua Cloud hoặc nạp bo.

## Firmware 2.6.0-nemo.9

- Đọc “Nemo” rồi nói yêu cầu ngay, không chờ âm báo. Quan sát chấm xanh micro khi capture bắt đầu, kiểm tra server nhận câu yêu cầu mà không có listen/detect hoặc wake-word audio. Thử tiếp hội thoại nhiều lượt, ngắt khi Nemo đang trả lời và lỗi kết nối.
- Để bo idle 15 phút trong điều kiện cho phép sleep; xác nhận chưa ngủ ở 5 phút, vào ngủ ở 15 phút, đánh thức lại bình thường. Ngưỡng tắt nguồn 30 phút giữ nguyên.
- Gửi thông báo TikTok, Nhạc và Gemini trên bo thật. So màu nền đen/đỏ/trắng và bốn nét Gemini, kiểm tra cả Music Island.

## Firmware 2.6.0-nemo.10 — Dynamic Island OTA

- Sau khi cài nemo.10, bắt đầu một OTA thử nghiệm có số build cao hơn trên DB-002. Xác nhận pill OTA hiển thị các giai đoạn chuẩn bị, tải (0–90%), xác minh (95%), khởi động lại (99%), tự kiểm tra, thành công (100%). Thanh tiến trình cập nhật liên tục và trạng thái kết thúc tự ẩn sau 5 giây.
- Thử mất kết nối trong lúc tải trên DB-002 và quan sát trạng thái thất bại; đảm bảo khe cũ chạy bình thường, Island nhạc/thông báo trở lại. Thử OTA khi thiết bị đang ngủ hoặc có nhạc, kiểm tra không che chấm micro khi quay lại hội thoại.
- Lần cập nhật từ nemo.9 lên nemo.10 chạy phần tải trong firmware cũ; giao diện mới chỉ có thể xuất hiện sau khi boot nemo.10. Cần một lượt OTA từ nemo.10 trở lên để nghiệm thu toàn bộ tiến trình.
- Trên app mới, thử hủy liên kết thiết bị thử đã chọn và thiết bị không được chọn, xác nhận các thiết bị khác trong tài khoản vẫn truy cập được. Thử ghép nối lại bằng mã trên thiết bị. Không thực hiện thao tác hủy liên kết thực tế với DB-001/DB-002 khi chưa có yêu cầu.

## Firmware 2.6.0-nemo.11

- DB-001 đã OTA thành công từ nemo.9 đến nemo.11. Khi thử OTA tương lai, giữ ổn định nguồn và tránh mở lại cổng serial USB trong giai đoạn boot tự kiểm tra, vì đã ghi nhận mở cổng trên Mac có thể reset ESP32-S3.
- Xác nhận thành công trên màn sau khi firmware được đánh dấu VALID. Bản mới giữ UI startup bình thường trong thời gian tự kiểm tra. Thử thanh tiến trình OTA khi thiết bị đang chạy nemo.11 và có release cao hơn.

## Firmware 2.6.0-nemo.12

- Đã hoàn thành OTA thực tế từ nemo.11 lên nemo.12 trên DB-001: 16%, 43%, 65%, rebooting 99%, VALID 100%. Test logic UI trên host đạt. Cần quan sát màn AMOLED khi thực hiện một lượt OTA có build cao hơn để xác nhận thanh tiến trình, màu, chữ tiếng Việt, ưu tiên Island và ẩn sau 5 giây. DB-002 giữ firmware, job nemo.9 cũ đã hủy ở 0%.
