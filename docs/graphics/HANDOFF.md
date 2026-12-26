# Nemo Graphics V2 — Official P6 → P7 HANDOFF

- **Branch:** `feat/nemo-graphics-v2`
- **Completed Phases:** P5-A → P5-F (`00ec4f9`) → **P6-A (`e462175`) → P6-B (`528654b`) → P6-C (`4459f01`) → P6-D**
- **Candidate Bundle:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/` (`nemo-graphics-v2-p5f-rc1`, `131` files hashed, `0` absolute path leaks)
- **`SHA256SUMS` digest:** `f030a8c27ae7cf1cf0806fd97e75f1ede56db0a6307f4842ddd876a3ac952e65`
- **P6 Integration Report:** `docs/graphics/Nemo_P6_Integration_Report.md`
- **P6 Local Deliverables ZIP:** `scenarios/dist/nemo_p6_deliverables/Nemo_P6_Deliverables_Bundle.zip`
- **Decision:** **P6 Offline Integration = `PASS`** · **P7 Bench Validation = `CONDITIONAL GO`** · **Production / V2-Default-ON = `HOLD`**

---

## Asset Totals & Verification Snapshot

| Hạng mục | Số lượng | Trạng thái kỹ thuật | Trạng thái duyệt người dùng |
| --- | ---: | --- | --- |
| Props (`p001–p100`) | **100 / 100** | **PASS** (even dims, `edge_opaque=0`, LVGL9 `.bin` verified) | `20 approved` · `80 review_required` |
| Active Animations | **40 / 40** (`1` reserved `s16_focus_timer`) | **PASS** (`timeline.json` + `storyboard.md`, monotonic, `voice_preempts_scene`) | `6 approved` · `34 review_required` |
| NGP1 Compiled Packs | **28 / 28** | **PASS** (`out_r200=0`, `<= 271.5 KiB`, `s05=217.3 KiB`, reserve `160 KiB`) | Mixed (`6` approved scenes) |
| Foley Audio Library | **80 / 80** | **PASS** (`48kHz/24-bit` WAV `-2.5 dBFS`, `0` clip, Opus `.ogg`, relative paths verified) | `NOT_RUN` (chờ nghe `audio_review_pack/`) |
| Library50 Voice Regression | **50 / 50** (`88` voices) | **PASS** (`deskbot_voice_test` read-only on main checkout `scenarios/dist/library50_voice_v5`, PCM cache `10,192,052 B`) | Regression OK |
| Rigs (not counted as props) | `12` | **PASS** (shared Rev.4 ortho camera/lighting/grip) | Locked |

---

## P6 Integration Paths & Contracts (Scenario Studio / Web / App)

- **Catalog Manifest:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/catalog_manifest.json`
- **Capability Matrix:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/capability_matrix_p6.json`
- **Rollback Manifest:** `scenarios/dist/nemo_p5_f/candidate_bundle_v1.0/rollback_manifest.json`
- **Audio Listening Pack (`18` scenes):** `scenarios/dist/nemo_p5_f/audio_review_pack/`
- **Master Contact Sheet:** `scenarios/dist/nemo_p5_e/sheets/contact_sheet_all100_by_batch.png`
- **Final QA Report:** `docs/graphics/Nemo_P5_F_Final_QA_Report.md`

### Key P6 Integration Checklist
1. Load `catalog_manifest.json` as read-only source of truth; expose `review_state` badges (`approved` vs `review_required`).
2. Add **approved-only filter** before generating any device staging pack.
3. Respect `capability_matrix_p6.json`: mark `servo_normalized_motion_cues` and `multi_bus_hardware_audio_mixer` as `PARTIAL` (preview-only until P7 wiring).
4. Keep `V2 = OFF` default; never overwrite `Library50`, `ota_0`, NVS, or Rev.4/Rev.5/Rev.12 pilot packs.

---

## Carried Rollback & Hardware Gates (P7 Scope)

- **DB-001 Current:** `ota_1` Rev.12.2 (`0302c31`, `a735cf8a…`), **`V2 = OFF`**, `Gate 12 FPS = FAIL`, `Rev.12.2 Soak = PARTIAL`.
- **Known-good Fallback:** Rev.12.1 (`145a023`, `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`).
- **Pending P7 Gates:** (1) Bro art/audio listening sign-off, (2) DB-001 speaker/servo bench validation, (3) Rev.12.2/Rev.13 FPS & soak closure. *(Note: `Library50` binary `deskbot_voice_test` PASSED in P6-A read-only against main checkout `scenarios/dist/library50_voice_v5`.)*
