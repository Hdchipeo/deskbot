# Nemo Voice Studio P4 — Nghiệm thu staging và thiết bị thật

**Quyết định release: HOLD.** Flutter Web và APK Android đồng bộ thành công qua Worker và Gateway loopback. Còn thiếu staging từ xa đã xác minh, kiểm thử điện thoại và nghiệm thu âm thanh trên DB-001.

- Nền P3.2 `90a99c852c6d82946e7e148ad09a4658c9d8c967` trên `feat/nemo-voice-studio-p32-review`.
- [Commit ứng dụng P4 `0d94b53a1b362e36eaae66f26e7c7c42a9c0e6ac`](https://github.com/Hdchipeo/deskbot/commit/0d94b53a1b362e36eaae66f26e7c7c42a9c0e6ac) trên nhánh `codex/nemo-voice-studio-p4-review`.
- Hai preset hiển thị là **Nemo Thân Thiện** (Zephyr B) và **Nemo Điềm Tĩnh** (Sadachbia 06 bypass). Hero ghi “Giọng hiện tại” khi có ACK khớp và robot online. Nếu có ACK cũ, hero ghi “Xác nhận gần nhất” và nêu riêng giọng “Đang chờ”. Thay đổi chưa gửi có nhãn “Chưa lưu”. Cao độ/EQ owner vẫn khóa. ID preset, cấu hình DSP được duyệt, backend contract và feature flag được giữ nguyên.

## Kết quả

| Gate | Trạng thái | Bằng chứng |
| --- | --- | --- |
| Flutter regressions | PASS | 40/40 test. `flutter analyze --no-fatal-infos` thành công với 89 thông tin lint có sẵn. Widget test xác nhận ACK cũ và giọng đang chờ hiển thị riêng. |
| Worker/API regression | PASS | 16/16 test Voice Studio. |
| PWA thật trên Chrome loopback | PASS | Layout 390, 768 và 1320 px. Phát/tạm dừng mẫu, mở A/B, chọn và lưu preset. Sau lưu, giao diện hiện giọng chờ ACK và giữ thông tin lần xác nhận trước. |
| D1/R2/DO/Gateway loopback | PASS | Workerd tạo D1, R2 private và DO mới. JWT, cookie Admin, khóa robot và secret Gateway đều là fixture riêng. Chạy migration `0001`–`0011`, xác nhận hai cấu hình legacy trước `0011` vẫn đọc được. Gateway Python và worker DSP native chạy cục bộ với provider giả lập. |
| Staging từ xa | NOT_RUN | Repo chỉ có cấu hình Cloudflare dùng chung với production. Tên bucket có chữ `staging` vẫn nằm trong cấu hình đó. GitHub trả 0 environment, không có credential staging trong phiên và Cloudflare Dashboard chuyển tới màn đăng nhập. Chưa xác minh được namespace D1/R2/DO, endpoint Gateway, khóa/issuer auth riêng hay quản lý rollback từ xa. |
| Web ↔ App ↔ Gateway loopback | PASS | Web → APK Android emulator **10/10**, APK → Web **10/10**. Mỗi lượt hiển thị Chờ áp dụng trước ACK. Gateway phát Opus và ghi 20/20 ACK đúng revision/hash/ownership epoch, sau đó hai UI xác nhận Đã áp dụng. Hai đợt độc lập trên REST/WS và hai viewport Flutter Web cũng đạt 10 lượt mỗi chiều. p95 ghi → thông báo → đọc lại qua REST/WS mô phỏng là **4,96 ms**. |
| Reconnect, offline, xung đột và rollback | PASS local | Edit khi client mất kết nối, reconnect đọc lại, reset về mặc định, stale write và stale ACK trả `409`, publish/rollback đổi revision/hash theo đúng luồng. ACK cũ và ownership epoch cũ bị từ chối. Bypass giao tiếp đúng qua Gateway. |
| Cross-owner và preview | PASS local | Hai owner/hai robot. Từ chối REST và WS chéo, không có thông báo rò rỉ, đổi chủ vô hiệu hóa owner và epoch cũ. Draft không lộ qua catalog/preview owner. R2 hit vẫn trả PCM khi hết quota, cache miss trả `429`. Không phát sinh yêu cầu Gemini. |
| Quota Gemini trước pilot | PASS kiểm tra đọc | Dự án Nemo-Voice-Gateway Tier 1. Với Gemini Live 1, peak 28 ngày hiển thị **5/200 RPM**, **1,51K/250K TPM**, **20/Unlimited RPD**. Số liệu dashboard có thể cập nhật trễ 15 phút. Không mở phiên Gemini mới để kiểm tra. [Google AI Studio Rate Limit](https://aistudio.google.com/rate-limit) |
| DSP ≤ 80 ms | PASS injection | **67,233 ms** worst-group p95, 24 lượt tổng hợp. Chia chunk 10–60 ms, dùng khung Opus 20/40/60 ms. Chạy mẫu trên Mac mini với DSP Zephyr B 38/8 ms, +2 st, formant ×1,03 có bù pitch, speed 1.0, split computation off. |
| E2E ≤ 2,5 s | PARTIAL | **5,587 ms p95**, 20 lượt từ `listen.stop` tới frame Opus đầu tiên trên Gateway/provider giả lập. Chưa đo wake word → Gemini → loa DB-001. |
| Barge-in < 250 ms và stale audio | PARTIAL | **0,678 ms p95**, 20 lượt từ `abort` đến `tts.stop`, **0/20** lượt ra frame trong cửa sổ 75 ms sau stop. Chưa đo từ mic tới lúc tín hiệu thực sự ngừng trên loa DB-001. |
| Clipping và sáu thanh | PARTIAL | Peak PCM trước Opus **9.532**. Các frame đầu giải mã Opus ở 20 lượt có peak **13.045**, **0/9.600** mẫu chạm full scale. WAV macOS `say` giọng Linh chứa “ma, mà, má, mả, mã, mạ”. Chưa có người nghiệm thu độ rõ thanh điệu, chưa thu mic/loa robot. |
| DB-001 wake word, fallback XiaoZhi và độ ổn định | NOT_RUN | Không có đường Gateway staging đã xác minh tới DB-001 và chưa có điều kiện kiểm thử loa/mic. Điểm tiêm WAV là fixture cục bộ. Gate hardware kế thừa **PARTIAL**. |
| Android debug có ký | PASS | `assembleDebug` thành công từ commit P4. `apksigner` xác thực APK Signature Scheme v2 và chứng thư Android Debug. Gói chứa Flutter runtime arm64-v8a, `versionName 0.1.5`, `versionCode 6`, min SDK 24. |
| Android native smoke cục bộ | PASS | APK đã được cài và mở thành công trên emulator Android API 30 arm64. Đăng nhập owner fixture và mở được màn Giọng của Nemo qua loopback. |
| iOS build CI | PASS | Workflow thành công với đúng SHA P4. Kiểm tra digest archive GitHub, SHA-256 file và cấu trúc IPA. Runner chưa ký và bundle không có provisioning. |
| iOS có ký và điện thoại thật | NOT_RUN | Máy có 0 identity ký hợp lệ, provisioning chưa được xác minh. Chưa có điện thoại iOS/Android được xác minh để chạy thử. |

## Gói cài và bằng chứng

- [GitHub Actions Build Nemo iOS IPA](https://github.com/Hdchipeo/deskbot/actions/runs/51990304759) chạy đúng commit ứng dụng P4. Workflow Android hiện đóng gói unsigned release. APK debug được build cục bộ bằng SDK cô lập để tránh một lượt CI Android dư. [Android SDK Manager](https://developer.android.com/tools/sdkmanager)
- `Nemo_Voice_Studio_P4_Debug.apk` — SHA-256 `fd8c2d0a334ad102500bdd6e1e47cb5bf284e7cdb19369b4274b466b71c4e24d`. `NEMO_API_URL` và `NEMO_WS_URL` được ghim vào fixture loopback cổng `53741`. Khi thử với host tạo fixture, dùng `adb reverse tcp:53741 tcp:53741` trên đúng thiết bị thử. Khóa debug không dùng cho phân phối.
- `Nemo_Voice_Studio_P4_Unsigned.ipa` — SHA-256 `bf22048910357cf94201d24f3da2d23a803065b476c8e91761c2bee4848aa4db`. Bản unsigned xác minh biên dịch, chưa cài được lên iPhone. Build ký để nghiệm thu phải trỏ staging đã xác minh. [Artifact iOS GitHub, hết hạn 25/01/2027 UTC](https://github.com/Hdchipeo/deskbot/actions/runs/51990304759/artifacts/17927549717)
- `Nemo_Voice_Studio_P4_Mobile.png`, `Nemo_Voice_Studio_P4_Tablet.png`, `Nemo_Voice_Studio_P4_Desktop.png`, `Nemo_Voice_Studio_P4_Pending.png`, `Nemo_Voice_Studio_P4_Compare.png` và `Nemo_Voice_Studio_P4_Interaction.mp4` (6,75 giây, Web 390×844). `Nemo_Voice_Studio_P4_Android_Emulator.png` chụp APK native ở trạng thái chờ ACK.
- `Nemo_Voice_Studio_P4_Android_Applied.png` chụp ACK thật trên emulator. Thông báo “Đã lưu. Nemo nhận cấu hình ở phiên thoại kế tiếp” vẫn còn bên dưới sau khi hero báo “Đã áp dụng”. Hero và trạng thái ACK chuyển đúng ở cả 20 lượt.
- `Nemo_P4_Synthetic_Six_Tones_Raw.wav` và `Nemo_P4_Synthetic_Six_Tones_DSP.wav` là WAV tổng hợp và đầu ra DSP thực, 24 kHz PCM mono. Hai file dùng để kiểm tra đường xử lý, không phải bản thu phát từ robot.
- `Nemo_Voice_Studio_P4_Redacted.log` chỉ chứa kết quả kiểm thử, phép đo và xác minh artifact. Loại bỏ JWT, cookie, khóa, locator cá nhân và URL tải có chữ ký khỏi log bàn giao.

## Rollback và điều kiện mở release

1. Với sự cố trên một robot đã được cấp phép, dùng bypass theo thiết bị với `expected_config_version`. Đóng phiên lỗi nếu cần, mở phiên tiếp theo và đối chiếu ACK revision/hash/epoch cùng profile thực tế. Với lỗi preset, rollback sang revision publish ổn định, sau đó xác nhận ACK của snapshot mới. Giữ migration D1 additive và dùng lại app/client tương thích khi cần quay lui UI.
2. Trước kiểm thử staging từ xa, đối chiếu tenant/namespace, D1/R2/DO, endpoint Gateway, issuer và khóa riêng. Xác nhận migration trên bản sao fixture và quy trình rollback. Sau đó chạy ít nhất 10 ca mỗi chiều trên Web và app native qua Gateway staging với hai owner/hai robot.
3. Ký iOS với provisioning hợp lệ và kiểm tra APK/IPA trên điện thoại. Trên DB-001, sau khi kiểm tra quota dự án đúng model, đo wake word, E2E, ngắt lời, clipping và fallback XiaoZhi. Dùng fixture để tự động hóa các bước có thể hỗ trợ từ xa và duy trì ô nghiệm thu riêng cho loa, mic và sáu thanh. Chốt GO khi có đủ nghiệm thu staging, native và hardware.

Phạm vi triển khai giới hạn ở nhánh review, CI unsigned iOS và loopback. Main, production, firmware DB-001, allowlist fleet và beta giữ nguyên.
