# Nemo Unified RC2 & Isolated Staging Integration Report

- **Review PR (OPEN, NOT merged):** [PR #7](https://github.com/Hdchipeo/deskbot/pull/7) (`fix/nemo-wake-latency-reliability` → `integration/nemo-voice-graphics-v2`)
- **Review Branch HEAD (code/QA base):** `90ea559fcdfad6ceaeb1283e101f8907f74eba4b`
- **Integration Target (UNTOUCHED):** `origin/integration/nemo-voice-graphics-v2` at `46c64c570cd14145d938273f66e002c5dbc748df`
- **Pinned Combined RC2 Branch:** `origin/release/nemo-unified-rc2` at **`6b44ecb36c48c305830dd09cfc163b5853029d21`** (merge of `46c64c5` + `90ea559`, **0 conflicts**, `8162343` preserved as ancestor)
- **Graphics V2:** Strictly **`OFF`** (`GRAPHICS_V2_ENABLED = "false"`)
- **Decision:** **`GO`** for PR #7 review/merge into `integration/nemo-voice-graphics-v2` · **`HOLD`** for physical DB-001 flash, live Gemini soak, DB-004, and fleet/production rollout

---

## 1. Tóm tắt điều hành (Vietnamese Executive Summary)

Đã hoàn tất mở **PR review [#7](https://github.com/Hdchipeo/deskbot/pull/7)** (không merge), dựng bản **RC2 hợp nhất ghim SHA (`6b44ecb`)** trên `release/nemo-unified-rc2`, chạy xanh **toàn bộ GitHub Actions CI + build firmware + Android APK/AAB + iOS IPA (unsigned)**, triển khai một môi trường **staging cô lập hoàn toàn mới (`deskbot-cloud-rc2-stg`)** không chạm vào M4 soak hay production, và kiểm thử đầu-cuối thành công bao gồm **100 lượt mock stress qua Cloudflare Worker + D1 thật + native DSP**.

### Kết quả chính
1. **PR & đối soát nhánh:** PR [#7](https://github.com/Hdchipeo/deskbot/pull/7) hợp nhất sạch `0` xung đột giữa Quick Start v1.2 (`46c64c5`), Voice Studio, P0 Gemini recovery (`8162343`), và wake latency/greeting/warm standby (`90ea559`). Giữ nguyên cả hai migration **`0013_nemo_quick_start.sql`** và **`0014_wake_greeting.sql`**. Các thay đổi Voice UI/preview chưa commit trong worktree `feat/nemo-voice-ux-preview-fidelity` và PR [#6](https://github.com/Hdchipeo/deskbot/pull/6) (`beta/db001-quick-start`) **chưa** đưa vào PR #7 và được ghi rõ ở mục 3.
2. **CI & gói build ghim SHA (`6b44ecb`):**
   - `Nemo Unified CI Gates` **4/4 xanh** trên cả PR #7 (`52236533129`) và RC2 (`52236559729`), bao gồm `Native Graphics Host (Release + ASan/UBSan) & Evaluator`.
   - Android unsigned APK/AAB (`52236559733`, artifact `18027255751`) và iOS unsigned IPA (`52236559739`, artifact `18026936506`) đều **xanh và khớp 100% SHA-256** với provenance manifest.
   - Firmware ESP-IDF v6.0.2 build từ đúng merge tree `6b44ecb`: `xiaozhi.bin` **`4,722,368 B`** (dư **`1,044,800 B` / `18.12%`** trong phân vùng `ota_0`/`ota_1`, DIRAM trống `165,425 B`, unsigned bootstrap).
3. **Staging cô lập mới (`deskbot-cloud-rc2-stg`):** D1 riêng (`deskbot-nemo-db-rc2-stg`), 2 bucket R2 riêng, 3 secret riêng, URL `workers.dev` riêng. Đã apply migration `0001..0014`, xuất backup D1 (`0b517632...`), và **thực hiện rollback Worker thật** (`67d426c0` → `f290ee53`). Cloudflare Access vẫn **bật chặt** (`401` khi thiếu/giả JWT); `CF_ACCESS_AUD` còn là placeholder chờ duyệt Zero Trust.
4. **Kiểm thử đầu-cuối & 100 lượt stress:** Hai owner/hai device cô lập (`403` chéo), Quick Start v1.2, Voice Studio presets, greeting mặc định OFF → ON → đổi preset → `409` → ACK `applied 200`, warm standby + resume re-auth thật, thu hồi quyền trực tiếp trên D1 bị chặn `1008` (0 provider khởi tạo), greeting OFF không phát, fallback/reconnect `1.06 ms`, và **100 lượt mock stress (`35.07 s`)** với `nemo-voice-dsp`: `resume_reauth` p50 `302.12 ms` / p95 `444.89 ms`, `first_speaker` p50 `336.59 ms` / p95 `479.13 ms`, `greeting_ok=20/20`, `suppressed=15/15`, `barge_in=15/15`, **0 dup TTS / 0 stale Speaking / 0 mất câu đầu**. Gateway M4 (`:18080`) và prod (`:8080`) giữ nguyên `200`.
5. **Bàn giao an toàn DB-001:** Đã xác thực checksum 2 binary rollback trên đĩa (`80f2e3ff...` U2.3 và `c9b280cc...` hotfix `8162343`). Không flash DB-001, không gọi live Gemini, không đụng DB-004 hay fleet OTA.

### Quyết định
- **`GO`** để review/merge PR [#7](https://github.com/Hdchipeo/deskbot/pull/7) vào `integration/nemo-voice-graphics-v2`.
- **`HOLD`** cho flash DB-001, live Gemini, DB-004 và triển khai production cho tới khi: ổn định nguồn USB/VBUS DB-001 (10+ phút không rớt `rst:0x15`), duyệt `CF_ACCESS_AUD` thật cho remote staging, duyệt ngân sách live Gemini để đo độ trễ âm thanh thật (`acoustic_latency_ms`), và ký bản phát hành (firmware `NEMO_RELEASE_KEY`, Android keystore, Apple Developer profile).

---

## 2. Pull Request & Exact Git SHAs

| Item | Ref / URL | Exact SHA | State |
| --- | --- | --- | --- |
| **Review PR #7** | https://github.com/Hdchipeo/deskbot/pull/7 | Head `90ea559` → Base `46c64c5` | `OPEN`, `MERGEABLE`, **NOT merged** |
| **Integration target** | `origin/integration/nemo-voice-graphics-v2` | `46c64c570cd14145d938273f66e002c5dbc748df` | Untouched |
| **P0 Gemini hotfix / ancestor** | `hotfix/p0-gemini-midspeech-stall` | `1251f72` (ancestor `8162343`) | Preserved (`merge-base --is-ancestor` = OK) |
| **Pinned combined RC2** | `origin/release/nemo-unified-rc2` | `6b44ecb36c48c305830dd09cfc163b5853029d21` | Pushed (0 merge conflicts; local temp worktree removed) |

### Migrations Preserved (Both Verified)
- `cloud/deskbot-cloud/migrations/0013_nemo_quick_start.sql` (Quick Start v1.2)
- `cloud/deskbot-cloud/migrations/0014_wake_greeting.sql` (wake greeting default `OFF`, additive)
- `wake_greeting_migration.test.mjs` on RC2: **`2/2 PASS`** (fresh DB, upgrade from `0012`, both orders `0013→0014` & `0014→0013`, owner transfer reset, independent rollback).

---

## 3. Outstanding Work NOT Included in PR #7

| Source | Status | Details |
| --- | --- | --- |
| [PR #6](https://github.com/Hdchipeo/deskbot/pull/6) (`beta/db001-quick-start` at `b18d730`) | `OPEN` separately | Commits `acca795` + `b18d730` scope Quick Start to DB-001 private beta (`quick_start_beta_gate.mjs`, `standard_dashboard_screen.dart`). Excluded from PR #7 to keep scope minimal; reconcile independently if desired. |
| Local worktree `feat/nemo-voice-ux-preview-fidelity` (`b521185`) | Uncommitted local edits | Modified: `customize_screen.dart`, `voice_studio_api.dart`, `voice_studio_panel.dart`, `nemo_voice_api.mjs`, `voice_studio.mjs`, `voice_studio_preview.mjs`, `worker.mjs`. Untracked: `voice_conversation.mjs`, `voice_studio_cache.mjs`, `capture_studio_preview.py`. Not committed or included in PR #7 / RC2. |

---

## 4. GitHub Actions CI & Artifact Provenance (`6b44ecb`)

| Workflow | Run ID & Link | Head SHA | Conclusion | Jobs / Notes |
| --- | --- | --- | --- | --- |
| **Nemo Unified CI Gates** (PR #7) | [52236533129](https://github.com/Hdchipeo/deskbot/actions/runs/52236533129) | `90ea559` | **`SUCCESS`** | 4/4 jobs green: Cloud Build/Drift/Tests, Voice Gateway Native DSP, Native Graphics Host (Release + ASan/UBSan) & Evaluator, Flutter Analyze & Test |
| **Nemo Unified CI Gates** (RC2) | [52236559729](https://github.com/Hdchipeo/deskbot/actions/runs/52236559729) | `6b44ecb` | **`SUCCESS`** | 4/4 jobs green ([Graphics](https://github.com/Hdchipeo/deskbot/actions/runs/52236559729/job/161536098700), [Cloud](https://github.com/Hdchipeo/deskbot/actions/runs/52236559729/job/161536099018), [Gateway+DSP](https://github.com/Hdchipeo/deskbot/actions/runs/52236559729/job/161536099122), [Flutter](https://github.com/Hdchipeo/deskbot/actions/runs/52236559729/job/161536099169)) |
| **Build Nemo Android APK & AAB** (RC2) | [52236559733](https://github.com/Hdchipeo/deskbot/actions/runs/52236559733) | `6b44ecb` | **`SUCCESS`** | Artifact `18027255751` (`NemoApp-Android-unsigned`, `100,754,253 B`, expires `2027-01-27T06:11:23Z`) |
| **Build Nemo iOS IPA** (RC2) | [52236559739](https://github.com/Hdchipeo/deskbot/actions/runs/52236559739) | `6b44ecb` | **`SUCCESS`** | Artifact `18026936506` (`NemoApp-iOS-unsigned-ipa`, `16,014,134 B`, expires `2027-01-27T06:17:31Z`, 14m9s on `macos-15-intel`) |

### Verified Artifact Checksums (Matched Against Provenance JSON)

| Artifact | Size / ID | SHA-256 | Signing |
| --- | --- | --- | --- |
| `NemoApp-Android-unsigned.zip` | `100,754,253 B` (ID `18027255751`) | `d49c2033bb7a476b3c9699a7a9a0555b93f359f338326f4e3c235c61c77a1d7c` | `unsigned` |
| `NemoApp-unsigned.apk` | inside `18027255751` | `e14d797062c9da791cd95568a90ce5704c1c4e4657d329a05d321f589fa540c9` | `unsigned` (matches provenance) |
| `NemoApp-unsigned.aab` | inside `18027255751` | `3d02ebe9ca8689e9ce2ab14812fb5e3adb9040e37826eca9b9e3e1e99dcef95b` | `unsigned` (matches provenance) |
| `NemoApp-iOS-unsigned-ipa.zip` | `16,014,134 B` (ID `18026936506`) | `20920cb7aaccff171f03ddcca14eaab6390393ef8ef79bbf1e75698d867d1890` | `unsigned` |
| `NemoApp-unsigned.ipa` | inside `18026936506` | `52933941624bf93b1dff02379cce3400602287b5fa93b449e444fdfc0218db9a` | `unsigned` (matches provenance) |
| `xiaozhi.bin` (RC2 ESP-IDF `v6.0.2`, `6b44ecb`) | `4,722,368 B` | `1d9e61ed085d23652b57d4a09a5d8ccaceb9b2ca626a5f68b1d4d557c148c538` | `unsigned` bootstrap (`NEMO_RELEASE_KEY` required for OTA) |

- **Firmware Partition Validation (`deskbot-16m.csv`):** `ota_0`/`ota_1` = `0x580000` (`5,767,168 B`), `xiaozhi.bin` = `4,722,368 B` → headroom **`1,044,800 B` (`18.12%`)**. DIRAM: `176,335 / 341,760 B` (`51.6%`, free `165,425 B`). Bootloader: `0x4120 B` (`49%` free). Graphics V2 default: **`OFF`**.

---

## 5. New Isolated Staging Environment (`deskbot-cloud-rc2-stg`)

Zero overlap with existing M4 staging (`deskbot-cloud-staging`, `deskbot-nemo-db-staging`, `127.0.0.1:18080`, `staging-*.chotdiy.store`) or production (`deskbot-cloud`, `deskbot-nemo-db`, `127.0.0.1:8080`, `voice.chotdiy.store`).

- **Worker URL:** `https://deskbot-cloud-rc2-stg.tranvanchot73.workers.dev`
- **D1 Database:** `deskbot-nemo-db-rc2-stg` (`2e834aea-f440-4194-a4af-b9f3de6effea`, APAC, migrations `0001..0014` applied ✅)
- **R2 Buckets:** `deskbot-sd-staging-rc2-stg`, `deskbot-voice-previews-rc2-stg`
- **Durable Object:** `DeskbotSessionDO` (`v1` sqlite)
- **Secrets Configured (names only):** `DASHBOARD_ADMIN_KEY`, `NEMO_JWT_SECRET`, `VOICE_GATEWAY_SHARED_SECRET` (isolated fresh random values)
- **Flags:** `FLEET_ENV="staging"`, `GRAPHICS_V2_ENABLED="false"`, `VOICE_STUDIO_ENABLED="true"`, `VOICE_STUDIO_PREVIEW_URL="http://127.0.0.1:18082"`
- **Cloudflare Access:** Strictly enforced (unauth & forged JWT → **`401`**). `CF_ACCESS_AUD` is placeholder `STAGING_RC2_CF_ACCESS_AUD_PENDING_APPROVAL` — real Zero Trust Access app setup is still required before remote admin browser access (never bypassed).
- **Backup & Real Rollback Drill:**
  - Pre-drill D1 export: `rc2_stg_d1_backup.sql`, SHA-256 `0b517632cbb40f4a3c193dc48dbcf8bc72b62c7bfd18dface4ea3f9b3556e1cf`
  - Initial upload: `9d317cda-6e2c-4c47-9940-8072aedd755f`
  - Post-secrets stable version: `f290ee53-9f06-4456-b9bb-1d942b207cec`
  - Drill target uploaded: `67d426c0-5b3a-493e-aff2-b0b6c1a4deee`
  - Rolled back to: **`f290ee53-9f06-4456-b9bb-1d942b207cec`** (100% traffic)

### Live End-to-End Validation Results (Worker + D1 + Isolated Mock Gateway `:18082` + `nemo-voice-dsp`)

| Test | Status | Evidence |
| --- | --- | --- |
| `/health` & env isolation | **`PASS`** | `env="staging"`, `storage="r2"`, `cf_access_aud_status="PLACEHOLDER_PENDING_ZERO_TRUST_SETUP"` |
| CF Access fail-closed | **`PASS`** | Unauth `401`, forged JWT `401` |
| Two owners / two devices isolation | **`PASS`** | `rc2-owner-a`/`rc2-bot-01` vs `rc2-owner-b`/`rc2-bot-02` via real pairing claim; cross-owner `403` / `403` |
| Quick Start v1.2 | **`PASS`** | `GET`/`PATCH hidden`, cross-owner `403`, stale `ownership_version` `400` |
| Greeting ON/OFF, preset switch, `409`, ACK & legacy client | **`PASS`** | Default `OFF`; legacy `PUT` `vi_general → english_practice → vi_general` + `wake_greeting_enabled=true` (`v3`); stale lock **`409`**; `/authorize` returns `greeting=true`; `/applied` ACK **`200`** (`actual_dsp="bypass"`); `/api/v1/voice/presets` **`200`** |
| Warm standby + live resume re-auth + live D1 revoke | **`PASS`** | Greeting ON once (no STT leak); standby closed provider; resume re-authed live against `deskbot-cloud-rc2-stg`; flipping `mode='xiaozhi'` in live D1 caused resume to fail closed **`1008`** with **0 provider started** |
| Greeting OFF (`rc2-bot-02`) | **`PASS`** | Zero greeting TTS emitted |
| Fallback & reconnect simulation | **`PASS`** | Unreachable primary failed bounded in **`1.06 ms`**; reconnect hello `OK` |
| **100-turn mock stress (live RC2 re-auth + `nemo-voice-dsp`)** | **`PASS`** | Duration **`35.07 s`** · `resume_reauth` p50 **`302.12 ms`** / p95 **`444.89 ms`** · `first_speaker` p50 **`336.59 ms`** / p95 **`479.13 ms`** · `greeting_ok=20/20`, `suppressed=15/15`, `barge_in=15/15` · **`duplicate_tts=0`, `stale_speaking=0`, `lost_first_utterance=0`** |
| Existing Gateways untouched | **`PASS`** | M4 `127.0.0.1:18080/healthz` = **`200`**, Prod `127.0.0.1:8080/healthz` = **`200`** |
| Migrations from `0012` + fresh DB + both orders + rollback | **`PASS`** | `wake_greeting_migration.test.mjs` `2/2 PASS` on RC2 |

- **Hygiene Observation (`_WAKE_ID_RE`):** Gateway enforces `^[A-Za-z0-9_-]{4,48}$`. Short 2-char IDs (`s0`/`s1`) silently fall back to `{session_id}_wake` and collide in `seen_wake_ids` (triggering `greeting_deduped`). Firmware already emits `>=4`-char `wk_...` IDs; stress harness updated to `rc2_stress_{i:03d}`.

---

## 6. DB-001-Only Physical Acceptance Checklist & Rollback Artifacts

**DO NOT OPEN OR FLASH `/dev/cu.usbmodem21201` UNTIL GATE 1 BELOW IS PROVEN.**

### Verified Rollback Artifacts on Disk
| Purpose | Exact Path | Size | SHA-256 |
| --- | --- | ---: | --- |
| Frozen U2.3 fallback (`ota_1`) | `/Users/dangminhtam/.nemo_bench_backups/p0_hotfix_pilot/ota1_u2_3_verified_4673968.bin` | `4,673,968 B` | `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` |
| Running P0 hotfix (`8162343`) | `/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation/scenarios/dist/p0_hotfix_pilot/xiaozhi_p0_hotfix.bin` | `4,677,600 B` | `c9b280cc73964d5d949fa9985f609c2691413fc36d9ee0d32424672308f59db0` |

### DB-001 Acceptance Gates (When Power Is Stabilized)
- [ ] **1. Power stability:** Replace USB-C cable/port (dedicated powered port or battery attached); verify **10+ min uninterrupted uptime**, zero `rst:0x15` drops, `batt`/`ext_pwr` healthy, `V2=OFF`.
- [ ] **2. Pre-flash backup:** Read back active `otadata`, `nvs`, and target slot SHA; confirm both rollback bins above remain readable.
- [ ] **3. Flash signed RC2 to inactive slot (DB-001 only):** Sign with `NEMO_RELEASE_KEY`, keep `DB-004` untouched (`mode=xiaozhi`).
- [ ] **4. Boot & PSRAM flash-safety:** Confirm zero `esp_task_stack_is_sane_cache_disabled()` panics on cold boot, Wi-Fi reconnect, and forced XiaoZhi MQTT fallback from `voice_io`.
- [ ] **5. Local feedback & real acoustic latency (mock first, live only after budget):** Measure local eye/chime ack (<150 ms target), cold & warm wake-to-ready p50/p95 (<2.5 s target), first-syllable retention, and real speaker-to-mic `acoustic_latency_ms`.
- [ ] **6. Greeting ON/OFF & barge-in:** Verify default OFF (listens immediately), ON greets once per wake (zero dup TTS, zero STT leak), early natural speech suppresses greeting, natural acoustic barge-in stops TTS cleanly.
- [ ] **7. Stall / reconnect / fallback:** Run `fault 7–8`, `reconnect 10/10`, `barge-in 1–3`, forced Gateway down → XiaoZhi fallback & recovery.
- [ ] **8. Cloud & App sync:** Confirm Web Nemo + signed iOS/Android toggle “Lời chào khi đánh thức” persists across reboot and achieves `applied` ACK (not just preview).
- [ ] **9. Rollback drill:** Revert DB-001 to `ota1_u2_3_verified_4673968.bin` (`80f2e3ff...`) or `xiaozhi_p0_hotfix.bin` (`c9b280cc...`) and confirm clean boot.

---

## 7. Remaining Blockers & GO / HOLD Decision

| Gate | Decision | Blocker / Condition |
| --- | --- | --- |
| Review / Merge PR [#7](https://github.com/Hdchipeo/deskbot/pull/7) into `integration/nemo-voice-graphics-v2` | **`GO`** | 4/4 CI checks green on both PR #7 & RC2, Android & iOS unsigned builds verified, live isolated staging + 100-turn stress PASS, 0 conflicts |
| Physical DB-001 pilot flash | **`HOLD`** | USB/VBUS power drop (`1251f72` `rst:0x15`) not yet stabilized; requires `NEMO_RELEASE_KEY` signing |
| Remote staging Zero Trust admin UI | **`HOLD`** | Real `CF_ACCESS_AUD` for `deskbot-cloud-rc2-stg` pending approval |
| Live Gemini soak & zero-cost idle claim | **`HOLD`** | Requires approved bounded Gemini budget; **zero idle cost is NOT claimed** without live usage evidence |
| Signed mobile phone testing | **`HOLD`** | Android keystore and Apple Developer signing profile not configured in CI |
| DB-004 / fleet / production rollout | **`HOLD`** | Strictly prohibited until DB-001 physical acceptance & rollback drill pass |
