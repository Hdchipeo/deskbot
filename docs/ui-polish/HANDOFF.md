# Nemo UI/UX Polish v1.1 — HANDOFF

**Branch:** `feat/nemo-ui-ux-polish-v1-1` (pushed to `origin`)
**Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
**Exact final code SHA:** `e1de0b1cb71ef8716bba085601bbb37fa1e2124e`
**Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (**v1.1**)
**Archived v1.0:** [`docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md`](../design/history/NEMO_UI_UX_STANDARD_v1.0.md)

## Milestone Status

| Phase | Scope | Status | Commit | Report |
| --- | --- | --- | --- | --- |
| P0 | UI/UX Standard v1.1, v1.0 provenance, baseline audit & BEFORE screenshots | **DONE** | `13f8b39` | [`Nemo_UI_UX_Polish_P0_Report.md`](Nemo_UI_UX_Polish_P0_Report.md) |
| P1 | Remove consumer OTA buttons, fix dropdown clipping/overflow & inline Add Schedule | **DONE** | `e7ddd9e`, `d5806e3` | [`Nemo_UI_UX_Polish_P1_Report.md`](Nemo_UI_UX_Polish_P1_Report.md) |
| P2 | Calendar one-tap "Đồng bộ tất cả", preflight 32-item preservation & ACK verification | **DONE** | `f0b2b06`, `6ea3d60` | [`Nemo_UI_UX_Polish_P2_Report.md`](Nemo_UI_UX_Polish_P2_Report.md) |
| P3 | Conversation smooth typing, smart scroll & truthful state | **DONE** | `7d299c2` | [`Nemo_UI_UX_Polish_P3_Report.md`](Nemo_UI_UX_Polish_P3_Report.md) |
| P4 | Authentic `chotdiy_web@134221e` hero photo, polished Blender 3D CAD cards & `BoxFit.contain` desktop fix | **DONE** | `208864a`, `e1de0b1` | [`Nemo_UI_UX_Polish_P4_Report.md`](Nemo_UI_UX_Polish_P4_Report.md) |
| P5 | Web build, Chrome PWA smoke, unsigned Android/iOS CI on `e1de0b1`, compat audit & rollback plan | **READY FOR OWNER APPROVAL** | `94b3b0c`, (this commit) | [`Nemo_UI_UX_Polish_P5_Report.md`](Nemo_UI_UX_Polish_P5_Report.md) |

## Verification Snapshot (`e1de0b1`)

- `flutter analyze --no-fatal-infos`: **0 errors, 0 warnings, 99 infos**
- `flutter test`: **114/114 PASS** (P2 calendar 8/8, P3 chat 11/11, P4 overview 6/6)
- Web release (`--base-href /app/`): `main.dart.js` `3,682,605` B, SHA-256 `e35b4a6db068feda7736a10a760e91062fb3a418a3fbf28ca531e7254efac8d5`
- Chrome PWA local smoke (`http://127.0.0.1:8765/app/`): **PASS (unauthenticated `/login` shell)** — 16/16 HTTP 200, 0 console errors, 0 overflow (`1161×800`, `390×844`)
- Native Android CI (unsigned compile gate): Run [`52556820653`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653) **PASS** (`NemoApp-Android-unsigned`, `103,341,636` B, ID `18159522788`)
- Native iOS CI (unsigned compile gate): Run [`52556820673`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673) **PASS** (`NemoApp-iOS-unsigned-ipa`, `17,057,272` B, ID `18159574034`, `--no-codesign`)
- Backend/firmware diff (`6a8d47c..e1de0b1`): **ZERO** changes in `cloud/`, `firmware/`, `services/`
- `NOT_RUN` (honest disclosure): Safari 26.2 automation (`AllowRemoteAutomation` unset), physical iOS/Android phone (none attached), live authenticated chat streaming/reconnect/color emoji, live DB-001 `.17/.18/.30` bench check, signed release builds, and production deploy.

## Hard Boundaries

- **NO production deploy** without explicit owner approval.
- Zero firmware flash, OTA, SD, serial, voice routing, quota, live Worker/D1/R2, or customer robot changes.
- `AudioOtaSyncService` (`app/nemo_app/lib/core/services/audio_ota_sync.dart`) and its tests stay intact for admin/provisioning surfaces.
- Synthetic fixtures only in tests and screenshots.
