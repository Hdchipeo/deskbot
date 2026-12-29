# P0 Baseline — Nemo UI/UX Polish v1.1

**Date:** 2026-12-29
**Branch:** `feat/nemo-ui-ux-polish-v1-1`
**Base ref:** `origin/fix/nemo-ui-release-readiness` (`6a8d47c`)
**Canonical standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (`v1.1`)
**Archived v1.0 provenance:** [`docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md`](../design/history/NEMO_UI_UX_STANDARD_v1.0.md) (`94a75e6` / `6a8d47c`)

## 1. Lineage Verification

The initial worktree `HEAD` (`nemo_ui_ux_polish`) pointed to `8d169d7` (`origin/feat/nemo-voice-gateway`), which is **not** the approved Wave 1 Web/App UI baseline and predates `docs/design/NEMO_UI_UX_STANDARD.md`.

Verified approved Wave 1 UI release lineage:
- `4329c3a` (`origin/release/nemo-unified-rc3-db001`): RC3 pilot base
- `94a75e6`: `docs(design): install Nemo UI/UX Standard v1.0 and agent governance`
- `c0d1e45`: `feat(ui,voice): rebuild Nemo Home Overview, Inter fonts, dark mode & XiaoZhi`
- `1d5accc` (`origin/nemo_ui_ux_standards`, PR #9): UI v1.0 baseline & DB-001 beta docs
- `e1e1d9e` / `3d817d7`: Wave 1 Overview, Voice Studio & eye label polish
- `6a8d47c` (`origin/fix/nemo-ui-release-readiness`, PR #10): **selected base for `feat/nemo-ui-ux-polish-v1-1`**

No changes were made to `nemo_ui_ux_polish`, `main`, Action Engine, or Graphics V2 branches.

## 2. Production & Deployment Guardrails

- **Offline development only for P0–P1:** zero firmware flash, OTA, SD, serial, voice routing, quota, live Worker/D1/R2, or customer robot mutations.
- **Admin/backend services preserved:** `app/nemo_app/lib/core/services/audio_ota_sync.dart` and `app/nemo_app/test/audio_ota_sync_test.dart` remain untouched.
- **Production Web/PWA note:** Do not assume staged `/app/` (`944ae1b3…`) has been promoted over older live `/app/` (`f8e762b6…`). Live promotion belongs to the separate Wave 1 rollout with exact shared Worker cutover verification.
- **Rollback:** Revert or re-pin branch back to `6a8d47c` (no schema, API, Worker, or firmware migrations involved).

## 3. Baseline Test Results (at `6a8d47c`)

Toolchain: `Flutter 3.50.1 (stable)` · `Dart` (bundled) · macOS host

| Check | Command | Result |
| --- | --- | --- |
| Pub get | `(cd app/nemo_app && flutter pub get)` | PASS (`Got dependencies!`) |
| Static analysis | `(cd app/nemo_app && flutter analyze --no-fatal-infos)` | PASS — 0 errors, 0 warnings, 100 infos (Flutter 3.50 `material.dart` deprecation / `prefer_const_constructors` baseline infos) |
| Unit & widget tests | `(cd app/nemo_app && flutter test)` | PASS — **72/72** passed (~10s) |

## 4. Issue Matrix (P1–P5)

| ID | Phase | Surface | Observed issue | Planned fix | Status |
| --- | --- | --- | --- | --- | --- |
| P1-A1 | P1 | Customize → "Âm thanh & Chuyển động" | Consumer button `"Đồng bộ gói SFX Tương lai (OTA)"` confuses end users | Remove OTA sync trigger/progress UI from `CustomizeScreen`; preserve `AudioOtaSyncService` | Ready |
| P1-A2 | P1 | Customize → "Âm thanh & Chuyển động" | Preset `"Nemo Tương lai (Sci-Fi / Minion)"` wraps/overflows inside dropdown | Use concise label `"Nemo Tương Lai"` (preserving key `nemo_cyber_future`), add `selectedItemBuilder` with ellipsis, handle missing/unconfirmed pack truthfully | Ready |
| P1-A3 | P1 | Customize → "Âm thanh & Chuyển động" | Controls/sliders alignment and offline disabled states | Align percentage labels (`minWidth: 44`), disable dependent controls when `!wsConnected`, add `selectedItemBuilder` on dance dropdown | Ready |
| P1-B1 | P1 | Schedule → "Nhạc chuông & Âm lượng" | Consumer button `"Đồng bộ nhạc chuông mới (OTA)"` clutters UI | Remove OTA sync trigger/progress UI from `ScheduleScreen`; preserve `AudioOtaSyncService` | Ready |
| P1-B2 | P1 | Schedule → "Nhạc chuông & Âm lượng" | `"Chuông báo thức"` floating label clipped inside `ExpansionTile` | Increase top `childrenPadding` (`12px`), clear inner tile borders, add `selectedItemBuilder`, 48×48 Play button, `minWidth: 44` `%` label, semantic dark-mode tokens | Ready |
| P1-B3 | P1 | Schedule → Root layout | `"Thêm lịch"` FAB obscures ringtone/filter/list controls; nested scroll trap | Single `RefreshIndicator` + `CustomScrollView` with trailing spacer `96 + bottomSafeArea` | Ready |
| P2-1 | P2 | Schedule → Calendar dialog | Manual per-item checkbox only; 20-item cap | `"Đồng bộ tất cả (N)"` primary action, bounded batching/capacity honesty, idempotent dedupe | Deferred |
| P3-1 | P3 | Voice Chat | Abrupt message arrival, repeated header, orphaned timestamps, English wake bubble | Smooth streaming/typewriter, smart scroll anchor, interruption preservation, Vietnamese system status | Deferred |
| P4-1 | P4 | Overview → Hero / "Khám phá Nemo" | 2D placeholders vs real product imagery | Authentic Nemo hero photo + CAD-accurate 3D renders from approved project sources | Deferred |
| P5-1 | P5 | Cross-platform QA & release | Responsive matrix, native builds, Worker/asset hash verification | Full P5 gate across Web/iOS/Android + rollback checklist | Deferred |

## 5. Baseline BEFORE Screenshot Inventory (Synthetic Fixtures)

Captured via Flutter widget renderer with bundled `Inter` (400/500/600/700), `MaterialIcons`, and `CupertinoIcons` (and `Inter-Medium` mapped to `monospace` for numeric legibility in test environment). Zero personal data.

| File | Viewport | Theme | Confirmed baseline defects |
| --- | --- | --- | --- |
| [`screenshots/p1/before/customize_360_light.png`](screenshots/p1/before/customize_360_light.png) | `360×800` | Light | `"Nemo Tương lai (Sci-Fi / Minion)"` wraps across 2 lines; `"Đồng bộ gói SFX Tương lai (OTA)"` button visible |
| [`screenshots/p1/before/customize_360_dark.png`](screenshots/p1/before/customize_360_dark.png) | `360×800` | Dark | Same defects in Dark theme |
| [`screenshots/p1/before/schedule_360_light.png`](screenshots/p1/before/schedule_360_light.png) | `360×800` | Light | `"Chuông báo thức"` floating label sliced in half; `"Đồng bộ nhạc chuông mới (OTA)"` visible; `"Thêm lịch"` FAB overlaps filter pills and top item |
| [`screenshots/p1/before/schedule_360_dark.png`](screenshots/p1/before/schedule_360_dark.png) | `360×800` | Dark | Same defects plus hardcoded light filter strip (`NemoTheme.surfaceSoft`) and dark item title (`NemoTheme.ink`) on dark cards |

Note: Screenshot generation runs in Flutter's widget test environment (`flutter test`, `pixelRatio: 2.0`), not on a physical device or live Chrome session.
