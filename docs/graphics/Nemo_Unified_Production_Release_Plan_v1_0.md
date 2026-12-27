# Nemo Unified Production Release Plan v1.0

- **Status:** `PLAN_READY · RELEASE / MAIN MERGE / PROD DEPLOY / FLASH / OTA = HOLD`
- **Date:** 2026-12-27
- **Active Branch:** `integration/nemo-voice-graphics-v2` (HEAD `8bce3be8b990b1d7865e4d1aab365b10d145ee20` pre-plan)
- **Frozen Firmware Baseline:** **U2.3** (`f88adecae1433fc81dd2160df35f99ab3e656736`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `4,673,968 B`, `V2 = OFF`)
- **Preserved Backlog Branch:** `origin/backlog/v2-psram-slab-exp` (`8bce3be8b990b1d7865e4d1aab365b10d145ee20`) — contains experimental U2.3.1/U2.3.2 commits, traces, `u3_bench_eval.py`, tests, and reports (no force-push)
- **Production Wave-1 Policy:** **Graphics V2 strictly `OFF`** (`default_runtime_v2 = 'OFF'`, `graphics_v2_enabled = false`). FPS/PSRAM optimization loop is **STOPPED** in favor of shipping a stable unified baseline first.
- **Safety Boundary of This Plan:** Planning & non-destructive backlog isolation only. **No `main` merge, no production deploy, no DB-001 flash, no OTA fleet push, no edits to Voice PR #1 or Studio Device Connection worktree.**

---

## 1. Release Manifest & Frozen Baseline Verification

### 1.1 Branch & Commit Snapshot (Verified Live)

| Ref | SHA | Role / Policy |
| --- | --- | --- |
| `origin/main` | `a00e56b91151a97859315abb3909e83bfdb557ca` | Production baseline (unchanged) |
| `origin/feat/nemo-voice-gateway` | `8d169d75c9d935c65fd12be522c83d16fedc941a` | Voice Gateway source ref |
| `origin/feat/nemo-graphics-v2` | `012dde7ca56e89335a6e86e07241b72bc94380c7` | Graphics V2 feature branch |
| `integration/nemo-voice-graphics-v2` | `8bce3be8b990b1d7865e4d1aab365b10d145ee20` | Active integration branch (pre-PR #0) |
| `f88adec` (pinned commit) | `f88adecae1433fc81dd2160df35f99ab3e656736` | **Frozen Wave-1 firmware baseline (U2.3)** |
| `origin/backlog/v2-psram-slab-exp` | `8bce3be8b990b1d7865e4d1aab365b10d145ee20` | **Backlog ref** preserving U2.3.1 (`d7b3841`), U2.3.2 (`ab90897`), reports & evaluator |
| `origin/codex/nemo-voice-studio-p42-review` | `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25` | **Open PR #1** (`OPEN`, `MERGEABLE`, `CLEAN`) — *note: local Codex worktree `8d72` is at `2083415`, must reconcile before merge* |
| `origin/codex/nemo-p4-pr1-validation` | `4bd7edbea9c5c8aa715c03d735e31b3cafb67d84` | Voice P4 validation merge ref |
| `feat/nemo-studio-device-connection` | `8bce3be` (local WIP, dirty) | Separate Codex worktree `/Users/dangminhtam/.codex/worktrees/nemo-studio-device-connection` (`M nemo_api.mjs`, `M worker.mjs`, `?? studio_devices.mjs`) — untouched |

### 1.2 Frozen Firmware, Pack & Backup Artifacts

| Artifact | Path | Size | SHA-256 / Status |
| --- | --- | ---: | --- |
| **Wave-1 Baseline FW (U2.3)** | `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` | `4,673,968 B` | `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` (**verified on disk & active on DB-001 `ota_1`, `V2=OFF`**) |
| U2.3 Candidate Manifest | `scenarios/dist/nemo_u2_3_candidate/candidate_manifest.json` | `2,720 B` | `ESP-IDF v6.0.2`, `2.6.0-nemo.18`, `DIRAM 51.46%` (`175,871/341,760 B`), `OTA free 18.96%` (`1,093,200 B`) |
| Known-Good Fallback FW (Rev.12.1) | `/Users/dangminhtam/.nemo_bench_backups/db001_rev12_1_145a023/ota1_rev12_1_cb0640ca.bin` | — | `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d` (**verified on disk**) |
| Approved6 Staging Pack (`u2-approved6-v2`) | `scenarios/dist/nemo_p7_staging_approved6/` (`21` files) | `10,254,507 B` | `SHA256SUMS` digest `b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51` (`approved_only_enforced=true`, `0 review_required`) |
| Other DB-001 Backups | `/Users/dangminhtam/.nemo_bench_backups/` | — | `db001_preflight_20261225`, `db001_rev10_pre_9c4ce0f`, `db001_rev11d_7eec47f`, `db001_rev12_842d472`, `db001_rev12_1_145a023` |
| `Library50` Fixture (Read-only) | `/Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5` | — | `50` timelines / `88` voices / PCM cache `10,192,052 B` |

### 1.3 Verified Source Diff & Clean Build Proof (`f88adec` vs `8bce3be`)

- **Tree hashes (live verified):**
  - `f88adec:firmware` = `630d088e89bc1e122bdc8a9103ef4d19377084be` == `HEAD:firmware` (`630d088e89bc1e122bdc8a9103ef4d19377084be`) → **0 firmware files changed**.
  - `f88adec:components` = `85fb07786b1c3b97c37c27e8ee2e0332e21746d0` vs `HEAD:components` = `3817dd0de2bf01c08d22f7f81926fb7bd059e6a9` → **only 4 files changed** (`14` files total including docs/tests/evaluator, `+1544/-92`).
- **4 experimental runtime files to revert in PR #0** (back to `f88adec`, keeping `backlog/v2-psram-slab-exp` untouched):
  1. `components/deskbot_scenarios/include/deskbot_graphics_v2_compositor.h`
  2. `components/deskbot_scenarios/src/deskbot_graphics_v2_compositor.cpp`
  3. `components/deskbot_scenarios/include/deskbot_nga1_streamer.h`
  4. `components/deskbot_scenarios/src/deskbot_nga1_streamer.cpp`
- **Files intentionally KEPT on `integration/nemo-voice-graphics-v2`:**
  - `tools/asset_pipeline/u3_bench_eval.py` & `tools/asset_pipeline/tests/test_u3_bench_eval.py` (strict benchmark evaluator, 9/9 unit tests)
  - `docs/graphics/Nemo_Unified_{U2_3,U2_3_2,U3_1,U3_2,U3_3,U3_Attempt3}_Report.md` (full audit trail)
  - `sim/macos_deskbot_sim/src/deskbot_graphics_v2_test.cpp` (revert only U2.3.1/U2.3.2-specific test calls in PR #0 so tests match `f88adec` runtime API cleanly)
- **Clean detached `f88adec` build & test proof (executed via `/tmp/u23_baseline_verify`, removed after test):**
  - `cmake -DCMAKE_BUILD_TYPE=Release` + `cmake --build --target deskbot_graphics_v2_test deskbot_voice_test` → **exit 0**.
  - `./deskbot_graphics_v2_test` → **`[ALL PASS] deskbot_graphics_v2_test`** (incl. `OtaDefer`, `R12Bench`, `R12.1-B`, `U2/P7b`, `U2.1`, `U2.3 OpenLayer leak-free stress 120 iters pools=0 workers=0 rss_delta=+32 KiB`, `U2.3 u2-approved6-v2 6/6`, `CRC32 self-test`).
  - `./deskbot_voice_test /Users/dangminhtam/Documents/Deskbot-2/scenarios/dist/library50_voice_v5` → **`PASS 50 timelines / 88 decoded voices; ... PCM cache 10192052 bytes`**.
- **Wave-1 Runtime Defaults (Frozen):**
  - `graphics_v2_enabled = false`, `default_runtime_v2 = 'OFF'`
  - `psram_reserve_kib_min = 160`, `dma_headroom_bytes_min = 4096`, `psram_dma_direct = false`
  - `crc32_mode = "rom_full_payload"`, `owner_scoped_cue_cancel = true`, `approved_only_scenes = 6`, `review_required_excluded = true`
- **Archived Backlog Item (Do NOT re-open during Wave-1):**
  - U2.3.2 (`ab90897`, `90f929f5…`) solved PSRAM TLSF splitting on silicon (`art_studio + JB`: `131→180 KiB`, `gap=36 KiB`, `lg_rec_d=0 B`), **but** hit `2.2×–2.7×` slower `read/dec/crc` + `fft_drops=42..219` during `STEADY-6`. Preserved on `origin/backlog/v2-psram-slab-exp` for a future standalone diagnostic A/B trace (Core-0 load / CPU clock / Wi-Fi PM / Jukebox track).

---

## 2. PR Order, Conflict Matrix & DB-001 Lock Protocol

### 2.1 Strict PR Merge Sequence

| Order | PR / Branch | Base → Head | Scope | Key Checks Before Merge |
| :---: | --- | --- | --- | --- |
| **PR #0** | **Baseline Freeze** (`chore/freeze-u23-baseline`) | `integration/nemo-voice-graphics-v2` | Revert 4 `components/deskbot_scenarios` C++ files + U2.3.1/2 test hooks back to `f88adec`; keep `u3_bench_eval.py`, tests & reports. | Host Release + ASan/UBSan `deskbot_graphics_v2_test`, `Library50`, ESP-IDF v6.0.2 SHA parity check against `80f2e3ff…` (or documented timestamp delta). |
| **PR #1** | **Voice Studio P4.2** (`codex/nemo-voice-studio-p42-review` @ `09a69b0d`) | `integration/nemo-voice-graphics-v2` | 8 files: root `HANDOFF.md`, `Nemo_Voice_Studio_P4{,_1,_2}_Report.md`, `app/nemo_app/lib/core/theme/nemo_theme.dart`, `customize_screen.dart`, `voice_studio_panel.dart`, `test/voice_studio_panel_test.dart`. | Reconcile local worktree `8d72` (`2083415` vs remote `09a69b0d`) first! `flutter analyze` + `flutter test`. Verify zero touch to firmware/`dashboard_ui.mjs`. |
| **PR #2** | **Studio Device Connection** (`feat/nemo-studio-device-connection`) | `integration/nemo-voice-graphics-v2` | Rebase WIP from `/Users/dangminhtam/.codex/worktrees/nemo-studio-device-connection` (`nemo_api.mjs`, `worker.mjs`, `studio_devices.mjs`, UI if any). | Security/owner-scope tests, `npm --prefix cloud/deskbot-cloud run build && npm test`, rebuild `dashboard_ui.mjs` if UI touched. |
| **PR #3** | **Staging Env & CI/CD** (`chore/staging-and-ci`) | `integration/nemo-voice-graphics-v2` | Add `env.staging` in `cloud/deskbot-cloud/wrangler.jsonc`; expand `.github/workflows/build-nemo-{android,ios}.yml` triggers (`integration/**`, `release/**`); add PR CI for Cloud, Gateway, native tests; signing hookup (env secrets only). | `wrangler deploy --dry-run --env staging`, CI green on PR, zero secrets committed. |
| **PR #4** | **Release Candidate Cut** (`release/nemo-unified-rc1`) | `integration/nemo-voice-graphics-v2` → `release/nemo-unified-rc1` | Freeze exact RC SHA for Firmware, Cloud, Gateway, Android AAB & iOS IPA. Tag `v2.6.0-nemo.18-rc1`. Run full staging soak + DB-001 acceptance. | All Section 4 gates PASS (Wave-1) before opening `release/nemo-unified-rc1 → main`. |

### 2.2 Conflict Matrix (Source & Generated Files)

| File / Area | Touching PRs | Expected Conflict | Resolution Rule |
| --- | --- | --- | --- |
| `components/deskbot_scenarios/*` | PR #0 only | None | Revert 4 files strictly to `f88adec`; keep `firmware/` untouched. |
| `app/nemo_app/**` | PR #1, PR #3 (CI) | Low | PR #1 merges cleanly (`MERGEABLE/CLEAN`); PR #3 only changes `.github/workflows/`. |
| `cloud/deskbot-cloud/src/nemo_api.mjs`, `worker.mjs` | PR #2, PR #3 | Medium | PR #2 merges before PR #3; never blindly pick `ours`/`theirs`. |
| `cloud/deskbot-cloud/src/dashboard_ui.mjs` *(generated)* | Any PR touching `public/*` or `scripts/sync_ui.mjs` | **High if edited manually** | **Always regenerate** via `npm --prefix cloud/deskbot-cloud run build` after resolving source conflicts; never hand-merge. |
| `HANDOFF.md` (root) vs `docs/graphics/HANDOFF.md` | PR #1 (root), Graphics (`docs/graphics/`) | None | Keep separate; cross-link SHAs at PR #4. |

### 2.3 Exclusive DB-001 Hardware Lock Protocol

1. **Single-operator rule:** Only **one** agent/engineer may hold DB-001 at a time (Graphics vs Voice). Before touching `/dev/cu.usbmodem21201`, check `ls /tmp/*serial* /tmp/*deskbot*lock*` and confirm no active process (`lsof /dev/cu.usbmodem21201`) and no LAN pull server (`lsof -iTCP:8765 -sTCP:LISTEN`).
2. **Pre-flash safety check:** Confirm USB-only power (battery & servo/boost disconnected) or explicitly approved rail state; verify `ota_0` boots healthy first; **never overwrite `ota_0`**, NVS, or SD `Library50`.
3. **Flashing & boot method:** Flash **only `ota_1 @ 0x5a0000`**, read back exact byte count & verify SHA-256, activate only via `otatool.py` (never raw `otadata`), cold-boot via `uhubctl -l 2-1 -p 2 -a cycle -d 5`.
4. **Log hygiene:** Redact Wi-Fi SSID, BSSID, and LAN IP before committing/sharing any serial log.
5. **Teardown & release:** Stop Jukebox, set `V2=OFF` & `Bench Mode=OFF`, verify `psram_largest` & `dma_min`, remove lock file, close port `8765`, and post explicit handoff message with firmware SHA + `ota_1` state.

---

## 3. Isolated Staging Architecture, Migrations, Secrets & CI/CD

### 3.1 Isolated Staging Topology (`env.staging` — Zero Production Data)

| Layer | Production (Existing — DO NOT USE for Testing) | Staging (To Provision in PR #3) | Isolation Guarantee |
| --- | --- | --- | --- |
| Cloudflare Worker | `deskbot-cloud` | `deskbot-cloud-staging` (`env.staging`) | Separate Worker script, routes & secret store |
| Custom Domains | `deskbot.chotdiy.store`, `deskbot-api.chotdiy.store`, `nemo.chotdiy.store` | `staging-deskbot.chotdiy.store`, `staging-api.chotdiy.store`, `staging-nemo.chotdiy.store` | Separate DNS & TLS certs |
| D1 Database (`NEMO_DB`) | `deskbot-nemo-db` (`fd21b724-b1cb-4e33-a185-24a67219f462`) | `deskbot-nemo-db-staging` *(new ID)* | Separate DB; synthetic test accounts/devices only |
| R2 Bucket (`SD_STAGING`) | `deskbot-sd-staging` | `deskbot-sd-staging-staging` *(new bucket)* | Separate object namespace & lifecycle rule |
| Durable Object (`DESKBOT_DO`) | `DeskbotSessionDO` (prod) | `DeskbotSessionDO` (staging Worker namespace) | Isolated WebSocket sessions & device locks |
| Cloudflare Access | `CF_ACCESS_AUD` (`25f6b8db...`) | Separate staging Access app + `CF_ACCESS_AUD` | Prevents prod token reuse on staging |
| Voice Gateway | Prod host (if deployed) | Staging host/container, **`NEMO_PROVIDER=mock` default** | Live `gemini` strictly gated behind `NEMO_LIVE_CONFIRM=YES` + `NEMO_DEVICE_ALLOWLIST` + spend cap |

### 3.2 Additive D1 Migrations (`0001..0012`) & Backup/Rollback

All 12 migrations in `cloud/deskbot-cloud/migrations/` are additive:
- `0001_init_nemo_app.sql`, `0002_device_credentials.sql`, `0003_owner_scope.sql`, `0004_privacy.sql`, `0005_nemo_ota.sql`, `0006_nemo_voice_gateway.sql`, `0007_voice_transcripts.sql`, `0008_voice_custom_prompt.sql`, `0009_google_oauth.sql`, `0010_voice_owner_scope.sql`, `0011_voice_studio.sql`, **`0012_graphics_v2_staging.sql`**.
- **`0012` key invariants:** Creates `graphics_v2_device_prefs`, `graphics_v2_staging_state` (`default_runtime_v2 TEXT NOT NULL DEFAULT 'OFF'`), `graphics_v2_ack_nonces`, and trigger `graphics_v2_clear_owner_state` (wipes owner-scoped V2 rows on `owner_user_id` transfer).
- **Backup & rollback rule:** Before applying any migration to staging or prod, run `wrangler d1 export <db> --remote --output backup_pre_0012.sql` (and store off-host). Migrations are **forward-only**; if app rollback is needed, older Worker versions safely ignore the new `graphics_v2_*` tables (zero destructive `DROP`/`ALTER` on legacy columns).

### 3.3 Secrets & Configuration Inventory (**Names Only — Zero Values**)

- **Cloudflare Worker (`cloud/deskbot-cloud/src/*.mjs` — exact `env.*` inventory):**
  - Bindings: `AI`, `ASSETS`, `DESKBOT_DO`, `NEMO_DB`, `SD_STAGING`
  - Public/Vars: `CF_ACCESS_AUD`, `CF_ACCESS_TEAM_DOMAIN`, `FLEET_APPROVAL`, `FLEET_ENV`, `MCP_HUB_BASE_URL`, `VOICE_STUDIO_PREVIEW_URL`, `VOICE_STUDIO_PREVIEWS`
  - Secrets (must be provisioned separately in staging vs prod via `wrangler secret put`): `DASHBOARD_ADMIN_KEY`, `GOOGLE_CLIENT_ID`, `GOOGLE_CLIENT_SECRET`, `MCP_HUB_API_KEY`, `NEMO_JWT_SECRET`, `VOICE_GATEWAY_SHARED_SECRET`
- **Voice Gateway (`services/nemo-voice-gateway/.env.example`):**
  - Secrets: `NEMO_TOKEN`, `GEMINI_API_KEY` *(only when `NEMO_PROVIDER=gemini` + `NEMO_LIVE_CONFIRM=YES`)*
  - Config: `NEMO_PROVIDER` (`mock` default), `NEMO_GEMINI_MODEL` (`gemini-live-1`), `NEMO_GEMINI_VOICE`, `NEMO_LANGUAGE` (`vi-VN`), `NEMO_HOST` (`127.0.0.1`), `NEMO_PORT` (`8080`), `NEMO_DEVICE_ALLOWLIST`, `NEMO_MAX_SECONDS` (`120`), `NEMO_IDLE_SECONDS` (`30`), `NEMO_PACING` (`1`), `NEMO_PACING_BURST_FRAMES` (`3`), `NEMO_TTS_START_LEAD_MS` (`40`), `NEMO_PREROLL_MAX_FRAMES` (`10`), `NEMO_ABORT_CLOSES_SESSION` (`0`), `NEMO_MOCK_AUTO_TRIGGER_FRAMES` (`15`), `OPUS_LIB`, `NEMO_GEMINI_PERSONA`, `NEMO_DSP_WORKER`, `NEMO_DSP_DEVICES`

### 3.4 Health Checks, Monitoring, Quota & Budget Guardrails

- **Health checks:** Worker `/api/health` (checks D1 `SELECT 1`, DO ping, R2 bucket head), Voice Gateway `/healthz` (mode `mock|gemini`, active sessions, Opus/DSP availability), DB-001 Cloud RPC heartbeat (`uptime_s`, `psram_largest`, `dma_min`, `crc_selftest_ok`, `music_drops`).
- **Observability:** `observability.logs` + `invocation_logs` + `traces` are already enabled in `wrangler.jsonc`. Add dashboards/alerts for: HTTP 5xx > 1% (5 min), WS reconnect storm > 5/min/device, D1 query p95 > 100 ms, Voice Gateway session error > 2%, `fft_drops > 0` or `psram_largest < 160 KiB` on telemetry.
- **Quota & budget caps:** Cloudflare Workers/D1/R2/DO billing alerts; R2 staging lifecycle auto-expiry (30 days); Gemini Live strict daily spend cap + `NEMO_MAX_SECONDS=120` + `NEMO_IDLE_SECONDS=30` + `NEMO_DEVICE_ALLOWLIST` during staging/internal/pilot.

### 3.5 CI/CD & Mobile Signing (Pinned to RC SHA)

Current gaps verified in `.github/workflows/`:
1. `build-nemo-android.yml` & `build-nemo-ios.yml` only trigger on `main` and `feat/**` → **PR #3 must add `integration/**` and `release/**`**.
2. Android currently builds unsigned/debug-signed release APK/AAB → add GitHub Actions secrets (`ANDROID_KEYSTORE_B64`, `ANDROID_KEY_ALIAS`, `ANDROID_STORE_PASSWORD`, `ANDROID_KEY_PASSWORD`) + `key.properties` generation at build time for Play Internal/Production.
3. iOS currently runs `flutter build ios --release --no-codesign` (`NemoApp-unsigned.ipa`) → add Apple Distribution certificate, provisioning profile & App Store Connect API key secrets (TestFlight upload).
4. **Add unified PR CI workflow** running: `npm --prefix cloud/deskbot-cloud run build && npm test`, Voice Gateway `pytest`, host `deskbot_graphics_v2_test` (Release + ASan/UBSan), `deskbot_voice_test` (when fixture available or CI artifact), and `git diff --exit-code cloud/deskbot-cloud/src/dashboard_ui.mjs` drift check.
5. Every release artifact (firmware `.bin`, AAB, IPA, Worker version ID) **must record the exact `release/nemo-unified-rc1` commit SHA and SHA-256**.

---

## 4. Mandatory Release Gates & Wave-1 Graphics V2 Policy

| Gate | Requirement | Wave-1 Required? | Current Status |
| --- | --- | :---: | --- |
| **G1 — Security & Ownership** | CF Access / JWT verified, admin vs user RBAC, `0012` transfer-wipe trigger verified, `review_required` blocked client+server, zero secrets in git/logs. | **YES** | `PARTIAL` (host/unit PASS; live staging CF Access check pending) |
| **G2 — Web / App / Studio E2E** | Login, device bind, Studio Device Connection, Voice P4.2 Customize UI, offline/409/reconnect handling, `dashboard_ui.mjs` rebuilt & clean. | **YES** | `PARTIAL` (PR #1 open, PR #2 WIP, staging E2E pending) |
| **G3 — Voice Mic / Speaker / Fallback** | Real DB-001 mic capture, speaker playback, barge-in/abort, latency, and **XiaoZhi fallback** when Gateway is down/unreachable on isolated staging. | **YES** | `HOLD` (mock loopback only; waiting for staging) |
| **G4 — `Library50` Regression** | `50/50` timelines, `88` voices, PCM cache `10,192,052 B`, CRC/missing guard, voice preemption intact. | **YES** | **PASS (host)**; physical re-spot-check on RC1 pending |
| **G5 — Real-Phone Native Smoke** | Signed Android APK/AAB on real device + signed iOS TestFlight IPA on real iPhone (login, WS reconnect, audio, Customize UI). | **YES** | `NOT_RUN` (signing secrets missing) |
| **G6 — Independent Rollback Drills** | Executed & timed: FW `ota_1 → ota_0`/Rev.12.1, Cloud Worker rollback + D1 backup restore drill on staging, Gateway revert, App previous version check. | **YES** | `PARTIAL` (FW rollback verified in U3.2/U3.3; Cloud/D1/GW/App drills pending) |
| **G7 — Closed Pilot (3–5 Users)** | ≥7 days real home Wi-Fi usage, zero crash/WDT, zero data-ownership leak, feedback triage complete, `V2=OFF`. | **YES** (before prod) | `NOT_RUN` |
| **G8 — Graphics V2 Allowlist Gate** | (1) U2.3.2 `2.2–2.7×` slowdown diagnostic resolved, (2) `30m soak >= 300 tr` PASS, (3) `12 FPS` (`>=11.8`, `p95<=95ms`, `0 und`), (4) `FFT drops=0` w/ Jukebox, (5) physical AMOLED/speaker/servo/alarm sign-off, (6) 80 props/34 anims reviewed. | **NO for Wave-1** *(required before V2 ON)* | **`FAIL / HOLD`** (`V2` stays strictly **`OFF`**) |

> **Hard Rule:** Wave-1 production ships with **Graphics V2 strictly `OFF`**. Never bypass G8 or lower `psram_reserve_kib_min` (`160 KiB`), `dma_headroom_bytes_min` (`4 KiB`), or ROM CRC32 to declare V2 ready.

---

## 5. Phased Rollout, Independent Rollback, RACI & Estimates

### 5.1 Dependency & Parallelism Map

```mermaid
flowchart LR
  M0["M0: PR #0 Freeze U2.3 (0.5d)"] --> M1["M1: PR #1 Voice P4.2 (0.5d)"]
  M1 --> M2["M2: PR #2 Studio Device Conn (1.5d)"]
  M0 --> P_CI["PR #3: env.staging + CI/Signing (2-3d)"]
  M2 --> M3["M3: PR #4 RC1 + Staging E2E (2d)"]
  P_CI --> M3
  M3 --> M4["M4: DB-001 Internal + Voice/Fallback (2d)"]
  M4 --> M5["M5: Pilot 3-5 Users (7d cal / 2d eff)"]
  M5 --> M6["M6: Prod 10-25-50-100% V2=OFF (5d cal)"]
  M4 -. "separate backlog" .-> G8["V2 Diagnostic + G8 Allowlist Beta"]
```

### 5.2 Rollout Waves & Stop Criteria

| Wave | Scope & Audience | Feature Flags | Min Dwell | Stop / Rollback Triggers | Gate Owner |
| --- | --- | --- | --- | --- | --- |
| **W0 — Staging** | Isolated `env.staging` + synthetic devices | `V2=OFF`, `NEMO_PROVIDER=mock` (then gated `gemini` test) | 48h | Any 5xx > 1%, migration/ownership error, CI red, secret leak | Eng Lead / Cloud |
| **W1 — Internal** | DB-001 + internal team units (1–2 robots) | `V2=OFF`, `FLEET_ENV=internal`, `gemini` allowlisted | 72h | Any panic/WDT, `dma_min < 4 KiB`, `psram_lg < 160 KiB`, XiaoZhi fallback fail | Embedded + Voice |
| **W2 — Pilot** | 3–5 opted-in users (real Wi-Fi/homes) | `V2=OFF`, `FLEET_ENV=pilot`, `NEMO_DEVICE_ALLOWLIST` | 7 days | ≥1 unexplained reboot, ≥1 ownership bug, audio dropout > 2%, negative UX blocker | Bro (Product) |
| **W3 — Production** | `10% → 25% → 50% → 100%` | `V2=OFF` (all tiers); V2 allowlist remains empty | 48h per step | HTTP 5xx > 1%, crash-free < 99.5%, WS error > 2%, billing anomaly > 150% budget | Bro + On-call |

### 5.3 Independent Rollback Matrix

| Component | Rollback Action | Target / Evidence | Est. RTO |
| --- | --- | --- | --- |
| **Firmware (`ota_1`)** | Switch back to `ota_0` via `otatool.py` (or flash U2.3 `80f2e3ff…` / Rev.12.1 `cb0640ca…` read-back verified). Never touch `ota_0`/NVS/`Library50`. | `xiaozhi_u2_3_80f2e3ff.bin` / `ota1_rev12_1_cb0640ca.bin` | ~5 min (USB) / OTA pause immediate |
| **Cloud Worker** | `wrangler rollback` to previous known-good deployment ID; leave additive D1 tables untouched. | Previous Worker Version ID | ~2 min |
| **D1 Database** | Restore only on confirmed data corruption from pre-migration `wrangler d1 export` snapshot; otherwise forward-fix. | `backup_pre_0012.sql` | ~10–15 min |
| **Voice Gateway** | Flip `NEMO_PROVIDER=mock` or stop/revert container; devices fall back automatically to XiaoZhi path (verified in G3). | Previous Gateway image tag | ~2 min |
| **Mobile App** | Halt Play/TestFlight phased rollout; users stay on prior version; force-update flag stays OFF unless security-critical. | Prior store build SHA | Immediate halt |
| **Graphics V2** | Keep `graphics_v2_enabled=false` & `default_runtime_v2='OFF'`; clear allowlist. | Cloud flag / RPC | < 1 min |

### 5.4 Effort Estimate & RACI (Total ~8.5–9.5 Person-Days + Calendar Dwell)

| Workstream | Effort (Person-Days) | Can Run Parallel With | Responsible (R) | Approver (A) |
| --- | :---: | --- | --- | --- |
| PR #0 Baseline Freeze | 0.5 pd | — | Embedded Agent | Bro |
| PR #1 Voice P4.2 Reconcile & Merge | 0.5 pd | PR #3 | Voice Agent | Bro |
| PR #2 Studio Device Connection | 1.5 pd | PR #3 | Cloud/Studio Agent | Bro |
| PR #3 `env.staging`, CI & Signing | 2.0–3.0 pd | PR #1, PR #2 | DevOps / Cloud Agent | Bro |
| PR #4 RC1 + Staging E2E + Rollback Drills | 2.0 pd | — | QA / Integration Agent | Bro |
| DB-001 Internal Acceptance (Voice/Fallback/`Library50`) | 2.0 pd | — | Embedded + Voice (locked) | Bro |
| Pilot Support (7d cal) & Prod Rollout (5d cal) | ~2.0 pd active | — | On-call / Bro | Bro |

### 5.5 Explicit Blockers Requiring Bro's Approval

1. **Cloudflare `env.staging` provisioning** (new D1 ID, R2 bucket, DNS domains, Access app, staging secrets).
2. **Android release keystore & Apple signing / TestFlight credentials** in GitHub Secrets.
3. **Reconciling local Voice worktree `8d72` (`2083415`) vs GitHub PR #1 (`09a69b0d`)** before merging PR #1.
4. **Completing & pushing Studio Device Connection WIP** (`feat/nemo-studio-device-connection`) as PR #2.
5. **Budget approval & spend cap** for live Gemini staging/pilot tests (`NEMO_LIVE_CONFIRM=YES`).
6. **Hardware bench window confirmation** (USB/power state, mic/speaker observer, exclusive lock) for G3 Voice + XiaoZhi fallback physical test.
7. **Formal Go/No-Go sign-off** before cutting `release/nemo-unified-rc1`, merging `main`, deploying prod, or pushing OTA fleet.

---

## 6. Achieved vs Remaining, `GO / HOLD` Checklist & Milestone Prompts

### 6.1 Achieved vs Remaining

| Area | Achieved (Verified) | Remaining (Not Yet Done) |
| --- | --- | --- |
| Firmware U2.3 Baseline | Frozen at `f88adec` (`80f2e3ff…`), running clean on DB-001 (`V2=OFF`), detached host build + `Library50` PASS | PR #0 revert of 4 experimental C++ files on `integration/nemo-voice-graphics-v2` |
| Experimental Backlog | `origin/backlog/v2-psram-slab-exp` pushed at `8bce3be` (no force-push); U2.3.1/U2.3.2 & `u3_bench_eval.py` preserved | Future standalone diagnostic trace for U2.3.2 `2.2–2.7×` slowdown |
| Cloud / D1 / DO | `0001..0012` additive migrations, `0012` transfer-wipe trigger + `OFF` default, `151/151` tests (U2.3 run) | `env.staging`, secrets split, live backup/restore drill, PR #2 Studio Device Conn |
| Mobile App | Flutter `42/42` tests, CI unsigned builds green on `feat/nemo-graphics-v2` (`6aa2086`) | PR #1 merge, CI triggers for `integration/**`+`release/**`, Android/iOS signing, real-phone smoke |
| Voice Gateway | Unit tests (`41` OK / `9` skipped w/o native DSP), `.env.example` pacing/limits documented | Staging deployment, native DSP build/test, real DB-001 mic/speaker & XiaoZhi fallback (G3) |
| Graphics V2 Runtime | 100 props / 40 anims / 80 Foley assets built; 6 approved scenes NGP1 valid; `open_layer` leak fixed | **G8 HOLD**: U2.3.2 perf paradox, `12 FPS` pacing (`112–120ms` vs `<=95ms`), `30m soak`, physical QA, 80 props/34 anims user review |

### 6.2 Wave-1 `GO / HOLD` Checklist

- [x] Firmware U2.3 (`f88adec`, `80f2e3ff…`) verified on disk & running clean on DB-001 (`V2=OFF`, `Bench Mode=OFF`, locks released).
- [x] U2.3.1/U2.3.2 experimental work isolated on `origin/backlog/v2-psram-slab-exp` (`8bce3be`, no force-push).
- [x] Detached `f88adec` host Release build (`deskbot_graphics_v2_test` + `deskbot_voice_test`) PASS.
- [ ] PR #0 merged (4 C++ files reverted to `f88adec`).
- [ ] PR #1 (Voice P4.2) reconciled & merged cleanly.
- [ ] PR #2 (Studio Device Connection) rebased, rebuilt (`dashboard_ui.mjs`), tested & merged.
- [ ] PR #3 (`env.staging`, CI triggers, PR test gates, Android/iOS signing secrets) green.
- [ ] G1–G6 PASS on `release/nemo-unified-rc1` (incl. real DB-001 Voice + XiaoZhi fallback & rollback drills).
- [ ] G7 Closed Pilot (3–5 users, 7 days, `V2=OFF`) PASS.
- [ ] Bro approval for `main` merge, production deploy, and OTA rollout.

### 6.3 Copy-Paste Milestone Prompts (M0–M6)

- **M0 — PR #0 Baseline Freeze:**
  > Thực hiện M0 theo `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md` trên `integration/nemo-voice-graphics-v2`. Tạo branch `chore/freeze-u23-baseline`, revert đúng 4 file `components/deskbot_scenarios/{include,src}/deskbot_{graphics_v2_compositor,nga1_streamer}.{h,cpp}` (và hook test U2.3.1/2 tương ứng trong `deskbot_graphics_v2_test.cpp`) về `f88adec`. Giữ nguyên `u3_bench_eval.py`, tests và toàn bộ report. Chạy Release + ASan/UBSan `deskbot_graphics_v2_test`, `Library50`, verify `firmware/` 0 diff và build ESP-IDF v6.0.2 xác nhận khớp U2.3. Không flash DB-001, không merge `main`, không force-push.

- **M1 — Reconcile & Merge PR #1 (Voice Studio P4.2):**
  > Thực hiện M1 theo `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md`. Đối chiếu local worktree `8d72` (`2083415`) với GitHub PR #1 (`codex/nemo-voice-studio-p42-review` @ `09a69b0d`). Không mất thay đổi. Chạy `flutter analyze` + `flutter test` trên kết quả merge với `integration/nemo-voice-graphics-v2`. Báo diff và chờ xác nhận trước khi merge PR #1; giữ `V2=OFF`, không chạm DB-001.

- **M2 — PR #2 Studio Device Connection:**
  > Thực hiện M2 theo `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md`. Từ `/Users/dangminhtam/.codex/worktrees/nemo-studio-device-connection`, rebase WIP (`nemo_api.mjs`, `worker.mjs`, `studio_devices.mjs`) lên `integration/nemo-voice-graphics-v2` sau PR #1. Regenerate `dashboard_ui.mjs` bằng `npm --prefix cloud/deskbot-cloud run build` nếu sửa UI, chạy `npm test` + owner-scope/security test. Không đụng production D1/R2/DO.

- **M3 — PR #3 Isolated Staging, CI & Signing:**
  > Thực hiện M3 theo `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md`. Thêm `env.staging` cô lập vào `cloud/deskbot-cloud/wrangler.jsonc` (D1/R2/DO/domain/CF Access riêng, zero prod data), mở rộng triggers `integration/**` và `release/**` trong `.github/workflows/build-nemo-{android,ios}.yml`, thêm PR CI cho Cloud/Gateway/native tests và wiring Android/iOS signing qua GitHub Secrets (không commit secret). Verify `wrangler deploy --dry-run --env staging` và gửi danh sách secrets Bro cần nạp.

- **M4 — Cut `release/nemo-unified-rc1` & Staging E2E + Rollback Drills:**
  > Thực hiện M4 theo `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md`. Tạo `release/nemo-unified-rc1` từ HEAD đã duyệt, tag SHA, deploy lên `env.staging`, apply additive migrations `0001..0012` (backup `wrangler d1 export` trước), chạy G1/G2 E2E, G4 `Library50`, G5 real-phone smoke (nếu signing sẵn sàng) và G6 rollback drills (Worker, D1 restore, Gateway, V2 flag). Giữ `V2=OFF`, chưa deploy prod.

- **M5 — DB-001 Internal Voice / XiaoZhi Fallback Acceptance (Exclusive Lock):**
  > Thực hiện M5 theo `docs/graphics/Nemo_Unified_Production_Release_Plan_v1_0.md`. Kiểm tra khóa DB-001 độc quyền và xác nhận nguồn từ Bro. Giữ `ota_1 = U2.3 (80f2e3ff)`, `V2=OFF`. Chạy G3 (mic/loa thật, latency, barge-in, **XiaoZhi fallback** khi Gateway down trên staging tách biệt), spot-check `Library50` và `72h` internal soak. Redact log mạng, nhả lock và xuất báo cáo `GO/HOLD` cho Pilot 3–5 người.

- **M6 — Backlog Diagnostic: U2.3.2 `2.2×–2.7×` Slowdown (Separate from Wave-1):**
  > Thực hiện M6 (tách riêng khỏi Wave-1 production!) từ `origin/backlog/v2-psram-slab-exp` (`8bce3be`). Chạy diagnostic A/B trace giữa `U2.3` và `U2.3.2` (Core-0 load, CPU clock, Wi-Fi PM, Jukebox track, stack VA/cache alignment) để giải thích tại sao `read/dec/crc` đều chậm `2.2–2.7×` trong U3.3 dù PSRAM split đã hết. Không đụng `release/nemo-unified-rc1`, giữ production `V2=OFF` cho đến khi G8 PASS hoàn toàn.
