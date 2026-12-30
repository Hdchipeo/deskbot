# Nemo Final Stable Voice UI (v1.1.2 / Worker v79) & DB-004 Acceptance Report

- **Date:** 2026-12-30
- **Branch:** `feat/nemo-ui-ux-polish-v1-1-1`
- **Code Commit:** `f10e7c28fde6c15190f97107a129def0087db562` (canonical standard v1.1.2 archived v1.1.1 at [`docs/design/history/NEMO_UI_UX_STANDARD_v1.1.1.md`](history/NEMO_UI_UX_STANDARD_v1.1.1.md))
- **Live Production Worker:** **`v79`** (`b2cc9d79-f421-42e0-96e8-1b6d04110f25`) @ **100%**
- **Rollback Pin:** **`v78`** (`06a83cfe-3f6e-42c9-a30d-8392843f9833`)
- **Backup Directory:** `~/.nemo_bench_backups/prod_voice_v79_20261230/`
- **Feature Gates:** `NEMO_ENGLISH_REPLY_SUGGESTIONS=false` (prod `/app/`) · `true` (owner-only `/app/db001-beta/`) · `NEMO_GRAPHICS_V2_RELEASE=false` · `VOICE_STUDIO_ENABLED="false"` · `GRAPHICS_V2_ENABLED="false"` · `QUICK_START_BETA_ENABLE="true"` (`0` binding diffs vs `v78`)

---

## 1. Summary of Changes (Standard v1.1.2)

### Unified Owner-Approved Voice UI (`VoiceAssistantCard`)
- **[`docs/design/NEMO_UI_UX_STANDARD.md`](NEMO_UI_UX_STANDARD.md) → v1.1.2:** Supersedes previous Voice Studio consumer redesign; establishes `VoiceAssistantCard` across Web/PWA, iOS, and Android for every authorized device.
- **[`customize_screen.dart`](../../app/nemo_app/lib/features/customize/customize_screen.dart):** Renders `VoiceAssistantCard` directly for all authorized devices (`DB-001/002/003/004`), keyed by `(userId, deviceId, ownershipVersion)`.
- **[`voice_assistant_card.dart`](../../app/nemo_app/lib/features/customize/voice_assistant_card.dart):**
  - Preserves exact owner-approved controls: **`Nemo Voice` / `DeepSeek`** selector, Vietnamese / English conversation chips, **`Giọng đọc`** chips + **`Nghe thử`** genuine preview, role presets + custom prompt, silence timeout slider (`Expanded` label fix preventing `390px` overflow), **`Lời chào khi đánh thức`** (`wake_greeting_enabled`) toggle, and **`Lưu cấu hình`** button.
  - **Removed** daily trial quota text (`Hôm nay: X / Y phút (Giai đoạn thử nghiệm)`) and its `LinearProgressIndicator`.
  - **Retained** backend quota enforcement + added actionable warning banner only when exhausted (`remainingSec <= 0`) and clear HTTP `429`/`409`/`401`/`403`/`404` handling.
  - Added single concise truthful `sync_status` / ACK line (`Đã đồng bộ với Nemo` / `Đang dùng giọng gốc ổn định` / `Đã lưu · Áp dụng ở phiên Nemo Voice tiếp theo` / offline / `DeepSeek`) and WS `voice_config_updated` auto-refresh.

### Cloud Worker Route Sync & Truthful Voice API (`cloud/deskbot-cloud/`)
- **[`src/worker.mjs`](../../cloud/deskbot-cloud/src/worker.mjs):** `_syncDeviceVoiceRouteIfNeeded()` now syncs `voice_gateway_config` on robot connect for **every `nemo_pilot` device** (not only devices with `ws_url_override`), covering both Direct+Tunnel overrides and Tunnel-only policy URLs.
- **[`src/nemo_voice_api.mjs`](../../cloud/deskbot-cloud/src/nemo_voice_api.mjs):**
  - Versioned `PATCH /api/v1/devices/:id/voice-config` with an explicit `voice` change on Studio-allowlisted devices now honors the chosen voice, atomically clears conflicting `sound_preset_id` / `pinned_revision` / `dsp_override`, and pushes `voice_gateway_config`.
  - Non-voice versioned `PATCH` edits preserve Studio presets, and unversioned legacy `PUT` keeps existing Studio protection.
  - Added `loadVoiceSyncStatus()` returning compact `{ status, applied_version, route_synced }` with zero leaked URLs, tokens, or snapshot hashes.
  - `src/voice_studio_beta_gate.mjs` **unchanged** (zero wildcard allowlists, zero quota expansion).

---

## 2. DB-004 Minimal Authorized Preparation & Rollback

| Field | Before (`v78`) | After (`v79`) |
| --- | --- | --- |
| `device_id` / `owner` / `epoch` | `deskbot-04` / `owner:c0c2d765` / `3` | Unchanged |
| `mode` / `voice` / `preset` / `language` | `nemo_pilot` / `Zephyr` / `vi_general` / `vi-VN` | Unchanged |
| `idle_seconds` / `token_version` | `20` / `2` | Unchanged |
| `daily_minutes_override` / policy quota | `null` (240 min/day device, 500 min/day fleet, `0` s used today) | Unchanged |
| `ws_url_override` | `null` | `wss://voice-direct.chotdiy.store:8444/voice` |
| `secondary_ws_url` | `null` | `wss://voice.chotdiy.store/voice` |
| `wake_greeting_enabled` | `0` | `1` |
| `config_version` | `6` | `7` |

- **DB-004 D1 Rollback SQL (exact restore):**
  ```sql
  UPDATE device_voice_configs
  SET ws_url_override = NULL,
      secondary_ws_url = NULL,
      wake_greeting_enabled = 0,
      config_version = config_version + 1,
      updated_at = unixepoch()
  WHERE device_id = 'deskbot-04';
  ```
- **Worker `v79 → v78` Rollback:**
  ```bash
  wrangler versions deploy 06a83cfe-3f6e-42c9-a30d-8392843f9833@100 --yes
  ```
- **Why DB-004 previously fell back to XiaoZhi:** `voice_transcripts` contained 10 rows exclusively under `xz_2026-12-30` and `voice_sessions_log` had 0 rows because `_syncDeviceVoiceRouteIfNeeded` previously skipped devices with `ws_url_override = NULL`.
- **Gateway Endpoint Health (verified):**
  - Tunnel `https://voice.chotdiy.store/healthz` → HTTP `200` `ok`
  - Direct `https://voice-direct.chotdiy.store:8444/voice` → HTTP `400` (active WebSocket endpoint expecting upgrade)

---

## 3. Per-Device Acceptance Status

| Device | FW | Voice / Studio Eligibility | Automated Tests | Live Status | Overall |
| --- | --- | --- | --- | --- | --- |
| **`DB-001`** (`deskbot-01`) | `2.6.0-nemo.30` | `nemo_pilot` (`Zephyr`, v95, `zephyr-b`, Direct+Tunnel, greeting ON), Studio allowlisted | **PASS** (Cloud + Flutter) | `v79` live hashes **PASS** · 8 sessions today (238 s) · Chrome smoke **HOLD** (awaiting owner login at `/app/#/login`) | **HOLD (owner smoke login)** |
| **`DB-002`** (`deskbot-02`) | `2.6.0-nemo.17` | **UNCLAIMED** (epoch `3`) | **PASS** (`404` denied; v1.1.1/v1.1.2 setup UI) | D1 untouched; never claimed or OTA'd | **NOT_RUN (unclaimed; OTA HOLD)** |
| **`DB-003`** (`deskbot-03`) | `2.6.0-nemo.18` | Customer-owned (`owner:b69e4bbe`, epoch `3`), no Studio | **PASS** (`.18` `profile: null`, read-only 3D guide, themed `VoiceAssistantCard`) | D1 untouched; signed `nemo-30` stays `enabled=0` | **HOLD (OTA waits for DB-004 QA PASS)** |
| **`DB-004`** (`deskbot-04`, `"Nemo 4"`) | `2.6.0-nemo.30` | `nemo_pilot` (`Zephyr`, v7, Direct+Tunnel, greeting ON, `240m/day`), no Studio | **PASS** (`200` QS, `404` Studio, `200` `/voice-config`, unified `VoiceAssistantCard`) | Ready for physical QA; **0** `voice_sessions_log` rows yet since `v79` deploy (passive USB sample quiet, zero resets) | **HOLD (owner physical QA pending)** |

---

## 4. Automated Test & Live Deployment Evidence

- **Cloud (`node --test`):** **`184/184 PASS`** (incl. new explicit `PATCH` voice override clearing Studio preset + `sync_status` test, and preserved `nemo_voice.test.mjs` transport-independence test).
- **Flutter (`flutter test`):** **`129/129 PASS`** (incl. updated `voice_assistant_card_test.dart`, `fleet_ui_parity_test.dart` covering `CustomizeScreen` + `390px` overflow fix, and `voice_studio_panel_test.dart`).
- **Live Web `v79` SHA-256s:**
  - `/app/` & `/app/index.html`: `8b4df1898bbefa8d6bb090e40a9fb55e4399f88bb7beed0569de40f12da82502` (`Cache-Control: no-cache`)
  - `/app/flutter_bootstrap.js`: `939e6005265eaf7832ec93f97325e624191a86e7a654fef32ab186aef76bba33` (`Cache-Control: no-cache`)
  - `/app/main.dart.js`: `803c6d7ced02b8356bd99d62378cadd2f6e0c203330d5c82086bb20f19b390de` (`Which one is easier=0`, `trial quota=0`, `Graphics V2=0`, `sync msg=2`, `quota exhaustion msg=1`)
  - `/app/db001-beta/main.dart.js`: `1b1589fe755e09ba82f5cc8965b22c01f938c3f5366cae3b791596d6ae4fb0c7` (`Which one is easier=1`, `trial quota=0`, `Graphics V2=0`)
  - `/health`: `{"ok":true,"service":"deskbot-cloud","env":"production","storage":"r2","cf_access_configured":true}`
- **Rebuilt Stable Mobile Artifacts (`f10e7c28fde6c15190f97107a129def0087db562`):**
  - **Android Stable APK (`qa-debug`):** [52659202946](https://github.com/Hdchipeo/deskbot/actions/runs/52659202946) · Artifact `18202458344` (`36,613,454` B) · SHA-256 `f27dc95e3482cf261886fa77a6dd0d36b22f0956f94ac20ad75a10c71758233c` (`English=false`, `Graphics V2=false`, debug-signed QA only)
  - **iOS Stable IPA (`sideloadly`):** [52659208923](https://github.com/Hdchipeo/deskbot/actions/runs/52659208923) · Artifact `18204225463` (`17,272,990` B) · `store.chotdiy.nemo.nemoApp` · SHA-256 `197fb7cc3391279b642d3ef5aca8ebe15286f09abb76730f578c83c3567292aa` (`English=false`, `Graphics V2=false`, unsigned Sideloadly)
  - **Preserved owner-only DB-001 Beta mobile (unchanged):** Android `52647114154` / iOS `52647125586` (`fa9d574`).

---

## 5. DB-004 Owner Physical QA Checklist (Short)

1. **Reconnect / Wake:** Power/wake `DB-004` (`deskbot-04`) so it reconnects to `v79` and receives `voice_gateway_config` (Direct primary + Tunnel secondary, `wake_greeting_enabled=1`).
2. **Wake Greeting:** Say `"Nemo"` → confirm short natural wake greeting plays (not silent or stuck).
3. **3 Conversation Turns:** Run 3 short Vietnamese turns → confirm natural Nemo Voice (`Zephyr`) response latency and zero stutter/disconnects.
4. **Interruption (Barge-In):** Interrupt mid-sentence while Nemo speaks → confirm playback stops cleanly and next turn listens properly.
5. **Voice Selection & ACK:** Open App/Web `Tùy chỉnh` → confirm unified `VoiceAssistantCard` (NO daily trial quota label or bar), pick a voice or toggle greeting, tap **`Lưu cấu hình`**, and confirm truthful sync status (`Đã đồng bộ với Nemo` / next-session ACK).
6. **Fallback Check (Optional):** Switch to **`DeepSeek`** (`xiaozhi`), verify fallback works, then switch back to **`Nemo Voice`**.
7. **After test:** Report pass/fail + any perceived latency/audio glitches. We will immediately read D1 `voice_sessions_log` (`barge_in_count`, `underruns`, `duration_sec`, `close_reason`) and passive serial logs if any fault occurs.

---

## 6. DB-002 / DB-003 Signed `.30` OTA Gate (HOLD)

- Signed stable release **`nemo-30`** (`2.6.0-nemo.30`, build `30`, `pilot-p256`, `sha256=065bb9a8c839fc07eb930b20eed25cf0e16e3a562a301ba25063aa4d921546c2`, `4,741,968` B) is confirmed **`enabled=0`** in `ota_releases`.
- **Do NOT OTA `DB-002` or `DB-003`** until the owner explicitly confirms `DB-004` physical QA PASS.
- After `DB-004` PASS:
  - **`DB-003` (`deskbot-03`, `.18`, owned):** Eligible for sequential signed `nemo-30` OTA once online, preserving Wi-Fi/NVS/SD and customer settings; verify boot + rollback readiness before any further step.
  - **`DB-002` (`deskbot-02`, `.17`, UNCLAIMED):** Never claim; OTA only after legitimate owner claim or explicit owner bench authorization.
