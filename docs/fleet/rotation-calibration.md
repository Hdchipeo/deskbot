# Xoay màn hình và hiệu chuẩn thủ công trên DB-002

Để đo IMU và thử nhanh hai servo, xem [hiệu chuẩn một chạm](one-tap-calibration.md). Dùng hướng dẫn dưới đây khi cần đặt tư thế ngủ hoặc giới hạn cơ khí.

## Đặt lại tư thế ngủ

1. Trên firmware hiện tại, vuốt xuống từ mép trên, mở **IMU** và bấm **Hiệu chuẩn** nếu chưa hiện hướng dẫn. Nút **Xoay 90°** đã ẩn. Góc lắp vẫn có thể cấu hình qua MCP `self.deskbot.display_rotation`.
2. Chờ màn hình báo đã ngắt PWM. Cố định đế, dùng tay chỉnh đầu nhìn thẳng và cúi về tư thế ngủ. Không cố vặn nếu thấy lực cản.
3. Bấm **Hiệu chuẩn**, giữ yên khoảng một giây cho đủ 50 mẫu. Nếu đầu rung, đặt lại rồi bấm lần nữa. Chờ thông báo đã lưu.
4. Chọn **Servo** nếu cần đo giới hạn. Nếu chỉ đặt tư thế ngủ, thả tay rồi bấm **Đóng**. Sau khi đóng có khoảng chờ hai giây trước khi cho phép chuyển động.

Nếu đóng trước khi lưu sau khi xoay, PWM vẫn bị khóa kể cả sau khi khởi động lại. Vuốt xuống, mở **IMU** để hoàn tất. Muốn đo lại mà không xoay, mở **IMU**, bấm **Hiệu chuẩn** để vào hướng dẫn, đặt đầu rồi bấm lần nữa. Tư thế ngủ là mốc cảm biến và không thay đổi xung trung tâm servo.

## Đo giới hạn

Mở **IMU → Servo**. Chỉ dùng khi biết tâm cơ khí tương ứng với xung trung tâm đã cấu hình. Không có cảm biến vị trí trục trên MG90S. Các góc hiển thị là ước lượng từ chuyển động đầu, không xác định được chặn cứng hay xung trung tâm. Giữ đế và thân cố định suốt quá trình. Đưa đầu đến từng vị trí bằng tay, dừng trước chặn, chờ nút sáng rồi xác nhận.

1. Đặt tâm cơ khí, đầu thẳng ngang. Ghi tâm.
2. Quay trái, giữ đầu ngang. Ghi góc.
3. Qua tâm sang phải. Ghi góc.
4. Đưa cả hai góc về gần 0° (±4°). Giữ yên khoảng một giây để tự chuyển bước hoặc bấm **Tiếp tục**.
5. Cúi xuống trong phạm vi cho phép. Ghi góc.
6. Ngẩng lên qua tâm. Ghi góc.
7. Về giữa, giữ yên để Nemo tự mở phần xem lại các góc đề xuất. Bấm **Lưu** khi đồng ý. Để hủy, đưa về tâm và thả tay trước khi bấm **Đóng**.

Mỗi biên ngang cần ít nhất 10°, mỗi biên dọc ít nhất 8°. Nếu cơ cấu không cho phép thì hủy. Yaw dùng tích phân vận tốc góc quanh trục trọng lực và có thể trôi. Mỗi trục có 90 giây riêng và hiển thị thời gian còn lại. Thời gian đọc hướng dẫn trước khi ghi tâm và xem lại kết quả không tính vào hai khoảng này. Nếu mất mốc trong phần cúi/ngẩng, Nemo giữ kết quả ngang. Bấm **Đo lại**, đặt đầu ở giữa và bấm **Ghi tâm** để tiếp tục phần dọc. Phần mềm lấy phía hẹp hơn cho hai chiều ngang, trừ 5° mỗi phía. Dọc trừ 3° ở mỗi biên. Giới hạn không được vượt cấu hình hiện có hoặc khoảng gốc ngang ±65°, dọc −20° đến +30°. Không tự chạy servo tìm chặn. Các giới hạn lưu ở deskbot_cfg/servo_cal_v1 kèm CRC và đọc lại sau ghi.

## Kiểm tra bản sửa

CO5300 dùng thứ tự quét gốc, lệch cột 6 px. Xóa vùng nhớ 480 × 466 một lần khi khởi động. LVGL xoay các dải RGB565 và đổi tọa độ chạm. Dùng một dải vẽ và một dải xoay thay cho hai dải vẽ. Cần quan sát tốc độ hiển thị và sọc trên kính ở cả bốn góc, thử vuốt, chạm, bật lại nguồn và kiểm tra các giới hạn khi đã thả tay.

Kiểm thử máy tính đã đạt với deskbot_sim --smoke-test và bài thử dưới đây, chạy từ thư mục gốc dự án.

```sh
B=firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot
c++ -std=c++17 -Wall -Wextra -Werror -I"$B" -Icomponents/deskbot_imu/include -Icomponents/deskbot_motion/include tools/fleet/test_manual_calibration.cpp -o /tmp/deskbot-manual-test
/tmp/deskbot-manual-test
```
