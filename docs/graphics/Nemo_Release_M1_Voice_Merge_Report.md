# Nemo Release M1 — Voice Studio P4.2 Merge Report (`PR #3` + `PR #1` Merged, `V2 = OFF`)

- **Milestones Completed:** **`M0` (PR #3 merged)** + **`M1` (PR #1 reconciled & merged)**
- **Date:** 2026-12-27
- **Target Branch:** `integration/nemo-voice-graphics-v2`
- **PR #3 (M0 Baseline Freeze):** [PR #3](https://github.com/Hdchipeo/deskbot/pull/3) **`MERGED`** → **`M0_MERGE_SHA = 0f355b6eaecfe3764168888e234b7a98dbe8bc9a`**
  - Parents: `4aeca486ef7b37a49ddad7aa28ed96926354783c`, `6396712154f552980b153f6504283034ccc29f1c`
- **PR #1 (M1 Voice Studio P4.2):** [PR #1](https://github.com/Hdchipeo/deskbot/pull/1) **`MERGED`** → **`M1_MERGE_SHA = 26b586b50c6f1ac9d8ad03075bb52a7c5dd2d192`**
  - Parents: `0f355b6eaecfe3764168888e234b7a98dbe8bc9a`, `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25`
  - **Exact Tree Parity Proof:** `TESTED_TREE == M1_TREE == 5a5c27a0449fc7930ae9a6fc718321865c46772d` (**`EXACT_MATCH`**)
- **Frozen Wave-1 Baseline:** **U2.3** (`f88adecae1433fc81dd2160df35f99ab3e656736`, binary `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `V2 = OFF`)
- **Preserved Backlog Branch:** `origin/backlog/v2-psram-slab-exp` (`8bce3be8b990b1d7865e4d1aab365b10d145ee20`, untouched, no force-push)
- **DB-001 Status:** **Untouched** (`ota_1 = U2.3 80f2e3ff…`, `V2 = OFF`, `Bench Mode = OFF`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`).
- **Decision:** **`M0 = PASS / MERGED`** · **`M1 = PASS / MERGED`** · **`M2 (PR #2 Studio) = GO` (update base onto `integration/nemo-voice-graphics-v2`)** · **`M3 (Staging/CI prep) = GO` (parallel)** · **`main` / Production / Flash / OTA = `HOLD`**.

---

## 1. Local Voice Worktree Reconciliation Audit (Read-Only)

- **Worktree:** `/Users/dangminhtam/.codex/worktrees/8d72/Deskbot-2` (untouched)
- **Local HEAD:** `208341571bb3dd2d944c9827fdf80e045d3001ac` (`ahead 1` of `origin/codex/nemo-voice-studio-p42-review` @ `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25`)
- **Diff `09a69b0d..2083415`:** **Docs only** (`M HANDOFF.md`, `A Nemo_Voice_Studio_P4_Final_Report.md`, `0` code/UI/DSP/API changes).
- **Conclusion:** Merged remote approved UI head `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25` cleanly without touching Agent Voice's local worktree.

---

## 2. PR #1 Exact Merge Diff & Invariant Proof

### Changed Files (`0f355b6..26b586b` — 8 files, `+766 / -411`)

| File | Change |
| --- | --- |
| `HANDOFF.md` | Modified (`+17/-2`) |
| `Nemo_Voice_Studio_P4_Report.md` | Added (`+48`) |
| `Nemo_Voice_Studio_P4_1_Report.md` | Added (`+38`) |
| `Nemo_Voice_Studio_P4_2_Report.md` | Added (`+36`) |
| `app/nemo_app/lib/core/theme/nemo_theme.dart` | Modified (`+8`) |
| `app/nemo_app/lib/features/customize/customize_screen.dart` | Modified (`+34/-12`) |
| `app/nemo_app/lib/features/customize/voice_studio_panel.dart` | Modified (`+373/-370`) |
| `app/nemo_app/test/voice_studio_panel_test.dart` | Modified (`+212/-27`) |

### Protected Invariants Verified

- `git diff f88adec -- firmware components sim` → **0 bytes (empty)**
- `git diff 0f355b6..26b586b -- cloud services components firmware tools` → **0 bytes (empty)** (Cloud API, Gateway DSP, ownership, `dashboard_ui.mjs`, firmware, and `V2=OFF` untouched)
- `pools_enabled_ = false` (`deskbot_graphics_v2_compositor.h:226`), `enabled_ = false` (`deskbot_graphics_v2_director.h:76`)
- `firmware` tree hash: `630d088e89bc1e122bdc8a9103ef4d19377084be` (exact `f88adec`)
- `components` tree hash: `85fb07786b1c3b97c37c27e8ee2e0332e21746d0` (exact `f88adec`)

---

## 3. Verification Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Check | Status | Exact Output / Evidence |
| --- | :---: | --- |
| PR #3 merge (`chore/freeze-u23-baseline` → `integration`) | **PASS** | `0f355b6eaecfe3764168888e234b7a98dbe8bc9a`, `0 B` diff vs `f88adec` |
| PR #1 merge tree parity (`M1_TREE == TESTED_TREE`) | **PASS** | `5a5c27a0449fc7930ae9a6fc718321865c46772d` (`EXACT_MATCH`) |
| `flutter analyze --no-fatal-infos` (on `5a5c27a0…`) | **PASS** | `90 issues found` (**`90 info`, `0 warning`, `0 error`**) |
| `flutter test` (on `5a5c27a0…`) | **PASS** | **`43/43` All tests passed!** |
| `npm --prefix cloud/deskbot-cloud test` (on `5a5c27a0…`) | **PASS** | **`151/151` pass (`0` fail, `0` skipped, `31.75 s`)** |
| Local Voice worktree `8d72` (`2083415`) | **PASS** | Read-only audit: docs-only delta (`HANDOFF.md`, `Nemo_Voice_Studio_P4_Final_Report.md`), untouched |
| DB-001 safety / locks / port `8765` | **PASS** | Untouched (`U2.3 80f2e3ff…`, `V2=OFF`), `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED` |
| Gemini Live / DB-001 Voice / Staging / Prod / OTA | **NOT_RUN** | Intentionally skipped on rebase/merge per M1 policy |

*Note:* Older test ref `4bd7edbea9c5c8aa715c03d735e31b3cafb67d84` was **not** reused as proof; all Flutter and Cloud tests above were executed fresh on the exact post-M0 merge tree `5a5c27a0449fc7930ae9a6fc718321865c46772d`.

---

## 4. Handoff Notices (Parallel Work Enabled)

### To Agent Studio — Update Base & Continue **PR #2 (M2)**
- **PR #2:** [PR #2 — Deskbot Studio — Chọn và kết nối thiết bị được cấp quyền](https://github.com/Hdchipeo/deskbot/pull/2) (`feat/nemo-studio-device-connection`, HEAD `a596a7a6e496737e452c0cb8654ce050f137393d`, `OPEN`)
- **Action:** Update/rebase PR #2 onto the latest `origin/integration/nemo-voice-graphics-v2` (post-M1 + this docs commit). Regenerate `cloud/deskbot-cloud/src/dashboard_ui.mjs` via `npm --prefix cloud/deskbot-cloud run build` if UI changed, verify drift, run 2-owner/2-robot security/WS/UI checks (`390/768/1440`), keep `V2=OFF` and do **not** claim DB-001 or deploy prod.

### To Agent Cloud/DevOps — Prepare **M3 (`chore/staging-and-ci`)** in Parallel
- **Action:** Start isolated `env.staging` config/dry-run (`Worker/D1/R2/DO/Access/Gateway`, mock default, zero prod data), secrets names-only inventory, CI triggers (`integration/**`, `release/**`) + PR test gates, and Android/iOS signing plan. Coordinate config file merges (`wrangler.jsonc`, `nemo_api.mjs`, `worker.mjs`) with Agent Studio before PR #2 merges. Do **not** provision paid resources or change DNS/Access without Bro's explicit approval.

---

## 5. Rollback & Next Gate (`GO / HOLD`)

- **Rollback:** PR #3 and PR #1 are standard merge commits on `integration/nemo-voice-graphics-v2` (revertible via `git revert -m 1`). Experimental U2.3.1/U2.3.2 stays preserved on `origin/backlog/v2-psram-slab-exp` (`8bce3be8…`). DB-001 stays on `U2.3 (80f2e3ff…)` with `ota_0`, NVS, SD `Library50`, and Rev.12.1 backup (`cb0640ca…`) untouched.
- **Gates:**
  - **M0 (PR #3):** **`PASS / MERGED`**
  - **M1 (PR #1):** **`PASS / MERGED`**
  - **M2 (PR #2 Studio):** **`GO`** *(rebase onto new `integration` HEAD)*
  - **M3 (`chore/staging-and-ci`):** **`GO` (parallel local prep / dry-run)**
  - **M4 (`release/nemo-unified-rc1`) / `main` / Production / OTA:** **`HOLD`**
