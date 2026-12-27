# Nemo Quick Start

- Nhánh `feat/nemo-quick-start`, worktree riêng tại `~/.codex/worktrees/nemo-quick-start`.
- Base `5fcff71bd89cd951749cc23c06ceed6a1905293c` từ HEAD của `integration/nemo-voice-graphics-v2`.
- Commit triển khai `f038e09bb3019f3dbd5348a6be2eb9cedd57e80d`.
- `integration/nemo-voice-graphics-v2` và `release/nemo-unified-rc1` vẫn trỏ đến commit gốc. Không có thay đổi firmware, flash DB-001, push nhánh, deploy production hay ghi D1 từ xa.

## Triển khai

Web Nemo, iOS và Android dùng chung màn hình Tổng quan Flutter. Checklist dùng dữ liệu Cloud. Phần hướng dẫn nhận diện board từ tổ hợp trường telemetry của firmware Deskbot đã audit. Lượt thử dùng ảnh Nemo có sẵn và minh họa 2,6 giây, có chế độ tĩnh theo cài đặt reduced motion.

| Bước | Tín hiệu cập nhật |
| --- | --- |
| Kết nối robot | Robot đã ghép nối và thuộc tài khoản đăng nhập. |
| Wi-Fi | Phiên Cloud đang hoạt động của robot đã xác thực gửi telemetry phù hợp với board Deskbot Wi-Fi. Đây là mốc đã kết nối ít nhất một lần trong kỳ sở hữu hiện tại. Trạng thái ngoại tuyến vẫn hiển thị riêng. |
| Hội thoại đầu tiên | Có bản ghi giọng nói người dùng và phản hồi của trợ lý cùng phiên voice. Xiaozhi dùng phiên WebSocket robot để giới hạn phạm vi vì session ID bản ghi chỉ phân theo ngày. |
| Nemo nghe giọng bạn | Có bản ghi giọng nói người dùng đã hoàn tất từ robot hoặc Voice Gateway có lease ownership hợp lệ. |
| Thử một tương tác | Có bản ghi giọng nói người dùng hợp lệ trong lượt thử đã mở bằng nút **Thử ngay**. |

Tùy chọn **Ẩn/Mở lại hướng dẫn** lưu trong D1 theo tài khoản và robot. REST kiểm tra quyền sở hữu và phiên bản sở hữu. Các client đồng bộ qua thông báo trên WebSocket, rồi đọc lại API. Khi robot chuyển chủ hoặc tài khoản bị xóa, dữ liệu Quick Start cũ được dọn theo trigger và khóa ngoại.

Nút **Thử ngay** cho giọng nói mở cửa sổ nghe event tối đa 20 giây trên phiên WebSocket hiện tại. ACK mở lượt thử không phải xác nhận. Dấu ✓ đòi hỏi event giọng nói hoàn tất, có timestamp hợp lệ sau lúc mở lượt và khớp robot, quyền sở hữu, phiên kết nối và lượt thử. Khi mất kết nối hoặc đổi robot, người dùng có thể mở lượt mới. Chọn câu mẫu chỉ hiện cách nói tại robot.

## Audit firmware và API tại integration HEAD

| Thao tác có trong mã | Điều kiện và phản hồi | Xác nhận trong Quick Start |
| --- | --- | --- |
| Gọi “Nemo” | Từ khóa cấu hình `NEMO` trên MultiNet6. Wake word mở hoặc điều khiển hội thoại theo trạng thái, sau đó STT có thể tạo bản ghi lời nói. | ✓ cho lời nói đã nhận. Wake word đứng riêng chỉ có hướng dẫn. |
| Chạm một lần | CST9217 phân vùng mặt và mắt. Khi rảnh, mắt có thể nháy và Nemo phản ứng theo vùng. Khi đang nói, chạm một lần có thể ngắt lời. Nhiều chạm đơn liên tiếp có hiệu ứng riêng. | Hướng dẫn. |
| Chạm hai lần | Mở hoặc chuyển trạng thái hội thoại, hoặc ưu tiên dừng báo thức, nhạc, kịch bản/media đang chạy. | Hướng dẫn. |
| Vuốt trái hoặc phải | Khi rảnh, mắt liếc theo hướng vuốt. Jukebox đổi bài. Ngoài Jukebox, trái có thể chuyển kịch bản, phải có thể dừng kịch bản hoặc đổi theme mắt. Hướng dẫn minh họa vuốt trái. | Hướng dẫn. |
| Vuốt chậm trên trán | Vuốt bắt đầu ở vùng trán từ 160 ms và 18 px trở lên có thể kích hoạt biểu cảm và tiếng rừ rừ trong trạng thái phù hợp. | Hướng dẫn. |
| Vuốt xuống từ mép trên | Mở bảng cài đặt nhanh của robot khi màn hình đang ở ngữ cảnh phù hợp. | Ghi nhận trong audit. |
| Nút BOOT | Bấm một lần để chuyển trạng thái hội thoại khi rảnh, dừng nhạc/báo thức khi đang phát, hoặc vào cấu hình Wi-Fi lúc khởi động. Bấm đúp đổi AEC chỉ trong build bật `CONFIG_USE_DEVICE_AEC` và khi rảnh. | Hướng dẫn bấm một lần khi rảnh. |
| Sleep/wake | Timer tiết kiệm điện có điều kiện theo nguồn và trạng thái hệ thống. Chạm màn hình đánh thức chế độ ngủ nhẹ. Gõ bàn hai lần bằng IMU có thể đánh thức khi cấu hình cho phép. | Hướng dẫn chạm đánh thức. Cloud hiện không có event riêng cho chuyển trạng thái này. |
| IMU QMI8658 | Classifier có nhấc/đặt, nghiêng/lật, lắc, gõ bàn hai lần, lắc khi báo thức, đẩy đầu khi servo nhả, và phát hiện rơi, va đập, kẹt servo. Phản ứng phụ thuộc hiệu chuẩn, ngữ cảnh và cấu hình. Có log/đọc trạng thái dùng cho chẩn đoán. | Ghi nhận trong audit, không dùng các bài thử tác động lên IMU. |
| Proximity | Board và cấu hình đã audit không khai báo cảm biến proximity. Không tìm thấy thao tác đưa tay lại gần trong luồng firmware/API đã kiểm tra. | Không đưa vào hướng dẫn. |

Nguồn đối chiếu gồm [cấu hình wake word](../../../firmware/sdkconfig.defaults.deskbot), [board Deskbot](../../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/esp32-s3-touch-amoled-1.75-deskbot.cc), [xử lý chạm](../../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_display.cc), [classifier cảm ứng](../../../components/deskbot_eyes/src/deskbot_touch_gesture.cpp), [classifier IMU](../../../components/deskbot_imu/include/deskbot_imu_types.h), [Xiaozhi STT](../../../firmware/xiaozhi-esp32/main/application.cc), [Worker](../../../cloud/deskbot-cloud/src/worker.mjs) và [Voice Gateway API](../../../cloud/deskbot-cloud/src/nemo_voice_api.mjs).

## Kết quả kiểm thử

| Kiểm tra | Kết quả |
| --- | --- |
| `flutter analyze --no-fatal-infos` | Qua. Không có lỗi hay cảnh báo mức warning. Flutter 3.50.1 báo lint mức info, gồm deprecation của các import Material/Cupertino. |
| `flutter test --reporter expanded` | 46/46 qua. Fixture Quick Start kiểm tra 320 px với text scale 1,35 và reduced motion, mobile, desktop, phát event sai lượt, timeout, offline, reconnect, đổi robot, ẩn/mở lại và chọn câu mẫu. |
| Cloud `npm run build` và `npm test` | Build qua, 164/164 test qua. Có kiểm tra hai tài khoản, hai robot, ownership cũ, event đến muộn, Gateway lease và xóa dữ liệu khi chuyển chủ. |
| Cloud `npm run test:runtime:config` | Qua trên Wrangler loopback với D1/R2 cục bộ, hai client WebSocket và robot fixture. Kiểm tra đồng bộ, Progress từ telemetry/STT, xác nhận đúng lượt, và hồi quy ghép đôi, lịch, mắt, mic, phụ đề và đổi phiên. |
| Web release cục bộ | Build JS thành công. Chụp Chrome 1440 × 1000 và 390 × 844. Kiểm tra WebAssembly báo các import cũ từ `flutter_secure_storage_web`. |
| iOS và Android native | Đã thử build. Máy thiếu Xcode đầy đủ và Android SDK, nên chưa xác minh được build native hoặc thiết bị thật. |

Ảnh dùng cùng bản Web build từ commit triển khai, một tài khoản fixture và một robot fixture với hai bước đã hoàn thành. Mobile được cuộn nhẹ để thấy cả ba mục. [Desktop](nemo-quick-start-desktop.png) · [Mobile](nemo-quick-start-mobile.png)

Từ gốc repo, có thể chạy lại bản xem trước cục bộ bằng fixture dưới đây, sau khi cài dependency Flutter và Cloud. Mở [bản xem trước](http://127.0.0.1:18783/?oauth_code=preview) khi server đang chạy.

```sh
(cd app/nemo_app && flutter build web --release --no-web-resources-cdn \
  --dart-define=NEMO_API_URL=http://127.0.0.1:18783 \
  --dart-define=NEMO_WS_URL=ws://127.0.0.1:18783)
node cloud/deskbot-cloud/tests/fixtures/nemo_quick_start_preview.mjs
```

## Hạn chế và đề xuất merge sau RC1

- Các gesture cục bộ vẫn chỉ có hướng dẫn vì firmware hiện tại không phát event Cloud tương ứng. Không lấy `voice_state` hay ACK RPC để suy ra gesture thành công.
- Firmware chưa nhận diện được qua telemetry chỉ hiện checklist. Robot đã từng có telemetry phù hợp vẫn xem được hướng dẫn khi ngoại tuyến. Các mốc thoại bắt đầu ghi nhận từ khi Worker mới hoạt động. Gateway thiếu lease hoặc bản ghi thiếu timestamp hợp lệ có thể vẫn phục vụ hội thoại thường, nhưng không xác nhận lượt thử.
- Sau khi chốt M4 RC1, cập nhật nhánh theo integration và chạy lại CI. Áp dụng migration cộng thêm `0013` trên staging trước Worker/Web. Kiểm tra build iOS và Android bằng CI sẵn có và chạy smoke trên robot staging được phép, gồm hai phiên Web/App song song, hai chế độ voice nếu có, mất Wi-Fi và đổi chủ. Merge vào integration khi các phép thử qua.
- Nếu cần quay lui trên staging, quay lại client trước rồi Worker. Bảng D1 cộng thêm có thể giữ nguyên trong quá trình quay lui.
