# Nemo UI/UX Polish — P5 QA Matrix, Release Candidate & Rollback Runbook

- **Date:** 2026-12-29
- **Branch:** `feat/nemo-ui-ux-polish-v1-1`
- **Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
- **Code candidate SHA:** `208864a` (`feat(app): bundle authentic Nemo hero photos and Blender 3D CAD pilot cards`)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**
- **Release state:** **HOLD — READY FOR OWNER REVIEW** (no push, no production deploy, no firmware/Worker/D1/OTA changes)

## Executive Summary (VI)

Đã hoàn tất khâu chuẩn bị **P5** (build Web/PWA release, kiểm toán workflow CI native, ma trận nghiệm thu, xác minh không tác động backend và kịch bản quay lui):
- **Build Web/PWA release PASS:** `flutter build web --release --base-href /app/` hoàn tất trong **16.2s**; `main.dart.js` SHA-256 `29a39d030060342c98a1da4982fb6cdf727f0fa6ca3bbfcf4e49009b8c1250d9` (`3,682,329` bytes); đủ 5 ảnh `chotdiy_web@134221e` và 3 thẻ render CAD trong `build/web/assets/assets/images/nemo/`.
- **Automated suite PASS:** `flutter analyze --no-fatal-infos` (0 error, 0 warning, 99 infos baseline/Flutter 3.50) và `flutter test` (**114/114 PASS**).
- **Zero backend/firmware impact:** Xác minh qua `git diff --name-only 6a8d47c..208864a` — không chạm `cloud/`, `firmware/`, hay `services/`.
- **Trung thực về các hạng mục chưa chạy:** Kiểm thử streaming chat/reconnect/emoji trên trình duyệt thật (Chrome/Safari có auth), quyền lịch trên iPhone/Android thật, build CI signed APK/AAB/IPA và kiểm thử trên robot DB-001 được ghi rõ **`NOT_RUN`** chờ cửa sổ kiểm thử & duyệt phát hành của owner.

## 1. Commit Lineage (`6a8d47c..HEAD`)

| Commit | Phase | Summary |
| --- | --- | --- |
| `13f8b39` | P0 | UI/UX Standard v1.1, archived v1.0 snapshot & P0 baseline audit |
| `e7ddd9e` | P1 | Remove consumer SFX/ringtone OTA buttons, fix dropdown clipping & dark mode |
| `d5806e3` | P1 follow-up | Move `"Thêm lịch"` inline into schedule header, remove FAB, shorten CTA to `"Bắt đầu"` |
| `f0b2b06` | P2 | One-tap `"Đồng bộ tất cả (N)"`, bounded Cloud batching & idempotency |
| `6ea3d60` | P2 hardening | Preflight existing enabled + incoming set, 32-item fail-closed guard, older FW & 3-field ACK check |
| `7d299c2` | P3 | VSync grapheme-safe streaming, smart scroll + `"Tin nhắn mới"` pill, Vietnamese wake pill & overflow clear |
| `208864a` | P4 | Local `chotdiy_web@134221e` hero assets, Blender 5.3.1 3D CAD pilot cards, responsive card heights |
| (this commit) | P5 | QA matrix, Web release build verification & rollback runbook |

## 2. Artifact Checksums (Local Build from `208864a`)

| Artifact | Bytes | SHA-256 | Notes |
| --- | ---: | --- | --- |
| `app/nemo_app/build/web/main.dart.js` | `3,682,329` | `29a39d030060342c98a1da4982fb6cdf727f0fa6ca3bbfcf4e49009b8c1250d9` | JS release build (`--base-href /app/`); not committed |
| `assets/images/nemo/hero-small.webp` | `13,540` | `071a8ec57e1d328bc4ebdb3901412d86a10fd6240cd876b31a4aa77d78564664` | Present in `build/web/assets/` |
| `assets/images/nemo/hero.webp` | `38,092` | `b55dc4f4261f3b2618b3cb930d72198c77dd1c21450e3d1231786bf395cf67a0` | Present in `build/web/assets/` |
| `assets/images/nemo/night.webp` | `27,918` | `c2a25fe169f3aad63f553ecb198570a0b8e5e17294c333e6d5b039931f74d505` | Present in `build/web/assets/` |
| `assets/images/nemo/front.webp` | `29,190` | `035d4614c1e9387abf025b1b3a0dc02f5aeceb06eaa41f782307757eb820ee03` | Present in `build/web/assets/` |
| `assets/images/nemo/profile.webp` | `26,704` | `6a535773140e214c10c26aac91e8bfdf0bc4e1168aca06705e9eccc3eebfa944` | Present in `build/web/assets/` |
| `assets/images/nemo/renders/card_touch.webp` | `10,512` | `6c9a1ca665d8d457963b3a054df8d1d597cf0fc93e1bd9bd0a39d19cc85403a9` | Present in `build/web/assets/` |
| `assets/images/nemo/renders/card_wake_conversation.webp` | `9,750` | `755aec1928e724dca049819e1d34f77c7fc3a3a7a245351ede8ca6081b008d76` | Present in `build/web/assets/` |
| `assets/images/nemo/renders/card_rest.webp` | `8,738` | `5dc2ab9cf776963be9c7f5eb3c61573365f0ea435c0835993f308183e2abea62` | Present in `build/web/assets/` |

*(Wasm dry-run note: `flutter_secure_storage_web` v9.2.4 uses legacy `dart:html`/`dart:js_util`, so Wasm compilation is skipped while standard JS release builds cleanly.)*

## 3. QA Verification Matrix

| Area | Verification Scope | Status | Evidence |
| --- | --- | --- | --- |
| Design v1.1 | Standard v1.1 + v1.0 snapshot + `Agent.md` / `AGENTS.md` | **PASS (local)** | `13f8b39` |
| P1 Controls | No consumer OTA buttons, concise `"Nemo Tương Lai"`, unclipped `"Chuông báo thức"`, inline `"Thêm lịch"` (no FAB), single-line `"Bắt đầu"` | **PASS (fixture)** | `p1_ui_polish_test.dart`, `p1/after/*.png` |
| P2 Calendar | Preflight merged existing+incoming, `19→21→32→33`, 5+30 single RPC, moved/cancelled recurring, partial failure, older FW, ACK mismatch, >32 fail-closed, CTA `32/35` | **PASS (fixture)** | `p2_calendar_sync_test.dart` (8/8), `p2/after/*.png` |
| P3 Chat | Instant history, VSync grapheme reveal, interruption, reduced motion, smart scroll + `"Tin nhắn mới"` pill, Vietnamese wake pill, overflow clear, Dark Mode | **PASS (fixture)** | `p3_voice_chat_polish_test.dart` (11/11), `voice_chat_screen_test.dart`, `p3/after/*.png` |
| P4 Visuals | Local `chotdiy_web@134221e` hero + Blender 5.3.1 3D CAD pilot cards, contact sheet, zero imaginary buttons, fallback resilience | **PASS (fixture + pilot review)** | `p4_assets_overview_test.dart` (6/6), `P4_Asset_Manifest.md`, `nemo_p4_pilot_contact_sheet.png` |
| Automated | `flutter analyze --no-fatal-infos && flutter test` | **PASS (local)** | 0 errors, 0 warnings, 99 infos; **114/114 tests passed** |
| Web Build | `flutter build web --release --base-href /app/` | **PASS (local)** | `main.dart.js` SHA-256 above |
| Backend Isolation | Zero diffs under `cloud/`, `firmware/`, `services/` | **PASS (git)** | `git diff --name-only 6a8d47c..208864a` |
| Real Web Browser | Live Chrome/Safari chat streaming, reconnect, native color emoji rendering | **NOT_RUN** | Requires authenticated staging/preview host + browser session |
| Native CI & Signing | GitHub Actions Android APK/AAB & iOS IPA | **NOT_RUN** | Triggers on push to `feat/**` (requires owner push approval) |
| Physical Device | iOS/Android calendar permissions, DB-001 exclusive bench check (`.17/.18/.30`) | **NOT_RUN** | Deferred until exclusive window & signed artifacts |
| Production Web | Shared Worker asset-only `/app/` cutover & live hash parity | **NOT_RUN** | Requires owner approval & shared Worker coordination |

## 4. CI Workflow Audit (Read-Only)

- **`.github/workflows/build-nemo-android.yml`:** Triggers on push to `main`, `feat/**`, `integration/**`, `release/**` (`paths: app/nemo_app/**`) or `workflow_dispatch` (`signed_release: bool`). Default builds **unsigned** `NemoApp-unsigned.apk` and `NemoApp-unsigned.aab` + `flutter analyze` + `flutter test`.
- **`.github/workflows/build-nemo-ios.yml`:** Triggers on same push branches or `workflow_dispatch` (`signed_release: bool`). Default builds **unsigned** `NemoApp-unsigned.ipa` (`--no-codesign`) — **NOT** an App Store release artifact. Signed IPA requires Apple signing secrets and `signed_release: true`.
- **`.github/workflows/ci-unified-gates.yml`:** Triggers on PR/push to `main`, `integration/**`, `release/**` (Cloud build/drift/tests, Voice Gateway native DSP, native graphics host).

## 5. Production Cutover Rules & Rollback Runbook

### Asset-Only Web/PWA Cutover Guardrails
1. **Before any promotion:** Pin and back up the exact live Worker version ID and live `/app/main.dart.js` SHA-256 (historical baseline noted in master plan: old live `f8e762b6…`, staged Wave 1 `944ae1b3…`, DB-001 beta `8c8f9e2a…`). Confirm **actual** live hashes before cutover.
2. **Backend byte-for-byte parity:** This v1.1 branch has **zero** Worker/D1/R2/OTA/firmware edits. Deploy **assets only** with exact live Worker code preserved.
3. **Post-cutover verification:** Verify live `/app/main.dart.js` matches `29a39d03…` (or exact rebuilt candidate SHA), root redirect intact, PWA cache upgrade on returning tab, authentic hero & 3D CAD assets load with HTTP 200 and zero console errors, and legacy voice/Quick Start/ownership gates still pass.

### Independent Rollback Steps
- **Git / Source rollback:**
  - Roll back P4 only: `git revert 208864a`
  - Roll back P3 only: `git revert 7d299c2`
  - Roll back P2 hardening: `git revert 6ea3d60`
  - Full rollback to approved Wave 1 UI baseline: reset/pin branch to `6a8d47c`.
- **Web/PWA live rollback:** Restore the backed-up previous `/app/` asset bundle (keeping Worker code untouched) and verify previous `main.dart.js` SHA-256 and returning-session reload.
- **Native app rollback:** Retain previous signed Play Store / TestFlight / App Store release; unsigned CI artifacts are never promoted to production.
- **D1 / Firmware / OTA:** **No rollback required** — zero migrations, zero firmware changes, zero OTA mutations were executed.
