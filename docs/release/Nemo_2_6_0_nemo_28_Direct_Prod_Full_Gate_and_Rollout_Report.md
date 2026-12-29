# Nemo `2.6.0-nemo.28` Direct Production v1.0 Full-Gate & Rollout Report

- **Date:** `2026-12-29T14:12+07:00`
- **Branch / Worktree:** `feat/nemo-direct-prod-v1` · `/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_direct_prod_v1`
- **Live Worker Version (100%):** **`4fc44cb7-6562-4c81-8f82-b0c16186af86`** (`Startup 8 ms`, `181/181` Cloud tests PASS, `20/20` binding diff = `[]`, `7/7` live asset digests PASS)
- **Worker Rollback Pins:** `3c01d3d4-bc64-4f98-885e-50b38f272336` (post-`0015`) · `718af499-05d2-4da2-a401-220ca735d91e` (pre-`0015`)
- **D1 Pre-`0015` Recovery Bookmark:** `000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4`
- **Signed Candidate Firmware:** **`2.6.0-nemo.28`** (`pilot-p256`, `4,741,472 B`, `18%` free, `BINARY_PURITY=CLEAN`, **`19/19`** OTA security gates PASS, R2 verified, **`enabled=0`**)
  - `update.bin`: `0855017bff8a81d0b1bb3e3ed721d9d4ee9c4ec59c4866755057f641cde0ed02`
  - `update.manifest`: `e5a3834577f16ea4ea4c5ceb4ea12dd204f0f3026f623977af210a78b1033a28`
  - `update.sig`: `3f122c67e6908e3198e0063a7d9c20733dd60f6342297d2170785fb218fa581a`
  - `xiaozhi.elf`: `6d02d2df0ac7cf7b36d691d84b27a5036a9beba1ebd8df3bd6b00acfc45a90b3`
  - R2 object: `deskbot-sd-staging/nemo-ota/releases/nemo-28/0855017bff8a81d0b1bb3e3ed721d9d4ee9c4ec59c4866755057f641cde0ed02.bin`
- **Shared Production Gateway `:8080`:** `PID 96146` start == `96146` end (**NEVER stopped or restarted**)
- **Direct TLS Proxy `:8444`:** `PID 99422` (`NEMO_PROXY_DENY_DEVICES_FILE` audited fault-injection support; deny file cleanly absent)
- **Redaction Status:** Zero raw home/cellular public IPs, bearer/`nv1.` tokens, Cloudflare tokens, or private keys disclosed.

---

## Tóm tắt điều hành (Vietnamese Executive Summary)

- **ĐÃ KHẮC PHỤC & XÁC MINH TRÊN PHẦN CỨNG DB-001 (`2.6.0-nemo.28`):**
  1. **Sửa lỗi Cloud route-sync (`4fc44cb7-6562-4c81-8f82-b0c16186af86`):** Trước đó chủ thiết bị đổi cấu hình trên `/app/db001-beta/` (`config_version 89 → 93`) nhưng Voice Studio chưa đẩy `ws_url_override`/`secondary_ws_url` khi đổi Wake Greeting và DO chưa sync khi kết nối. Đã vá `nemo_voice_api.mjs`, `voice_studio.mjs`, `worker.mjs` (`181/181` test PASS, diff `20/20` bindings = `[]`, `7/7` hash live PASS).
  2. **Thêm fault-injection cô lập theo `device_id` ở proxy `:8444`** (`NEMO_PROXY_DENY_DEVICES_FILE` + `SIGHUP`, `88/88` test PASS, 9 skipped) — **không bao giờ dừng Gateway `:8080` chung (`PID 96146`)**.
  3. **Sửa 3 lỗi firmware phát hiện ở bài test 4G/5G thật trên `nemo.27` → phát hành `2.6.0-nemo.28` (`19/19` OTA security gates PASS, OTA thật `27 → 28` job `7351ce11`: `valid / 100%`, `0` `EAGAIN`, `0` `Channel timeout`):**
     - **Tự động quay về Direct Primary khi đang rảnh trên Secondary Tunnel:** `FallbackVoiceProtocol::SendHeartbeat()` kích hoạt `Idle recovery probe` → đã xác thực trên phần cứng thật (`Phase C` & `Phase D` đều **`recovered_to_direct: true`**, `resume_ack_ms=59 ms`).
     - **Tránh chồng 2 ngăn TLS gây tụt SRAM/DMA:** `WebsocketProtocol::ReleaseIdleResources()` + giải phóng socket cũ trước khi tạo mới → sàn **`minimal_sram`** tăng **8,7 lần** (từ `739 B` lên **`6,427 B`**), **`dma_largest`** floor tăng từ `4,864 B` lên **`6,144 B`** (ổn định `8,192–12,288 B`).
     - **Sửa nhãn telemetry `WKT`:** Secondary Tunnel báo đúng `transport=nemo_pilot`, Tertiary XiaoZhi báo đúng `transport=xiaozhi_fallback`.
  4. **Các gate ĐÃ ĐẠT (PASS):** `:8080` không dừng (`PID 96146`), failover Direct→Tunnel + voice Gemini Live, **both-routes-down → XiaoZhi (`open_ms=1402 ms`, `spk_ms=7740 ms`) → tự phục hồi Direct**, **chống tính phí trùng tuyệt đối (`voice_sessions_log`: `83/83` = `1,696 s` == `voice_usage_daily`, `billing_diff_sec: 0`)**, **5 phút idle `0 s` / `0` phiên / `11→13` ping / `0` `1006`**, lưu cấu hình qua reboot (`min_sram=12,127 B`).
- **QUYẾT ĐỊNH: GIỮ `HOLD` VỚI `DB-004 → DB-002 → DB-003` (`nemo-28` đang `enabled=0`):**
  1. Lượt chạy `nemo.28` (`task-1473`) chạy trên Wi-Fi nhà **`Minh Tam` (`192.168.1.9`, NAT hairpin)** sau lần reboot lúc `13:48:25` — **không** được tính là bằng chứng hotspot 4G/5G độc lập (dù lượt `nemo.27` lúc `13:18:44` đã chứng minh kết nối ngoài mạng thật).
  2. Trong bài burst reconnect nhanh `E1`, `free_sram` hạ `32,359 → 24,679 B` (`dma_largest 12,288 → 8,192 B`); cần kiểm tra hội tụ heap sau burst để loại trừ rò rỉ `~2.5 KB`/lần drop.
  3. Cần log nguyên văn JSON `voice_route_sync_ack` (`url`, `secondary_url`, `has_token`, `active_route`) khi chạy lại trên hotspot 4G/5G.
  4. Tình trạng robot khách hiện tại: `DB-004` (`18`, `mode=xiaozhi`, đang online `stale_min=0.5`, **giữ nguyên chưa đẩy OTA**), `DB-002` (`17`, **chưa claim** + offline `836.2 phút`), `DB-003` (`18`, offline `1,223.1 phút`).

---

## 1. Root Causes Caught & Remediated (`nemo.27` → `nemo.28`)

### Cloud Control Plane (`4fc44cb7-6562-4c81-8f82-b0c16186af86`)
1. `cloud/deskbot-cloud/src/nemo_voice_api.mjs`: `buildVoiceGatewayRpcParams()` now loads `ws_url_override` and `secondary_ws_url` from D1 when omitted from `next` (wrapped in `try/catch` for pre-`0015` compatibility).
2. `cloud/deskbot-cloud/src/voice_studio.mjs`: `handleDeviceStudioConfig()` now calls `buildRpcParams()` on wake-greeting toggles when `saved.mode === "nemo_pilot"`, not only on mode changes.
3. `cloud/deskbot-cloud/src/worker.mjs`: `DeskbotSessionDO` performs a one-time-per-session connect-time route sync (`_syncDeviceVoiceRouteIfNeeded`) for `nemo_pilot` devices with `ws_url_override` and stores sanitized `last_voice_route_ack` in DO metadata/logs (exposed via `getStatus().voice_route_sync_ack`).

### Direct TLS Proxy (`:8444`, `PID 99422`)
- `services/nemo-voice-gateway/nemo_gateway/tls_proxy.py`: Added `NEMO_PROXY_DENY_DEVICES_FILE` (`fault_deny_devices.txt`) and `SIGHUP` active connection drop per device (`fault_injected_closed_active`) so DB-001-only faults never touch `:8080` or any other robot (`88/88` tests OK, 9 skipped).

### Firmware (`2.6.0-nemo.28`)
| Defect Caught on `2.6.0-nemo.27` (`task-1378`) | Fix in `2.6.0-nemo.28` | Hardware Proof (`task-1473`) |
| --- | --- | --- |
| Pinned on Secondary Tunnel forever (`recovered_to_direct: false` in C, D, E1 `0/5`) | `FallbackVoiceProtocol::SendHeartbeat()` runs `route_selector_.ShouldProbePrimary(now_us, true)`, closes Secondary cleanly, and triggers idle preconnect back to Primary Direct | `I (230086) VoiceGw: Idle recovery probe: switching Secondary Tunnel -> Primary Direct` → `conn=28` (`TLSv1.2`); Phase D `recovered_to_direct: true` |
| `minimal_sram = 739 B` (`dma_min = 735 B`, `dma_largest = 4,864 B`) under disconnect/reconnect | `WebsocketProtocol::ReleaseIdleResources()` override + stale socket release inside `OpenAudioChannel()` + immediate peer release on failure in `deskbot_voice_gateway.cc` | **`minimal_sram_global_floor = 6,427 B`** (**8.7× improvement**), `dma_largest_global_floor = 6,144 B` (settled `8,192–12,288 B`) |
| `WKT` mislabeled Secondary Tunnel as `transport=xiaozhi` | `UpdateRouteStats()` tracks `kPrimary`/`kSecondary` → `"nemo_pilot"`, `kTertiary` → `"xiaozhi"`, and `used_fallback = false` for Secondary Tunnel | Secondary Tunnel turn `wk_2dc1d_4` logged **`transport=nemo_pilot`**; Tertiary XiaoZhi turn `wk_511bf_5` logged **`transport=xiaozhi_fallback`** |

---

## 2. Per-Gate Validation Matrix (`2.6.0-nemo.28` + `nemo.27` Cellular Proof)

| Gate | Status | Key Evidence |
| --- | --- | --- |
| Shared `:8080` Gateway never stopped | **PASS** | `PID 96146` start == `96146` end across both `task-1378` and `task-1473` |
| Cloud route-sync fix + 20-binding parity | **PASS** | Worker `4fc44cb7-6562-4c81-8f82-b0c16186af86`, `181/181` tests, `BINDING_DIFF: []`, `7/7` live SHA-256 digests |
| `nemo-28` signing & OTA security gates | **PASS** | `BINARY_PURITY=CLEAN`, `19/19 PASS`, `4,741,472 B` (`18%` free), R2 object uploaded, `enabled=0` |
| DB-001 Cloud HTTPS OTA `27 → 28` | **PASS** | Job `7351ce11-90e2-4a4d-9510-8af64f5c3d97`: `valid / 100%`, `suspend_seen=True`, `eagain_seen=0`, `chan_timeout_seen=0` |
| Reboot persistence (`A2_reboot_persistence`) | **PASS** | Explicit RTS/DTR reset → `saw_direct_after_reboot=true`, `min_sram=12,127 B`, `free_sram=34,083 B`, `dma_largest=12,288 B` |
| Direct → Secondary Tunnel failover & live voice | **PASS** | `fault_injected_closed_active count=2`, `2× denied:fault_injected`, live Gemini turn `48ea7595...` `WKT transport=nemo_pilot` |
| Auto idle recovery Secondary → Direct Primary | **PASS** | Phase C `Idle recovery probe` → `conn=28` (`TLSv1.2`); Phase D `recovered_to_direct: true`, post-recovery `resume_ack_ms=59 ms` |
| Both-routes-down → XiaoZhi → Direct recovery | **PASS** | `fault_deny_devices.txt` + `token_version=99` (`401 token_revoked`) → `Opened XiaoZhi fallback channel (open_ms=1402, total_ms=5582)`, `WKT transport=xiaozhi_fallback`, `spk_ms=7740 ms` → `recovered_to_direct: true` |
| Zero duplicate billing | **PASS** | `voice_sessions_log`: `rows=83, distinct_s=83, sum_sec=1696` == `voice_usage_daily`: `sessions=83, duration_sec=1696` (`billing_diff_sec: 0`) |
| 5-min silent idle zero-billing | **PASS** | `usage_delta_sec=0`, `usage_delta_sessions=0`, `idle_pings=11` (continuing cleanly to `#13` on `conn=33`), `idle_1006=0`, `idle_provider_events=0` |
| Known-good rollback readiness | **PASS** | Dual-slot verified (`4f102816` rollback proof, `nemo-27`/`nemo-26` archived), Worker pins `3c01d3d4`/`718af499`, D1 bookmark `000000fd-00000248-00005150-3b1904796e584cf407cd63faf752a9d4` |
| **Independent 4G/5G cellular run on `nemo.28`** | **HOLD** | `nemo.28` `A2` rejoined home Wi-Fi `Minh Tam` (`192.168.1.9` NAT hairpin). Prior `nemo.27` run (`13:18:44`) proved real external cellular connectivity, but `nemo.28` needs one independent cellular hotspot confirmation. |
| **Post-burst SRAM/DMA convergence (5× E1)** | **HOLD** | `minimal_sram_global_floor=6,427 B` (+8.7× vs `739 B`), `dma_largest_floor=6,144 B`, cycles `1–3` reconnected in 2–4s (`4–5` backed off cleanly and auto-reconnected on `conn=33`), but `free_sram` dipped `32,359 → 24,679 B` during the burst — verify full recovery/no leak. |
| **Verbatim `voice_route_sync_ack` JSON** | **HOLD** | DO connect sync & `VoiceGw` reload observed (`13:54:24→13:54:27`, `13:56:43`); capture exact `voice_route_sync_ack` JSON payload (`url`, `secondary_url`, `has_token`, `active_route`) verbatim during the cellular re-run. |

---

## 3. Fleet OTA Readiness Snapshot (`2026-12-29T14:11+07:00`)

All candidate releases remain **`enabled=0`** (`nemo-28`, `nemo-27`, `nemo-26`, `nemo-25`).

| Device | Current Build | Poll Age | Owner / Voice Config | Rollout State |
| --- | --- | ---: | --- | --- |
| `DB-001` (`deskbot-01`) | `28` (`2.6.0-nemo.28`) | `0.2 min` | Claimed / `nemo_pilot`, Direct + Tunnel | Canary (`token_version=1`, deny file absent) |
| `DB-004` (`deskbot-04`) | `18` (`2.6.0-nemo.18`) | `0.5 min` | Claimed (`f1780377...`) / `xiaozhi`, `NULL` override | **HOLD** — Stage 1 next once 3 HOLD checks pass + owner power/Wi-Fi confirmed |
| `DB-002` (`deskbot-02`) | `17` (`2.6.0-nemo.17`) | `836.2 min` | **Unclaimed (`NULL`)** / `NULL` override | **HOLD** — Stage 2 (offline ~13.9 h + unclaimed) |
| `DB-003` (`deskbot-03`) | `18` (`2.6.0-nemo.18`) | `1,223.1 min` | Claimed (`b69e4bbe...`) / `NULL` override | **HOLD** — Stage 3 (offline ~20.4 h) |

## 4. Exact Next Actions to Clear `HOLD`
1. Switch DB-001 onto an independent 4G/5G cellular hotspot (verify `Connected to WiFi:` is NOT `Minh Tam`), and capture verbatim `voice_route_sync_ack` JSON from `DeskbotSessionDO.getStatus()`.
2. Run a short `nemo.28` cellular confirmation (Direct voice turns + 1 failover/auto-recovery cycle + 5× reconnect **with** post-idle `MEM_TELEM` check confirming `free_sram` returns to `~33–34 KB` and `dma_largest` returns to `~12 KB`, zero leak).
3. Once cleared + owner confirms DB-004 5 V power & Wi-Fi readiness, promote `nemo-28` to **`DB-004` only** (preserving `mode=xiaozhi` and global Tunnel URL), verify `VALID`/cloud/reboot, then advance sequentially to `DB-002` and `DB-003` once claimed/online.
