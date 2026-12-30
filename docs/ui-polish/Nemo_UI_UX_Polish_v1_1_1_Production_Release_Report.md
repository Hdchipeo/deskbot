# Nemo UI/UX Polish v1.1.1 — Production Web `/app/` Release Report

- **Date:** 2026-12-30
- **Branch:** `feat/nemo-ui-ux-polish-v1-1-1`
- **Source code SHA:** `38a7089670f77ecd904f1507acdeaa3c0745fe38` (`v1.1.1` = `e29081a`, `v1.2` = `38a7089` built with production flag **OFF**)
- **Production Web URL (LIVE):** **`https://nemo.chotdiy.store/app/`**
- **Preserved DB-001 Beta URL (LIVE):** **`https://nemo.chotdiy.store/app/db001-beta/`** (English Reply Suggestions **ON**)
- **Active Worker Version:** **`v77` (`a38123bc-b8ef-4886-8fe0-a91a3232a393`)**
- **Immediate Rollback Pin (`v76`):** **`65dd0260-ecbf-49f9-8890-aa58efaf32d0`**
- **Historical Wave 1 Rollback Pin (`v73`):** **`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`**
- **Local Pre-Promotion Backup:** `~/.nemo_bench_backups/prod_web_v1_1_1_promotion_20261230/`

## Tóm tắt tiếng Việt (VI)

Đã **promote thành công Nemo UI/UX Polish v1.1.1 lên production Web `/app/`** từ commit đã duyệt **`38a7089`**, giữ **English Reply Suggestions** và **Graphics V2** đều **OFF** trên production:
- **Build production `/app/`:** `--dart-define=NEMO_ENGLISH_REPLY_SUGGESTIONS=false --dart-define=NEMO_GRAPHICS_V2_RELEASE=false`; `main.dart.js` SHA-256 `a8bea626…453c486` (`3,658,485` B).
- **Bảo toàn 100% hạ tầng dùng chung:** Chỉ upload **3 file tĩnh mới** dưới `/app/` (`.last_build_id`, `flutter_bootstrap.js`, `main.dart.js`; **187 already uploaded**). Không có deployment song song (`stillOnV76: true`), `worker.js` khớp từng byte (`7b7162b6…10e62`), **20/20 bindings & vars giữ nguyên**, **beta `/app/db001-beta/` giữ nguyên `a83d554c…`**. Không chạm D1, R2, Gateway, firmware, OTA hay signing/deploy mobile.
- **Live smoke production PASS (READ-ONLY):** **50/50 request HTTP `200`, 0 lỗi console, 0 tràn ngang (`1280×800`, `390×844`)**. Hero loop chạy mượt không giật layout, Quick Start 3D CAD tải đủ 4 thẻ, `Kịch bản` chỉ có Library50 (`59` kịch bản, **0 Graphics V2**), `Tùy chỉnh` đủ `Nemo Thân Thiện` / `Nemo Điềm Tĩnh` / `XiaoZhi (DeepSeek)` không nút OTA, `Hội thoại` hiển thị `Trực tuyến`, không icon TV/desktop trên thanh nhập, **0 chip gợi ý tiếng Anh**.
- **Rollback tức thì:** Ghim sẵn tại `v76` (`65dd0260-ecbf-49f9-8890-aa58efaf32d0`) kèm bản sao lưu cục bộ cả `/app/` cũ (`944ae1b3…`) và beta (`a83d554c…`).

## 1. Deployment & Parity Matrix

| Check | Baseline (`v76`) | Deployed (`v77`) | Status |
| --- | --- | --- | --- |
| Worker Version ID | `65dd0260-ecbf-49f9-8890-aa58efaf32d0` | `a38123bc-b8ef-4886-8fe0-a91a3232a393` | **ACTIVE @ 100%** |
| Concurrent Deploy Check | `stillOnV76: true` | Zero concurrent overwrites | **PASS** |
| Bundled `worker.js` | `668,082` B · `7b7162b6…10e62` | `668,082` B · `7b7162b6…10e62` | **EXACT BYTE MATCH** |
| Bindings & Env Vars | `20` bindings | `20` bindings (`binding_diffs = []`) | **20/20 EXACT MATCH** |
| Uploaded Static Assets | `187` unchanged | `3` files under `/app/` only | **ISOLATED** |
| Prod `/app/main.dart.js` | `944ae1b3…` (Wave 1) | `a8bea626773803df1baf58136df80cccbe4796720a9c21a6a49bd533b453c486` (`3,658,485` B) | **VERIFIED** |
| Prod `/app/index.html` | — | `8b4df1898bbefa8d6bb090e40a9fb55e4399f88bb7beed0569de40f12da82502` (`2,454` B) | **VERIFIED** |
| Prod `/app/flutter_bootstrap.js` | — | `0fe2906f9406d244be6e2768216a4c64d7f97557549c5876b4eba432aa1c7bba` (`14,127` B) | **VERIFIED** |
| Prod `/app/flutter_service_worker.js` | — | `a131df5ca46154cc4eb79044f7f5a14029c2f8bfccf8cef34e3ec3b5a9f5a88c` (`784` B, self-unregister stub) | **VERIFIED** |
| Beta `/app/db001-beta/main.dart.js` | `a83d554c…` (`v76`) | `a83d554c027c76dc3d4f8603f65816062c46bc6afe61351d9fd33a5fad3922bb` (`3,663,367` B) | **PRESERVED** |
| Key Nemo WebP Assets (`/app/`) | 10 assets | 10/10 HTTP `200`, exact manifest SHA-256 | **VERIFIED** |
| `Cache-Control` Headers | — | `/app/`: `no-cache`; `main.dart.js` & SW stub: `public, max-age=0, must-revalidate` | **VERIFIED** |

## 2. Targeted Production Smoke Results (`https://nemo.chotdiy.store/app/`, Read-Only)

- **Clean reload & errors:** `0` console errors, `0/50` failed network requests (`main.dart.js` & `hero-loop.webp` HTTP `200`).
- **Overview (`Tổng quan`):** `hero-loop.webp` animated smoothly in fixed container (~800ms frame progression, zero layout shift), crisp Material/Cupertino icons, live robot status (`Trực tuyến`, `Hội thoại đang nghỉ`, `Nguồn USB`) & actions intact.
- **3D Quick Start (`Tương tác`):** `card_touch.webp`, `card_tap.webp`, `card_double_tap.webp`, `card_swipe.webp` all HTTP `200` and rendered cleanly.
- **Scenarios (`Kịch bản`):** Consumer **Library50 only** (`59` scenarios across 8 categories); **Graphics V2** tab, toggle, and `P5-F RC1`/`PSRAM`/`Foley`/`V2: OFF` metadata **completely absent**.
- **Voice Studio (`Tùy chỉnh`):** `Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)` present; zero consumer OTA buttons.
- **Voice Chat (`Hội thoại`):** Truthful **`Trực tuyến`**, simplified composer (no desktop/TV icon), `Hiện trên màn hình Nemo` inside `...` menu, **zero English Reply Suggestion chips**.
- **Responsive layout:** Zero horizontal overflow at `1280×800` and `390×844`.
- **Minor non-blocking observation:** `"Xóa lịch sử thoại"` appeared faint/low-contrast inside the overflow menu when opened — candidate for a minor future contrast tweak.
- **Screenshot:** [`screenshots/prod_v1_1_1/live_prod_overview_1280_light.png`](screenshots/prod_v1_1_1/live_prod_overview_1280_light.png) (zero PII).

## 3. Rollback Plan

- **Instant Worker/asset rollback (restores prev `/app/` `944ae1b3…` & keeps beta `a83d554c…`):**
  `wrangler versions deploy 65dd0260-ecbf-49f9-8890-aa58efaf32d0@100 --yes --env=""`
- **Historical Wave 1 baseline pin:** `v73` (`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`).
- **Scope untouched:** Zero D1/R2, Gateway, firmware, OTA, customer data, or mobile signing/deployment changes.
