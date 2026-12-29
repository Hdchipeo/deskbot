# Nemo UI/UX Polish v1.1 — HANDOFF

**Branch:** `feat/nemo-ui-ux-polish-v1-1`
**Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
**Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (**v1.1**)
**Archived v1.0:** [`docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md`](../design/history/NEMO_UI_UX_STANDARD_v1.0.md)

## Milestone Status

| Phase | Scope | Status | Commit | Report |
| --- | --- | --- | --- | --- |
| P0 | UI/UX Standard v1.1, v1.0 provenance, baseline audit & BEFORE screenshots | **DONE** | `13f8b39` | [`Nemo_UI_UX_Polish_P0_Report.md`](Nemo_UI_UX_Polish_P0_Report.md) |
| P1 | Remove consumer OTA buttons, fix dropdown clipping/overflow & inline Add Schedule | **DONE** | `e7ddd9e`, `d5806e3` | [`Nemo_UI_UX_Polish_P1_Report.md`](Nemo_UI_UX_Polish_P1_Report.md) |
| P2 | Calendar one-tap "Đồng bộ tất cả", preflight 32-item preservation & ACK verification | **DONE** | `f0b2b06`, `6ea3d60` | [`Nemo_UI_UX_Polish_P2_Report.md`](Nemo_UI_UX_Polish_P2_Report.md) |
| P3 | Conversation smooth typing, smart scroll & truthful state | **DONE** | `7d299c2` | [`Nemo_UI_UX_Polish_P3_Report.md`](Nemo_UI_UX_Polish_P3_Report.md) |
| P4 | Authentic `chotdiy_web@134221e` hero photo & Blender 3D CAD pilot cards | **DONE** | `208864a` | [`Nemo_UI_UX_Polish_P4_Report.md`](Nemo_UI_UX_Polish_P4_Report.md) |
| P5 | Web release build, CI audit, QA matrix & rollback runbook (live/device QA pending) | **PARTIAL / READY** | (this commit) | [`Nemo_UI_UX_Polish_P5_Report.md`](Nemo_UI_UX_Polish_P5_Report.md) |

## Hard Boundaries

- Offline development only — no firmware flash, OTA, SD, serial, voice routing, quota, live Worker/D1/R2, or customer robot changes.
- `AudioOtaSyncService` (`app/nemo_app/lib/core/services/audio_ota_sync.dart`) and its tests stay intact for admin/provisioning surfaces.
- Synthetic fixtures only in tests and screenshots.
- Do not push or deploy without explicit review and approval.
