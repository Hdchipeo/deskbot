# M3 — Staging Isolation, Secrets Inventory & Mobile Signing Runbook

- **Status:** `READY_FOR_REVIEW · PROVISIONING / DNS / ACCESS / DEPLOY / SIGNING = HOLD (awaiting Bro approval)`
- **Branch:** `chore/staging-and-ci` (merge **after** PR #2 / M2)
- **Zero-Secret Rule:** This document lists **names only** — never commit values, `.env`, `.jks`, `.keystore`, `key.properties`, `.p12`, or `.mobileprovision`.

---

## 1. Secrets & Configuration Inventory (**Names Only**)

### 1.1 Cloudflare Worker (`env.staging` — `deskbot-cloud-staging`)

| Name | Type | Staging Requirement |
| --- | --- | --- |
| `NEMO_DB` | D1 Binding | Dedicated DB `deskbot-nemo-db-staging` (new ID — never `fd21b724-b1cb-4e33-a185-24a67219f462`) |
| `SD_STAGING` | R2 Binding | Dedicated bucket `deskbot-sd-staging-stg` |
| `VOICE_STUDIO_PREVIEWS` | R2 Binding | Dedicated bucket `deskbot-voice-previews-stg` |
| `DESKBOT_DO` | Durable Object | Isolated `DeskbotSessionDO` namespace scoped to `deskbot-cloud-staging` |
| `AI` | Workers AI Binding | Enabled on staging Worker (monitor billing alerts) |
| `ASSETS` | Static Assets | Inherited/bundled `./public` per deploy |
| `FLEET_ENV` | Var | `"staging"` |
| `CF_ACCESS_AUD` | Var | Dedicated staging Cloudflare Access app AUD (placeholder until approved) |
| `CF_ACCESS_TEAM_DOMAIN` | Var | `cold-hall-c217.cloudflareaccess.com` (separate Access app policy) |
| `VOICE_STUDIO_PREVIEW_URL` | Var | `https://staging-voice.chotdiy.store` |
| `MCP_HUB_BASE_URL` | Var | `https://staging-mcp.chotdiy.store` |
| `FLEET_APPROVAL` | Secret (optional) | Separate 64-hex token for staging enrollment tests only |
| `DASHBOARD_ADMIN_KEY` | Secret | Random staging-only key (never reuse prod) |
| `GOOGLE_CLIENT_ID` | Secret | Separate staging OAuth client or disabled |
| `GOOGLE_CLIENT_SECRET` | Secret | Separate staging OAuth secret or disabled |
| `MCP_HUB_API_KEY` | Secret | Staging-only key (or unset) |
| `NEMO_JWT_SECRET` | Secret | Random staging-only signing key (min 32 bytes) |
| `VOICE_GATEWAY_SHARED_SECRET` | Secret | Random staging-only secret matching staging Gateway (min 24 chars) |

### 1.2 Voice Gateway (Staging Instance — Template: `services/nemo-voice-gateway/.env.staging.example`)

- Secrets: `NEMO_TOKEN`, `GEMINI_API_KEY` *(only when `NEMO_PROVIDER=gemini` + `NEMO_LIVE_CONFIRM=YES` are explicitly approved)*
- Config: `NEMO_PROVIDER` (`mock` default), `NEMO_HOST` (`127.0.0.1`), `NEMO_PORT` (`18080`), `NEMO_DEVICE_ALLOWLIST` (`stg-bot-01,stg-bot-02`), `NEMO_GEMINI_MODEL`, `NEMO_GEMINI_VOICE`, `NEMO_LANGUAGE`, `NEMO_MAX_SECONDS` (`120`), `NEMO_IDLE_SECONDS` (`30`), `NEMO_MAX_CONCURRENT_SESSIONS` (`5`), `NEMO_PACING`, `NEMO_PACING_BURST_FRAMES`, `NEMO_TTS_START_LEAD_MS`, `NEMO_PREROLL_MAX_FRAMES`, `NEMO_ABORT_CLOSES_SESSION`, `NEMO_MOCK_AUTO_TRIGGER_FRAMES`, `NEMO_DSP_WORKER`, `NEMO_DSP_DEVICES`, `NEMO_GEMINI_PERSONA`, `OPUS_LIB`

### 1.3 GitHub Actions Trusted Environments (Zero Secrets on Untrusted PRs)

- **`release-android`:** `ANDROID_KEYSTORE_B64`, `ANDROID_KEY_ALIAS`, `ANDROID_STORE_PASSWORD`, `ANDROID_KEY_PASSWORD`
- **`release-ios`:** `IOS_CERT_P12_B64`, `IOS_CERT_PASSWORD`, `IOS_PROVISIONING_PROFILE_B64`, `IOS_EXPORT_OPTIONS_PLIST_B64`
- **`deploy-staging` *(future M4 after approval)*:** `CLOUDFLARE_API_TOKEN` (least privilege: staging Worker/D1/R2 only), `CLOUDFLARE_ACCOUNT_ID`

---

## 2. Provisioning & Synthetic Fixture Spec (Strictly Post-Approval)

1. Verify `wrangler` auth & target account (`whoami`).
2. Create isolated resources (NO prod data copy):
   - D1: `deskbot-nemo-db-staging` → update `database_id` in `wrangler.jsonc` `env.staging`
   - R2: `deskbot-sd-staging-stg` & `deskbot-voice-previews-stg` (set 30-day lifecycle expiry on staging objects)
   - CF Access app covering `staging-deskbot.chotdiy.store` → update `CF_ACCESS_AUD`
   - Verify DNS/custom domains: `staging-deskbot.chotdiy.store`, `staging-api.chotdiy.store`, `staging-nemo.chotdiy.store`
3. Run strict validator:
   - `node cloud/deskbot-cloud/scripts/validate_staging_config.mjs --strict-provisioned`
4. Apply additive migrations `0001..0012` to staging D1 after export backup:
   - `npx wrangler d1 migrations apply deskbot-nemo-db-staging --env staging --remote`
5. Seed **synthetic fixtures only** (never copy prod DB):
   - Owners: `stg-owner-a@example.test`, `stg-owner-b@example.test`
   - Robots: `stg-bot-01` (owned by A), `stg-bot-02` (owned by B)
   - Default `graphics_v2_staging_state.default_runtime_v2 = 'OFF'`

---

## 3. Health Checks, Redacted Telemetry & App Limits vs Billing Alerts

- **Health checks:**
  - Cloud Worker: `GET https://staging-api.chotdiy.store/health` → expect `ok: true`, `storage: "r2"`, `cf_access_configured: true`.
  - Voice Gateway: `GET http://127.0.0.1:18080/healthz` → expect `provider: "mock"` (until approved Live test).
- **Redacted logging rules:** Never log `NEMO_TOKEN`, `GEMINI_API_KEY`, `X-Device-Secret`, JWTs, cookies, Wi-Fi SSID/BSSID, or raw LAN IPs in reports/artifacts.
- **Application Usage Limits vs Provider Hard Caps (Important Distinction):**
  - **Enforced in our app/Gateway:** `NEMO_MAX_SECONDS=120`, `NEMO_IDLE_SECONDS=30`, `NEMO_MAX_CONCURRENT_SESSIONS=5`, `NEMO_DEVICE_ALLOWLIST`, D1 `default_device_daily_minutes=30`, `fleet_daily_minutes=120`, kill switch.
  - **Provider billing alerts (NOT proven hard caps):** Cloudflare Workers/D1/R2/DO/AI and Google Gemini billing alerts notify on threshold spend; they do **not** guarantee instant hard cut-off unless explicitly verified in the provider console. Treat app limits as the primary runaway guardrail.

---

## 4. Mobile Signing Plan & Reality Check

### 4.1 Android (`store.chotdiy.nemo.nemo_app`)
- `app/nemo_app/android/app/build.gradle.kts` now loads `android/key.properties` when present and cleanly falls back to `signingConfig = null` when absent (unsigned compile gate never breaks).
- **Never ship debug loopback APKs to pilot users.**
- **For pilot/prod:** generate a dedicated upload keystore off-repo, store backup in password manager, populate GitHub Environment `release-android` secrets, trigger `build-nemo-android.yml` (`workflow_dispatch`, `signed_release=true`, staging/prod `--dart-define` URLs), verify `android-signed-provenance.json` SHA matches RC commit.

### 4.2 iOS (`store.chotdiy.nemo.nemoApp`)
- **Verified local reality check:** `security find-identity -v -p codesigning` returned **`0 valid identities found`**; `project.pbxproj` has **no `DEVELOPMENT_TEAM`**.
- **Options (require Bro decision — do NOT self-enroll or purchase):**
  1. **Apple Developer Program (recommended for TestFlight/App Store):** upload `.p12`, provisioning profile & `ExportOptions.plist` to GitHub Environment `release-ios` to enable `build-ios-signed`.
  2. **Personal-device internal signed test (no TestFlight):** Xcode automatic signing on Mac mini onto explicitly registered physical iPhones (limited device count/7-day expiry for free team; **not** equivalent to TestFlight/App Store).
  3. **PWA / Flutter Web fallback:** users install `staging-nemo.chotdiy.store` / `nemo.chotdiy.store` to Home Screen via Safari (zero native signing required, **does not satisfy G5 native iOS**).
- **Gate status:** **G5 native iOS remains `HOLD`** until real-phone signed install is executed and verified.

---

## 5. Post-M2 Coordination Checklist (Files Owned by PR #2 — Untouched in M3)

M3 deliberately did **not** edit any of PR #2's 13 files. After **PR #2 (M2)** merges into `integration/nemo-voice-graphics-v2`, apply this small follow-up hardening patch:

1. `cloud/deskbot-cloud/src/worker.mjs`:
   - Make `nemo.chotdiy.store` redirect check also handle `staging-nemo.chotdiy.store` (`url.hostname === "nemo.chotdiy.store" || url.hostname === "staging-nemo.chotdiy.store"`).
   - Expose `env: env.FLEET_ENV || "production"` on `GET /health` (no secrets).
2. `cloud/deskbot-cloud/src/nemo_api.mjs`:
   - Ensure CORS allowlist includes `https://staging-deskbot.chotdiy.store`, `https://staging-nemo.chotdiy.store`, `https://staging-api.chotdiy.store` **only when `env.FLEET_ENV === "staging"`** (never widen prod CORS).
3. `cloud/deskbot-cloud/src/nemo_voice_api.mjs`:
   - Default `public_ws_url` / preview origin should read `env.VOICE_STUDIO_PREVIEW_URL` on staging (fail closed if unset on staging instead of falling back to `https://voice.chotdiy.store`).
4. Rebuild `cloud/deskbot-cloud/src/dashboard_ui.mjs` via `npm --prefix cloud/deskbot-cloud run build` if any `public/*` file changes.
