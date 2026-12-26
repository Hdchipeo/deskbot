# Cấp danh tính Deskbot qua USB

## Mốc triển khai ngày 17/12/2026

- A đã sao lưu Flash 16 MiB, D1, firmware và gói SD cũ ngoài Git. Khớp ảnh app cũ với Flash tại 0x20000. Đã ghi và verify riêng app ở ota_0. Giữ nguyên assets, NVS hiện hữu và OTA kép 5,5 MiB. ELF mới `20b555466`, SHA-256 app `42ec725e5a3d0272310e59a5a60ca9e2fcf580ad60697c98fbe165cd31c086e2`.
- Cloud đã áp dụng migration 0002. Chỉ A từng được phép dùng hash khóa cũ trong giai đoạn chuyển tiếp. Đã ghi khóa v2 qua USB, đọc lại NVS, chuyển D1 sang v2 và xóa biến DEVICE_PAIR_SECRET trên Worker. Đã kiểm tra chủ và liên kết MCP vẫn tồn tại. Sau reset A online, 4/4 RPC get_status thành công. Kiểm tra GET một file không tồn tại trả 401 với khóa cũ và 404 với khóa mới.
- Chưa đăng ký B, chưa thay đổi thẻ. Hai thiết bị kiểm thử dùng D1, R2 và Durable Objects cục bộ. Chưa xác minh độc lập tài khoản trên điện thoại, agent XiaoZhi và dữ liệu phía MCP Hub. Chưa đo lại hội thoại trên bản này.
- Không dùng lại build cũ, bản sao NVS, ảnh Flash hay gói OTA trước ngày chuyển đổi để nhân bản. Không lưu khóa trong Git, thẻ SD, biến dashboard, chat hoặc nhật ký. Tệp cấp khóa và bản sao Flash chứa dữ liệu nhạy cảm. Lưu riêng theo bo trong kho có kiểm soát truy cập.

## Đăng ký bo mới sau khi duyệt P2

Cần Python có pyserial trong môi trường ESP-IDF v6.0.2, Wrangler có quyền D1 và cáp USB dữ liệu. Thực hiện từ gốc repo. Các biến ID, MAC, PORT lấy từ sổ kiểm kê và USB thực tế. Đặt PRIVATE trỏ tới thư mục riêng bên ngoài repo, quyền 0700. Kiểm tra đúng tài khoản Cloudflare và DB đích trước mỗi lần chạy. Bỏ mạng Wi-Fi trên bo mới cho tới khi hoàn tất cấp phát.

```bash
umask 077
python -m serial.tools.list_ports -v
KEY="$PRIVATE/$ID-v1.json"
python tools/fleet/provision.py generate "$KEY" --device "$ID" --mac "$MAC"
python tools/fleet/provision.py reserve "$KEY" > "$PRIVATE/reserve.sql"
(cd cloud/deskbot-cloud && wrangler d1 execute deskbot-nemo-db --remote --file="$PRIVATE/reserve.sql")
```

D1 phải tạo đúng một dòng pending. Khi trùng MAC, ID hoặc hash, dừng để đối chiếu. Không ghi USB khi chưa giữ chỗ. Bo phải chạy firmware sạch. Lệnh usb reset bo, kiểm tra số sê-ri USB và MAC do firmware đọc, gửi khóa trong cửa sổ khởi động trước Wi-Fi. Chỉ dùng cổng vật lý tin cậy. Người có quyền truy cập USB có thể ghi lại khóa cùng ID. MAC giúp tránh nhầm bo, không chứng thực phần cứng.

```bash
python tools/fleet/provision.py usb "$KEY" --port "$PORT"
```

Chờ dòng NVS verified đúng ID. Nếu thiếu xác nhận, kiểm tra lại cáp, MAC, phiên bản firmware, ID đã cấp và ứng dụng chiếm cổng. Có thể gửi lại cùng tệp. Khi đúng bo đã xác nhận, mới chạy tiếp.

```bash
python tools/fleet/provision.py activate "$KEY" > "$PRIVATE/activate.sql"
(cd cloud/deskbot-cloud && wrangler d1 execute deskbot-nemo-db --remote --file="$PRIVATE/activate.sql")
```

Đối chiếu D1 bằng truy vấn chỉ đọc bên dưới. Không dùng số dòng thay đổi làm bằng chứng duy nhất vì trigger cũng có thể thay đổi mã ghép.

```sql
SELECT device_id,key_version,state,expires_at FROM device_credentials ORDER BY device_id;
```

Sau khi active, cho phép kết nối Wi-Fi. Kiểm tra thiết bị đúng ID trên Studio và get_status trước khi ghép qua app. Không ghép MCP tự động. Thiết bị mới giữ pending_link cho tới khi có liên kết được kiểm chứng. Khi bỏ ghép, chỉ chủ trước được ghép lại cho đến khi có quy trình chuyển chủ và dọn dữ liệu.

## Đổi khóa và khôi phục

1. Xác nhận bản ghi active và phiên bản N, chuẩn bị sao lưu riêng. Tạo tệp mới qua generate với cùng ID, MAC và `--version` bằng N+1. Giữ tệp cũ trong lúc chuyển đổi.
2. Dùng usb với tệp mới. Sau xác nhận NVS, dùng rotate với tệp mới để tạo SQL, thực thi như activate. D1 kiểm tra ID, phần cứng, trạng thái và phiên bản cũ. Bo có thể offline ngắn trong khoảng này.
3. Nếu D1 chưa đổi, thử lại SQL sau khi kiểm tra phiên bản hoặc nạp lại tệp cũ qua USB. Nếu D1 đã đổi, nạp lại đúng tệp mới. Không hạ phiên bản, không bật lại khóa chung. Nếu mất khóa, cấp phiên bản tiếp theo khi còn quyền vận hành bo. Khôi phục nguyên Flash chỉ cho đúng bo gốc ngoại tuyến, sau đó nạp app sạch và khóa hiện hành.
4. Khi thu hồi vĩnh viễn, dùng revoke với tệp hiện tại để tạo SQL. Nếu mất tệp, quản trị viên D1 có thể đặt state='revoked' theo đúng ID, MAC và phiên bản đã đối chiếu. Không tái dùng ID hoặc MAC đã thu hồi. Phiên cũ bị chặn khi có tin nhắn hoặc lệnh tiếp theo. Kiểm tra trạng thái D1 và thử lại bằng khóa cũ.

## Kiểm tra trước khi phát hành

Bài kiểm tra SD yêu cầu gói đã ký. Chuẩn bị `NEMO_RELEASE_KEY` trỏ đến tệp khóa riêng bên ngoài repo trong môi trường ký được phép. Build thiếu khóa sẽ loại bỏ chữ ký cũ trong thư mục đóng gói.

```bash
./firmware/build_deskbot.sh build size
python tools/fleet/check_release.py firmware/xiaozhi-esp32/build "$KEY"
python tools/fleet/test_provision.py
python3 tools/firmware_checks/test_deskbot_sd.py
npm --prefix cloud/deskbot-cloud run build
npm --prefix cloud/deskbot-cloud test
npm --prefix cloud/deskbot-cloud run test:runtime:config
```

Bước build chuẩn quét khóa cũ từ môi trường hoặc tệp cục bộ nếu có và đối chiếu app với update.bin trong ZIP. Khi kiểm tra phát hành riêng có thể truyền nhiều tệp khóa sau đường dẫn build. Máy CI công cộng chỉ dùng khóa giả. Phép quét chuỗi chỉ phát hiện giá trị đã biết. Không đưa khóa sản xuất lên CI.

## Đăng ký DB-002 ngày 17/12/2026

- Thẻ SD DESKBOT-02 (FAT32 8 GB): chép 1.108 tệp theo Bước 2, `shasum -c` với sd-base-v5.sha256 đạt 1108/1108, không thiếu và không dư. verify-bundle OK, registry `a6a198b3…24f3`.
- Bo B: ESP32-S3 r0.2, PSRAM 8 MB, Flash 16 MB. Đã sao lưu Flash gốc ngoài repo. Đã xóa NVS, nạp bootloader, bảng phân vùng, otadata, app SHA-256 `42ec725e…86e2` (ELF `20b555466`) và assets, cả năm vùng đều verified. Khi không thẻ: Flash Fallback, Cloud tắt. Khi có thẻ: mount OK, 50 cảnh, pack âm thanh deskbot_core.
- D1 remote: reserve tạo đúng một dòng pending, USB trả `NVS verified: deskbot-02`, activate thành công. D1 có deskbot-01 v2 active và deskbot-02 v1 active. Sau reset, bo báo `id=deskbot-02, enabled=1`.
- Tại ngày 17/12 chưa làm cấu hình Wi-Fi, kiểm tra Studio và get_status, ghép app, XiaoZhi, MCP (B giữ pending_link) và ma trận nghiệm thu Bước 3.

Ngày 18/12 đã kiểm tra kết nối Cloud và get_status của cả hai bo. Xem biên bản P2 (tệp cục bộ `docs/fleet/p2-2026-12-18.md`). DB-002 sau đó đã ghép chủ Nemo và MCP riêng. Xem biên bản P3 và P4 (tệp cục bộ `docs/fleet/p3-p4-2026-12-18.md`).
