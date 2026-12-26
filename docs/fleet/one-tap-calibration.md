# Hiệu chuẩn IMU và kiểm tra servo

## Cách dùng

Đặt Nemo trên bàn phẳng, chừa chỗ để đầu xoay và gật. Khi Nemo đang rảnh, chọn **Hiệu chuẩn** ở một trong hai nơi.

- Trên Nemo, vuốt xuống từ mép trên và chạm **Hiệu chuẩn** cạnh **Phụ đề**.
- Trên app Nemo, mở **Tùy chỉnh → Hiệu chuẩn IMU và kiểm tra servo** rồi chạm **Hiệu chuẩn**. Giữ kết nối đến khi có kết quả.

Nemo đếm ngược 3 giây. Thả tay, giữ bàn yên và theo dõi trên màn hình. Nemo lấy 50 mẫu liên tiếp để đo độ lệch con quay, thử xoay ngang rồi cúi/ngẩng nếu đủ điều kiện. Cả chu trình mất khoảng 11 giây trong mô phỏng. Nếu bàn rung, Nemo sẽ lấy lại mẫu. Nhấn **Dừng** trên màn hình Nemo hoặc trên app đã bắt đầu phiên để hủy.

| Kết quả | Cần làm gì |
| --- | --- |
| Đã hiệu chuẩn IMU và cả hai servo phản hồi tốt | Đã lưu. Có thể đóng màn hình. |
| Đã lưu IMU, chưa có giới hạn | [Đặt mốc lần đầu trong IMU → Servo](rotation-calibration.md), sau đó chạy lại nếu muốn thử servo. |
| Đã lưu IMU, chưa thử servo | Đợi Nemo rảnh rồi mở lại cài đặt nhanh và nhấn Hiệu chuẩn khi đầu đã ổn định ở giữa. Kiểm tra giới hạn đã lưu nếu khoảng chuyển động quá hẹp. |
| Servo đã khóa | Kiểm tra vật cản và cơ cấu. Khi đầu có thể di chuyển tự do, mở **IMU → Servo**, đo và lưu lại giới hạn để mở khóa. Không cố vặn khi thấy lực cản. |
| Mất tín hiệu, nguồn yếu hoặc Nemo đang bận | Kiểm tra cảm biến, nguồn và hoạt động đang chạy trước khi thử lại. |

## Phạm vi và điều kiện

- Giữ nguyên mốc ngủ, hướng lắp, tâm PWM và giới hạn servo. Không tự tìm chặn. MG90S không cung cấp góc trục tuyệt đối. Mỗi trục được thử theo hai chiều riêng biệt, về mốc sau từng lần. IMU đo độ dịch chuyển tương đối và xác nhận chiều thứ hai ngược chiều thứ nhất. Phép thử không phát hiện được việc đảo đồng thời cả hai chiều của một trục.
- Chỉ thử khi đã khôi phục cấu hình servo hợp lệ từ NVS hoặc vừa lưu bằng tay, PWM đang hoạt động, đầu gần giữa và mỗi phía còn ít nhất 6° cho lệnh 5°. Sau 12 giây mở bảng nhanh, firmware có thể đã ngắt PWM. Trường hợp chưa rõ tư thế xuất phát chỉ đo IMU.
- Trong lúc thử servo, firmware đặt cờ khóa trong NVS. Hủy, mất mẫu, hết thời gian giữ kết nối hoặc lỗi chuyển động khi đang thử sẽ giữ khóa qua khởi động lại. Nếu chưa vào bước thử servo thì không đặt khóa này. Dữ liệu IMU mới chỉ được ghi khi kết thúc thành công, gồm cả trường hợp bỏ qua servo có thông báo. Ghi ô dự phòng, đọc kiểm tra CRC và chuyển ô đang dùng.
- RPC `auto_calibration` qua kết nối thiết bị đã ghép đôi nhận `start`, `status`, `cancel`. Hai lệnh sau cần mã `session` do thiết bị cấp. Chỉ có một phiên. App hỏi trạng thái sau mỗi 600 ms, kết nối lại chỉ hỏi phiên cũ. Thiết bị dừng phiên từ app khi quá 3,5 giây không nhận truy vấn. Phiên trên thiết bị hoạt động độc lập với app.

## Kiểm thử

Từ thư mục gốc, dùng lệnh sau để thử bộ ước lượng và MotionEngine với cảm biến giả lập.

```sh
B=firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot
c++ -std=c++17 -Wall -Wextra -Werror -I"$B" -Icomponents/deskbot_imu/include -Icomponents/deskbot_motion/include -Icomponents/deskbot_eyes/include tools/fleet/test_auto_calibration.cpp components/deskbot_motion/src/deskbot_motion.cpp -o /tmp/nemo-auto-test
/tmp/nemo-auto-test
(cd app/nemo_app && flutter test)
```

Trước khi phát hành cần kiểm chứng trên bo với nguồn servo thật, gồm độ lặp lại, ngưỡng rung, thời gian dừng, ngắt kết nối, mất điện lúc ghi NVS và phục hồi khóa. Không dùng kết quả mô phỏng làm số đo của máy thật.
