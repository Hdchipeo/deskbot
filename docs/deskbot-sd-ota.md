# Deskbot-2 · Hai khe OTA và tài nguyên microSD

Kết quả tối ưu SRAM, DMA và kiểm thử hội thoại trên bo (tệp cục bộ `docs/deskbot-voice-memory-2026-12-17.md`) cập nhật các số đo sau lần kiểm tra này.

## Chuyển từ bảng phân vùng cũ

Bản dành cho Waveshare ESP32-S3 Touch AMOLED 1.75 Deskbot dùng riêng `firmware/xiaozhi-esp32/partitions/v2/deskbot-16m.csv`. Giữ NVS ở 0x9000, otadata ở 0xD000, phy_init ở 0xF000 và khoảng trống 64 KiB trước ứng dụng.

| Vùng | Offset | Kích thước |
| --- | --- | --- |
| ota_0 | 0x020000 | 0x580000 (5,5 MiB) |
| ota_1 | 0x5A0000 | 0x580000 (5,5 MiB) |
| assets | 0xB20000 | 0x4E0000 (4,875 MiB) |

Lần đầu chuyển từ layout 0x3F0000 cần sao lưu toàn bộ 16 MiB và kiểm tra bản sao bằng esptool verify-flash. Bảo vệ bản sao như thông tin đăng nhập vì có dữ liệu NVS. Dùng nguồn ổn định và nạp đồng bộ qua USB. Không dùng OTA app, app-flash hoặc ảnh ghép từ layout cũ cho lần chuyển đổi. Lệnh flash ghi bootloader, bảng phân vùng, otadata ban đầu, ota_0 và assets. Không dùng erase-flash. OTA sau đó chỉ cập nhật ứng dụng, giữ nguyên assets, NVS và bảng phân vùng.

Để kiểm tra OTA đã ký, đặt `NEMO_RELEASE_KEY` trỏ tới khóa ký được phép ở ngoài Git. Build thiếu khóa xóa manifest và chữ ký cũ khỏi thư mục đóng gói. Từ thư mục gốc, chạy `./firmware/build_deskbot.sh build size` rồi `python3 tools/firmware_checks/test_deskbot_sd.py` (cần C++17, pkg-config và libcrypto). Khi chuyển layout trên bo đã sao lưu, dùng `./firmware/build_deskbot.sh -p PORT flash`. Thay PORT bằng cổng của bo. Xác nhận offset trong build/flash_args trước khi ghi.

## Cập nhật từ thẻ, không cần Wi-Fi

1. Chọn gói đã ký cùng board, layout, assets tương thích và số build cao hơn bản đang chạy. Kiểm tra `firmware/xiaozhi-esp32/build/deskbot-sd.zip` rồi sao lưu các tệp sẽ thay trên microSD FAT32. Chép đồng bộ `update.bin`, `update.manifest` và `update.sig` vào thư mục `firmware/` ở gốc thẻ. Nếu chỉ cập nhật font, chép riêng thư mục `fonts/`.
2. Khởi động với BOOT thả ra. Khi serial 115200 báo `Hold BOOT`, giữ BOOT khoảng 1,5 giây rồi thả trong cửa sổ 6 giây. Nếu không dùng serial, bắt đầu giữ khoảng một giây sau reset rồi thả sau hai giây. Giữ BOOT từ trước reset có thể vào chế độ tải qua USB.
3. Giữ nguồn ổn định và thẻ trong máy khi ghi. Firmware kiểm tra phiên bản, layout, digest và chữ ký trước khi cập nhật khe dự phòng. Nếu thiếu chữ ký hoặc xác minh thất bại, kiểm tra lại cả bộ tệp.
4. Sau reboot, tránh mở lại cổng serial có thể gây reset trong lúc tự kiểm tra. Chờ trạng thái `VALID`, xác minh số build, kết nối và cấu hình. Nếu có rollback, dừng triển khai và kiểm tra nguyên nhân theo [checklist OTA](fleet/nemo-ota-physical-checklist.md).
5. Sau khi xác nhận thành công, có thể dọn cả ba tệp cập nhật khỏi thẻ. Giữ bản gói đã ký ở nơi lưu trữ phát hành.

## Hoạt động khi thiếu thẻ

Flash chứa MultiNet6 tiếng Anh cho Nemo, Noto Basic 30, các font Noto Sans 16/20/24/30 và tài nguyên mặc định. Khi mount thất bại, firmware bỏ qua OTA từ SD và các lựa chọn trên thẻ. Không tự format. Font mở rộng, nhạc, media, ghi âm và kịch bản lưu riêng trên SD cần có thẻ. Chức năng hội thoại qua dịch vụ vẫn cần kết nối mạng.

## Quyết định kiến trúc

Giữ hai khe bootable để có thể rollback ngay cả khi thẻ bị mất. Cách dùng một ứng dụng và một recovery đòi hỏi cơ chế phục hồi riêng. Dành 4,875 MiB cho assets để giữ model tại chỗ. Trình build tách chỉ mục LVGL và CRC từng glyph vào app, chép nguyên tệp Noto Common 2.609.092 byte ra SD. Font cơ bản được tra trước, ký tự bổ sung đọc theo nhu cầu với cache 16 mục trong PSRAM (8.256 byte dữ liệu và ID). Lựa chọn này tăng kích thước app và có thể phát sinh độ trễ đọc thẻ khi gặp ký tự mới, đồng thời tránh nạp toàn bộ font vào PSRAM. Nếu đã chọn rõ font khác hoặc flash qua NVS, lựa chọn đó được giữ. Khi không đọc được glyph mở rộng, chữ cơ bản vẫn dùng được.

## Kết quả ngày 17/12/2026

- Đọc lại và đối chiếu đủ 16 MiB trước chuyển đổi. ESP-IDF v6.0.2 build thành công. Firmware 4.240.736 B, dư 1.526.432 B mỗi khe. Assets 4.032.940 B, dư 1.078.868 B. DIRAM tĩnh 171.039 B.
- Bản chuyển đổi tạm lấy đúng tệp Noto từ vùng assets cũ, kiểm tra CRC32, chép sang SD và đọc lại 2.609.092 B đúng CRC32. Sau khi unmount bằng phần mềm trước khởi tạo màn hình và audio, bo chạy đến Health ở giây 36 với SD=OFF, có giao diện, model mn6_en và lời nhắc Nemo. Chưa tháo thẻ vật lý.
- Bản chính thức không chứa mã chuyển đổi tạm. Đã nạp qua USB, kiểm tra lại digest của bảng phân vùng, app và assets. ELF bắt đầu bằng 07b4ad9f5. Bo nhận font SD, 50 scenario, 24 bản nhạc, 165 âm thanh và giải mã khối audio SD đầu tiên. Nạp MultiNet6 từ Flash thành công.
- Bộ test host báo 182 bài, bỏ qua 4 do thiếu thư viện. Test riêng kiểm tra bảng phân vùng, gói assets và 6.847 mục chỉ mục font. Mô phỏng API ESP-IDF với mã OTA thật kiểm tra thiếu tệp, sai digest, khác layout, thiếu xác nhận, trạng thái chờ, lỗi ghi và đọc lại, cập nhật thành công, ảnh trùng và xác nhận offline.
- Chưa thử đổi khe bằng nút BOOT, cắt nguồn giữa chừng, rollback trên thiết bị, kiểm tra trực quan mọi glyph hoặc xác nhận hội thoại hai chiều. Cả hai lần boot có một log i2s_channel_disable khi kênh chưa bật. Cần theo dõi riêng đường audio và biên SRAM dưới tải.
- Trong 51 giây quan sát bản chính thức, không thấy reset ngoài lần khởi động do nạp USB. Tại giây 24,9 hệ thống phát hiện Nemo. Trong lúc gửi âm thanh có 5 lỗi EspUdp errno=12. Giây 33 DMA còn 6.955 B, PSRAM 633.504 B. Giây 48 internal còn 11.503 B, mức tối thiểu tổng hợp theo vùng là 247 B. Chưa xác định nguyên nhân từng lỗi và chưa xác nhận hội thoại ổn định. Bản này giữ nguyên bộ đệm DMA màn hình 16 dòng đôi.
