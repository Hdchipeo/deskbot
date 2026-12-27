# Nemo Release M4.1 — RC1 CI Fix Report (`52082566801` → `52083294670` `4/4 SUCCESS`)

- **Milestone:** `M4.1` — Fix RC1 CI failure in `cloud/deskbot-cloud/tests/staging-isolation.test.mjs`
- **Date:** 2026-12-27
- **Branch:** `release/nemo-unified-rc1`
- **Prior Failing Run:** [Run `52082566801`](https://github.com/Hdchipeo/deskbot/actions/runs/52082566801) on `8b687c09d33d999f89e919729dead15704c82268` (`Cloud Build, Drift, Staging Dry-Run & Tests`: `failure`)
- **Test Fix Commit:** `ca766f532c6cf9f85d577ce1a97b34424ba1fa08` (`1 file changed, 65 insertions(+), 6 deletions(-)`)
- **Passing CI Run (`4/4 SUCCESS`):** [Run `52083294670` — `Nemo Unified CI Gates`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670)
  - Cloud Build, Drift, Staging Dry-Run & Tests (`52s`): [job `161044847827`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670/job/161044847827) — **`SUCCESS`**
  - Voice Gateway Native DSP Build & Unit Tests (`35s`): [job `161044847540`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670/job/161044847540) — **`SUCCESS`**
  - Flutter Analyze & Test (`1m7s`): [job `161044847787`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670/job/161044847787) — **`SUCCESS`**
  - Native Graphics Host (Release + ASan/UBSan) & Evaluator (`1m13s`): [job `161044847801`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670/job/161044847801) — **`SUCCESS`**
- **Staging / Runtime / Dwell Impact:** **ZERO** (no redeploy, no validator/config/runtime edit, no dwell reset, no DB-001 access).

---

## 1. Root Cause (`52082566801`)

After M4 provisioned real isolated staging D1 database `0c1d4a47-5ca0-4292-a070-545e8f63672f` in `cloud/deskbot-cloud/wrangler.jsonc`, two tests in `cloud/deskbot-cloud/tests/staging-isolation.test.mjs` failed because they read the live `wrangler.jsonc` directly while assuming both `database_id` and `CF_ACCESS_AUD` were still placeholders:
1. Line 32: `repo wrangler.jsonc env.staging & gateway template pass dry-run isolation` asserted `res.warnings.length >= 2`, which failed once D1 ID was provisioned (only `1` warning remained for `CF_ACCESS_AUD`).
2. Line 38: `strictProvisioned rejects placeholder D1 ID and CF_ACCESS_AUD` asserted `errors` included `"database_id"`, which failed because the repo's `database_id` is now a real UUID.

---

## 2. Diff Summary (`ca766f5`)

**Only 1 file modified:** `cloud/deskbot-cloud/tests/staging-isolation.test.mjs` (`+65 / -6`):
- Dry-run test on real `wrangler.jsonc` asserts `res.ok === true` and `res.errors.length === 0` (no hardcoded warning count).
- Strict placeholder rejection test uses explicit `structuredClone(wranglerConfig)` fixtures for **both placeholders** (dry-run `2` warnings, strict rejects both), **D1 placeholder only** (strict rejects `database_id` only), and **`CF_ACCESS_AUD` placeholder only** (strict rejects `CF_ACCESS_AUD` only).
- Added explicit test proving `strictProvisioned: true` **accepts** a fully provisioned isolated staging config (`ok: true`, `0` errors, `0` warnings).
- Preserved all production-collision, rollback-refusal, and M3.1 §5 security tests untouched.
- **Zero edits** to `validate_staging_config.mjs`, `wrangler.jsonc`, `src/*`, `firmware/`, `components/`, `sim/`, `app/`, or `services/`.

---

## 3. Verification Matrix (`PASS / FAIL / NOT_RUN`)

| Check | Status | Exact Evidence |
| --- | :---: | --- |
| Local Cloud `npm test` (`ca766f5`) | **PASS** | **`162/162` pass (`0` fail, `0` skipped, `34.19 s`)** |
| GitHub Actions Run [`52083294670`](https://github.com/Hdchipeo/deskbot/actions/runs/52083294670) | **PASS** | **`4/4` jobs `SUCCESS`** on `ca766f532c6cf9f85d577ce1a97b34424ba1fa08` |
| Active staging Worker version unchanged | **PASS** | **`3c8bb987-0fb0-4922-8334-ace7633014f0`** (read-only `deployments list`, no redeploy) |
| Config / validator / runtime hashes unchanged vs `8b687c0` | **PASS** | `0 B` diff; `wrangler.jsonc` SHA `58b0ab8e…`, `validate_staging_config.mjs` SHA `57c668a7…` |
| Firmware baseline & `V2=OFF` unchanged | **PASS** | `git diff f88adec -- firmware components sim` = **`0 B`**, `xiaozhi_u2_3_80f2e3ff.bin` SHA `80f2e3ff…`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED` |
| Staging redeploy / DB-001 flash / Gemini Live | **NOT_RUN** | Intentionally forbidden for test-only fix |

---

## 4. Background Dwell Daemon Status (Unchanged, Running)

- **Daemons running continuously:** `task-6513` (mock Gateway `127.0.0.1:18080`) & `task-6571` (48h dwell monitor, `300 s` interval, `576` cycles, target end `2026-12-29T08:37:17Z`).
- **Latest logged cycles (`scenarios/dist/nemo_m4_rc1/dwell_48h_log.jsonl`):**
  - Cycle `1` (`2026-12-27T08:37:09Z`): `ok: true`, `failures_total: 0`, `rss_kib: 30192`, `api=1269.1 ms`, `pwa=1487.4 ms`, `auth_gate=403.8 ms`, `gw=1.9 ms`
  - Cycle `2` (`2026-12-27T08:42:12Z`): `ok: true`, `failures_total: 0`, `rss_kib: 30224`, `api=899.7 ms`, `pwa=410.6 ms`, `auth_gate=262.1 ms`, `gw=2.6 ms`

---

## 5. Gate Status (`GO / HOLD`)

- **RC1 CI (`release/nemo-unified-rc1`):** **`PASS (4/4)`**
- **Staging G1/G2/G6:** **`PASS`** *(G1 `CF_ACCESS_AUD` Zero Trust app still pending dashboard setup)*
- **48h Dwell:** **`IN_PROGRESS` (`2/576`, `0` failures)**
- **G5 Native Signed / M5 DB-001 / Pilot / `main` / Production / OTA / `V2 ON`:** **`HOLD`** *(unchanged)*
