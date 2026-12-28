# Nemo Quick Start v1.2 · Release report

| Mốc | Giá trị |
| --- | --- |
| Ứng viên Web/PWA, iOS, Android và CI | `7592287d81bcea5479897ff43c7e0dae515400c1` trên `feat/nemo-quick-start` |
| Base PR | `integration/nemo-voice-graphics-v2` tại `5fcff71bd89cd951749cc23c06ceed6a1905293c` |
| RC1 đối chiếu | `release/nemo-unified-rc1` tại `149e405f690e6eb76338fc76aad32644545c3196` |
| PR | [#5 · Nemo Quick Start v1.2](https://github.com/Hdchipeo/deskbot/pull/5) |
| Quyết định | **GO cho review PR. HOLD private beta và production.** |

## Thay đổi

- Tổng quan dùng card Nemo với avatar, kết nối, pin, chi tiết thiết bị và một hàng điều khiển kịch bản. Stop có vùng chạm 48 dp. Trạng thái hội thoại chỉ hiện khi có thông tin bổ sung như đang nghe, đang nói hoặc đang ngủ.
- Card **Khám phá Nemo** hiển thị tiến độ thực và **Tiếp tục**. Ẩn hoặc đạt 5/5 thu thành một dòng **Hướng dẫn nhanh**. Menu ẩn nằm trong panel. Mobile dùng bottom sheet, desktop dùng dialog.
- Hướng dẫn có đúng năm thao tác gồm gọi Nemo, chạm, chạm hai lần, vuốt ngang và vuốt trán. Minh họa lớn hơn, chạy 2,8 giây và có khung tĩnh khi giảm chuyển động. Mắt dùng kiểu Classic. Vuốt ngang minh họa chiều sang trái. Nút xác nhận dành cho lời nói có event thật, còn thao tác cảm ứng dùng **Xem cách làm**.
- Controller Quick Start, Worker, REST/WebSocket, migration và firmware có diff rỗng so với nền v1. Câu mẫu chép vào clipboard. Kiểu mắt của robot và trạng thái Graphics V2 không được chỉnh bởi Quick Start.

## Xác minh phần mềm

| Hạng mục | Kết quả | Bằng chứng |
| --- | --- | --- |
| Flutter analyze và regression | **PASS** | `flutter analyze --no-fatal-infos` và **51/51** test. Vùng chạm ≥44 dp, 320/390/768/1440 px với text scale 1,35, đổi robot, offline/reconnect, timeout, tiến độ, ẩn/mở lại, Stop và reduced motion. |
| Cloud build và test | **PASS** | `npm run build`, **165/165** test. |
| Worker/D1/WebSocket | **PASS** | **22/22** kiểm tra Wrangler loopback. Hai client đồng bộ theo owner/robot, client ngoài scope bị từ chối. Lượt thử chỉ nhận xác nhận từ bản ghi giọng nói hoàn tất, đã xác thực, khớp lượt. Robot và Gateway ở đây dùng fixture. |
| Web/PWA build và ảnh trước/sau | **PASS** | Chrome fixture loopback trên bốn viewport. Build với base href `/app/` tải Overview và manifest qua route PWA thật trên fixture. Theme sản phẩm hiện cấu hình sáng. |
| Migration 0013, backup và restore | **PASS · local** | Test trên schema 0012 có bản ghi owner, robot và lịch. Tạo snapshot SQLite, áp dụng 0013, kiểm dữ liệu trước/sau và quyền đọc/ghi, mở bản snapshot để đối chiếu dữ liệu cũ và chạy `PRAGMA integrity_check`. SHA-256 SQL `f19b9e13d5fc17c0c7fe3c1ad6e031c9559ec912ce776597343f07177119a005`. |
| Tương thích RC1 | **PASS · kiểm tra mã và merge tree** | `git merge-tree --write-tree` sạch với RC1, tree `7d564f5310c31a88c4c470195de8870f71264861`. Phần biến động của RC1 gồm cấu hình và fixture staging riêng. Giữ API RC1 chạy trên schema additive, cập nhật backend trước client mới ở môi trường thử. |
| Staging preflight | **PARTIAL** | Validator, rollback planner và Wrangler deploy **dry-run** qua. Chế độ `--strict-provisioned` báo **FAIL** với placeholder Access AUD và D1 ID trên nhánh tính năng. Báo cáo RC1 có G6 trước đây. Ứng viên v1.2 chưa chạy backup, apply migration hoặc rollback trên remote. |
| Unified CI | **PASS · 4/4 job** | [Nemo Unified CI Gates](https://github.com/Hdchipeo/deskbot/actions/runs/52199880788) |
| Android compile | **PASS · attempt 2** | Attempt 1 **FAIL** khi runner giải nén NDK r28c (28.2.13676358). Retry cùng SHA tạo được APK/AAB unsigned. [CI Android](https://github.com/Hdchipeo/deskbot/actions/runs/52199826116) · [Artifact](https://github.com/Hdchipeo/deskbot/actions/runs/52199826116/artifacts/18011952423) |
| iOS compile | **PASS** | Build, đóng gói và tải IPA unsigned lên Actions thành công. [CI iOS](https://github.com/Hdchipeo/deskbot/actions/runs/52199826065) · [Artifact](https://github.com/Hdchipeo/deskbot/actions/runs/52199826065/artifacts/18011778747) |
| Bản ký, cài và test trên điện thoại | **NOT_RUN** | Giai đoạn compile gate tạo artifact unsigned. Nghiệm thu native cần artifact ký dành cho endpoint beta. |

GitHub ghi nhận cả hai artifact unsigned theo đúng SHA ứng viên. SHA-256 của archive Android là `22dd1d2a71d0a72152296062a44f4515829150980ad517f2e8197396dbdac4aa`. SHA-256 của archive iOS là `baad061ade7bb9efac8cc48bf00a4cf0fab28a5027863d17a22436f45d5669f2`. Đây là build compile gate, cần build lại với endpoint private beta và chữ ký phù hợp khi mở gate thiết bị.

## Preflight private beta và production

| Hạng mục | Kết quả | Quyết định |
| --- | --- | --- |
| Đường Control Plane tới DB-001 trong beta cô lập | **FAIL** | U2.3 cố định địa chỉ Control Plane production và vô hiệu hóa bridge nếu địa chỉ trong NVS khác mặc định. M5 ghi cùng kết quả trên DB-001. Đổi endpoint Voice Gateway qua runtime không đổi đường Cloud. [M5 Early Smoke](https://github.com/Hdchipeo/deskbot/blob/149e405f690e6eb76338fc76aad32644545c3196/docs/graphics/Nemo_M5_Early_Smoke_Report.md) · [M5-A.2](https://github.com/Hdchipeo/deskbot/blob/149e405f690e6eb76338fc76aad32644545c3196/docs/graphics/Nemo_M5_A_2_Voice_iOS_Test_Report.md) |
| Cách ly owner + DB-001 | **PARTIAL** | Ownership API được xác nhận trên fixture. Chưa chứng minh được một endpoint beta từ xa chỉ nhận đúng owner và DB-001 trên phần cứng hiện tại. |
| RC1 soak và Graphics V2 | **PARTIAL** | Đọc log quan sát RC1 tại cycle 195, `2026-12-28T01:02:09Z`, chương trình soak vẫn tiến. M5-A.2 ghi nhận DB-001 đã về V2 OFF. Lượt này chỉ đọc bằng chứng và chưa xác minh lại V2 trên robot. |
| Backup/apply migration 0013 và rollback tại đích beta | **NOT_RUN** | Chờ có môi trường beta được xác minh, tách khỏi RC1 soak. |
| Deploy Web/PWA beta, cài app và test DB-001 | **NOT_RUN** | **HOLD** theo gate Control Plane và cách ly. Luồng xác nhận phần cứng phải dùng sự kiện từ DB-001. |
| Release production | **NOT_RUN** | **HOLD** đến khi nghiệm thu DB-001 và chốt GO riêng. |

Vòng này giới hạn ở worktree tính năng, GitHub draft/compile và fixture cục bộ. Các thao tác trên Worker/D1 từ xa, DB-001, DB-004 và firmware đều ở trạng thái **NOT_RUN**.

## Kế hoạch bật beta và quay lui

1. Trước khi mở beta, xác minh một đường Control Plane được phê duyệt cho DB-001, một owner có quyền, và Worker/D1/R2/DO tách khỏi production và RC1 soak. Chặn người ngoài allowlist ở web và API, thử từ chối owner thứ hai và robot ngoài scope bằng fixture. Xác định cửa sổ có người quan sát, quyền dùng DB-001 và đọc lại V2 OFF.
2. Ghim SHA nguồn, phiên bản Worker và bộ asset Web/PWA ổn định. Export D1 của đích beta vào kho riêng, ghi checksum và thử phục hồi sang DB cô lập. Xác minh danh sách migration trước khi áp dụng riêng 0013. Chạy kiểm tra schema và owner trước khi cập nhật Web. [D1 CLI](https://developers.cloudflare.com/d1/cli-commands/#d1-migrations-apply)
3. Triển khai Worker/Web tại đích beta đã dự kiến. Dùng GitHub Actions để build app theo SHA đã duyệt, trỏ endpoint beta và ký cho thiết bị được phép. Thử Web/PWA sau cập nhật, iOS/Android, hide/sync, đổi scope, mất Wi-Fi/reconnect và xác nhận sau lời nói thật từ DB-001. Giữ V2 OFF và đường điều khiển của thiết bị khác ngoài phạm vi.
4. Nếu có sai scope, mất tiến độ hoặc lỗi reconnect/ACK, thu hồi quyền truy cập beta và trở về phiên bản Worker/Web/PWA/app đã ghim. Xác minh cache/service worker sau rollback và hai client đọc cùng trạng thái. Giữ bảng 0013 để bảo toàn tiến độ. Worker rollback không hoàn nguyên D1. Nếu dữ liệu thực sự hỏng, phục hồi từ backup sang DB beta cô lập, xác minh rồi mới quyết định chuyển binding. [Cloudflare Worker rollback](https://developers.cloudflare.com/workers/versions-and-deployments/rollbacks/)
5. Sau khi smoke DB-001 và rollback beta đạt, ghi kết quả để chuẩn bị release production. Đợt triển khai diện rộng cần quyết định riêng.

## Ảnh trước/sau

Ảnh trước lấy từ v1.1 đã chụp với cùng fixture hai bước hoàn thành. Ảnh sau dùng build Web từ SHA ứng viên. Widget test kiểm text scale 1,35 riêng trên bốn viewport.

| Viewport | Trước thu gọn | Trước mở | Sau thu gọn | Sau mở |
| --- | --- | --- | --- | --- |
| 320 × 720 | [Ảnh](screenshots/before-320-collapsed.png) | [Ảnh](screenshots/before-320-expanded.png) | [Ảnh](screenshots/after-320-collapsed.png) | [Ảnh](screenshots/after-320-expanded.png) |
| 390 × 844 | [Ảnh](screenshots/before-390-collapsed.png) | [Ảnh](screenshots/before-390-expanded.png) | [Ảnh](screenshots/after-390-collapsed.png) | [Ảnh](screenshots/after-390-expanded.png) |
| 768 × 1000 | [Ảnh](screenshots/before-768-collapsed.png) | [Ảnh](screenshots/before-768-expanded.png) | [Ảnh](screenshots/after-768-collapsed.png) | [Ảnh](screenshots/after-768-expanded.png) |
| 1440 × 1000 | [Ảnh](screenshots/before-1440-collapsed.png) | [Ảnh](screenshots/before-1440-expanded.png) | [Ảnh](screenshots/after-1440-collapsed.png) | [Ảnh](screenshots/after-1440-expanded.png) |

[Hướng dẫn nhanh sau khi đạt 5/5](screenshots/after-390-completed.png)
