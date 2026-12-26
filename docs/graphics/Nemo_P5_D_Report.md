# Nemo Graphics V2 — P5-D Playful Nemo Report

- **Branch:** `feat/nemo-graphics-v2`
- **Phase 1 Commit:** `43ab5eb` (`graphics(p5): approve Coding/Sketch, fix +8px padding drift, enable manual blink QA`)
- **Review State:** `review_required` (chờ user duyệt **P5-C** & **P5-D** trước khi mở **P5-E**)
- **Scope:** Offline Asset Factory & Performance Studio only. Giữ nguyên `DeskbotEyes` SDF (`emo_classic`), Rev.4 Stylized 2.5D Stage, `s08_bedtime` không giường/gối/chăn, `s17_workout` một tay nắm giữa tạ. **Không** flash DB-001, **không** deploy, **không** ghi đè `Library50`, **không** tối ưu FPS.

---

## 1. Hoàn thành các hạng mục yêu cầu

1. **Chốt P5-B.1 Coding & Sketch (`43ab5eb`):** Đã chuyển `s03_coding` và `s06_sketch` sang `approved` trong `animation_catalog.json` & `timeline.json`, không redesign hoặc re-render. Bảo toàn `20` prop `approved` và `4` cảnh đã duyệt (`s01, s02, s08, s17`).
2. **Fix lỗi padding drift `+8 px` (`43ab5eb`):** Thêm `base_target_max_px` (optional) vào `prop_card.schema.json`, sửa `p5b1_refinement.py` & `p5c_daily_companion.py`. Kiểm tra **3 lần chạy liên tiếp** trên toàn bộ `20` prop P5-B và `30` prop P5-C cho kết quả **`(w, h, bin_sha256)` trùng khớp 100%**.
3. **Hoàn thiện QA P5-C (`43ab5eb`):** Phát hiện lỗi thật trong `host_lvgl_rework_runner.cpp`: `cfg.enable_auto_blink = false` khiến `DeskbotEyes::Tick()` (firmware giữ nguyên) xóa `blink_phase_ = -1.0f`, làm `e03_blink_soft` & `e04_double_blink` không khép mí. Đã sửa offline runner (`cfg.enable_auto_blink = has_blink_cue`), cập nhật `e03` (`at_ms=0`) & `e04` (`at_ms=30, 260`), chụp lại bảng `storyboard_p5c_eyes12_466.png` có nhãn `ms` và kiểm tra:
   - `e03_blink_soft`: `[14972, 0, 11492, 17552, 18544, 18552]` (1 blink)
   - `e04_double_blink`: `[18552, 14729, 0, 11190, ..., 14166, 14, 11050, ...]` (2 blinks)
   - `e10_thinking`, `e11_listening`, `e12_speaking`: strict silence (`foley=[]`, `character_sfx=[]`, `ambience=[]`).
   - `s07_weather_rain`: mây mưa rơi giọt cyan + mắt nhìn lên/nheo/nhún/cười (`fx_rain_patter`).
   - `s09_alarm_wakeup` & `m10_notify`: chuông lắc đồng bộ `fx_alarm_ring` / `fx_bell_ring`.
   - Xuất đủ contact sheet 30 prop P5-C (`contact_sheet_p5c_30props_multisize.png`, `g1/g2/g3`).
4. **Triển khai P5-D Playful Nemo:**
   - **30 prop mới** (`p039..p041, p043, p046..p060, p064..p067, p069..p070, p091..p095` → **80/100**): `2` SVG (`p049`, `p069`) + `28` Blender 5.3.1 (`nemo_p5d_builder.py`, camera/ánh sáng/palette Rev.4, zero baked text). **30/30 `edge_opaque_px=0`, `eye_occ_pct=0.0%`**, kích thước chẵn, có `base_target_max_px`.
   - **18 Foley clip nguyên bản mới** (`p5d_foley.py` → **76/80** `authored`, chỉ còn `4` clip P5-E `planned`: `fx_toothbrush`, `fx_fan_whirr`, `fx_bird_chirp`, `fx_nemo_notice`).
   - **14 animation/scene mới** (`39/40` active timelines, chỉ còn `m11_low_battery` ở P5-E): `8` mini-scene (`s04_debug_bug`, `s05_read_book`, `s10_game_dice`, `s11_puzzle`, `s12_birthday`, `s13_plant_care`, `s14_butterfly_visit`, `s15_cat_friend`) + `6` micro-reaction (`m02_pet_happy`, `m04_confused`, `m06_sad_tear`, `m07_nervous`, `m08_idea`, `m12_search`).
   - **Fix `p069` glasses qua kiểm tra trực quan:** Đổi `viewBox="0 0 280 280"` (1:1 aspect ratio cho `resvg`), định vị hollow lenses ôm sát phía ngoài đôi mắt SDF (`86×122`, tâm `154.5` & `310.5`), zero thanh chắn đồng tử trong `s05_read_book`.

---

## 2. Số liệu 14 animation P5-D (`scenarios/dist/nemo_p5_d/p5d_report_metrics.json`)

| Scene / Micro | Thời lượng | `NGP1` (ratio) | `psram_ring2` | `worst_r` / `out>200` | `peak_left_occ` | Audio peak |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `s04_debug_bug` | `4500 ms` | `844,134 B` (`0.202`) | `156.3 KiB` | `186.3 px` / `0` | `0.0%` | `-9.46 dBFS` |
| `s05_read_book` | `5000 ms` | `> L3 glasses` | **`392.7 KiB`** | `181.9 px` / `0` | `17.4%` | `-14.50 dBFS` |
| `s10_game_dice` | `3500 ms` | `727,273 B` (`0.202`) | `152.6 KiB` | `180.8 px` / `0` | `12.5%` | `-12.50 dBFS` |
| `s11_puzzle` | `4500 ms` | `865,723 B` (`0.249`) | `130.2 KiB` | `176.4 px` / `0` | `0.0%` | `-11.50 dBFS` |
| `s12_birthday` | `5000 ms` | `1,394,945 B` (`0.267`) | `181.8 KiB` | `187.1 px` / `0` | `0.0%` | `-12.50 dBFS` |
| `s13_plant_care` | `4200 ms` | `892,159 B` (`0.237`) | `140.9 KiB` | `178.5 px` / `0` | `0.0%` | `-14.09 dBFS` |
| `s14_butterfly_visit` | `4000 ms` | `332,026 B` (`0.188`) | `65.7 KiB` | `164.7 px` / `0` | `0.0%` | `-15.96 dBFS` |
| `s15_cat_friend` | `4400 ms` | `953,055 B` (`0.277`) | `129.1 KiB` | `183.4 px` / `0` | `0.0%` | `-11.04 dBFS` |
| `m02_pet_happy` | `1300 ms` | `149,823 B` (`0.257`) | `56.5 KiB` | `187.7 px` / `0` | `0.0%` | `-10.58 dBFS` |
| `m04_confused` | `1500 ms` | `67,457 B` (`0.349`) | `15.5 KiB` | `184.7 px` / `0` | `0.0%` | `-13.50 dBFS` |
| `m06_sad_tear` | `1800 ms` | `43,639 B` (`0.214`) | `16.1 KiB` | `173.0 px` / `0` | `0.0%` | `-18.50 dBFS` |
| `m07_nervous` | `1400 ms` | `53,398 B` (`0.331`) | `15.5 KiB` | `176.1 px` / `0` | `0.0%` | `-15.50 dBFS` |
| `m08_idea` | `1200 ms` | `120,416 B` (`0.282`) | `41.4 KiB` | `190.3 px` / `0` | `0.0%` | `-12.50 dBFS` |
| `m12_search` | `1600 ms` | `212,929 B` (`0.329`) | `52.4 KiB` | `154.7 px` / `0` | `0.0%` | `-17.50 dBFS` |

> **Lưu ý ngân sách PSRAM:** `s05_read_book` có `psram_ring2 = 392.7 KiB` do lớp `L3` kính đọc sách `286×150` bao quanh hai mắt — cần đánh giá admission hoặc xuất bản kính compact/static overlay riêng khi tích hợp runtime trên DB-001 (offline P5-D vẫn đạt safe circle `out=0`).

---

## 3. Ma trận kiểm thử QA

| Hạng mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| P5-B.1 + P5-C 3× padding idempotency | **PASS** | `20/20` P5-B & `30/30` P5-C identical `(w, h, bin_sha256)` qua 3 lần chạy liên tiếp |
| P5-C eye blink / silence QA | **PASS** | `e03` 1 blink, `e04` 2 blinks; `e10/e11/e12` strict silence |
| P5-D targeted Python tests (`test_p5_studio.py`) | **PASS** | `Ran 14 tests in 9.450s — OK` |
| Catalog/schema validator (`nemo-assets p5-validate`) | **PASS** | `ok: true, errors: []` (`100` props: `20/60/20`, `39` timelines, `80` Foley) |
| Native LVGL 9.5 + CRC32 + Director barge-in/cancel/fallback | **PASS** | `[ALL PASS] deskbot_graphics_v2_test`, `alpha_fixture_log pass=16 fail=0` |
| Safe circle & edge alpha (`30` props, `14` anims) | **PASS** | `edge_opaque_px == 0` (`30/30`), `eye_occ_pct == 0.0%` (`30/30`), `frames_outside_r200 == 0` (`14/14`) |
| DB-001 flash / Deploy / Firmware FPS tuning | **NOT_RUN** | Theo ràng buộc offline; DB-001 vẫn ở `ota_1` Rev.12.2 (`0302c31`), `V2 = OFF` |
| Gate 12 FPS / Rev.12.2 Soak (carried state) | **FAIL / PARTIAL** | Không thay đổi trong P5 offline (`Rev.12.1 cb0640ca…` là fallback ổn định nhất) |

---

## 4. Deliverables & Bước tiếp theo (P5-E)

- **Review Bundle:** `scenarios/dist/nemo_p5_d/Nemo_P5_D_Review_Bundle.zip` (`5.2M`, SHA256: `f02f335c178055ff762e300089c79e97df3976cc8d9787a4da29dea80f7e9612`)
- **Handoff:** `docs/graphics/HANDOFF.md`
- **Phạm vi P5-E (chờ duyệt P5-C & P5-D trước khi bắt đầu):**
  - `20` prop cuối: `p071..p079` (robot status), `p084..p088`, `p090` (daily care), `p096..p100` (nature/animals).
  - `1` micro-reaction cuối: `m11_low_battery`.
  - `4` Foley clip cuối: `fx_toothbrush`, `fx_fan_whirr`, `fx_bird_chirp`, `fx_nemo_notice`.
