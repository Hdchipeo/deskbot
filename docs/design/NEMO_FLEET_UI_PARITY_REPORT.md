# Nemo Fleet-Wide Stable UI Parity Report (v1.1.1 / Worker v78)

- **Date:** 2026-12-30
- **Branch:** `feat/nemo-ui-ux-polish-v1-1-1`
- **Code Commit:** `f8144528d5f9c84a10d51a0f295f4c4c7a50a99f`
- **Live Production Worker:** **`v78`** (`06a83cfe-3f6e-42c9-a30d-8392843f9833`) @ 100%
- **Rollback Pin:** **`v77`** (`a38123bc-b8ef-4886-8fe0-a91a3232a393`)
- **Backup Directory:** `~/.nemo_bench_backups/prod_fleet_parity_20261230/`
- **Baseline Production Flags:** `NEMO_ENGLISH_REPLY_SUGGESTIONS=false`, `NEMO_GRAPHICS_V2_RELEASE=false`, `VOICE_STUDIO_ENABLED="false"`, `GRAPHICS_V2_ENABLED="false"`, `QUICK_START_BETA_ENABLE="true"` (`0` binding diffs vs `v77`)

---

## 1. Root Cause Analysis

1. **Cloud gate hardcoded `deskbot-01`:** `cloud/deskbot-cloud/src/quick_start_beta_gate.mjs` parsed a single `owner:deskbot-01:epoch` allowlist entry (`DB001_DEVICE_ID = "deskbot-01"`). Consequently, `GET /api/v1/devices` omitted `quick_start_enabled: true` for `deskbot-02`, `deskbot-03`, and `deskbot-04`, and `/api/v1/devices/:id/quick-start` returned `404 quick_start_unavailable` for every device except `deskbot-01`.
2. **App coupled presentation to beta permission:** `app/nemo_app/lib/features/dashboard/dashboard_screen.dart` fell back to legacy `StandardDashboardScreen` whenever `!active.quickStartEnabled`, `ownershipVersion == null`, or `quickStartProvider(scope).unavailable == true`.
3. **Separate Voice Studio gate (kept isolated):** `voice_studio_beta_gate.mjs` intentionally gates Voice Studio (`presets`, `/voice-config/studio`) by exact `owner:device:epoch` allowlist (rejects `*` outside staging). Non-Studio devices (such as `DB-004` / `DB-003`) receive `404 voice_studio_unavailable` and fall back to `VoiceAssistantCard` (`/voice-config`). Previously `VoiceAssistantCard` also used hardcoded light-mode colors.

---

## 2. Architecture Changes

### Cloud Worker (`cloud/deskbot-cloud/`)
- Synced live `v77` baseline from `nemo_direct_prod_v1` (`src/nemo_voice_api.mjs`, `src/voice_studio.mjs`, `src/worker.mjs`, `migrations/0015_voice_direct_route.sql`, tests).
- **`src/quick_start_beta_gate.mjs`:** Replaced `deskbot-01` single-grant hardcode with owned-device policy (`isQuickStartEnabled`, `isQuickStartDevice`):
  - Grants Quick Start to any authenticated owned device with valid `device_id`, non-empty `owner_user_id`, and safe integer `ownership_version >= 1` when enabled.
  - Never honors wildcard `"*"` allowlists.
  - Preserves staging isolation (`FLEET_ENV === "staging"` returns `false` unless explicit `QUICK_START_ENABLED="true"`).
  - Keeps optional `QUICK_START_POLICY="beta_allowlist"` rollback escape hatch requiring exact `owner:device:epoch`.
- **`src/nemo_quick_start.mjs`:** Added `hasQuickStartTable()` and `isMissingQuickStartTableError()` guards for pre-`0013` migration compatibility (degrades to `404`/no-op, never HTTP `500`).
- **`src/nemo_api.mjs` & `src/worker.mjs`:** Removed `deskbot-01` coupling in `/api/v1/devices`, `/quick-start`, Durable Object `quickStartDeskbotOnline()` / `notifyQuickStartChanged()` / `quickStartRobotVoice()`, `quick_start_trial` WS RPC, and `/api/internal/voice-gateway/transcript`, while enforcing live DB `owner_user_id` + `ownership_version` epoch checks on every request/frame.
- **`src/voice_studio_beta_gate.mjs`:** **Unchanged.** Zero expansion of Studio allowlist, Nemo Voice force-enablement, or provider quota.

### Flutter App (`app/nemo_app/`)
- **`lib/features/dashboard/dashboard_screen.dart`:** Removed all fallbacks to `StandardDashboardScreen`. Every state (owned, no-device, missing flag, `404`/`403`, offline) renders the v1.1.1 Overview (`NemoHomeHeroCard` + `QuickStartSection`).
- **`lib/features/quick_start/quick_start_section.dart`:** Added truthful read-only guidance mode (`Hướng dẫn` badge + `Xem hướng dẫn` CTA, zero fake `0/5` counts or error banners) when `scope == null || state?.unavailable == true`. Kept 3D CAD interaction illustrations visible on all gesture steps (including legacy `.17/.18` firmware with `profile == null`), while strictly gating live `"Thử ngay"` RPC on `!readOnlyGuide && progress?.deskbot == true && gesture == voice && online`. On revocation/transfer transition (`unavailable`), cancels active trials and closes the live sheet while staying on v1.1.1 Overview.
- **`lib/features/customize/voice_assistant_card.dart`:** Migrated hardcoded light-mode colors to semantic `context.nemoColors` tokens for Light/Dark Mode parity while preserving existing `xiaozhi` / `nemo_pilot` controls and `/voice-config` semantics.

---

## 3. Automated Test Evidence

- **Cloud (`node --test tests/*.test.mjs`):** **183/183 PASS** (176 unchanged regression tests + 7/7 updated `tests/nemo_quick_start.test.mjs`).
  - Covers owned-device fleet parity (`deskbot-01`, `deskbot-04`, `deskbot-03`), unclaimed denial (`deskbot-02`), cross-owner `404`, owner-transfer epoch invalidation & clearing, legacy `.17/.18` firmware telemetry, pre-`0013` migration compatibility, `QUICK_START_POLICY="beta_allowlist"`, staging isolation, and Voice Studio wildcard rejection + `deskbot-04` `404` on `/voice-config/studio` / `200` on `/voice-config`.
- **Flutter (`flutter test`):** **126/126 PASS** (including new `test/fleet_ui_parity_test.dart`, updated `test/quick_start_test.dart`, and updated `test/shell_navigation_test.dart`).
  - Covers no fallback to `StandardDashboardScreen`, `DB-004` `404`/`403`, `DB-002` empty-device state, `DB-003` legacy `.18` (`profile: null`), `DB-001 ↔ DB-004` switching, offline mode, Dark Mode `VoiceStudioPanel 404 → VoiceAssistantCard` fallback preserving `xiaozhi`, and production flags OFF.

---

## 4. Per-Device Verification Matrix

| Device | D1 Ownership / Firmware (Read-Only) | Quick Start / Studio Eligibility | Live Verification | Fixture Verification | Remaining `NOT_RUN` |
| --- | --- | --- | --- | --- | --- |
| **`DB-001`** (`deskbot-01`) | Owned (`owner:2a2b73da`, epoch `1`), FW `2.6.0-nemo.30`, `nemo_pilot` (`Zephyr`, v95, `has_override=1`), `nemo_quick_start` (`wifi=1, conv=1, voice=1, explored=0`) | Quick Start: **Enabled** · Voice Studio: **Allowlisted** | Worker `v78` live hashes & `/health` **PASS** · Browser smoke **PENDING LOGIN** (`https://nemo.chotdiy.store/app/#/login`) | **PASS** (Cloud + Flutter) | Authenticated Chrome smoke after owner signs in; physical phone install; Safari automation |
| **`DB-002`** (`deskbot-02`) | **UNCLAIMED** (epoch `3`), FW `2.6.0-nemo.17`, no voice/QS rows | Quick Start: **Denied (unclaimed)** · Voice Studio: **Not allowlisted** | Read-only D1 confirmed unclaimed (never claimed) | **PASS** (404 denied in Cloud; v1.1.1 no-device/setup UI in Flutter) | Pairing/live test (`NOT_RUN` by policy — never claim unclaimed device) |
| **`DB-003`** (`deskbot-03`) | Customer-owned (`owner:b69e4bbe`, epoch `3`), FW `2.6.0-nemo.18`, default voice, no QS row | Quick Start: **Owned-device eligible** (`.18` read-only 3D guide; live trial gated off) · Voice Studio: **Not allowlisted** | Read-only D1 confirmed intact (never impersonated/mutated) | **PASS** (200 QS + `profile: null` on `.18` telemetry; trial rejected; v1.1.1 read-only 3D UI in Flutter) | Customer live login (`NOT_RUN` by privacy policy) |
| **`DB-004`** (`deskbot-04`, `"Nemo 4"`) | Customer-owned (`owner:c0c2d765`, epoch `3`), FW `2.6.0-nemo.30`, `nemo_pilot` (`voice=""`, v5, `has_override=0`), no QS row | Quick Start: **Owned-device eligible** · Voice Studio: **Not allowlisted** (`VoiceAssistantCard` fallback) | Read-only D1 confirmed intact (never impersonated/mutated) | **PASS** (200 QS, 404 Studio, 200 `/voice-config`; v1.1.1 Overview on 200/404/403/offline + Dark Mode `VoiceAssistantCard`) | Customer live login (`NOT_RUN` by privacy policy) |

---

## 5. Production Web Deployment (`v78`) & Rollback

- **Deployment:** `deskbot-cloud` version **`06a83cfe-3f6e-42c9-a30d-8392843f9833`** (`v78`) @ **100%**
- **Binding safety check:** Initial upload candidate `f9829e11-3aa8-4f7e-8637-97aa78e10762` was rejected because `wrangler.jsonc` overrode `QUICK_START_BETA_ENABLE` to `"false"`. Re-uploaded `06a83cfe-3f6e-42c9-a30d-8392843f9833` with `--keep-vars --var QUICK_START_BETA_ENABLE:true` and verified **`BINDINGS_DIFF: IDENTICAL (0 diffs)`** against `v77`.
- **Live SHA-256 verification:**
  - `/app/` & `/app/index.html`: `8b4df1898bbefa8d6bb090e40a9fb55e4399f88bb7beed0569de40f12da82502` (`Cache-Control: no-cache`)
  - `/app/flutter_bootstrap.js`: `36c0be57f517c4373c97b49bea16add24a6a7ca656e477a344fe5e4061833fe2` (`Cache-Control: no-cache`)
  - `/app/main.dart.js`: `c4c365a262abf7523e25001f8ce511e12dbf6fff08deb3e3f2ad47b64982bb0f` (`Cache-Control: public, max-age=0, must-revalidate`; `Which one is easier` = `0`)
  - `/app/db001-beta/main.dart.js`: `6bc4691c347ae03eb37029065c9884922c045de3d8fed47cb06e5cff8df562b9` (`Cache-Control: public, max-age=0, must-revalidate`; `Which one is easier` = `1`)
  - `/app/assets/assets/images/nemo/hero-loop.webp`: HTTP/2 `200`, `image/webp`
  - `/health`: `{"ok":true,"service":"deskbot-cloud","env":"production","storage":"r2","cf_access_configured":true}`
- **Instant Rollback Command:**
  ```bash
  wrangler versions deploy a38123bc-b8ef-4886-8fe0-a91a3232a393@100 --yes
  ```

---

## 6. Mobile Artifacts (Stable Rebuilt from `f8144528d5f9c84a10d51a0f295f4c4c7a50a99f`)

| Artifact | Run / ID | Size | SHA-256 | Flags / Signing |
| --- | --- | --- | --- | --- |
| **Android Stable APK** (`NemoApp-Android-Stable-v1.1.1-qa-debug`) | [52653922731](https://github.com/Hdchipeo/deskbot/actions/runs/52653922731) · Artifact `18200722060` | `36,693,560` B | `91b31e61970676edfdb749cd454067c5d6e582525c6b03a504e33979204794d3` | `English=false`, `Graphics V2=false`, debug-signed QA APK (NOT for Play Store) |
| **iOS Stable IPA** (`NemoApp-iOS-Stable-v1.1.1-sideloadly`) | [52653928212](https://github.com/Hdchipeo/deskbot/actions/runs/52653928212) · Artifact `18200854145` | `17,296,680` B | `35ccae4f9233a3dcb59f50c311428baf982c1a6f20848c27f6c79927a874652c` | `bundle_id=store.chotdiy.nemo.nemoApp`, `English=false`, `Graphics V2=false`, unsigned Sideloadly IPA (NOT for App Store) |

**Preserved owner-only DB-001 Beta mobile builds (unchanged):**
- Android Beta v1.2 (`fa9d574`): run `52647114154`
- iOS Beta v1.2 (`fa9d574`): run `52647125586`
