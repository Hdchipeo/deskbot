# Nemo Voice Studio v1.1 — Handoff P3 Web Nemo và App Nemo

## Nemo Quick Start v1.2 · Private beta DB-001

**HOLD production.** PR #5 đã merge vào integration tại `46c64c570cd14145d938273f66e002c5dbc748df`. Ứng viên `acca795bdb8b743c05d8e299a1a3c495c40cff67` nằm trên `beta/db001-quick-start`, kế thừa Voice Studio từ `beta/db001-private-prod` @ `b521185`. Unified CI 4/4 PASS. [PR #5](https://github.com/Hdchipeo/deskbot/pull/5) · [CI ứng viên](https://github.com/Hdchipeo/deskbot/actions/runs/52209647179) · [Draft CI, giữ unmerged](https://github.com/Hdchipeo/deskbot/pull/6)

- Quick Start mặc định OFF. Khi đủ gate, chỉ cấp grant cho owner hiện hành của `deskbot-01` và epoch đúng. Web beta nằm tại `/app/db001-beta/`. Giữ `/app/`, Control Plane, Voice Studio beta, Graphics V2 OFF và RC1 staging đang dùng.
- Rollback production phải giữ Voice Studio ở Worker `e018f8ab-ab1e-49ae-9275-f7a5147b98aa` cùng Web assets. Giữ `0013` khi rollback. Restore backup SQL lịch sử và kiểm tra 0013 đều PASS. Backup sát mốc deploy ở mức PARTIAL, đã có bookmark Time Travel. Cửa sổ triển khai hiện tại FAIL vì M5 đang soak. Xuất SQL mới, deploy và smoke DB-001 đều NOT_RUN.
- Đóng gate soak trước khi lập cửa sổ triển khai. Sau backup và restore cô lập, triển khai backend OFF, rồi Web beta, rồi bật đúng grant. Cài app cho owner sau preflight. Smoke vật lý và ACK thật quyết định GO/HOLD cho vòng sau.
- [Báo cáo Private Beta, build, checksum và ảnh](docs/fleet/nemo-quick-start-v1-2-private-beta/Nemo_Quick_Start_V1_2_Private_Beta_Report.md) · [IPA unsigned](https://github.com/Hdchipeo/deskbot/actions/runs/52209639674/artifacts/18015348769) · [Android APK/AAB](https://github.com/Hdchipeo/deskbot/actions/runs/52209645208/artifacts/18014614569). APK test ký riêng và APK rollback đã xác minh, lưu cục bộ ngoài Git.

P2A nền tảng ở commit `c1d36eb`. P2B đưa quy trình Admin vào tab **Giọng nói** của Dashboard hiện có. P3 có thể xây và kiểm thử UI owner với dữ liệu local. Staging tách biệt và nghiệm thu P1B hardware vẫn là gate trước mở rộng pilot.

## API dành cho P3

| API owner dùng JWT | Hợp đồng |
| --- | --- |
| `GET /api/v1/voice/presets` | Chỉ preset đã publish. Mỗi mẫu có ID, revision, label, voice, locale, persona và profile DSP. `preview` nếu có là thiết lập nghe thử đã lưu bởi Admin. |
| `GET /api/v1/devices/:id/voice-config/studio` | `config_version`, override, Desired và Applied. Applied có thể là `null`. Coi ACK hiện hành khi `is_current` và hash trùng Desired. |
| `PATCH /api/v1/devices/:id/voice-config/studio` | Gửi `expected_config_version` và trường thay đổi trong `sound_preset_id`, `pinned_revision`, `dsp_override`. Khi `409`, đọc lại và cho người dùng chọn trước khi ghi lại. |
| `POST /api/v1/devices/:id/voice-config/studio/preview` | Body `{ "pitch": 0, "formant": 1 }` cho Raw. Body `{}` dùng cấu hình preview mặc định của profile. Kết quả `audio/wav`, private/no-store. `202` đang render, `404` chưa có mẫu, `429` hết quota. |
| GET/PUT `/api/v1/devices/:id/voice-config` | Giữ cho client cũ. Dùng cùng `config_version`. |

Hiển thị **Pending** khi thiếu ACK hoặc hash khác Desired, **Degraded** khi ACK hiện hành báo degrade, và **Applied** khi ACK hiện hành báo applied. Khi đổi robot, xóa trạng thái đang hiển thị và hủy request đang chờ. Cấu hình dùng từ đầu phiên kế tiếp.

## Phạm vi render và vận hành

- Admin dùng cookie/Cloudflare Access. Owner dùng JWT và API owner. Draft và raw key thuộc phạm vi Admin. Đừng ghi token, raw key hay dữ liệu audio vào log.
- Preview dùng PCM cache ở R2. Admin thử pitch/formant qua Gateway và EQ low/high trên trình duyệt. Preset lưu thiết lập nghe thử riêng với DSP hội thoại. EQ bên trình duyệt chỉ tác động đến B. Zephyr B realtime giữ cấu hình đã duyệt và allowlist, Sadachbia giữ bypass.
- Config môi trường cần D1, private R2 (`VOICE_STUDIO_PREVIEWS` hoặc `SD_STAGING`), native worker và `VOICE_STUDIO_PREVIEW_URL` riêng. Khởi tạo preset và nạp WAV bằng Admin trong môi trường thử. Duy trì client fallback cho thiết bị ở XiaoZhi.
- Với P3, ưu tiên picker preset đã publish, trạng thái ACK, A/B từ cache, xử lý hết quota/mất quyền/reconnect, rồi kiểm tra đồng nhất Web và App. Chạy ca hai owner/hai robot, stale write, đổi chủ và rollback trước beta.

## P3 đã tích hợp, chuẩn bị P4

- Flutter Web/PWA, iOS và Android dùng chung `VoiceStudioPanel` trong Customize và giữ card cài đặt vai trò/ngôn ngữ hiện có. Catalog trả thêm `has_preview`. Preview có thể gửi `preset_id` và `revision` cùng nhau để nghe một revision đang publish của preset đã chọn trước khi lưu. API kiểm tra quyền robot, đối chiếu revision, kiểm tra lại quyền sau khi render và trả `409` nếu revision đổi. Published PCM và processed cache dùng chung hạ tầng R2 của P2A.
- Clients nghe sự kiện `voice_config_updated` gồm thiết bị và ownership epoch để đọc lại REST. PATCH và ACK hợp lệ phát sự kiện. Client đọc lại khi reconnect, quay lại màn hình/foreground và định kỳ 8 giây khi panel mở. Một session đang chạy giữ snapshot lúc mở phiên. Owner tự xác nhận lại sau xung đột.
- Owner chọn preset, bypass hoặc mặc định. Cao độ và độ sáng tùy chỉnh đang khóa vì Gateway chưa có policy realtime cho chúng. Admin EQ vẫn là audition trên trình duyệt. Owner B dùng worker native và cấu hình đã duyệt. Play/Pause bắt đầu từ thao tác người dùng. Mẫu tồn tại trong bộ nhớ của panel và bị hủy khi đổi thiết bị/quyền hoặc rời màn hình.
- Tiến trình P4 đề xuất theo thứ tự staging cô lập có D1/R2/Gateway/auth riêng, xác nhận trên Web và app ký cho iOS/Android, nghiệm thu DB-001 tại loa (wake word, barge-in, sáu thanh), thử rollback, rồi pilot giới hạn 3–5 người. Giữ gate ownership, staging và hardware trước beta.

## P3.1 · CI và staging readiness

- Nhánh review `feat/nemo-voice-studio-p3-review` ghim SHA P3 `85de1d580aff328883727290556d12fa38b0fb35`. Hai workflow gốc chạy theo push vào `feat/**`: [Android APK/AAB](https://github.com/Hdchipeo/deskbot/actions/runs/51983430483) và [iOS IPA](https://github.com/Hdchipeo/deskbot/actions/runs/51983430537). Đối chiếu head SHA, gói tải về, checksum và trạng thái ký trong báo cáo P3.1 trước khi dùng.
- Workflow Android cấu hình release không ký. Workflow iOS đóng gói `iphoneos` bằng `--no-codesign`. P4 cần ký gói Android/iOS theo quy trình của team để thử trên điện thoại. Để chạy simulator/emulator, dùng bản fixture debug trỏ loopback hoặc staging cô lập. Quyền GitHub hiện tại cho phép push code review, còn cập nhật workflow yêu cầu phạm vi `workflow`.
- Smoke loopback dùng D1/R2/DO mới, Gateway mock/native và auth giả lập. Hai owner/hai robot qua đổi preset, override, reset, `409`, đổi chủ, Pending/Applied/Degraded, cache/quota và publish/rollback. Staging từ xa cần xác minh đủ D1/R2/DO, Gateway, auth và dữ liệu riêng trước khi dùng cùng fixture.
- Gate P4 còn mở gồm chạy Web/App thật qua staging, nghiệm thu DB-001, rollback và pilot 3–5 người. Chạy lại các ca quyền sở hữu, snapshot và ACK ở staging trước pilot.
- Artifact CI [APK](https://github.com/Hdchipeo/deskbot/actions/runs/51983430483/artifacts/17925851907), [AAB](https://github.com/Hdchipeo/deskbot/actions/runs/51983430483/artifacts/17926066513) và [IPA](https://github.com/Hdchipeo/deskbot/actions/runs/51983430537/artifacts/17925419866). GitHub giữ các gói đến 25/01/2027 UTC.

## P3.2 · Giao diện Giọng của Nemo

- Web và native dùng cùng panel Flutter. Hero tóm tắt giọng và trạng thái ACK bằng tiếng Việt. Thẻ giọng cho phép chọn và nghe độc lập. Nút Áp dụng ghi thay đổi, còn Khôi phục mặc định chỉ chuẩn bị bản nháp. Khi offline hoặc gặp `409`, panel báo trạng thái và giữ bản chỉnh sửa thích hợp.
- Chạm Nghe thử để tải mẫu và chạm Phát mẫu để phát. So sánh bản gốc/bản Nemo nằm trong mục mở rộng. Chuyển mẫu, đổi thiết bị hoặc rời màn hình sẽ dừng phát. Revision, ACK và tùy chọn bypass nằm trong Chi tiết nâng cao.
- Vai trò, locale và luyện tiếng Anh ở Cách Nemo trò chuyện. Cao độ/độ sáng vẫn khóa theo gate parity. REST, WebSocket, cache, feature flag và cấu hình Gateway kế thừa nguyên trạng.
- Dùng CI của commit P3.2 cho các bước ký bản thử. Staging cô lập, thiết bị native thật và DB-001 vẫn là gate trước beta. Các artifact release từ CI hiện dùng cấu hình unsigned.

## P4 · Nghiệm thu cô lập

- Nhãn hiển thị Nemo Thân Thiện và Nemo Điềm Tĩnh giữ nguyên ID preset, revision và profile đã duyệt. Hero phân biệt giọng đang dùng hoặc xác nhận gần nhất, bản đã lưu đang chờ ACK, và bản sửa chưa lưu. Cao độ/EQ owner tiếp tục khóa.
- Bản Android debug ký v2, dùng khóa thử và URL fixture loopback. Dùng đúng endpoint staging khi build bản cài pilot. CI iOS unsigned đã xác minh SHA và checksum, cần provisioning khớp bundle ID và thiết bị đích. [Run iOS P4](https://github.com/Hdchipeo/deskbot/actions/runs/51990304759)
- Web và APK Android trên emulator đã chạy 10 lượt mỗi chiều, đủ 20 ACK revision/hash/epoch từ Gateway cục bộ. D1/R2/DO, auth, robot và provider đều dùng fixture. Điện thoại thật và staging từ xa còn mở.
- Khi quay lui một preset, giữ migration additive, trở về revision đã publish bằng rollback và đợi Gateway ACK mới. Một ACK từ trước rollback không xác nhận phiên mới. Dùng bypass theo từng thiết bị làm phương án giảm rủi ro.
- Gate release giữ HOLD cho đến khi staging từ xa được xác minh, có kiểm thử điện thoại thật và nghiệm thu DB-001 tại loa. Dashboard Gemini cho thấy Tier 1 cho dự án Nemo-Voice-Gateway. Đối chiếu credential của Gateway pilot với đúng dự án và kiểm tra lại quota ngay trước đợt live. Xem [bảng kết quả P4](Nemo_Voice_Studio_P4_Report.md) và log đã che bí mật.

## P4.1 · UI review và release readiness

- UI `e5ffc7d4329f65075c040efd57d0ded9888d3b14` nằm trên nhánh local `codex/nemo-voice-studio-p41-review`. Panel Customize dùng danh sách gọn, play/pause độc lập và một nút áp dụng. Bản đã lưu còn chờ snapshot giữ trạng thái Pending, dòng chờ biến mất khi có ACK phù hợp. Xem [báo cáo P4.1](Nemo_Voice_Studio_P4_1_Report.md) cùng ảnh/video.
- Flutter 41/41, Cloud API 143/143. Chrome loopback có Pending → ACK đúng → Applied, kiểm `409`, A/B, 390/768/1320 px. Theme tối được kiểm ở component. API, DSP và catalog P4 giữ nguyên.
- Sau duyệt UI, mở PR vào `integration/nemo-voice-graphics-v2`. Dry-run với U3 `f799fe8` không xung đột. U3 Attempt 2 đã kết thúc với V2 OFF, Jukebox dừng và bench mode tắt. Gate 12 FPS và soak 10 phút FAIL, nghiệm thu vật lý chưa chạy. [Báo cáo U3 Attempt 2](https://github.com/Hdchipeo/deskbot/blob/f799fe8ef29b26bd8004d44974f350d5569527c3/docs/graphics/Nemo_Unified_U3_Attempt2_Report.md)
- Giữ HOLD cho tới khi có staging riêng, bản ký chạy trên điện thoại, gate U3 cần thiết và nghiệm thu Voice DB-001. Chốt cửa sổ thao tác với U3, kiểm tra lại quota đúng project trước live test. P5 giới hạn 3–5 người sau khi đạt các gate. Rollback preset hoặc bypass theo thiết bị, sau đó xác nhận ACK mới.

## P4.2 · Unified handoff

- Bản duyệt cuối `51256506d02be4ed4e2e6c8f319d52d61a1b89b1` trên `codex/nemo-voice-studio-p42-review` dùng card Customize lề 16 dp, hàng giọng ≥56 dp, nhãn ACK nhỏ và Play cam vùng chạm ≥48 dp. Áp dụng chỉ hiện khi có bản nháp, các hàng vẫn giữ vị trí khi ACK. [Báo cáo P4.2](Nemo_Voice_Studio_P4_2_Report.md) ghi ảnh mobile và video của bản này.
- Dry-run với `integration/nemo-voice-graphics-v2` tại `4c212aa`: Flutter 43/43, Cloud 151/151. Staging loopback chạy migration 0001–0012, auth riêng, hai owner/hai robot giả lập, 10 lượt mỗi chiều và 20/20 ACK. Rollback preset, R2 cache, 409, đổi chủ và bypass có bằng chứng local.
- U3 Attempt 3 đang giữ phần cứng trong lúc P4.2 review. Yêu cầu bàn giao đã xếp hàng, chờ SHA đang chạy, teardown V2/bench mode và xác nhận nhả khóa. Sau duyệt mới mở PR vào integration và chạy lại trên HEAD lúc đó.
- APK arm64 debug từ merge tree `898a1b5` đã xác thực chữ ký Android Debug v2 và trỏ fixture cổng 53742. Release/P5 **HOLD** cho staging từ xa, iOS có ký, nghiệm thu điện thoại, lượt Voice DB-001 sau U3 và rollback thực tế. Kiểm quota Gemini trước Live. Pilot giới hạn 3–5 người sau khi các gate đã đạt.

## Nemo Quick Start v1.2 · Release handoff

- Ứng viên `7592287d81bcea5479897ff43c7e0dae515400c1` trên `feat/nemo-quick-start`. Draft PR vào `integration/nemo-voice-graphics-v2`. [PR #5](https://github.com/Hdchipeo/deskbot/pull/5)
- **PASS local** cho Flutter 51/51, Cloud 165/165, Worker runtime 22/22, bốn viewport với text scale 1,35, migration 0013 và phục hồi snapshot cô lập. [Báo cáo, SHA, trạng thái CI và ảnh](docs/fleet/nemo-quick-start-v1-2/Nemo_Quick_Start_V1_2_Release_Report.md)
- **CI PASS** cho Unified 4/4, Android APK/AAB unsigned sau retry NDK và iOS IPA unsigned. Artifact đúng SHA ứng viên. Bản ký và smoke DB-001 **NOT_RUN**. [Unified](https://github.com/Hdchipeo/deskbot/actions/runs/52199880788) · [Android](https://github.com/Hdchipeo/deskbot/actions/runs/52199826116) · [iOS](https://github.com/Hdchipeo/deskbot/actions/runs/52199826065)
- Ảnh trước/sau có thu gọn và mở ở cả bốn viewport. [Mobile trước](docs/fleet/nemo-quick-start-v1-2/screenshots/before-390-expanded.png) · [Mobile sau](docs/fleet/nemo-quick-start-v1-2/screenshots/after-390-expanded.png)
- **HOLD beta/production.** Firmware U2.3 của DB-001 đang dùng Control Plane cố định. Chờ đường beta đã phê duyệt cho đúng một owner và DB-001, cách ly RC1 soak, rồi xác minh backup/restore từ xa và V2 OFF tại robot trước smoke. DB-004 nằm ngoài phạm vi. [Bằng chứng M5](https://github.com/Hdchipeo/deskbot/blob/149e405f690e6eb76338fc76aad32644545c3196/docs/graphics/Nemo_M5_Early_Smoke_Report.md)
- Khi mở beta, ghim phiên bản Worker/asset/app cũ trước khi cập nhật và giữ bảng 0013 khi quay lui code. Quay lui đích beta trước nếu sai quyền, dữ liệu hoặc reconnect. Test phần cứng thật là gate riêng trước quyết định release production.
