# Nemo UI/UX Polish v1.1.1 & v1.2 English Reply Suggestions — Release Review Report

- **Date:** 2026-12-30
- **Branch:** `feat/nemo-ui-ux-polish-v1-1-1` (branched from frozen `e1de0b1`)
- **Canonical Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1.1** (v1.1 archived at [`docs/design/history/NEMO_UI_UX_STANDARD_v1.1.md`](../design/history/NEMO_UI_UX_STANDARD_v1.1.md))
- **Code Commits (separated cleanly):**
  - **v1.1.1:** `e29081a` (`feat(app): implement UI/UX Polish v1.1.1 (CAD Quick Start, hero loop, hide Graphics V2, simplified chat)`)
  - **v1.2:** `38a7089` (`feat(chat): add v1.2 feature-flagged English Reply Suggestions`, updated cleanly in place — production default **OFF**, A-or-B choice replies + strict suppression)
- **Isolated DB-001 Beta Preview (LIVE):** **`https://nemo.chotdiy.store/app/db001-beta/`**
- **Active Worker Version:** **`v76` (`65dd0260-ecbf-49f9-8890-aa58efaf32d0`)** (beta built with `--dart-define=NEMO_ENGLISH_REPLY_SUGGESTIONS=true`; production default remains `false`)
- **Rollback Pin (`v73`):** **`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`**
- **Production `/app/` Status:** **UNCHANGED (`944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa`) — HOLD pending explicit owner GO**

## Tóm tắt ngắn gọn (VI)

Đã hoàn tất phản hồi review thực tế từ chủ sở hữu thành 2 commit tách biệt (**`v1.1.1` = `e29081a`**, **`v1.2` = `29f57fa`**), nâng chuẩn thiết kế lên **v1.1.1**, và triển khai lên **chỉ bản preview cô lập DB-001 (`https://nemo.chotdiy.store/app/db001-beta/`)** — **production `/app/`, Worker code, 20/20 bindings, firmware, OTA, Gateway và dữ liệu người dùng giữ nguyên 100%**:
1. **Minh họa 3D CAD đồng bộ cho toàn bộ Quick Start & chi tiết:** Đã render thêm 3 thẻ Blender (`card_tap.webp`, `card_double_tap.webp`, `card_swipe.webp`, tổng `36.6 KB`), thay thế 2D vector mặc định (giữ 2D làm `errorBuilder` fallback), không có nút ảo.
2. **Hero loop thật, tối ưu & tôn trọng reduced motion:** Đã cắt nén 8.0s loop không tiếng (`hero-loop.webp`, `262,666 B`, `480×300`, `10 fps`) từ video thật `chotdiy_web@134221e:demo-one.mp4`, kèm poster tĩnh khi đang nạp/lỗi hoặc bật giảm chuyển động, khung cố định không giật layout.
3. **Ẩn hoàn toàn Graphics V2 chưa phát hành khỏi UI người dùng:** Chặn bởi cả cờ release/admin lẫn capability thiết bị (`graphics_v2_enabled`); chỉ hiện `Library50`, giữ nguyên RBAC và override admin/dev.
4. **Trạng thái chat trung thực & ô nhập tin gọn hơn:** Đổi `"Đang đồng bộ trực tiếp"` → `"Trực tuyến"` / `"Robot ngoại tuyến"` / `"Ngoại tuyến"`; bỏ icon TV/desktop khỏi thanh nhập mặc định và chuyển `"Hiện trên màn hình Nemo"` vào menu `...` khi robot trực tuyến.
5. **v1.2 English Reply Suggestions (feature flag riêng):** Hiện 2–3 chip gợi ý tiếng Anh A1–A2 chỉ khi đang trò chuyện tiếng Anh (ưu tiên `reply_suggestions` cấu trúc từ backend nếu có); chạm để điền vào nháp, **không bao giờ tự gửi**; **0 chip** trong chế độ tiếng Việt hoặc sau lượt người dùng; đã xác minh thực tế trên hội thoại tiếng Việt DB-001.

**Đề nghị chủ sở hữu review nhanh trên `https://nemo.chotdiy.store/app/db001-beta/` trước khi quyết định GO promote production.**

## 1. Summary of Changes

### v1.1.1 (`e29081a`) — Owner Live Beta Feedback
1. **CAD 3D Quick Start & Detail Visuals:**
   - Extended [`tools/asset_pipeline/render_nemo_p4_cards.py`](../../tools/asset_pipeline/render_nemo_p4_cards.py) with `--only-quick-start` using the exact verified STL rig (matte white shell, coral-red ears `|x| > 0.0336` / `832` polys, coral-red base, rounded-rect cyan eyes, seamless shadow-catcher studio, zero fictitious buttons).
   - Generated & compressed:
     - `card_tap.webp`: `11,924` B · SHA-256 `7d7e1d05877803f9076e2aeaea64ae225d7964647f548191db693552901fafb9`
     - `card_double_tap.webp`: `13,660` B · SHA-256 `da756da04118840604497225935baeea9560fe0ad2be92523a9125469f70a07d`
     - `card_swipe.webp`: `11,018` B · SHA-256 `bbc48d022d7e701bd3c92b1e3230cd47a0b4477cefac2f353969712e36804b64`
   - Replaced `_GesturePainter` primary rendering in `QuickStartIllustration` with matching CAD renders (`BoxFit.contain` over `#DCDCDE`), retaining reduced-motion-safe subtle scale replay and keeping `_GesturePainter` strictly as `errorBuilder` fallback.
2. **Genuine Muted Loop Hero (`hero-loop.webp`):**
   - Sourced directly from genuine Nemo video `Hdchipeo/chotdiy_web@134221e:public/images/nemo/demo-one.mp4` (`540×960`, 17.5s).
   - Cropped/encoded 8.0s (`0.5s–8.5s`), muted, `480×300`, `10 fps`, infinite loop animated WebP via `img2webp -loop 0 -lossy -q 62 -m 4 -d 100`:
     - `hero-loop.webp`: **`262,666` B** (~257 KiB) · SHA-256 `3bec42ece48ecbe5ef61f55a5028604f5886752298f02f85f71ccd8b71b0764c`.
   - `NemoHomeHeroCard` keeps fixed `height: imageHeight` (zero CLS), shows responsive/dark static poster (`DeskbotMedia.heroFor`) until first animated frame decodes or on error, and renders static poster when `MediaQuery.disableAnimationsOf(context)` is enabled.
3. **Hide Unreleased Graphics V2 from Consumer UI:**
   - Added `NemoDevice.graphicsV2Enabled` (default `false`), `AppConfig.graphicsV2ConsumerRelease` (`NEMO_GRAPHICS_V2_RELEASE`, default `false`), and `AppConfig.graphicsV2AdminPreview` (`NEMO_GRAPHICS_V2_ADMIN_PREVIEW`, default `false`).
   - `ScenariosScreen` hides the `Library50` / `Graphics V2` segmented control and all `P5-F RC1`, `PSRAM`, `Foley`, and staging metadata unless **both** a release/admin flag and `device.graphicsV2Enabled == true` (or explicit `allowGraphicsV2Override: true` for admin/dev tests). `GraphicsV2Controller` RBAC remains intact.
4. **Truthful Chat Status & Simplified Composer:**
   - Replaced `"Đang đồng bộ trực tiếp"` / `"Đồng bộ đám mây"` / `"Ngoại tuyến — vẫn chat được"` with `"Trực tuyến"` / `"Robot ngoại tuyến"` / `"Ngoại tuyến"`.
   - Removed the `CupertinoIcons.tv` monitor icon from the default composer row; preserved `"Hiện trên màn hình Nemo"` inside the header overflow (`...`) menu when `devState.ready == true`.

### v1.2 (`38a7089`) — Feature-Flagged English Reply Suggestions (Polished)
- Added `AppConfig.englishReplySuggestionsEnabled` (`NEMO_ENGLISH_REPLY_SUGGESTIONS`, **default `false` in production**; isolated DB-001 beta opts in with `--dart-define=NEMO_ENGLISH_REPLY_SUGGESTIONS=true`) and optional `VoiceTranscriptMessage.replySuggestions` parsing (`json['reply_suggestions']`).
- Polished pure helper [`english_reply_suggestions.dart`](../../app/nemo_app/lib/features/voice_chat/english_reply_suggestions.dart):
  - Returns `[]` when disabled, **offline**, sending, empty, partial, user turn, wake prompt, or Vietnamese conversation.
  - Prefers sanitized structured `last.replySuggestions` (2–3 short safe English strings) from backend/provider when available.
  - Recognizes **explicit A-or-B choice questions** before yes/no detection and offers direct beginner-friendly answers + one natural follow-up (e.g., `"Great! Would you like to practice English greetings or vocabulary today?"` → `"Let’s practice greetings."`, `"Let’s practice vocabulary."`, `"Which one is easier?"`).
  - **Never emits generic yes/no replies** to choice (`or`) or open-ended (`what/which/why/where/when/who/how`) questions, and **suppresses chips** whenever intent cannot be inferred reliably.
  - Zero fabricated personal facts and zero extra blocking requests.
- Rendered horizontally scrollable warm-orange pill chips above the composer (`fontFamily: NemoTheme.fontFamily` explicitly set). Tapping fills an editable draft and focuses input — **never auto-sends**.

### Isolated Backend Proposal for Structured Suggestions (NOT Deployed / Out of UI Scope)
To upgrade v1.2 from deterministic intent matching to LLM-generated contextual chips without affecting UI stability or latency:
1. Extend `handleOwnerVoiceChat` (`cloud/deskbot-cloud/src/nemo_api.mjs`) with an optional structured field `reply_suggestions?: string[]` (max 3 items, each ≤ 48 chars, ASCII/English only) emitted only when conversation language is English.
2. Persist/pass through via WS `voice_transcript` events and `voice-transcripts` JSON (additive nullable column or JSON metadata — zero breaking changes for older clients).
3. Enforce a hard fail-open timeout: if the provider omits or fails to return structured chips, clients seamlessly fall back to the existing zero-latency local helper without blocking chat responses.

## 2. Deployment & Parity Proof (Isolated DB-001 Beta Only)

| Check | Baseline (`v73`) | Deployed (`v76`) | Status |
| --- | --- | --- | --- |
| Worker Version ID | `9e0b4a5d-9d7f-4862-aa08-91ccdde4165a` | `65dd0260-ecbf-49f9-8890-aa58efaf32d0` | **ACTIVE** |
| Bundled `worker.js` SHA-256 | `7b7162b62e5ec6ce1f65f5f1dc3de8302e9fa232653841805da05f8103910e62` | `7b7162b62e5ec6ce1f65f5f1dc3de8302e9fa232653841805da05f8103910e62` | **EXACT BYTE MATCH** |
| Bindings & Env Vars | `20` bindings | `20` bindings (`binding_diffs = []`) | **20/20 EXACT MATCH** |
| Changed Assets Uploaded | `175` unchanged | `3` files under `/app/db001-beta/` only | **ISOLATED** |
| Prod `/app/main.dart.js` | `944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa` | `944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa` | **UNCHANGED** |
| Beta `/app/db001-beta/main.dart.js` | `974b3dcc…` (`v75`) | `a83d554c027c76dc3d4f8603f65816062c46bc6afe61351d9fd33a5fad3922bb` | **VERIFIED (`38a7089`, beta flag ON)** |
| v1.1.1 Visual Assets | `e29081a` | `git diff e29081a..HEAD -- app/nemo_app/assets/` empty | **100% FROZEN** |

## 3. Verification & Evidence Screenshots

- **Automated:** `flutter analyze --no-fatal-infos` (**0 errors, 0 warnings**), `v1_2_english_reply_suggestions_test.dart` (**5/5 PASS**: default OFF, greetings-or-vocabulary A-or-B direct choices + follow-up, open-ended/ambiguous/Vietnamese/offline/stale suppression, draft-only tap & clear on next turn), full suite (**121/121 PASS**).
- **Live Chrome Read-Only QA on `https://nemo.chotdiy.store/app/db001-beta/` (`v75`):**
  - **36/36 network requests HTTP `200`, 0 console errors, 0 horizontal overflow (`1280×800`, `390×844`).**
  - `hero-loop.webp` verified animating inside fixed hero container (800ms apart, zero layout shift).
  - Quick Start `Tương tác với Nemo` detail sheet rendered all 3D CAD assets (`card_tap`, `card_double_tap`, `card_swipe`, `card_touch`).
  - Scenarios tab completely hid `Graphics V2`, `Library50` toggle, and technical metadata.
  - Voice Chat displayed truthful **`Trực tuyến`**, removed desktop/TV icon from default composer, preserved **`Hiện trên màn hình Nemo`** inside overflow `...` menu, and showed **zero English reply chips** during real Vietnamese conversation (verified visually without archiving personal chat text into Git).
- **Synthetic Fixture Screenshots (zero PII, real `Inter` + `MaterialIcons` + `CupertinoIcons`):**
  - [`screenshots/v1_1_1/overview_360_light.png`](screenshots/v1_1_1/overview_360_light.png)
  - [`screenshots/v1_1_1/overview_360_dark.png`](screenshots/v1_1_1/overview_360_dark.png)
  - [`screenshots/v1_1_1/quick_start_3d_detail_360.png`](screenshots/v1_1_1/quick_start_3d_detail_360.png)
  - [`screenshots/v1_1_1/scenarios_consumer_library50_360.png`](screenshots/v1_1_1/scenarios_consumer_library50_360.png)
  - [`screenshots/v1_1_1/voice_chat_simplified_and_v1_2_chips_360.png`](screenshots/v1_1_1/voice_chat_simplified_and_v1_2_chips_360.png)

## 4. Remaining Gates Before Production Promotion

- [ ] **Owner review on `https://nemo.chotdiy.store/app/db001-beta/`** (visual feel of `hero-loop.webp`, 3D Quick Start sheet, simplified chat composer, and English conversation test for v1.2 chips).
- [ ] **Safari 26.2 manual check** (reduced motion, WebP animated loop playback, composer layout).
- [ ] **Physical iOS / Android QA** (once signed builds or physical device are available).
- [ ] **Explicit owner GO** before updating production `/app/` (instant rollback pin remains `v73` `9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`).
