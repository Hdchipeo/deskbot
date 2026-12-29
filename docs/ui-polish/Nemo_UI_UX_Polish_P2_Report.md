# Nemo UI/UX Polish — P2 Report

- **Date:** 2026-12-29
- **Branch:** `feat/nemo-ui-ux-polish-v1-1`
- **Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
- **Prior commits:** `13f8b39` (P0), `e7ddd9e` (P1), `d5806e3` (P1 follow-up inline Add Schedule)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**

## Executive Summary (VI)

Đã hoàn tất giai đoạn **P2** (Đồng bộ lịch một chạm):
- Xác định rõ nguồn gốc giới hạn **20 mục**: **không phải** do Cloud API (`nemo_phase2_api.mjs` không có trần 20 và đã idempotent theo SHA-256 `(userId, deviceId, calendar_key)`), mà là **giới hạn cứng ở UI cũ**. Giới hạn thật của firmware ESP32 `calendar_sync` là **`kMaxDatedEvents = 32`** sự kiện sắp tới không phải cả ngày.
- Thêm nút chính **`Đồng bộ tất cả (N)`** trong dialog **`Đồng bộ lịch`** mới (phương án chọn tay được thu gọn dưới nút phụ **`Chọn từng mục`**).
- Xử lý đồng bộ theo lô tuần tự (`batchSize = 10`), có tiến độ thật (`done/total`), nút **`Dừng`** hủy giữa chừng, chống trùng idempotent (bỏ qua mục không đổi, không ghi dư, không đụng lịch người dùng tự tạo), ưu tiên **32 sự kiện gần nhất** khi vượt dung lượng robot, và nút **`Thử lại mục lỗi (k)`** chỉ gửi lại mục thất bại.
- Không thay đổi Cloud/Worker/D1/firmware; giữ nguyên quyền lịch hiện tại của iOS/Android.
- Kiểm thử `p2_calendar_sync_test.dart`: **5/5 PASS**, `flutter analyze --no-fatal-infos`: 0 error, 0 warning (95 infos).

## Technical Details (EN)

### Limit & Architecture Trace
- **Cloud API (`cloud/deskbot-cloud/src/nemo_phase2_api.mjs:200–225`):** No 20-item limit; idempotent upsert keyed by SHA-256 of `[auth.userId, device.device_id, payload.calendar_key]`.
- **ESP32 Firmware (`esp32-s3-touch-amoled-1.75-deskbot.cc:2697–2725`):** Hard capacity `DeskbotRtcScheduler::kMaxDatedEvents = 32` upcoming non-all-day dated events (`"Calendar exceeds 32 upcoming items"`).
- **Root cause of 20-item cap:** Artificial `selected.length < 20` guard in legacy `schedule_screen.dart`.

### Files Changed in P2
- `app/nemo_app/lib/core/providers/app_providers.dart` — added injectable `CalendarEventReader` & `calendarReaderProvider` (defaults to existing `MethodChannel('store.chotdiy.nemo/phone_bridge')`).
- `app/nemo_app/lib/features/scheduler/schedule_controller.dart` — added `maxDeviceUpcomingEvents = 32`, `CalendarImportResult`, `calendarKeyForRow`, `isUpcomingTimedPayload`, `importCalendarBatch(...)` (bounded sequential batching, dedupe, unchanged detection, capacity accounting without evicting existing user alarms, cancel, partial-failure retry list, active device guard), delegated `importCalendar(...)`, and sorted/capped `_syncDatedCalendar()` to nearest 32 upcoming timed events.
- `app/nemo_app/lib/features/scheduler/schedule_screen.dart` — replaced legacy manual-checkbox dialog with `CalendarSyncDialog` (`Đồng bộ tất cả (N)`, collapsible `Chọn từng mục`, honest >32 notice, real progress + cancel, result breakdown + retry-failed-only, `context.nemoColors` Light/Dark).
- `app/nemo_app/test/p2_calendar_sync_test.dart` — 5 tests covering 25 events (>20), rerun idempotency (0 duplicates), user alarm preservation, 38 timed events capped to nearest 32, partial failure + retry-failed-only, mid-batch cancellation, and `CalendarSyncDialog` one-tap + toggle UX.

### Screenshots (Synthetic Fixtures, `pixelRatio: 2.0`)
- [`after/calendar_dialog_360_light.png`](screenshots/p2/after/calendar_dialog_360_light.png)
- [`after/calendar_dialog_360_dark.png`](screenshots/p2/after/calendar_dialog_360_dark.png)
- [`after/calendar_dialog_select_mode.png`](screenshots/p2/after/calendar_dialog_select_mode.png)
- [`after/calendar_dialog_over32_result.png`](screenshots/p2/after/calendar_dialog_over32_result.png)

### Verification Status
- `flutter analyze --no-fatal-infos`: **PASS** (0 errors, 0 warnings, 95 infos)
- `flutter test test/p2_calendar_sync_test.dart`: **PASS (5/5)**
- Backend / Worker / D1 / Firmware impact: **NONE**
- Real iOS/Android calendar permission tests: **NOT_RUN** (deferred to P5 physical device gate; synthetic fixtures only)

### Safety Hardening Update (Owner Review)
- Added `CalendarSyncPreflight` + `preflightCalendarImport(rows)`: merges existing **enabled** upcoming timed schedules with incoming rows BEFORE any Cloud write or robot RPC; preserves all existing enabled items first, excludes disabled/cancelled items from slot counts, and explicitly defers overflow instead of silently dropping or evicting prior events.
- Batches **only Cloud writes** (`POST`/`PUT` chunks of 10); NEVER calls `calendar_sync` inside the batch loop. Calls `_syncDatedCalendarDetailed()` **exactly once** after `load()`.
- Hardened `_syncDatedCalendarDetailed()` to **fail closed** when `eligible.length > 32` (removed `.take(32)`), detect older firmware without `calendar_sync` (`olderFirmware = true`), and verify **all three ACK fields**: `reply['ok'] == true`, `reply['data']['persisted'] == true`, and `reply['data']['count'] == rows.length`.
- Updated `CalendarSyncDialog` CTA to truthful **`Đồng bộ 32/35 mục`** (when overflow exists) and separated result sections **`Trên Cloud`** vs **`Trên robot Nemo`** (`appliedCount/32` or explicit error/older-firmware notice).
- Expanded `p2_calendar_sync_test.dart` to **8/8 PASS**: `19 → 21 → 32 → 33` progression, 5 existing + 30 incoming with single `calendar_sync` RPC, moved/cancelled recurring occurrences, partial Cloud write failure, older firmware, ACK count mismatch, direct `syncDatedCalendar()` >32 fail-closed, and dialog CTA/result breakdown.

### Rollback
Revert the P2 commit back to `d5806e3`. No schema, API, or firmware rollback required.
