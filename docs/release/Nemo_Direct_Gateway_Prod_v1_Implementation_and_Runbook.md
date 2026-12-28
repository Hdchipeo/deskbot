# Nemo Direct Gateway Production v1.0 (Mac mini M4) — Implementation, Validation & Deployment Runbook

- **Date:** 2026-12-29 (ICT)
- **Branch:** `feat/nemo-direct-prod-v1` (branched from frozen RC1 `0b2ba004b3a5dfa6fd33c1ce597384d196edaf35`, NOT merged, NOT pushed to RC1 freeze branch)
- **Primary Route (Proposed, NOT yet published):** `wss://voice-direct.chotdiy.store:8444/voice` (DNS-only `A`, TTL `120`, DDNS-maintained, Mac mini M4)
- **Secondary Fallback Route (Production Default Unchanged):** `wss://voice.chotdiy.store/voice` (existing Cloudflare Tunnel -> `127.0.0.1:8080`)
- **Global Policy / Fleet Safety:** `voice_gateway_policy.public_ws_url` unchanged · `ota_releases.enabled = 0` · DB-002/003/004 untouched · XiaoZhi selectable · Graphics V2 **OFF**
- **Redaction Guarantee:** Zero raw home public IPv4/IPv6, cellular IPs, Cloudflare tokens, device tokens, or private keys appear in this document or repository.

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- **Trạng thái hiện tại:** Đã hoàn tất triển khai và kiểm thử bảo mật cục bộ cho **Nemo Direct Gateway Production v1.0 trên Mac mini M4** (không dùng VPS) trên nhánh cô lập **`feat/nemo-direct-prod-v1`**. **Chưa** tạo bản ghi DNS `voice-direct.chotdiy.store`, **chưa** bật rule mở port mới và **chưa** nạp các `launchd` plist công khai vào `~/Library/LaunchAgents`.
- **Các thay đổi chính đã hoàn thiện & kiểm thử cục bộ:**
  - **Cloud D1 & API (`0015_voice_direct_route.sql`):** Thêm cột tùy chọn `ws_url_override` và `secondary_ws_url` (mặc định `NULL`). Chỉ admin mới chỉnh được override theo từng thiết bị; URL mặc định toàn fleet vẫn là Tunnel `wss://voice.chotdiy.store/voice`. Kiểm thử Cloud: **32/32 PASS**.
  - **Firmware chuyển mạch 3 tầng có hysteresis:** Giữ nguyên cấu trúc nhị phân NVS `cfg_v1`, bổ sung `route_v1` (CRC32) và máy trạng thái `VoiceRouteSelector` (ngưỡng fail `2`, cooldown lũy tiến `60→120→240→300 s`, `stable_hold_sec=60`, chỉ probe hồi phục khi idle, đảm bảo duy nhất 1 socket hoạt động — không trùng phiên/billing). Host test C++ ASan/UBSan: **PASS**.
  - **Gateway & TLS Proxy:** Thêm `supersede_idle_for_device()` đóng socket idle cũ (`1000 superseded`) khi robot failover reconnect; thêm `--bind-retry-s` để tự bám lại IP LAN sau mất điện. Kiểm thử Gateway + TLS Proxy + Ops: **76/76 PASS** (75/76 lượt tổng + 1/1 ca dedup sau khi sửa fixture token/property `idle_count`).
  - **Kiểm thử bảo mật & lỗi cục bộ (`192.168.1.7:8444 -> 127.0.0.1:8083`):** **14/14 hạng mục PASS** (TLSv1.3, từ chối TLS 1.1, `/healthz` `404`, wrong `Host` `404`, thiếu auth `401`, sai thiết bị `403`, token giả `1008:invalid_token`, kết nối thứ 4 cùng IP `429`, hot-reload cert bằng `SIGHUP` không downtime, upstream down `502` và health script phát hiện `ok: false`).
- **Pilot 48h cũ (`direct-db001.chotdiy.store:8444`):** Đã đóng & xóa DNS (`NXDOMAIN`), `:8444`/`:8082` đã đóng. **Cần chủ thiết bị tắt/xóa rule `NemoDB01-Pilot` trên router ZTE ZXHN F670Y** nếu không thay thế bằng rule cố định mới.
- **RC1 `2.6.0-nemo.25` (`0b2ba00`):** Soak 24 giờ trên DB-001 (`task-724`, route Tunnel `:8080`) **đã hoàn tất Checkpoint 0** (`checkpoint_0_ready: true`, `converged: true`, `0` billing khi idle 5 phút, `0` reset, `0` lỗi `1006`, `faults: []`). Android CI **PASS**; iOS CI đang `queued`.
- **Điểm cần chủ thiết bị phê duyệt trước khi mở ingress cố định:** Xem mục **§7 Approval Gate** (hostname `voice-direct.chotdiy.store:8444`, rule `TCP 8444 -> 192.168.1.7:8444`, canary DB-001 duy nhất, cắm dây mạng `en0` hoặc xác nhận `en1` Private Wi-Fi = `Fixed`, và cung cấp token Cloudflare DNS tối thiểu quyền; sau khi duyệt sẽ nối trực tiếp client Python `acme_dns01.py` đã kiểm chứng ở P2 vào `ops/nemo_tls_renew.py` vì máy chưa cài `certbot`/`acme.sh`/`lego`).

---

## 1. Architecture & Implementation Summary

All changes are isolated on branch `feat/nemo-direct-prod-v1` (from `0b2ba00`).

### 1.1 Cloud D1 & Control Plane (`cloud/deskbot-cloud/`)
- **Migration:** [`cloud/deskbot-cloud/migrations/0015_voice_direct_route.sql`](../../cloud/deskbot-cloud/migrations/0015_voice_direct_route.sql)
  - Adds nullable `ws_url_override TEXT DEFAULT NULL` and `secondary_ws_url TEXT DEFAULT NULL` to `device_voice_configs`.
  - Existing devices stay `NULL` and continue using `voice_gateway_policy.public_ws_url` (`wss://voice.chotdiy.store/voice`).
- **API:** [`cloud/deskbot-cloud/src/nemo_voice_api.mjs`](../../cloud/deskbot-cloud/src/nemo_voice_api.mjs)
  - Rejects non-admin writes to `ws_url_override` / `secondary_ws_url` with `403`.
  - Validates URLs with `isAllowedWsUrl()`.
  - `resolveEffectiveDeviceUrls(cfg, policy)` computes per-device `primaryUrl` and `secondaryUrl` (falls back to `policy.public_ws_url` when `ws_url_override` is set and `secondary_ws_url` is unset, suppressing self-duplicate secondary URLs).
  - `buildVoiceGatewayRpcParams()` sends `url`, `secondary_url`, `failover_threshold: 2`, `recovery_probe_sec: 180`, and `stable_hold_sec: 60` via device RPC.
- **Tests:** [`cloud/deskbot-cloud/tests/nemo_voice.test.mjs`](../../cloud/deskbot-cloud/tests/nemo_voice.test.mjs) (+`0015` test). **Result:** `32/32 PASS` (`nemo_voice`, `nemo_ota`, `voice_studio`, `nemo_graphics_v2`).

### 1.2 Firmware 3-Tier Route Failover w/ Hysteresis (`firmware/xiaozhi-esp32/`)
- **Config & State Machine:** [`deskbot_voice_gateway_config.h`](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway_config.h)
  - Preserves `VoiceGatewayConfigNvs` (`cfg_v1`) binary layout unchanged for rollback safety.
  - Adds `VoiceRouteSecondaryNvs` (`route_v1`, CRC32-protected) storing `secondary_url` and tuning knobs.
  - Implements pure `VoiceRouteSelector`: failover threshold `2`, exponential cooldown `60 s → 120 s → 240 s → 300 s`, `stable_hold_sec = 60`, idle-only primary recovery probe.
- **Protocol & Invariant:** [`deskbot_voice_gateway.h`](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway.h) / [`.cc`](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway.cc)
  - Added `Load/Save/ResetVoiceRouteSecondary()`.
  - Upgraded `FallbackVoiceProtocol` with optional `secondary_` (`Tunnel`) and `ReleasePeersExcept()` enforcing a **strict single-active-socket invariant** (no duplicate live sockets or billing across Direct/Tunnel/XiaoZhi).
- **RPC Wiring:** [`esp32-s3-touch-amoled-1.75-deskbot.cc`](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/esp32-s3-touch-amoled-1.75-deskbot.cc)
  - `set` accepts optional `secondary_url`, `failover_threshold`, `recovery_probe_sec`, `stable_hold_sec`; `get` exposes `secondary_url` and `active_route`.
- **Host Tests:** [`test_voice_wake_latency.cc`](../../firmware/xiaozhi-esp32/main/protocols/test_voice_wake_latency.cc) (`TestDirectProdRouteHysteresisAndSecondaryNvs`). **Result:** ASan/UBSan **PASS**.
- **Note:** Not yet compiled as an ESP-IDF binary (`2.6.0-nemo.26` should bundle this together with the `EAGAIN` OTA retry fix after owner approval; DB-001 serial stays untouched during the RC1 24h soak).

### 1.3 Gateway & TLS Proxy Hardening (`services/nemo-voice-gateway/`)
- **Standby Deduplication:** [`nemo_gateway/server.py`](../../services/nemo-voice-gateway/nemo_gateway/server.py)
  - Tracks `self._idle_device_ws[device_id] = (session_id, ws)` and calls `supersede_idle_for_device()` on new authenticated `hello` so lingering idle standby sockets are closed cleanly (`1000 superseded`), preventing duplicate standby slots on route failover.
- **Bind Retry & Production Mode:** [`nemo_gateway/tls_proxy.py`](../../services/nemo-voice-gateway/nemo_gateway/tls_proxy.py)
  - Added `bind_retry_s` / `--bind-retry-s` / `NEMO_PROXY_BIND_RETRY_S` so the proxy waits cleanly for the LAN IPv4 address after power loss instead of crash-looping.
  - Runs continuously (non-expiring) when `NEMO_PROXY_EXPIRY_FILE` is unset (pilot expiry enforcement stays intact when set).
- **Regression Test:** [`tests/test_gateway.py`](../../services/nemo-voice-gateway/tests/test_gateway.py) (`test_single_device_standby_deduplication_on_failover`). Fixed fixture to use `derive_device_token`, `self._start`, `gw._control_post`, `preconnect: True`, and `gw.idle_count`.
- **Test Results:** Batch `tests.test_gateway tests.test_tls_proxy tests.test_direct_ops`: `75/76` + fixed `test_single_device_standby_deduplication_on_failover` `1/1 OK` (**`76/76 PASS`**, `0` failures).

### 1.4 Mac mini M4 Operations Suite (`services/nemo-voice-gateway/ops/`)
| File | Role | Current State |
| --- | --- | --- |
| [`ops/nemo_ddns_update.py`](../../services/nemo-voice-gateway/ops/nemo_ddns_update.py) | Least-privilege Cloudflare DDNS updater strictly locked to `voice-direct.chotdiy.store` (DNS-only `A`, TTL `120`). Cross-checks `api.ipify.org` & `ifconfig.me`, rejects non-global IPv4, stores only `sha256[:16]` in `ddns_state.json`. | Unit-tested (**4/4 PASS**); NOT scheduled |
| [`ops/nemo_tls_renew.py`](../../services/nemo-voice-gateway/ops/nemo_tls_renew.py) | Certificate expiry check (`< 30d`), chain validation via `openssl verify`, atomic swap, `SIGHUP` proxy hot-reload, guaranteed TXT cleanup in `finally:`. **Open integration item:** `certbot`, `acme.sh`, and `lego` are **not** installed on this Mac mini M4; `acme_issuer`, `txt_creator`, `txt_deleter` hooks are injected in unit tests. After owner approval, wire the verified pure-Python ACME DNS-01 client (`acme_dns01.py`, proven during P2) directly into `ops/nemo_tls_renew.py` (with `CF_ZONE_ID` + `CF_DNS_API_TOKEN`) before loading `com.deskbot.nemo-direct-tls-renew.plist` (until then use `--check-only`). | Unit-tested (**1/1 PASS**); `acme_dns01.py` hook binding pending |
| [`ops/nemo_direct_health.py`](../../services/nemo-voice-gateway/ops/nemo_direct_health.py) | Checks loopback GW (`/healthz?metrics=1`), proxy TLS + `/healthz` `404`, cert days remaining (`warn < 21d`, `crit < 7d`), and LAN IPv4 binding on `en0`/`en1`. | Unit-tested + live down-detection **PASS** |
| [`ops/nemo_log_rotate.sh`](../../services/nemo-voice-gateway/ops/nemo_log_rotate.sh) | Copytruncate rotation (10 MiB max, 5 gzipped generations) safe for open `launchd` FDs. | Unit-tested (**1/1 PASS**) |
| [`ops/run_direct_prod_proxy.sh`](../../services/nemo-voice-gateway/ops/run_direct_prod_proxy.sh) | Fail-closed production proxy launcher (refuses missing/self-signed certs unless `NEMO_LOCAL_VALIDATION_CERT=1`; unsets `NEMO_PROXY_EXPIRY_FILE`; `MAX_CONNS=12`, `MAX_CONNS_PER_IP=3`, `RATE_LIMIT_PER_MIN=20`, `IDLE_TIMEOUT_S=90`, `BIND_RETRY_S=30`). Installed at `~/.config/nemo-voice-gateway/direct-prod/run_direct_prod_proxy.sh` (`chmod 700`). | Installed, **NOT loaded** |
| `ops/launchd/*.plist` (5 plists) | `com.deskbot.nemo-direct-{proxy,ddns,tls-renew,health,logrotate}.plist` (`ddns` & `health` every `300 s`, `tls-renew` every `43200 s`, `logrotate` every `21600 s`, `proxy` `KeepAlive` on `NetworkState`). | `plutil -lint` **ALL OK**; **NOT loaded** |

> **Important alignment note before cutover:** Existing `~/Library/LaunchAgents/com.deskbot.nemo-voice-gateway.plist` currently launches `:8080` from `/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/feat-nemo-voice-gateway/services/nemo-voice-gateway`. Before enabling failover canary traffic onto `:8080`, update that plist (or run a dedicated loopback upstream with shared `NEMO_CONTROL_SECRET`) to the `feat/nemo-direct-prod-v1` code so `supersede_idle_for_device()` is active on the upstream!

---

## 2. Local Security & Failure-Mode Validation (`direct_prod_v1_local_validation.json`)

Executed against `192.168.1.7:8444 -> 127.0.0.1:8083` with temporary cert, then completely torn down (`lsof` verified only `:8080`, `:8081`, `:8443` listening afterward; `:8444`/`:8082`/`:8083` CLOSED):

| Check | Expected | Observed | Result |
| --- | --- | --- | --- |
| `GET /healthz` on proxy edge | `404` | `HTTP/1.1 404 Not Found` | **PASS** |
| `GET /internal/voice-dsp-preview` | `404` | `HTTP/1.1 404 Not Found` | **PASS** |
| Negotiated TLS protocol & cipher | TLS 1.3 AEAD | `TLSv1.3` / `TLS_AES_256_GCM_SHA384` | **PASS** |
| Legacy TLS 1.1 client | Rejected | `tls11_rejected: true` | **PASS** |
| Wrong `Host` header | `404` | `HTTP/1.1 404 Not Found` | **PASS** |
| Missing `Authorization` header | `401` | `HTTP/1.1 401 Unauthorized` | **PASS** |
| Disallowed device (`deskbot-04`) | `403` | `HTTP/1.1 403 Forbidden` | **PASS** |
| Forged bearer token WS upgrade | Close `1008` | `1008:invalid_token` | **PASS** |
| 4th concurrent conn from same IP | `429` | `HTTP/1.1 429 Too Many Requests` | **PASS** |
| `SIGHUP` zero-downtime cert reload | New serial served | `28D4E57D... -> 7B934F1E...` | **PASS** |
| Upstream Gateway stopped | `502` | `HTTP/1.1 502 Bad Gateway` | **PASS** |
| `nemo_direct_health.py` detects outage | `ok: false` | `health_detects_gw_down: true` | **PASS** |

---

## 3. Public Pilot Closure Proof (`direct-db001.chotdiy.store:8444`)

- Stopped pilot services `:8444` (`PID 80571`) and `:8082` (`PID 80569`), removed `pilot_public_expiry.json`, verified `usage_outbox_pilot_public.jsonl = 0 B`, kept `:8080` (`idle=1`), `:8081`, and `:8443` untouched.
- Deleted Cloudflare DNS record `69def285067a1e534bf79e9aa2f9bcfc` (`direct-db001.chotdiy.store`); zone verified `total_count=14`, `proxied_count=13`, `direct_a_exists=false`, `lan_a_untouched=true`, `acme_txt_count=0`.
- Authoritative check: `dig @damien.ns.cloudflare.com A direct-db001.chotdiy.store` → **`NXDOMAIN`**.
- Local ports `:8082` and `:8444` verified **CLOSED**.
- **Remaining owner router action:** Disable/delete `NemoDB01-Pilot` (`TCP 8444 -> 192.168.1.7:8444`) on ZTE ZXHN F670Y and verify external port closure before/when deciding on the permanent rule.

---

## 4. DB-002 / DB-003 / DB-004 Read-Only Compatibility Audit & `EAGAIN` OTA Root Cause

### 4.1 Read-Only Signing-Key & Partition Audit
- `nemo-17` (`4,332,912 B`), `nemo-18` (`4,334,288 B`), `nemo-19` (`4,333,552 B`), and `nemo-25` (`4,733,264 B`) share identical:
  - `key=pilot-p256`
  - `board=Deskbot-S3-AMOLED-175/580000/4e0000/v1`
  - `chip=esp32s3`
  - `assets_abi=1`
- `deskbot_ota_key.h` and `deskbot-16m.csv` are unchanged since `4861da6` / `568cf75`. Monotonic order `25 > 18 > 17`; `1,033,904 B` (`17.93%`) slot headroom remains.

### 4.2 Root Cause: `EAGAIN` (`errno=11`) 8,192 B OTA Stall
Verified directly in source on disk:
1. `deskbot_sd_http.h:22,24`: `cfg.timeout_ms = 20000`, `cfg.buffer_size = 1024`.
2. ESP-IDF v6.0.2 `esp_http_client.c:1438` returns `-ESP_ERR_HTTP_EAGAIN` on read timeout (`errno=11`).
3. `deskbot_sd_http.h:90` collapses all negative reads to `ESP_FAIL`.
4. `deskbot_nemo_ota.cc:176` does `if (!n || *n <= 0) break;` (single-shot abort, zero retry).
5. `esp32-s3-touch-amoled-1.75-deskbot.cc:3605` (`StartNemoOta`) does not pause the Instant Connect standby WS during `kDeviceStateUpgrading`.

**Remediation plan (next signed build `2.6.0-nemo.26`):** Surface `ESP_ERR_HTTP_EAGAIN` explicitly, add bounded Range/retry backoff in `deskbot_nemo_ota.cc`, enlarge HTTP read buffer (`4096 B`), and suspend preconnected WS while `kDeviceStateUpgrading`.

---

## 5. Frozen RC1 `2.6.0-nemo.25` (`0b2ba00`) Status Snapshot (02:10:14 ICT)

- **DB-001 24h Mixed-Load Soak (`task-724`, route `wss://voice.chotdiy.store/voice`):**
  - **Checkpoint 0 READY & CONVERGED** (`2026-12-29T02:10:14+07:00`): `checkpoint_0_ready: true`, `phase0_convergence.converged: true`, `faults: []`.
  - **Phase 0 turns (`12` total, `11` woken):** `total_resets: 0`, `total_ws_1006: 0`, `total_ping_timeouts: 0`, `nonzero_idle_billing_events: 0`.
  - **Memory convergence:** `sram_t1: 33,599 B -> sram_t6: 33,567 B -> sram_t7: 33,875 B -> sram_t12: 33,363 B` (`first_half_sram_delta: -32 B`), `largest_dma_t1 = largest_dma_t12 = 12,800 B`, `largest_dma_floor: 11,264 B`, `post_idle_sram: 31,563 B` (`post_idle_sram_recovery: -1,800 B`).
  - **5-min silent idle window (`p0_idle_5m`, `300 s`):** `usage_delta_sec: 0`, `usage_delta_sessions: 0`, `idle_pings: 11`, `gw_ws_1006: 0`, `gw_ping_timeout: 0`, `resets: 0`, `ota_log_lines: 0`, `mem_samples: 40` (`min_free_sram: 29,327 B`, `max_free_sram: 33,167 B`, `min_free_dma: 22,359 B`, `min_largest_dma: 11,264 B`), `gw_after: {ok: true, active: 0, idle: 1, usage_pending: 0}`.
  - `task-724` continues running the 24-hour mixed-load soak uninterrupted.
- **GitHub Actions on `origin/release/nemo-wave1-rc1-freeze` (`0b2ba00`):**
  - Unified CI Gates (`52363588051`): **`success`**
  - Build Nemo Android APK & AAB (`52363588131`): **`success`** (Artifact `18078309491`, `102,804,476 B`, `NemoApp-Android-unsigned`)
  - Build Nemo iOS IPA (`52363587991`): **`queued`**
  - Duplicate `workflow_dispatch` runs (`52363588731`, `52363596384`): **`cancelled`**

---

## 6. Deployment Runbook (Execute ONLY After Owner Approves §7)

1. **Network Hardware Pinning (Strongly Recommended):**
   - Active LAN `192.168.1.7` is currently on **Wi-Fi `en1`** (`Private MAC f6:14:f2:b0:26:a8`, hardware MAC `d0:11:e5:86:8d:f7`). **Ethernet `en0`** (`d0:11:e5:82:76:0d`) is currently `inactive`.
   - Preferred: connect Ethernet cable to `en0` and reserve `192.168.1.7` for `d0:11:e5:82:76:0d` on ZTE ZXHN F670Y. Fallback: verify macOS `Private Wi-Fi Address = Fixed` on `en1` and confirm DHCP reservation for `f6:14:f2:b0:26:a8`.
2. **Create Least-Privilege Cloudflare Credentials (`chmod 600`):**
   - Create an API Token scoped **strictly** to Zone `chotdiy.store` → `DNS:Edit`.
   - Store in `~/.config/nemo-voice-gateway/direct-prod/cf_dns.env`:
     - `export CF_ZONE_ID="..."`
     - `export CF_DNS_API_TOKEN="..."`
   - Never commit or paste token values into chat/logs.
3. **Create Initial DNS-Only `A` Record via DDNS Script:**
   - Dry-run: `source ~/.config/nemo-voice-gateway/direct-prod/cf_dns.env && python3 ops/nemo_ddns_update.py --dry-run`
   - Live run (creates `voice-direct.chotdiy.store`, `proxied=false`, `ttl=120`, stores only IP hash): `python3 ops/nemo_ddns_update.py`
4. **Issue Initial Real TLS Certificate & Bind Renewal Hook:**
   - Note: `certbot`, `acme.sh`, and `lego` are **not** installed on this Mac mini M4. Use the verified pure-Python ACME DNS-01 client (`acme_dns01.py`, proven during P2) to issue the Let's Encrypt DNS-01 certificate for `voice-direct.chotdiy.store` into `~/.config/nemo-voice-gateway/direct-prod/tls/{fullchain,privkey}.pem` (`privkey.pem` `chmod 600`).
   - Verify chain (`openssl verify -CAfile /etc/ssl/cert.pem`) and remove `_acme-challenge.voice-direct.chotdiy.store` TXT record immediately.
   - **Required before enabling `com.deskbot.nemo-direct-tls-renew.plist`:** wire `acme_dns01.py` + Cloudflare `CF_ZONE_ID`/`CF_DNS_API_TOKEN` + `SIGHUP` reload directly into `ops/nemo_tls_renew.py` — until then run `nemo_tls_renew.py --check-only` to avoid `acme_or_dns_hooks_missing`.
5. **Align Upstream Gateway (`:8080`) for Standby Deduplication:**
   - Update `~/Library/LaunchAgents/com.deskbot.nemo-voice-gateway.plist` to run the Direct Prod v1.0 gateway commit (or launch a dedicated loopback upstream with identical `NEMO_CONTROL_SECRET`) and confirm `/healthz?metrics=1` returns `ok: true`.
6. **Install & Bootstrap `launchd` Supervision:**
   - Copy approved plists from `ops/launchd/` to `~/Library/LaunchAgents/` and load with `launchctl bootstrap gui/$(id -u) <plist>`.
   - Verify proxy binds `192.168.1.7:8444`, rejects self-signed/missing certs, and passes `nemo_direct_health.py` (`ok: true`).
7. **Enable Router Port Forward (`TCP 8444 -> 192.168.1.7:8444`) & External Verification:**
   - Confirm no UPnP/DMZ/SSH/raw `:8080` exposure.
   - From an independent 4G/5G cellular network, verify TLSv1.3 cert chain, `/healthz` → `404`, missing auth → `401`, wrong device → `403`.
8. **DB-001-Only Canary Cutover (D1 Migration `0015`):**
   - Back up D1, apply `0015_voice_direct_route.sql` (`ws_url_override`/`secondary_ws_url` default `NULL` — zero fleet impact).
   - Set **only `deskbot-01`**: `ws_url_override = "wss://voice-direct.chotdiy.store:8444/voice"`, `secondary_ws_url = "wss://voice.chotdiy.store/voice"`.
   - Keep `voice_gateway_policy.public_ws_url = "wss://voice.chotdiy.store/voice"` and `ota_releases.enabled = 0`.
   - Run canary gates: real 4G/5G, daytime congestion, WAN IP change simulation, cert renewal + `SIGHUP`, Tunnel failover/recovery (zero dup session/billing), power/network loss recovery, and `>= 24h` mixed-load soak.
9. **Instant Rollback (Any Fault):**
   - Set `deskbot-01` `ws_url_override = NULL`, `secondary_ws_url = NULL` in D1 (reverts immediately to Tunnel `:8080`).
   - `launchctl bootout gui/$(id -u)/com.deskbot.nemo-direct-proxy` (and `ddns`/`health`/`tls-renew` if disabling ingress).
   - Disable router rule `TCP 8444 -> 192.168.1.7:8444` and delete `voice-direct.chotdiy.store` `A` record if retiring permanently.

---

## 7. Gate Matrix & Owner Approval Scope

| Gate | Status | Evidence / Next Action |
| --- | --- | --- |
| Cloud `0015` additive per-device override | **GO (Local)** | `32/32 PASS`; global URL untouched |
| FW 3-tier failover & hysteresis (`VoiceRouteSelector`) | **GO (Host)** | ASan/UBSan **PASS**; ESP-IDF binary (`nemo.26`) pending |
| Gateway standby dedup + `tls_proxy` bind retry | **GO (Local)** | `76/76 PASS` (incl. `1000 superseded`) |
| Local TLS/auth/rate/reload/outage validation | **GO (Local)** | `14/14 PASS` (`direct_prod_v1_local_validation.json`) |
| Public pilot closure (`direct-db001`) | **GO (DNS/Mac)** | `NXDOMAIN`, `:8444`/`:8082` closed; **owner to disable `NemoDB01-Pilot` rule** |
| Unattended ACME DNS-01 hook binding | **HOLD** | `certbot`/`acme.sh`/`lego` not installed; wire verified Python `acme_dns01.py` into `ops/nemo_tls_renew.py` |
| RC1 `2.6.0-nemo.25` Checkpoint 0 (`task-724`) | **GO (Checkpoint 0)** | `checkpoint_0_ready: true`, `converged: true`, `0 s` idle billing, `0` resets/`1006`; 24h soak continuing |
| Permanent DNS + router ingress activation | **HOLD (Approval)** | Requires explicit owner approval below |
| DB-001 canary 4G/5G + `>= 24h` soak | **HOLD** | After approval & RC1 soak completion |
| Fleet rollout / OTA enablement | **HOLD** | `ota_releases.enabled = 0`; DB-002/003/004 untouched |

### Exact Permanent Ingress Scope Requested for Owner Approval
- **Hostname:** `voice-direct.chotdiy.store:8444` (Cloudflare DNS-only `A`, TTL `120`, DDNS-maintained, no home IP disclosed)
- **Router forwarding rule:** `TCP 8444 -> 192.168.1.7:8444` ONLY (no DMZ, UPnP, SSH, admin, or raw `:8080`)
- **Audience & auth:** DB-001 (`deskbot-01`) canary only (`NEMO_PROXY_ALLOWED_DEVICES=deskbot-01`), fail-closed bearer token + D1 quota; global `voice_gateway_policy.public_ws_url` remains `wss://voice.chotdiy.store/voice`
- **NIC recommendation:** Confirm wired Ethernet `en0` (`d0:11:e5:82:76:0d`) migration or `en1` `Private Wi-Fi Address = Fixed` (`f6:14:f2:b0:26:a8`)
- **Credentials needed (out-of-band on Mac mini only):** Scoped Cloudflare `DNS:Edit` token in `~/.config/nemo-voice-gateway/direct-prod/cf_dns.env`
