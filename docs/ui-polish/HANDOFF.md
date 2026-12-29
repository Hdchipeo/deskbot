# Nemo UI/UX Polish — HANDOFF

**Active Beta Branch:** `feat/nemo-ui-ux-polish-v1-1-1` (branched from `e1de0b1`)
**Canonical Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (**v1.1.1**)
**Previous Standards:** [`v1.1`](../design/history/NEMO_UI_UX_STANDARD_v1.1.md) (`e1de0b1`) · [`v1.0`](../design/history/NEMO_UI_UX_STANDARD_v1.0.md) (`94a75e6` / `6a8d47c`)
**Isolated DB-001 Beta Preview (LIVE):** **`https://nemo.chotdiy.store/app/db001-beta/`**
**Active Worker Version:** **`v76` (`65dd0260-ecbf-49f9-8890-aa58efaf32d0`)** · **Rollback Pin (`v73`):** **`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`**

## Milestone Status

| Phase | Scope | Status | Commit | Report |
| --- | --- | --- | --- | --- |
| P0–P4 | Standard v1.1, OTA cleanup, calendar sync hardening, chat polish, authentic hero & Blender CAD pilot cards | **DONE (FROZEN)** | `13f8b39`..`e1de0b1` | [`P4`](Nemo_UI_UX_Polish_P4_Report.md) |
| P5 / P5.1 | Icon-font proof, unsigned Android/iOS CI on `e1de0b1`, live DB-001 beta `v74` & rollback drill | **DONE** | `94b3b0c`, `eca9a72`, `367bac5` | [`P5.1`](Nemo_UI_UX_Polish_P5_1_Release_Closure_Report.md) |
| **v1.1.1** | CAD 3D Quick Start/detail visuals, genuine 8s muted `hero-loop.webp`, hide unreleased Graphics V2, truthful chat status & simplified composer | **FROZEN · LIVE ON BETA (`v76`)** | `e29081a` | [`v1.1.1 + v1.2 Report`](Nemo_UI_UX_Polish_v1_1_1_and_v1_2_Report.md) |
| **v1.2** | Feature-flagged English Reply Suggestions (prod default **OFF**, beta **ON**, A-or-B direct choices, no generic yes/no, offline/stale gated) | **LIVE ON DB-001 BETA (`v76`)** | `38a7089` | [`v1.1.1 + v1.2 Report`](Nemo_UI_UX_Polish_v1_1_1_and_v1_2_Report.md) |

## Verification Snapshot (`38a7089`)

- `flutter analyze --no-fatal-infos`: **0 errors, 0 warnings** · `v1_2_english_reply_suggestions_test.dart`: **5/5 PASS** · full suite: **121/121 PASS**
- Worker `v76` (`65dd0260-ecbf-49f9-8890-aa58efaf32d0`): `worker.js` byte-for-byte match to `v73` (`7b7162b6…10e62`), **20/20 bindings identical**, only 3 files uploaded under `/app/db001-beta/` (`175 already uploaded`).
- Production `/app/main.dart.js`: **UNCHANGED** (`944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa`)
- Beta `/app/db001-beta/main.dart.js`: `a83d554c027c76dc3d4f8603f65816062c46bc6afe61351d9fd33a5fad3922bb` (built with `--dart-define=NEMO_ENGLISH_REPLY_SUGGESTIONS=true`; production default is `false`)
- v1.1.1 assets frozen: `git diff e29081a..HEAD -- app/nemo_app/assets/` is empty.
- Live Chrome RO QA (`v75`): **36/36 HTTP `200`, 0 console errors, 0 overflow (`1280×800`, `390×844`)**, `hero-loop.webp` animating, Quick Start 3D CAD renders active, Graphics V2 completely hidden, truthful `Trực tuyến`, no desktop/TV icon in composer, zero English chips in Vietnamese conversation.
- **Pending Owner Action:** Brief real review on `https://nemo.chotdiy.store/app/db001-beta/` (plus Safari 26.2 manual check & English conversation test for v1.2 chips). **No production `/app/` promotion, firmware, or fleet OTA without explicit owner GO.**
