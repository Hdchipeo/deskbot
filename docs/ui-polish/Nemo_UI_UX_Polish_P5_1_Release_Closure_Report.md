# Nemo UI/UX Polish v1.1 — P5.1 Release Closure Report

- **Date:** 2026-12-30
- **Branch:** `feat/nemo-ui-ux-polish-v1-1`
- **Frozen code SHA:** `e1de0b1cb71ef8716bba085601bbb37fa1e2124e` (**0 code/asset/CAD edits after freeze**)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**
- **Isolated DB-001 Beta Preview (LIVE):** **`https://nemo.chotdiy.store/app/db001-beta/`**
- **Active Worker Version:** **`v74` (`7a2b41af-63c5-4992-ac17-d49784d6d230`)**
- **Rollback Pin (`v73`):** **`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`** (verified live rollback drill `v74 → v73 → v74`)
- **Production `/app/` Status:** **UNCHANGED (`944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa`) — HOLD pending explicit owner GO**

## Tóm tắt điều hành (VI)

Đã hoàn tất đóng băng **Nemo UI/UX Polish v1.1** từ chính xác mã nguồn **`e1de0b1`**, giữ nguyên thiết kế và 3 ảnh render 3D CAD đã duyệt:
1. **Nguyên nhân icon ô vuông (`□`) trên ảnh Overview trước đây:** **KHÔNG phải lỗi app.** Script chụp ảnh headless `flutter test` trước đó chỉ nạp font chữ `Inter` mà quên nạp `MaterialIcons-Regular.otf` và `CupertinoIcons.ttf` vào `FontLoader`. Khi nạp đủ cả hai font đã đóng gói (`FontManifest.json`), toàn bộ icon hiển thị sắc nét trên `360px` Light/Dark và `1280px` Light.
2. **Triển khai thành công DB-001 Beta Preview cô lập (`https://nemo.chotdiy.store/app/db001-beta/`):**
   - Mã `worker.js` khớp **100% từng byte** với bản production `v73` (`668,082` B, SHA-256 `7b7162b6…10e62`).
   - Toàn bộ **20/20 bindings & environment vars** khớp `v73` (`binding_diffs = []`).
   - Chỉ upload **14 file tĩnh mới** dưới `/app/db001-beta/`; **`/app/` production giữ nguyên `944ae1b3…`**.
   - Đã diễn tập **rollback trực tiếp `v74 → v73 → v74` thành công** (`v73` trả beta về `8c8f9e2a…` trong 1.50s, khôi phục `v74` trả beta về `e7d7659f…` trong 1.25s; `/app/` không đổi ở cả 3 mốc).
3. **Kiểm thử Chrome thực tế đã đăng nhập trên `https://nemo.chotdiy.store/app/db001-beta/` (READ-ONLY):**
   - **50/50 request HTTP `200`/`204`, 0 lỗi console, 0 icon ô vuông, 0 tràn ngang** (`1161×800` & `390×844`).
   - **Overview:** ảnh `night.webp`, `Trực tuyến`, `Nguồn USB`, Quick Start `4/5`, 3 thẻ render CAD tải `200`.
   - **Tùy chỉnh / Voice Studio:** đủ 3 lựa chọn **`Nemo Thân Thiện` (`Đang dùng`), `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`**; không có nút OTA người dùng.
   - **Lịch trình:** hẹn giờ `25p`, nút **`Bắt đầu`** 1 dòng, **`Lịch đã đặt (20)`**, nút **`+ Thêm lịch`** inline, không có FAB (không sửa lịch thật).
   - **Hội thoại:** `Đang đồng bộ trực tiếp`, lịch sử 60 tin nhắn, chip **`Gọi 'Nemo' để đánh thức`**.
4. **Build Mobile & Các cổng `NOT_RUN`:** Artifact unsigned Android/iOS từ `e1de0b1` vẫn sẵn sàng để QA vật lý. **Chưa có build ký (signed)** vì GitHub không có signing secrets (`gh secret list` trống). Giữ **HOLD production `/app/`** cho tới khi owner xác nhận GO.

## 1. Icon Font Investigation & Proof

- **`pubspec.yaml`:** `uses-material-design: true` + `cupertino_icons: ^1.0.8`.
- **`build/web/assets/FontManifest.json`:** Registers `MaterialIcons` (`fonts/MaterialIcons-Regular.otf`), `Inter` (4 weights: 400/500/600/700), and `packages/cupertino_icons/CupertinoIcons` (`packages/cupertino_icons/assets/CupertinoIcons.ttf`).
- **Clean fixture captures (with both icon fonts loaded):**
  - [`screenshots/p5_1/overview_360_light.png`](screenshots/p5_1/overview_360_light.png)
  - [`screenshots/p5_1/overview_360_dark.png`](screenshots/p5_1/overview_360_dark.png)
  - [`screenshots/p5_1/overview_1280_light.png`](screenshots/p5_1/overview_1280_light.png)
- **Live authenticated DB-001 Beta capture (`390×844` Dark, zero PII):**
  - [`screenshots/p5_1/live_db001_beta_customize_390_dark.png`](screenshots/p5_1/live_db001_beta_customize_390_dark.png)
- **Result:** **Zero production defect found; zero code edits applied.**

## 2. Isolated DB-001 Beta Preview Deployment & Parity Proof

| Check | Expected / `v73` Baseline | Actual / `v74` Deployed | Result |
| --- | --- | --- | --- |
| Worker Version ID | `9e0b4a5d-9d7f-4862-aa08-91ccdde4165a` (`v73`) | `7a2b41af-63c5-4992-ac17-d49784d6d230` (`v74`) | **ACTIVE** |
| Bundled `worker.js` | `668,082` B · `7b7162b62e5ec6ce1f65f5f1dc3de8302e9fa232653841805da05f8103910e62` | `668,082` B · `7b7162b62e5ec6ce1f65f5f1dc3de8302e9fa232653841805da05f8103910e62` | **EXACT BYTE MATCH** |
| Cloudflare `script.etag` | `827ff3ea…9517398` (included `worker.js.map`) | `6c7fc6b7…840af` (omitted `worker.js.map`) | Source-map only diff |
| Bindings & Env Vars | `20` bindings (`QUICK_START_BETA_ENABLE=true`, allowlist `…:deskbot-01:1`, `GRAPHICS_V2_ENABLED=false`) | `20` bindings (`binding_diffs = []`) | **20/20 EXACT MATCH** |
| Uploaded Assets | `160` unchanged | `14` new/changed files under `/app/db001-beta/` only | **ISOLATED** |
| Live Prod `/app/main.dart.js` | `944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa` | `944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa` | **UNCHANGED** |
| Live Beta `/app/db001-beta/main.dart.js` | Prior beta `8c8f9e2a…` | `e7d7659f18f1fbf55eb94c1d176ab870389acd441704e2ff064dedda31ae89fd` (`3,682,616` B) | **VERIFIED (`e1de0b1`)** |
| `flutter_bootstrap.js` (beta) | — | `54b669c8654703dfba8b79c128dd3592cdc89c9f7f55f62d560c911e83974fe6` (`14,125` B) | **VERIFIED** |
| `index.html` (beta) | — | `522011361f9d3aef6d8e5f93738d88c36bfcda122e49fa473e43b6f6efe2f3db` (`2,465` B) | **VERIFIED** |
| `flutter_service_worker.js` | Legacy SW unregister stub | Self-unregistering stub (`self.registration.unregister()` + `client.navigate()`) | **VERIFIED** |
| `Cache-Control` headers | `/app/db001-beta/`: `no-cache` | `/app/db001-beta/`: `no-cache`; `main.dart.js` & SW stub: `public, max-age=0, must-revalidate` | **VERIFIED** |
| 6 Hero & 3D CAD WebPs | Exact `P4_Asset_Manifest.md` SHA-256s | 6/6 HTTP `200`, exact SHA-256 match | **VERIFIED** |
| Rollback Drill `v74 → v73 → v74` | `v73` restores `8c8f9e2a…`; `/app/` stays `944ae1b3…` | `v73` (1.50s) → `8c8f9e2a…` / `944ae1b3…`; restored `v74` (1.25s) → `e7d7659f…` / `944ae1b3…` | **PASS** |

*(Note: Zero D1 migrations, zero R2 mutations, zero Gateway/firmware/OTA/quota/customer-device changes were performed.)*

## 3. Feature & Compatibility Validation Matrix

| Area | Scope | Status | Evidence |
| --- | --- | --- | --- |
| Quick Start | Live DB-001 `4/5`, authentic hero (`night.webp`), 3D CAD cards | **PASS (live Chrome RO)** | Live beta `50/50` HTTP `200`/`204`, 0 console errors |
| Voice Choices (XiaoZhi / Nemo) | `Nemo Thân Thiện (Đang dùng)`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`, no consumer OTA buttons | **PASS (live Chrome RO)** | [`live_db001_beta_customize_390_dark.png`](screenshots/p5_1/live_db001_beta_customize_390_dark.png) |
| Schedule UI & Sync Safety | Inline `+ Thêm lịch`, no FAB, single-line `Bắt đầu`, 32-item preflight & 3-field ACK | **PASS (live RO + 8/8 fixture)** | Live `Lịch đã đặt (20)` untouched + `p2_calendar_sync_test.dart` |
| Chat Streaming / Reconnect | Live 60-msg history, wake pill, smart scroll; VSync grapheme typing & reconnect | **PASS (live RO + 11/11 fixture)** | Live `Đang đồng bộ trực tiếp` + `p3_voice_chat_polish_test.dart` |
| Vietnamese & Icons | Crisp Inter + MaterialIcons + CupertinoIcons, zero squares, 0 overflow (`1161×800`, `390×844`) | **PASS (live Chrome)** | 50/50 requests `200`/`204` |
| Color Emoji Rendering | No Unicode emoji present in current live 60-msg history; grapheme cluster handling verified by fixture | **PASS (fixture) / N/A (live text)** | `p3_voice_chat_polish_test.dart` |
| Legacy Firmware `.17/.18/.30` | `set_sound_pack` unsupported handling, `VoiceStudioPanel` HTTP 404 `_legacy`, `VoiceAssistantCard` `_legacyVoices`, `calendar_sync` older-FW & 3-field ACK | **PASS (code audit + 114/114 tests)** | Unchanged since `e1de0b1` |

## 4. Native Android & iOS CI Artifacts (Exact SHA `e1de0b1`)

| Platform | Run | Artifact | Size / ID | Signing State |
| --- | --- | --- | --- | --- |
| Android APK & AAB | [`52556820653`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653) | [`NemoApp-Android-unsigned`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653/artifacts/18159522788) | `103,341,636` B · ID `18159522788` | **UNSIGNED** (compile gate; retention 30d) |
| iOS IPA | [`52556820673`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673) | [`NemoApp-iOS-unsigned-ipa`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673/artifacts/18159574034) | `17,057,272` B · ID `18159574034` | **UNSIGNED** (`--no-codesign`; retention 30d) |
| Signed Android / iOS | — | — | — | **`NOT_RUN / HOLD`** (`gh secret list` empty; no `release-android` or `release-ios` secrets configured) |

## 5. Remaining `NOT_RUN` Gates & Owner Next Steps

- [ ] **Safari 26.2 manual pass on `https://nemo.chotdiy.store/app/db001-beta/`** (`AllowRemoteAutomation` is `unset`).
- [ ] **Physical iOS / Android phone QA** (no physical device attached to this machine; verify calendar permissions, touch targets, and color emoji live).
- [ ] **Interactive DB-001 mutations (owner-driven):** live voice switch + ACK, live chat send/streaming/reconnect with emoji, and synthetic calendar test without altering real user schedules.
- [ ] **Signed mobile QA builds:** configure `release-android` / `release-ios` GitHub Environment secrets before triggering `workflow_dispatch` with `signed_release: true`.
- [ ] **Production `/app/` promotion (`HOLD`):** only execute after explicit owner **GO** (publish `/app/*` from frozen `e1de0b1`, preserving `worker.js` `7b7162b6…` and 20/20 bindings). Instant rollback remains pinned at `v73` (`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`).
