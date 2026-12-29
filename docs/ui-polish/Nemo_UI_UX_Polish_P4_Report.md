# Nemo UI/UX Polish — P4 Report

- **Date:** 2026-12-29
- **Branch:** `feat/nemo-ui-ux-polish-v1-1`
- **Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
- **Prior commits:** `13f8b39` (P0), `e7ddd9e` (P1), `d5806e3` (P1 follow-up), `f0b2b06` (P2), `6ea3d60` (P2 safety hardening), `7d299c2` (P3)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**

## Executive Summary (VI)

Đã hoàn tất giai đoạn **P4** (Hero ảnh thật & 3 thẻ tương tác mẫu render 3D từ CAD Nemo thật):
- Đóng gói **local** 5 ảnh thật từ `Hdchipeo/chotdiy_web@134221e` (`hero-small.webp`, `hero.webp`, `night.webp`, `front.webp`, `profile.webp`) vào `app/nemo_app/assets/images/nemo/` — **không hotlink**.
- Tự động chọn ảnh Hero theo độ rộng & chế độ sáng/tối (`night.webp` cho Dark, `hero-small.webp` cho mobile `<600px`, `hero.webp` cho tablet/desktop).
- Render 3 thẻ pilot từ **chính mesh CAD STL của Deskbot-2** (`sim/mujoco_sim/assets/meshes/`) bằng **Blender 5.3.1 (Cycles)** theo đúng tỉ lệ/khớp `deskbot2.xml` (màu vỏ trắng mờ, đế đỏ san hô, màn AMOLED đen bóng, mắt xanh `#35DCFF`, **không có nút vật lý tưởng tượng**):
  1. `card_touch.webp` (`10.5 KB`) — Chạm đầu (mắt cười cong + cung cam phía trên trán)
  2. `card_wake_conversation.webp` (`9.7 KB`) — Đánh thức / Trò chuyện (sóng âm cam gọn cạnh đầu)
  3. `card_rest.webp` (`8.7 KB`) — Nghỉ ngơi (ánh sáng dịu, mắt khép nhẹ)
- Đã xuất contact sheet 3-up ([`nemo_p4_pilot_contact_sheet.png`](screenshots/p4/nemo_p4_pilot_contact_sheet.png)) và ảnh Overview trước/sau để owner duyệt.
- Sửa 2 lỗi bố cục khi kiểm tra trực quan & test: tăng chiều cao khung ảnh thẻ theo breakpoint (`108 / 136 / 164px` không dùng `LayoutBuilder` bên trong `IntrinsicHeight`) để không cắt đầu/đế trên desktop, và thêm `Flexible` cho nhãn nguồn điện `"Nguồn USB"` để hết tràn 9.6px ở `360px / 200%`.

**Ghi chú nguồn CAD:** Plugin `gdrive` chưa đăng nhập, nhưng kho mã đã có sẵn đúng mesh CAD xuất từ `3D model/DeskBot-2.iges.gz` tại `sim/mujoco_sim/assets/meshes/`. Toàn bộ thông số kích thước, dung lượng, SHA-256 ghi trong [`P4_Asset_Manifest.md`](P4_Asset_Manifest.md).

## Technical Details (EN)

### Files Changed in P4
- `tools/asset_pipeline/render_nemo_p4_cards.py` — reproducible Blender 5.3.1 Cycles script using `sim/mujoco_sim/assets/meshes/*.stl` and `deskbot2.xml` transforms.
- `app/nemo_app/assets/images/nemo/{hero-small,hero,night,front,profile}.webp` — authentic local copies from `Hdchipeo/chotdiy_web@134221e`.
- `app/nemo_app/assets/images/nemo/renders/{card_touch,card_wake_conversation,card_rest}.webp` — 800×520 WebP pilot renders (~8.5–10.5 KB each).
- `app/nemo_app/pubspec.yaml` — registered `assets/images/nemo/` and `assets/images/nemo/renders/`.
- `app/nemo_app/lib/core/media/deskbot_media.dart` — added local asset constants and `DeskbotMedia.heroFor(width:, dark:)`.
- `app/nemo_app/lib/features/dashboard/nemo_home_widgets.dart` — wired responsive/dark hero photo with fallback `errorBuilder`, wired 3D CAD renders into `NemoDiscoveryArtwork` with vector fallback, responsive `NemoDiscoveryCard` image heights (`108/136/164px`, compatible with `IntrinsicHeight`), and `Flexible` on `power!.label` (`360px / 200%` fix).
- `app/nemo_app/test/p4_assets_overview_test.dart` — 6 new tests verifying `heroFor`, bundled asset selection on Overview, absence of utility shortcuts on Overview, fallback resilience, and zero overflow (`360×800` Light/Dark, `1280×800`, `360×800 textScale=2.0`).

### Before / After Overview Evidence
- **BEFORE (Wave 1 baseline in repo):**
  - `docs/fleet/nemo-wave1-ui-review/after/360-light-overview.webp`
  - `docs/fleet/nemo-wave1-ui-review/after/360-dark-overview.webp`
  - `docs/fleet/nemo-wave1-ui-review/after/1280-light-overview.webp`
- **AFTER (P4 authentic hero + Blender 3D CAD pilot cards):**
  - [`screenshots/p4/nemo_p4_pilot_contact_sheet.png`](screenshots/p4/nemo_p4_pilot_contact_sheet.png)
  - [`screenshots/p4/after/overview_360_light.png`](screenshots/p4/after/overview_360_light.png)
  - [`screenshots/p4/after/overview_360_dark.png`](screenshots/p4/after/overview_360_dark.png)
  - [`screenshots/p4/after/overview_1280_light.png`](screenshots/p4/after/overview_1280_light.png)

### Rollback
Revert P4 commit back to `6ea3d60` (restores prior photo path and vector discovery artwork). Zero backend/firmware impact.
