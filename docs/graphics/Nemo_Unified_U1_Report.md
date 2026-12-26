# Nemo Unified Integration — U1 Offline Report

- **Integration Branch:** `integration/nemo-voice-graphics-v2` (**NO merge to `main`, NO production deploy, NO DB-001 flash**)
- **GitHub Branch:** `https://github.com/Hdchipeo/deskbot/tree/integration/nemo-voice-graphics-v2`
- **Pinned Source SHAs (original branches untouched):**
  - `origin/main`: **`a00e56b91151a97859315abb3909e83bfdb557ca`**
  - `origin/feat/nemo-voice-gateway`: **`8d169d75c9d935c65fd12be522c83d16fedc941a`**
  - `origin/codex/nemo-voice-studio-p4-review`: **`0d94b53a1b362e36eaae66f26e7c7c42a9c0e6ac`**
  - `origin/feat/nemo-graphics-v2`: **`012dde7ca56e89335a4b86e07241b72bc94380c7`** *(descendant of `6aa2086157d55e658c32a8c930c257c9fa9ddcec`)*
- **U1 Commits:**
  - `aa426b8` — `merge(u1): integrate Voice Studio P4 review (0d94b53)`
  - `323e4fe` — `merge(u1): integrate Graphics V2 P0-P7 (012dde7)`
  - `f05ffb2` — `feat(u1-cloud): persist Graphics V2 staging in D1 0012 & DESKBOT_DO`
  - *(final U1 docs commit recorded at branch HEAD)*

---

## 1. Merge Order & Conflict Resolution

1. Created `integration/nemo-voice-graphics-v2` directly from verified `origin/main` (`a00e56b`).
2. Merged **Voice Studio P4 review (`0d94b53`)** first → **clean merge, `0` conflicts**.
3. Merged **Graphics V2 P0–P7 (`012dde7`)** second:
   - **`0` conflicts** in `app/nemo_app/`, `components/`, `firmware/`, `tools/`, `scenarios/`, `services/`.
   - **`3` overlapping Cloud source files** (`public/index.html`, `public/assets/studio.js`, `src/nemo_api.mjs`) **auto-merged cleanly**; verified both Voice Studio P4 (`voice-studio.css`, `voice-studio.js`, `voice-config/studio`) and Graphics V2 (`#graphicsV2Panel`, `#gv2PublishBtn`, `handleOwnerGraphicsV2`) remain intact.
   - **Only `1` conflict:** auto-generated `cloud/deskbot-cloud/src/dashboard_ui.mjs` → **resolved strictly by regenerating** from the merged source via `npm --prefix cloud/deskbot-cloud run build` (`197,006 B HTML`, **NOT** `--ours`/`--theirs`).

---

## 2. D1 Migration `0012_graphics_v2_staging.sql` & `DESKBOT_DO` Persistence

- Slot verified free after Voice P4's `0010_voice_owner_scope.sql` & `0011_voice_studio.sql`.
- **Tables added in `cloud/deskbot-cloud/migrations/0012_graphics_v2_staging.sql`:**
  1. `graphics_v2_device_prefs` (`device_id PK FK CASCADE`, `ownership_epoch`, `enabled_scenarios_json`, `mixer_json`, `voice_duck_db`, `preview_fps`, `updated_at`).
  2. `graphics_v2_staging_state` (`device_id PK FK CASCADE`, `ownership_epoch`, `revision`, `state`, `active_ticket_json`, `applied_revision`, `applied_bundle_sha256`, `last_draft_json`, `last_validation_json`, `default_runtime_v2 DEFAULT 'OFF' CHECK(IN ('OFF','BENCH_ONLY'))`, `history_json`, `updated_at`).
  3. `graphics_v2_ack_nonces` (`PRIMARY KEY (device_id, file_id, revision, ownership_epoch)`, `sha256`, `applied_at`) — **anti-replay protection**.
  4. Trigger `graphics_v2_clear_owner_state` (`AFTER UPDATE OF owner_user_id ON devices`) — wipes prior owner's prefs, staging state, and ACK nonces on transfer/unlink, cooperating seamlessly with Voice P4's `ownership_version` auto-increment trigger.
- **API & Durable Object guarantees (`nemo_graphics_v2_api.mjs` + `nemo_api.mjs`):**
  - Dual-mode persistence (`d1_0012` when `env.NEMO_DB` is bound; cloned-snapshot `memory_fallback` otherwise).
  - Atomic CAS update (`WHERE device_id = ? AND ownership_epoch = ? AND revision = ?`, returning `HTTP 409 revision_conflict` on concurrent write).
  - Exact ACK verification (`device_id`, `file_id`, `dst_path`, `revision`, `sha256`, `ownership_epoch`); **rejects mock/preview ACKs (`400 mock_ack_rejected`)** and **replayed ACKs (`409 ack_replay`)**.
  - Reuses existing `DESKBOT_DO.broadcastClientEvent` for `staging_published`, `ack_accepted`, `cancelled`, and `rolled_back` live events; `GET /graphics-v2/staging/status` returns authoritative reconnect sync state.
  - **4 feature-flag combinations verified** (`VOICE_GATEWAY_ENABLED` × `GRAPHICS_V2_ENABLED` = `00 / 01 / 10 / 11`): **`default_runtime_v2 === "OFF"`** in all 4 combinations.
- **Production D1 NOT touched** (all verification ran on isolated `node:sqlite` `:memory:` databases).

---

## 3. Unified Offline Regression Matrix (PASS / FAIL / PARTIAL / NOT_RUN)

| Suite | Status | Exact Result |
| --- | --- | --- |
| Cloud `deskbot-cloud` build + full suite (incl. D1 `0001`..`0012`, `voice_studio.test.mjs`, `nemo_graphics_v2.test.mjs`, 4 flag combos) | **PASS** | **`150/150` pass**, `0` fail, `0` skipped (`31.5 s`) |
| Flutter `app/nemo_app` (`flutter pub get && analyze && test`, incl. `voice_studio_panel_test.dart` & `graphics_v2_scenarios_test.dart`) | **PASS** | `analyze`: `0` errors; **`42/42` pass** |
| Voice Gateway Python (`tests/test_gateway.py` + `tests/test_voice_dsp.py`) | **PASS** | **`41` tests OK** (venv from `feat-nemo-voice-gateway` read-only) |
| Native Voice DSP Worker (`nemo-voice-dsp` built in `/tmp`, `NativeDspTests`) | **PASS** | **`10/10` pass**, `0` skipped (`gateway_barge_in clean=20/20 mock_stop_p95_ms=2.653`) |
| Scenario Studio (`codec.py --self-test` + `test_studio_p6.py`) | **PASS** | `50` scenarios round-trip + **`7/7` pass** |
| Asset Pipeline (`tools/asset_pipeline/tests`) | **PASS** | **`59/59` pass** (`16.2 s`) |
| Native Simulator (`deskbot_sim --smoke-test`) | **PASS** | All `18/18` sections PASS |
| Native LVGL 9.5 + CRC32 + Director (`deskbot_graphics_v2_test`) | **PASS** | `[ALL PASS]` (`SDF parity=0/30 mismatch`) |
| `Library50` SD Binary Voice (`deskbot_voice_test` read-only) | **PASS** | `PASS 50 timelines / 88 decoded voices; PCM cache 10192052 bytes` |
| Feature Flags (`Voice OFF/ON` × `Graphics V2 OFF/ON`) | **PASS** | `4/4` combinations keep `default_runtime_v2 = "OFF"` |
| D1 Production Migration / Cloud Deploy / DB-001 Flash / Merge `main` | **NOT_RUN** | Out of scope for U1 offline integration |

---

## 4. Bug Found & Fixed During U1 Verification
- **`loadState()` / `loadPrefs()` memory-fallback aliasing:** In-memory CAS checked `cur.revision !== prevRevision` after in-place mutation. Fixed by returning `structuredClone(...)` snapshots in `nemo_graphics_v2_api.mjs`.
- **Owner-transfer trigger cooperation:** Verified Voice P4's `devices` trigger auto-increments `ownership_version` (`1 → 2`) on `owner_user_id` update while Graphics V2's `0012` trigger wipes prior owner's prefs/staging/nonces cleanly.

---

## 5. Next Phase Proposal — U2 / P7b (Hardware Candidate & Physical Bench)
1. **Firmware U2 / P7b (`integration/nemo-voice-graphics-v2`):**
   - Expand `V2SceneId` from `3` pilot scenes to all **`6` approved signature scenes** (`s01_morning_coffee`, `s02_drink_water`, `s03_coding`, `s06_sketch`, `s08_bedtime`, `s17_workout`).
   - Add `pull_approved6` LAN puller verifying `21/21 SHA256` against `nemo_p7_staging_approved6` (`2da54d7a…`), isolated from `Library50`.
   - Wire normalized servo motion cues (soft-limit + stall guard) and 2ch Foley/ambience stem playback with strict voice preemption.
   - Build ESP-IDF v6.0.2 candidate, run host/ASan/UBSan tests, and publish exact SHA256 for approval **before** any DB-001 flash.
2. **DB-001 Physical Bench Gate (requires user power/flash approval):**
   - Confirm USB-only / external 5V servo rail, backup `ota_1`, flash candidate default-OFF, pull `approved6`, verify 6 scenes physically (camera/speaker/servo), run 12 FPS benchmark & 10m/30m soak, restore **`V2 = OFF`**.
