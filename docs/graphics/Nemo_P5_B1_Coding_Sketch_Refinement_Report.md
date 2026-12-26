# Nemo Graphics V2 — Refinement Report: `s03_coding` & `s06_sketch` (10s 5-Act)

- **Branch:** `feat/nemo-graphics-v2`
- **Base Commit:** `7cec25b` (`graphics(p5c): add Daily Companion batch (30 props, 57 Foley, 19 anims)`)
- **Review State:** `review_required` (chờ user duyệt `s03_coding`, `s06_sketch` và batch P5-C trước khi mở P5-D)
- **Scope:** Offline asset/scene refinement only. Giữ nguyên style mắt `DeskbotEyes` SDF (`emo_classic`), art direction Rev.4 Stylized 2.5D Stage, `20` prop P5-B đã duyệt (`932469c`), `4` cảnh đã duyệt (`s01, s02, s08, s17`). **Không** flash DB-001, **không** sửa firmware/OTA/Library50, **không** tối ưu FPS.

---

## 1. Tóm tắt thay đổi

### `s03_coding` — Laptop quay về Nemo & bug 3D trên bàn phím (`6000 ms`)
- **Góc quay laptop:** Xoay cả màn hình + bàn phím về phía Nemo (`rot_z = 128°`, mở nắp `lid = -108°`, `ortho_scale = 3.25`). Người xem chủ yếu thấy **mặt lưng matte có logo cyan** và cạnh bên máy.
- **Sửa rig & lỗi xuyên nắp:** Sửa lỗi `matrix_parent_inverse` khi parent `TypeL`, `TypeR` và `bug` sau khi xoay `root` (dùng `.matrix_parent_inverse.identity()`). Hai tay bấm keycaps từ phía Nemo (`grip_axis="Z"`, `rx=+90°, rz=-90°`) và rụt về khi bug bò (`2160–3140 ms`), **không xuyên nắp**.
- **Bug `p015` trên bàn phím:** Thu gọn (`scale=0.46`, `bz=-0.015`), đặt trực tiếp trong `L2` trên keycaps (**0% che mắt**). Dấu tick matte `p035` (không vòng tròn) bật ở góc dưới phải (`L3`, `28` frame).
- **Đồng bộ metadata:** Sửa 3 tham chiếu cũ `136°` → `128°` trong `animation_catalog.json`, `s03_coding/storyboard.md`, và `s03_coding/timeline.json` để khớp tuyệt đối với script Blender thực tế.

### `s06_sketch` — Kể chuyện 10s 5 hồi, canvas quay vào Nemo (`10000 ms`)
- **Hướng canvas:** Khôi phục mặt tranh quay về phía Nemo (`paint_euler z = +24°`), sau đó xoay `180°` ra phía người xem (`reveal_euler z = -156°`). Dùng chung camera `300×300` với `is_holdout=True` cho `L3`, `max_contact_err = 0.00000`.
- **Cấu trúc 5 hồi:**
  1. `0–1500 ms` (Ideation): Nhìn lên phải, nghiêng đầu, `fx_nemo_idea` (`900 ms`).
  2. `1500–3000 ms` (Thinking): Nhìn xuống canvas trống, cọ dừng chờ, `fx_nemo_curious` (`1850 ms`), `fx_palette_dab` (`2800 ms`).
  3. `3000–6000 ms` (Multi-stroke Paint): 4 nét vẽ thật hình thành dần (`ArtSky` `3000`, `ArtWave` `3900`, `ArtSun` `4750`, `art_h` trái tim `5450 ms`), gaze bám đầu cọ, `fx_brush_stroke` ×4.
  4. `6000–8000 ms` (Inspect & Fix): Nheo mắt kiểm tra, chấm thêm ngôi sao 5 cánh màu amber (`art_star`) vào khoảng trời trống giữa tranh `(0.02, 0.114, 0.22)` (tránh chồng lên `ArtSun` ở `(0.40, 0.102, 0.13)`), gật đầu hài lòng.
  5. `8000–10000 ms` (Reveal & Fade): Xoay easel `180°` (`-156°`), giữ pose tự hào, `fx_easel_turn` + `fx_nemo_sparkle` + `fx_nemo_happy`, fade out mượt `450 ms`.

### Foley Library
- Thêm clip nguyên bản `fx_nemo_idea` (`character_sfx`, `320.0 ms`, peak `-3.5 dBFS`, `sha256: 2fdefa3d196eed197b23d1124505817362b5fc6b592bbaeb1961c98c8d1adb91`).
- Tổng catalog: `80` mục (`58` `authored`, `22` `planned`).

---

## 2. Số liệu kỹ thuật (`scenarios/dist/nemo_p5_b1/p5b1_report_metrics.json`)

| Chỉ số | `s03_coding` | `s06_sketch` |
| --- | ---: | ---: |
| Trạng thái | `review_required` | `review_required` |
| Thời lượng | `6000 ms` | `10000 ms` |
| `L2` | `178×144`, `108f` | `176×142`, `174f` |
| `L3` | `70×62`, `28f` | `184×116`, `122f` |
| `NGP1` size (raw / ratio) | `1,748,735 B` (`9,710,928 B` / `0.18`) | `4,239,999 B` (`24,187,392 B` / `0.175`) |
| `NGP1` `max_pair_bytes` | `18,493 B` | `29,707 B` |
| `NGP1` SHA256 | `7bdd210e6e06f3258a42d610482dec751656b06c1df25cc2e6ee76735cbfda38` | `46ac85f3c121f0af12919da0c042565e22560f13a451112753993c75e0686576` |
| `psram_ring2_kib` | `175.6 KiB` | `271.5 KiB` |
| Audit 30 FPS (`worst_r` / `out>200`) | `198.3 px` / `0` (`180f`) | `182.4 px` / `0` (`300f`) |
| `peak_left_occ_pct` | `6.4%` | `16.7%` |
| Audio cues / mix | `20` cues (`-8.63` / `-27.23 dBFS`, `dc=0.0`) | `14` cues (`-14.5` / `-30.95 dBFS`, `dc=0.0`) |
| Video 12 FPS (AAC 48 kHz) | `169,065 B` (`72f`, `6.0 s`) | `260,601 B` (`120f`, `10.0 s`) |
| Video 30 FPS (AAC 48 kHz) | `193,961 B` (`180f`, `6.0 s`) | `313,043 B` (`300f`, `10.0 s`) |

---

## 3. Kiểm thử & Xác minh

| Hạng mục | Kết quả | Bằng chứng |
| --- | --- | --- |
| Python unit tests (`unittest discover`) | **PASS** | `Ran 52 tests in 8.058s — OK` (bao gồm `test_coding_bug_in_l2_and_sketch_10s_five_acts`) |
| Catalog validator (`nemo-assets p5-validate`) | **PASS** | `ok: true, errors: []` (`props_total=100`, `approved=20`, `review_required=30`, `planned=50`, `foley_clips=80`, `signature_timelines=8`) |
| Native simulator (`deskbot_graphics_v2_test`) | **PASS** | `[ALL PASS] deskbot_graphics_v2_test` (LVGL 9.5 4×2 RGB565A8 `16/16`, `alpha_fixture_log pass=16 fail=0`) |
| Kiểm tra trực quan storyboard & A/B | **PASS** | `storyboard_p5b1_s03_coding_466.png`, `storyboard_p5b1_s06_sketch_466.png`, `ab_p5b_vs_p5b1_6scenes.png` |
| Firmware build / Flash DB-001 / Deploy | **NOT_RUN** | Theo ràng buộc offline; DB-001 vẫn ở `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), `V2 = OFF` |

---

## 4. Lỗi phát hiện & xử lý trong lúc đóng gói

- **Lỗi non-idempotent `+8 px` padding ở `p5b1_refinement.py` (và tương tự ở `p5c_daily.py`):** Khi chạy lại build, code đọc `card["dimensions"]["native_w_px/h_px"]` làm `tgt_max`, cộng thêm `8 px` lề trong suốt rồi ghi đè kích thước mới vào `card.json`, khiến 31 thẻ prop bị trôi kích thước (ví dụ `p002`: `136×132 → 144×138`, `p061`: `eye_occ 0.0% → 0.08%`).
  - **Xử lý ngay:** Đã khôi phục nguyên trạng `assets/graphics/v2/props/` bằng `git checkout -- assets/graphics/v2/props/` trước khi commit để bảo toàn `20` prop đã duyệt và `30` prop P5-C.
  - **Khuyến nghị sửa gốc:** Tách `base_target_max_px` (immutable) khỏi `rendered_w_px/h_px` hoặc trừ padding trước khi resize ở bước tiếp theo.

---

## 5. Deliverables & Gói Review

- **ZIP Bundle:** `scenarios/dist/nemo_p5_b1/Nemo_Coding_Sketch_Refinement_Bundle.zip` (`2.2M`, SHA256: `dc06eb1fbabab3315982b6ca16a89c27d188e48741e4083386a0f9cb4e048d31`)
- **Videos:**
  - `scenarios/dist/nemo_p5_b1/videos/s03_coding_12fps.mp4` (`cf2fe556…`)
  - `scenarios/dist/nemo_p5_b1/videos/s03_coding_30fps.mp4` (`1c264c27…`)
  - `scenarios/dist/nemo_p5_b1/videos/s06_sketch_12fps.mp4` (`d2e6d8af…`)
  - `scenarios/dist/nemo_p5_b1/videos/s06_sketch_30fps.mp4` (`7c851978…`)
- **Sheets:**
  - `scenarios/dist/nemo_p5_b1/sheets/storyboard_p5b1_s03_coding_466.png`
  - `scenarios/dist/nemo_p5_b1/sheets/storyboard_p5b1_s06_sketch_466.png`
  - `scenarios/dist/nemo_p5_b1/sheets/ab_p5b_vs_p5b1_6scenes.png`
- **Audio & Timelines:** `cue_sheet.json`, `mix.wav`, `timeline.json`, `storyboard.md` của cả `s03_coding` và `s06_sketch` (kèm `SHA256SUMS` trong ZIP).

---

## 6. Trạng thái DB-001 & Quyết định Gate

- **DB-001 (không thay đổi):** `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), `V2 = OFF`, `Gate 12 FPS = FAIL`, `Rev.12.2 Soak = PARTIAL`, fallback Rev.12.1 (`cb0640ca…`). `ota_0`, NVS, `Library50` và các pack Rev.4/Rev.5/Rev.12 nguyên vẹn.
- **Dừng tại Review Gate:** Chờ user duyệt `s03_coding`, `s06_sketch` (10s 5 hồi) và batch **P5-C Daily Companion** (`30` prop + `19` animation) trước khi bắt đầu **P5-D**.
