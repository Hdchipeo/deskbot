# Nemo UI/UX Polish — P5 QA Matrix, Release Candidate & Rollback Runbook

- **Date:** 2026-12-29
- **Branch:** `feat/nemo-ui-ux-polish-v1-1` (pushed to `origin`)
- **Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
- **Exact final code SHA:** `e1de0b1cb71ef8716bba085601bbb37fa1e2124e` (`style(app): polish P4 Blender CAD renders with red side accents, rounded-rect eyes and seamless studio`)
- **Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) **v1.1**
- **Release state:** **HOLD — READY FOR OWNER APPROVAL** (**NO production deploy**, **NO firmware/Worker/D1/R2/OTA changes**)

## Executive Summary (VI)

Đã hoàn tất toàn bộ **P0–P4** và hoàn thiện **P5** (build Web/PWA release, kiểm thử Chrome local PWA smoke, chạy CI Android/iOS từ chính xác SHA cuối `e1de0b1`, kiểm toán tương thích `.17/.18/.30` và kịch bản cutover/rollback an toàn):
- **Automated suite PASS:** `flutter analyze --no-fatal-infos` (0 error, 0 warning, 99 infos baseline/Flutter 3.50) và `flutter test` (**114/114 PASS**, gồm P2 calendar permission/capacity/ACK **8/8**, P3 chat streaming/reconnect/emoji **11/11**, P4 overview **6/6**).
- **Web/PWA release PASS (local):** `flutter build web --release --base-href /app/` hoàn tất trong **16.5s**; `main.dart.js` SHA-256 `e35b4a6db068feda7736a10a760e91062fb3a418a3fbf28ca531e7254efac8d5` (`3,682,605` B); **12/12 URL tĩnh trả HTTP 200** với MIME/kích thước khớp manifest.
- **Chrome PWA smoke PASS (local unauthenticated):** Chạy thực tế trên `http://127.0.0.1:8765/app/` (Chrome/CanvasKit) — boot sạch, `<base href="/app/">` & `<link rel="manifest" href="manifest.json">` đúng, **16/16 request HTTP 200**, **0 lỗi console**, tiếng Việt sắc nét, không tràn ngang ở `1161×800` và `390×844`.
- **Native CI compile gates PASS trên exact SHA `e1de0b1` (UNSIGNED):**
  - Android run [`52556820653`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653): `success` — artifact `NemoApp-Android-unsigned` (`103,341,636` B, ID `18159522788`).
  - iOS run [`52556820673`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673): `success` — artifact `NemoApp-iOS-unsigned-ipa` (`17,057,272` B, ID `18159574034`, built with `--no-codesign`).
  - **Cảnh báo trung thực:** Cả hai job ký release (`Build Signed ...`) đều `skipped` theo thiết kế CI mặc định. Artifact unsigned **không phải** bản phát hành Play Store / App Store.
- **Zero backend/firmware changes:** `git diff --name-only 6a8d47c..e1de0b1` chỉ chạm `Agent.md`, `app/`, `docs/`, `tools/` — **0 file** dưới `cloud/`, `firmware/`, `services/`.
- **Các hạng mục ghi rõ `NOT_RUN`:**
  - **Safari 26.2 automation:** `AllowRemoteAutomation` chưa bật (`unset`) — không tự sửa cài đặt Safari của máy.
  - **Điện thoại vật lý iOS/Android:** `flutter devices` chỉ thấy `macOS` và `Chrome (159.0.8154.113)` — không có điện thoại gắn máy.
  - **Live authenticated chat streaming/reconnect/emoji & DB-001 (`.17/.18/.30`):** Chờ cửa sổ kiểm thử thật và duyệt của owner.
  - **Production cutover:** Chưa deploy production.

## 1. Commit Lineage (`6a8d47c..e1de0b1`)

| Commit | Phase | Summary |
| --- | --- | --- |
| `13f8b39` | P0 | UI/UX Standard v1.1, archived v1.0 snapshot & P0 baseline audit |
| `e7ddd9e` | P1 | Remove consumer SFX/ringtone OTA buttons, fix dropdown clipping & dark mode |
| `d5806e3` | P1 follow-up | Move `"Thêm lịch"` inline into schedule header, remove FAB, shorten CTA to `"Bắt đầu"` |
| `f0b2b06` | P2 | One-tap `"Đồng bộ tất cả (N)"`, bounded Cloud batching & idempotency |
| `6ea3d60` | P2 hardening | Preflight existing enabled + incoming set, 32-item fail-closed guard, older FW & 3-field ACK check |
| `7d299c2` | P3 | VSync grapheme-safe streaming, smart scroll + `"Tin nhắn mới"` pill, Vietnamese wake pill & overflow clear |
| `208864a` | P4 | Local `chotdiy_web@134221e` hero assets, Blender 5.3.1 3D CAD pilot cards, responsive card heights |
| `94b3b0c` | P5 initial | Initial Web build check, CI workflow audit & rollback documentation |
| `e1de0b1` | P4 polish (final code SHA) | Red side ear accents (`\|x\| > 0.0336`, 832 polys, zero cheek bleed), richer red base, rounded-rect cyan eyes, pill-rounded happy arches, seamless shadow-catcher studio, ~17% larger framing & `BoxFit.contain` desktop fix |

## 2. Final Artifact Checksums (Built from Exact SHA `e1de0b1`)

| Artifact | Bytes | SHA-256 | Notes |
| --- | ---: | --- | --- |
| `app/nemo_app/build/web/main.dart.js` | `3,682,605` | `e35b4a6db068feda7736a10a760e91062fb3a418a3fbf28ca531e7254efac8d5` | JS release build (`--base-href /app/`); gitignored |
| `app/nemo_app/build/web/manifest.json` | `971` | `1dc2a0b12ea057443e52d97931fe66611a2bda250cb829cb7a6b83856af40868` | Verified HTTP 200 |
| `assets/images/nemo/hero-small.webp` | `13,540` | `071a8ec57e1d328bc4ebdb3901412d86a10fd6240cd876b31a4aa77d78564664` | `chotdiy_web@134221e`, HTTP 200 |
| `assets/images/nemo/hero.webp` | `38,092` | `b55dc4f4261f3b2618b3cb930d72198c77dd1c21450e3d1231786bf395cf67a0` | `chotdiy_web@134221e`, HTTP 200 |
| `assets/images/nemo/night.webp` | `27,918` | `c2a25fe169f3aad63f553ecb198570a0b8e5e17294c333e6d5b039931f74d505` | `chotdiy_web@134221e`, HTTP 200 |
| `assets/images/nemo/front.webp` | `29,190` | `035d4614c1e9387abf025b1b3a0dc02f5aeceb06eaa41f782307757eb820ee03` | `chotdiy_web@134221e`, HTTP 200 |
| `assets/images/nemo/profile.webp` | `26,704` | `6a535773140e214c10c26aac91e8bfdf0bc4e1168aca06705e9eccc3eebfa944` | `chotdiy_web@134221e`, HTTP 200 |
| `assets/images/nemo/renders/card_touch.webp` | `11,856` | `65238e6be2eb40fb07c24a5982bdf97dbe7b96d6aab1b01161628bb47cc83cbc` | Polished Blender CAD render, HTTP 200 |
| `assets/images/nemo/renders/card_wake_conversation.webp` | `11,000` | `5b5c38f2f699462610982381152120cb49923a3fde8a0ec65c7768a2523127bd` | Polished Blender CAD render, HTTP 200 |
| `assets/images/nemo/renders/card_rest.webp` | `9,178` | `d2783736fa16909cd9e4493edf3f1b36baef0c7d59f6924f984b70a4972080b5` | Polished Blender CAD render, HTTP 200 |

*(Wasm dry-run note: `flutter_secure_storage_web` uses legacy `dart:html`/`dart:js_util`, so Wasm compilation is skipped while standard JS release builds cleanly.)*

## 3. QA Verification Matrix

| Area | Verification Scope | Status | Evidence |
| --- | --- | --- | --- |
| Design v1.1 | Standard v1.1 + v1.0 snapshot + `Agent.md` / `AGENTS.md` | **PASS (local)** | `13f8b39` |
| P1 Controls | No consumer OTA buttons, concise `"Nemo Tương Lai"`, unclipped `"Chuông báo thức"`, inline `"Thêm lịch"` (no FAB), single-line `"Bắt đầu"` | **PASS (fixture)** | `p1_ui_polish_test.dart`, `p1/after/*.png` |
| P2 Calendar | Permission/preflight existing enabled+incoming, `19→21→32→33`, 5+30 single RPC, moved/cancelled recurring, partial failure, older FW, ACK mismatch, >32 fail-closed, CTA `32/35` | **PASS (fixture)** | `p2_calendar_sync_test.dart` (8/8), `p2/after/*.png` |
| P3 Chat | Instant history, VSync grapheme reveal, interruption, reduced motion, smart scroll + `"Tin nhắn mới"` pill, Vietnamese wake pill, overflow clear, Dark Mode | **PASS (fixture)** | `p3_voice_chat_polish_test.dart` (11/11), `voice_chat_screen_test.dart`, `p3/after/*.png` |
| P4 Visuals | Local `chotdiy_web@134221e` hero + polished Blender 5.3.1 3D CAD cards (red accents, rounded-rect eyes, zero horizon, +17% framing, zero desktop clip via `BoxFit.contain`) | **PASS (fixture + visual)** | `p4_assets_overview_test.dart` (6/6), `P4_Asset_Manifest.md`, `nemo_p4_pilot_contact_sheet.png`, `p4/after/overview_*.png` |
| Automated | `flutter analyze --no-fatal-infos && flutter test` | **PASS (local)** | 0 errors, 0 warnings, 99 infos; **114/114 tests passed** |
| Web Build & HTTP | `flutter build web --release --base-href /app/` + local HTTP check | **PASS (local)** | `main.dart.js` `e35b4a6d…`, 12/12 static URLs HTTP 200 |
| Chrome PWA Smoke | Real browser load of `http://127.0.0.1:8765/app/` (unauthenticated `/login` shell) | **PASS (local unauth)** | CanvasKit boot, `<base href="/app/">` & `<link rel="manifest" href="manifest.json">`, 16/16 HTTP 200, 0 console errors, 0 overflow (`1161×800`, `390×844`), crisp Vietnamese & Inter font |
| Safari 26.2 Smoke | Automated Safari DOM verification | **NOT_RUN** | `AllowRemoteAutomation` is `unset`; manual Safari pass recommended before prod cutover |
| Native Android CI | GitHub Actions `Build Nemo Android APK & AAB` on `e1de0b1` | **PASS (UNSIGNED)** | Run [`52556820653`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653), artifact `NemoApp-Android-unsigned` (`103,341,636` B, ID `18159522788`); signed job skipped |
| Native iOS CI | GitHub Actions `Build Nemo iOS IPA` on `e1de0b1` | **PASS (UNSIGNED)** | Run [`52556820673`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673), artifact `NemoApp-iOS-unsigned-ipa` (`17,057,272` B, ID `18159574034`, `--no-codesign`); signed job skipped |
| Backend Isolation | Zero diffs under `cloud/`, `firmware/`, `services/` | **PASS (git)** | `git diff --name-only 6a8d47c..e1de0b1` → only `Agent.md`, `app`, `docs`, `tools` |
| Compatibility `.17/.18/.30` | Legacy fallback code intact (`set_sound_pack` unsupported handling, `VoiceStudioPanel` `_legacy` HTTP 404, `VoiceAssistantCard` `_legacyVoices`, `calendar_sync` older-FW detection & 3-field ACK) | **PASS (code audit + fixture)** | Static audit + 114/114 tests; live bench DB-001 test remains `NOT_RUN` |
| Physical Phone & Live Chat | Physical iOS/Android calendar permissions, live authenticated streaming/reconnect/color emoji, DB-001 exclusive bench | **NOT_RUN** | `flutter devices` shows only `macOS` and `Chrome 159.0.8154.113` |
| Production Web | Shared Worker asset-only `/app/` cutover & live hash parity | **NOT_RUN** | Held pending explicit owner approval |

## 4. Safe Shared-Worker Asset-Only Cutover Plan (When Approved)

1. **Snapshot current live state first:** Record active Cloudflare Worker version ID, live `/app/main.dart.js` SHA-256, and back up the previous `/app/` asset bundle.
2. **Verify zero Worker code changes:** Confirm deployed Worker script, routes, bindings, D1 migrations, R2 objects, and secrets remain byte-for-byte unchanged (`git diff --name-only 6a8d47c..e1de0b1` contains zero `cloud/`, `firmware/`, `services/` paths).
3. **Upload `/app/*` static assets only:** Publish `app/nemo_app/build/web/` built from exact SHA `e1de0b1` (`main.dart.js` SHA-256 `e35b4a6db068feda7736a10a760e91062fb3a418a3fbf28ca531e7254efac8d5`). Do **not** run D1 migrations, OTA pushes, or firmware flashes.
4. **Post-cutover smoke checklist:**
   - Live `/app/main.dart.js` SHA-256 matches `e35b4a6db068feda7736a10a760e91062fb3a418a3fbf28ca531e7254efac8d5`.
   - Returning browser tab reloads cleanly without stale asset/service-worker errors.
   - All 8 WebP assets under `/app/assets/assets/images/nemo/` return HTTP 200 with zero console errors.
   - Verify authenticated Chrome + Safari 26.2 chat streaming, reconnect, color emoji, and Quick Start/Voice Studio/XiaoZhi flows.

## 5. Independent Rollback Runbook

- **Full UI rollback to approved Wave 1 baseline:** Reset/redeploy `/app/` assets built from `6a8d47c` (or restore the backed-up previous `/app/` static bundle). Zero Worker/D1/firmware changes needed.
- **Selective phase rollback (Git):**
  - P4 polish only: `git revert e1de0b1`
  - P4 initial: `git revert 208864a`
  - P3 chat polish: `git revert 7d299c2`
  - P2 safety hardening: `git revert 6ea3d60`
- **Native apps:** Keep current signed Play Store / TestFlight / App Store binaries. Unsigned CI artifacts (`18159522788`, `18159574034`) are compile-gate verification only and must never be shipped to production users.
- **Firmware / D1 / OTA:** **No rollback required** — zero modifications made.
