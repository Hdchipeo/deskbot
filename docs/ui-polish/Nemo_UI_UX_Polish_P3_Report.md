# Nemo UI/UX Polish — P3 Report

- **Date:** 2026-12-29
- **Branch:** `feat/nemo-ui-ux-polish-v1-1`
- **Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
- **Prior commits:** `13f8b39` (P0), `e7ddd9e` (P1), `d5806e3` (P1 follow-up inline Add Schedule), `f0b2b06` (P2 bulk calendar sync)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**

## Executive Summary (VI)

Đã hoàn tất giai đoạn **P3** (Trải nghiệm hội thoại mượt & trung thực):
- **Gõ chữ mượt an toàn tiếng Việt/emoji:** Chuyển hiệu ứng hiện chữ sang `AnimationController` theo VSync (thay vì `Timer.periodic`), cắt theo cụm grapheme (`String.characters`), tăng tốc có trần (`80–380ms`) để tin dài kết thúc nhanh, chạm bong bóng để hiện ngay, và **tắt hoàn toàn** hiệu ứng khi bật reduced motion hoặc khi tải lịch sử cũ.
- **Ngắt lời & đồng bộ trung thực:** Khi `interrupted == true`, dừng animation ngay lập tức, giữ nguyên nội dung đã nhận và gắn nhãn `"Đã ngắt lời"`. Tin nhắn cũ tải tức thì qua `historyMessageIds`. Không tạo thêm bất kỳ lời gọi AI/audio/provider nào.
- **Cuộn thông minh:** Chỉ tự động cuộn khi đang ở gần đáy hoặc người dùng vừa gửi tin. Khi kéo lên đọc lại lịch sử và có tin mới đến, giữ nguyên vị trí cuộn và hiện nút **`↓ Tin nhắn mới`** gọn phía trên ô nhập.
- **Tách trạng thái đánh thức tiếng Việt:** `Say "Nemo" to wake me.` hiển thị thành pill trạng thái trung lập **`Gọi ‘Nemo’ để đánh thức`** (không xóa dữ liệu lưu trữ, không đụng tới câu tiếng Anh hội thoại bình thường).
- **Header gọn & Dark Mode:** Bỏ tên robot trùng lặp trong header chat (đã có ở AppBar shell), giữ chấm trạng thái đồng bộ trực tiếp, nút làm mới và đưa `"Xóa lịch sử thoại"` vào menu `...` (kèm hộp thoại xác nhận). Dùng token màu `context.nemoColors` cho Dark Mode trong khi giữ nguyên màu bong bóng `#007AFF`.
- **Kiểm thử:** `flutter analyze --no-fatal-infos` (0 error, 0 warning, 98 infos) và `flutter test` (**105/105 PASS**).

## Technical Details (EN)

### Files Changed in P3
- `app/nemo_app/lib/features/voice_chat/voice_chat_controller.dart`
  - Added `Set<String> historyMessageIds` on `VoiceChatState`, populated on `loadInitial()` and `loadOlder()`, cleared on `clearHistory()` and `voice_transcripts_cleared`.
  - Preserved existing non-empty user text on replay/reconcile in `_mergeMessages`.
- `app/nemo_app/lib/features/voice_chat/voice_chat_screen.dart`
  - Added `isKnownWakePrompt(VoiceTranscriptMessage)` matching only exact normalized wake prompt strings (`say "nemo" to wake me.`, `say “nemo” to wake me.`, `say nemo to wake me.`) on non-user messages.
  - Replaced manual `Timer.periodic` with VSync-driven `_StreamingBubbleText` (`SingleTickerProviderStateMixin` + `AnimationController`, grapheme-safe `String.characters`, bounded `80–380ms` duration, tap-to-reveal, instant on history/user/reduced-motion/interrupted).
  - Added `_SmoothMessageEntrance` (subtle fade+slide for newly arrived messages only, respecting `MediaQuery.disableAnimationsOf`).
  - Added scroll listener tracking `_isNearBottom` (`< 120px`), `_pendingUserScroll`, and floating **`Tin nhắn mới`** pill (`key: const Key('new_messages_pill')`).
  - Removed redundant `deviceName` from inner chat header; moved `'Xóa lịch sử thoại'` into `PopupMenuButton` (`tooltip: 'Tùy chọn hội thoại'`) with existing confirmation dialog.
  - Migrated header, canvas, composer, timestamps, empty state, and assistant bubbles to `context.nemoColors` while preserving `#007AFF` user bubble color.
  - Filtered known wake prompts out of timestamp divider gaps to prevent orphaned dividers.
- `app/nemo_app/test/voice_chat_screen_test.dart`
  - Updated clear-history flow to open `'Tùy chọn hội thoại'` overflow menu before tapping `'Xóa lịch sử thoại'`.
  - Settled VSync reveal animation (`pumpAndSettle`) before asserting full text on streaming transition.
- `app/nemo_app/test/p3_voice_chat_polish_test.dart`
  - 11 new tests covering `isKnownWakePrompt` boundary, instant history load, hidden redundant header title, overflow clear menu, Vietnamese/emoji streaming + mid-stream interruption, reduced motion, scroll anchor + `'Tin nhắn mới'` pill, and zero overflow across `320×640`, `360×800` Light/Dark, `430×932`, `1280×800`, and `textScale=2.0`.

### Screenshots (Synthetic Fixtures, `pixelRatio: 2.0`)
- [`after/chat_360_light.png`](screenshots/p3/after/chat_360_light.png)
- [`after/chat_360_dark.png`](screenshots/p3/after/chat_360_dark.png)
- [`after/chat_360_scrolled_pill.png`](screenshots/p3/after/chat_360_scrolled_pill.png)
- [`after/chat_360_light_200.png`](screenshots/p3/after/chat_360_light_200.png)
- [`after/chat_1280_light.png`](screenshots/p3/after/chat_1280_light.png)

Note: `[NO GLYPH]` box on `😊` in headless test PNGs is expected because no color emoji font is bundled in `FontManifest.json`; real Web/iOS/Android render emoji natively. Dark ring on the elevated pill is Flutter's `debugDisableShadows` software shadow rendering.

### Verification Status
- `flutter analyze --no-fatal-infos`: **PASS** (0 errors, 0 warnings, 98 infos)
- `flutter test`: **PASS (105/105)**
- Backend / Worker / D1 / Firmware / AI quota impact: **NONE**
- Real device / Safari / Chrome / streaming video capture: **NOT_RUN** (deferred to P5)

### Rollback
Revert the P3 commit back to `f0b2b06`. No schema, API, or firmware rollback required.
