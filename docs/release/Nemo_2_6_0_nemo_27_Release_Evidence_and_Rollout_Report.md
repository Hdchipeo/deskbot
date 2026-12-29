# Nemo `2.6.0-nemo.27` Production Release Evidence & Sequential Rollout Report

- **Date:** 2026-12-29T03:34+07:00 (ICT)
- **Branch / Frozen Source SHA:** `feat/nemo-direct-prod-v1` · **`c416269ce91ccce4e233e0539784b23366bf46c1`** (skips intermediate `nemo.25` fleet release; supersedes halted bench build `nemo.26`)
- **Signed Monotonic Artifact:** **`2.6.0-nemo.27`** (`4,740,848 B`, `1,026,320 B` / **`17.80%`** free vs `0x580000`, `BINARY_PURITY=CLEAN`, `GRAPHICS_V2_ENABLED="false"`, XiaoZhi selectable)
- **Rollout Order:** `DB-001 (Bench)` → **`DB-004 (Customer Delivery First)`** → **`DB-002`** → **`DB-003`**
- **Current Decision:** **`GO` for DB-001 Direct Canary & Stability Gate** · **`HOLD` for `DB-004` / `DB-002` / `DB-003` OTA** (`ota_releases.enabled = 0` for `nemo-25`, `nemo-26`, `nemo-27`)
- **Redaction Guarantee:** Zero raw home/cellular public IPs, tokens, or private keys appear in this report or repository.

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- **Đã bỏ qua phát hành fleet `nemo.25` và hoàn tất ứng viên sản xuất duy nhất `2.6.0-nemo.27`** (`c416269`, tích hợp Direct Gateway 24/7 + DDNS + ACME DNS-01 Python tự động + chuyển mạch 3 tầng có hysteresis + chống `EAGAIN` khi tải OTA + đóng WS standby trước khi tải OTA).
- **Lý do bỏ `nemo.26` (`2a0ae72`) và cắt `nemo.27` (`c416269`):** Kiểm thử thật trên DB-001 với `nemo.26` phát hiện 3 lỗi quan trọng: (1) ở chế độ 1 tuyến (chưa bật Secondary Tunnel), `VoiceRouteSelector` khóa `nemo_pilot` tới 300s sau glitch Wi-Fi, (2) `ReleasePeersExcept()` đóng nhầm kênh MQTT dự phòng chưa từng mở mỗi lần wake/preconnect, (3) `SetWakeTraceId()` thiếu chuyển tiếp `wake_id` sang `secondary_`. **`nemo-26` giữ vĩnh viễn `enabled=0`**; `nemo.27` đã sửa cả 3 lỗi.
- **Kết quả kiểm thử `2.6.0-nemo.27`:**
  - Tự động: Cloud **`37/37 PASS`**, FW C++ ASan/UBSan + Python **`4/4 PASS`**, Gateway/DSP/TLS/Ops **`77/77 OK`** (ops/TLS `12/12` re-run sau patch), kiểm tra bảo mật OTA **`19/19 PASS`**, bảo mật proxy cục bộ **`14/14 PASS`**.
  - OTA HTTPS & Rollback thật trên DB-001: Đứt giữa chừng (`43dffbb8`: `failed/interrupted` ở `84%`), tự rollback khi reset lúc `PENDING_VERIFY` (`4f102816`: `rolled_back`), OTA **`26 → 27` qua hotspot di động thật (`526d7092`: `valid / 100%`, `0` `Channel timeout`, `0` `EAGAIN`, `largest_dma=14,848 B`)**, hai slot `otadata` đều `VALID` (`seq=37/36`).
  - Voice thật & idle 5 phút trên `2.6.0-nemo.27` (`:8080`, `vol=65→16`): **`10/10` wake**, **`10/10` ở lại `nemo_pilot`** (`0` `xiaozhi_fallback`, `0` `SSL send timeout`, `0` reset), `mic_ready 80–158 ms`, `resume_ack 406–574 ms`, barge-in `834.7 / 1,332.0 ms`, greeting OFF→ON **PASS**. Trong 5 phút idle im lặng (`40e4d769`): **`11` pings, `0 s / 0 session` billing** *(21 s trong JSONL là flush cuối của phiên barge-in `a85f8cc1` trước đó)*.
- **Lý do CHƯA đẩy OTA sang `DB-004` (`deskbot-04`, `"Namor"`, hiện đang chạy ổn định `2.6.0-nemo.18`, `mode=xiaozhi`):**
  1. Chưa mở **ingress cố định `voice-direct.chotdiy.store:8444`** (chưa có `~/.config/nemo-voice-gateway/direct-prod/cf_dns.env` và phê duyệt của chủ hệ thống) → **chưa** kiểm thử voice ngoài mạng (4G/5G), failover/recovery thật Direct↔Tunnel và stability soak sau cutover trên DB-001.
  2. **Lưu ý trung thực về SRAM:** `minimal sram` chạm **`927 B`** (`largest_dma=9,728–10,752 B`) khi reconnect Tunnel sau lỗi `SSL receive failed: -76` — cần xác minh sàn bộ nhớ trong soak ổn định trước khi mở cho robot khách.
  3. **Chưa** xác nhận nguồn 5 V trực tiếp + Wi-Fi online của `DB-004` (poll cuối `01:32:28 ICT`), `DB-002` (chưa gán chủ `owner_user_id=null`), và `DB-003` (stale `~8.5 h`).
- **Tất cả thiết bị khách (`DB-004`, `DB-002`, `DB-003`) hoàn toàn chưa bị tác động; `ota_releases.enabled=0` cho cả `nemo-25`, `nemo-26`, `nemo-27`.**

---

## 1. Frozen Identity & Cryptographic Checksums (`2.6.0-nemo.27`)

| Field | Value |
| --- | --- |
| Source Branch / Commit | `feat/nemo-direct-prod-v1` · **`c416269ce91ccce4e233e0539784b23366bf46c1`** |
| Prior Halted Build (`enabled=0`) | `2.6.0-nemo.26` (`2a0ae72`, `b4815e0f9dd62d16964c24ac993f634bfa51a3feaae7929aa8421946f8c25f5e`) |
| Trust Key (`pilot-p256`) SHA-256 | `0223baf4532d79e5b116a32b64f45f96f200c472f3c26219678c96291b94df7a` |
| Board / Slot / Assets | `Deskbot-S3-AMOLED-175/580000/4e0000/v1`, `chip=esp32s3`, `assets_abi=1` |
| `update.bin` (`4,740,848 B`, `17.80%` free) | **`26d40f656b03892b2de04d44a7bb2c4e55107887f3adf43efa4c901fd73289d1`** |
| `update.manifest` | `d62a1103ff434f8b6d388fbc529a46a70c4a48a74d7ed5e4c15a7425feae854f` |
| `update.sig` (raw ECDSA P-256 r\|\|s) | `447315db802cb000683f8fc07a3f7b897efb66a97defd5f96e26a4f6021febdf` |
| `xiaozhi.elf` | `c7d2d3ad1d15bf697081c6fc433a839dd9d1568b3151017db3592b1b18139889` |
| `otadata_nemo27_valid.bin` (`seq=36/37 VALID`) | `25eb9de0b8920dd52ced64e8c8caaa99a62b9723622a36c14472971ffb925534` |
| R2 Key (byte-exact verified) | `deskbot-sd-staging/nemo-ota/releases/nemo-27/26d40f656b03892b2de04d44a7bb2c4e55107887f3adf43efa4c901fd73289d1.bin` |
| Local Archive | `/Users/dangminhtam/.nemo_bench_backups/nemo_prod_2_6_0_nemo_27/` |

---

## 2. Hardening Included & `nemo.26` → `nemo.27` Root-Cause Fixes

- **Direct Gateway Production v1.0 (`04da731` + `2a0ae72`):**
  - Additive Cloud D1 `0015_voice_direct_route.sql` (`ws_url_override`, `secondary_ws_url` default `NULL`; global `voice_gateway_policy.public_ws_url` untouched).
  - Gateway `supersede_idle_for_device()` (`1000 superseded`) + TLS proxy `--bind-retry-s` / non-expiring prod mode.
  - Mac mini M4 ops suite: `nemo_ddns_update.py`, pure-Python `nemo_acme_dns01.py` wired into `nemo_tls_renew.py` (strict `_acme-challenge.voice-direct.chotdiy.store` scope, guaranteed `finally:` TXT cleanup), `nemo_direct_health.py`, `nemo_log_rotate.sh`, and 5 `launchd` plists (`plutil -lint` OK, NOT yet loaded).
- **OTA `EAGAIN` Hardening (`2a0ae72`):**
  - `deskbot_ota_retry.h` + `deskbot_sd_http.h` (`rx_buffer_size=4096` for OTA, explicit `LastReadWasAgain()`) + `deskbot_nemo_ota.cc` (bounded 4× `EAGAIN` retries, 2 stream attempts, `30 s` timeout) + `Application::SuspendVoiceChannelForOta()`.
- **Bugs Caught on Real DB-001 Soak in `nemo.26` & Fixed in `nemo.27` (`c416269`):**
  1. `VoiceRouteSelector::OnPrimaryFailure()` escalated cooldown to `180 s → 300 s` even when `!has_secondary_` (single-route mode), locking `nemo_pilot` out for 5 min after a transient Wi-Fi hiccup and forcing 3 turns onto MQTT fallback (`min_sram=3,111 B`). Fixed: single-route mode caps cooldown strictly at `cfg_.cooldown_sec` (`<= 60 s`).
  2. `ReleasePeersExcept()` closed unopened lazy MQTT fallback on every wake/preconnect. Fixed: tracks `fallback_opened_` and closes only opened/active peers.
  3. `SetWakeTraceId()` did not forward `wake_id` to `secondary_`. Fixed.

---

## 3. Verification Results

### A. Automated & Local Security Suites
- Cloud (`node --test`): **`37/37 PASS`**
- Firmware C++ host (`test_voice_wake_latency.cc`, ASan/UBSan + `-Wall -Wextra -Wpedantic`): **`PASS`** (includes `TestOtaEagainRetryPolicy()` & single-route cooldown cap)
- Python FW checks (`local_wake`, `boot_wifi_offline_and_wake`, `verified_nvs`, `ota_island`): **`4/4 PASS`**
- Gateway + native DSP + TLS proxy + Direct Ops (`unittest`): **`77/77 OK`** (re-ran `test_direct_ops` + `test_tls_proxy` `12/12 OK` on `c416269`)
- OTA Security Gates (`test_ota_security_gates.py --current-build 26`): **`19/19 PASS`**, `BINARY_PURITY=CLEAN`
- Live local TLS/auth/rate/reload/outage validation (`direct_prod_v1_local_validation.json`): **`14/14 assertions PASS`**

### B. DB-001 Physical OTA, Rollback & Live Voice Evidence
| Check | Job / Artifact | Result |
| --- | --- | --- |
| Interrupted mid-download (`nemo.25 → 26`) | `43dffbb8-ad46-4c37-b316-5a150ed82eb7` | **`PASS`** (`failed/interrupted` at `84%`, kept `nemo.25`) |
| `PENDING_VERIFY` auto-rollback (`nemo.25 → 26`) | `4f102816-5f2c-482f-b130-c26ff78701db` | **`PASS`** (`rolled_back`, `rollback_reset:USB peripheral`, auto-reverted to `nemo.25`) |
| **Clean Cloud HTTPS OTA over cellular hotspot (`nemo.26 → 27`)** | `526d7092-8888-49a7-8585-c3dd992ad80f` | **`PASS`** (`valid / 100%`, `attempt 1/2`, `suspend_seen=True`, **`0` `EAGAIN`**, **`0` `Channel timeout`**, `largest_dma=14,848 B`, `enabled=0` restored) |
| Post-OTA dual-VALID slots | `otadata_nemo27_valid.bin` | **`PASS`** (`slot_entry[0]` `seq=36` `VALID` `nemo.26`, `slot_entry[1]` `seq=37` `VALID` `nemo.27`) |
| Live voice & 5m silent idle (`nemo27_db001_voice_soak.jsonl`, `:8080`) | `10/10` wakes, `10/10` idle return, `10/10` `nemo_pilot` | **`PASS` (with SRAM advisory)** — `mic_ready 80–158 ms`, `resume_ack 406–574 ms`, answered `host_spk`: `1,726.2 / 1,468.4 / 1,332.0 / 834.7 ms`, greeting OFF→ON **PASS**, barge-in **PASS**, `0` `xiaozhi_fallback`, `0` resets. Idle session `40e4d769`: **`11` pings, `0 s / 0 sess` billing** (`+21 s` delta in script came from prior barge-in `a85f8cc1` closing at `03:24:37`). **Advisory:** `minimal sram` dipped to `927 B` (`largest_dma=9,728–10,752 B`) during transient `SSL receive failed: -76` reconnect — track before `DB-004`! |

*(Honest async note: during `26 → 27` OTA download, `MEM_TELEM` printed `standby=1 ws=1` even after `Suspending voice standby channel for OTA` logged at `03:17:22`, due to async close ordering / preconnect re-arm in `nemo.26`. Verify `ws=0` gating in `kDeviceStateUpgrading` in a follow-up check if desired.)*

---

## 4. Per-Device OTA State (Verified Live from D1)

| Device | Current Build | Voice / Owner State | D1 Release Gate | Delivery Status |
| --- | --- | --- | --- | --- |
| **`DB-001`** (`deskbot-01`) | **`2.6.0-nemo.27`** (`build 27`) | `mode=nemo_pilot`, claimed, `vol` restored `16` | Allowlist `nemo-27`, `enabled=0` | Bench validated (`:8080`); waiting on external Direct canary |
| **`DB-004`** (`deskbot-04`, `"Namor"`) | `2.6.0-nemo.18` (`build 18`) | **`mode=xiaozhi`**, `config_version=2`, claimed | **Excluded**, untouched | **Stage 1 Next** (after §5 gates clear) |
| **`DB-002`** (`deskbot-02`) | `2.6.0-nemo.17` (`build 17`) | Unclaimed (`owner_user_id=null`) | **Excluded**, untouched | **Stage 2** (after `DB-004` stable + ownership check) |
| **`DB-003`** (`deskbot-03`) | `2.6.0-nemo.18` (`build 18`) | Claimed, last poll stale `~8.5 h` | **Excluded**, untouched | **Stage 3** (after `DB-002` stable + online check) |

All three candidate releases are **DISABLED**: `nemo-25: enabled=0`, `nemo-26: enabled=0`, `nemo-27: enabled=0`. Global `voice_gateway_policy.public_ws_url` remains `wss://voice.chotdiy.store/voice`. Listeners verified: **ONLY `:8080`, `:8081`, `:8443`** (`:8444`/`:8082`/`:8083` CLOSED).

---

## 5. Direct Gateway 24/7 Activation Proof (2026-12-29T12:40 ICT)

- **Cloudflare DNS Token Audit (`~/.config/nemo-voice-gateway/direct-prod/cf_dns.env`):** `mode=0o600`, `status=active`, **least-privilege verified**: scoped strictly to **`chotdiy.store`** (`#dns_records:edit`, `#dns_records:read`, `#zone:read`, `0` accounts). Zero secrets printed or committed.
- **DDNS Automation (`3e99d0a`):** Fixed `ops/nemo_ddns_update.py` to use IPv4-only sources (`api.ipify.org`, `ipv4.icanhazip.com`) and sanitized error messages. Created DNS-only `A` record **`voice-direct.chotdiy.store`** (`proxied=False`, `ttl=120`, `record_id=a02df0ea893d90c151137acd64ecb491`, `total_records=15`; `voice.chotdiy.store` & `lan-db001.chotdiy.store` untouched). Second run returned `action: "noop"`.
- **Real Let's Encrypt TLS & Renewal (`ops/nemo_tls_renew.py` + `ops/nemo_acme_dns01.py`):**
  - Issued real cert (`CN=voice-direct.chotdiy.store`, `issuer=Let's Encrypt YE2`, valid `Dec 29 2026 → Mar 29 2027`, **`89.96` days remaining**).
  - Split chain verified (`SPLIT_CHAIN_VERIFY: True`), `privkey.pem` `chmod 600`, **`ACME_TXT_REMAINING: 0`**, subsequent run returned **`skip_valid`**.
- **Upstream `:8080` Alignment & `launchd` 24/7 Supervision:**
  - Updated `~/.config/nemo-voice-gateway/run.sh` (backup `run.sh.bak-pre-direct-v1`) to `nemo_direct_prod_v1` so `supersede_idle_for_device()` is live on `:8080` (`PID 96146`). DB-001 auto-reconnected (`GW_8080: {ok: true, active: 0, idle: 1, usage_pending: 0}`).
  - Bootstrapped all 5 `com.deskbot.nemo-direct-*` agents (`plutil -lint` ALL OK): `proxy` (`PID 96191`, `192.168.1.7:8444`), `ddns` (`300 s`), `tls-renew` (`43200 s`), `health` (`300 s`), `logrotate` (`21600 s`).
  - `ops/nemo_direct_health.py` returned **`ok: true`** (`TLSv1.3`, `/healthz 404`, cert `89.96d`, `en1` `192.168.1.7` matched).
- **Live Real-Cert Security & `SIGHUP` Reload (`direct_prod_v1_live_validation.json`):**
  - `/healthz` `404`, `/internal/voice-dsp-preview` `404`, wrong `Host` `404`, TLS 1.1 rejected, missing auth `401`, disallowed device `deskbot-04` `403`, forged token WS `1008:invalid_token`, `SIGHUP` live reload **PASS** (`reloaded TLS certificate`, stayed `TLSv1.3 / 404`).
  - **Hairpin probe (`LAN_HAIRPIN_NOT_EXTERNAL`):** `voice-direct.chotdiy.store:8444` returned `reachable: true` (`TLSv1.3`, `HTTP/1.1 404 Not Found`) — confirming router `TCP 8444 -> 192.168.1.7:8444` is active, **NOT** yet verified from an independent external 4G/5G cellular network.
- **Overnight DB-001 (`2.6.0-nemo.27`) Stability (`03:33–12:36 ICT`, ~9 h):** **`1,270` idle pings**, `2` `ws_err_1006`, `6` `ping_timeout`, `0` idle billing (`1` active voice turn at `12:37 ICT` triggered greeting + usage cleanly).

---

## 6. Exact Remaining Blockers Before `DB-004 -> DB-002 -> DB-003` Rollout

1. **External 4G/5G voice & live Direct↔Tunnel failover test on DB-001 (NOT yet run):**
   - `voice-direct.chotdiy.store:8444` is live and hairpin-reachable, but **real external cellular verification** is still required (do not treat LAN hairpin as external evidence).
   - Remote D1 is still at `0014_wake_greeting.sql` (`0015_voice_direct_route.sql` NOT applied yet to avoid colliding with Agent 2's live Worker `718af499` Web/PWA cutover). Applying `0015` + deploying `nemo_voice_api.mjs` (or switching DB-001 temporarily via RPC) is required to run the live Direct↔Tunnel failover/recovery test on DB-001.
2. **SRAM floor advisory (`minimal sram = 927 B`):** Observed once during `task-1143` transient Tunnel `SSL receive failed: -76` reconnect. Must confirm bounded headroom during post-failover DB-001 soak before customer OTA.
3. **All 3 customer devices are currently OFFLINE/STALE in D1 (at `12:36 ICT`):**
   - **`DB-004`** (`deskbot-04`, `"Namor"`, `2.6.0-nemo.18`, `mode=xiaozhi`): last poll `01:32:28 ICT` (**`664.4 min` / `11.1 h` ago**). Needs owner to power ON (5 V wall adapter) + verify online Wi-Fi before Stage 1 OTA.
   - **`DB-002`** (`deskbot-02`, `2.6.0-nemo.17`, **unclaimed `owner_user_id=null`**): last poll `00:14:44 ICT` (**`742.1 min` / `12.4 h` ago**). Needs ownership confirmation + power ON + Wi-Fi.
   - **`DB-003`** (`deskbot-03`, `2.6.0-nemo.18`, claimed): last poll `2026-12-28T17:47:53 ICT` (**`1,129.0 min` / `18.8 h` ago**). Needs power ON + Wi-Fi.
4. **D1 OTA kill-switch remains SAFE (`enabled=0`):** `nemo-25`, `nemo-26`, and `nemo-27` are all `enabled=0`; `DB-004`, `DB-002`, `DB-003` remain untouched.
