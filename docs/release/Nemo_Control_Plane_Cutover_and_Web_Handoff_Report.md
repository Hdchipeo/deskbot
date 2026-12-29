# Nemo Coordinated Production Control-Plane Cutover & Web Handoff Report

- **Date:** `2026-12-29T12:52+07:00`
- **Single Deployment Operator:** Agent 1 (`feat/nemo-direct-prod-v1` · `/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_direct_prod_v1`)
- **Live Worker Version (100%):** **`3c01d3d4-bc64-4f98-885e-50b38f272336`** (`2026-12-29T05:51:12Z`)
- **Exact Rollback Pin:** **`718af499-05d2-4da2-a401-220ca735d91e`** (`2026-12-28T11:48:08Z`, `263d5c3`)
- **Pre-`0015` D1 Time-Travel Recovery Bookmark:** **`000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`**
- **Candidate Firmware (Held `enabled=0`):** `2.6.0-nemo.27` (`c416269`, `update.bin` SHA-256 `26d40f656b03892b2de04d44a7bb2c4e55107887f3adf43efa4c901fd73289d1`)
- **Agent 2 Private Web Overlay Source:** `/Users/dangminhtam/.codex/worktrees/nemo-wave1-app-release` (`0b2ba004b3a5dfa6fd33c1ce597384d196edaf35`, ZIP SHA-256 `6b770a3dc5da066cbedc1a627e0f26406088044f6ba1fb0b1b82b02dab5ec6c7`)
- **Redaction Status:** Zero raw home/cellular IPs, API tokens, device tokens, or private keys disclosed.

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- **ĐÃ HOÀN TẤT (PASS) — Cutover Control-Plane sản xuất thống nhất (1 người vận hành):**
  - Đã sao lưu điểm khôi phục D1 Time-Travel **`000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`**, áp dụng thành công migration cộng thêm **`0015_voice_direct_route.sql`** (thêm `ws_url_override` và `secondary_ws_url` mặc định `NULL`).
  - Đã ghép đúng cây asset **`159/159` khớp SHA-256** với manifest của Agent 2 (`cutover-public.sha256`): giữ nguyên `/app/` ổn định (`f8e762b6...`) và chỉ cập nhật **`/app/db001-beta/`** (`8c8f9e2a...`).
  - Kiểm thử trước khi deploy: Cloud `npm test` **`179/179 PASS`**.
  - Deploy **1 Worker version duy nhất**: **`3c01d3d4-bc64-4f98-885e-50b38f272336`** ở `100%` (khởi động `9 ms`, diff **20/20** bindings/vars/secrets với bản cũ `718af499` = **`[]` — không mất biến/quyền nào**).
  - Xác thực live trên `https://nemo.chotdiy.store`: **`7/7 PASS`** đúng SHA-256, `Cache-Control: no-cache` cho `/app/` và `/app/db001-beta/`, endpoint nội bộ & owner fail-closed `401`, Local Gateway `:8080/healthz` `200`, Direct Health `ok: true` (`cert 89.95 ngày`).
  - Đã cấu hình D1 **chỉ riêng `deskbot-01`**: Primary Direct (`wss://voice-direct.chotdiy.store:8444/voice`) + Secondary Tunnel (`wss://voice.chotdiy.store/voice`). **Không đụng** URL toàn cục (`wss://voice.chotdiy.store/voice`), **không đụng** `deskbot-04`/`02`/`03`, **`GRAPHICS_V2_ENABLED="false"`**, **`VOICE_STUDIO_ENABLED="false"`**, **`nemo-25/26/27` đều giữ `enabled=0`**.
- **ĐANG CHỜ (HOLD trước khi test failover thật & OTA khách hàng):**
  1. **Kích hoạt RPC push + Smoke Web/PWA (Chủ thiết bị / Agent 2):** Do API `voice-config` khóa fail-closed theo OAuth/Access, chủ thiết bị đăng nhập `https://nemo.chotdiy.store/app/db001-beta/` và đổi/lưu 1 cấu hình trên `DB-001` (ví dụ tắt rồi bật lại Wake Greeting) để Cloud đẩy `voice_gateway_config` thật (gồm `url` Direct + `secondary_url` Tunnel + token HMAC) xuống DB-001 và xác nhận ACK live trên giao diện.
  2. **Chuyển DB-001 sang hotspot 4G/5G độc lập:** Hiện DB-001 (`90:70:69:fd:be:ec`) đang ở **mạng LAN nhà (`192.168.1.13`)** và standby trên Tunnel `:8080`. Cần chuyển sang 4G/5G để đo voice thật ngoài mạng (không dùng LAN hairpin), test failover Direct→Tunnel, both-routes-down recovery, chống tính phí trùng và kiểm tra sàn SRAM (`minimal sram = 927 B` đã thấy khi reconnect).
  3. **OTA theo thứ tự `DB-004 → DB-002 → DB-003`:** Tin tốt là **`deskbot-04` (`2.6.0-nemo.18`, `mode=xiaozhi`) đã online trở lại (`stale_min: 0.1`)**, còn `DB-002` (`17`, `757.3 phút`) và `DB-003` (`18`, `1144.2 phút`) vẫn offline. Vẫn **giữ `nemo-27` `enabled=0`** cho đến khi DB-001 đạt đủ gate ở mục 1–2 và chủ thiết bị xác nhận nguồn 5 V / Wi-Fi ổn định cho `DB-004`.

---

## 1. Cutover Execution Summary & Exact Rollback

| Item | Verified Value |
| --- | --- |
| Live Worker Version | `3c01d3d4-bc64-4f98-885e-50b38f272336` (`100%`, Startup `9 ms`, `1.18 s` deploy) |
| Previous / Rollback Pin | `718af499-05d2-4da2-a401-220ca735d91e` (`263d5c3`, `2026-12-28T11:48:08Z`) |
| Rollback Command | `WRANGLER_HIDE_BANNER=true wrangler rollback 718af499-05d2-4da2-a401-220ca735d91e --yes` (from `cloud/deskbot-cloud`) |
| Compatibility Date | `2026-12-07` (unchanged) |
| D1 Pre-`0015` Bookmark | `000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4` |
| D1 Migration Applied | `0015_voice_direct_route.sql` (`Executed 3 commands in 1.98ms`; `No migrations to apply!`) |
| Local Asset Tree Verification | `FILE_COUNT=159`, `159/159 OK` against `cutover-public.sha256` |
| Uploaded Changed Assets | **3 files only**: `/app/db001-beta/.last_build_id`, `/app/db001-beta/flutter_bootstrap.js`, `/app/db001-beta/main.dart.js` (`154 already uploaded`) |
| Cloud Automated Tests | `179/179 PASS`, `0` fail (`34.4 s`) |
| Binding/Var/Secret Diff vs `718af499` | **`OLD_COUNT=20 NEW_COUNT=20` · `REMOVED: []` · `ADDED: []` · `BINDING_DIFF: []`** |

Preserved runtime flags (verified identical to `718af499`):
- `QUICK_START_BETA_ENABLE = "true"`
- `QUICK_START_BETA_ALLOWLIST = "2a2b73da-ddb7-4d4b-8c0e-52d90546e893:deskbot-01:1"`
- `GRAPHICS_V2_ENABLED = "false"`
- `VOICE_STUDIO_ENABLED = "false"`
- `VOICE_STUDIO_PREVIEW_URL = "wss://voice.chotdiy.store"`
- `CF_ACCESS_AUD`, `CF_ACCESS_TEAM_DOMAIN` unchanged
- All 8 secrets (`DASHBOARD_ADMIN_KEY`, `GOOGLE_CLIENT_ID`, `GOOGLE_CLIENT_SECRET`, `MCP_HUB_API_KEY`, `NEMO_JWT_SECRET`, `VOICE_GATEWAY_SHARED_SECRET`, `VOICE_STUDIO_BETA_ALLOWLIST`, `VOICE_STUDIO_BETA_ENABLE`) and all 5 resource bindings (`AI`, `ASSETS`, `DESKBOT_DO`, `NEMO_DB`, `SD_STAGING`) unchanged.

---

## 2. Live Web/PWA Asset Verification & Agent 2 Handoff

Verified live via `curl` against **`https://nemo.chotdiy.store`** (all `7/7 PASS`):

| Path | HTTP | Bytes | SHA-256 | Cache-Control | Role |
| --- | --- | ---: | --- | --- | --- |
| `/app/` | `200` | — | — | `no-cache` | Stable entrypoint |
| `/app/index.html` | `307`→`200` | `1,040` | `6da1fffcf49b49af5c86cc79aa8732b077d31653f3331a97dbf39bb4ba7199bd` | — | Stable (unchanged) |
| `/app/flutter_bootstrap.js` | `200` | `14,127` | `1fa6badfc527e910a2bd3c2ccb13c2cb8ca7c603439025f4a7e7a4f20c2060c0` | `no-cache` | Stable (unchanged) |
| `/app/main.dart.js` | `200` | `3,671,150` | `f8e762b68f3afa6c65db7d83bed5e658b34bdb7497a3d99429ec74fc5e5da896` | `public, max-age=0, must-revalidate` | Stable (unchanged) |
| `/app/db001-beta/` | `200` | — | — | `no-cache` | DB-001 beta entrypoint |
| `/app/db001-beta/index.html` | `307`→`200` | `2,465` | `522011361f9d3aef6d8e5f93738d88c36bfcda122e49fa473e43b6f6efe2f3db` | — | DB-001 beta |
| `/app/db001-beta/flutter_bootstrap.js` | `200` | `14,125` | `13df8ca906de91255f6725e5e84985e63c601b25eb971956001db12ff17c4298` | `no-cache` | Agent 2 RC1 overlay |
| `/app/db001-beta/main.dart.js` | `200` | `3,682,022` | `8c8f9e2a3e01d167d0b6a0cddf0dac31ab33f07c5c9c52a71eddefa5a918f62d` | `public, max-age=0, must-revalidate` | Agent 2 RC1 overlay |
| `/app/db001-beta/.last_build_id` | `200` | `32` | `04b1e51e268f6f9b6471177f585431cc0ae33ecc97d5b4b821a664a9c1e22427` | `no-cache` | Agent 2 RC1 overlay |

### Agent 2 Web Handoff Checklist
- **Status:** Private overlay `https://nemo.chotdiy.store/app/db001-beta/` is **LIVE**. Stable `/app/` promotion remains **HELD** until live private smoke passes.
- **Agent 2 / Owner checks to run on `https://nemo.chotdiy.store/app/db001-beta/`:**
  1. Sign in as the DB-001 owner; confirm returning installed PWA refreshes cleanly to `main.dart.js` `8c8f9e2a...` (note `no-cache` / `max-age=0, must-revalidate`).
  2. Confirm Overview, Quick Start, and Voice Studio (all 3 choices + XiaoZhi selectable + live preview).
  3. Toggle Wake Greeting (`ON → OFF → ON`) or save one DB-001 voice config change to confirm Pending → real live ACK **AND** trigger Cloud's authenticated `voice_gateway_config` RPC push (`url` Direct + `secondary_url` Tunnel).
  4. Verify owner isolation on legacy `.17`/`.18` devices (private beta surfaces remain gated).
  5. Note rollback safety: `0015` columns are strictly nullable/additive, so rolling back the Worker to `718af499-05d2-4da2-a401-220ca735d91e` requires **no** D1 restore.

---

## 3. Control-Plane Security, Gateway Health & D1 Routing State

### Fail-Closed Security & Local Health
- `POST https://deskbot-api.chotdiy.store/api/internal/voice-gateway/authorize` (no secret): **`401`**
- `GET https://nemo.chotdiy.store/api/v1/devices` (no auth): **`401`**
- `POST /api/internal/voice-gateway/authorize` (valid secret, forged token): **`401`** (`{"ok":false,"error":"Invalid token","allowed":false,"reason":"invalid_token"}`)
- `GET http://127.0.0.1:8080/healthz`: **`200 ok`**
- `nemo-direct-health.jsonl` (`2026-12-29T05:49:38Z`): **`ok: true`**, `gateway: {ok: true, active: 0, idle: 1, usage_pending: 0}`, `proxy: {ok: true, status_line: "HTTP/1.1 404 Not Found", tls: "TLSv1.2"}`, `cert: {ok: true, level: "ok", days_remaining: 89.95}`, `lan: {ok: true, en1 matches_expected: true}`.

### D1 `device_voice_configs` & `voice_gateway_policy`
- **Global `voice_gateway_policy` (id=1, UNCHANGED):** `enabled=1`, `public_ws_url="wss://voice.chotdiy.store/voice"`, `default_device_daily_minutes=240`, `fleet_daily_minutes=500`, `max_concurrent_sessions=5`.
- **`deskbot-01` (updated, `changes=1`):** `mode="nemo_pilot"`, `voice="Zephyr"`, `language="vi-VN"`, `wake_greeting_enabled=1`, `ws_url_override="wss://voice-direct.chotdiy.store:8444/voice"`, `secondary_ws_url="wss://voice.chotdiy.store/voice"`, `config_version=89`, `token_version=1`.
- **`deskbot-04` (UNTOUCHED):** `mode="xiaozhi"`, `voice=""`, `language="vi-VN"`, `wake_greeting_enabled=0`, `ws_url_override=null`, `secondary_ws_url=null`, `config_version=2`, `token_version=1`.

### Fleet OTA Readiness Snapshot (`2026-12-29T12:52+07:00`)

| Device | Build / Version | Poll Age | Mode / Override | OTA Decision |
| --- | --- | ---: | --- | --- |
| `DB-001` (`deskbot-01`) | `27` / `2.6.0-nemo.27` | `0.3 min` | `nemo_pilot` / Direct primary + Tunnel secondary (awaiting RPC push) | Canary active; on home LAN `192.168.1.13` |
| `DB-004` (`deskbot-04`) | `18` / `2.6.0-nemo.18` | **`0.1 min`** | `xiaozhi` / `NULL` (global Tunnel) | **HOLD** — Stage 1 next once DB-001 passes + power/Wi-Fi confirmed |
| `DB-002` (`deskbot-02`) | `17` / `2.6.0-nemo.17` | `757.3 min` | Unclaimed / `NULL` | **HOLD** — offline (~12.6 h), Stage 2 |
| `DB-003` (`deskbot-03`) | `18` / `2.6.0-nemo.18` | `1,144.2 min` | — / `NULL` | **HOLD** — offline (~19.1 h), Stage 3 |

OTA release flags (`ota_releases`): `nemo-27` = **`0`**, `nemo-26` = **`0`**, `nemo-25` = **`0`**, `nemo-19`..`15` = `1`.

---

## 4. Exact Remaining Owner-Gated Actions (Next Live Test Window)

1. **Trigger Authenticated `voice_gateway_config` Push + Web/PWA ACK Check:**
   - Because `ws_url_override` and `secondary_ws_url` were written in D1 directly, `nemo_voice_api.mjs` sends `rpcParams` (`url` Direct + `secondary_url` Tunnel + `failover_threshold=2`, `recovery_probe_sec=180`, `stable_hold_sec=60`) on the next authenticated change (`wake_greeting_enabled` toggle in `https://nemo.chotdiy.store/app/db001-beta/`, OR admin `PATCH /api/device/deskbot-01/voice-config` with `{"expected_config_version": 89, "sync_transport": true}`).
   - Verify DB-001 saves `route_v1` NVS and ACKs the exact Direct + Tunnel URLs.
2. **Switch DB-001 to Independent External 4G/5G Hotspot (Not Home LAN):**
   - Currently `arp -an` confirms DB-001 (`90:70:69:fd:be:ec`) is on home LAN (`192.168.1.13`). External validation requires an independent cellular hotspot (never LAN hairpin).
   - Once on 4G/5G, execute in one coordinated session: Direct primary live voice turns, Direct→Tunnel failover (`com.deskbot.nemo-direct-proxy` paused), both-routes-down recovery (`:8080` paused briefly → automatic restore), duplicate billing check (`supersede_idle_for_device()`), `0 s` idle billing, and SRAM/DMA floor check (specifically watching the earlier `minimal sram = 927 B` reconnect dip).
3. **Gate Sequential Customer OTA (`DB-004 → DB-002 → DB-003`):**
   - Only after Gate 1 & 2 PASS **and** owner confirms DB-004 5 V power & Wi-Fi readiness, promote `2.6.0-nemo.27` to **`DB-004` only** (preserving `mode=xiaozhi`, credentials, NVS, SD), verify `VALID` boot + cloud + normal reboot + clean observation, then proceed sequentially to `DB-002` and `DB-003`.
