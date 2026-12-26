# Nemo Graphics V2 — P7 Physical Bench Preflight & Unified Integration Report

- **Branch:** `feat/nemo-graphics-v2` (base commit `6aa2086157d55e658c32a8c930c257c9fa9ddcec`)
- **GitHub Branch:** `https://github.com/Hdchipeo/deskbot/tree/feat/nemo-graphics-v2`
- **GitHub Actions CI:**
  - `Build Nemo Android APK & AAB` (`52002667402`): **`completed / success`** ([run](https://github.com/Hdchipeo/deskbot/actions/runs/52002667402))
  - `Build Nemo iOS IPA` (`52002667435`): **`completed / success`** ([run](https://github.com/Hdchipeo/deskbot/actions/runs/52002667435))
- **Safety Posture:** **NO flash, NO serial write, NO V2 enable, NO merge to `main`, NO production deploy.**

---

## 1. DB-001 Read-Only Preflight

| Hạng mục | Kết quả thực đo | Trạng thái |
| --- | --- | --- |
| USB Serial Port | `/dev/cu.usbmodem21201` (`NO_SERIAL_LOCKS`, không có tiến trình `esptool`/`idf.py`/`minicom`/`screen` hoặc Voice agent giữ cổng) | **PASS (read-only)** |
| Active Firmware (carried Rev.12.2) | `ota_1 @ 0x5a0000`, commit `0302c31`, SHA256 `a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147`, **`V2 = OFF`** | **PRESERVED** |
| Known-Good Fallback | **Rev.12.1** (`145a023`, SHA256 `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`, soak `602 s / 146 tr`) | **BACKUP INTACT** |
| Local Backups | `~/.nemo_bench_backups/{db001_preflight_20261225, db001_rev10_pre_9c4ce0f, db001_rev11d_7eec47f, db001_rev12_842d472, db001_rev12_1_145a023}` + `scenarios/dist/nemo_graphics_v2_rev9_codec/backup_rev8_ota1_38902d35.bin` | **VERIFIED** |
| Disk Free (Mac mini) | `12 GiB` free (`48%`) | **PASS** |
| Approved-6 Staging Pack | `scenarios/dist/nemo_p7_staging_approved6/` (`21` files, `10,257,134 B`, `SHA256SUMS` digest `2da54d7ac0f0f9ff225c6d6e222c5f99583508b1073cef2917aa99bf1c83bdc2`) | **READY (offline)** |
| USB-only vs 5V Servo Power Verification | **Chưa xác nhận vật lý phiên này** (remote session; chưa mở serial đọc `ExternalPowerGood()` để tránh thao tác khi chưa rõ trạng thái nguồn/servo) | **HOLD** |

---

## 2. Firmware Compatibility Audit (**HOLD Reason #1 — New Firmware Required**)

Kiểm tra trực tiếp mã nguồn đang chạy trên `ota_1` Rev.12.2 (`0302c31`):

1. **`V2SceneId` chỉ có đúng 3 cảnh pilot:**
   - [deskbot_graphics_v2_types.h](../../components/deskbot_scenarios/include/deskbot_graphics_v2_types.h):
     `enum class V2SceneId : uint8_t { kNone, kArtStudio, kCoffee, kWorkout };`
   - `V2SceneFromName()` **không** ánh xạ `s02_drink_water`, `s03_coding`, `s08_bedtime` → trả về `kNone`.
2. **LAN puller chỉ hỗ trợ 3 manifest pilot cố định:**
   - [esp32-s3-touch-amoled-1.75-deskbot.cc](../../firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot/esp32-s3-touch-amoled-1.75-deskbot.cc): chỉ có `pull_pilot`, `pull_pilot_lz4`, `pull_pilot_pair` (chưa có action pull `nemo_p7_staging_approved6` `21` file).
3. **Runtime timeline chưa wire servo & multi-bus Foley stem:**
   - Như đã ghi ở `capability_matrix_p6.json`, `servo_normalized_motion_cues` = `PARTIAL_NOT_WIRED` và `multi_bus_hardware_audio_mixer` = `PARTIAL_PREMIX_TARGET`.

**Kết luận:** Đúng theo yêu cầu *"không tự flash nếu cần firmware mới"*, việc nạp `nemo_p7_staging_approved6` lên SD và chạy đủ **6 signature scenes** (`Coffee`, `Water`, `Coding`, `Sketch`, `Bedtime`, `Workout`) **bắt buộc phải chờ bản firmware candidate mới** (thêm `V2SceneId` + `pull_approved6` + wire Foley/servo) được build/host-test/duyệt SHA256.

---

## 3. Power & Physical Observation Gate (**HOLD Reason #2**)

- Chưa có xác nhận vật lý phiên hiện tại về nguồn **USB-only vs nguồn `5V ≥ 2.5A` tách riêng cho 2× MG90S**.
- Chưa có người quan sát trực tiếp **camera / loa / servo / false-wake** tại bàn bench. Theo quy định *"dùng camera/TTS/log nếu có; phân biệt bằng chứng vật lý và mock"*, toàn bộ test vật lý P7 **giữ `NOT_RUN (HOLD)`**, không mock thay thế.

---

## 4. Carried Hardware Baseline & Backlog (Không hạ ngưỡng bảo vệ)

| Firmware | Config | Unique FPS (L2/L3) | `p95` (ms) | Underrun | Soak / `dma_min` | Gate Verdict |
| --- | --- | --- | --- | --- | --- | --- |
| **Rev.12.2** (`0302c31`, `a735cf8a…`, active **`V2 OFF`**) | `pair_ring2` | `11.86–12.02` | `114–122` (`>95`) | `30` (`cof=1, wrk=8, art=21`) | Abort an toàn `166.3 s` (`32/32 OK`, transient `dma_min=3,059 B` khi false wake `"NEMO"`, hồi phục `25,531 B`) | Gate 12 FPS **`FAIL`** · Soak **`PARTIAL`** |
| **Rev.12.1** (`145a023`, `cb0640ca…`, **fallback**) | `pair` | `11.90–12.00` | `124–128` (`>95`) | `81` (`cof=3, wrk=2, art=76`) | **`602 s / 146 tr` PASS**, `dma_min > 4 KiB` | Soak-verified fallback |

**Backlog sau P7 (không lặp tối ưu vô hạn lúc này):**
1. Mở rộng `V2SceneId` + `pull_approved6` (21 files + `SHA256SUMS`) trên bản firmware P7b mới.
2. Giảm `tick_slip` / `dma_done` trên luồng chính LVGL để đạt `p95 ≤ 95 ms` & `und = 0` (`pair_ring3` đã chứng minh worker `late = 0 µs`).
3. Giữ `dma_min ≥ 4,096 B` khi MQTT/UDP voice mở đồng thời với Jukebox (`CustomWakeWord` false trigger).
4. Wire physical servo calibration & 2ch hardware stem mixer.

---

## 5. Unified Integration Offline Audit vs `origin/codex/nemo-voice-studio-p4-review`

### 5.1 Merge-Tree Dry-Run (`git merge-tree --write-tree origin/codex/nemo-voice-studio-p4-review HEAD`)
- **0 conflict** trên `app/nemo_app/`, `components/`, `firmware/`, `tools/`, `scenarios/`, `services/`!
- **3 file cloud nguồn giao nhau đều AUTO-MERGE sạch:**
  - `cloud/deskbot-cloud/public/assets/studio.js`
  - `cloud/deskbot-cloud/public/index.html`
  - `cloud/deskbot-cloud/src/nemo_api.mjs`
- **Chỉ 1 conflict duy nhất (file auto-generated):**
  - `cloud/deskbot-cloud/src/dashboard_ui.mjs` → **giải quyết tức thì bằng `npm --prefix cloud/deskbot-cloud run build`** sau khi merge 3 file nguồn trên.

### 5.2 D1 & Durable Object Persistence Audit
- Các migration D1 hiện có trên `feat/nemo-graphics-v2`: `0001` .. `0009`.
- **Voice P4 review** đã sử dụng:
  - `0010_voice_owner_scope.sql`
  - `0011_voice_studio.sql`
- **Khuyến nghị thiết kế migration tiếp theo cho Unified Integration:**
  - Đặt số hiệu **`0012_graphics_v2_staging.sql`** (không va chạm `0010`/`0011`):
    - `graphics_v2_device_prefs (device_id PRIMARY KEY, enabled_scenarios_json, mixer_json, voice_duck_db, preview_fps, updated_at)`
    - `graphics_v2_staging_state (device_id PRIMARY KEY, revision INTEGER, state TEXT, active_ticket_json, applied_revision INTEGER, applied_bundle_sha256 TEXT, default_runtime_v2 TEXT DEFAULT 'OFF', updated_at INTEGER)`
    - Optimistic concurrency lock: `UPDATE graphics_v2_staging_state SET revision = revision + 1, ... WHERE device_id = ? AND revision = ?` (trả `HTTP 409` nếu `changes === 0`).
    - Dùng `DESKBOT_DO` hiện có để broadcast event ACK / reconnect (`graphics_v2_staging_updated`) — không cần tạo Durable Object class mới.

---

## 6. Ma trận tổng hợp PASS / FAIL / PARTIAL / NOT_RUN & GO/HOLD

| Hạng mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| GitHub branch `feat/nemo-graphics-v2` + Android/iOS CI | **PASS** | `6aa2086`, Android run `52002667402` **`success`**, iOS run `52002667435` **`success`** |
| DB-001 Read-only preflight (port, lock, backups, disk) | **PASS** | `/dev/cu.usbmodem21201` (`NO_SERIAL_LOCKS`), `5` backup dirs + `12 GiB` free |
| P7 Offline UI polish + Approved-6 pack (`21/21 SHA256`) | **PASS** | `2da54d7a…`, `ZERO_ABS_PATHS_OK`, `0` `review_required` |
| Unified Integration dry-run vs Voice P4 review | **PASS** | `3` file nguồn auto-merge sạch, chỉ `1` conflict auto-gen `dashboard_ui.mjs`, reservation D1 `0012_graphics_v2_staging.sql` |
| Rev.12.2 Firmware compatibility for 6 approved scenes | **FAIL (gap)** | Chỉ có `3` `V2SceneId` & `3` pull pilot actions — cần firmware mới |
| Carried Rev.12.2 DB-001 12 FPS Gate / Soak | **FAIL / PARTIAL** | `p95 = 114–122 ms`, `und = 30`, soak `PARTIAL` (`166.3 s`, `dma_min=3,059 B`) |
| P7 Physical Bench (LAN pull SD thật, 6 scenes, loa/servo, 10m/30m soak) | **NOT_RUN (HOLD)** | Chờ (1) xác nhận nguồn USB/servo + người quan sát bench, (2) firmware mới có đủ `6` scene + `pull_approved6` |
| Human art/audio acceptance (`34` anims / `80` props) | **NOT_RUN** | Giữ `review_required`, bị khóa cả client & server |

### Quyết định cuối
- **P7 Offline QA, Preflight & Unified Integration Readiness:** **`PASS`**
- **P7 Physical DB-001 Acceptance (6 scenes / loa / servo / 10m-30m soak):** **`HOLD (NOT_RUN)`**
- **Production / Merge `main` / V2-Default-ON:** **`NO-GO / HOLD`**
- **Unified Integration Review Branch (`feat/nemo-graphics-v2` + `codex/nemo-voice-studio-p4-review`):** **`GO (Offline Integration Branch Only)`** — giữ `V2 = OFF` mặc định và migration `0012_graphics_v2_staging.sql`.
