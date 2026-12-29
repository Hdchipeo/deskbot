# Nemo UI/UX Polish — P1 Report

- **Date:** 2026-12-29
- **Branch:** `feat/nemo-ui-ux-polish-v1-1`
- **Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
- **P0 Commit:** `13f8b39` (`docs(design): advance Nemo UI/UX Standard to v1.1 and record P0 baseline`)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**

## Executive Summary (VI)

Đã hoàn tất giai đoạn **P1** (ưu tiên cao nhất theo yêu cầu):
- **P1-A (`CustomizeScreen` — "Âm thanh & Chuyển động"):** Gỡ bỏ nút `"Đồng bộ gói SFX Tương lai (OTA)"` khỏi UI người dùng (giữ nguyên service/test cho admin/provisioning), rút gọn nhãn `"Nemo Tương lai (Sci-Fi / Minion)"` thành `"Nemo Tương Lai"` (giữ nguyên key `nemo_cyber_future`), thêm `selectedItemBuilder` cắt ellipsis gọn gàng cho dropdown âm thanh và điệu nhảy, báo lỗi trung thực khi gói âm thanh chưa sẵn sàng trên Nemo, khóa điều khiển khi mất kết nối WS mà vẫn giữ giá trị đã lưu, căn chỉnh nhãn phần trăm `minWidth: 44`.
- **P1-B (`ScheduleScreen` — "Nhạc chuông & Âm lượng" & FAB):** Gỡ bỏ nút `"Đồng bộ nhạc chuông mới (OTA)"`, tăng `childrenPadding` trên của `ExpansionTile` lên `12px` để nhãn `"Chuông báo thức"` không còn bị cắt nửa chữ (kể cả ở cỡ chữ `200%`), nâng nút nghe thử (Play) lên `48×48`, dùng token màu `context.nemoColors` sửa lỗi tương phản Dark Mode cho thanh filter và tiêu đề lịch, và gộp layout thành một `RefreshIndicator` + `CustomScrollView` duy nhất kèm khoảng đệm cuối `96 + safeAreaBottom` để nút `"Thêm lịch"` không bao giờ che mục cuối hoặc điều khiển.
- **Sửa lỗi bố cục phát hiện qua ma trận test P1:** Cố định chiều cao hợp lý (`mainAxisExtent`) và chặn `size <= 0` cho `_EyePairPainter` ở lưới chọn mắt tại `320×640` / `200%` (giữ nguyên `crossAxisCount: 3` ở `200%` để khớp test hồi quy `ui_standard_regression_test.dart`); chuyển cặp nút `"Bắt đầu hẹn giờ"` / `"Tắt chuông"` sang xếp dọc khi cỡ chữ rất lớn (`> 20px` từ `14px` base) để hết tràn ngang 39px ở `360px / 200%`.
- **Kiểm thử & ảnh đối chiếu:** `flutter analyze --no-fatal-infos` (0 error, 0 warning, 102 infos baseline/Flutter 3.50) và `flutter test` (**89/89 PASS**, gồm 72 test cũ + 17 test mới trong `p1_ui_polish_test.dart`). Đã chụp và kiểm tra trực quan bộ ảnh **BEFORE/AFTER** bằng dữ liệu giả lập.

**Bước tiếp theo:** Chờ owner duyệt P0–P1 (ảnh trước/sau & commit), sau đó triển khai **P2** (Đồng bộ lịch tất cả, chống trùng, giới hạn 20 mục).

## Technical Details (EN)

### Files Changed in P1
- `app/nemo_app/lib/features/customize/customize_screen.dart`
  - Removed unused `audio_ota_sync.dart` import, `_syncingSfx`, `_sfxCancelRequested`, `_sfxProgress`, `_syncSfxPackOta()`, and consumer SFX OTA button/progress block.
  - Changed display label of `'nemo_cyber_future'` from `'Nemo Tương lai (Sci-Fi / Minion)'` to `'Nemo Tương Lai'`.
  - Added `selectedItemBuilder` with `maxLines: 1, overflow: TextOverflow.ellipsis` on sound pack and dance dropdowns.
  - Mapped `set_sound_pack` failures containing `not found` / `missing` / `unsupported` / `unknown` to `'Gói âm thanh chưa sẵn sàng trên Nemo'`; otherwise `'Không xác nhận được thay đổi'`.
  - Disabled volume slider, dance switch, dance dropdown, and intensity slider when `!wsConnected` while preserving persisted state; used `ConstrainedBox(minWidth: 44)` on `%` labels and semantic `colors`.
  - Fixed pre-existing eye-theme grid zero-height painter crash at `320×640` and `360×800 textScale=2.0` (`mainAxisExtent: largeEyeLabels ? 124 : 78`, keeping `crossAxisCount: largeEyeLabels ? 3 : 4`, plus `if (size.width <= 0 || size.height <= 0) return;` in `_EyePairPainter.paint`).
- `app/nemo_app/lib/features/scheduler/schedule_screen.dart`
  - Removed unused `audio_ota_sync.dart` import, `_otaSyncing`, `_otaCancelRequested`, `_otaProgress`, `_syncRingtonesOta()`, and consumer ringtone OTA button/progress block.
  - Set `ExpansionTile` `childrenPadding: const EdgeInsets.fromLTRB(16, 12, 16, 16)` with transparent `shape` / `collapsedShape`.
  - Applied `context.nemoColors` to `ExpansionTile`, `_KindTabPill`, filter strip, empty state, and schedule cards (fixes Dark Mode contrast issues spotted in BEFORE screenshots).
  - Updated `_SoundSettingRow`: `selectedItemBuilder` ellipsis, `48×48` Play button target, `ConstrainedBox(minWidth: 44)` on `%`, semantic colors.
  - Replaced `Column` + nested `Expanded(RefreshIndicator(ListView.separated(...)))` with a single `RefreshIndicator` + `CustomScrollView` (`AlwaysScrollableScrollPhysics`) and trailing `SliverToBoxAdapter(child: SizedBox(height: 96 + MediaQuery.paddingOf(context).bottom))`.
  - Stacked Quick Timer action buttons vertically when `MediaQuery.textScalerOf(context).scale(14) > 20` to resolve the 39px horizontal overflow at `360×800 textScale=2.0`.
- `app/nemo_app/test/p1_ui_polish_test.dart`
  - 17 new widget tests covering OTA removal, `'Nemo Tương Lai'` label & `'droid_sci_fi'`/`'nemo_cyber_future'` RPC behavior, truthful missing-pack error handling, `48×48` Play button, sound preview/dropdown callbacks, FAB non-overlap after scrolling to `maxScrollExtent`, and zero-overflow matrix (`320×640`, `360×800` Light/Dark, `390×844`, `430×932`, `1280×800`, `360×800` at `textScale=2.0`).
- **Preserved unchanged:** `app/nemo_app/lib/core/services/audio_ota_sync.dart` and `app/nemo_app/test/audio_ota_sync_test.dart`.

### Before / After Screenshot Matrix (Synthetic Fixtures, `flutter test`, `pixelRatio: 2.0`)

| Surface | BEFORE | AFTER | Verified |
| --- | --- | --- | --- |
| Customize `360×800` Light | [`before/customize_360_light.png`](screenshots/p1/before/customize_360_light.png) | [`after/customize_360_light.png`](screenshots/p1/after/customize_360_light.png) | Single-line `"Nemo Tương Lai"`, no SFX OTA button, aligned `75%`/`80%` |
| Customize `360×800` Dark | [`before/customize_360_dark.png`](screenshots/p1/before/customize_360_dark.png) | [`after/customize_360_dark.png`](screenshots/p1/after/customize_360_dark.png) | Clean dark contrast, no OTA button |
| Customize `360×800` `200%` | — | [`after/customize_360_light_200.png`](screenshots/p1/after/customize_360_light_200.png) | Graceful ellipsis (`"Nemo Tư..."`, `"Tự động t..."`), zero overflow |
| Customize extra viewports | — | `after/customize_{390_light,430_dark,1280_light}.png` | Captured & green in widget suite |
| Schedule `360×800` Light | [`before/schedule_360_light.png`](screenshots/p1/before/schedule_360_light.png) | [`after/schedule_360_light.png`](screenshots/p1/after/schedule_360_light.png) | `"Chuông báo thức"` unclipped, no ringtone OTA button |
| Schedule `360×800` Dark | [`before/schedule_360_dark.png`](screenshots/p1/before/schedule_360_dark.png) | [`after/schedule_360_dark.png`](screenshots/p1/after/schedule_360_dark.png) | Unclipped label, dark filter strip & card titles fixed |
| Schedule `360×800` bottom scroll | — | [`after/schedule_360_bottom.png`](screenshots/p1/after/schedule_360_bottom.png) | Last item & controls clear above `"Thêm lịch"` FAB |
| Schedule `360×800` `200%` | — | [`after/schedule_360_light_200.png`](screenshots/p1/after/schedule_360_light_200.png) | Unclipped `"Chuông báo thức"`, zero overflow |
| Schedule extra viewports | — | `after/schedule_{390_light,430_dark,1280_light}.png` | Captured & green in widget suite |

Note: Thick black outline around `FloatingActionButton.extended` in headless test PNGs is Flutter's software test shadow rendering (`debugDisableShadows`), not a widget border.

### Verification Status

| Check | Status | Notes |
| --- | --- | --- |
| `flutter analyze --no-fatal-infos` | PASS | 0 errors, 0 warnings, 102 info notices (pre-existing Flutter 3.50 `material.dart` deprecations + `prefer_const_constructors`) |
| `flutter test` | PASS | **89/89** passed (72 existing including `audio_ota_sync_test.dart` & `ui_standard_regression_test.dart`, + 17 new `p1_ui_polish_test.dart`) |
| Backend / Cloud / Worker / D1 / Firmware impact | NONE | Diff restricted to `Agent.md`, `app/nemo_app/AGENTS.md`, `app/nemo_app/lib/features/{customize,scheduler}/`, `app/nemo_app/test/p1_ui_polish_test.dart`, `docs/design/`, and `docs/ui-polish/` |
| Physical device / Safari / Chrome / Native CI | NOT_RUN | Deferred to P5 (local/fixture verification only in P1) |

### P1 Follow-up Update (Owner Review)
- Removed `floatingActionButton` from `ScheduleScreen` completely so no floating button ever obscures alarm rows at any scroll position (top, intermediate, bottom).
- Added compact inline `_ScheduleListHeader` (`'Lịch đã đặt'` + count badge + primary `FilledButton.icon` `'Thêm lịch'`, `minHeight: 44`, explicit `NemoTheme.fontFamily`, wraps cleanly at large text scales `>= 1.5×`).
- Shortened Quick Timer primary CTA from `'Bắt đầu hẹn giờ'` to single-line `'Bắt đầu'` (`maxLines: 1`).
- Added `isExpanded: true` + `selectedItemBuilder` ellipsis on both dropdowns inside the `'Thêm lịch mới'` dialog so narrow widths never overflow.
- Updated `p1_ui_polish_test.dart` to assert zero `FloatingActionButton`, zero overlap with Switches/delete buttons at `scroll = 0.0 / 0.4 / 1.0`, single-line `'Bắt đầu'`, and dialog open/close.
- Updated screenshots under `docs/ui-polish/screenshots/p1/after/` including `schedule_360_mid.png`.

### Rollback
Revert P1 commit (or reset `feat/nemo-ui-ux-polish-v1-1` to `13f8b39` for P0 only, or `6a8d47c` for untouched Wave 1 baseline). No backend, D1, Worker, firmware, or OTA migrations exist.
