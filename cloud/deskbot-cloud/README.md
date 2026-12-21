# Deskbot Studio

## Lịch sử triển khai

Trong đợt 11–13/12/2026, dashboard đã được nâng cấp giao diện, tối ưu trên điện thoại và sửa đồng bộ cấu hình. Báo cáo chi tiết nằm trong thư mục cục bộ `design/`. Kiểm tra phiên bản thực tế trên Cloudflare trước khi triển khai hoặc quay lui.

## Chạy preview

Dùng Node.js 26 cho môi trường phát triển hiện tại:

```sh
npm --prefix cloud/deskbot-cloud ci
npm --prefix cloud/deskbot-cloud run build
npm --prefix cloud/deskbot-cloud run preview
```

Mở [Tổng quan](http://127.0.0.1:19881/#home), [Kịch bản](http://127.0.0.1:19881/#ctrl) hoặc [Tài nguyên](http://127.0.0.1:19881/#sd). Đổi cổng bằng `PREVIEW_PORT=19882 npm --prefix cloud/deskbot-cloud run preview`.

Preview chỉ lắng nghe loopback, không đọc `.env.local`, không proxy production, không điều khiển robot thật. Banner luôn ghi rõ dữ liệu minh họa; nút Thử mất kết nối giúp kiểm tra offline/reconnect. Fetch, XMLHttpRequest và WebSocket đều được giả lập bởi `scripts/preview-fixture.js`, chỉ chèn bởi server preview. WAV demo là một giây im lặng. Reload đặt lại dữ liệu mẫu.

## Nội dung bản nâng cấp theo review

- **Nền tảng:** nút active/disabled có màu riêng cho nền sáng/tối, chữ STUDIO tương phản với header, 35 icon Lucide inline SVG thay glyph dễ lỗi, nhãn tiếng Việt và bố cục thẻ stretch. Thanh điều hướng nhanh chuyển vào luồng trang để không che CTA; banner kết nối có nút mở trang chẩn đoán.
- **Tổng quan:** hero ngắn hơn, thanh điều khiển nhanh, telemetry bốn thẻ, pin đổi màu theo ngưỡng. Nhãn theme mắt tách khỏi sound pack. Phần giới thiệu/12 ảnh thật nằm trong mục mở rộng; gallery một hàng cuộn riêng.
- **Kịch bản:** badge chủ đề, nút phát/dừng trên thẻ, trạng thái sau ACK; 8 swatch màu minh họa theme và hộp chọn GIF/hình nền từ microSD. Giữ tìm kiếm category/tag/tên tiếng Việt và thời lượng lệnh 12 giây.
- **Tài nguyên:** chip thư mục tự xuống dòng, breadcrumb, icon theo loại file, nghe thử/xem/xóa. Preview ảnh dùng đúng canvas và phép biến đổi của encoder LVGL9. Hàng đợi tối đa 20 file/64 MB, mỗi file tối đa 32 MB; % upload chỉ đo truyền lên cloud. Chỉ báo ghi SD hoàn tất khi ACK khớp cả `file_id` và `dst_path`.
- **Âm nhạc:** một nút phát/tạm dừng, volume slider đồng bộ hai nơi với debounce 300ms, hàng đang phát và nhấn tên bài để phát. Ngẫu nhiên/lặp áp dụng khi chọn phát bài tiếp theo, theo API hiện có.
- **Báo thức:** preset 15/25/45/60 phút; đếm ngược ước tính từ `timer_sec` đã xác nhận, ngừng thể hiện khi offline/cũ. Segmented loại lịch, lựa chọn âm thanh/kịch bản từ SD, thẻ lịch và sửa giữ đúng ID/days mask.
- **Âm thanh:** VU meter có vạch dB, cảnh báo clip/drop, giá trị slider cố định, badge thay đổi chưa lưu và đồng hồ bản ghi. Đọc lại cấu hình không ghi đè bản nháp; ACK lưu không ghi đè thay đổi mới phát sinh khi đang chờ.
- **Kết nối:** sao chép endpoint và lệnh MCP kiểm tra trạng thái. [Cấp khóa riêng qua USB](../../docs/fleet/provisioning.md), log phân mức/lọc/tạm dừng tự cuộn/xuất TXT. Nội dung xuất chỉ tải về trình duyệt, không tự gửi tới dịch vụ khác.

Các giới hạn hiện tại: Cloud RPC chưa xử lý enable/disable lịch; telemetry chưa gửi tổng RAM/SD hoặc phân loại dung lượng; jukebox chưa gửi vị trí/thời lượng bài. UI không tạo toggle thành công, phần trăm hoặc tiến độ giả cho các mục này. Không thay firmware trong đợt nâng cấp web.

## Nguồn và build

Chỉnh `public/index.html`, `public/assets/studio.js` và `public/assets/studio.css`. Không sửa tay module `src/dashboard_ui.mjs`.

Build đồng bộ Inter/JetBrains Mono từ Fontsource 5.3.1, sinh sprite 35 icon từ `lucide-static` 1.90.0, kiểm tra script Studio/inline, sinh module dashboard và kiểm tra cú pháp Worker. Giấy phép font SIL OFL và icon ISC được lưu cùng assets. Các package này và jsdom chỉ dùng lúc phát triển/build; trình duyệt tải static CSS/JS/SVG/WOFF2.

12 ảnh WebP (khoảng 374 KiB) chụp Nemo. Tên tệp, kích thước và SHA-256 có trong `photo-manifest.json`. Swatch mắt là minh họa màu, không phải ảnh render renderer LVGL. Preview ảnh trong converter là cùng canvas được encode thành LVGL9.

Hai tài liệu người dùng cung cấp được lưu nguyên văn ở `design/drive/`; nguồn Reachy Mini cũ ở `design/reachy-mini.reference.json`. Đợt upgrade giữ Inter/JetBrains Mono và ảnh thật, chuyển trọng tâm từ landing page sang Studio theo review mới. Token accent mới `#FF5500`; text trên nút cam đổi sang màu tối để tăng tương phản.

## Kiểm thử

```sh
npm --prefix cloud/deskbot-cloud run build
npm --prefix cloud/deskbot-cloud test
```

Lượt kiểm tra giao diện tháng 12/2026 qua **47/47 bài test**, build và Wrangler dry-run, gồm sáu test CSS theo breakpoint cho header, nút chữ/icon và cả 7 mục trên điện thoại dọc/ngang. Kiểm tra sau deploy khớp HTML/24 asset và qua auth/WebSocket. Bộ test cục bộ không tải tài nguyên mạng, dùng DOM/CSSOM, fixture và mock canvas. Bao phủ các luồng cũ, UI mới, hợp đồng RPC, lỗi/offline/đổi thiết bị, input không hợp lệ, metadata dạng HTML, queue/ACK và định dạng LVGL9. Cú pháp CSS và cấu trúc DOM được kiểm tra riêng; nhãn tương phản cụ thể được tính từ màu CSS, không suy diễn thành kiểm chứng WCAG cho toàn trang.

Cần đối chiếu trình duyệt ở 320/390/768/1024/1440px và robot thật trước khi kết luận đầy đủ.

## Kiến trúc và phát hành

Giữ backend auth, Durable Object/R2 và giao thức firmware. ASSETS phục vụ `/assets/`; Worker tiếp tục chạy trước để giữ auth/routing. `.assetsignore` không đưa HTML dashboard vào static upload. Icon sprite nhúng trong HTML để không phụ thuộc icon font hoặc CDN.

Chọn nâng cấp trực tiếp HTML/CSS/JS để giữ handler/ID và giảm rủi ro hồi quy; không chuyển framework hay sửa firmware. Đánh đổi là cần build đồng bộ sprite và tải thêm hai asset Studio. Bộ preview/build/test không deploy.
