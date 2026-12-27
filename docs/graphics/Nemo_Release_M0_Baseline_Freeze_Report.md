# Nemo Release M0 — Baseline Freeze Report (`U2.3`, `V2 = OFF`)

- **Milestone:** `M0` — Freeze U2.3 firmware/runtime baseline (Wave 1)
- **Date:** 2026-12-27
- **Branch:** `chore/freeze-u23-baseline` (branched from `origin/integration/nemo-voice-graphics-v2` @ `4aeca486ef7b37a49ddad7aa28ed96926354783c`)
- **Code Freeze Commit:** `c094906597a44fc77eb7b84acd7024d33225d84e` (`5 files changed, 78 insertions(+), 460 deletions(-)`)
- **Pull Request:** [PR #3 — M0: Freeze U2.3 firmware/runtime baseline](https://github.com/Hdchipeo/deskbot/pull/3) (`chore/freeze-u23-baseline` → `integration/nemo-voice-graphics-v2`, **`OPEN`** — awaiting Bro review/merge)
- **Frozen U2.3 Source Commit:** `f88adecae1433fc81dd2160df35f99ab3e656736`
- **Frozen U2.3 Bench Binary:** `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` (`4,673,968 B`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)
- **Preserved Experimental Backlog:** `backlog/v2-psram-slab-exp` == `origin/backlog/v2-psram-slab-exp` == `8bce3be8b990b1d7865e4d1aab365b10d145ee20` (no force-push)
- **DB-001 Status:** **Untouched** (`ota_1 = U2.3 80f2e3ff…`, `V2 = OFF`, `Bench Mode = OFF`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`).
- **Decision:** **M0 Technical Verification = `PASS`** · **PR #3 = `OPEN` (awaiting approval/merge)** · **`GO M1` merge = gated on PR #3 approval & merge** (M1 prep may continue in parallel) · **Production / `main` merge / Flash / OTA = `HOLD`**.

---

## 1. Selective Revert Diff Summary

Only the 5 experimental U2.3.1/U2.3.2 runtime & test-hook files were restored to `f88adecae1433fc81dd2160df35f99ab3e656736`:

| File | Action |
| --- | --- |
| `components/deskbot_scenarios/include/deskbot_graphics_v2_compositor.h` | Reverted to `f88adec` (`pools_enabled_ = false`) |
| `components/deskbot_scenarios/include/deskbot_nga1_streamer.h` | Reverted to `f88adec` |
| `components/deskbot_scenarios/src/deskbot_graphics_v2_compositor.cpp` | Reverted to `f88adec` |
| `components/deskbot_scenarios/src/deskbot_nga1_streamer.cpp` | Reverted to `f88adec` |
| `sim/macos_deskbot_sim/src/deskbot_graphics_v2_test.cpp` | Reverted to `f88adec` (removed U2.3.1/2 test hooks; kept all U2.3 tests) |

### Source Integrity Proof vs `f88adec`

- `git diff f88adec -- firmware components sim` → **0 bytes (empty)**
- `firmware/` tree hash: **`630d088e89bc1e122bdc8a9103ef4d19377084be`** (exact match with `f88adec:firmware`)
- `components/` tree hash: **`85fb07786b1c3b97c37c27e8ee2e0332e21746d0`** (exact match with `f88adec:components`)
- **Kept untouched:** `tools/asset_pipeline/u3_bench_eval.py`, `tools/asset_pipeline/tests/test_u3_bench_eval.py`, `docs/graphics/*`, `cloud/`, `app/`, `services/`, PR #1 (`codex/nemo-voice-studio-p42-review`), PR #2 (`feat/nemo-studio-device-connection`).
- **Wave-1 V2 Default-OFF invariants:** `pools_enabled_ = false` (`deskbot_graphics_v2_compositor.h`), `enabled_ = false` (`deskbot_graphics_v2_director.h`).

---

## 2. Verification Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Check | Status | Evidence / Exact Output |
| --- | :---: | --- |
| Preconditions (`origin/integration`, `backlog`, `U2.3` SHA, locks, port `8765`) | **PASS** | `4aeca48…`, `8bce3be…`, `80f2e3ff…`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED` |
| Source parity vs `f88adec` (`firmware`, `components`, `sim`) | **PASS** | `0 B` diff; exact tree hashes `630d088e…` & `85fb0778…` |
| Host Release `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS] deskbot_graphics_v2_test`; `U2.3 OpenLayer` 120 iters `pools=0 workers=0 rss_delta=+32 KiB`; `u2-approved6-v2` 6/6 (`0` errors, `21/21` SHA); `R12.1-B` `0/30` mismatch (`ref=54.1us opt=39.7us`); `CRC32`, `OtaDefer`, `R12Bench`, `U2/P7b`, `U2.1` PASS |
| `Library50` voice regression (`deskbot_voice_test`) | **PASS** | `PASS 50 timelines / 88 decoded voices; ... PCM cache 10192052 bytes` (read-only on `library50_voice_v5`) |
| Host ASan + UBSan `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS] deskbot_graphics_v2_test` (`ASAN_OPTIONS=quarantine_size_mb=1:thread_local_quarantine_size_kb=64`); `120 iters pools=0 workers=0 rss_delta=+896 KiB`; `0` sanitizer errors; `build_asan` cleaned |
| Strict evaluator unit tests (`test_u3_bench_eval.py`) | **PASS** | `Ran 9 tests in 0.000s ... OK` |
| Approved6 staging pack (`scenarios/dist/nemo_p7_staging_approved6`) | **PASS** | `21/21 OK`; `SHA256SUMS` digest `b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51` |
| ESP-IDF v6.0.2 firmware build (`./firmware/build_deskbot.sh build` + `size`) | **PASS** | `xiaozhi.bin` `0x4751b0` (`4,673,968 B`), `0x10ae50` (`1,093,200 B`, `18.96%` / `19%`) free; `DIRAM 175,871 / 341,760 B` (`51.46%`); `.text 3,180,564 B`; `Flash Data 1,350,112 B` (`.rodata 1,349,792`, `.appdesc 256`, `.tdata 64`); `Deskbot SD overlay: build/deskbot-sd.zip`; `Release scan OK, known keys checked: 0` |
| Binary byte-level provenance vs frozen `xiaozhi_u2_3_80f2e3ff.bin` | **PASS** | `exact_sha_match=True`, `exact_len_match=True`, **`diff_ranges_count=0`**, **`total_diff_bytes=0`** (details in §3) |
| DB-001 flash / serial / Gemini / staging / prod deploy | **NOT_RUN** | Out of M0 scope (strictly forbidden) |

---

## 3. ESP-IDF v6.0.2 Binary Provenance Comparison

| Field | Rebuilt `firmware/xiaozhi-esp32/build/xiaozhi.bin` | Frozen `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` |
| --- | --- | --- |
| Byte length | `4,673,968` (`0x4751b0`) | `4,673,968` (`0x4751b0`) |
| SHA-256 | `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` | `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` |
| `esp_app_desc_t.magic` | `0xabcd5432` | `0xabcd5432` |
| `version` / `project_name` / `idf_ver` | `2.6.0-nemo.18` / `xiaozhi` / `v6.0.2` | `2.6.0-nemo.18` / `xiaozhi` / `v6.0.2` |
| `time` / `date` | `04:31:33` / `Dec 27 2026` | `04:31:33` / `Dec 27 2026` |
| `app_elf_sha256` | `2ea47831905a5575cf160ba4472f9c307c1a1a510069bef7e34f89688b0423c7` | `2ea47831905a5575cf160ba4472f9c307c1a1a510069bef7e34f89688b0423c7` |
| Byte diffs | **`0` ranges, `0` bytes** | — |

- **`sdkconfig` invariants verified:** `CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y`, `CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions/v2/deskbot-16m.csv"`, `CONFIG_IDF_TARGET="esp32s3"`.
- **Provenance note:** Incremental rebuild recompiled `deskbot_nga1_streamer.cpp.obj`, `deskbot_graphics_v2_compositor.cpp.obj`, `deskbot_music_jukebox.cc.obj`, `deskbot_audio_manager.cc.obj`, `deskbot_display.cc.obj`, `waveshare-esp32-s3-touch-amoled-1.75-deskbot.cc.obj`, relinked `libdeskbot_scenarios.a` & `libmain.a`, and reused cached `esp_app_desc.c.obj` (`04:31:33 Dec 27 2026`). A future full clean rebuild would only change `esp_app_desc_t` timestamp/ELF hash metadata unless pinned. For bench/release, keep `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` as the immutable frozen reference binary.

---

## 4. Open PRs Snapshot (Zero Interference Verified)

- **PR #1** (`OPEN`, untouched): `Nemo Voice Studio P4.2 · Final Customize UI` (`codex/nemo-voice-studio-p42-review` → `integration/nemo-voice-graphics-v2`)
- **PR #2** (`OPEN`, untouched): `Deskbot Studio — Chọn và kết nối thiết bị được cấp quyền` (`feat/nemo-studio-device-connection` → `integration/nemo-voice-graphics-v2`)
- **PR #3** (`OPEN`, this M0 PR): `M0: Freeze U2.3 firmware/runtime baseline (revert U2.3.1/2 experiments)` (`chore/freeze-u23-baseline` → `integration/nemo-voice-graphics-v2`)

---

## 5. Rollback, Blockers & Next `GO / HOLD`

- **Rollback:** PR #3 is not merged yet; experimental U2.3.1/U2.3.2 commits remain intact on `origin/backlog/v2-psram-slab-exp` (`8bce3be8…`). DB-001 runs U2.3 (`80f2e3ff…`) with `ota_0`, NVS, SD `Library50`, and Rev.12.1 backup (`cb0640ca…`) untouched.
- **Blocker before M1 merge:** Bro review & merge of **PR #3**.
- **Next Gate:**
  - **M0 Verification:** **`PASS`**
  - **M1 Prep (reconcile PR #1 / Flutter tests):** **`GO` (parallel, read-only prep)**
  - **M1 Merge:** **`HOLD` until PR #3 is approved & merged**
  - **Production / `main` / Flash / OTA:** **`HOLD`**
