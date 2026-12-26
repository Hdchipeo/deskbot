# Nemo Graphics V2 — P5-F Final QA & Asset Handoff Report

- **Branch:** `feat/nemo-graphics-v2`
- **Base Commit:** `4da3e59` (`graphics(p5e): complete 100/100 props, 40/40 anims, 80/80 Foley + refine 5 P5-D scenes`)
- **Candidate Bundle:** `nemo-graphics-v2-p5f-rc1` (`scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/`)
- **Candidate `SHA256SUMS` digest:** `f030a8c27ae7cf1cf0806fd97e75f1ede56db0a6307f4842ddd876a3ac952e65` (`131` files hashed & verified)
- **Scope:** Offline QA & Asset Handoff only. **Không** flash DB-001, **không** deploy, **không** ghi đè `Library50`, **không** tối ưu FPS. Giữ `DeskbotEyes` SDF (`emo_classic`), Rev.4 Stylized 2.5D Stage, `kMinPsramReserveBytes = 160 KiB`, `V2 = OFF`.

---

## 1. 4 tinh chỉnh hình ảnh cuối (Phase 1)

| Hạng mục | Tinh chỉnh kỹ thuật | Kết quả thực đo |
| --- | --- | --- |
| `s05_read_book` | Nghiêng sách về phía Nemo (`rot_x=-26°`, `ortho_scale=3.20`) lộ mặt lưng matte teal + trang lật cong `170°` phía trên gáy; giữ kính static ROI `252×84 (1f)` | `l2=156×102 (56f)`, **`r2=217.3 KiB`** *(giảm thêm từ `229.6 KiB`)*, `worst_r=164.9 px`, `out=0` |
| `s13_plant_care` | Tính `tip_w = spout_tip.matrix_world.translation` thực tế trong Blender sau `view_layer.update()` để dòng 5 giọt cyan chảy **đúng từ đầu vòi vàng** xuống đất | `l2=188×178 (52f)`, `r2=211.9 KiB`, `worst_r=193.1 px`, `out=0`, `occ=0.0%` |
| `s11_puzzle` | Chỉnh hình học rãnh/chốt khớp đồng tâm: `PBaseSlot` lõm (`y=+0.02`), `base` mép phải `x=+0.03`, `mover` snap `x=+0.44` với chốt `PMovTabL` đồng tâm tại `x=0.00` | `l2=186×104 (52f)`, `r2=133.0 KiB`, `worst_r=180.8 px`, `out=0`, `occ=0.0%` |
| `p100` `paper_boat` | Dựng lại bằng `bmesh` thành thuyền giấy origami chuẩn: thân hình thang loe, hai mũi nhọn, đỉnh buồm tam giác sắc nét, viền teal mờ | `120×86`, `occ=0.0%`, `edge=0`, idempotent 3× PASS |

---

## 2. Kết quả Audit 100 / 40 / 80 & Audio QA (`p5f_audit_metrics.json`)

- **Props:** **`100/100`** ID duy nhất (`p001–p100`), `100` slug duy nhất, **`0` planned** (`20` `approved`, `80` `review_required`), `100/100` LVGL9 `RGB565A8` `.bin` verified header/stride/size/SHA256, `100/100` có `base_target_max_px`, `12` rigs không tính trùng vào prop.
- **Animations:** **`40/40`** active (`16` mini-scenes + `12` micros + `12` eyes), **`1` reserved (`s16_focus_timer`)**, `0` collision, `40/40` có đủ `timeline.json` + `storyboard.md`, `interrupt_policy = voice_preempts_scene`, `preemptible = true`, `z-order` `L2 < L3` hợp lệ, không dangling ID / duplicate `event_id`.
- **NGP1 Packs & PSRAM Admission:** **`28/28`** prop-bearing packs verified, **`0` admission violations** (tất cả `<= 271.5 KiB` trần Art Studio Rev.12.2, `s05_read_book = 217.3 KiB`, reserve `160 KiB` giữ nguyên), **`0` `frames_outside_r200`**.
- **Foley & Audio QA:** **`80/80`** master WAV `48 kHz / 24-bit` (`worst_peak = -2.5 dBFS`, `worst_dc = 0.0`, **`0` clipped samples**), **`40/40`** mix WAV (`worst_peak = -8.63 dBFS`, **`0` clipped samples**). Đã xác minh im lặng tuyệt đối cho `e01_idle_breathe`, `e10_thinking`, `e11_listening`, `e12_speaking`. Đã xuất **`audio_review_pack/`** (`18` cảnh: `mix.wav` + `cue_sheet.json`) để nghiệm thu nghe.

---

## 3. Ma trận kiểm thử QA (PASS / FAIL / PARTIAL / NOT_RUN)

| Hạng mục | Trạng thái | Bằng chứng thực đo |
| --- | --- | --- |
| 100/40/80 catalog, schema, z-order, dangling ID audit | **PASS** | `nemo-assets p5f-audit`: `ok: true, errors: []`, `bundle_files_hashed: 131` |
| Python regression (`test_p5_studio`, `test_graphics_v2`, `test_sd_regressions`) | **PASS** | `Ran 39 tests in 15.466s — OK` |
| Catalog validator (`nemo-assets p5-validate`) | **PASS** | `ok: true, errors: []` (`100` props `20/80/0`, `40` timelines, `80` Foley) |
| Native LVGL 9.5 RGB565A8 + CRC32 + Director (Release) | **PASS** | `[ALL PASS] deskbot_graphics_v2_test` (`16/16` alpha, barge-in, fallback) |
| Native LVGL 9.5 + CRC32 + Director (**ASan + UBSan**) | **PASS** | `[ALL PASS] build_asan/deskbot_graphics_v2_test` (zero leak / zero UB) |
| Idempotency 3× (P5-E `20/20` gồm `p100` mới) | **PASS** | Identical `(w, h, bin_sha256)` qua 3 lần chạy (cùng P5-B/C đã PASS ở `43ab5eb`) |
| Safe circle (`r ≤ 200 px`) & PSRAM admission (`≤ 271.5 KiB`) | **PASS** | `28/28` NGP1 packs `out_r200 = 0`, `admission_violations = []` |
| Audio peak / clipping / DC / silence rules | **PASS** | `80/80` masters `-2.5 dBFS`, `40/40` mixes `-8.63 dBFS`, `0` clip |
| **Library50 SD Binary Voice Test (`deskbot_voice_test`)** | **PASS** *(P6-A verified)* | Read-only run on main checkout `library50_voice_v5`: `PASS 50 timelines / 88 decoded voices; intro-once, cooldown, stale/cancel, AI preemption, no catch-up, pre-roll, touch, external music, CRC/missing guard, unchanged eye config; PCM cache 10192052 bytes` |
| **Human Art / Audio Listening Acceptance** | **NOT_RUN** | `80` prop & `34` animation giữ `review_required`; đã xuất WAV/cue pack chờ Bro nghe thử |
| **Servo physical calibration & 2ch hardware mixer** | **PARTIAL** | Authoring cues/offline mixer PASS; chưa wire calibration vật lý / stem runtime DB-001 |
| **DB-001 hardware flash / deploy / OTA** | **NOT_RUN** | Offline only; DB-001 giữ `ota_1` Rev.12.2 (`0302c31`), **`V2 = OFF`** |
| **Rev.12.2 Hardware Gate 12 FPS / Soak** | **FAIL / PARTIAL** | Carried gate chưa mở lại tối ưu FPS (`Rev.12.1 cb0640ca…` là fallback ổn định nhất) |

---

## 4. Quyết định GO / NO-GO

- **P6 Offline Scenario Studio / Web / App Integration:** **CONDITIONAL GO**
  - Đủ điều kiện kỹ thuật (`100/40/80` catalog, schema, versioned candidate bundle `nemo-graphics-v2-p5f-rc1` có `SHA256SUMS`, `capability_matrix_p6.json`, `rollback_manifest.json`, Release + ASan/UBSan PASS).
  - *Điều kiện kèm theo:* P6 phải hiển thị rõ nhãn `review_required` và chỉ pack `approved-only` cho robot; chạy lại `deskbot_voice_test` với SD bundle `Library50` đầy đủ trên máy có dữ liệu trước P7.
- **Production / DB-001 Hardware Release:** **NO-GO / HOLD until P7**
  - Chờ Bro nghiệm thu thẩm mỹ/âm thanh (`80` props + `34` anims), chốt `Library50` binary test, và xử lý Rev.12.2 `Gate 12 FPS = FAIL` / `Soak = PARTIAL` tại P7.

---

## 5. Deliverables & Rollback

- **Candidate Bundle (isolated staging):** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/` (`catalog_manifest.json`, `capability_matrix_p6.json`, `rollback_manifest.json`, `SHA256SUMS`, `sprites/`, `clips/`)
- **Audio Review Pack:** `scenarios/dist/nemo_p5_f/audio_review_pack/` (`18` cảnh: `mix.wav` + `cue_sheet.json`)
- **Review Bundle ZIP:** `scenarios/dist/nemo_p5_f/Nemo_P5_F_Review_Bundle.zip` (`6.5M`, SHA256 `c36cf82f4ac02b0612872ab6cddd991a65a3e108a049a119ffad8f7621f4bde6`)
- **Official Handoff:** `docs/graphics/HANDOFF.md`
