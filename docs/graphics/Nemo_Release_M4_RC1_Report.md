# Nemo Release M4 — Unified RC1 & Isolated Staging Validation Report

- **Release Candidate Branch:** `release/nemo-unified-rc1` (cut from `origin/integration/nemo-voice-graphics-v2` @ `5fcff71bd89cd951749cc23c06ceed6a1905293c`)
- **Date:** 2026-12-27
- **RC1 Manifest:** `docs/release/M4_RC1_Manifest.json`
- **Frozen Firmware Baseline:** **U2.3** (`f88adecae1433fc81dd2160df35f99ab3e656736`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `4,673,968 B`, `git diff f88adec -- firmware components sim` = **`0 B`**, **`V2 = OFF`**)
- **Preserved Backlog:** `origin/backlog/v2-psram-slab-exp` (`8bce3be8b990b1d7865e4d1aab365b10d145ee20`)
- **Live Staging Environment (Isolated — Zero Prod Data, Zero Paid Upgrade):**
  - Studio: **`https://staging-deskbot.chotdiy.store`**
  - API: **`https://staging-api.chotdiy.store`** (`/health` → `env: "staging"`, `storage: "r2"`)
  - Flutter Web PWA (iOS/Android fallback): **`https://staging-nemo.chotdiy.store/app/`** (`/` → `302 /app/`)
  - Worker: `deskbot-cloud-staging` (active version after rollback: **`3c8bb987-0fb0-4922-8334-ace7633014f0`**)
  - D1: `deskbot-nemo-db-staging` (**`0c1d4a47-5ca0-4292-a070-545e8f63672f`**, APAC, migrations **`0001..0012`** applied; prod `fd21b724…` untouched)
  - R2: `deskbot-sd-staging-stg`, `deskbot-voice-previews-stg` (prod `deskbot-sd-staging` untouched)
  - Voice Gateway (local staging daemon): `http://127.0.0.1:18080` (**`mock`** provider, DSP SHA `6a67b51e…`, allowlist `stg-bot-01,stg-bot-02`, zero Gemini Live)
- **CI Links (All `SUCCESS`):**
  - `Nemo Unified CI Gates` (`5fcff71`): [Run `52075178447`](https://github.com/Hdchipeo/deskbot/actions/runs/52075178447) — **`SUCCESS`**
  - `Build Nemo Android APK & AAB` (`0f1f3cb`, unsigned): [Run `52075113018`](https://github.com/Hdchipeo/deskbot/actions/runs/52075113018) — **`SUCCESS`**
  - `Build Nemo iOS IPA` (`0f1f3cb`, unsigned): [Run `52075113034`](https://github.com/Hdchipeo/deskbot/actions/runs/52075113034) — **`SUCCESS`**
- **48h Staging Dwell Daemon:** **`IN_PROGRESS`** (started `2026-12-27T08:37:09Z`, target end **`2026-12-29T08:37:17Z`**, cycle #1 **`PASS`**, `failures_total=0`, `rss_kib=30192`, polling every `300 s`, log: `scenarios/dist/nemo_m4_rc1/dwell_48h_log.jsonl`)
- **DB-001 / Production / Gemini Live / V2:** **ALL Untouched (`V2=OFF`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`)**.
- **Decision:** **Staging Provisioning & Live G1/G2/G6 = `PASS` *(CF Access Dashboard `PARTIAL`)* · G5 Native Signed = `HOLD` · 48h Dwell = `IN_PROGRESS` · M5 DB-001 Internal Prep = `GO (sau khi Bro xác nhận nguồn/khóa & hoàn tất CF Access AUD nếu cần)` · Pilot / Production / `main` / OTA / V2 ON = `HOLD`**.

---

## 1. Live Staging Validation Evidence (G1 / G2 / G6)

Executed via `cloud/deskbot-cloud/scripts/run_m4_staging_validation.mjs` (both pre-rollback **and** post-rollback):

| Check | Gate | Pre-Rollback | Post-Rollback | Detail |
| --- | :---: | :---: | :---: | --- |
| `staging_health_and_env` | G1 | **PASS** (`803 ms`) | **PASS** (`1700 ms`) | `ok: true`, `env: "staging"`, `storage: "r2"`, `cf_access_configured: true` |
| `staging_nemo_pwa_and_redirect` | G1 | **PASS** (`1840 ms`) | **PASS** (`4215 ms`) | `/` → `302 /app/`, `/app/` → `200` Flutter Web PWA (`index.html` SHA `6da1fffc…`, `main.dart.js` SHA `1c6eb5a0…`) |
| `unauth_and_forged_cf_access_rejected` | G1 | **PASS** (`508 ms`) | **PASS** (`1230 ms`) | Unauth `401`, forged `Cf-Access-Jwt-Assertion` `401` |
| `staging_cors_isolation` | G1 | **PASS** (`1108 ms`) | **PASS** (`1939 ms`) | `staging-nemo.chotdiy.store` allowed; `evil.example` denied |
| `seed_owners_claim_and_ownership_isolation` | G1 | **PASS** (`5257 ms`) | **PASS** (`11754 ms`) | Owner A → `[stg-bot-01]`, Owner B → `[stg-bot-02]`, cross-owner `403`, Admin cookie → `[stg-bot-01, stg-bot-02]` |
| `graphics_v2_default_off_and_review_required_blocked` | G1 | **PASS** (`2190 ms`) | **PASS** (`1294 ms`) | `default_runtime_v2 === "OFF"`, cross-owner `403`, owner publish `403` |
| `studio_device_ws_presence_reconnect_and_rpc_ack` | G2 | **PASS** (`7697 ms`) | **PASS** (`7794 ms`) | Device WS `online` → RPC `get_status` exact ACK (`v2_enabled: false`) → close `offline` → reconnect `online` |
| `voice_config_sync_preview_fail_closed_and_mock_gw` | G2 | **PASS** (`5587 ms`) | **PASS** (`6628 ms`) | `5` versioned updates (`vi_general`/`english_practice`), non-trial preview `Aoede` → **`503 preview_unavailable`** (never hits prod), Gateway `/healthz` = `ok` |
| `pilot_client.py` mock WS + barge-in | G2 | **PASS** | — | `v1` stop-to-first-pkt **`49.5 ms`**, `v3` barge-in aborted cleanly, turn 2 **`47.4 ms`** |

### Real G6 Staging Backup & Rollback Drill
- **Pre-drill D1 Export Backup:** `scenarios/dist/nemo_m4_rc1/staging_d1_backup_pre_drill.sql` (`25K`, **`9` synthetic fixture hits**, zero prod data, SHA-256 `1efdefd45159ce720a74978c516702ba6afd3618f153e48a7871e271c557745f`).
- **Rollback Execution:** Deployed `fb0547df-f039-4b0a-a587-9862ba4e9712` (`m4-rc1-rollback-drill-target`), rolled back via `wrangler rollback 3c8bb987-0fb0-4922-8334-ace7633014f0 --env staging` (`m4-g6-rollback-drill`) to **`3c8bb987-0fb0-4922-8334-ace7633014f0`**.
- **RTO Honesty Note:** Script-measured `ROLLBACK_RTO_SEC=2868.09` included waiting on two interactive Wrangler prompts (`--message` confirmation + `Y/n`); actual Cloudflare version switch + `/health` recovery after confirmation completed in **~2–3 seconds**. All 3 staging secrets and all synthetic D1 rows remained intact, and **`8/8` live G1/G2 checks passed post-rollback**.

---

## 2. Gate Matrix (`G1–G8`)

| Gate | Status | Evidence / Blocker |
| --- | :---: | --- |
| **G1 — Security & Ownership** | **PASS *(PARTIAL CF Access)*** | Live `8/8` checks PASS (auth/401/403, CORS, V2 OFF, cross-owner blocked). **Remaining:** `CF_ACCESS_AUD` placeholder (`STAGING_CF_ACCESS_AUD_PENDING_APPROVAL`) pending Zero Trust Access app setup in Cloudflare Dashboard (OAuth token lacks Access API scope). |
| **G2 — Web / Studio / WS / Voice Sync** | **PASS** | Live staging Studio WS, reconnect, RPC ACK, Voice config sync, fail-closed preview, Flutter Web PWA `/app/`, and mock Gateway barge-in all PASS. |
| **G3 — Voice Mic / Speaker / XiaoZhi Fallback** | **HOLD (M5)** | Reserved for M5 DB-001 exclusive bench window (needs physical observer, power confirmation, and staging endpoint/budget approval). |
| **G4 — `Library50` Regression** | **PASS (host)** | `50/50` timelines / `88` voices verified in M0/M3.1 (`10,192,052 B`); physical spot-check in M5. |
| **G5 — Real-Phone Native Signed (Android/iOS)** | **HOLD (`NOT_RUN`)** | Local Mac mini `NO_LOCAL_KEYSTORE` & `0 valid identities found`; GitHub `no secrets found`. Android/iOS **unsigned** compile CI PASS (`52075113018`, `52075113034`). **Staging Flutter Web PWA live** at `/app/` as interim test path (no ADP purchased). |
| **G6 — Backup & Rollback Drill** | **PASS** | Real staging D1 backup (`25K`, SHA `1efdefd4…`) + real `wrangler rollback` (`fb0547df…` → `3c8bb987…`) + `8/8` live G1/G2 re-verified post-rollback. |
| **G7 — Closed Pilot (3–5 Users, ≥7 days)** | **NOT_RUN** | Gated behind G3/G5/48h dwell & Bro approval. |
| **G8 — Graphics V2 Allowlist** | **HOLD (`V2=OFF`)** | Wave-1 keeps V2 strictly `OFF` on firmware & Cloud. |

---

## 3. 48-Hour Background Dwell Monitor (`IN_PROGRESS`)

- **Command:** `python3 scenarios/dist/nemo_m4_rc1/m4_staging_dwell_monitor.py` (daemon `task-6571`)
- **Targets (every `300 s`, `576` cycles = `48 h`):**
  1. `https://staging-api.chotdiy.store/health` → expect `200` + `"staging"`
  2. `https://staging-nemo.chotdiy.store/app/` → expect `200`
  3. `https://staging-deskbot.chotdiy.store/api/studio/devices` → expect `401` (auth gate active)
  4. `http://127.0.0.1:18080/healthz` → expect `200` + `"ok"`
- **Cycle #1 Evidence (`2026-12-27T08:37:09Z`):** `ok: true`, `failures_total: 0`, `rss_kib: 30192`, latencies: `api=1269.1 ms`, `pwa=1487.4 ms`, `auth_gate=403.8 ms`, `gw=1.9 ms`.
- **Target End:** `2026-12-29T08:37:17Z`.

---

## 4. Open Items & `GO / HOLD` Next Gate (M5)

1. **Zero Trust Access app (optional before M5, required before prod parity):** Create Cloudflare Zero Trust Access app for `staging-deskbot.chotdiy.store`, update `CF_ACCESS_AUD` in `wrangler.jsonc`, re-run `validate_staging_config.mjs --strict-provisioned` (must exit `0`), and redeploy staging.
2. **Android keystore secrets (`release-android`):** Provide 4 keystore secrets if internal signed APK is required for M5/pilot; iOS remains on **PWA** (`https://staging-nemo.chotdiy.store/app/`, no ADP purchased).
3. **M5 DB-001 Internal Voice/Fallback Window:** Confirm exclusive DB-001 lock, power state, observer, whether to point DB-001 at staging (with backup/rollback config), and Gemini Live budget alert before enabling `NEMO_LIVE_CONFIRM=YES`.
4. **Next Gate:** **Staging is LIVE & healthy** · **48h dwell running** · **M5 DB-001 = `HOLD` awaiting Bro's bench/budget confirmation** · **`main` / Production / OTA / V2 ON = `HOLD`**.
