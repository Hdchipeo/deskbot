# M6-Pre — Báo cáo Private Production Beta (CHỈ DB-001 & Tài khoản Owner của Bro)

- **Ngày thực hiện:** `2026-12-28` (`UTC+7`)
- **Nhánh riêng biệt:** `beta/db001-private-prod` (code commit **`29474a52a2dcaed82d88f2eaeeb133234eae1bf6`**)
- **Nhánh không bị sửa đổi:** `origin/main` (`a00e56b91151a97859315abb3909e83bfdb557ca`) · `origin/release/nemo-unified-rc1` (`149e405f690e6eb76338fc76aad32644545c3196`)
- **Phạm vi:** **DUY NHẤT** robot **DB-001 (`deskbot-01`)** + tài khoản owner của Bro (`ownership_version=1`). **KHÔNG** rollout fleet, **KHÔNG** OTA production, **KHÔNG** public release, **KHÔNG** chạm DB-004 (`deskbot-04`), **KHÔNG** bật Graphics V2, **KHÔNG** gọi Gemini Live API.
- **Kết luận tổng thể:** **`READY_FOR_BRO_PRIVATE_BETA`** *(Backend, D1 additive, fail-closed allowlist, Gateway RC1 DSP preview & unsigned IPA đều `PASS`. Phần nghiệm thu vật lý iPhone Sideloadly + exact `applied` ACK thật từ DB-001 + hội thoại Gemini Live vẫn `READY_FOR_BRO / NOT_RUN`; M5 72h & M4 48h dwell đang `IN_PROGRESS`. Tuyệt đối chưa coi đây là M5/M6 full PASS.)*

---

## 1. Audit Production & Backup trước Triển khai

| Hạng mục | Trước triển khai | Sau triển khai / Bằng chứng |
| --- | --- | --- |
| Production Worker (`deskbot-cloud`) | Active rollback pin **`41f06a92-57fe-47a8-b501-617f5bdf0fe8`** (`2026-12-24T18:10:22.270Z`) | Base default-OFF: `7777c03c-0931-496c-bafe-bcbeeeaf66ea` → Active Private Beta: **`e018f8ab-ab1e-49ae-9275-f7a5147b98aa`** (`2026-12-28T01:05:40.770Z`) |
| Production D1 (`deskbot-nemo-db`, `fd21b724-b1cb-4e33-a185-24a67219f462`) | Migrations `0001..0009` (`471,040 B`), `4` users, `4` devices | Additive migrations `0010`, `0011`, `0012` (`4.23 ms`, `577,536 B`). Zero drop/delete. |
| Secrets hiện có (chỉ tên) | `DASHBOARD_ADMIN_KEY`, `GOOGLE_CLIENT_ID`, `GOOGLE_CLIENT_SECRET`, `MCP_HUB_API_KEY`, `NEMO_JWT_SECRET`, `VOICE_GATEWAY_SHARED_SECRET` | Bổ sung 2 secret scoped: `VOICE_STUDIO_BETA_ALLOWLIST` (`<owner>:deskbot-01:1`), `VOICE_STUDIO_BETA_ENABLE` (`true`). Không lưu UUID/secret vào git. |
| `voice_gateway_policy` | `enabled=1`, `default_device_daily_minutes=30`, `fleet_daily_minutes=120` | Không thay đổi |
| **DB-001 (`deskbot-01`)** | `ownership_version=1`, `mode=nemo_pilot`, `preset=vi_general`, `provider=gemini`, `voice=Aoede`, `config_version=20` | **Không đổi**; firmware **U2.3** (`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`, `V2=OFF`, `0` reflash) |
| **DB-004 (`deskbot-04`, stable-only)** | `ownership_version=1`, `mode=xiaozhi`, `voice=""`, `config_version=2` | **Bất biến byte-for-byte** (`DB004_DEVICES_STILL_IDENTICAL`, `sound_preset_id=null`, `pinned_revision=null`, `dsp_override=null`, `db004_applied_rows=0`) |
| **Backup D1 & Gateway (`chmod 600` ngoài repo)** | — | D1 SQL: `~/.nemo_bench_backups/prod_m6_pre/deskbot-nemo-db-pre-m6pre.sql` (`179 KiB`, SHA-256 `529269b1d92613fe325d80bbd79391d3ac008a949dd7ded79b3f3a5ad5e7fbe8`) · DB-004 pre-hashes: `50a92f99…` / `fe56b6e1…` · Gateway: `run.sh.pre_m6pre.bak`, `env.pre_m6pre.bak` |

---

## 2. Cơ chế Feature Flag & Allowlist Fail-Closed (Server-Side)

Đã triển khai mới `cloud/deskbot-cloud/src/voice_studio_beta_gate.mjs` và đấu nối vào mọi đường read/write/preview/admin/internal:

- **`VOICE_STUDIO_ENABLED`** / **`VOICE_STUDIO_BETA_ENABLE`**: mặc định **OFF (`false`)** trong `wrangler.jsonc`.
- **`GRAPHICS_V2_ENABLED`**: khóa **OFF (`false`)** trong `wrangler.jsonc` — trả `HTTP 404 {"ok":false,"error":"graphics_v2_disabled"}` kể cả khi Voice Studio beta đang bật.
- **`VOICE_STUDIO_BETA_ALLOWLIST`**: chỉ chấp nhận bộ 3 chính xác `<owner_user_id>:<device_id>:<ownership_version>`. Giá trị wildcard `"*"` bị **từ chối fail-closed** trên mọi môi trường khác `staging`.
- **Các endpoint được bảo vệ server-side:**
  - `GET /api/v1/voice/presets` (`nemo_api.mjs`) → kiểm tra `isOwnerAllowedForVoiceStudio` (`404` nếu ngoài scope).
  - `GET/PATCH /api/v1/devices/:id/voice-config/studio` & `POST .../studio/preview` (`nemo_api.mjs`) → kiểm tra `isDeviceAllowedForVoiceStudio` (kiểm cả `owner_user_id`, `device_id`, `ownership_version`).
  - `/api/admin/voice-gateway/presets*` & `/api/device/:id/voice-config/studio` (`worker.mjs`) → fail-closed `404`.
  - `/api/internal/voice-gateway/authorize` (`nemo_voice_api.mjs`) → chỉ phát hành Studio snapshot khi device nằm trong allowlist; robot ngoài scope giữ nguyên luồng legacy 100%.
  - `/api/internal/voice-gateway/applied` (`nemo_voice_api.mjs`) → fail-closed `404` với robot ngoài scope (kể cả khi gửi đúng `VOICE_GATEWAY_SHARED_SECRET`).
  - Đổi `ownership_version` (chuyển chủ) → thu hồi quyền allowlist **ngay lập tức**; đồng thời staging wildcard vẫn giữ nguyên mã `409 stale_snapshot` cho kiểm thử cũ.
- **Kiểm thử tự động:** `npm --prefix cloud/deskbot-cloud run build` **PASS** · Full Cloud test suite **`165/165` PASS** (gồm `3/3` test mới `voice_studio_beta_gate.test.mjs`) · `validate_staging_config.mjs` `ok: true` · `wrangler deploy --dry-run` **OK** (`616.72 KiB` / gzip `137.10 KiB`).

---

## 3. Bằng chứng Triển khai & Kiểm chứng Live Production

### A. Kiểm tra Default-OFF TRƯỚC khi bật secret (trên `7777c03c-0931-496c-bafe-bcbeeeaf66ea`)
- `GET /api/device/deskbot-01/voice-config/studio` → **`HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}`**
- `GET /api/device/deskbot-04/voice-config/studio` → **`HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}`**
- `GET /api/admin/voice-gateway/presets` → **`HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}`**

### B. Nâng cấp Production Voice Gateway lên RC1 + Native DSP
- Binary: `~/.config/nemo-voice-gateway/bin/nemo-voice-dsp` (SHA-256 `6a67b51eaa491349b99efb7967603c4b7dca46366de47544eca4cad260a8b4bb`), cấu hình `NEMO_DSP_DEVICES="deskbot-01"`, giữ nguyên `env` (`NEMO_DEVICE_ALLOWLIST` 3 entries cho DB-001).
- **Sự cố gặp phải & cách xử lý gốc rễ:** Lần khởi động đầu trả `503 preview_renderer_unavailable` do `com.deskbot.nemo-voice-gateway.plist` giữ `WorkingDirectory` cũ ở `feat-nemo-voice-gateway` (`8d169d7`), Python ưu tiên `cwd` trước `PYTHONPATH`. Đã thêm `cd .../nemo_graphics_v2_implementation/services/nemo-voice-gateway` vào `~/.config/nemo-voice-gateway/run.sh`, restart LaunchAgent → **PID `25127`** xác nhận qua `lsof -p 25127 | grep cwd`, `/healthz` local & `https://voice.chotdiy.store/healthz` đều **`ok`**.

### C. Presets & Kiểm tra Cách ly Live (`scenarios/dist/nemo_m6_pre/live_beta_verify.json`)
- **`default_preset_id`: `null`** (không ảnh hưởng thiết bị mặc định).
- **`zephyr-b` (*Nemo Thân Thiện*):** `voice=Zephyr`, `dsp_profile=zephyr-38-8-p2-f103-v1`, `preview={pitch:2, formant:1.03}`, `version=3`, `active_revision=2`, `draft_has_raw=true` (WAV 24 kHz ngoại tuyến `say -v Linh`).
- **`sadachbia-06` (*Nemo Điềm Tĩnh*):** `voice=Sadachbia`, `dsp_profile=bypass`, `preview={pitch:0, formant:1}`, `version=3`, `active_revision=2`, `draft_has_raw=true`.

| Kiểm tra Live Production | Kết quả | Bằng chứng |
| --- | --- | --- |
| `GET /api/device/deskbot-01/voice-config/studio` | **`PASS`** | `HTTP 200`, `mode="nemo_pilot"`, `config_version=20`, **`applied: null`** (trung thực, không fake ACK) |
| `GET /api/device/deskbot-04/voice-config/studio` | **`PASS`** | `HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}` |
| `GET /api/device/deskbot-03/voice-config/studio` | **`PASS`** | `HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}` |
| `GET /api/device/deskbot-02/voice-config/studio` | **`PASS`** | `HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}` |
| `POST /api/internal/voice-gateway/applied` (`deskbot-04`, có secret) | **`PASS`** | `HTTP 404 {"ok":false,"error":"voice_studio_unavailable"}` |
| `POST .../presets/zephyr-b/draft-preview` (live DSP qua Tunnel) | **`PASS`** | `HTTP 200 audio/wav`, `238,700 B`, valid `RIFF/WAVE`, SHA prefix `7ba39e109082cd32` |
| `POST .../presets/sadachbia-06/draft-preview` (bypass) | **`PASS`** | `HTTP 200 audio/wav`, `217,270 B`, valid `RIFF/WAVE`, SHA prefix `7154bc3ac6593582` |
| `GET /api/v1/devices/deskbot-01/graphics-v2/catalog` (unauth) | **`PASS`** | `HTTP 401 Missing Bearer token` (`GRAPHICS_V2_ENABLED="false"`) |
| DB-004 D1 immutability | **`PASS`** | `DB004_DEVICES_STILL_IDENTICAL`, `config_version=2`, `sound_preset_id=null`, `db004_applied_rows=0` |
| DB-001 Read-Only Cloud RPC | **`PASS`** | `v2_enabled=false`, `crc_selftest_ok=true`, `psram_largest=573,440 B`, `dma_min=15,211 B`, `vg_url="wss://voice.chotdiy.store/voice"`, `fallback_count=0` |
| Gemini Live API calls trong kiểm thử | **`PASS`** | **`0`** calls |

---

## 4. Unsigned iOS IPA Builds (Sideloadly — GitHub Actions)

| Bản build | Nhánh / Commit | Workflow Run | Artifact ID | Kích thước | `NemoApp-unsigned.ipa` SHA-256 (khớp provenance) | Đường dẫn cục bộ |
| --- | --- | --- | --- | --- | --- | --- |
| **M6-Pre Production Beta** (`deskbot-api.chotdiy.store`) | `beta/db001-private-prod` @ `29474a52a2dcaed82d88f2eaeeb133234eae1bf6` | [`52199480560`](https://github.com/Hdchipeo/deskbot/actions/runs/52199480560) (`success`, `11m54s`) | `18012116704` | `15 MB` (zip `15,989,094 B`) | **`2a7ca95f055e2f3ff2847885306b24f8fb9215a78474cde7fee69f050a47c34b`** | `scenarios/dist/nemo_m6_pre/ios_prod_beta/NemoApp-unsigned.ipa` |
| **M5-A.3 Staging Fixture** (`staging-api.chotdiy.store`) | `release/nemo-unified-rc1` @ `149e405f690e6eb76338fc76aad32644545c3196` | [`52197404823`](https://github.com/Hdchipeo/deskbot/actions/runs/52197404823) (`success`, `12m46s`) | `18010962393` | `15 MB` (zip `15,989,192 B`) | **`6313b2bd967531d4c9e199b10e40d6a85fea5a6c279f231a9f3a284e5a7d45df`** | `scenarios/dist/nemo_m5_a_3/ios_sideload/NemoApp-unsigned.ipa` |

> **Lưu ý cài đặt:** Bro tải trực tiếp `NemoApp-unsigned.ipa` từ đường dẫn cục bộ trên Mac mini (hoặc từ GitHub Actions artifact) và ký bằng **Sideloadly** bằng Apple ID cá nhân (không cần Xcode/ADP). Lưu ý bản ký Apple ID miễn phí cần refresh mỗi 7 ngày.

---

## 5. Audit Chính sách AEC / Wake / Barge-In & Theo dõi Nền

- **Phát hiện kiến trúc AEC/Wake (không cần sửa firmware):**
  - `firmware/xiaozhi-esp32/main/application.cc:1674–1684`: khi chạy `nemo_pilot` với `CONFIG_USE_DEVICE_AEC=y`, robot dùng **`kListeningModeRealtime`** (full-duplex); fallback XiaoZhi dùng `kListeningModeAutoStop` (half-duplex).
  - `application.cc:1438–1444` & `1548–1558`: khi ở `kListeningModeRealtime`, **mic AEC full-duplex luôn BẬT trong lúc nói và local WakeWord chủ động TẮT theo thiết kế**. M5-A.2 barge-in `0/3` là do gọi wake word trước `MockProvider` (không có bộ phát hiện speech RMS).
  - Nút BOOT (`esp32-s3-touch-amoled-1.75-deskbot.cc:946–961`) và chạm đơn AMOLED (`:5115`) đều gọi `ToggleChatState()`.
- **Harness tương tác M5-A.3 (`scenarios/dist/nemo_m5_a_3/run_m5_a3_interactive.py`):** Đã sửa triệt để lỗi timing âm bằng VAD speech-onset + 300 ms silence (`speech-end` → `speaker-start`), tích hợp `VadBargeInMockProvider`, 7 file PCM16 tiếng Việt ngoại tuyến, unit test **`6/6` PASS** (`test_m5_a3_harness.py`), tail read-only từ `db001_serial_72h.log`.
- **Logger 72h DB-001 (`task-7093`, PID `18065`, `/dev/cu.usbmodem21201`):** **`RUNNING`** (`elapsed=1537.8 s`, `991` dòng, **`51` health samples**, **`panic_count=0`**, **`guard_breach_count=0`**, `dma_min_seen=25,895 B`, `psram_largest_min_seen=557,056 B`, `music_drops=0`, `sd_scenarios=50`; đích kết thúc `2026-12-31T00:47:37Z` — **CHƯA PASS trước 72h**).
  - Ghi chú lần mở cổng đầu tiên tạo 1 pulse `rst:0x15 (USB_UART_CHIP_RESET)` (không phải panic); daemon giữ cổng mở liên tục suốt 72h và tự động decode `Backtrace:` qua `xiaozhi.elf` nếu xảy ra lỗi.
- **M4 48h Staging Dwell (`task-6571`):** **`197/576`** (`failures_total=2`, giữ nguyên `[55, 184]` TLS handshake timeout >15s, hồi phục sạch), không bị reset.

---

## 6. Bảng Gate Matrix Trung thực

| Gate | Trạng thái | Ghi chú |
| --- | --- | --- |
| Prod audit, D1 backup, rollback pin | **`PASS`** | D1 SQL `179 KiB` (`529269b1…`), rollback `41f06a92…`, DB-004 pre-hashes |
| Default-OFF feature flags & fail-closed allowlist | **`PASS`** | `165/165` unit test + live OFF `404` + live ON `200/404` |
| Prod D1 additive migrations `0010..0012` | **`PASS`** | `4.23 ms`, DB-004 bất biến |
| RC1 Voice Gateway & live DSP preview | **`PASS`** | `zephyr-b` & `sadachbia-06` `200 audio/wav` qua Tunnel |
| Prod Beta Unsigned iOS IPA (`29474a5`) | **`PASS`** | Run `52199480560`, SHA `2a7ca95f…` |
| M5-A.3 Staging Unsigned iOS IPA (`149e405`) | **`PASS`** | Run `52197404823`, SHA `6313b2bd…` |
| iPhone Sideloadly → Voice Studio → Preview/Apply/Sync/Stale/Rollback | **`READY_FOR_BRO / NOT_RUN`** | Chờ Bro cài IPA & đăng nhập tài khoản owner |
| Exact `applied` ACK thật từ DB-001 | **`READY_FOR_BRO / NOT_RUN`** | Hiện `applied: null` trung thực (không fake ACK) |
| Hội thoại Gemini Live thật trên DB-001 | **`HOLD`** | Chờ Bro xác nhận budget/quota trước khi test |
| M5-A.3 Wake 10x / 6 thanh / Barge-in / Fallback có observer | **`READY_FOR_BRO / NOT_RUN`** | Sẵn sàng qua `run_m5_a3_interactive.py` |
| M5 72h Logger (`task-7093`) | **`IN_PROGRESS`** | `0.43h / 72h`, `0` panic, `0` breach |
| M4 48h Staging Dwell (`task-6571`) | **`IN_PROGRESS`** | `197/576`, `failures_total=2` (`[55, 184]`) |
| Graphics V2 / Fleet Rollout / OTA Prod / Merge `main` | **`HOLD`** | Khóa cứng ngoài scope |

---

## 7. Checklist Test Thực tế cho Bro & Lệnh Rollback Khẩn cấp

### Checklist Bro thực hiện trên iPhone + DB-001
1. Cài `scenarios/dist/nemo_m6_pre/ios_prod_beta/NemoApp-unsigned.ipa` (`SHA256: 2a7ca95f…`) bằng **Sideloadly**.
2. Đăng nhập **tài khoản owner của Bro** → chọn **DB-001 (`deskbot-01`)** → mở **Giọng của Nemo**:
   - Nghe thử **Nemo Thân Thiện** (`zephyr-b`) & **Nemo Điềm Tĩnh** (`sadachbia-06`).
   - Áp dụng `zephyr-b`, kiểm tra đồng bộ Web (`https://nemo.chotdiy.store/app/`), sau đó thử 1 request stale revision (nếu cần) và đổi về `sadachbia-06` / rollback.
3. Mở 1 phiên nói chuyện thật trên DB-001 (sau khi Bro duyệt ngân sách Gemini Live) → kiểm tra `applied` chuyển từ `null` → **`applied`** với đúng `snapshot_hash`, `actual_dsp="zephyr-38-8-p2-f103-v1"` (cho `zephyr-b`) và `bypass` (cho `sadachbia-06`), đồng thời xác nhận DB-001 không panic trên `logger_status.json`.
4. (Tùy chọn) Chạy `python3 scenarios/dist/nemo_m5_a_3/run_m5_a3_interactive.py --mode all` để đóng wake 10x, 6 thanh, barge-in AEC & fallback `:18082`.

### Lệnh Rollback Khẩn cấp (Tắt ngay lập tức trong <10 giây)
```bash
# 1. Tắt ngay flag Voice Studio Beta (giữ Worker mới, fail-closed 404 toàn bộ):
cd cloud/deskbot-cloud
CI=1 /Users/dangminhtam/.npm/_npx/1bbd4feae803c2bb/node_modules/.bin/wrangler secret delete VOICE_STUDIO_BETA_ENABLE --env=""

# 2. Hoặc rollback toàn bộ Production Worker về bản gốc 2026-12-24:
CI=1 /Users/dangminhtam/.npm/_npx/1bbd4feae803c2bb/node_modules/.bin/wrangler rollback 41f06a92-57fe-47a8-b501-617f5bdf0fe8 --env="" --message "Emergency rollback M6-Pre"

# 3. Rollback Local Production Voice Gateway về bản trước nâng cấp:
cp -p ~/.nemo_bench_backups/prod_m6_pre/run.sh.pre_m6pre.bak ~/.config/nemo-voice-gateway/run.sh
launchctl kickstart -k "gui/$(id -u)/com.deskbot.nemo-voice-gateway"
```
*(D1 backup khẩn cấp: `~/.nemo_bench_backups/prod_m6_pre/deskbot-nemo-db-pre-m6pre.sql`; firmware U2.3 trên DB-001 không hề bị thay đổi.)*
