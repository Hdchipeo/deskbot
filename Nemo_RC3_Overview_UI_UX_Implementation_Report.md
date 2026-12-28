# Nemo RC3 Overview & UI/UX Standard v1.0 — Implementation Report

**Branch:** `nemo_ui_ux_standards` (isolated worktree, fast-forwarded cleanly to RC3 DB-001 baseline **`4329c3a6aa91f51b5eb0119e51d178a9f5636593`**)  
**Canonical UI/UX Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](docs/design/NEMO_UI_UX_STANDARD.md) (**v1.0**, 2026-12-28)  
**Target Scope:** DB-001 private beta (`/app/db001-beta/`). Stable `/app/` and `StandardDashboardScreen` (`DB-002/003/004`) untouched. Graphics V2 remains **OFF**.  
**Decision:** **`GO`** for DB-001 beta review / staging handoff · **`HOLD`** for live production deploy, iOS signing/phone install, and physical DB-001 smoke · **NO fleet approval.**

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- Đã ban hành tài liệu chuẩn thiết kế duy nhất tại `docs/design/NEMO_UI_UX_STANDARD.md` (v1.0), liên kết bắt buộc trong `Agent.md` gốc và `app/nemo_app/AGENTS.md` mà không ghi đè bất kỳ quy tắc an toàn phần cứng/OTA nào.
- Đã tái thiết kế **Tổng quan (Nemo Home)** theo hướng lấy robot làm trung tâm: ảnh sản phẩm Nemo thật kích thước lớn (`img_8054.webp`), trạng thái trực tuyến/hoạt động rõ ràng, xử lý nguồn USB-only trung thực (không báo `0%` gây hoang mang), gom metadata SD/Mắt/Bluetooth vào nút chi tiết, **bỏ hẳn hai hàng “Thông báo & nhạc” và “Cập nhật firmware” khỏi Overview** (vẫn truy cập được từ thanh tiêu đề và menu `...`).
- Tích hợp **Khám phá Nemo** với tiến độ Quick Start 5 bước thật và lưới thẻ trực quan 2 cột (`Trò chuyện`, `Tương tác`, `Biểu cảm`, `Giọng & tính cách`, và `Làm quen & kết nối` khi chưa xong ghép nối/Wi-Fi). Các cử chỉ chạm chỉ dùng `Xem cách làm` (không giả lập PASS, không có nút bấm/BOOT).
- Căn chỉnh **Voice Studio** theo mục 4 của chuẩn v1.0: khôi phục **3 lựa chọn tường minh** (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`), bỏ mô tả thừa, ẩn toàn bộ mục chẩn đoán kỹ thuật khỏi app người dùng, hỗ trợ chuyển đổi `mode: 'xiaozhi' | 'nemo_pilot'` có CAS/RPC/chống ACK cũ phía Cloud, giữ nguyên 8 chủ đề mắt và Dark/Light mode tương phản chuẩn WCAG AA.
- Bỏ khung giả lập điện thoại `480 px` trên Web desktop — nay hiển thị canvas thực 2 cột tối đa `1120 px`. Nhúng offline font **Inter** đầy đủ dấu tiếng Việt cho Web/PWA (`web/fonts/`).
- **Kiểm thử tự động:** Cloud **178/178 PASS**, Cloud runtime config **22/22 PASS**, Flutter **70/70 PASS** (bao gồm `ui_standard_regression_test.dart` 12/12 kiểm tra `360/390/430/768/1280` Light/Dark + chữ **200%** không overflow). Đã chụp và rà soát trực tiếp bằng mắt **13 ảnh Chrome thật** và sửa 5 lỗi thẩm mỹ ngay trong phiên.

---

## 1. P0 Baseline Audit & Root Causes

| Area | Baseline Finding (`4329c3a`) | Fix Applied |
| --- | --- | --- |
| Overview (`dashboard_screen.dart`) | Tiny 52×52 avatar, permanent SD/Eye/BLE chip cloud, narrow `Khám phá Nemo` bar, two utility rows (`Thông báo & nhạc`, `Cập nhật firmware`), large empty space below. | Rebuilt as product-first Nemo Home (`NemoHomeHeroCard` + `QuickStartSection` discovery grid). Utility rows removed from Overview; kept reachable via shell header bell & overflow `...` menu. |
| Desktop Web shell (`app.dart`) | `_WebResponsiveShell` clamped Web desktop to a simulated `maxWidth: 480` phone frame. | Replaced with fluid responsive canvas (`maxWidth: 1120` 2-column Overview on `>= 840px`, centered `680px` on tablet, edge-to-edge on mobile). |
| Typography & Inter font (`nemo_theme.dart`, `web/index.html`) | No `Inter` font configured in Flutter; fell back to system default. | Copied licensed OFL self-hosted `Inter` variable `.woff2` (Vietnamese, Latin Ext, Latin) + `inter-LICENSE.txt` from `cloud/deskbot-cloud/public/assets/fonts/` into `app/nemo_app/web/fonts/` with `@font-face` declarations in `web/index.html`. Zero external runtime downloads. **Native fallback recorded:** `.ttf` conversion tool (`fontTools`/`woff2_decompress`) is absent locally, so native iOS/Android uses `['.AppleSystemUIFont', 'Roboto', 'sans-serif']` fallback until an offline TTF is bundled. |
| Dark mode (`nemo_theme.dart`, `customize_screen.dart`) | `NemoTheme.dark()` mistakenly returned light `studio()`; `MaterialApp` lacked `darkTheme`; `Đôi mắt` card & swatches used hardcoded light colors. | Added `ThemeExtension<NemoColors>` (`light` + `dark` exact tokens from §2.1), `studioDark()`, `themeMode: ThemeMode.system`, and updated `Đôi mắt` card/swatches + shell to `context.nemoColors`. |
| Battery / Power (`dashboard_screen.dart`) | Raw `battery >= 0 && battery <= 100` allowed USB-only/battery-less boards reporting `0` to render `0%`. | Added `NemoPowerStatus.fromTelemetry`: omits alarming `0%` unless `charging` (`Đang sạc`) or `discharging` (`Pin yếu`); displays `Nguồn USB` only when `external_power_good == true`. |
| Voice Studio (`voice_studio.mjs`, `voice_studio_panel.dart`) | Missing explicit `XiaoZhi (DeepSeek)` choice; redundant taglines (`Ấm áp và gần gũi.`, `Nhẹ nhàng, điềm tĩnh.`); consumer technical debug accordion (`Tùy chọn giọng`: provider, snapshot hash, model, persona, preset ID, revisions, ACK profile); `PATCH /voice-config/studio` did not accept `mode`. | Added optional CAS-protected `mode: 'nemo_pilot' \| 'xiaozhi'` with shared `buildVoiceGatewayRpcParams` RPC push in Cloud. Restored 3 explicit choices (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`), removed taglines and consumer debug accordion, gated `matchingAck` on `mode == 'nemo_pilot'`, preserved wake greeting/role/language/personality + reset inside collapsed `Cách Nemo trò chuyện`. |
| Overflow menu clipping (`nemo_shell_screen.dart`) | `PopupMenuItem` `Row` children lacked `Flexible`, causing 17–32 px right overflow at 360px (caught by `ui_standard_regression_test.dart`). | Wrapped item labels in `Flexible` with `TextOverflow.ellipsis`. |

---

## 2. Changed Files & Governance

- **Governance:** `docs/design/NEMO_UI_UX_STANDARD.md` (verbatim copy of v1.0), `Agent.md` (preserved all existing rules + added v1.0 requirement), `app/nemo_app/AGENTS.md` (UI rules + PR checklist).
- **Design System & Web Fonts:** `app/nemo_app/web/fonts/*` (Inter OFL woff2 + license), `app/nemo_app/web/index.html`, `app/nemo_app/web/manifest.json`, `app/nemo_app/lib/core/theme/nemo_theme.dart`, `app/nemo_app/lib/core/providers/app_providers.dart`, `app/nemo_app/lib/app.dart`, `app/nemo_app/lib/features/shell/nemo_shell_screen.dart`.
- **Overview & Quick Start:** `app/nemo_app/lib/features/dashboard/nemo_home_widgets.dart` (new modular component file), `app/nemo_app/lib/features/dashboard/dashboard_screen.dart`, `app/nemo_app/lib/features/quick_start/quick_start_section.dart`, `app/nemo_app/lib/features/quick_start/quick_start_illustration.dart`.
- **Voice Studio (Client & Cloud):** `app/nemo_app/lib/features/customize/voice_studio_api.dart`, `app/nemo_app/lib/features/customize/voice_studio_panel.dart`, `app/nemo_app/lib/features/customize/customize_screen.dart` (dark-mode tokens only; 8 eye themes untouched), `cloud/deskbot-cloud/src/nemo_voice_api.mjs`, `cloud/deskbot-cloud/src/voice_studio.mjs`, `cloud/deskbot-cloud/src/nemo_api.mjs`.
- **Tests:** `app/nemo_app/test/ui_standard_regression_test.dart` (new), `app/nemo_app/test/quick_start_test.dart`, `app/nemo_app/test/voice_studio_panel_test.dart`, `cloud/deskbot-cloud/tests/voice_studio.test.mjs`.

**Untouched:** `StandardDashboardScreen`, `public/app/` (stable PWA), `voice_studio_beta_gate.mjs`, `quick_start_beta_gate.mjs`, D1 migrations (`0013` + `0014`), firmware, M4 monitoring, DB-002/003/004.

---

## 3. Image & Asset Provenance

| Slot | Source | Notes |
| --- | --- | --- |
| Hero product stage | `app/nemo_app/assets/images/deskbot/img_8054.webp` | Approved original Deskbot-2 / Nemo photo (white sphere, cyan eyes, red collar base). |
| `Biểu cảm` discovery card | `app/nemo_app/assets/images/deskbot/img_8027.webp` | Approved original Nemo photo showing smiling expressive eyes. |
| `Làm quen & kết nối` card (conditional) | `app/nemo_app/assets/images/deskbot/img_8034.webp` | Approved original Nemo desk photo (shown only when `paired`/`wifi` incomplete or no device). |
| `Trò chuyện`, `Tương tác`, `Giọng & tính cách` artwork | `NemoDiscoveryArtwork` (`CustomPainter`) | Original vector matching real Deskbot-2 anatomy (round white shell, dark AMOLED face, cyan eyes, red ear/collar accents, **zero buttons/BOOT**). |
| Typography | `Inter` (`@fontsource-variable/inter` 5.3.1, OFL) | Copied from `cloud/deskbot-cloud/public/assets/fonts/`. Zero external URLs, zero Reachy/EMO assets. |

---

## 4. Visual Evidence Matrix (Real Headless Chrome Captures)

All screenshots stored in [`docs/fleet/nemo-rc3-overview-ui-ux/screenshots/`](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/) and visually inspected via `read_file`. Loopback mock fixture data used (no production writes).

| View | Before | After (Light) | After (Dark) |
| --- | --- | --- | --- |
| Overview 360px | — | [after-360-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-360-overview-light.png) | [after-360-overview-dark.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-360-overview-dark.png) |
| Overview 390px (4/5) | [before-390-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/before-390-overview-light.png) | [after-390-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-overview-light.png) | [after-390-overview-dark.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-overview-dark.png) |
| Overview 430px | — | [after-430-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-430-overview-light.png) | — |
| Overview 768px | — | [after-768-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-768-overview-light.png) | — |
| Overview 1280px / 1440px | [before-1440-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/before-1440-overview-light.png) | [after-1280-overview-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-1280-overview-light.png) | [after-1280-overview-dark.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-1280-overview-dark.png) |
| Overview 390px (5/5 done) | — | [after-390-overview-completed.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-overview-completed.png) | — |
| Gesture guide (`Tương tác`) | — | [after-390-gesture-guide.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-gesture-guide.png) | — |
| Overflow menu (`...`) | — | [after-390-overflow-menu.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-overflow-menu.png) | — |
| Voice Studio 390px | — | [after-390-voice-studio-light.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-voice-studio-light.png) | [after-390-voice-studio-dark.png](docs/fleet/nemo-rc3-overview-ui-ux/screenshots/after-390-voice-studio-dark.png) |

**Visual polish fixes performed after first capture:**
1. Fixed dark-mode contrast on `Đôi mắt` header and 8 eye-theme swatch cards in `customize_screen.dart`.
2. Adjusted Voice Studio row padding/sizing so `Nemo Thân Thiện` stays on a single line beside `Đang dùng` at 390px.
3. Increased tablet (`>= 600px`) Hero stage height to `256px` and adjusted `img_8054.webp` alignment to `(0, -0.05)` so Nemo's red collar base stays cleanly framed.
4. Centered `Biểu cảm` photo (`img_8027.webp`) alignment to `(0, 0.05)`.
5. Raised orange swipe arc above Nemo's forehead on `Tương tác` discovery card artwork.

*(Note: 200% text scaling on 390px verified programmatically via `ui_standard_regression_test.dart` with zero overflow exceptions; Chrome mobile font-scale emulation screenshot was not separately captured.)*

---

## 5. Verification & Functional Matrix

| Gate | Status | Evidence / Notes |
| --- | --- | --- |
| Cloud build (`sync_fonts`, `sync_icons`, `sync_ui`, `node --check`) | **PASS** | `dashboard_ui.mjs` 208,287 B, clean. |
| Cloud unit/integration (`npm test`) | **PASS** | **178/178 PASS**, 0 fail, 0 skipped (incl. new XiaoZhi CAS + RPC + stale ACK suppression test in `voice_studio.test.mjs` 11/11). |
| Cloud runtime config (`test:runtime:config`) | **PASS** | **22/22 PASS** (auth, D1 pairing, owner isolation, Quick Start D1+WS, eye ACK). |
| Flutter analyze (`--no-fatal-infos`) | **PASS** | 0 errors (100 pre-existing / Flutter 3.50 `deprecated_member_use` infos). |
| Flutter tests (`flutter test`) | **PASS** | **70/70 PASS** (incl. `ui_standard_regression_test.dart` 12/12 across 360/390/430/768/1280 Light & Dark + 200% text scale, `quick_start_test.dart`, `voice_studio_panel_test.dart`, `shell_navigation_test.dart`). |
| DB-001 Web/PWA build (`--db001-beta`) | **PASS** | Built `public/app/db001-beta/` (42 MB, Inter fonts verified). `public/app/` untouched. |
| Wrangler dry-run | **NOT_RUN** | Local `cloud/deskbot-cloud/node_modules/.bin/wrangler` binary absent (`npx` cache missing `workerd` optional dep). |
| iOS unsigned build (local) | **NOT_RUN** | `flutter build ios --release --no-codesign` exited with `Application not configured for iOS` locally; use `.github/workflows/build-nemo-ios.yml`. |
| Android APK/AAB build (local) | **NOT_RUN** | Android SDK not installed locally (`ANDROID_HOME=unset`); use `.github/workflows/build-nemo-android.yml`. |
| Live production deploy (`/app/db001-beta/`) | **HOLD** | Deliberately not deployed; awaiting owner visual sign-off and isolated release window. |
| Real iPhone install & physical DB-001 smoke | **NOT_RUN** | Hardware & signing required. DB-002/003/004 untouched. |

---

## 6. Build Artifacts & Checksums

**DB-001 Beta Web/PWA (`cloud/deskbot-cloud/public/app/db001-beta/`, base-href `/app/db001-beta/`):**
- `index.html`: `522011361f9d3aef6d8e5f93738d88c36bfcda122e49fa473e43b6f6efe2f3db`
- `main.dart.js`: `c41a7ec81748e998c65e5d2eeb5725bf1f8fa46207863eb333c23aa87fb27356`
- `flutter_bootstrap.js`: `174a2d4c17440756ff32b0b9b239846d56e4a42468e8f07cac73c24941f87b9a`
- `manifest.json`: `1dc2a0b12ea057443e52d97931fe66611a2bda250cb829cb7a6b83856af40868`

*(Stable `cloud/deskbot-cloud/public/app/` has zero changes.)*

---

## 7. Release Scope, Rollback & Next Steps (Vietnamese)

**Phạm vi phát hành:** Chỉ dành cho **DB-001 private beta** (`/app/db001-beta/`). Không deploy lên `/app/`, không bật Graphics V2, không chạm DB-002/003/004, không reflash firmware.

**Quy trình rollback đã ghim:**
1. Nếu chỉ lỗi giao diện `/app/db001-beta/`: quay lại bản Worker `e018f8ab-ab1e-49ae-9275-f7a5147b98aa` (hoặc bản OFF Quick Start) và giữ nguyên `/app/` ổn định cùng migration additive `0013` / `0014`.
2. Nếu lỗi chuyển giọng `XiaoZhi (DeepSeek)`: dùng API cũ hoặc đổi về `nemo_pilot` với preset đã xác minh (`zephyr-b` / `sadachbia-bypass`).

**Các bước tiếp theo & phê duyệt cần chủ sở hữu xác nhận:**
1. **Duyệt ảnh chụp trước/sau** ở mục 4 (đặc biệt Overview mobile/desktop Light & Dark và Voice Studio 3 lựa chọn).
2. **Đẩy nhánh `nemo_ui_ux_standards` / mở PR** để CI GitHub Actions tạo gói **iOS unsigned IPA** và **Android APK/AAB**, chạy `wrangler` dry-run trên CI.
3. **Chọn cửa sổ deploy** không trùng M4/M5 soak để xuất backup D1 mới, deploy bản beta `/app/db001-beta/` + kiểm tra quyền allowlist DB-001.
4. **Nghiệm thu vật lý DB-001 & iPhone thật** (online/offline, nguồn USB, thử gọi Nemo, đổi giữa `Nemo Thân Thiện` / `Nemo Điềm Tĩnh` / `XiaoZhi (DeepSeek)` và kiểm tra ACK thật trên phiên kế tiếp).
