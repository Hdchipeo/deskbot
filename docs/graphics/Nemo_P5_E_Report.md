# Nemo Graphics V2 — P5-E Catalog Completion Report

- **Branch:** `feat/nemo-graphics-v2`
- **Base Commit:** `8b8ccaa` (`graphics(p5d): add Playful Nemo batch (30 props, 76 Foley, 14 anims) + HANDOFF`)
- **Review State:** `review_required` (chờ user nghiệm thu thẩm mỹ & âm thanh trước khi mở **P5-F**)
- **Milestone Totals:** **100/100 props** (`20` `approved`, `80` `review_required`, `0` `planned`) · **40/40 active animations** (`6` `approved`, `34` `review_required`, `1` `reserved` `s16_focus_timer`) · **80/80 Foley clips** (`80` `authored`, `0` `planned`)
- **Scope:** Offline only. Giữ nguyên C++ `DeskbotEyes` SDF (`emo_classic`), Rev.4 Stylized 2.5D Stage, `s08_bedtime` không giường/gối/chăn, `s17_workout` một tay nắm giữa tạ, `s01/s02/s03/s06`. **Không** flash DB-001, **không** deploy, **không** ghi đè `Library50`, **không** tối ưu FPS.

---

## 1. Chỉnh sửa 5 cảnh P5-D theo điều kiện

| Cảnh | Thay đổi kỹ thuật | `L2` / `L3` | `psram_ring2` | `worst_r` / `out>200` | `occ` |
| --- | --- | --- | ---: | ---: | ---: |
| `s05_read_book` | Nghiêng sách `rot_x=24°` + bookmark đỏ + lật trang `170°`; gaze quét 2 dòng; **kính `p069` tối giản thành 1-frame static ROI (`252×84`)** | `158×114 (56f)` / `252×84 (1f)` | **`229.6 KiB`** *(giảm từ `392.7 KiB`, `-163.1 KiB`!)* | `168.9 px` / `0` | `30.3%` *(vành kính mỏng)* |
| `s11_puzzle` | Thử xoay sai `90°` (chốt hướng lên), chạm nảy lùi → nhấc xoay `90°→0°` → snap ngang khít vào rãnh kèm bounce | `186×106 (52f)` / `60×56 (24f)` | `135.2 KiB` | `180.8 px` / `0` | `0.0%` |
| `s13_plant_care` | Thêm bình tưới matte (`_build_watering_can`) nghiêng `-34°`, rót **dòng 5 giọt cyan** từ vòi xuống đất; lá héo (`42°`) bung thẳng & đung đưa | `188×170 (52f)` / `50×54 (22f)` | `203.1 KiB` | `193.1 px` / `0` | `0.0%` |
| `s04_debug_bug` | Kính lúp trong hơn (`alpha=0.14`); bug tự **phóng đại `~1.9×` (`0.55→1.06`)** khi thấu kính quét qua | `174×132 (52f)` / `60×56 (24f)` | `154.3 KiB` | `186.3 px` / `0` | `0.0%` |
| `s15_cat_friend` | Tách pivot `CatHeadPiv`: mèo **dụi đầu `±18°`**, vẫy đuôi `±28°`, giật tai; đồng bộ gaze/happy & pan/tilt mirror-nuzzle của Nemo | `134×136 (52f)` / `68×64 (24f)` | `132.3 KiB` | `183.4 px` / `0` | `0.0%` |

> **Admission budget (`Rev.12.2`):** `kMinPsramReserveBytes = 160 KiB` giữ nguyên. `s05_read_book` hạ từ `392.7 KiB` xuống **`229.6 KiB`**, nằm gọn dưới trần đã kiểm chứng của Art Studio (`271.5 KiB`).

---

## 2. Hoàn thiện P5-E (100/100 · 40/40 · 80/80)

- **20 prop cuối (`p071–p079`, `p084–p088`, `p090`, `p096–p100`):** Blender 5.3.1 (`nemo_p5e_builder.py`), camera/ánh sáng/palette Rev.4, zero baked text. **20/20 `edge_opaque_px=0`, `eye_occ_pct=0.0%`**, kích thước chẵn, idempotent `base_target_max_px`.
- **`m11_low_battery` (`1800 ms`, `review_required`):** Pin `p071` nghiêng nhẹ với thanh coral nhấp nháy ở góc trên phải (`l2=68×46, 30f`, `ngp=113,408 B`, `r2=18.3 KiB`, `worst_r=193.8 px`, `out=0`, `occ=0.0%`, `peak=-14.0 dBFS`), mắt `sleepy`/`sad` + `fx_nemo_notice` + `fx_nemo_yawn` (chỉ trigger khi pin yếu thật).
- **4 Foley clip cuối (`p5e_foley.py`):** `fx_toothbrush`, `fx_fan_whirr`, `fx_bird_chirp`, `fx_nemo_notice` (`48 kHz/24-bit` WAV + `24 kHz mono` Opus `.ogg`, `peak ≤ -1.0 dBFS`, `DC < 1e-4`). Tổng catalog: **`80 authored / 0 planned`**.
- **Master Contact Sheet toàn bộ 100 prop theo batch:** `scenarios/dist/nemo_p5_e/sheets/contact_sheet_all100_by_batch.png`.

---

## 3. Ma trận QA trung thực (PASS / FAIL / PARTIAL / NOT_RUN)

| Hạng mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| Native pack / CRC32 / path safety / negative tests | **PASS** | `[ALL PASS] deskbot_graphics_v2_test`, `alpha_fixture_log pass=16 fail=0` |
| Idempotency 3× (`base_target_max_px` + `4px` pad) | **PASS** | `20/20` P5-E identical `(w, h, bin_sha256)` qua 3 lần chạy (cùng `20/20` P5-B + `30/30` P5-C đã xác minh ở `43ab5eb`) |
| Safe circle (`r ≤ 200 px`) & edge alpha | **PASS** | `20/20` P5-E `edge_opaque_px=0`, `eye_occ=0.0%`; `5` refined P5-D + `m11` `frames_outside_r200=0` |
| Memory admission (`s05_read_book` ≤ `271.5 KiB`, reserve `160 KiB`) | **PASS** | `s05_read_book` `ring2 = 229.6 KiB` (1f static ROI `p069`) |
| Voice priority / barge-in / cancel / fallback | **PASS** | `P3 EyePoseOverlayV2 + Director mock tests` + `R12Bench` trong `deskbot_graphics_v2_test` |
| Python unit tests (`test_p5_studio.py`) | **PASS** | `Ran 17 tests in 13.493s — OK` |
| Catalog & schema validator (`nemo-assets p5-validate`) | **PASS** | `ok: true, errors: []` (`100` props: `20/80/0`, `40` timelines, `80` Foley) |
| **Art / Audio Human Acceptance (P5-C/D/E + 5 refined scenes)** | **NOT_RUN** | Đang ở `review_required` — chờ Bro nghiệm thu thẩm mỹ & nghe thử |
| **Google Drive upload** | **NOT_RUN** | Plugin `gdrive` chưa đăng nhập (`list_plugin_accounts`); đã đính kèm trực tiếp trong artifact report & ZIP |
| **DB-001 hardware flash / speaker test / deploy** | **NOT_RUN** | Offline only; DB-001 vẫn ở `ota_1` Rev.12.2 (`0302c31`), `V2 = OFF` |
| **Carried Rev.12.2 Gate 12 FPS / Soak** | **FAIL / PARTIAL** | Không mở lại tối ưu FPS trong P5 (`Rev.12.1 cb0640ca…` là fallback ổn định nhất) |

---

## 4. Deliverables & Handoff P5-F

- **Review Bundle:** `scenarios/dist/nemo_p5_e/Nemo_P5_E_Review_Bundle.zip` (`4.6M`, SHA256: `9e613bd0044848121507d4878c78d922ed4b548b01041b27e4391cf401167807`)
- **Handoff cho P5-F:** `docs/graphics/HANDOFF.md`
