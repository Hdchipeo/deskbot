# Nemo Graphics V2 — P5-F QA & Staging HANDOFF

- **Branch:** `feat/nemo-graphics-v2`
- **Completed Offline Production:** P5-A → P5-B → P5-B.1 (`approved`) → P5-C → P5-D (+ 5 conditional refinements) → **P5-E Catalog Completion**
- **Key Commits:**
  - `932469c`: P5-B.1 finalized & approved (`20` props + `s01, s02, s08, s17`)
  - `7cec25b`: P5-C Daily Companion (`30` props, `57` Foley, `19` anims)
  - `2a4ea27`: `s03_coding` (`128°` + keyboard bug) & `s06_sketch` (10s 5-act)
  - `43ab5eb`: Approve `s03_coding`/`s06_sketch`, fix `+8px` padding drift (`base_target_max_px`), enable manual blink QA (`e03`/`e04`)
  - `8b8ccaa`: P5-D Playful Nemo (`30` props, `76` Foley, `14` anims)
  - *(Next commit)*: P5-E Catalog Completion (`100/100` props, `40/40` anims, `80/80` Foley) + 5 refined P5-D scenes

---

## Full Catalog Status (`nemo-assets p5-validate` = `ok: true, errors: []`)

| Hạng mục | Hoàn thành | Chi tiết |
| --- | ---: | --- |
| Props (`p001–p100`) | **100 / 100** | `20` `approved` (P5-B) · `80` `review_required` (P5-C:30, P5-D:30, P5-E:20) · **`0` `planned`** |
| Animations (`40` active, `1` reserved) | **40 / 40** | `6` `approved` (`s01, s02, s03, s06, s08, s17`) · `34` `review_required` · `s16_focus_timer` `reserved` |
| Foley Library | **80 / 80** | `80` `authored` (`48 kHz/24-bit` WAV + `24 kHz mono` Opus `.ogg`) · **`0` `planned`** |
| Rigs (not counted as props) | `12` | Shared Rev.4 ortho camera, lighting, grip, easel, book, laptop |

---

## PSRAM Admission Summary (`kMinPsramReserveBytes = 160 KiB`, `psram_dma_direct = false`)

- Verified Art Studio Rev.12.2 dual-layer ceiling: **`271.5 KiB`** (`pair_ring2`).
- **`s05_read_book` (refined):** **`229.6 KiB`** (`L2 158×114` + `L3 252×84 1f static ROI glasses`, down from `392.7 KiB`).
- **`s13_plant_care` (refined):** `203.1 KiB` (`L2 188×170` + `L3 50×54`).
- **`s04_debug_bug` (refined):** `154.3 KiB` (`L2 174×132` + `L3 60×56`).
- **`s11_puzzle` (refined):** `135.2 KiB` (`L2 186×106` + `L3 60×56`).
- **`s15_cat_friend` (refined):** `132.3 KiB` (`L2 134×136` + `L3 68×64`).
- **`m11_low_battery` (new):** `18.3 KiB` (`L2 68×46`, single-layer).

---

## Carried Hardware Gates (DB-001 — UNTOUCHED)

- **Firmware DB-001:** `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), **`V2 = OFF`**
- **Hardware gates:** `Gate 12 FPS = FAIL` · `Rev.12.2 Soak = PARTIAL` · fallback Rev.12.1 (`cb0640ca…`)
- **Preserved:** `ota_0`, NVS, `Library50`, Rev.4/Rev.5/Rev.12 packs, `sim/macos_deskbot_sim/build_asan/` (untracked).

---

## P5-F Checklist (QA & Staging Handoff cho P6–P7)

1. Nhận nghiệm thu thẩm mỹ/âm thanh của Bro cho **80 prop `review_required`** và **34 animation `review_required`** → cập nhật `approved` cho các mục đạt.
2. Pack staging bundle **approved-only** (`NGA1+NGP1` + `manifest.json` + `SHA256SUMS` + full ROM CRC32 verification).
3. Chạy full native sim verification + **ASan/UBSan** trên packer/decoder + `Library50` regression.
4. *(Chỉ khi user duyệt)* Canary staging trên DB-001 qua LAN allowlist, giữ `V2 = OFF` mặc định và không ghi đè `Library50`.
5. Xuất tài liệu contract handoff cho **P6 Studio/Web/App** và **P7 Rollout/Rollback** (giữ Rev.13 delta codec & FPS tuning ở backlog riêng).
