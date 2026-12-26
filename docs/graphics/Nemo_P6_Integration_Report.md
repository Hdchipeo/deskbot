# Nemo Graphics V2 — P6 Integration & QA Report

- **Branch:** `feat/nemo-graphics-v2`
- **Inherited Candidate Bundle:** `nemo-graphics-v2-p5f-rc1` (`SHA256SUMS` digest `f030a8c27ae7cf1cf0806fd97e75f1ede56db0a6307f4842ddd876a3ac952e65`, `131` files verified, `0` absolute path leaks)
- **Commits:**
  - `e462175` — **P6-A:** `feat(graphics-p6a): relative handoff paths, Library50 pass & staging`
  - `528654b` — **P6-B:** `feat(graphics-p6b): 7-track V2 Scenario Studio, 100/40/80 library & mixer`
  - `4459f01` — **P6-C:** `feat(graphics-p6c): Web Nemo & Flutter V2 sync, RBAC & staging ACK`
  - *(P6-D docs commit recorded in `git log -1`)*
- **Scope:** Offline / isolated staging only. **Không** flash DB-001, **không** deploy production, **không** ghi đè `Library50`, **không** merge `main`, **không** tối ưu FPS. Giữ `V2 = OFF` mặc định, `kMinPsramReserveBytes = 160 KiB`, full ROM CRC32, `psram_dma_direct = false`, và fallback `Rev.12.1` (`cb0640ca…`).

---

## 1. Tóm tắt triển khai P6-A → P6-D

| Mốc | Thành phần chính | Chi tiết kỹ thuật |
| --- | --- | --- |
| **P6-A** | Handoff hygiene, `Library50`, contract | Rewrite `72` dòng đường dẫn `/Users/...` trong `audio_review_pack/*/cue_sheet.json` sang đường dẫn tương đối (`ZERO_ABS_PATHS`, `relative_paths_verified: true`); chạy lại `deskbot_voice_test` read-only trên checkout chính `library50_voice_v5` (**PASS 50/50, 88 voices**); tạo `tools/scenario_studio/graphics_v2_catalog.py` với RBAC, `approved-only` publish gate, `409 Conflict`, strict ACK matching (`device_id`, `file_id`, `dst_path`, `revision`, `sha256`), cancel & rollback. |
| **P6-B** | Scenario Studio & Mac simulator | Nâng cấp `tools/scenario_studio/server.py` và `static/index.html` (giữ nguyên chế độ `Legacy .dbs`): bổ sung chế độ `Graphics V2 (100/40/80)`, timeline **7 track** (`Eye`, `Prop L2/L3`, `Servo Motion`, `Foley`, `Character SFX`, `Ambience`, `Voice preempts`), kéo-thả prop có thumbnail, keyframe editor, 4-bus preview mixer + voice ducking (`PARTIAL`), stage `466×466` `emo_classic` với nhãn `Preview 12/30 FPS ≠ DB-001 Hardware FPS`, PSRAM ring2 gauge, và bảng Staging & ACK. |
| **P6-C** | Web Nemo Cloud & Flutter App | Thêm `sync_graphics_v2_catalog.mjs`, `graphics_v2_catalog_data.mjs`, `nemo_graphics_v2_api.mjs` (gắn vào `nemo_api.mjs`, zero xung đột Voice Gateway), panel Apple-minimal `Thư viện Graphics V2` trong `public/index.html` & `studio.js` (đã thêm `aria-label` đạt a11y test). Trên Flutter `app/nemo_app`, thêm `graphics_v2_catalog.dart` (device-isolated controller) và `CupertinoSlidingSegmentedControl` (`Library50` \| `Graphics V2`) trong `scenarios_screen.dart`. |
| **P6-D** | QA, UI proofs & deliverables | Chụp 3 ảnh giao diện thật qua headless Chrome (`scenario_studio_v2_main.png`, `scenario_studio_v2_props_staging.png`, `web_nemo_dashboard_ctrl.png`), chạy đủ regression host/simulator/cloud/app, đóng gói `Nemo_P6_Deliverables_Bundle.zip` cục bộ có `SHA256SUMS`. |

---

## 2. Ma trận kiểm thử QA (PASS / FAIL / PARTIAL / NOT_RUN)

| Hạng mục | Trạng thái | Bằng chứng thực đo |
| --- | --- | --- |
| P5-F audit + relative paths (`0` `/Users/` leaks) | **PASS** | `run_p5f_audit()`: `ok: true, errors: [], absolute_path_leaks: 0` |
| Scenario Studio codec (`codec.py --self-test`) | **PASS** | `50` scenarios round-trip + CRC32 + temp SD bundle export |
| Scenario Studio P6 unittest (`test_studio_p6.py`) | **PASS** | `Ran 6 tests in 0.565s — OK` (`100/100` thumbnails, RBAC 403, `approved-only` 422, `409 Conflict`, ACK, rollback) |
| Asset pipeline unittest (`tools/asset_pipeline/tests`) | **PASS** | `Ran 59 tests in 16.235s — OK` |
| Cloud build + test (`cloud/deskbot-cloud`) | **PASS** | `npm run build` OK (`dashboard_ui.mjs 192346 B`); `138/138` tests PASS (0 fail, gồm `nemo_graphics_v2.test.mjs` & a11y) |
| Flutter analyze + test (`app/nemo_app`) | **PASS** | `flutter analyze --no-fatal-infos`: 0 errors; **`38/38` tests PASS** (gồm `graphics_v2_scenarios_test.dart`) |
| Native simulator smoke (`deskbot_sim --smoke-test`) | **PASS** | 18/18 sections PASS |
| Native LVGL 9.5 + CRC32 + Director (`deskbot_graphics_v2_test`) | **PASS** | `[ALL PASS] deskbot_graphics_v2_test` |
| **Library50 SD Binary Voice (`deskbot_voice_test`)** | **PASS** | Read-only main checkout `library50_voice_v5`: `PASS 50 timelines / 88 decoded voices; PCM cache 10192052 bytes` |
| Real UI screenshots (headless Chrome) | **PASS** | `scenario_studio_v2_main.png` (`215 KB`), `scenario_studio_v2_props_staging.png` (`216 KB`), `web_nemo_dashboard_ctrl.png` (`147 KB`) |
| Human art / audio listening acceptance (`80` props, `34` anims) | **NOT_RUN** | Giữ `review_required`; bị chặn tự động khỏi staging publish (`HTTP 422`) |
| Servo physical calibration & 2ch hardware mixer | **PARTIAL** | Authoring cues/mixer offline PASS; chưa wire calibration vật lý / stem runtime DB-001 |
| DB-001 hardware flash / deploy / OTA | **NOT_RUN** | Offline only; DB-001 giữ `ota_1` Rev.12.2 (`0302c31`), **`V2 = OFF`** |
| Rev.12.2 Hardware Gate 12 FPS / Soak | **FAIL / PARTIAL** | Carried gate chưa mở lại tối ưu FPS (fallback `Rev.12.1 cb0640ca…`) |
| Google Drive upload | **NOT_RUN** | Tùy chọn (plugin `gdrive` chưa đăng nhập); đã xuất ZIP cục bộ kiểm chứng `unzip -t` |

---

## 3. Quyết định Gate

- **P6 Offline Integration:** **`PASS`**
- **P7 DB-001 Bench Validation (kế tiếp khi Bro duyệt):** **`CONDITIONAL GO`**
  - Điều kiện trước P7: (1) Bro duyệt thẩm mỹ/âm thanh cho các asset `review_required` cần lên robot, (2) xác nhận nguồn USB-only & kế hoạch rollback `Rev.12.1`.
- **Production / V2 Default-ON:** **`HOLD`** (chờ chốt P7 hardware 12 FPS / soak / speaker-servo bench).

---

## 4. Deliverables cục bộ & Dung lượng đĩa

- **Gói bàn giao cục bộ:** `scenarios/dist/nemo_p6_deliverables/Nemo_P6_Deliverables_Bundle.zip`
- **Ảnh chụp giao diện thật:** `scenarios/dist/nemo_p6_deliverables/screenshots/`
- **Dung lượng đĩa Mac mini:** Trước dọn `356 MiB` (`98%`) → sau dọn an toàn `13 GiB` trống (`48%`). Không xóa `~/.gradle`, `/tmp/nemo-*`, `~/.Trash`, `candidate_bundle_v1.0`, `Library50` hay firmware backups.
