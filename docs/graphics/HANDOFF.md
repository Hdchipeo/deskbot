# Nemo Graphics V2 — P5 Performance Studio HANDOFF

- **Branch:** `feat/nemo-graphics-v2`
- **Last Completed Milestones:** P5-A → P5-B → P5-B.1 (approved) → P5-C (`review_required`, QA complete) → **P5-D (`review_required`)**
- **Key Commits:**
  - `932469c`: P5-B.1 finalized & approved (`20` props + `s01, s02, s08, s17`)
  - `7cec25b`: P5-C Daily Companion (`30` props, `57` Foley, `19` anims)
  - `2a4ea27`: `s03_coding` (lid-back `128°` + keyboard bug) & `s06_sketch` (10s 5-act)
  - `43ab5eb`: Approve `s03_coding` & `s06_sketch`, fix `+8px` padding drift (`base_target_max_px`, 3× verified), enable manual blink QA in offline runner (`e03`/`e04` verified)
  - *(Next commit)*: P5-D Playful Nemo (`30` props, `18` Foley, `14` anims, reports & handoff)

---

## Current Inventory Snapshot (`nemo-assets p5-validate` = `ok: true`)

| Hạng mục | Hoàn thành | Trạng thái |
| --- | ---: | --- |
| Props (`p001–p100`) | **80 / 100** | `20` `approved` (P5-B) · `60` `review_required` (P5-C + P5-D) · `20` `planned` (P5-E) |
| Animations (`40` active, `1` reserved `s16_focus_timer`) | **39 / 40** | `6` `approved` (`s01, s02, s03, s06, s08, s17`) · `33` `review_required` · `1` `planned` (`m11_low_battery`) |
| Foley Library (`80` catalog) | **76 / 80** | `76` `authored` (`48 kHz/24-bit` WAV + `24 kHz mono` Opus `.ogg`) · `4` `planned` (P5-E) |
| Rigs (not counted as props) | `12` | Shared Rev.4 ortho camera, lighting, grip, easel, book, laptop |

---

## Carried Constraints & Hardware State (DB-001 — UNTOUCHED)

- **Firmware DB-001:** `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), **`V2 = OFF`**, `Gate 12 FPS = FAIL`, `Rev.12.2 Soak = PARTIAL`, fallback Rev.12.1 (`cb0640ca…`). `ota_0`, NVS, `Library50`, Rev.4/Rev.5/Rev.12 packs nguyên vẹn.
- **Art/Style Rules (locked):** Giữ nguyên C++ `DeskbotEyes` SDF (`emo_classic`), Rev.4 Stylized 2.5D Stage, `s08_bedtime` không giường/gối/chăn, `s17_workout` một tay nắm giữa tạ.
- **Pipeline Rule:** Mọi builder (`p5b1`, `p5c`, `p5d`, và sắp tới `p5e`) bắt buộc đọc/giữ `card["dimensions"]["base_target_max_px"]` trước khi cộng `4 px` transparent pad để đảm bảo idempotent 100%.

---

## Known Notes / Warnings

- **`s05_read_book` (`psram_ring2 = 392.7 KiB`):** Do lớp `L3` kính đọc sách `286×150` bao quanh hai mắt SDF (cực đẹp, zero che đồng tử). Trước khi deploy lên DB-001, cần admission check hoặc xuất bản kính compact/static overlay riêng.
- **Pre-existing untracked:** `sim/macos_deskbot_sim/build_asan/` (giữ nguyên, không commit).

---

## Exact Scope for Next Phase — **P5-E Catalog Completion**

1. **20 props cuối (`planned` → `review_required`):**
   - Robot status (`9`): `p071 battery`, `p072 wifi`, `p073 charging_plug`, `p074 bluetooth`, `p075 sd_card`, `p076 muted_mic`, `p077 speaker`, `p078 cloud_sync`, `p079 temperature`
   - Daily care (`6`): `p084 toothbrush`, `p085 soap_bubble`, `p086 towel`, `p087 desk_lamp`, `p088 fan`, `p090 first_aid_box`
   - Nature/animals (`5`): `p096 bird`, `p097 flower`, `p098 leaf`, `p099 mushroom`, `p100 paper_boat`
2. **1 animation cuối:** `m11_low_battery` (`1800 ms`, `p071`).
3. **4 Foley clip cuối:** `fx_toothbrush`, `fx_fan_whirr`, `fx_bird_chirp`, `fx_nemo_notice`.
4. **Sau P5-E:** Tổng hợp **100/100** props, **40/40** animations, **80/80** Foley → **P5-F QA & Staging Handoff** (full native sim, pack/CRC manifest, docs cho P6–P7).
