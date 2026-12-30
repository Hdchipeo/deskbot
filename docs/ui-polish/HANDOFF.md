# Nemo UI/UX Polish — HANDOFF

**Branch:** `feat/nemo-ui-ux-polish-v1-1-1` (pushed to `origin`)
**Canonical Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (**v1.1.1**)
**Production Web `/app/` (LIVE — v1.1.1):** **`https://nemo.chotdiy.store/app/`** (`main.dart.js` `a8bea626…`, Suggestions **OFF**, Graphics V2 **OFF**)
**Preserved DB-001 Beta `/app/db001-beta/` (LIVE — v1.1.1 + v1.2):** **`https://nemo.chotdiy.store/app/db001-beta/`** (`main.dart.js` `a83d554c…`, Suggestions **ON**)
**Active Worker Version:** **`v77` (`a38123bc-b8ef-4886-8fe0-a91a3232a393`)**
**Immediate Rollback Pin (`v76`):** **`65dd0260-ecbf-49f9-8890-aa58efaf32d0`** · **Wave 1 Pin (`v73`):** **`9e0b4a5d-9d7f-4862-aa08-91ccdde4165a`**
**Local Pre-Promotion Backup:** `~/.nemo_bench_backups/prod_web_v1_1_1_promotion_20261230/`

## Milestone Status

| Phase | Scope | Status | Commit | Report |
| --- | --- | --- | --- | --- |
| P0–P5.1 | Standard v1.1, OTA cleanup, calendar hardening, chat polish, Blender CAD cards, icon-font proof, unsigned CI (`e1de0b1`) | **DONE** | `13f8b39`..`e1de0b1` | [`P5.1`](Nemo_UI_UX_Polish_P5_1_Release_Closure_Report.md) |
| **v1.1.1** | CAD 3D Quick Start/detail, genuine 8s muted `hero-loop.webp`, hide unreleased Graphics V2, truthful chat status & simplified composer | **LIVE ON PROD `/app/` (`v77`)** | `e29081a` / `38a7089` (flag OFF) | [`Production Report`](Nemo_UI_UX_Polish_v1_1_1_Production_Release_Report.md) |
| **v1.2** | Feature-flagged English Reply Suggestions (A-or-B direct choices, no generic yes/no, offline/stale/VI gated) | **BETA-ONLY (`v77`, `/app/db001-beta/`)** | `38a7089` (flag ON in beta) | [`v1.1.1 + v1.2 Report`](Nemo_UI_UX_Polish_v1_1_1_and_v1_2_Report.md) |

## Verification Snapshot (`v77`)

- `worker.js` byte-for-byte match (`7b7162b6…10e62`) · **20/20 bindings identical** · `stillOnV76: true` before deploy.
- Only **3 static files uploaded** under `/app/` (`187 already uploaded`).
- **Live Chrome RO Smoke on `https://nemo.chotdiy.store/app/`:** **PASS** — `0` console errors, `0/50` failed requests, animated `hero-loop.webp`, 4/4 3D Quick Start renders `200`, Library50 only (`59` scenarios, **no Graphics V2**), `Nemo Thân Thiện`/`Nemo Điềm Tĩnh`/`XiaoZhi (DeepSeek)`, truthful `Trực tuyến`, no TV/desktop icon in composer, **no English chips** in consumer production, `0` overflow (`1280×800`, `390×844`).
- **Untouched:** D1/R2, Gateway, firmware, OTA, customer data, and mobile signing/deployment.
- **Minor follow-up:** Contrast tweak for `"Xóa lịch sử thoại"` in chat overflow menu; enable v1.2 English Reply Suggestions in production only after owner GO.
