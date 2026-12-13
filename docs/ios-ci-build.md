# Hướng dẫn Build App Nemo cho iOS trên GitHub Actions (Không cần Xcode cục bộ)

Workflow `.github/workflows/build-nemo-ios.yml` chạy trên runner `macos-15` của GitHub Actions (có sẵn Xcode, iOS SDK và CocoaPods) để biên dịch `app/nemo_app` thành `NemoApp-unsigned.ipa` mà không tiêu tốn dung lượng máy Mac cục bộ.

## 1. Kích hoạt build trên GitHub
Push nhánh hiện tại lên remote `origin` (`https://github.com/Hdchipeo/deskbot.git`):

```bash
git push -u origin feat/cloud-studio-preview
```

Hoặc vào tab **Actions** -> chọn **Build Nemo iOS IPA** -> bấm **Run workflow**.

## 2. Tải file `.ipa`
1. Mở lần chạy workflow thành công trong tab **Actions**.
2. Tại mục **Artifacts**, tải về **`NemoApp-iOS-unsigned-ipa`** và giải nén để lấy `NemoApp-unsigned.ipa`.

## 3. Cài đặt lên iPhone để test BLE ANCS / AMS
Do file ở dạng chưa ký (`--no-codesign`), bạn có thể cài lên iPhone cá nhân bằng một trong hai công cụ miễn phí sau:
- **Sideloadly** (macOS / Windows): Kéo thả `NemoApp-unsigned.ipa`, nhập Apple ID cá nhân để tự ký 7 ngày và cài trực tiếp qua cáp USB/Wi-Fi.
- **AltStore / SideStore**: Cài `NemoApp-unsigned.ipa` trực tiếp trên iPhone (nhớ bật **Developer Mode** trong `Cài đặt -> Quyền riêng tư & Bảo mật -> Chế độ nhà phát triển`).

Sau khi mở App Nemo trên iPhone:
1. Vào **Thông báo & Nhạc** -> xem thẻ **PHASE 4 / IPHONE BLE ANCS & AMS**.
2. Bấm **Mở Cài đặt Bluetooth** -> chọn **Deskbot-Nemo** -> **Ghép nối** -> bấm biểu tượng **(i)** và bật **Chia sẻ thông báo hệ thống**.

## 4. Nâng cấp lên ký phát hành / TestFlight
Khi có tài khoản Apple Developer trả phí, chỉ cần đổi bước `flutter build ios --release --no-codesign` thành `flutter build ipa --export-options-plist=ios/ExportOptions.plist` và nạp 3 GitHub Secrets:
- `BUILD_CERTIFICATE_BASE64` (file `.p12`)
- `P12_PASSWORD`
- `BUILD_PROVISION_PROFILE_BASE64` (`.mobileprovision` khớp Bundle ID `store.chotdiy.nemo.nemoApp`)
