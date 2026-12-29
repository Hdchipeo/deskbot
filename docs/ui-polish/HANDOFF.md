# Nemo UI/UX Polish v1.1 — HANDOFF

**Branch:** `feat/nemo-ui-ux-polish-v1-1` (pushed to `origin`)
**Base SHA:** `6a8d47c` (`origin/fix/nemo-ui-release-readiness`)
**Frozen code SHA:** `e1de0b1cb71ef8716bba085601bbb37fa1e2124e`
**Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (**v1.1**)
**Archived v1.0:** [`docs/design/history/NEMO_UI_UX_STANDARD_v1.0.md`](../design/history/NEMO_UI_UX_STANDARD_v1.0.md)
**Isolated DB-001 Beta Preview (LIVE):** **`https://nemo.chotdiy.store/app/db001-beta/`** (Worker `v74`: `7a2b41af-63c5-4992-ac17-d49784d6d230`, rollback `v73`: `9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`)

## Milestone Status

| Phase | Scope | Status | Commit | Report |
| --- | --- | --- | --- | --- |
| P0 | UI/UX Standard v1.1, v1.0 provenance, baseline audit & BEFORE screenshots | **DONE** | `13f8b39` | [`Nemo_UI_UX_Polish_P0_Report.md`](Nemo_UI_UX_Polish_P0_Report.md) |
| P1 | Remove consumer OTA buttons, fix dropdown clipping/overflow & inline Add Schedule | **DONE** | `e7ddd9e`, `d5806e3` | [`Nemo_UI_UX_Polish_P1_Report.md`](Nemo_UI_UX_Polish_P1_Report.md) |
| P2 | Calendar one-tap "Đồng bộ tất cả", preflight 32-item preservation & ACK verification | **DONE** | `f0b2b06`, `6ea3d60` | [`Nemo_UI_UX_Polish_P2_Report.md`](Nemo_UI_UX_Polish_P2_Report.md) |
| P3 | Conversation smooth typing, smart scroll & truthful state | **DONE** | `7d299c2` | [`Nemo_UI_UX_Polish_P3_Report.md`](Nemo_UI_UX_Polish_P3_Report.md) |
| P4 | Authentic `chotdiy_web@134221e` hero photo, polished Blender 3D CAD cards & `BoxFit.contain` desktop fix | **DONE (FROZEN)** | `208864a`, `e1de0b1` | [`Nemo_UI_UX_Polish_P4_Report.md`](Nemo_UI_UX_Polish_P4_Report.md) |
| P5 | Web build, local Chrome smoke, unsigned Android/iOS CI on `e1de0b1`, compat audit | **DONE** | `94b3b0c`, `eca9a72` | [`Nemo_UI_UX_Polish_P5_Report.md`](Nemo_UI_UX_Polish_P5_Report.md) |
| P5.1 | Icon-font proof, isolated DB-001 beta live (`v74`), rollback drill (`v74→v73→v74`), live Chrome RO QA | **READY FOR OWNER GO** | (this commit) | [`Nemo_UI_UX_Polish_P5_1_Release_Closure_Report.md`](Nemo_UI_UX_Polish_P5_1_Release_Closure_Report.md) |

## Live State & Provenance (`e1de0b1`)

- **Worker `v74` (`7a2b41af-63c5-4992-ac17-d49784d6d230`):** `worker.js` byte-for-byte identical to `v73` (`668,082` B, SHA-256 `7b7162b62e5ec6ce1f65f5f1dc3de8302e9fa232653841805da05f8103910e62`); **20/20 bindings match**; only 14 files uploaded under `/app/db001-beta/`.
- **Production `/app/main.dart.js`:** **UNCHANGED** (`944ae1b33b46a14b1f31e99122423896f26cb89d0dfaf0f1d94e042ecf7c6eaa`) — **HOLD pending explicit owner GO**.
- **Beta `/app/db001-beta/main.dart.js`:** `e7d7659f18f1fbf55eb94c1d176ab870389acd441704e2ff064dedda31ae89fd` (`3,682,616` B); `flutter_service_worker.js` is Flutter 3.50.1 self-unregistering stub; `Cache-Control: no-cache` on entrypoint.
- **Rollback drill `v74 → v73 → v74`:** **PASS** (`v73` restored `8c8f9e2a…` in 1.50s; `v74` restored `e7d7659f…` in 1.25s; `/app/` stayed `944ae1b3…`).
- **Live Chrome RO QA (authenticated owner):** **PASS** — `50/50` HTTP `200`/`204`, 0 console errors, crisp Material & Cupertino icons (zero squares), zero horizontal overflow (`1161×800`, `390×844`), Overview `4/5`, `Nemo Thân Thiện`/`Nemo Điềm Tĩnh`/`XiaoZhi (DeepSeek)`, no consumer OTA buttons, inline `+ Thêm lịch` & no FAB, `Lịch đã đặt (20)` untouched.
- **Native CI Artifacts (`e1de0b1`, UNSIGNED):**
  - Android: [`52556820653`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653) · Artifact [`18159522788`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820653/artifacts/18159522788) (`103,341,636` B)
  - iOS: [`52556820673`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673) · Artifact [`18159574034`](https://github.com/Hdchipeo/deskbot/actions/runs/52556820673/artifacts/18159574034) (`17,057,272` B, `--no-codesign`)
- **Remaining `NOT_RUN` gates:** Safari 26.2 manual pass (`AllowRemoteAutomation` unset), physical phone QA (none attached), live interactive DB-001 mutations/emoji send, signed mobile builds (`gh secret list` empty), and production `/app/` promotion (requires explicit owner GO).

## Hard Boundaries

- **NO production `/app/` promotion** without explicit owner GO.
- Zero firmware, OTA, Gateway, quota, D1, R2, or customer-device changes.
- `AudioOtaSyncService` (`app/nemo_app/lib/core/services/audio_ota_sync.dart`) and its tests stay intact for admin/provisioning surfaces.
