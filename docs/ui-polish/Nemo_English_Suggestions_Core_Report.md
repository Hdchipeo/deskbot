# Nemo English Suggestions Core — Implementation, Verification & Release Coordination Report

- **Date:** 2027-01-02 (ICT)
- **Branch / Code Commit:** `feat/nemo-ui-ux-polish-v1-1-1` @ `3efe3f66bdf25f052702788d7a0a7f63b60ebbec`
- **Canonical UI/UX Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](../design/NEMO_UI_UX_STANDARD.md) (v1.1.2)
- **Preexisting Dirty Tree Preservation:** Verified untouched (`cloud/deskbot-cloud/src/nemo_voice_api.mjs`, `cloud/deskbot-cloud/src/voice_studio.mjs`, `cloud/deskbot-cloud/tests/voice_studio_beta_gate.test.mjs` were never staged, modified, reverted, or deployed).

---

## 1. Executive Summary

Implemented **Nemo English Suggestions Core** across the shared Flutter codebase (Web, iOS, Android) with **zero backend/Worker changes, zero extra paid model calls, zero transcript/privacy expansion, and zero firmware/Gateway mutations**.

- **Turn-to-Composer Pipeline Hardened:** Final English assistant turns produce 2–3 concise, context-aware beginner-friendly reply chips directly above the editable composer. Tapping a chip fills the editable input and **never auto-sends**.
- **Strict Cancellation / Freshness Rules:** Chips are immediately hidden or cleared on `partial` turns, `interrupted` turns (including `partialStaleTimeout` fallbacks), `sessionId` mismatch, `dismissedTurnId` (after sending or preset change), device switch, ownership-epoch change, offline state, or Vietnamese mode (`vi_general`).
- **Coordinated Production Deployment Safety:** Live `deskbot-cloud` Worker was **deliberately NOT overwritten** because Intelligence Core (`audit_mcp_integrations`, branch `feat/nemo-intelligence-v1`) is actively modifying/deploying shared Worker/Gateway files. Instead, an isolated, verified static Web beta candidate and authorized Android/iOS Beta CI artifacts were produced and pinned for safe coordinated promotion once Intelligence Core confirms its latest merged production Worker version.

---

## 2. Actual Live Production vs. Candidate Alignment

Read-only inspection of `https://nemo.chotdiy.store` confirmed the live baseline (NOT stale `v79` on `/app/db001-beta/`):

| Surface / Endpoint | Live State (2027-01-02) | SHA-256 / Response | Notes |
| --- | --- | --- | --- |
| `GET /health` | Live | HTTP `200` `{"ok":true,"env":"production"}` | Unchanged |
| `GET /app/main.dart.js` | Production Stable (`v79` UI) | `803c6d7ced02b8356bd99d62378cadd2f6e0c203330d5c82086bb20f19b390de` | `English=false`, `Graphics V2=false`, `trial quota=0` |
| `GET /app/db001-beta/main.dart.js` | Live Beta (`v87–v89` Subtitle pilot) | `35451b0b2bd37dda3cfe1c485c082538a3920f02ee6d7e3eb39333d1e60f4ce6` | Contains Subtitle pilot `practice-turn=1`, `English=true`, `Graphics V2=3` |
| `GET /api/v1/devices/deskbot-01/voice-transcripts` | Live Auth Gate | HTTP `401` (unauthenticated) | Owner-scoped JWT/session preserved |
| `GET /api/v1/devices/deskbot-01/voice-config` | Live Auth Gate | HTTP `401` (unauthenticated) | Owner-scoped JWT/session preserved |
| **Isolated Web Beta Candidate** | Built locally (NOT deployed) | `main.dart.js`: `b9ee53821d20f136bb33def2865326d00bce0610a87b7b9f17922d0d1e75a9ef` | Ready at `~/.nemo_bench_backups/english_suggestions_core_20270102/web_beta_candidate/` |

> **Why live `deskbot-cloud` was held:** `wrangler` deployment of `deskbot-cloud` bundles both the Worker script and static assets. Because Intelligence Core has active uncommitted Worker/Gateway changes (`0016`/`0017`, `worker.mjs`, `nemo_api.mjs`, `nemo_voice_api.mjs`), deploying from this worktree would risk overwriting concurrent production Worker changes or leaking dirty Voice Studio edits.

---

## 3. Code Changes (`3efe3f66bdf25f052702788d7a0a7f63b60ebbec`)

1. **`app/nemo_app/lib/features/voice_chat/voice_chat_controller.dart`**
   - Fixed `_mergeMessages()` to preserve `replySuggestions` across `partial → final` transcript merges and explicitly clear them whenever a turn is `partial` or `interrupted` (including `partialStaleTimeout` fallback).
2. **`app/nemo_app/lib/features/voice_chat/english_reply_suggestions.dart`**
   - Added gating parameters: `last.interrupted`, `activeSessionId`, `dismissedTurnId`, and `englishPracticeMode`.
   - Added deterministic, local, non-fabricating English Practice rules (editable placeholders like `'My name is ...'` / `'I am from ...'` with zero fabricated personal facts, plus weekend/hobbies/food/travel/story and learner-support fallback).
   - Preserved explicit A-or-B choice extraction, strict non-practice suppression when intent cannot be inferred reliably, Vietnamese suppression, and zero external API/LLM calls.
3. **`app/nemo_app/lib/features/voice_chat/voice_chat_screen.dart`**
   - Added async, non-blocking, owner-scoped `voicePresetLoader` (defaults to `GET /api/v1/devices/:id/voice-config` reading `config['preset']`, independent of audio/subtitle playback).
   - Subscribed to `wsClientProvider.events` for `voice_config_updated` to immediately cancel stale chips via `_dismissedTurnId` on preset change (`english_practice` ↔ `vi_general`).
   - Tracked `_loadedDeviceId`, `_loadedOwnershipVersion`, `_activeSessionId`, and `_dismissedTurnId` across device switch, ownership-epoch change, and message send.
   - Enforced `MaterialTapTargetSize.padded` (≥48 px touch target) on `ActionChip` per UI/UX Standard v1.1.2.
4. **`app/nemo_app/test/v1_2_english_reply_suggestions_test.dart`**
   - Added unit and widget regression tests covering `partial → final` merge, interruption clearing, session mismatch, dismissed turn, WS `voice_config_updated` preset switch, editable draft never auto-sends, 360 px Dark Mode at 200% text scaling with ≥48 px tap target, Vietnamese suppression, and default production flag OFF.

---

## 4. Verification & Artifact Provenance

### Automated Tests & Static Analysis
- `flutter analyze` on all 4 modified Dart files: **0 errors, 0 warnings**.
- `flutter test` (full shared Flutter suite): **133/133 PASS**.

### Isolated Static Web Beta Candidate
- **Location:** `~/.nemo_bench_backups/english_suggestions_core_20270102/web_beta_candidate/`
- **Build Flags:** `--base-href /app/db001-beta/ --dart-define=NEMO_API_BASE=https://nemo.chotdiy.store --dart-define=NEMO_ENGLISH_REPLY_SUGGESTIONS=true --dart-define=NEMO_GRAPHICS_V2_RELEASE=false`
- **Checksums (`SHA256SUMS.txt`):**
  - `index.html`: `522011361f9d3aef6d8e5f93738d88c36bfcda122e49fa473e43b6f6efe2f3db`
  - `flutter_bootstrap.js`: `0592f5d2a4ad47e2b004a4e164c1c88bb99475d117cd642f331bb7ae1d037e2b`
  - `main.dart.js`: `b9ee53821d20f136bb33def2865326d00bce0610a87b7b9f17922d0d1e75a9ef`
- **Verified Bundle Markers:** `Which one is easier=1`, `english_reply_chip=1`, `Could you repeat that?=1`, `My name is ...=1`, `My name is Tam=0`, `practice-turn=0`, `Graphics V2=0`, `trial quota=0`.

### Authorized Beta Mobile CI Artifacts (`3efe3f66bdf25f052702788d7a0a7f63b60ebbec`)
No App Store / Play Store submission performed.

| Platform | Channel / Signing | GitHub Actions Run | Artifact ID & Name | Size | Binary SHA-256 |
| --- | --- | --- | --- | --- | --- |
| **Android Beta** | `qa-debug` (`English=true`, `GraphicsV2=false`) | [`53325227304`](https://github.com/Hdchipeo/deskbot/actions/runs/53325227304) | `18477735196` · `NemoApp-Android-Beta-v1.2-qa-debug` | `36,646,446 B` | `a65e717f55a5c16b5849f410d2809b6e5232d790973eb8b677c95946ac9465d2` |
| **iOS Beta** | `sideloadly` (`store.chotdiy.nemo.nemoApp.beta`, `English=true`, `GraphicsV2=false`) | [`53325235458`](https://github.com/Hdchipeo/deskbot/actions/runs/53325235458) | `18475984392` · `NemoApp-iOS-Beta-v1.2-sideloadly` | `17,280,842 B` | `2914e7711136b1f4558264331ad4cc950639f79855588509320651ee47339784` |

---

## 5. Enabled Gates & Device / Platform Parity

| Gate / Surface | Production Stable (`/app/`, Stable Mobile) | Owner Beta (`/app/db001-beta/`, Beta Mobile) |
| --- | --- | --- |
| `NEMO_ENGLISH_REPLY_SUGGESTIONS` | **OFF** (`false`) | **ON** (`true`) |
| `NEMO_GRAPHICS_V2_RELEASE` | **OFF** (`false`) | **OFF** (`false`) |
| Trial Quota Bar | **OFF** (removed in v1.1.2) | **OFF** |
| Extra Paid Model / Transcript Expansion | **OFF** (none) | **OFF** (none) |
| Platform Parity (Web / iOS / Android) | Shared Flutter codebase (100% parity) | Shared Flutter codebase (100% parity) |
| Fleet Parity (`DB-001` / `DB-002` / `DB-003` / `DB-004`) | Same v1.1.2 Voice UI + Overview; owner-scoped auth preserved | Beta remains owner-only; chips only render on English / `english_practice` final turns |

---

## 6. Coordinated Promotion & Rollback Plan

1. **Wait for Intelligence Core Confirmation:** Confirm the latest merged production `deskbot-cloud` Worker version ID and clean commit SHA from Intelligence Core.
2. **Stage Static Assets Only:** On a clean checkout of that confirmed production Worker commit, copy `~/.nemo_bench_backups/english_suggestions_core_20270102/web_beta_candidate/*` into the `/app/db001-beta/` static asset directory ONLY (leaving `/app/` and all Worker routes/bindings untouched).
3. **Verify & Deploy:** Confirm `SHA256SUMS.txt` matches, snapshot the immediately preceding active `deskbot-cloud` version ID as the rollback pin, and deploy.
4. **Instant Rollback:** If any post-deploy smoke check fails, immediately roll back `deskbot-cloud` to the pinned preceding version ID via `wrangler rollback <pinned-version-id>` (or restore the backed-up `/app/db001-beta/` bundle whose live `main.dart.js` SHA-256 is `35451b0b2bd37dda3cfe1c485c082538a3920f02ee6d7e3eb39333d1e60f4ce6`).

---

## 7. Remaining Limitations & Honest NOT_RUN Gates

- **Live `/app/db001-beta/` Static Promotion:** **HELD** pending Intelligence Core's merged production Worker confirmation (zero live Worker overwrite).
- **Live Genuine English Final Turn on `DB-001`:** **NOT_RUN** — `.54` Subtitle is frozen and `DB-001` bench is owned by Motion; no USB, reroute, firmware, live Gateway change, customer test, or fabricated user turn was performed. Verified instead via deterministic widget/controller tests and read-only live endpoint checks.
- **Physical Mobile Sideload QA:** **NOT_RUN** — authorized Beta APK (`18477735196`) and Sideloadly Beta IPA (`18475984392`) are ready for owner physical verification; no App Store submission.
