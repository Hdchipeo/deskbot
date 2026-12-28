# Nemo Quick Start v1.2 · Private beta DB-001

**HOLD triển khai và phát hành.** PR #5 đã merge và CI của nhánh kết hợp đã PASS. Preflight production chưa đạt vì M5 đang soak trên DB-001. Worker dùng chung cho phiên WebSocket của robot. Cloudflare có thể khởi động lại Durable Object khi đổi mã, còn xuất D1 có thể chặn request. Trong phiên này chỉ đọc trạng thái production, ghim rollback và kiểm thử cô lập. [Cloudflare Durable Objects](https://developers.cloudflare.com/durable-objects/deployments/durable-objects-code-updates/) · [Cloudflare D1 export](https://developers.cloudflare.com/d1/best-practices/import-export-data/#export-an-existing-d1-database)

## SHA, CI và artifact

| Hạng mục | Kết quả | Bằng chứng |
| --- | --- | --- |
| Review và merge PR #5 | **PASS** | Source `7592287d81bcea5479897ff43c7e0dae515400c1`, PR head `cc00734b524ccb3d477d54b0d77f3d477b464fe4`, merge vào `integration/nemo-voice-graphics-v2` tại `46c64c570cd14145d938273f66e002c5dbc748df`. [PR #5](https://github.com/Hdchipeo/deskbot/pull/5) · [CI trước merge](https://github.com/Hdchipeo/deskbot/actions/runs/52201440970) · [CI sau merge](https://github.com/Hdchipeo/deskbot/actions/runs/52208330308) |
| Nhánh triển khai riêng | **PASS** | `beta/db001-quick-start` tạo từ `beta/db001-private-prod` HEAD `b52118599ef0e76d4ef684cd167abc30c3726465`. Merge nhánh integration tại `f6014363d355dec37b11c52771dc4d94ca934e17`, ứng viên `acca795bdb8b743c05d8e299a1a3c495c40cff67`. Workflow, firmware, Voice Gateway và nhánh RC1 không đổi. [Ứng viên](https://github.com/Hdchipeo/deskbot/commit/acca795bdb8b743c05d8e299a1a3c495c40cff67) |
| CI ứng viên Web/App/Cloud | **PASS** | 4/4 job, gồm Cloud + dry-run staging, Gateway DSP, Graphics host và Flutter. PR #6 là draft để chạy CI. SHA merge do GitHub dựng `947bc46e816abd1e57919bdf3133179d9d75c602` có tree giống ứng viên `56a81294bfb2768107b021c2d2d2ea77820f1260`. [CI beta](https://github.com/Hdchipeo/deskbot/actions/runs/52209647179) · [PR #6](https://github.com/Hdchipeo/deskbot/pull/6) |
| iOS unsigned, Sideloadly | **PASS** | [GitHub Actions](https://github.com/Hdchipeo/deskbot/actions/runs/52209639674) · [IPA](https://github.com/Hdchipeo/deskbot/actions/runs/52209639674/artifacts/18015348769). `NemoApp-unsigned.ipa` SHA-256 `d4ef9e3df0c37d9ebd896585aef2205aa4a3a5c9d7f084e695781f133cfb2566`. Provenance đúng `acca795`, gói 0.1.5. Cài Sideloadly **NOT_RUN**. |
| Android beta APK/AAB | **PASS** | [GitHub Actions](https://github.com/Hdchipeo/deskbot/actions/runs/52209645208) · [APK/AAB unsigned](https://github.com/Hdchipeo/deskbot/actions/runs/52209645208/artifacts/18014614569). Provenance và checksum đúng `acca795`. Lần 1 gặp Maven HTTP 429, lần 2 PASS. Đã ký và kiểm chữ ký APK test cục bộ. Cài trên điện thoại **NOT_RUN**. |
| Web/PWA ứng viên | **PASS** | `NemoWeb-DB001-acca795.tar.gz` SHA-256 `88237f89e1ada602b82990c9039536c2dac5f37f1c5c95319181d267344a1fa8`, giữ cục bộ ngoài Git. Đã build, dry-run Worker và kiểm tra static assets qua Wrangler local. 61 file Web ổn định giữ nguyên hash sau đóng gói beta. |


APK thử cục bộ `android-acca795/NemoApp-DB001-test.apk` có SHA-256 `0ccf4c23c99d410a8f94bac5356c5bc40a562fdeb31a7a658f140db01c4614ec`. APK unsigned `b1519a90c6a9541c3f1df75a9ddde5d72e89932c6cf0fb8d31299fa84d3fdaa3`, AAB unsigned `7e566418f00dfba1a90442d0608dabde01e19958c77efe4b29fba2ce460e3bd2`. Chứng thư thử nghiệm SHA-256 `5e4f8ea682663e4a8601d151bce10a54f26ed8246cfc9f0c1f7a2cd7bbd144a8`. Hai artifact ứng viên trên Actions được lưu đến 27/01/2027 UTC.

## Gate kiểm thử

| Gate | Trạng thái | Bằng chứng |
| --- | --- | --- |
| Cloud regression | **PASS** | 171/171. Kiểm tra default OFF, grant sai phiên bản/sai chủ/sai robot, cấm wildcard, ghi với epoch cũ, thu hồi khi đổi chủ và tách biệt cấu hình Voice Studio. |
| REST/WS tích hợp | **PASS** | 22 kiểm tra trên Worker thật với D1/DO local và robot fixture đã xác thực. Hai client đồng bộ ẩn/mở lại và tiến độ. Chỉ socket mở trial nhận xác nhận từ bản ghi STT mới. Fixture kiểm tra cả giả mạo event, timeout, reconnect, đổi robot và Gateway lease hết hiệu lực. |
| Flutter và giao diện | **PASS** | 52/52. Bố cục 320/390/768/1440 px, text scale 1.35, reduced motion, touch targets ≥44, Stop, reset khi đổi robot, fallback khi bị thu hồi quyền, và Voice Studio preview/Apply/ACK trên fixture. Theme hiện tại là Light. Analyze hoàn tất với 99 diagnostic mức info, 0 warning/error. |
| D1 migration 0013 và cô lập dữ liệu | **PASS** | Production read-only thấy `0001..0012`. Bản SQL M6-Pre đúng checksum `529269b1d92613fe325d80bbd79391d3ac008a949dd7ded79b3f3a5ad5e7fbe8`. Restore bản đó trong SQLite mới, áp dụng `0010..0012`, sau đó `0013`. 34 bảng cũ giữ nguyên schema và hash logic các hàng. `0013` chỉ thêm bảng/trigger, `integrity_check=ok`. Fixture kiểm tra trigger đổi chủ và restore độc lập. |
| Backup sát thời điểm triển khai | **PARTIAL** | Đã ghim bookmark Time Travel ngoài Git với checksum bản ghi `f82b67ca7c0ff1ed5e25bd885c7d31f5224b237ccf4da87a0c414ddac8fe09c5`. Xuất SQL production mới sau soak là **NOT_RUN**. [D1 Time Travel](https://developers.cloudflare.com/d1/reference/time-travel/) |
| Cửa sổ triển khai không gián đoạn soak | **FAIL** | M5 logger PID `18065` đang chạy trên DB-001, mốc 72 giờ dự kiến `2026-12-31T00:47:37Z`. Lần đọc 02:42:06 UTC ghi nhận 6.868 giây, 0 panic và 0 guard breach. M4 staging cũng còn chạy, vòng 214/576 OK lúc 02:38:11 UTC, 2 lỗi lịch sử. Worker production vẫn 100% `e018f8ab-ab1e-49ae-9275-f7a5147b98aa`. |
| Migration/Worker/Web và kích hoạt beta production | **NOT_RUN** | Giữ Cloud, Voice Gateway, PWA ổn định và RC1 staging đang phục vụ tại Worker `3c8bb987-0fb0-4922-8334-ace7633014f0` và ref `149e405f690e6eb76338fc76aad32644545c3196`. Không sửa secret, ghi D1, deploy hoặc thao tác DB-004. |
| Smoke DB-001 vật lý, Voice preview/Apply/ACK thật, rollback live | **NOT_RUN** | Không cài app, flash/OTA, gửi lệnh robot hoặc gọi Gemini Live trong vòng này. Xác nhận trên fixture không được dùng làm số liệu vật lý. |

## Hành vi và phạm vi phát hành

- `QUICK_START_BETA_ENABLE` mặc định `false`. `QUICK_START_BETA_ALLOWLIST` chỉ hợp lệ với một grant `<owner>:deskbot-01:<ownership_version>`. Server đối chiếu chủ và phiên bản sở hữu hiện hành. Production read-only xác nhận DB-001 ở epoch 1 lúc preflight. REST GET/PATCH, capability trong danh sách thiết bị, WS trial/notify và nguồn STT robot/Gateway đều qua gate. DB-004 và user khác giữ dashboard cũ và truy cập Voice Studio theo gate hiện hành.
- Client Web/App dùng cùng code và D1 theo owner/robot. Chỉ client thấy `quick_start_enabled: true` mới mở dashboard beta. Khi quyền bị thu hồi, client đóng panel và quay về dashboard thường. Scope và tiến độ v1.2 vẫn dùng schema `0013`.
- Giữ Control Plane hiện hành `https://deskbot-api.chotdiy.store` / `wss://deskbot-api.chotdiy.store` và hành vi Web cùng origin trên `nemo.chotdiy.store`. Gói [Web beta](https://nemo.chotdiy.store/app/db001-beta/) dành cho URL riêng, manifest cài đặt và Google OAuth quay lại đúng mount. URL beta chỉ hoạt động sau khi publish assets. Giữ `/app/` nguyên byte và giữ nguyên hai secret Voice Studio beta đang dùng. `GRAPHICS_V2_ENABLED=false`.
- Năm thao tác là **Gọi Nemo**, **Chạm một lần**, **Chạm hai lần**, **Vuốt ngang** và **Vuốt trán**. Gọi Nemo xác nhận bằng STT final khi trial còn hiệu lực. Bốn cử chỉ cảm ứng chỉ hiện **Xem cách làm** vì firmware hiện tại chưa gửi telemetry xác nhận. Checklist dùng kết nối, Wi-Fi và hội thoại thực. Mẫu thoại chỉ sao chép khi người dùng chọn. Hình minh họa dùng mắt Classic. [Đối chiếu firmware và UX v1.2](../nemo-quick-start-v1-2/Nemo_Quick_Start_V1_2_Release_Report.md)

## Ảnh kiểm tra

Ảnh chụp từ Flutter Web ứng viên, Worker fixture trên loopback. Mốc 2/5 và robot online là dữ liệu fixture. Bộ ảnh trước chỉnh giao diện nằm trong báo cáo v1.2.

| Viewport | Thu gọn | Mở hướng dẫn |
| --- | --- | --- |
| 320 px | [Tổng quan](screenshots/after-320-collapsed.png) | [Bottom sheet](screenshots/after-320-expanded.png) |
| 390 px | [Tổng quan](screenshots/after-390-collapsed.png) | [Bottom sheet](screenshots/after-390-expanded.png) |
| 768 px | [Tổng quan](screenshots/after-768-collapsed.png) | [Panel](screenshots/after-768-expanded.png) |
| 1440 px | [Tổng quan](screenshots/after-1440-collapsed.png) | [Panel](screenshots/after-1440-expanded.png) |

[Ngoài allowlist 390 px](screenshots/gate-off-390.png) · [Ngoài allowlist 1440 px](screenshots/gate-off-1440.png) · [Voice Studio trên cùng ứng viên, chưa có ACK](screenshots/voice-studio-390.png)

[Hoàn tất 390 px](screenshots/after-390-completed.png) · [Trước polish mobile](../nemo-quick-start-v1-2/screenshots/before-390-collapsed.png) · [Trước polish desktop](../nemo-quick-start-v1-2/screenshots/before-1440-expanded.png)

## Rollback đã ghim

Bundle, bản ghi Time Travel và gói app đã xác minh nằm ở `~/.nemo_bench_backups/db001_quick_start_preflight/`. Backup SQL lịch sử nằm ở `~/.nemo_bench_backups/prod_m6_pre/deskbot-nemo-db-pre-m6pre.sql`.

- **Worker và Web ổn định** dùng version `e018f8ab-ab1e-49ae-9275-f7a5147b98aa` với Voice Studio beta hiện hành. Đã lưu 61 file `/app/` ngoài Git. SHA-256 manifest `1e1fb4953d3119a13f33f8108bbad23105ecabae0d5c47fe4f1117b72a90a68c`. Các hash của `index.html`, `main.dart.js` và `flutter_bootstrap.js` khớp production. [Worker versions](https://developers.cloudflare.com/workers/versions-and-deployments/)
- **iOS trước Quick Start** dùng `29474a52a2dcaed82d88f2eaeeb133234eae1bf6`. Bản IPA cục bộ đã kiểm tra SHA-256 `2a7ca95f055e2f3ff2847885306b24f8fb9215a78474cde7fee69f050a47c34b`. [Artifact Voice Studio iOS](https://github.com/Hdchipeo/deskbot/actions/runs/52199480560/artifacts/18012116704)
- **Android trước Quick Start** đã xác minh từ `b521185`. Source App và workflow Android khớp `29474a5`. APK test và rollback dùng cùng package, versionCode và khóa thử nghiệm cục bộ. Việc cài đặt yêu cầu thiết bị Android thử có signer tương thích. [Quy trình kiểm chữ ký Android](https://developer.android.com/tools/apksigner) APK rollback ký thử SHA-256 `844c96f398db4815b6b740a9194fdc055db6f7acf95ec9b13a0c1808be4c1107`. [GitHub Actions](https://github.com/Hdchipeo/deskbot/actions/runs/52209645282) · [APK/AAB unsigned](https://github.com/Hdchipeo/deskbot/actions/runs/52209645282/artifacts/18014993987)
- **D1** giữ migration additive `0013` khi quay lại Worker cũ để bảo toàn tiến độ nếu bật lại. Chỉ phục hồi SQL vào sandbox để kiểm tra. Trường hợp mất dữ liệu cần quy trình phục hồi D1 riêng vì restore cả DB ảnh hưởng cả fleet.

## Điều kiện tiếp tục

1. Xác nhận M4/M5 đã kết thúc và có cửa sổ không ảnh hưởng soak. Đọc lại Worker 100%, baseline Web, revision Voice Studio và epoch của DB-001. Kiểm tra lại scope theo chủ hiện hành, flag Graphics V2 và backup SQL mới có checksum. Thử restore backup mới vào SQLite/D1 cô lập. Khoá phiên bản ứng viên và gói rollback trước khi ghi production. Nếu HEAD beta production đã đổi, tích hợp lại trên HEAD mới và chạy lại CI/build.
2. Trong cửa sổ đó, áp dụng `0013` rồi chuyển Worker production sang bản Quick Start OFF, kèm đúng assets ổn định. Xác nhận Voice Studio vẫn hoạt động và Quick Start bị từ chối trên REST/WS. Publish assets tại `/app/db001-beta/`, sau đó mới kích hoạt bản Worker với `QUICK_START_BETA_ENABLE=true` và grant owner + DB-001 + epoch đã rà soát. Ghi lại version ID cho cả hai mốc và kiểm tra người ngoài scope bằng read-only. Giữ nguyên Gateway, staging, app ổn định và cấu hình firmware.
3. Owner nghiệm thu trên DB-001 thật. Kiểm tra Tổng quan, Stop, năm thao tác, ẩn/mở lại, tiến độ tải lại trên Web và App, offline/reconnect và lần thử hết hạn. Kiểm tra preview Voice ở mẫu đã duyệt, Apply và đối chiếu ACK phiên kế tiếp với Desired gồm device, epoch, revision và snapshot hash. Ghi nhận phiên nào thực sự tạo ACK. Hội thoại Gemini Live chỉ chạy trong ngân sách đã duyệt.
4. Nếu gate thất bại sau khi kích hoạt, tắt riêng Quick Start bằng bản Worker Quick Start OFF đã ghim. Nếu có regression Control Plane hoặc Web, rollback toàn bộ Worker về `e018f8ab-ab1e-49ae-9275-f7a5147b98aa` và kiểm tra `/app/`, WS/Voice Studio. Trên thiết bị thử, trở lại bản app Voice Studio đã ghim. Xác nhận mất capability Quick Start, và kiểm tra app cũ mở được Overview. Vòng này rollback live **NOT_RUN** vì chưa kích hoạt.
5. Chỉ đề xuất **GO** cho bước chuẩn bị release tiếp theo khi tất cả gate production và smoke DB-001 PASS. Trạng thái hiện tại **HOLD**.
