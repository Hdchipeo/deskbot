# Nemo Graphics V2 — P7 Final Acceptance Report

- **Branch:** `feat/nemo-graphics-v2` (ready for review against `feat/nemo-voice-gateway`; **NO merge to `main`, NO production deploy**)
- **Inherited Candidate:** `nemo-graphics-v2-p5f-rc1` (`SHA256SUMS` digest `f030a8c27ae7cf1cf0806fd97e75f1ede56db0a6307f4842ddd876a3ac952e65`, `131` files, `0` `/Users/` leaks)
- **Approved-6 LAN Staging Pack:** `scenarios/dist/nemo_p7_staging_approved6/` (`nemo-graphics-v2-p7-approved6-staging`, `21` files, `10,257,134 B`, `SHA256SUMS` digest **`2da54d7ac0f0f9ff225c6d6e222c5f99583508b1073cef2917aa99bf1c83bdc2`**)
  - Included: **6/6** approved signature scenes (`s01_morning_coffee`, `s02_drink_water`, `s03_coding`, `s06_sketch`, `s08_bedtime`, `s17_workout`) + **14/14** approved props + **6/6** NGP1 packs (`cof`, `wat`, `cod`, `art`, `bed`, `wrk`).
  - Excluded automatically: **34** `review_required` animations & **80** `review_required` props (**0** unapproved items in staging pack).

---

## 1. DB-001 Read-Only Preflight & Safety HOLD

| Hạng mục preflight | Kết quả thực đo | Ghi chú an toàn |
| --- | --- | --- |
| Serial port | `/dev/cu.usbmodem21201` (present, **`NO_SERIAL_LOCKS`**) | **Không mở serial / không flash** trong lượt từ xa này |
| USB / Servo power confirmation | **`HOLD`** | Chưa có xác nhận vật lý nguồn USB-only vs 5V servo/boost cho phiên P7 |
| Flash / V2-enable authorization | **`HOLD`** | Chưa có xác nhận flash mới hay bật V2 trên robot |
| Active firmware (carried Rev.12.2) | `ota_1 @ 0x5a0000`, commit `0302c31`, SHA256 `a735cf8a632d7fe4c5006f00333387d0905f4b4e36b971f77ee6287b00563147` | **`V2 = OFF` mặc định** |
| Known-good soak-verified fallback | **Rev.12.1** (`145a023`, SHA256 `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`) | Backup intact (`~/.nemo_bench_backups/` + `backup_rev8_ota1_38902d35.bin`) |
| Disk free on Mac mini | **`12 GiB` free (`48%`)** | An toàn, bảo toàn `Library50`, `ota_0`, NVS |

*Nguyên tắc không giả PASS:* Vì người dùng đang làm việc từ xa, chưa xác nhận trạng thái nguồn USB-only/quyền flash phiên này, và nghiệm thu vật lý loa/servo/false-wake không thể thay thế bằng mock từ xa, toàn bộ bài **bench vật lý P7 (LAN pull lên SD thật, loa/servo thật, 12 FPS/10m/30m soak mới)** được ghi nhận trung thực là **`HOLD / NOT_RUN`**.

---

## 2. Chỉnh UI cuối (P7-1 — Không redesign lớn)

1. **Web Nemo (`cloud/deskbot-cloud`):**
   - Sửa lỗi `undefined: undefined` ở `authBadge` trong `public/index.html` (`checkAuth()` fallback sang `mode="offline"`, `user="local"` khi thiếu field, và `"Ngoại tuyến"` khi chưa đăng nhập/lỗi mạng).
   - Hiển thị nhãn tiếng Việt rõ ràng (`Đã duyệt` / `Chờ duyệt`, `eye-only` thay vì `0 KiB`, bỏ lặp ID `e01_idle_breathe (e01_idle_breathe)`).
   - Khóa nút `#gv2PublishBtn` phía client bằng `updateGv2PublishLock()` khi chọn asset `review_required` (song song khóa server HTTP `422`).
2. **Scenario Studio (`tools/scenario_studio/static/index.html`):**
   - Khóa `#v2PublishBtn` + banner `🔒 Publish locked: <id> is review_required` khi scene đang xem chưa duyệt.
   - Đưa `Exact ACK (mock)` và `Bad ACK 409 (mock)` vào sau checkbox **`Mock/Test ACK (dev only)`** (hoặc `?mock=1`), **ẩn mặc định** trong chế độ làm việc thường.
3. **Flutter App (`app/nemo_app`):**
   - Hiển thị badge `Đã duyệt` / `Chờ duyệt` và ghi chú `· Khóa publish` rõ ràng cho scene chưa duyệt.

---

## 3. Ma trận kiểm thử P7 (PASS / FAIL / PARTIAL / NOT_RUN)

| Hạng mục | Trạng thái | Bằng chứng thực đo |
| --- | --- | --- |
| UI polish: fix `undefined`, Vietnamese labels, client `review_required` lock, mock ACK gated | **PASS** | `scenario_studio_v2_p7.png` (`220 KB`), `web_nemo_dashboard_p7.png` (`146 KB`), `test_p7_ui_locks_and_mock_ack_gate` OK |
| Approved-6 isolated staging pack (`6` scenes, `14` props, `6` NGP1) | **PASS** | `shasum -a 256 -c SHA256SUMS` (`21/21 OK`), `review_required_included: 0`, `ZERO_ABS_PATHS_OK`, `10,257,134 B` |
| Scenario Studio (`codec.py --self-test` + `test_studio_p6.py`) | **PASS** | `50` scenarios round-trip + **`7/7` OK** |
| Asset Pipeline (`tools/asset_pipeline/tests`) | **PASS** | **`59/59` OK** (run verified at P6-D, untouched in P7) |
| Cloud `deskbot-cloud` build + full suite | **PASS** | `npm run build` OK (`dashboard_ui.mjs 192627 B`); **`139/139` PASS** (gồm test UI polish mới) |
| Flutter `app/nemo_app` analyze + test | **PASS** | `flutter analyze --no-fatal-infos`: 0 errors; **`38/38` PASS** |
| Native simulator smoke (`deskbot_sim --smoke-test`) | **PASS** | All 18 sections PASS |
| Native LVGL 9.5 + CRC32 + Director (`deskbot_graphics_v2_test`) | **PASS** | `[ALL PASS]` (`SDF parity=0/30 mismatch`) |
| `Library50` SD binary voice (`deskbot_voice_test`) | **PASS** | Read-only main checkout `library50_voice_v5`: `50 timelines / 88 decoded voices; PCM cache 10192052 bytes` |
| **Carried Rev.12.2 DB-001 12 FPS Gate** (`≥11.8 FPS, p95≤95ms, und=0`) | **FAIL** *(carried)* | Unique FPS `11.86–12.02`, **`p95 = 114–122 ms > 95 ms`**, `und = 30` (backlog sau P7) |
| **Carried Rev.12.2 DB-001 Soak** (`10m / ≥100 tr`) | **PARTIAL** *(carried)* | Abort an toàn tại `166.3 s` (`32/32 OK`, transient `dma_min=3,059 B` khi false wake-word `"NEMO"`; hồi phục `25,531 B`) |
| **P7 Physical DB-001: LAN pull, Speaker/Servo, 10m & 30m Release Soak** | **NOT_RUN (HOLD)** | Đợi xác nhận nguồn USB-only/5V servo + quyền flash/bench vật lý |
| **Human Art / Audio Acceptance (`34` anims, `80` props)** | **NOT_RUN** | Giữ `review_required`, bị chặn publish ở cả client & server |
| Google Drive Upload | **NOT_RUN** | Tùy chọn (plugin `gdrive` chưa kết nối); đã đóng gói & verify ZIP cục bộ |

---

## 4. Quyết định GO / HOLD & Handoff Review

- **P7 Offline Polish, Approved-6 Staging Pack & Software QA:** **`PASS`**
- **P7 Physical DB-001 Hardware Acceptance:** **`HOLD (NOT_RUN)`** — không tự bật V2, giữ **`V2 = OFF` mặc định** và fallback ổn định **`Rev.12.1` (`cb0640ca…`)**.
- **Production / Beta Rollout:** **`NO-GO / HOLD`** (chờ chốt physical bench + duyệt 34 anim/80 props + backlog tối ưu `p95 ≤ 95 ms` / `DMA ≥ 4 KiB` khi false wake).
- **Unified Integration Review với `feat/nemo-voice-gateway`:** **`READY FOR REVIEW`**
  - Nhánh `feat/nemo-graphics-v2` cô lập hoàn toàn, **không** xung đột Voice Gateway, **không** sửa `Library50`, mặc định **`V2 = OFF`**. Chưa merge `main`, chưa deploy production.

---

## 5. Backlog sau P7 (Không hạ ngưỡng bảo vệ)
1. **Frame Pacing `p95 ≤ 95 ms`:** Giảm `tick_slip` / `dma_done` trên luồng chính LVGL (`Rev.12.2` trace chứng minh worker NGP1 ring3 đã `late=0 µs`).
2. **DMA Headroom khi False Wake-Word:** Chống `dma_min` rơi xuống `3,059 B` khi MQTT/UDP voice mở đồng thời với Jukebox (`≥ 4,096 B` cứng).
3. **Physical Servo Calibration & 2ch Hardware Stem Mixer:** Wire mapping vật lý servo & audio stem trên DB-001.
4. **D1/DO Persistence:** Chuyển in-memory staging Map ở `nemo_graphics_v2_api.mjs` sang bảng D1 trước khi đưa lên production.

---

## 6. Unified Integration with `feat/nemo-voice-gateway`

- **Remote:** `https://github.com/Hdchipeo/deskbot.git`
- **Branch URL:** `https://github.com/Hdchipeo/deskbot/tree/feat/nemo-graphics-v2`
- **Base Ref:** `origin/feat/nemo-voice-gateway` (`8d169d7`)
- **Integration Invariants:** `V2 = OFF` default; `Library50`, `ota_0`, NVS, and Voice Gateway routes/D1 tables untouched; `kMinPsramReserveBytes = 160 KiB`; full ROM CRC32; `psram_dma_direct = false`; fallback **Rev.12.1** (`cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`).
- **Release Gate:** Review branch ready; **NO merge to `main`, NO production deploy** until P7 physical bench acceptance completes.
