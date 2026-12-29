# Nemo Graphics V2 Wave 2 / U3.4 DB-001 Pilot (`HOLD` — Restored to `2.6.0-nemo.30`)

- **Date / Branch:** `2026-12-29` · `graphics_v2_db001_wave2` (based on `84dedbb`, **NOT pushed**)
- **Full Report:** [U3.4_Final_Report.md](docs/graphics/U3.4_Final_Report.md)
- **Verdict:** **`HOLD`** under strict `p95 ≤ 95 ms` / `und == 0` / `psram_lg ≥ 160 KiB` gate with Jukebox + FD-AEC active.
  - **Best Build (`Cand v10`):** `e617b94b9253d6df572772b3e84cda5a2b521a16465e3204f5132002e2b62e61` (`4,752,656 B`, `DIRAM = 176,703 B / 51.70%`, `ZERO_BYPASS_VERIFIED=YES`, `components/deskbot_eyes/` untouched).
  - **6-Scene Steady (`60 s/scene`, Jukebox `vol=15`, FD-AEC):** `11.91–12.00 FPS` (`6/6 PASS`), **`0` FFT drops (`6/6 PASS`)**, `0` underruns (`5/6`; `art_studio=4`), `deskbot_sfx=18.9–19.2%`, `IDLE1=14.0–41.2%`, `psram_lg` recovery `+0 B`, `lib50=True`. Missed strict gate on `p95 = 112–134 ms` (`> 95 ms`) and `art_studio psram_lg = 159,744 B` (`-4,096 B` vs `163,840 B`). 10m smoke `NOT_RUN`.
  - **Root Cause Proven:** U2.3.2 did NOT cause the regression (`Build A = 6.58` vs `Build B = 6.52 FPS`). ESP-SR FD-AEC in `audio_input (C0p8)` consumes `66.6–71.5%` of Core 0 when Jukebox echoes (`|ref| >= 128`). Core-1 Rate-Monotonic (`deskbot_motion=4 > deskbot_sfx=3 = ngp1_stream=3 > taskLVGL=2`) + GF(2) row-CRC/nibble-cache + row-sig diff skip + phase-locked `lv_timer_ready` improved `art_studio` from `6.52 → 11.99 FPS` and `87 → 0` FFT drops.
- **DB-001 Restored & Lock Released:** Rolled back `0xd000` to `otadata_pre_u34.bin` (`197c0bb1…`) + `uhubctl` cold cycle; DB-001 online on verified `2.6.0-nemo.30` (`065bb9a8…`, `voice_state=idle`, `scenarios=50`, `sd_mounted=true`, `bench_s=0`, `ps_en=false`). `/tmp/nemo_db001_bench.lock` **released** (`NO_BENCH_LOCKS`, `NO_SERIAL_LOCKS`). **DB-002/003/004, production routing, Worker, D1/R2, fleet OTA untouched.**
- **Owner Review Pack:** `scenarios/dist/nemo_u3_4_review/` (6 H.264/AAC 466×466 MP4s, contact sheet, storyboard, `README.md`, `SHA256SUMS`; physical AMOLED camera `NOT_RUN` — no USB camera).
- **Agent 2 Handoff (Nemo Action Engine):** DB-001 is free on `.30`. Keep heavy Action Engine work off Core 0 (FD-AEC saturated), keep Core-1 `deskbot_sfx >= ngp1_stream > taskLVGL`, keep Graphics V2 `OFF` outside DB-001 pilot.
- **Tóm tắt tiếng Việt:** Đã hoàn tất 10 bản tối ưu (`v1 → v10`), nâng `art_studio + Jukebox` từ `6.52 → 11.99 FPS`, `0` FFT drops (`6/6`), `0` underruns (`5/6`), không rò rỉ PSRAM/TLS, xác định đúng thủ phạm Core-0 FD-AEC. Do `p95 = 112–134 ms` (`> 95 ms`) và `art_studio psram_lg = 159,744 B`, kết luận **`HOLD`** và đã khôi phục sạch DB-001 về **`2.6.0-nemo.30`**, trả khóa `/tmp/nemo_db001_bench.lock` sẵn sàng bàn giao Agent 2.

---

# Nemo `2.6.0-nemo.30` SRAM/DMA Leak Fix & Fleet Rollout Gate (`HOLD` on `DB-004/002/003`)

- **Date / Branch:** `2026-12-29T15:25+07:00` · `feat/nemo-direct-prod-v1`
- **Full Report:** [Nemo_2_6_0_nemo_30_Leak_Fix_Cellular_Gate_and_Rollout_Report.md](docs/release/Nemo_2_6_0_nemo_30_Leak_Fix_Cellular_Gate_and_Rollout_Report.md)
- **Root Cause Found & Fixed (ESP-IDF v6.0.2 Cross-Signed Cert Leak):**
  - `nemo.28` leaked **`~196–204 B`/TLS** of internal SRAM/DMA (`T0=33,131 → T2=26,811 B`, `C1→C5=-1,800 B`) because `esp_crt_ca_cb_callback()` allocates `subject_raw.p` + RDN `oid.p`/`val.p` (`<=256 B` → internal DMA) with `raw.p==NULL`, and upstream `mbedtls_x509_crt_free()` only frees `raw.p` (`own_buffer=1`).
  - `nemo.29` (`b3f135c3...`, `enabled=0`) was **stopped pre-flash** after Xtensa `CALL8` decoding caught same-TU bypass of `--wrap=mbedtls_x509_crt_free` in `x509_crt.c.obj`.
  - **`2.6.0-nemo.30` (`deskbot_crt_leak_fix.c`):** wraps cross-TU `mbedtls_ssl_conf_ca_cb()` (`ZERO_BYPASS_VERIFIED=YES`, `esp_crt_bundle_attach → 0x4205c280`), repacking synthetic CA certs into one `mbedtls_calloc()` PSRAM arena assigned to `raw.p`/`own_buffer=1`.
- **Signed Active Candidate `2.6.0-nemo.30` (`pilot-p256`, `4,741,968 B`, `18%` free, `BINARY_PURITY=CLEAN`, `19/19` OTA security gates PASS, `enabled=0`, allowlist=`['deskbot-01']`):**
  - `update.bin` SHA-256: **`065bb9a8c839fc07eb930b20eed25cf0e16e3a562a301ba25063aa4d921546c2`**
  - DB-001 Cloud HTTPS OTA `28 → 30` over cellular (`bbea21d1`): **`valid / 100%`**, `suspend_seen=True`, `0` `EAGAIN`, `0` `Channel timeout`.
  - **SRAM/DMA Convergence PASS:** `T0=33,675 B → T1=33,655 B (-20 B) → C1..C5=33,631..33,659 B (+28 B) → T2[1..4]=33,651 B` (**`0 B` drift across 4 consecutive 30s OTA polls**), `largest_dma=12,800 B` (floor `12,800 B`), `0` alloc failures, `d1_usage_vs_log_diff_sec=0`. *(Sample 5 `31,575 B` & `24 s` log entry were active wake `7259beb8_s1` + `wk_b5b1a_5`, bouncing back to `33,391 B` / `largest_dma=12,800 B`.)*
- **Also Verified PASS:**
  - Known-good rollback: **`2.6.0-nemo.25`** (`d7acadd4...`, ECDSA `pilot-p256` verified, D1 `enabled=0`) + customer resident `.18`/`.17`. Excluded `.26–.29`.
  - Unattended `:8444` proxy recovery: `SIGKILL` `99422 → 8686` (`1.02 s`), DB-001 auto-reconnected `~5 s`, health `ok: true` (`cert 89.89 d`), **`:8080` PID `96146` preserved**, DDNS/TLS-renew/logrotate `status=0`.
  - Verbatim sanitized `voice_route_sync_ack` captured via `wrangler tail` (`ok: true`, Direct primary + Tunnel secondary, `has_token: true`).
- **Remaining `HOLD` Items Before `DB-004 → DB-002 → DB-003` (`nemo-25..30` ALL `enabled=0`, deny file absent):**
  1. Re-run short post-reboot `nemo.30` check on **`iP Chót nè 👀`** (absent during `task-1764` reboot, so `.30` ran on `Minh Tam` hairpin; `.28` already proved `independent_external_cellular` `peer_sha16=956514e781957d5c`).
  2. **`DB-004`**=`18` (`mode=xiaozhi`, `claimed=1`, **`poll_age_min=28.6`** > `15 m`) · **`DB-002`**=`17` (`poll_age_min=1.7`, **`claimed=0`**) · **`DB-003`**=`18` (`claimed=1`, **`poll_age_min=1,293.9`**).
- **Tóm tắt tiếng Việt:** Đã tìm ra và sửa tận gốc lỗi **rò rỉ `~196–204 B`/TLS** do ESP-IDF v6.0.2 (`esp_crt_ca_cb_callback`) trên **`2.6.0-nemo.30`** (`ZERO_BYPASS_VERIFIED=YES`), không flash `.29` (bị bypass `CALL8`). OTA DB-001 `28 → 30` **`valid/100%`**, **`0 B` leak qua 4 lần poll OTA 30s** (`33,651 B` phẳng, `largest_dma=12,800 B` phẳng, `C1→C5=+28 B`, `0` lỗi cấp phát), `launchd` tự bật lại proxy `:8444` trong `1.02s` (không đụng `:8080` `PID 96146`), đã có `voice_route_sync_ack` nguyên văn và rollback `.25`. **Giữ `HOLD` với `DB-004/002/003`** (`nemo-30` `enabled=0`) chờ: (1) bật hotspot `iP Chót nè 👀` xác nhận lại `nemo.30` sau reboot, (2) bật nguồn/Wi-Fi `DB-004` (`poll_age<=15m`) để OTA **`DB-004` trước**, rồi mới tới `DB-002` (cần claim) và `DB-003` (cần online).

---

# Nemo `2.6.0-nemo.28` Direct Prod Full-Gate & Rollout Status (`HOLD` on Fleet OTA)

- **Date / Branch:** `2026-12-29T14:12+07:00` · `feat/nemo-direct-prod-v1`
- **Full Report:** [Nemo_2_6_0_nemo_28_Direct_Prod_Full_Gate_and_Rollout_Report.md](docs/release/Nemo_2_6_0_nemo_28_Direct_Prod_Full_Gate_and_Rollout_Report.md)
- **Live Worker (100%):** **`4fc44cb7-6562-4c81-8f82-b0c16186af86`** (`181/181` Cloud tests, `20/20` binding diff `[]`, `7/7` live digests PASS; rollback pins `3c01d3d4` & `718af499`; D1 bookmark `000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`). Fixed Voice Studio override push + DO connect-time route sync & sanitized ACK capture.
- **Direct Proxy `:8444` (`PID 99422`):** Added `NEMO_PROXY_DENY_DEVICES_FILE` + `SIGHUP` per-device drop (`88/88` tests OK, 9 skipped; deny file absent). **Shared `:8080` Gateway (`PID 96146`) NEVER stopped.**
- **Signed Firmware `2.6.0-nemo.28` (`pilot-p256`, `4,741,472 B`, `18%` free, `BINARY_PURITY=CLEAN`, `19/19` OTA security gates PASS, `enabled=0`):**
  - `update.bin` SHA-256: **`0855017bff8a81d0b1bb3e3ed721d9d4ee9c4ec59c4866755057f641cde0ed02`**
  - DB-001 Cloud HTTPS OTA `27 → 28` (`7351ce11`): **`valid / 100%`**, `suspend_seen=True`, `0` `EAGAIN`, `0` `Channel timeout`.
  - **All 3 `nemo.27` hardware bugs fixed & verified:** (1) `SendHeartbeat()` idle recovery probe (`recovered_to_direct: true` in C & D, `resume_ack_ms=59 ms`), (2) `WebsocketProtocol::ReleaseIdleResources()` + stale socket release (**`minimal_sram_global_floor = 6,427 B`, +8.7× vs `739 B`**; `dma_largest_floor = 6,144 B`), (3) accurate `WKT` route labels (`nemo_pilot` vs `xiaozhi_fallback`).
  - **Also PASS:** Both-routes-down → XiaoZhi (`open_ms=1402`, `spk_ms=7740`) → Direct recovery; **zero duplicate billing** (`voice_sessions_log` `83/83` = `1,696 s` == `voice_usage_daily`, `billing_diff_sec: 0`); **5-min idle `0 s`** / `11→13` pings / `0` `1006`; reboot persistence (`min_sram=12,127 B`).
- **3 Remaining `HOLD` Items Before `DB-004 → DB-002 → DB-003` OTA (`nemo-25/26/27/28` ALL `enabled=0`):**
  1. Re-run `nemo.28` on an **independent 4G/5G cellular hotspot** (run `task-1473` rejoined home Wi-Fi `Minh Tam` `192.168.1.9` hairpin after `13:48:25`; `nemo.27` had proved external cellular at `13:18:44`).
  2. Verify post-burst SRAM/DMA convergence after 5× reconnects (`E1` dipped `free_sram 32,359 → 24,679 B`, `dma_largest 12,288 → 8,192 B` before auto-reconnecting on `conn=33`).
  3. Capture verbatim `voice_route_sync_ack` JSON (`url`, `secondary_url`, `has_token`, `active_route`).
- **Fleet State:** `DB-001`=`28` (`0.2m`) · `DB-004`=`18` (`0.5m`, `mode=xiaozhi`, **HOLD**) · `DB-002`=`17` (`836.2m`, unclaimed, **HOLD**) · `DB-003`=`18` (`1,223.1m`, **HOLD**).
- **Tóm tắt tiếng Việt:** Đã vá Cloud (`4fc44cb7`), thêm fault-injection cô lập theo máy trên proxy `:8444` (không dừng `:8080` `PID 96146`), sửa 3 lỗi firmware và phát hành **`2.6.0-nemo.28`** (`19/19` security gates, OTA thật `27 → 28` `valid/100%`, sàn `min_sram` tăng **8,7×** lên `6,427 B`, tự phục hồi Direct **PASS**, both-routes-down → XiaoZhi → Direct **PASS**, nhãn `WKT` đúng, `billing_diff_sec=0`, 5 phút idle `0 s`). **Giữ `HOLD` với `DB-004/002/003`** (`nemo-28` đang `enabled=0`) để chạy lại 1 lượt `nemo.28` trên hotspot 4G/5G độc lập (lượt vừa rồi dính Wi-Fi nhà `Minh Tam`), xác nhận hội tụ `free_sram` sau burst reconnect, và ghi log nguyên văn JSON `voice_route_sync_ack`.

---

# Coordinated Production Control-Plane Cutover (`3c01d3d4`) & Web Handoff

- **Date / Branch / Operator:** `2026-12-29T12:52+07:00` · `feat/nemo-direct-prod-v1` · Agent 1 (single deployment operator)
- **Full Report:** [Nemo_Control_Plane_Cutover_and_Web_Handoff_Report.md](docs/release/Nemo_Control_Plane_Cutover_and_Web_Handoff_Report.md)
- **Live Worker Version (100%):** **`3c01d3d4-bc64-4f98-885e-50b38f272336`** (`Startup 9 ms`, `20/20` bindings/vars/secrets diff = `[]` vs `718af499`)
- **Exact Rollback Pin:** **`718af499-05d2-4da2-a401-220ca735d91e`** (`wrangler rollback 718af499-05d2-4da2-a401-220ca735d91e --yes`; no D1 restore needed since `0015` is additive/nullable)
- **D1 Pre-`0015` Recovery Bookmark:** **`000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`** · `0015_voice_direct_route.sql` applied (`No migrations to apply!`)
- **Verified Live Assets (`https://nemo.chotdiy.store`, `159/159` local + `7/7` live PASS, `179/179` Cloud tests PASS):**
  - Stable `/app/` **unchanged**: `main.dart.js` `f8e762b68f3afa6c65db7d83bed5e658b34bdb7497a3d99429ec74fc5e5da896`, `cc=no-cache` on `/app/`
  - Private `/app/db001-beta/` **Agent 2 RC1 overlay LIVE**: `main.dart.js` `8c8f9e2a3e01d167d0b6a0cddf0dac31ab33f07c5c9c52a71eddefa5a918f62d`, `flutter_bootstrap.js` `13df8ca9...`, `.last_build_id` `04b1e51e...`, `cc=no-cache` on `/app/db001-beta/` (stable `/app/` promotion **HELD** until live private smoke PASS)
- **Fail-Closed & Local Health:** `/authorize` no-secret `401`, `/api/v1/devices` no-auth `401`, forged token `401 invalid_token`, Gateway `:8080/healthz` `200`, `nemo-direct-health.jsonl` `ok: true` (`cert 89.95d`).
- **D1 Routing (`voice_gateway_policy.public_ws_url` unchanged `wss://voice.chotdiy.store/voice`, `240/500/5`):**
  - `deskbot-01`: `ws_url_override = wss://voice-direct.chotdiy.store:8444/voice`, `secondary_ws_url = wss://voice.chotdiy.store/voice` (`config_version=89`, awaiting authenticated RPC push)
  - `deskbot-04`: `mode=xiaozhi`, `ws_url_override=NULL`, `secondary_ws_url=NULL` (**now online**, `stale_min: 0.1`, build `18`)
  - `DB-002` (`17`, `757.3 min`, unclaimed) · `DB-003` (`18`, `1,144.2 min`) · `nemo-25/26/27` ALL **`enabled=0`**.
- **Owner-Gated Next Steps:**
  1. Sign in to `https://nemo.chotdiy.store/app/db001-beta/` and toggle Wake Greeting (`ON→OFF→ON`) or save one DB-001 voice edit to verify live Web ACK and trigger Cloud's authenticated `voice_gateway_config` push (Direct + Tunnel URLs).
  2. Move DB-001 (`90:70:69:fd:be:ec`, currently on home LAN `192.168.1.13`) to an independent 4G/5G cellular hotspot to run real external voice, Direct↔Tunnel failover, both-routes-down recovery, duplicate billing check, and SRAM floor monitoring (`min_sram = 927 B` advisory).
  3. Confirm DB-004 5 V power & Wi-Fi readiness before promoting `2.6.0-nemo.27` sequentially **`DB-004 → DB-002 → DB-003`**.
- **Tóm tắt tiếng Việt:** Đã hoàn tất cutover Control-Plane thống nhất: D1 bookmark `000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`, migration `0015` xong, Worker **`3c01d3d4-bc64-4f98-885e-50b38f272336`** chạy `100%` (diff `20/20` bindings = `[]` so với rollback `718af499`), `179/179` Cloud test PASS, `7/7` hash live PASS (giữ nguyên `/app/`, lên overlay `/app/db001-beta/` của Agent 2), fail-closed `401`, Gateway/Direct `ok: true`. D1 chỉ bật Direct+Tunnel cho **`deskbot-01`**, không đụng URL toàn cục hay `DB-004/002/003`, `nemo-25/26/27` giữ `enabled=0`. **Chờ chủ thiết bị:** (1) mở `/app/db001-beta/` lưu/toggle 1 mục để đẩy RPC thật & check ACK live; (2) chuyển DB-001 sang hotspot 4G/5G để test voice ngoài mạng + failover/recovery + SRAM; (3) xác nhận nguồn 5 V & Wi-Fi `DB-004` (đã online `.18`) trước khi OTA **`DB-004 → DB-002 → DB-003`**.

---

# Nemo Direct Gateway 24/7 LIVE (Mac mini M4) & `2.6.0-nemo.27` — Handoff

- **Date / Branch / Code SHA:** `2026-12-29T12:40+07:00` · `feat/nemo-direct-prod-v1` · DDNS fix **`3e99d0a`**, FW **`c416269`**
- **LIVE 24/7 Direct Gateway (`192.168.1.7:8444` -> `127.0.0.1:8080`, Fixed Wi-Fi `en1` `f6:14:f2:b0:26:a8`):**
  - Cloudflare token (`cf_dns.env`, `mode 0o600`): verified active & least-privilege (`chotdiy.store` only, `#dns_records:edit/#dns_records:read/#zone:read`, `0` accounts).
  - DDNS `voice-direct.chotdiy.store` (`A`, `proxied=False`, `ttl=120`, `record_id=a02df0ea893d90c151137acd64ecb491`): `created` + `noop` verified (zero raw IP logged).
  - Real Let's Encrypt TLS (`CN=voice-direct.chotdiy.store`, `issuer=Let's Encrypt YE2`, **`89.96d`** remaining, split chain **PASS**, `ACME_TXT_REMAINING=0`, `skip_valid` verified).
  - Prod `:8080` aligned to `nemo_direct_prod_v1` (`supersede_idle_for_device` live, backup `run.sh.bak-pre-direct-v1`, DB-001 auto-reconnected `idle=1`).
  - All 5 `com.deskbot.nemo-direct-*` `launchd` agents bootstrapped (`proxy`, `ddns`, `tls-renew`, `health`, `logrotate`); `nemo_direct_health.py` **`ok: true`**.
  - Live real-cert security + `SIGHUP` hot-reload **PASS** (`TLSv1.3`/`TLS_AES_256_GCM_SHA384`, `/healthz`/`preview`/`wrong_host` `404`, TLS 1.1 rejected, no-auth `401`, `deskbot-04` `403`, forged token `1008:invalid_token`). Hairpin probe `reachable: true` (`LAN_HAIRPIN_NOT_EXTERNAL`).
  - Overnight DB-001 (`2.6.0-nemo.27`, `03:33–12:36 ICT`): **`1,270` idle pings**, `0` idle billing, live turn at `12:37 ICT`.
- **Remaining Blockers Before `DB-004 -> DB-002 -> DB-003` OTA (`nemo-25/26/27` ALL `enabled=0`):**
  1. Real external 4G/5G Direct voice + live Direct↔Tunnel failover/recovery on DB-001 (remote D1 still on `0014` to avoid colliding with Agent 2 Worker `718af499`).
  2. Investigate/bound `minimal sram = 927 B` reconnect dip before customer OTA.
  3. Customer robots currently **offline/stale** (`DB-004` `11.1 h`, `DB-002` `12.4 h` + unclaimed, `DB-003` `18.8 h`). Power ON + verify Wi-Fi before Stage 1 `DB-004` OTA.
- **Tóm tắt tiếng Việt:** Đã kích hoạt **Direct Gateway 24/7 trên Mac mini M4** (`voice-direct.chotdiy.store:8444`, DDNS IPv4, cert Let's Encrypt thật `89.96` ngày, 5 agent `launchd`, `:8080` đã chạy code mới, security/SIGHUP `PASS`, hairpin `reachable`). DB-001 (`nemo.27`) chạy xuyên đêm `9h+` sạch (`1,270` ping, `0` idle billing). **Chưa đẩy OTA `DB-004/002/003`** vì còn thiếu: (1) test voice 4G/5G ngoài mạng + failover Direct↔Tunnel thật (D1 đang giữ `0014` tránh đụng Worker `718af499` của Agent 2), (2) kiểm tra sàn `min_sram=927 B`, (3) cả 3 robot khách đang offline (`11–18.8h`).

---

# Nemo `2.6.0-nemo.27` Production Candidate & DB-001 Validation — Handoff

- **Date / Branch / Frozen SHA:** `2026-12-29T03:34+07:00` · `feat/nemo-direct-prod-v1` · **`c416269ce91ccce4e233e0539784b23366bf46c1`**
- **Full Report:** [Nemo_2_6_0_nemo_27_Release_Evidence_and_Rollout_Report.md](docs/release/Nemo_2_6_0_nemo_27_Release_Evidence_and_Rollout_Report.md)
- **Signed Artifact (`pilot-p256`, `19/19` OTA security gates PASS, `BINARY_PURITY=CLEAN`, R2 byte-verified):**
  - `update.bin`: `4,740,848 B` (`17.80%` free), SHA-256 **`26d40f656b03892b2de04d44a7bb2c4e55107887f3adf43efa4c901fd73289d1`**
  - `otadata_nemo27_valid.bin`: `25eb9de0...` (`slot_entry[0]` seq=36 `VALID` `nemo.26`, `slot_entry[1]` seq=37 `VALID` `nemo.27`)
- **Superseded `nemo.26` (`2a0ae72`, permanently `enabled=0`):** Caught 3 bugs on DB-001 (`VoiceRouteSelector` 300s single-route lockout, `ReleasePeersExcept` closing unopened MQTT, `SetWakeTraceId` omitting `secondary_`). All 3 fixed in `nemo.27` (`c416269`).
- **DB-001 Validation Results:**
  - Automated: Cloud `37/37 PASS`, FW ASan/UBSan + Python `4/4 PASS`, Gateway/DSP/TLS/Ops `77/77 OK`, Local proxy hardening `14/14 PASS`.
  - Physical OTA & rollback: `43dffbb8` (`failed/interrupted` 84%), `4f102816` (`rolled_back` on `PENDING_VERIFY` reset), `526d7092` (**`nemo.26 → 27` over real cellular hotspot `valid / 100%`, `0` `EAGAIN`, `0` `Channel timeout`, `largest_dma=14,848 B`**).
  - Live voice & 5m silent idle (`:8080`, `vol=65→16`): **`10/10` wakes, `10/10` `nemo_pilot`, `0` `xiaozhi_fallback`, `0` resets**, `mic_ready 80–158 ms`, `resume_ack 406–574 ms`, barge-in `834.7 / 1,332.0 ms`, greeting OFF→ON PASS, idle session `40e4d769` `11` pings / `0 s` idle billing. *(Advisory: `minimal sram` dipped to `927 B` during `SSL receive failed: -76` reconnect — track before `DB-004`.)*
- **Per-Device D1 State (`nemo-25`/`26`/`27` ALL `enabled=0`):** `DB-001` = `2.6.0-nemo.27` · `DB-004` = `2.6.0-nemo.18` (`mode=xiaozhi`, Stage 1 next) · `DB-002` = `2.6.0-nemo.17` (unclaimed, Stage 2) · `DB-003` = `2.6.0-nemo.18` (stale ~8.5h, Stage 3).
- **Tóm tắt tiếng Việt:** Đã bỏ qua `nemo.25` fleet và `nemo.26`, phát hành ứng viên **`2.6.0-nemo.27`** (`c416269`), vượt qua OTA hotspot di động thật (`526d7092`: `valid / 100%`, `0` `EAGAIN`) và voice soak (`10/10` `nemo_pilot`, `0` fallback/reset, `0 s` idle billing). **Giữ `HOLD` với `DB-004/002/003`** chờ chủ thiết bị: (1) duyệt mở ingress cố định `voice-direct.chotdiy.store:8444` + tạo `cf_dns.env` để test voice ngoài mạng & failover/recovery thật trên DB-001 + theo dõi `min_sram` (`927 B` khi reconnect), (2) xác nhận nguồn 5 V & Wi-Fi online của `DB-004` trước khi chạy OTA theo thứ tự **`DB-004 → DB-002 → DB-003`**.

---

# Nemo Direct Gateway Production v1.0 (Mac mini M4) — Handoff

- **Branch / Base SHA:** `feat/nemo-direct-prod-v1` (branched from frozen RC1 `0b2ba004b3a5dfa6fd33c1ce597384d196edaf35`, NOT merged, NOT pushed to `release/nemo-wave1-rc1-freeze`)
- **Primary Route (Proposed, NOT published):** `wss://voice-direct.chotdiy.store:8444/voice` (DNS-only `A`, TTL `120`, DDNS-maintained, Mac mini M4 — no VPS)
- **Secondary Fallback (Production Default Unchanged):** `wss://voice.chotdiy.store/voice` (Cloudflare Tunnel -> `127.0.0.1:8080`)
- **Full Report & Runbook:** [Nemo_Direct_Gateway_Prod_v1_Implementation_and_Runbook.md](docs/release/Nemo_Direct_Gateway_Prod_v1_Implementation_and_Runbook.md)
- **Verification Summary (Zero raw IPs/secrets):**
  - Cloud D1 (`0015_voice_direct_route.sql` additive `ws_url_override` / `secondary_ws_url`, default `NULL`, admin-only): **32/32 PASS**
  - Firmware 3-tier failover (`VoiceRouteSecondaryNvs` `route_v1` CRC32, `VoiceRouteSelector` hysteresis, `ReleasePeersExcept()` single-active-socket invariant, `cfg_v1` unchanged): host C++ ASan/UBSan **PASS** (ESP-IDF binary `nemo.26` not yet built)
  - Gateway standby dedup (`supersede_idle_for_device()`, `1000 superseded`), TLS proxy (`bind_retry_s`, non-expiring prod mode), & Mac mini M4 ops suite (`ddns`, `tls_renew`, `health`, `log_rotate`, `launchd` plists `plutil -lint` OK): **76/76 PASS** (`75/76` batch + `1/1` fixed `test_single_device_standby_deduplication_on_failover`)
  - Live local security & failure-mode validation (`192.168.1.7:8444 -> 127.0.0.1:8083`, torn down): **14/14 assertions PASS** (TLSv1.3, TLS 1.1 rejected, `/healthz` & `/internal/voice-dsp-preview` & wrong `Host` `404`, missing auth `401`, disallowed device `403`, forged token `1008:invalid_token`, 4th conn/IP `429`, `SIGHUP` zero-downtime cert reload, upstream down `502`, health script outage detection)
- **Public Pilot Closure (`direct-db001.chotdiy.store:8444`):** Stopped `:8444`/`:8082`, removed `pilot_public_expiry.json`, deleted Cloudflare DNS record (`NXDOMAIN`), ports `:8444`/`:8082`/`:8083` CLOSED (`lsof` shows ONLY `:8080`, `:8081`, `:8443`).
- **Frozen RC1 `2.6.0-nemo.25` (`0b2ba00`) Soak & CI:**
  - DB-001 24h mixed-load soak (`task-724`, Tunnel `:8080`): **Checkpoint 0 READY & CONVERGED** (`2026-12-29T02:10:14+07:00`, `12` turns / `11` woken, `p0_idle_5m` `300 s`: `usage_delta_sec=0`, `usage_delta_sessions=0`, `idle_pings=11`, `0` resets/`1006`/`ping_timeout`, `faults=[]`, `largest_dma_t1=t12=12,800 B`, `largest_dma_floor=11,264 B`). 24h soak continuing.
  - GH Actions (`origin/release/nemo-wave1-rc1-freeze`): Unified CI `52363588051` **success**, Android `52363588131` **success** (`18078309491`), iOS `52363587991` **queued**.
- **`EAGAIN` (`errno=11`) 8,192 B OTA Stall Root Cause:** `deskbot_sd_http.h:22,24,90` (`timeout_ms=20000`, `buffer_size=1024`, collapses negative reads to `ESP_FAIL`) + `deskbot_nemo_ota.cc:176` (single-shot abort, no retry) + `esp32-s3-touch-amoled-1.75-deskbot.cc:3605` (Instant Connect standby WS stays active during `kDeviceStateUpgrading`). Plan fix in `2.6.0-nemo.26`.
- **Tóm tắt tiếng Việt & Pending Gates:**
  - Code, unit test (Cloud 32/32, FW ASan/UBSan PASS, Gateway/TLS/Ops 76/76) và kiểm thử bảo mật cục bộ (14/14 PASS) đã sẵn sàng trên `feat/nemo-direct-prod-v1`. **Chưa** mở DNS, **chưa** bật port-forward, **chưa** nạp `launchd` công khai. Fleet OTA vẫn **tắt** (`enabled=0`), DB-002/003/004 không đổi, Graphics V2 **OFF**, XiaoZhi selectable.
  - **Cần chủ thiết bị xác nhận/cung cấp trước cutover:** (1) Phê duyệt ingress cố định `voice-direct.chotdiy.store:8444` (`TCP 8444 -> 192.168.1.7:8444`, chỉ DB-001 canary); (2) Tắt/xóa rule pilot cũ `NemoDB01-Pilot` trên router ZTE ZXHN F670Y; (3) Khuyến nghị cắm dây Ethernet `en0` (`d0:11:e5:82:76:0d`) hoặc xác nhận `en1` `Private Wi-Fi Address = Fixed` (`f6:14:f2:b0:26:a8`); (4) Cấp token Cloudflare `DNS:Edit` tối thiểu quyền vào `~/.config/nemo-voice-gateway/direct-prod/cf_dns.env`.
  - **Hạng mục kỹ thuật trước khi bật chạy tự động dài hạn:** Nối client Python `acme_dns01.py` (đã kiểm chứng ở P2) vào `ops/nemo_tls_renew.py` (máy chưa cài `certbot`/`acme.sh`/`lego`), và cập nhật `com.deskbot.nemo-voice-gateway.plist` (`:8080`) sang code Direct Prod v1.0 để kích hoạt `supersede_idle_for_device()`.

---

# Nemo RC3 Overview & UI/UX Standard v1.0 — Handoff

- **Branch / PR:** `nemo_ui_ux_standards` → [Draft PR #9](https://github.com/Hdchipeo/deskbot/pull/9) (`release/nemo-unified-rc3-db001`), code commit **`263d5c3`** (RC3 `4329c3a` + UI/UX v1.0 + wake-greeting hotfix `c7fcd36`, 0 conflicts)
- **Canonical Standard:** [`docs/design/NEMO_UI_UX_STANDARD.md`](docs/design/NEMO_UI_UX_STANDARD.md) (**v1.0**, referenced from `Agent.md` and `app/nemo_app/AGENTS.md`)
- **Native Fonts:** Official OFL-1.1 **Inter v4.1 TTF** (`Regular/Medium/SemiBold/Bold`, **102/102 Vietnamese glyphs**) bundled in `app/nemo_app/assets/fonts/` + `pubspec.yaml` (confirmed inside `NemoApp-unsigned.ipa`) + self-hosted `.woff2` on Web
- **All 3 CI Runs GREEN:**
  - Unified CI Gates: [`52284276296`](https://github.com/Hdchipeo/deskbot/actions/runs/52284276296) (**PASS**)
  - Android APK/AAB unsigned: [`52284282911`](https://github.com/Hdchipeo/deskbot/actions/runs/52284282911) (Artifact `18046495785`, APK `0fae5b27...`, AAB `662e917e...`)
  - iOS IPA unsigned: [`52284276703`](https://github.com/Hdchipeo/deskbot/actions/runs/52284276703) (Artifact `18046462263`, IPA `e5ba93dc...`)
- **Live DB-001 Private Beta DEPLOYED:** **`https://nemo.chotdiy.store/app/db001-beta/`** · Worker **`718af499-05d2-4da2-a401-220ca735d91e`** (rollback pin: **`39c2e397-c74e-4a58-8ff4-59ddcdd34d0a`**, D1 backup `56f8d4d3...`, stable `/app/` unchanged byte-for-byte `f8e762b6...`, `DB002_003_004_EXACT_MATCH=True`, Graphics V2 **OFF**)
- **Live Authenticated Web Verification (Read-Only):** HTTP `200`, 0/27 failed requests; DB-001 renders live (`Trực tuyến`, `Đang nghỉ`, `Vẽ tranh trên giá vẽ`, `Khám phá Nemo 4/5`); Voice Studio shows all 3 choices (`Nemo Thân Thiện`, `Nemo Điềm Tĩnh`, `XiaoZhi (DeepSeek)`) with `Giọng mặc định · Đang dùng` and HTTP `200` on `/voice/presets`, `/voice-config/studio`, and 3× `/preview`.
- **Pending Owner Action:** Sideload `NemoApp-unsigned.ipa` onto physical iPhone, interactively verify switching between both Nemo voices and `XiaoZhi (DeepSeek)` + next-session ACK on DB-001.
- **Decision:** **`GO`** for DB-001 private beta live Web/Cloud · **`HOLD`** for owner iPhone + live XiaoZhi/ACK test · **NO fleet approval.**
- **Full Report:** [Nemo_RC3_Overview_UI_UX_Implementation_Report.md](Nemo_RC3_Overview_UI_UX_Implementation_Report.md)

---

# Nemo Unified RC2 & Staging Integration — Handoff

- **Review PR (OPEN, NOT merged):** [PR #7](https://github.com/Hdchipeo/deskbot/pull/7) (`fix/nemo-wake-latency-reliability` → `integration/nemo-voice-graphics-v2` at `46c64c5`, untouched)
- **Pinned Combined RC2:** `origin/release/nemo-unified-rc2` at **`6b44ecb36c48c305830dd09cfc163b5853029d21`** (0 conflicts, `0013` + `0014` preserved, `8162343` ancestor, **Graphics V2 OFF**)
- **Isolated RC2 Staging:** `https://deskbot-cloud-rc2-stg.tranvanchot73.workers.dev` (D1 `2e834aea-f440-4194-a4af-b9f3de6effea`, R2 `deskbot-sd-staging-rc2-stg` / `deskbot-voice-previews-rc2-stg`, active version after rollback drill: `f290ee53-9f06-4456-b9bb-1d942b207cec`; D1 backup SHA-256 `0b517632...`)
- **CI Runs (ALL GREEN):**
  - Unified Gates: PR #7 [`52236533129`](https://github.com/Hdchipeo/deskbot/actions/runs/52236533129) · RC2 [`52236559729`](https://github.com/Hdchipeo/deskbot/actions/runs/52236559729)
  - Android unsigned: [`52236559733`](https://github.com/Hdchipeo/deskbot/actions/runs/52236559733) (ID `18027255751`, APK `e14d7970...`, AAB `3d02ebe9...`)
  - iOS unsigned: [`52236559739`](https://github.com/Hdchipeo/deskbot/actions/runs/52236559739) (ID `18026936506`, IPA `52933941...`)
- **RC2 Firmware:** `xiaozhi.bin` `4,722,368 B` (`1,044,800 B` / `18.12%` headroom in `ota_0`/`ota_1`, DIRAM free `165,425 B`, SHA-256 `1d9e61ed...`, unsigned)
- **Live Isolated Staging + 100-Turn Stress:** **ALL PASS** (`35.07 s`, `resume_reauth` p50 `302.12 ms` / p95 `444.89 ms`, `first_speaker` p50 `336.59 ms` / p95 `479.13 ms`, `greeting_ok=20/20`, `suppressed=15/15`, `barge_in=15/15`, `0` dup TTS / stale Speaking / lost utterance; M4 `:18080` & prod `:8080` = `200`)
- **Verified DB-001 Rollback Bins:** U2.3 `ota1_u2_3_verified_4673968.bin` (`80f2e3ff...`) · P0 hotfix `8162343` `xiaozhi_p0_hotfix.bin` (`c9b280cc...`)
- **Not Included in PR #7:** PR [#6](https://github.com/Hdchipeo/deskbot/pull/6) (`beta/db001-quick-start`) and uncommitted edits in `feat/nemo-voice-ux-preview-fidelity` (`b521185`).
- **Decision:** **`GO`** for PR #7 review/merge · **`HOLD`** for DB-001 flash (USB power `rst:0x15`), real `CF_ACCESS_AUD`, live Gemini budget, release signing, DB-004, and fleet OTA.
- **Full Report:** [Nemo_Unified_RC_Staging_Report.md](Nemo_Unified_RC_Staging_Report.md)

---

# Nemo Wake Latency, Greeting & Reliability — Handoff (Phase 2 QA Audit)

- **Branch:** `fix/nemo-wake-latency-reliability` (branched from `1251f72`, preserving `8162343` recovery protections; published for review, **NOT merged**)
- **Phase 1 Commits:** `307d229` (fw), `ea39cca` (gateway), `43f8736` (cloud), `b842aa2` (app), `8e5a42c` (docs)
- **Phase 2 QA Audit Commits:**
  - `dec9cbc` — `fix(cloud): rename wake-greeting migration to 0014 and verify both orders`
  - `a01c480` — `fix(fw): PSRAM flash-safety preload, shared protocol lifetime, cancel preemption and warm standby`
  - `ca11258` — `fix(gateway): warm standby sync re-auth, concurrency safety and fair latency benchmark`
- **Integration Dry-Run Base:** `origin/integration/nemo-voice-graphics-v2` at `46c64c5` (automatic merge: **0 conflicts**, temp worktree removed)
- **Build Artifact:** `firmware/xiaozhi-esp32/build/xiaozhi.bin` (`4,722,368 B`, headroom `1,044,800 B` / `18.12%` vs `ota_0`/`ota_1` `5,767,168 B`, SHA-256 `68ff051ec380a25984dedfb931e3c3d96f0ec0a5abb06887487cf757dd7be512`, ESP-IDF `v6.0.2`, unsigned, **Graphics V2 OFF**)
- **Reports:** [Nemo_Wake_Integration_QA_Report.md](Nemo_Wake_Integration_QA_Report.md) (Phase 2 QA) · [Nemo_Wake_Latency_Greeting_Reliability_Report.md](Nemo_Wake_Latency_Greeting_Reliability_Report.md) (Phase 1 baseline)

## Verified Results (Phase 2 QA Audit)

| Area | Status | Notes |
| --- | --- | --- |
| Firmware host tests (`test_voice_stall_guard.cc`, `test_voice_wake_latency.cc`, `test_local_wake.py`, `test_boot_wifi_offline_and_wake.py`, `test_verified_nvs.py`) | **PASS** | ASan/UBSan + `-Wall -Wextra -Wpedantic`, zero warnings; PSRAM NVS preload, `shared_ptr<Protocol>`, cancel preemption & standby covered |
| ESP-IDF v6.0.2 build, size & partition headroom | **PASS** | `xiaozhi.bin` `4,722,368 B` (`1,044,800 B` / `18.12%` free in `ota_0`/`ota_1`); DIRAM `176,335 / 341,760 B` (`165,425 B` free) |
| Gateway + **all 9 native DSP tests** (`nemo-voice-dsp`) | **PASS** | **55/55 OK**, 0 fail, 0 skipped on both branch and merged integration tree (`gateway_barge_in clean=20/20 mock_stop_p95_ms=2.891`) |
| Fair cold/cold & warm/warm benchmark (100 mixed turns) | **PASS** | Same WAN sim (`dns_tls=240`, `auth=180`, `setup=160`): cold `transport_ready_ms` p50 `426.16 → 242.77 ms`; warm `424.53 → 181.39 ms` w/ sync re-auth; `first_speaker_ms` p50 `610.44 → 364.60 ms`; 0 dup TTS / stale Speaking / lost utterance; `acoustic_latency_ms: NOT_RUN` |
| Cloud CI gates (merged tree: build/drift, validator, rollback drill, Wrangler dry-run, tests) | **PASS** | **173/173 PASS** (`0013_nemo_quick_start.sql` + `0014_wake_greeting.sql` fresh DB, `0012` upgrade, both orders, owner transfer, independent rollback; `GRAPHICS_V2_ENABLED="false"`) |
| Flutter analyze + test (merged tree) | **PASS** | `flutter analyze --no-fatal-infos` exit 0; **55/55 PASS** (Quick Start, Voice Studio, Voice Chat) |
| `test_u3_bench_eval.py` + isolated staging loopback smoke | **PASS** | 9/9 OK; loopback `auth_calls=4, providers_created=3`, fail-closed `1008` on revoked resume, greeting ON/OFF verified |
| Native LVGL/SDL2 host simulator | **NOT_RUN** | No graphics changes; Graphics V2 OFF |
| Physical DB-001 & real acoustic latency | **NOT_RUN** | Blocked by `1251f72` USB/VBUS power HOLD (`/dev/cu.usbmodem21201` untouched) |
| Live Gemini Live calls / DB-004 / fleet OTA | **NOT_RUN** | Prohibited without approved budget / explicit authorization; zero idle billing NOT claimed without live usage evidence |

## Decision & Open Gates

- **GO** for review PR & isolated staging deployment (`0014_wake_greeting.sql`, mock provider, `GRAPHICS_V2_ENABLED="false"`).
- **HOLD** for physical DB-001 flash / pilot / production until:
  1. DB-001 USB/VBUS power is stable (10+ min zero `rst:0x15` drops).
  2. Rollback binary integrity is verified (`ota1_u2_3_verified_4673968.bin` SHA `80f2e3ff...` / `8162343`).
  3. Bounded live Gemini budget is approved to measure real acoustic wake-to-ready, local ack, and actual idle usage.
  4. Remote staging `CF_ACCESS_AUD` is approved and release binary is signed with `NEMO_RELEASE_KEY`.

---

# Nemo Voice Studio v1.1 — Handoff P3 Web Nemo và App Nemo

P2A nền tảng ở commit `c1d36eb`. P2B đưa quy trình Admin vào tab **Giọng nói** của Dashboard hiện có. P3 có thể xây và kiểm thử UI owner với dữ liệu local. Staging tách biệt và nghiệm thu P1B hardware vẫn là gate trước mở rộng pilot.

## API dành cho P3

| API owner dùng JWT | Hợp đồng |
| --- | --- |
| `GET /api/v1/voice/presets` | Chỉ preset đã publish. Mỗi mẫu có ID, revision, label, voice, locale, persona và profile DSP. `preview` nếu có là thiết lập nghe thử đã lưu bởi Admin. |
| `GET /api/v1/devices/:id/voice-config/studio` | `config_version`, override, Desired và Applied. Applied có thể là `null`. Coi ACK hiện hành khi `is_current` và hash trùng Desired. |
| `PATCH /api/v1/devices/:id/voice-config/studio` | Gửi `expected_config_version` và trường thay đổi trong `sound_preset_id`, `pinned_revision`, `dsp_override`. Khi `409`, đọc lại và cho người dùng chọn trước khi ghi lại. |
| `POST /api/v1/devices/:id/voice-config/studio/preview` | Body `{ "pitch": 0, "formant": 1 }` cho Raw. Body `{}` dùng cấu hình preview mặc định của profile. Kết quả `audio/wav`, private/no-store. `202` đang render, `404` chưa có mẫu, `429` hết quota. |
| GET/PUT `/api/v1/devices/:id/voice-config` | Giữ cho client cũ. Dùng cùng `config_version`. |

Hiển thị **Pending** khi thiếu ACK hoặc hash khác Desired, **Degraded** khi ACK hiện hành báo degrade, và **Applied** khi ACK hiện hành báo applied. Khi đổi robot, xóa trạng thái đang hiển thị và hủy request đang chờ. Cấu hình dùng từ đầu phiên kế tiếp.

## Phạm vi render và vận hành

- Admin dùng cookie/Cloudflare Access. Owner dùng JWT và API owner. Draft và raw key thuộc phạm vi Admin. Đừng ghi token, raw key hay dữ liệu audio vào log.
- Preview dùng PCM cache ở R2. Admin thử pitch/formant qua Gateway và EQ low/high trên trình duyệt. Preset lưu thiết lập nghe thử riêng với DSP hội thoại. EQ bên trình duyệt chỉ tác động đến B. Zephyr B realtime giữ cấu hình đã duyệt và allowlist, Sadachbia giữ bypass.
- Config môi trường cần D1, private R2 (`VOICE_STUDIO_PREVIEWS` hoặc `SD_STAGING`), native worker và `VOICE_STUDIO_PREVIEW_URL` riêng. Khởi tạo preset và nạp WAV bằng Admin trong môi trường thử. Duy trì client fallback cho thiết bị ở XiaoZhi.
- Với P3, ưu tiên picker preset đã publish, trạng thái ACK, A/B từ cache, xử lý hết quota/mất quyền/reconnect, rồi kiểm tra đồng nhất Web và App. Chạy ca hai owner/hai robot, stale write, đổi chủ và rollback trước beta.

## P3 đã tích hợp, chuẩn bị P4

- Flutter Web/PWA, iOS và Android dùng chung `VoiceStudioPanel` trong Customize và giữ card cài đặt vai trò/ngôn ngữ hiện có. Catalog trả thêm `has_preview`. Preview có thể gửi `preset_id` và `revision` cùng nhau để nghe một revision đang publish của preset đã chọn trước khi lưu. API kiểm tra quyền robot, đối chiếu revision, kiểm tra lại quyền sau khi render và trả `409` nếu revision đổi. Published PCM và processed cache dùng chung hạ tầng R2 của P2A.
- Clients nghe sự kiện `voice_config_updated` gồm thiết bị và ownership epoch để đọc lại REST. PATCH và ACK hợp lệ phát sự kiện. Client đọc lại khi reconnect, quay lại màn hình/foreground và định kỳ 8 giây khi panel mở. Một session đang chạy giữ snapshot lúc mở phiên. Owner tự xác nhận lại sau xung đột.
- Owner chọn preset, bypass hoặc mặc định. Cao độ và độ sáng tùy chỉnh đang khóa vì Gateway chưa có policy realtime cho chúng. Admin EQ vẫn là audition trên trình duyệt. Owner B dùng worker native và cấu hình đã duyệt. Play/Pause bắt đầu từ thao tác người dùng. Mẫu tồn tại trong bộ nhớ của panel và bị hủy khi đổi thiết bị/quyền hoặc rời màn hình.
- Tiến trình P4 đề xuất theo thứ tự staging cô lập có D1/R2/Gateway/auth riêng, xác nhận trên Web và app ký cho iOS/Android, nghiệm thu DB-001 tại loa (wake word, barge-in, sáu thanh), thử rollback, rồi pilot giới hạn 3–5 người. Giữ gate ownership, staging và hardware trước beta.

## P3.1 · CI và staging readiness

- Nhánh review `feat/nemo-voice-studio-p3-review` ghim SHA P3 `85de1d580aff328883727290556d12fa38b0fb35`. Hai workflow gốc chạy theo push vào `feat/**`: [Android APK/AAB](https://github.com/Hdchipeo/deskbot/actions/runs/51983430483) và [iOS IPA](https://github.com/Hdchipeo/deskbot/actions/runs/51983430537). Đối chiếu head SHA, gói tải về, checksum và trạng thái ký trong báo cáo P3.1 trước khi dùng.
- Workflow Android cấu hình release không ký. Workflow iOS đóng gói `iphoneos` bằng `--no-codesign`. P4 cần ký gói Android/iOS theo quy trình của team để thử trên điện thoại. Để chạy simulator/emulator, dùng bản fixture debug trỏ loopback hoặc staging cô lập. Quyền GitHub hiện tại cho phép push code review, còn cập nhật workflow yêu cầu phạm vi `workflow`.
- Smoke loopback dùng D1/R2/DO mới, Gateway mock/native và auth giả lập. Hai owner/hai robot qua đổi preset, override, reset, `409`, đổi chủ, Pending/Applied/Degraded, cache/quota và publish/rollback. Staging từ xa cần xác minh đủ D1/R2/DO, Gateway, auth và dữ liệu riêng trước khi dùng cùng fixture.
- Gate P4 còn mở gồm chạy Web/App thật qua staging, nghiệm thu DB-001, rollback và pilot 3–5 người. Chạy lại các ca quyền sở hữu, snapshot và ACK ở staging trước pilot.
- Artifact CI [APK](https://github.com/Hdchipeo/deskbot/actions/runs/51983430483/artifacts/17925851907), [AAB](https://github.com/Hdchipeo/deskbot/actions/runs/51983430483/artifacts/17926066513) và [IPA](https://github.com/Hdchipeo/deskbot/actions/runs/51983430537/artifacts/17925419866). GitHub giữ các gói đến 25/01/2027 UTC.

## P3.2 · Giao diện Giọng của Nemo

- Web và native dùng cùng panel Flutter. Hero tóm tắt giọng và trạng thái ACK bằng tiếng Việt. Thẻ giọng cho phép chọn và nghe độc lập. Nút Áp dụng ghi thay đổi, còn Khôi phục mặc định chỉ chuẩn bị bản nháp. Khi offline hoặc gặp `409`, panel báo trạng thái và giữ bản chỉnh sửa thích hợp.
- Chạm Nghe thử để tải mẫu và chạm Phát mẫu để phát. So sánh bản gốc/bản Nemo nằm trong mục mở rộng. Chuyển mẫu, đổi thiết bị hoặc rời màn hình sẽ dừng phát. Revision, ACK và tùy chọn bypass nằm trong Chi tiết nâng cao.
- Vai trò, locale và luyện tiếng Anh ở Cách Nemo trò chuyện. Cao độ/độ sáng vẫn khóa theo gate parity. REST, WebSocket, cache, feature flag và cấu hình Gateway kế thừa nguyên trạng.
- Dùng CI của commit P3.2 cho các bước ký bản thử. Staging cô lập, thiết bị native thật và DB-001 vẫn là gate trước beta. Các artifact release từ CI hiện dùng cấu hình unsigned.

## P4 · Nghiệm thu cô lập

- Nhãn hiển thị Nemo Thân Thiện và Nemo Điềm Tĩnh giữ nguyên ID preset, revision và profile đã duyệt. Hero phân biệt giọng đang dùng hoặc xác nhận gần nhất, bản đã lưu đang chờ ACK, và bản sửa chưa lưu. Cao độ/EQ owner tiếp tục khóa.
- Bản Android debug ký v2, dùng khóa thử và URL fixture loopback. Dùng đúng endpoint staging khi build bản cài pilot. CI iOS unsigned đã xác minh SHA và checksum, cần provisioning khớp bundle ID và thiết bị đích. [Run iOS P4](https://github.com/Hdchipeo/deskbot/actions/runs/51990304759)
- Web và APK Android trên emulator đã chạy 10 lượt mỗi chiều, đủ 20 ACK revision/hash/epoch từ Gateway cục bộ. D1/R2/DO, auth, robot và provider đều dùng fixture. Điện thoại thật và staging từ xa còn mở.
- Khi quay lui một preset, giữ migration additive, trở về revision đã publish bằng rollback và đợi Gateway ACK mới. Một ACK từ trước rollback không xác nhận phiên mới. Dùng bypass theo từng thiết bị làm phương án giảm rủi ro.
- Gate release giữ HOLD cho đến khi staging từ xa được xác minh, có kiểm thử điện thoại thật và nghiệm thu DB-001 tại loa. Dashboard Gemini cho thấy Tier 1 cho dự án Nemo-Voice-Gateway. Đối chiếu credential của Gateway pilot với đúng dự án và kiểm tra lại quota ngay trước đợt live. Xem [bảng kết quả P4](Nemo_Voice_Studio_P4_Report.md) và log đã che bí mật.

## P4.1 · UI review và release readiness

- UI `e5ffc7d4329f65075c040efd57d0ded9888d3b14` nằm trên nhánh local `codex/nemo-voice-studio-p41-review`. Panel Customize dùng danh sách gọn, play/pause độc lập và một nút áp dụng. Bản đã lưu còn chờ snapshot giữ trạng thái Pending, dòng chờ biến mất khi có ACK phù hợp. Xem [báo cáo P4.1](Nemo_Voice_Studio_P4_1_Report.md) cùng ảnh/video.
- Flutter 41/41, Cloud API 143/143. Chrome loopback có Pending → ACK đúng → Applied, kiểm `409`, A/B, 390/768/1320 px. Theme tối được kiểm ở component. API, DSP và catalog P4 giữ nguyên.
- Sau duyệt UI, mở PR vào `integration/nemo-voice-graphics-v2`. Dry-run với U3 `f799fe8` không xung đột. U3 Attempt 2 đã kết thúc với V2 OFF, Jukebox dừng và bench mode tắt. Gate 12 FPS và soak 10 phút FAIL, nghiệm thu vật lý chưa chạy. [Báo cáo U3 Attempt 2](https://github.com/Hdchipeo/deskbot/blob/f799fe8ef29b26bd8004d44974f350d5569527c3/docs/graphics/Nemo_Unified_U3_Attempt2_Report.md)
- Giữ HOLD cho tới khi có staging riêng, bản ký chạy trên điện thoại, gate U3 cần thiết và nghiệm thu Voice DB-001. Chốt cửa sổ thao tác với U3, kiểm tra lại quota đúng project trước live test. P5 giới hạn 3–5 người sau khi đạt các gate. Rollback preset hoặc bypass theo thiết bị, sau đó xác nhận ACK mới.

## P4.2 · Unified handoff

- Bản duyệt cuối `51256506d02be4ed4e2e6c8f319d52d61a1b89b1` trên `codex/nemo-voice-studio-p42-review` dùng card Customize lề 16 dp, hàng giọng ≥56 dp, nhãn ACK nhỏ và Play cam vùng chạm ≥48 dp. Áp dụng chỉ hiện khi có bản nháp, các hàng vẫn giữ vị trí khi ACK. [Báo cáo P4.2](Nemo_Voice_Studio_P4_2_Report.md) ghi ảnh mobile và video của bản này.
- Dry-run với `integration/nemo-voice-graphics-v2` tại `4c212aa`: Flutter 43/43, Cloud 151/151. Staging loopback chạy migration 0001–0012, auth riêng, hai owner/hai robot giả lập, 10 lượt mỗi chiều và 20/20 ACK. Rollback preset, R2 cache, 409, đổi chủ và bypass có bằng chứng local.
- U3 Attempt 3 đang giữ phần cứng trong lúc P4.2 review. Yêu cầu bàn giao đã xếp hàng, chờ SHA đang chạy, teardown V2/bench mode và xác nhận nhả khóa. Sau duyệt mới mở PR vào integration và chạy lại trên HEAD lúc đó.
- APK arm64 debug từ merge tree `898a1b5` đã xác thực chữ ký Android Debug v2 và trỏ fixture cổng 53742. Release/P5 **HOLD** cho staging từ xa, iOS có ký, nghiệm thu điện thoại, lượt Voice DB-001 sau U3 và rollback thực tế. Kiểm quota Gemini trước Live. Pilot giới hạn 3–5 người sau khi các gate đã đạt.

## Nemo Quick Start v1.2 · Release handoff

- Ứng viên `7592287d81bcea5479897ff43c7e0dae515400c1` trên `feat/nemo-quick-start`. Draft PR vào `integration/nemo-voice-graphics-v2`. [PR #5](https://github.com/Hdchipeo/deskbot/pull/5)
- **PASS local** cho Flutter 51/51, Cloud 165/165, Worker runtime 22/22, bốn viewport với text scale 1,35, migration 0013 và phục hồi snapshot cô lập. [Báo cáo, SHA, trạng thái CI và ảnh](docs/fleet/nemo-quick-start-v1-2/Nemo_Quick_Start_V1_2_Release_Report.md)
- **CI PASS** cho Unified 4/4, Android APK/AAB unsigned sau retry NDK và iOS IPA unsigned. Artifact đúng SHA ứng viên. Bản ký và smoke DB-001 **NOT_RUN**. [Unified](https://github.com/Hdchipeo/deskbot/actions/runs/52199880788) · [Android](https://github.com/Hdchipeo/deskbot/actions/runs/52199826116) · [iOS](https://github.com/Hdchipeo/deskbot/actions/runs/52199826065)
- Ảnh trước/sau có thu gọn và mở ở cả bốn viewport. [Mobile trước](docs/fleet/nemo-quick-start-v1-2/screenshots/before-390-expanded.png) · [Mobile sau](docs/fleet/nemo-quick-start-v1-2/screenshots/after-390-expanded.png)
- **HOLD beta/production.** Firmware U2.3 của DB-001 đang dùng Control Plane cố định. Chờ đường beta đã phê duyệt cho đúng một owner và DB-001, cách ly RC1 soak, rồi xác minh backup/restore từ xa và V2 OFF tại robot trước smoke. DB-004 nằm ngoài phạm vi. [Bằng chứng M5](https://github.com/Hdchipeo/deskbot/blob/149e405f690e6eb76338fc76aad32644545c3196/docs/graphics/Nemo_M5_Early_Smoke_Report.md)
- Khi mở beta, ghim phiên bản Worker/asset/app cũ trước khi cập nhật và giữ bảng 0013 khi quay lui code. Quay lui đích beta trước nếu sai quyền, dữ liệu hoặc reconnect. Test phần cứng thật là gate riêng trước quyết định release production.

## Voice Studio · UX và Preview Fidelity

- Worktree `feat/nemo-voice-ux-preview-fidelity` tách từ beta DB-001 `b521185`. Code `689a834`. Xem [báo cáo và bảng kiểm thử](Nemo_Voice_UX_Preview_Fidelity_Report.md). Nhánh này dành riêng cho UX và preview.
- Customize dùng một Studio PATCH theo version cho giọng, vai trò, ngôn ngữ và tính cách. Giữ API cũ cho client legacy và bảo vệ trường đang do Studio quản lý. UI chờ ACK revision/hash/epoch, chỉ hiện DSP theo ACK khớp.
- Hai cặp Gemini Live thật đã xuất thành WAV và manifest. Chỉ import vào Workerd/R2 cục bộ. Tệp có provenance, SHA-256 và số mẫu clipping. Khi có cửa sổ staging được duyệt, nhập bằng endpoint Admin preview-pair với active revision, rồi kiểm lại cache và phát từ bộ nhớ qua Web/iOS/Android.
- Staging từ xa, điện thoại thật và DB-001 vẫn cần nghiệm thu. Giữ gate beta allowlist và kế hoạch Graphics/soak. Rollback cache bằng cách gỡ manifest đúng preset trong môi trường được phép.

## Voice UX · RC2 review

- [Draft PR #8](https://github.com/Hdchipeo/deskbot/pull/8) into `release/nemo-unified-rc2`. Base `6b44ecb`, reconciled code `956eb0e`, tested PR merge `ddbc47f`. [Unified RC coordination in PR #7](https://github.com/Hdchipeo/deskbot/pull/7#issuecomment-8141409060)
- [RC review report](Nemo_Voice_UX_RC_Review_Report.md) links the owner ZIP, screens, recording, existing WAVs and staging procedure. Cloud 175/175, Flutter 56/56, targeted Gateway 5/5. Unified CI 4/4. Greeting and conversation share Studio CAS with preset selection. Quick Start and migrations 0013/0014 match RC2.
- **HOLD** for owner audio/UI approval and remote publication. The isolated RC2 D1 has neither curated preset, so it has no matching active revisions. The local import rehearsal passed. Coordinate the two published preset definitions and verify target revision, provenance and checksum before any later staging import. Keep M4 soak and production untouched.

---

## 2026-12-28 · Agent 2 · Nemo UI polish and Wave 1 release readiness

- [Draft PR #10](https://github.com/Hdchipeo/deskbot/pull/10) targets RC3 `4329c3a`. App/test inputs are pinned at `3d817d74f8d669d3f575a2a4146ac909784b35ba`, based on [Draft PR #9](https://github.com/Hdchipeo/deskbot/pull/9) at `1d5accc`. The design baseline is [Nemo UI/UX Standard v1.0](docs/design/NEMO_UI_UX_STANDARD.md).
- Local Flutter **72/72**, unified CI **4/4**, both themes and five Web widths, 200% text and reduced-motion fixtures passed. Unsigned iOS and Android builds passed at the app SHA. [UI report, browser evidence and native provenance](docs/release/Nemo_UI_Final_Polish_Report.md).
- [Wave 1 release packet](docs/release/Nemo_Wave1_Release_Readiness.md) records source pins, a clean provisional UI + Instant Connect merge tree, OTA/signing gates, independent rollback and release notes.
- **GO** review. **HOLD** final integration and production. Physical iPhone/Android, DB-001 acoustic/usage soak, signed firmware/OTA rollback and owner release approval remain gates.

**Tiếp tục cho người tích hợp.** Đối chiếu lại SHA của PR #9, PR #10 và Instant Connect. Chốt một ứng viên riêng sau khi phần firmware/Gateway được review, giữ Graphics V2 OFF và giới hạn nghiệm thu ở DB-001. Chạy lại CI và build từ đúng SHA ứng viên. Bổ sung kết quả kiểm thử trên iPhone, Android, DB-001 và bằng chứng quay lui vào hồ sơ trước khi xin duyệt phát hành.
