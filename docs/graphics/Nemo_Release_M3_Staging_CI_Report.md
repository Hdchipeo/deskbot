# Nemo Release M3 — Staging Isolation, CI & Signing Readiness Report

- **Milestone:** `M3` — Isolated staging config, dry-run validators, unified CI & signing scaffolding (Wave 1)
- **Date:** 2026-12-27
- **Branch:** `chore/staging-and-ci` (from `origin/integration/nemo-voice-graphics-v2` @ `9787e79b0574746c2658eb94f7e90f606ad4d630`)
- **Code Commit:** `08e3a5d5f4e042eb7d149ed514a007dbfbc4965b` (`11 files changed, 1130 insertions(+), 23 deletions(-)`)
- **Pull Request:** [PR #4 — M3: Isolated staging config, dry-run validators, unified CI & signing scaffolding](https://github.com/Hdchipeo/deskbot/pull/4) (`OPEN` — **MUST MERGE AFTER [PR #2](https://github.com/Hdchipeo/deskbot/pull/2) / M2**)
- **Runbook (Names-Only Secrets, Signing & Post-M2 Coordination):** `docs/release/M3_Staging_Secrets_And_Signing_Runbook.md`
- **PR #2 Overlap:** **`ZERO`** (`overlap=[]` vs all 13 files in PR #2 `feat/nemo-studio-device-connection` @ `a596a7a6…`)
- **Firmware / DB-001 / Paid Provisioning:** **Untouched** (`git diff f88adec -- firmware components sim` = `0 B`, `V2=OFF`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, zero Cloudflare API/DNS/Access/deploy/Gemini calls).
- **Decision:** **M3 Local Prep / Dry-Run = `PASS`** · **PR #4 = `OPEN` (merge AFTER PR #2)** · **Live Staging Provisioning / Signing / M4 RC1 = `HOLD` (awaiting Bro approvals in §4)**.

---

## 1. Files Changed (`08e3a5d` — Zero Overlap with PR #2)

| File | Action | Purpose |
| --- | --- | --- |
| `cloud/deskbot-cloud/wrangler.jsonc` | Modified | Added isolated `env.staging` (`deskbot-cloud-staging`, staging hostnames/D1/R2/DO/Access placeholder, `observability.logs`+`traces=true`); top-level prod untouched & strict `JSON.parse()` clean |
| `services/nemo-voice-gateway/.env.staging.example` | Added *(tracked template)* | Isolated staging Gateway template (`NEMO_PROVIDER=mock`, `127.0.0.1:18080`, `stg-bot-01,stg-bot-02`, bounded limits `120s/30s/5`) |
| `cloud/deskbot-cloud/scripts/validate_staging_config.mjs` | Added | Checks Worker/D1/R2/DO/routes/`CF_ACCESS_AUD`/`0001..0012` (`default_runtime_v2='OFF'` + transfer-wipe trigger)/Gateway mock defaults; `--strict-provisioned` fails closed on placeholders |
| `cloud/deskbot-cloud/scripts/staging_rollback_drill.mjs` | Added | Safe dry-run rollback drill planner; hard-refuses any production identifier |
| `cloud/deskbot-cloud/tests/staging-isolation.test.mjs` | Added | 4 unit tests (dry-run PASS, strict placeholder fail-closed, prod collision rejection, rollback guard) |
| `app/nemo_app/lib/core/config/app_config.dart` | Modified | Added `staging-nemo.chotdiy.store` & `staging-api.chotdiy.store` to `_useSameOriginWeb` |
| `app/nemo_app/android/app/build.gradle.kts` | Modified | Optional `android/key.properties` release signing; stays `signingConfig = null` when absent so unsigned compile builds stay green |
| `.github/workflows/ci-unified-gates.yml` | Added | PR + `integration/**` + `release/**` gates (`contents: read`, zero secrets): Cloud build/drift/staging dry-run/tests, Gateway DSP build+unit, native host Release + ASan/UBSan + evaluator, Flutter analyze/test |
| `.github/workflows/build-nemo-android.yml` | Modified | Triggers `main`, `feat/**`, `integration/**`, `release/**`, `workflow_dispatch`; separates unsigned compile + provenance from trusted `release-android` signed job (with `if: always()` wipe) |
| `.github/workflows/build-nemo-ios.yml` | Modified | Triggers `main`, `feat/**`, `integration/**`, `release/**`, `workflow_dispatch`; separates unsigned `--no-codesign` + provenance from trusted `release-ios` signed job (ephemeral keychain + cleanup) |
| `docs/release/M3_Staging_Secrets_And_Signing_Runbook.md` | Added | Names-only secrets inventory, provisioning steps, synthetic fixtures, app-limits vs billing-alerts distinction, Android/iOS signing reality check, post-M2 coordination patch list |

---

## 2. Verification Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Check | Status | Exact Result / Evidence |
| --- | :---: | --- |
| `wrangler.jsonc` strict `JSON.parse()` compatibility | **PASS** | `STRICT_JSON_PARSE_OK` (fixed initial 2 `//` comment lines caught by `nemo_phase0.test.mjs` & `static-assets.test.mjs`) |
| Cloud build & generated `dashboard_ui.mjs` drift | **PASS** | `Synced dashboard_ui.mjs (197006 bytes HTML)`, `DASHBOARD_DRIFT=ZERO` |
| `validate_staging_config.mjs --dry-run` | **PASS** | `ok: true`, `errors: []`, 2 expected pending-approval warnings (`CF_ACCESS_AUD`, sentinel D1 ID) |
| `validate_staging_config.mjs --strict-provisioned` | **PASS** | Failed closed as expected (`STRICT_MODE_FAILED_CLOSED_AS_EXPECTED=OK`) |
| `staging_rollback_drill.mjs --dry-run` | **PASS** | 4-step staging-only dry-run plan; hard-refuses prod identifiers |
| Cloud `npm test` (incl. 4 new staging tests) | **PASS** | **`155/155` pass (`0` fail, `0` skipped, `31.73 s`)** |
| Voice Gateway native DSP build + Python unit tests | **PASS** | `nemo-voice-dsp` built cleanly (Signalsmith); **`41/41 OK` (`0` skipped, `17.06 s`, `gateway_barge_in clean=20/20 mock_stop_p95_ms=2.438`)**; `/tmp/m3_*` cleaned |
| Flutter `analyze --no-fatal-infos` & `flutter test` | **PASS** | **`90 info, 0 warning, 0 error`** · **`43/43` All tests passed!** |
| Workflow YAML validation (all 3 files) | **PASS** | `YAML_OK` for `ci-unified-gates.yml`, `build-nemo-android.yml`, `build-nemo-ios.yml` |
| PR #2 file overlap check | **PASS** | `pr2_count=13 m3_count=10 overlap=[] PR2_OVERLAP=ZERO` |
| `git diff f88adec -- firmware components sim` | **PASS** | **`0 B`** (`V2=OFF` intact) |
| DB-001 / locks / port `8765` | **PASS** | Untouched, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED` |
| `wrangler deploy --dry-run --env staging` | **NOT_RUN** | Local `wrangler` binary not installed in repo (`node_modules/.bin` lacks `wrangler`, offline check skipped installing `wrangler@4.177.0`) |
| Live Cloudflare staging provisioning / DNS / Access | **NOT_RUN (HOLD)** | Forbidden until Bro approves resource creation & cost |
| Signed Android APK/AAB & signed iOS IPA (G5) | **NOT_RUN (HOLD)** | Missing `release-android` / `release-ios` secrets; local Mac mini `security find-identity` = **`0 valid identities found`** |
| GitHub Actions CI run on PR #4 | **PENDING** | Runs automatically on push to `chore/staging-and-ci` |

---

## 3. Post-M2 Coordination (Files Deliberately Left to PR #2)

M3 did **not** touch `worker.mjs`, `nemo_api.mjs`, or `nemo_voice_api.mjs`. After **PR #2 (M2)** merges, apply the 3 small staging-routing adjustments listed in `docs/release/M3_Staging_Secrets_And_Signing_Runbook.md` §5 (`staging-nemo` redirect + `env` field in `/health`, staging-only CORS origins, `VOICE_STUDIO_PREVIEW_URL` on staging).

---

## 4. Blocker List Requiring Bro's Approval

1. **Provisioning `env.staging` trên Cloudflare:** tạo D1 `deskbot-nemo-db-staging` (lấy `database_id` thật thay sentinel `00000000-...`), 2 R2 buckets (`deskbot-sd-staging-stg`, `deskbot-voice-previews-stg`), custom domains (`staging-{deskbot,api,nemo}.chotdiy.store`), Cloudflare Access app (`CF_ACCESS_AUD` thật), và nạp staging secrets (xem Runbook §1.1).
2. **Android signing secrets (`release-android`):** tạo upload keystore ngoài repo & nạp `ANDROID_KEYSTORE_B64`, `ANDROID_KEY_ALIAS`, `ANDROID_STORE_PASSWORD`, `ANDROID_KEY_PASSWORD` vào GitHub Environment `release-android`.
3. **Quyết định iOS signing (G5):** Mac mini hiện có **`0 valid identities found`**, `project.pbxproj` chưa có `DEVELOPMENT_TEAM`. Bro chọn 1 hướng (không tự đăng ký/trả phí): (a) Apple Developer Program cho TestFlight/App Store, (b) ký cá nhân nội bộ (hạn 7 ngày, giới hạn máy), hoặc (c) PWA fallback (không tính PASS cho G5 native iOS).
4. **Duyệt ngân sách & quota alert** cho Cloudflare / live Gemini test trước khi bật `NEMO_LIVE_CONFIRM=YES` trên staging (lưu ý giới hạn trong app `120s/30s/5` **không** đồng nghĩa hard billing cap của nhà cung cấp).
5. **Cài `wrangler` pin version (tùy chọn devDeps)** nếu muốn chạy `wrangler deploy --dry-run --env staging` cục bộ & trong CI.
6. **Thứ tự merge:** review & merge **PR #2 (M2)** trước, sau đó mới merge **PR #4 (M3)**.

---

## 5. Rollback & Next Gate (`GO / HOLD`)

- **Rollback:** PR #4 chưa merge; không có tài nguyên cloud/DNS/DB nào bị sửa đổi.
- **Gates:**
  - **M0 (PR #3):** `PASS / MERGED` · **M1 (PR #1):** `PASS / MERGED`
  - **M2 (PR #2 Studio):** **`GO`** *(merge trước PR #4)*
  - **M3 (PR #4 Staging/CI prep):** **`PASS (local prep)` · `OPEN` (merge sau PR #2)**
  - **Live Staging Provisioning / Signing / M4 RC1 / `main` / Prod / OTA:** **`HOLD`**
