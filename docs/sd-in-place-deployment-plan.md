# Nạp bundle qua robot, không tháo thẻ SD

Ngày 14/12/2026. Người dùng xác nhận thẻ ở trong robot. Dùng đường TLS Deskbot Cloud → `sd_pull` firmware → SDMMC hiện có; không ghi ổ Colorful đang gắn Mac, không đổi auth hoặc deploy Worker.

1. Host CLI đọc bundle, giới hạn đường dẫn, lập danh sách runtime (50 DBS, 88 voice, SFX được tham chiếu và config/index). Có chế độ full cho toàn bộ 1095 file khi cần. SHA/ACK phải khớp file ID, path và số byte; HTTP stage xong chưa phải ghi SD xong.
2. Staging vào `deploy/<bundle-hash>/tree/`, có journal tiếp tục sau gián đoạn. Stage-only đọc lại mọi file đã ghi khi resume. Apply đọc lại mẫu staging (metadata, voice, DBS), rồi luôn ghi bản đang dùng từ file cục bộ và đọc lại/hash toàn bộ; không lấy dữ liệu để kích hoạt từ bản sao staging hoặc riêng journal host.
3. Trước kích hoạt, đọc registry được firmware báo trực tiếp. Nếu thiếu khả năng/khác hash, chỉ stage, không thay thư viện đang chạy. Nạp firmware mới vẫn cần USB hoặc một kênh OTA hợp lệ sẵn có; upload SD không tự thay firmware.
4. Apply: sao lưu các file sẽ thay và mọi scenario cũ ra host; chỉ sau khi sao lưu đủ mới dừng cảnh, ghi marker `installing`, cập nhật runtime và bỏ scenario cũ ngoài danh sách 50. Giữ nguyên file âm thanh/media khác, NVS và calibration.
5. Đọc lại/hash dữ liệu SD trước khi ghi registry marker cuối. Mất kết nối/mất nguồn giữa chừng giữ marker chưa hợp lệ, không báo thành công hoặc kích hoạt một nửa. Journal cho phép chạy lại; bản backup cho phép phục hồi. Đây là transaction fail-closed, không tuyên bố atomic cho cả thư mục FAT.
6. Kiểm thử CLI bằng thiết bị giả lập và lỗi ACK/hash/offline trước khi chạy thật. Ghi nhận upload thật riêng với flash/activation. Chỉ xác nhận deployed sau readback + registry + rescan đúng 50.

## Sử dụng CLI

Chạy từ gốc dự án. Đặt biến `ID` theo robot đích đã đối chiếu. Kiểm tra kết quả `--inspect` trước khi ghi. Thông tin đăng nhập lấy từ `.env.local` của Cloud và không ghi vào journal.

```sh
# Chỉ lập danh sách, không kết nối hoặc ghi SD.
node cloud/deskbot-cloud/scripts/deploy_sd_bundle.mjs --bundle scenarios/dist/library50_voice_v5
# Kiểm tra robot và thẻ; không ghi.
node cloud/deskbot-cloud/scripts/deploy_sd_bundle.mjs --inspect --device "$ID"
# Staging, sao lưu, xác minh từng file, rồi mới kích hoạt.
node cloud/deskbot-cloud/scripts/deploy_sd_bundle.mjs --bundle scenarios/dist/library50_voice_v5_runtime --apply --device "$ID"
```

Chạy lại cùng lệnh và journal để tiếp tục sau mất kết nối. Thư mục `library50_voice_v5_runtime` là overlay 164 file/1.2 MB: 50 DBS, 88 voice, 22 SFX và 4 file metadata. Nó cần các index/media toàn cục đã có trên SD, không phải ảnh thẻ đầy đủ; không thay các index âm nhạc, GIF hoặc theme cá nhân. Bundle đầy đủ là `library50_voice_v5`, dùng `--full` chỉ khi muốn đồng bộ toàn bộ nội dung của nó. Không chạy hai uploader đồng thời cho cùng robot.

Khi journal thiếu một mục ở giữa các file đã cài, client tính lại hash trực tiếp trên SD trước khi quyết định ghi lại; chỉ khôi phục mục journal nếu size/hash khớp nguồn cục bộ. Bước dọn scenario cũ đọc danh sách mỗi thư mục một lần và chỉ xoá file ngoài danh sách đích đã có bản sao lưu được xác minh trên Mac. Hai bước này giảm truyền lặp khi tiếp tục một lượt cài bị gián đoạn, vẫn kiểm tra toàn bộ file đang dùng trước marker cuối.

Lỗi mở/đọc/ghi HTTPS tạm thời, timeout xác nhận và HTTP 408/429/5xx được thử lại tối đa ba lần với khoảng nghỉ tăng dần. Mỗi lần ghi lại chỉ gửi cùng dữ liệu vào cùng đường dẫn, dùng file staging ID mới; firmware vẫn ghi tạm, kiểm tra SHA và gửi ACK riêng. Không thử lại việc xoá file, đổi cấu hình, lỗi thiếu file hoặc ACK sai ID/path; các kiểm tra hash và marker kích hoạt vẫn giữ nguyên.

## Khả năng truyền qua USB

Firmware hiện dùng USB Serial/JTAG làm console phụ (`CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG=y`), chưa có giao thức nhận file hoặc USB mass storage. Việc Mac thấy `/dev/cu.usbmodem…` không có nghĩa thấy thẻ SD như một ổ đĩa. Lượt nạp này dùng USB để flash, còn dữ liệu SD đi qua Wi-Fi/TLS và được MCU ghi bằng SDMMC.

Có thể bổ sung giao thức file qua USB serial trong một thay đổi riêng: phiên truyền có giới hạn đường dẫn/kích thước, khối dữ liệu có CRC và ACK, offset để tiếp tục, SHA-256 toàn file, ghi file tạm rồi rename dưới mutex SD. Giữ việc đọc/ghi ngoài các tick mắt, servo và audio; dừng phát asset đang được thay trước khi kích hoạt. Cách này không cần tháo thẻ hoặc Internet. Chưa triển khai hay kiểm chứng chức năng USB file transfer trong lượt này.

## Nạp font CBIN riêng

```sh
# Xem danh sách/kích thước trước khi ghi.
node cloud/deskbot-cloud/scripts/upload_sd_fonts.mjs
# Ghi assets/sd_fonts/*.bin vào /sdcard/fonts/ trên robot.
node cloud/deskbot-cloud/scripts/upload_sd_fonts.mjs --apply --device "$ID"
```

CLI sao lưu các font trùng tên trước khi thay, yêu cầu ACK ghi SD, đọc lại từng file để so SHA-256 và kiểm tra danh sách font do firmware cung cấp. Journal ở `scenarios/dist/deployment_fonts/<device>/progress.json` cho phép chạy lại cùng lệnh khi gián đoạn. Không đổi font đang chọn hoặc cấu hình subtitle/NVS. Thực hiện nối tiếp với uploader bundle, không chạy đồng thời cho cùng thiết bị.

## Sửa kết nối SD bị kẹt khi nạp font

Quan sát phần cứng: log `SD pull GET ... fonts/be_vietnam_16.bin` không tới bước `Established new connection` trong hơn 120 giây, trong khi mắt/audio/health vẫn chạy. Host đã timeout; task Cloud đang chặn bên trong HTTP `Open`. Wrapper HTTP hiện có chỉ áp dụng `SetTimeout` cho việc chờ phản hồi; TLS `Connect` dùng cấu hình không có deadline cấp ứng dụng (`esp_tls_cfg_t.timeout_ms = 0`).

Quyết định: chỉ chuyển HTTP pull/push SD của custom board sang `esp_http_client` với timeout kết nối/I/O tường minh 20–30 giây, kiểm tra chứng chỉ bằng certificate bundle. Giữ nguyên WebSocket, auth, đường dẫn, mutex SD, ghi file tạm, SHA/ACK và giao thức RPC. Không sửa managed/vendor code, tick, NVS hoặc servo. Native HTTP không tạo task nhận TLS phụ cho từng file; cleanup do chính worker truyền file sở hữu.

Kiểm chứng: build IDF 6.0.2 và kiểm tra phân vùng app; kiểm tra adapter truyền đúng Content-Length, xử lý short write/error và cleanup; sau đó ghi/đọc lại 12 font thật, tiếp tục backup/apply bundle bằng journal. Thiếu phản hồi, hash sai hoặc thiếu font trong danh sách firmware vẫn phải dừng và không báo thành công. Cần theo dõi heap/stack trong log thật vì thay đổi transport có thể đổi mức dùng RAM tạm thời.

## Xác minh nội dung trực tiếp từ SD (protocol 2)

Trong lượt tiếp tục, HTTPS push của metadata voice 186.927 byte bị peer reset liên tiếp; truyền lại nguyên file làm chậm việc xác minh. Bổ sung RPC chỉ đọc `sd_hash`: firmware mở file thực trên SD, tính SHA-256 toàn bộ bằng buffer 4 KB dưới mutex SD, rồi trả path/size/hash. Không nhận hash kỳ vọng từ host và không dùng cache của lượt tải xuống.

CLI protocol 2 đối chiếu kết quả này với SHA/size cục bộ cho từng file. Stage-only bổ sung tải byte của các mẫu registry/DBS/voice về Mac; apply dùng hash đọc mới từ SD. Lệnh hash đã được đối chiếu với hai nội dung thay đổi trên cùng file thật, byte đọc về Mac, việc xoá file, đường dẫn không hợp lệ và toàn bộ metadata 186.927 byte. Lỗi hash, sai kích thước, thiếu file và ACK sai tiếp tục dừng giao dịch. Marker cuối chỉ ghi sau khi mọi file đã được xác minh. Giữ nguyên bản JSON metadata đầy đủ, codec, tài nguyên, NVS và cấu hình người dùng. `sd_hash` chạy trong worker Cloud, không thêm I/O vào tick mắt/servo/audio. Build và nạp phần app giữ nguyên vùng NVS; kiểm chứng bằng cả file thật và các ca lỗi client.

## RAM màn hình khi bật BLE

Một phiên khác đã nạp firmware bật BLE trong lúc triển khai SD. Log thực cho thấy RAM nội bộ còn 4.839–6.255 byte, minimum 3.891 byte. Màn hình được cấp buffer trước khi BLE khởi tạo, nên thử cấp double buffer 32 dòng vẫn thành công dù RAM còn lại về sau quá sát.

Chọn double buffer 16 dòng khi bật NimBLE, fallback 12 dòng đôi / 16 dòng đơn. Với 466 px RGB565, hai buffer 16 dòng tiết kiệm `466 × 2 × (32−16) × 2 = 29.824` byte RAM nội bộ. Nhánh tắt Bluetooth giữ các mức 32/24 dòng đôi và 20 dòng đơn cũ. Độ phân giải 466×466, rounder chẵn 2 px, theme/config mắt và NVS giữ nguyên. Đánh đổi là nhiều DMA transaction hơn mỗi khung hình; cần kiểm tra FPS, heap và hiển thị CO5300 trên robot sau nạp. Cách này giữ chức năng BLE hiện có trong bản kết hợp voice/SD thay vì phải dùng bản riêng tắt radio.

## Phản hồi WebSocket lớn và Pong

Sau khi thu log độc quyền, phát hiện `SSL send timeout, sent 4096 of 7401 bytes` cho phản hồi RPC 7.393 byte, khiến worker reconnect và các lệnh kiểm tra nhỏ phía sau mất phản hồi. TLS output buffer cấu hình 4.096 byte. Dùng API fragmentation có sẵn `WebSocket::Send(data, size, false, fin)` để gửi JSON thành frame tối đa 1.024 byte, giữ nguyên byte và một thông điệp text khi peer ráp lại. Không sửa managed/vendor code hoặc giao thức JSON của dashboard.

Đăng ký `OnPing` để luồng nhận chỉ chép tối đa 125 byte vào mailbox cố định; worker trả Pong. Cách này tránh gửi lồng từ callback nhận TLS trong lúc worker đang gửi phản hồi. Mọi mảnh lỗi vẫn đóng/reconnect socket; không tiếp tục thông điệp dở. Kiểm thử sender thực với biên 1 KB/64 KB/256 KB, UTF-8, FIN, lỗi giữa thông điệp và mailbox; sau build cần kiểm tra RPC `list_scenarios` lớn và các RPC nhỏ ngay sau đó trên robot.

Liveness cũng cập nhật khi nhận data frame hợp lệ từ kết nối TLS đã xác thực, tránh timeout Pong tạo lại một luồng RPC vẫn đang hoạt động. Ping 15 giây và deadline im lặng 45 giây vẫn giữ nguyên; kiểm thử cả việc RPC tiếp tục hoạt động và việc mất lưu lượng thật phải reconnect.
