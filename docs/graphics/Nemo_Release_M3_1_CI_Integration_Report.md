# Nemo Release M3.1 — CI Fix, M2/M3 Integration & M4 Readiness Report

- **Milestones Completed:** **`M2` ([PR #2](https://github.com/Hdchipeo/deskbot/pull/2) merged)** + **`M3/M3.1` ([PR #4](https://github.com/Hdchipeo/deskbot/pull/4) CI fixed, §5 hardened & merged)**
- **Date:** 2026-12-27
- **Target Branch:** `integration/nemo-voice-graphics-v2`
- **PR #2 (M2 Studio Device Connection):** **`MERGED`** → **`M2_MERGE_SHA = 676b7c665f84e3c9d962175ae38c50931c7c460b`**
  - Parents: `9787e79b0574746c2658eb94f7e90f606ad4d630`, `a596a7a6e496737e452c0cb8654ce050f137393d`
  - Exact Tree Parity: `M2_TREE == M2_TESTED_TREE == a1dc917c92599fc5663aefd1089ebd86e115bb5a` (`EXACT_MATCH`)
- **PR #4 (M3/M3.1 Staging, CI & §5 Hardening):** **`MERGED`** → **`M3_1_MERGE_SHA = 0f1f3cb4037b0e1e367d36e3903a54a86c7358ac`**
  - Parents: `676b7c665f84e3c9d962175ae38c50931c7c460b`, `3543880f98f282905f25efc205b1b24390e59efb`
  - Final Code Commit Tested on CI: `3543880f98f282905f25efc205b1b24390e59efb`
- **Green GitHub Actions CI Run:** [Run `52074960681` — `Nemo Unified CI Gates`](https://github.com/Hdchipeo/deskbot/actions/runs/52074960681) (**`4/4` jobs `SUCCESS`**)
  - Cloud Build, Drift, Staging Dry-Run & Tests: [job `161018111150`](https://github.com/Hdchipeo/deskbot/actions/runs/52074960681/job/161018111150) — **`SUCCESS`**
  - Voice Gateway Native DSP Build & Unit Tests: [job `161018111078`](https://github.com/Hdchipeo/deskbot/actions/runs/52074960681/job/161018111078) — **`SUCCESS`**
  - Native Graphics Host (Release + ASan/UBSan) & Evaluator: [job `161018111061`](https://github.com/Hdchipeo/deskbot/actions/runs/52074960681/job/161018111061) — **`SUCCESS`**
  - Flutter Analyze & Test: [job `161018110813`](https://github.com/Hdchipeo/deskbot/actions/runs/52074960681/job/161018110813) — **`SUCCESS`**
- **Frozen Wave-1 Baseline:** **U2.3** (`f88adecae1433fc81dd2160df35f99ab3e656736`, binary `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `V2 = OFF`) — `git diff f88adec -- firmware components sim` = **`0 B`**
- **Preserved Backlog:** `origin/backlog/v2-psram-slab-exp` (`8bce3be8b990b1d7865e4d1aab365b10d145ee20`, untouched)
- **DB-001 / Prod / Paid Provisioning:** **Untouched** (`V2 = OFF`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, zero Cloudflare provisioning, zero DNS/Access changes, zero deploys, zero Gemini Live calls).
- **Decision:** **`M0–M3.1 = PASS / MERGED`** · **`M4 (cut release/nemo-unified-rc1 & live staging) = HOLD` (awaiting Bro approvals in §4)**.

---

## 1. Root Cause & Fix for CI Run [`52053567280`](https://github.com/Hdchipeo/deskbot/actions/runs/52053567280)

- **Symptom:** Job `Cloud Build, Drift, Staging Dry-Run & Tests` failed on `Run Cloud test suite` (`tests/dashboard.test.mjs:1:1`, `ERR_TEST_FAILURE`, `failureType: 'testTimeoutFailure'`, `error: 'test timed out after 15000ms'`, `130 pass / 0 fail / 1 cancelled`).
- **Root Cause:** `cloud/deskbot-cloud/tests/dashboard.test.mjs` contains 43+ JSDOM tests (47 after PR #2), each calling `boot()` with `await wait(400)` (~17–19 s in sleeps alone; **`31.8 s`** local wall-clock, `34 s` after PR #2). `cloud/deskbot-cloud/package.json` set `--test-timeout=15000`. Under CI **Node 22**, `--test-timeout` caps the entire file subtest at `15,000 ms`, cancelling the file mid-run. Local Node 26 applied the timeout per test case, masking the failure.
- **Fix (zero tests skipped, zero guards weakened):**
  1. `cloud/deskbot-cloud/package.json`: raised `--test-timeout=15000` → `--test-timeout=120000`.
  2. `.github/workflows/ci-unified-gates.yml`: upgraded `node-version: "22"` → `"24"` (Active LTS), removed redundant `push.branches` for `feat/**`/`chore/**` (prevents duplicate push+PR runs while `pull_request` still gates every PR), and added `npx --yes wrangler@4.173.1 deploy --dry-run --env staging --config cloud/deskbot-cloud/wrangler.jsonc --outdir /tmp/wrangler_ci_dryrun`.

---

## 2. M2 Review & M3 §5 Staging Hardening Summary

### M2 (PR #2 — `676b7c6`)
- Reviewed `studio_devices.mjs`, `nemo_api.mjs` (`export authenticateUser`), and `worker.mjs` (`/api/studio/devices`, `/api/studio/devices/:id/status`, `/ws/client?scope=studio`).
- Confirmed: active credential + `ownership_version` recheck, DO heartbeat-gated online status, bounded batch lookup (16/batch), Origin check on Studio WS, `0 B` diff in `firmware/components/sim/services/app/migrations`.
- Marked Ready (`gh pr ready 2`) and merged after `154/154` Cloud + `20/20` Workerd + `43/43` Flutter + `DASHBOARD_DRIFT=ZERO` passed on exact tree `a1dc917c…`.

### M3 §5 Hardening (Commit `3543880`)
| File | Change |
| --- | --- |
| `cloud/deskbot-cloud/src/worker.mjs` | `/` & `/index.html` → `/app/` redirect for `staging-nemo.chotdiy.store` **only when `env.FLEET_ENV === "staging"`**; `GET /health` returns `env: env.FLEET_ENV \|\| "production"` (zero secrets) |
| `cloud/deskbot-cloud/src/nemo_api.mjs` | `STAGING_CORS_ORIGINS` (`staging-{deskbot,nemo,api}.chotdiy.store`) allowed **only when `env?.FLEET_ENV === "staging"`**; prod CORS unchanged |
| `cloud/deskbot-cloud/src/nemo_voice_api.mjs` | `loadPolicy(db, env)` & `handleOwnerVoicePreview` derive staging origin from `env.VOICE_STUDIO_PREVIEW_URL` and **fail closed (`503 preview_unavailable`)** when unset — never fall back to `voice.chotdiy.store` on staging |
| `cloud/deskbot-cloud/tests/staging-isolation.test.mjs` | Added 3 tests covering `/health` + `staging-nemo` gating, staging-only CORS, and fail-closed staging Voice preview (`Aoede` non-trial path, `fetchCalled === false`) |
| `cloud/deskbot-cloud/tests/runtime/config-flow.mjs` | Added real Workerd `GET /health` check asserting `ok === true && env === "test"` |

---

## 3. Complete Verification Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Gate / Suite | Status | Evidence |
| --- | :---: | --- |
| M2 (PR #2) regression on `a1dc917c…` & merge | **PASS** | Cloud `154/154`, Workerd `20/20`, Flutter `43/43`, `DASHBOARD_DRIFT=ZERO`, merged → `676b7c6` |
| Cloud build & `dashboard_ui.mjs` drift (`3543880`) | **PASS** | `Synced dashboard_ui.mjs (208287 bytes HTML)`, `DASHBOARD_DRIFT=ZERO` |
| Staging validator dry-run & strict fail-closed | **PASS** | Dry-run OK (2 expected sentinel warnings); `--strict-provisioned` exits non-zero |
| Rollback drill dry-run & prod-ID refusal guard | **PASS** | 4-step staging plan; throws `REFUSED` on prod IDs |
| Wrangler `env.staging` bundle dry-run (local + CI) | **PASS** | `wrangler@4.173.1 deploy --dry-run --env staging` (`610.32 KiB / gzip 135.62 KiB`, 11 bindings, zero auth needed) |
| Cloud `npm test` (local `3543880` + CI) | **PASS** | **`161/161` pass (`0` fail, `0` skipped, `34.21 s`)** |
| Workerd `test:runtime:config` (local `3543880`) | **PASS** | **`21/21` pass** (incl. `PASS real Worker /health reports FLEET_ENV`) |
| Voice Gateway DSP native + Python (local + CI) | **PASS** | **`41/41 OK`** (`0` skipped, `barge_in clean=20/20 mock_stop_p95_ms=2.397`) |
| Native Graphics Release + `Library50` + ASan/UBSan + evaluator | **PASS** | Release `120 iters rss_delta=+0 KiB`, `Library50` `50/88`, ASan `+896 KiB` (`0` errors), evaluator `9/9 OK` *(CI skips `Library50` fixture absent)* |
| Flutter `analyze` & `test` (local + CI) | **PASS** | **`90 info / 0 warn / 0 err`**, **`43/43` pass** |
| GitHub Actions Run [`52074960681`](https://github.com/Hdchipeo/deskbot/actions/runs/52074960681) on `3543880` | **PASS** | **`4/4` jobs `SUCCESS`**, PR #4 merged → `0f1f3cb` |
| `git diff f88adec -- firmware components sim` | **PASS** | **`0 B`** (`pools_enabled_ = false`, `enabled_ = false`) |
| Live Cloudflare staging provisioning / DNS / Access | **NOT_RUN (HOLD)** | Forbidden until Bro approves resource creation & cost |
| Signed Android APK/AAB & signed iOS IPA (G5) | **NOT_RUN (HOLD)** | Secrets missing; Mac mini `0 valid identities found` |
| DB-001 Voice / XiaoZhi fallback / Live Gemini (G3) | **NOT_RUN (HOLD)** | Reserved for M4/M5 after staging & budget approval |

---

## 4. Staging Provisioning & M4 RC1 Checklist + Cost Estimate

### 4.1 Provisioning & M4 RC1 Checklist (Post-Approval Only)
- [ ] Approve Cloudflare `env.staging` resource creation: D1 `deskbot-nemo-db-staging`, R2 `deskbot-sd-staging-stg` & `deskbot-voice-previews-stg` (30d lifecycle), DNS custom domains `staging-{deskbot,api,nemo}.chotdiy.store`, dedicated CF Access app (`CF_ACCESS_AUD`).
- [ ] Replace sentinel `database_id` & `CF_ACCESS_AUD` in `wrangler.jsonc`, verify `node cloud/deskbot-cloud/scripts/validate_staging_config.mjs --strict-provisioned` exits `0`.
- [ ] Populate staging Worker secrets (names only — see `docs/release/M3_Staging_Secrets_And_Signing_Runbook.md` §1.1).
- [ ] Export backup & apply additive D1 migrations `0001..0012` to staging DB; seed synthetic `stg-owner-a`/`stg-owner-b` and `stg-bot-01`/`stg-bot-02` (`default_runtime_v2='OFF'`).
- [ ] Deploy staging Voice Gateway (`NEMO_PROVIDER=mock` default; `gemini` only after budget sign-off).
- [ ] Cut `release/nemo-unified-rc1` from approved `integration/nemo-voice-graphics-v2`, tag immutable RC1 manifest, deploy staging, run **≥48 h** staging dwell + G1/G2/G6 rollback drills.

### 4.2 Transparent Cost Estimate (Indicative — Verify in Provider Console Before Approval)

| Item | Tier / Pricing Basis | Estimated Staging/Pilot Cost | Notes |
| --- | --- | --- | --- |
| Cloudflare Workers / D1 / R2 / DO / Access | Free / Workers Paid ($5/mo base if exceeded) | **$0 – $5 / month** | Staging traffic (2–5 test users) stays well within base quotas; verify existing account plan |
| Cloudflare DNS (`staging-*.chotdiy.store`) | Existing `chotdiy.store` zone | **$0** | Subdomains on existing zone |
| Voice Gateway (`mock` default) | Existing Mac mini M4 / loopback or LAN | **$0** | Zero provider API spend |
| Gemini Live (`gemini-live-1`) bounded tests | Metered audio tokens (pay-as-you-go) | **~$1 – $10** for M4/M5 bounded runs (`<=120 s`, allowlisted) | Must set billing alert + confirm project quota before `NEMO_LIVE_CONFIRM=YES` *(app limits ≠ hard provider cap)* |
| Google Play Console *(optional if publishing)* | One-time developer registration | **$25 one-time** | Not required for sideloaded signed APK internal pilot |
| Apple Developer Program *(required for TestFlight/App Store)* | Annual membership | **$99 / year** | Local Mac mini has `0 valid identities found`; alternatives: free personal signing (7-day expiry, limited devices) or PWA fallback (**does not pass G5 native iOS**) |

### 4.3 Decisions Needed from Bro
1. **Approve Cloudflare `env.staging` provisioning** (D1/R2/DNS/Access + staging secrets).
2. **Choose iOS signing path (G5):** (a) Apple Developer Program ($99/yr), (b) personal-device internal signing, or (c) PWA fallback (keeps G5 native iOS `HOLD`).
3. **Provide Android upload keystore secrets** in GitHub Environment `release-android` (and confirm whether Google Play Internal is needed for pilot).
4. **Approve Gemini Live test budget & billing alert** for M4/M5 bounded runs (`NEMO_LIVE_CONFIRM=YES`).
5. **Confirm M4 `release/nemo-unified-rc1` cut** once staging & signing decisions are locked.

---

## 5. Rollback & Next Gate (`GO / HOLD`)

- **Rollback:** PR #2 and PR #4 are clean merge commits on `integration/nemo-voice-graphics-v2` (revertible via `git revert -m 1`). `origin/backlog/v2-psram-slab-exp` (`8bce3be8…`) untouched. DB-001 stays on `U2.3 (80f2e3ff…)` with `V2=OFF`, `ota_0`, NVS, SD `Library50`, and Rev.12.1 backup (`cb0640ca…`) untouched.
- **Gates:**
  - **`M0 (PR #3)`, `M1 (PR #1)`, `M2 (PR #2)`, `M3/M3.1 (PR #4)`:** **`PASS / MERGED`**
  - **CI (`Nemo Unified CI Gates` run `52074960681`):** **`PASS (4/4)`**
  - **M4 (`release/nemo-unified-rc1`, live staging, signed builds):** **`HOLD`** *(awaiting Bro approvals in §4.3)*
  - **`main` / Production / OTA Fleet / Graphics V2 ON:** **`HOLD`**
