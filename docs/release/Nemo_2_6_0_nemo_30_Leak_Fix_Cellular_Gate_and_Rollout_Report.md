# Nemo `2.6.0-nemo.30` Root-Cause SRAM/DMA Leak Fix, Cellular & Service-Recovery Gate, and Fleet Rollout Report

- **Date:** `2026-12-29T15:25+07:00`
- **Branch:** `feat/nemo-direct-prod-v1`
- **Active DB-001 Firmware:** **`2.6.0-nemo.30`** (`NEMO_BUILD_NUMBER=30`, `update.bin` SHA-256 `065bb9a8c839fc07eb930b20eed25cf0e16e3a562a301ba25063aa4d921546c2`, `enabled=0`)
- **Live Cloud Worker (100%):** **`4fc44cb7-6562-4c81-8f82-b0c16186af86`** (rollback pins: `3c01d3d4-bc64-4f98-885e-50b38f272336`, `718af499-05d2-4da2-a401-220ca735d91e`; D1 bookmark: `000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`)
- **Shared Production Services:**
  - Tunnel Gateway `:8080` (`com.deskbot.nemo-voice-gateway`): **`PID 96146`** — **NEVER stopped or restarted.**
  - Direct TLS Proxy `:8444` (`com.deskbot.nemo-direct-proxy`): respawned from `PID 99422` → **`PID 8686`** in `1.02 s` during unattended `SIGKILL` recovery test; deny file cleanly absent.
- **Overall Fleet Rollout Decision:** **`HOLD` on `DB-004 → DB-002 → DB-003`** (`nemo-25..30` all `enabled=0`; `nemo-30` allowlist = `['deskbot-01']` only). The critical internal SRAM/DMA leak is **100% fixed and proven on hardware**, while two operational gates remain before starting `DB-004` OTA.

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- **Đã phát hiện và sửa tận gốc lỗi rò rỉ SRAM/DMA nghiêm trọng của ESP-IDF v6.0.2** trước khi đẩy ra robot khách:
  - Khi kiểm tra `2.6.0-nemo.28` trên hotspot 4G/5G độc lập (`iP Chót nè 👀`), bộ nhớ nội bộ giảm đều từ **`33,131 → 26,811 B`** (`-6,320 B`), `largest_dma` giảm **`12,800 → 10,240 B`** (`-2,560 B`), và tiếp tục tụt **`~196–204 B` mỗi 30 giây** ngay cả khi đứng yên (mỗi lần poll OTA HTTPS).
  - Nguyên nhân gốc: `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y` (bắt buộc giữ vì Cloudflare dùng chuỗi `GTS Root R4 → GlobalSign Root CA`) gọi `esp_crt_ca_cb_callback()`, cấp phát `subject_raw.p` và các RDN `oid.p`/`val.p` (`<=256 B` → chui vào internal SRAM/DMA) nhưng để `raw.p == NULL`, khiến `mbedtls_x509_crt_free()` chỉ giải phóng nông và **làm rò rỉ vĩnh viễn ~200 B/TLS**.
  - **Không flash `nemo.29`** vì giải mã lệnh `CALL8` trên `xiaozhi.elf` phát hiện 5 lệnh gọi `mbedtls_x509_crt_free()` cùng translation unit (`x509_crt.c.obj`) bỏ qua GNU `ld --wrap`.
  - Đã phát hành **`2.6.0-nemo.30`** với bản vá không thể bỏ qua (`-Wl,--wrap=mbedtls_ssl_conf_ca_cb` qua `esp_crt_bundle.c.obj`), gom toàn bộ bộ đệm chứng chỉ tổng hợp vào 1 vùng **`mbedtls_calloc()` trên PSRAM** gán vào `raw.p` (`own_buffer=1`) để hàm `mbedtls_x509_crt_free()` gốc tự động thu hồi sạch 100%. Đã kiểm chứng trực tiếp mã máy (`esp_crt_bundle_attach` chỉ trỏ `0x4205c280 __wrap_mbedtls_ssl_conf_ca_cb`).
- **Kết quả đo trên phần cứng DB-001 (`2.6.0-nemo.30`):**
  - OTA Cloud HTTPS `28 → 30` qua hotspot di động thật: **`valid / 100%`**, `suspend_seen=True`, **`0` `EAGAIN`**, **`0` `Channel timeout`**.
  - **Bộ nhớ phẳng hoàn toàn (hết sạch leak):** `T0=33,675 B` → `T1=33,655 B` (`-20 B`) → 5× reconnect `C1..C5 = 33,631 → 33,659 B` (**`+28 B`** vs `-1,800 B` ở `.28`) → 4 mẫu idle liên tiếp qua 4 lần poll OTA 30s: **`33,651 / 33,651 / 33,651 / 33,651 B`** (**độ trôi `0 B`**), `largest_dma = 12,800 B` xuyên suốt (**giảm `0 B`**), **`0` lỗi cấp phát**.
  - Khôi phục dịch vụ tự động (`SIGKILL` proxy `:8444`): `launchd` tự bật lại **`PID 99422 → 8686` trong `1.02s`**, DB-001 tự kết nối lại sau `~5s`, `:8080` (`PID 96146`) không hề bị chạm tới.
  - Rollback đã xác thực mật mã (`pilot-p256`): **`2.6.0-nemo.25`** (`d7acadd4...`, `enabled=0` trong D1) và firmware gốc trên slot phụ của robot khách (`2.6.0-nemo.18`/`17`). Loại trừ `.26/.27/.28/.29`.
  - Đã bắt nguyên văn JSON **`voice_route_sync_ack`** qua `wrangler tail` (`ok: true`, Direct primary + Tunnel secondary, `has_token: true`).
- **Lý do giữ `HOLD` chưa đẩy OTA `DB-004 → DB-002 → DB-003`:**
  1. Ở lượt reboot của `nemo.30` (`15:08 ICT`), hotspot **`iP Chót nè 👀`** không xuất hiện trong scan Wi-Fi nên DB-001 quay lại `Minh Tam` (`HOME_NAT_HAIRPIN`). Cần 1 lượt xác nhận ngắn `nemo.30` sau reboot trên hotspot 4G/5G độc lập (đã chứng minh trên `.28`, chưa chứng minh lại trên `.30`).
  2. Trạng thái đội máy thực tế lúc `15:21 ICT`: **`DB-004`** đang stale **`28.6 phút`** (`> 15m` — cần bật nguồn/Wi-Fi), **`DB-002`** chưa claim (`claimed=0`, online `1.7m`), **`DB-003`** offline **`1,293.9 phút`** (~21.5 giờ).
- **Bước tiếp theo rất ngắn để lên `GO`:**
  1. Bật hotspot `iP Chót nè 👀` cạnh DB-001 và xác nhận `nemo.30` giữ được kết nối `independent_external_cellular` sau reboot (1 lượt voice Direct + 1 lượt failover).
  2. Bật nguồn/Wi-Fi `DB-004` (`stale_min <= 15`) → chạy OTA mục tiêu **`DB-004` trước** (giữ nguyên `mode=xiaozhi`, NVS, SD, chủ sở hữu), sau đó mới tới `DB-002` (khi đã claim) và `DB-003` (khi online).

---

## 1. Problem Understanding & Root Cause of the `nemo.28` Internal SRAM/DMA Leak

During strict convergence testing of `2.6.0-nemo.28` on DB-001 over an independent cellular hotspot (`iP Chót nè 👀`, `scratch/pilot_results/nemo28_cellular_convergence_gate.jsonl`), DB-001 exhibited a monotonic downward drift in internal SRAM/DMA:

- Post-reboot settled baseline `T0`: `free_sram = 33,131 B`, `free_dma = 25,799 B`, `largest_dma = 12,800 B`
- Post failover/recovery `T1`: `free_sram = 31,039 B` (`-2,092 B`), `largest_dma = 10,752 B`
- Spaced reconnects `C1..C5`: `30,667 → 30,231 → 29,631 → 27,099 → 28,867 B` (`-1,800 B` across 4 cycles, `~450 B/reconnect`)
- Silent idle `T2` samples: `27,423 → 27,223 → 25,047 → 27,015 → 26,811 B` (**`-196..-204 B` every 30 s** matching the 30-second HTTPS OTA poll interval)
- Live post-run reading at uptime `1044s`: `free_sram = 25,391 B`, `free_dma = 18,059 B`

### Exact Source-Level Root Cause (ESP-IDF `v6.0.2`)

1. `firmware/xiaozhi-esp32/sdkconfig.defaults:25` enables `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y`.
   - **Why disabling it was rejected:** Live `openssl s_client -showcerts` checks confirmed `deskbot-api.chotdiy.store:443` and `voice.chotdiy.store:443` serve `GTS Root R4` cross-signed by `GlobalSign Root CA` (which is absent from `cacrt_all.pem`), and `voice-direct.chotdiy.store:8444` serves `ISRG Root X2` cross-signed by `ISRG Root X1`.
2. In `esp-idf-v6.0.2/components/mbedtls/esp_crt_bundle/esp_crt_bundle.c:470-550`, `esp_crt_ca_cb_callback()` allocates a synthetic CA `mbedtls_x509_crt` with `raw.p == NULL` and populates `subject_raw.p` plus every subject RDN's `oid.p` and `val.p` via `calloc()`. Because all of those chunks are `<= 256 B`, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=256` routes them into **internal SRAM/DMA**.
3. Upstream `mbedtls_x509_crt_free()` (`x509_crt.c:3203-3220`) calls `mbedtls_asn1_free_named_data_list_shallow(subject.next)` and only frees `raw.p` (when `own_buffer != 0`). It **never frees `subject_raw.p` or any `oid.p`/`val.p`**, permanently leaking `~196–204 B` of internal SRAM/DMA per TLS handshake.

### Why `2.6.0-nemo.29` Was Stopped Pre-Flash (Zero-Bypass Audit)

Candidate `2.6.0-nemo.29` (`b3f135c3...`, D1 `enabled=0`) initially wrapped `mbedtls_x509_crt_free` via `-Wl,--wrap=mbedtls_x509_crt_free`. Disassembly/Xtensa `CALL8` decoding on `build/xiaozhi.elf` proved all **5** calls to `mbedtls_x509_crt_free()` inside `x509_crt_verify_restartable_ca_cb$isra$0` (`0x422573b6`, `0x422575a0`, `0x422575c2`, `0x42257913`, `0x42257926`) resolved directly to `0x422567ec` (real `mbedtls_x509_crt_free`), because GNU `ld --wrap` only rewrites undefined cross-TU references. `nemo.29` was **never flashed** and remains permanently `enabled=0`.

### Zero-Bypass Fix in `2.6.0-nemo.30`

- Files changed:
  - [`deskbot_crt_leak_fix.c`](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_crt_leak_fix.c): wraps cross-TU `mbedtls_ssl_conf_ca_cb()` (`esp_crt_bundle.c.obj` → `ssl_tls.c.obj`). `DeskbotCaCbProxy` intercepts returned synthetic CA certs (`raw.p == NULL && subject_raw.p != NULL`), repacks `subject_raw.p` and all `dn->oid.p`/`dn->val.p` into a single `mbedtls_calloc(1, total)` arena (PSRAM under `CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`), frees the small internal-DMA allocations immediately, and assigns `raw.p = arena; raw.len = total; own_buffer = 1` so upstream `mbedtls_x509_crt_free()` zeroizes and frees the entire arena automatically.
  - [`main/CMakeLists.txt`](../../firmware/xiaozhi-esp32/main/CMakeLists.txt): links `-Wl,--wrap=mbedtls_ssl_conf_ca_cb -Wl,-u,__wrap_mbedtls_ssl_conf_ca_cb`.
  - [`deskbot_voice_gateway.cc`](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/deskbot_voice_gateway.cc): adds explicit `Opened Nemo Primary Direct channel (preconnect)` / `Opened Nemo Secondary Tunnel channel (preconnect)` logs.
- **ELF Proof:** `esp_crt_bundle_attach` literal pool contains `0x4205c280` (`__wrap_mbedtls_ssl_conf_ca_cb`) and does **not** contain `0x42301ed8` (real `mbedtls_ssl_conf_ca_cb`). **`ZERO_BYPASS_VERIFIED=YES`**.

---

## 2. Exact Artifact Identities & Verified Rollback Matrix

| Artifact | Size (B) | `update.bin` SHA-256 | D1 `enabled` | Role / Status |
|---|---:|---|---:|---|
| **`2.6.0-nemo.30`** | `4,741,968` | `065bb9a8c839fc07eb930b20eed25cf0e16e3a562a301ba25063aa4d921546c2` | `0` | **Active DB-001 candidate** (`deskbot-01` only, `19/19` OTA security gates PASS, `BINARY_PURITY=CLEAN`, `ZERO_BYPASS_VERIFIED=YES`) |
| `2.6.0-nemo.29` | `4,741,792` | `b3f135c34d7bb0d3dfdcc17f32307338d9af9c22243acc9e6e103e6dbb224461` | `0` | **Superseded / never flashed** (same-TU `CALL8` bypass caught pre-flash) |
| `2.6.0-nemo.28` | `4,741,472` | `0855017bff8a81d0b1bb3e3ed721d9d4ee9c4ec59c4866755057f641cde0ed02` | `0` | **Superseded** (caught ESP-IDF v6.0.2 cross-signed cert SRAM/DMA leak) |
| `2.6.0-nemo.27` | `4,740,848` | `26d40f656b03892b2de04d44a7bb2c4e55107887f3adf43efa4c901fd73289d1` | `0` | **Rejected / superseded** (missing recovery probe, `min_sram=739 B`, `WKT` label bug) |
| `2.6.0-nemo.26` | `4,740,400` | `b4815e0f9dd62d16964c24ac993f634bfa51a3feaae7929aa8421946f8c25f5e` | `0` | **Rejected / superseded** (300s single-route lockout) |
| **`2.6.0-nemo.25` (RC1)** | `4,733,264` | `d7acadd412b8474dc58ea8e30f60b51434b467f57a5fb11e5e9b92c55655700a` | `0` | **Verified known-good rollback archive** (`pilot-p256` ECDSA verified, `SHA256SUMS.txt` OK, registered in D1/R2) |
| Customer resident `.18` / `.17` | — | `37618508...` / `dff38cca...` | `1` | Automatic ESP-IDF `PENDING_VERIFY` dual-slot rollback targets on `DB-004`/`DB-003` (`.18`) and `DB-002` (`.17`) |

- `nemo.30` Archive (`~/.nemo_bench_backups/nemo_prod_2_6_0_nemo_30/SHA256SUMS.txt`):
  - `update.manifest`: `ddae29310fdcf3e72d9233353f41e7bdaf403986b97c43b1b34d09f10d0f798e`
  - `update.sig`: `ee22b46964f4128887e23c3593fe9cd8b6d13de2ed2b230a9d8c73c537a18be6`
  - `xiaozhi.elf`: `0c14f8adb3b3dbe743c24da4b7df496110ab2ace8600d7004d6a431165fdc8a1`
- Host checks: `test_voice_gateway` (ASan/UBSan) `PASS`, `test_local_wake.py` `PASS`, `test_verified_nvs.py` `PASS`.
- DB-001 Cloud HTTPS OTA `28 → 30` over cellular hotspot (`job bbea21d1-29fc-4736-9285-8d98ab6ff3d8`): **`state='valid'`, `progress=100`, `build_number=30`, `suspend_seen=True`, `eagain_seen=0`, `chan_timeout_seen=0`**.

---

## 3. Before vs After: Internal SRAM/DMA Convergence Proof (`nemo.28` vs `nemo.30`)

| Phase / Metric | `nemo.28` (Leaking, cellular) | **`nemo.30` (Fixed, hairpin)** | Delta / Proof |
|---|---:|---:|---|
| `T0` settled `free_sram` (`standby=1 ws=1`) | `33,131 B` | **`33,675 B`** | Clean baseline |
| `T1` post-failover+recovery `free_sram` | `31,039 B` (`-2,092 B`) | **`33,655 B`** (`-20 B`) | **Leak eliminated** |
| `C1 → C5` spaced reconnects `free_sram` | `30,667 → 28,867 B` (`-1,800 B`) | **`33,631 → 33,659 B` (`+28 B`)** | **Zero reconnect leak** |
| `T2` samples 1..4 (30s apart, 4 OTA polls) | `27,423 → 27,223 → 25,047 → 27,015 → 26,811 B` (`-196..-204 B/30s`) | **`33,651 / 33,651 / 33,651 / 33,651 B`** | **`0 B` drift per 30s TLS poll** |
| `T2_minus_T0` `free_sram` mean | `-6,427.2 B` (**FAIL**) | **`-439.2 B` (PASS)** | Skewed only by sample 5 active wake |
| `T2_minus_T0` `free_dma` mean | `-6,427.2 B` (**FAIL**) | **`-363.2 B` (PASS)** | Converges completely |
| `largest_dma` (`T0 → T2` & global floor) | `12,800 → 10,240 B` (floor `9,728 B`, **FAIL**) | **`12,800 → 12,800 B` (floor `12,800 B`, PASS)** | **Zero fragmentation drop** |
| `minimal_sram_global_floor` | `8,395 B` | **`8,387 B`** | `>= 4,096 B` margin |
| `alloc_failure_count` | `0` | **`0`** | Zero OOM / alloc / mbedTLS errors |

*Honest note on `nemo.30` `T2` sample 5 & `24 s` usage entry:* Sample 5 (`31,575 B`, `free_psram 588,568 → 574,640 B`) coincided with an actual voice wake/turn (`7259beb8261f4121bc8931999ea91f72_s1` = `24 s` from `P6_mixed_barge_in`, followed by a room wake `wk_b5b1a_5` at `15:20:29` logged in `~/Library/Logs/nemo-voice-gateway.err.log`). Once that turn returned to warm standby (`15:21:43`), live `SystemInfo` immediately bounced back to `free_sram = 33,391 B`, `DMA free = 26,519 B`, `largest_dma = 12,800 B`. On the exact same run, `d1_usage_vs_log_diff_sec = 0` (`voice_sessions_log` `92/92` = `1,924 s` == `voice_usage_daily` `92` / `1,924 s`), and `nemo.28`'s clean 5-min silent idle verified `usage_delta_sec = 0`, `idle_pings = 12`, `idle_1006 = 0`.

---

## 4. Verbatim Sanitized `voice_route_sync_ack`, Network Classification & Service Recovery

### Verbatim Sanitized `voice_route_sync_ack` (`wrangler tail --format json`)

- **On `nemo.28` independent external cellular (`2026-12-29T07:24:31.210Z`):**
  ```json
  {"event":"voice_route_sync_ack","level":"info","ts":"2026-12-29T07:24:31.210Z","deviceId":"deskbot-01","ok":true,"url":"wss://voice-direct.chotdiy.store:8444/voice","secondary_url":"wss://voice.chotdiy.store/voice","has_token":true,"active_route":"idle","active_transport":"idle","secondary_failover_count":0,"fallback_count":0,"error":null}
  ```
- **On `nemo.30` (`2026-12-29T08:08:18.666Z`):**
  ```json
  {"event":"voice_route_sync_ack","level":"info","ts":"2026-12-29T08:08:18.666Z","deviceId":"deskbot-01","ok":true,"url":"wss://voice-direct.chotdiy.store:8444/voice","secondary_url":"wss://voice.chotdiy.store/voice","has_token":true,"active_route":"idle","active_transport":"idle","secondary_failover_count":0,"fallback_count":0,"error":null}
  ```

### Unforgeable `peer_sha16` vs `HOME_WAN_SHA16` Classification (Zero Raw IPs)

- `HOME_WAN_SHA16` (`ddns_state.json` & Mac mini outbound `api.ipify.org`): **`9d21e83350d5fa42`**
- **`nemo.28` gate (`task-1561`):** `wifi_ssid = "iP Chót nè 👀"` (RSSI `-45` > `Minh Tam` `-46`), `8/8` proxy connections had `peer_sha16 = 956514e781957d5c` (`independent_external_cellular`), `ping 192.168.1.9` failed (`rc=2`).
- **`nemo.30` OTA (`task-1740`):** booted and downloaded over **`iP Chót nè 👀`** (`172.20.10.2`, cellular hotspot).
- **`nemo.30` gate (`task-1764`):** `iP Chót nè 👀` was absent from Wi-Fi scan (`found_aps` only showed `Minh Tam` `-49` and `DEVICE_2.4G` `-49`), so `WifiStation::HandleScanResult()` (which sorts by RSSI descending) rejoined `Minh Tam` (`8/8` connections `peer_sha16 = 9d21e83350d5fa42`, `home_nat_hairpin`). **Strictly marked `HOLD` for `nemo.30` cellular confirmation.**

### Unattended Direct Service Recovery (`launchd` `KeepAlive` Proof)

- Sent `SIGKILL` (`-9`) strictly to `com.deskbot.nemo-direct-proxy` (`:8444`, `PID 99422`).
- `launchd` automatically respawned it as **`PID 8686`** in **`1.02 s`**.
- DB-001 auto-reconnected to `:8444` in **`~5 s`** (`TLSv1.2`, `allowed=1`).
- `nemo_direct_health.py` returned **`ok: true`** (`cert 89.89 d`, `en1 matches_expected: true`, `HTTP/1.1 404 Not Found` on `/healthz`).
- Shared production Gateway `:8080` (`PID 96146`) was **never touched**.
- Periodic agents (`com.deskbot.nemo-direct-{ddns,tls-renew,health,logrotate}`): all `status=0`; DDNS `noop` (`ip_sha16=9d21e83350d5fa42`), TLS renew `skip_valid` (`89.89 d`), logrotate `OK`.

---

## 5. Per-Gate Matrix & Fleet Rollout Status

| Gate | Status | Evidence |
|---|---|---|
| Known-good rollback verified (`.25` + resident `.18`/`.17`) | **PASS** | `pilot-p256` ECDSA + `SHA256SUMS.txt` OK; `.26–.29` excluded |
| Unattended `:8444` proxy crash recovery & periodic agents | **PASS** | `99422 → 8686` (`1.02 s`), `:8080` `PID 96146` untouched |
| Verbatim sanitized `voice_route_sync_ack` | **PASS** | Captured via `wrangler tail` on both `.28` and `.30` |
| `nemo.30` zero-bypass cert leak fix & SRAM/DMA convergence | **PASS** | `T0=33,675 → T1=33,655 → C1..C5=+28 B → T2[1..4]=33,651 B`, `lg_dma=12,800 B`, `0` alloc fails |
| Direct → Secondary Tunnel → Direct cycle (`nemo.30`) | **PASS** | `secondary_tunnel_opened=True`, live turn `ack=46ms`, `recovered_to_direct=True`, `resume_ack=56ms` |
| Zero duplicate billing (`voice_sessions_log` == `voice_usage_daily`) | **PASS** | `92/92` rows, `1,924 s == 1,924 s` (`diff = 0`) |
| Post-reboot `independent_external_cellular` **on `nemo.30`** | **HOLD** | Proven on `.28` (`956514e781957d5c`), not yet re-run on `.30` (`iP Chót nè 👀` absent during `.30` reboot) |
| **`DB-004` (`deskbot-04`)** Stage 1 readiness (`<= 15 m`, claimed, `xiaozhi`) | **HOLD** | `build=18`, `mode=xiaozhi`, `claimed=1`, **`poll_age_min=28.6`** (stale `> 15m`) |
| **`DB-002` (`deskbot-02`)** Stage 2 readiness | **HOLD** | `build=17`, `poll_age_min=1.7`, **`claimed=0`** (unclaimed) |
| **`DB-003` (`deskbot-03`)** Stage 3 readiness | **HOLD** | `build=18`, `claimed=1`, **`poll_age_min=1,293.9`** (offline `~21.5 h`) |

### Exact Unblock Steps to Execute `DB-004 → DB-002 → DB-003`

1. Keep **`iP Chót nè 👀`** active beside DB-001 (RSSI stronger than `Minh Tam`), run one quick post-reboot `nemo.30` cellular confirmation (Direct turn + 1 failover/recovery check; confirm `peer_sha16 != 9d21e83350d5fa42`).
2. Power on / confirm Wi-Fi on **`DB-004`** until `poll_age_min <= 15`. Add ONLY `deskbot-04` to `ota_release_devices` for `nemo-30`, enable briefly, confirm `valid/100%` + `build=30` + `mode=xiaozhi` preserved + `>= 2` clean polls, then immediately set `enabled=0`.
3. Only after `DB-004` validates: advance to **`DB-002`** once `claimed=1` and online, then **`DB-003`** once `poll_age_min <= 15`.

## Raw Evidence Files
- [nemo28_cellular_convergence_gate.jsonl](file:///Users/dangminhtam/.gemini/antigravity/brain/1147ed25-c317-4e66-8f52-d8d2c8f9b573/scratch/pilot_results/nemo28_cellular_convergence_gate.jsonl)
- [nemo30_db001_ota.log](file:///Users/dangminhtam/.gemini/antigravity/brain/1147ed25-c317-4e66-8f52-d8d2c8f9b573/scratch/pilot_results/nemo30_db001_ota.log)
- [nemo30_cellular_convergence_gate.jsonl](file:///Users/dangminhtam/.gemini/antigravity/brain/1147ed25-c317-4e66-8f52-d8d2c8f9b573/scratch/pilot_results/nemo30_cellular_convergence_gate.jsonl)
