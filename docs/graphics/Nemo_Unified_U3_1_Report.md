# Nemo Graphics V2 — U3.1 Report (Strict Evaluator, Fragmentation Proof, Candidate U2.3.1 & DB-001 Handoff to Voice P4.2)

- **Branch:** `integration/nemo-voice-graphics-v2`
- **U3.1 Code Commit:** `d7b3841b08cc443c7a1d142c6bb3219e753c7490` (`d7b3841`)
- **DB-001 Running Firmware (UNCHANGED — no new flash):** **`ota_1` = U2.3 (`f88adec`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)**, **`V2 = OFF`**, `bench_mode = OFF`, `jukebox = stopped`, `pack_revision = "u2-approved6-v2"`, `pack_slot = "approved6"`, `scenarios = 50`, `uptime_s = 3,503 s`.
- **Candidate U2.3.1 (built & verified offline, NOT flashed):** `scenarios/dist/nemo_u2_3_1_candidate/xiaozhi_u2_3_1_53d3973d.bin`
  - **Size:** `4,674,032 B` (`0x4751f0`) · **OTA free:** `1,093,136 B` (`18.95%`) · **DIRAM:** `175,871 / 341,760 B` (`51.46%`, `+0 B` vs U2.3)
  - **SHA-256:** **`53d3973dcf8f3bffdf7da48eedd1a4473e6cc63e4fa2f37a0cdf3c08134f84a2`**
  - **Manifest:** `scenarios/dist/nemo_u2_3_1_candidate/candidate_manifest.json` (`838a1811…`)
- **DB-001 Handoff Status for Voice P4.2:** **RELEASED & CLEAN** (`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`, `V2 = OFF`, `Bench Mode = OFF`, `Jukebox = stopped`, `psram_free = 590,448 B`, `psram_largest = 524,288 B`, `dma_free = 11,931 B`, `dma_min = 5,447 B`, `dma_largest = 9,728 B`, `ota_0`/NVS/`Library50` untouched).
- **Decision:**
  - **Strict Evaluator + Attempt 3 Re-Evaluation:** **`PASS`**
  - **Baseline U2.3 `Art Studio 60s` + Jukebox:** **Func/Safety `PASS` (`12.02 FPS`, `psram_lg=188,416 B`)** · **12 FPS Perf Gate `FAIL` (`p95=112 ms`, `und=1`)**
  - **Baseline U2.3 `30m Soak` (`>=300 tr`):** **`ABORTED / FAIL` safely at `447.5 s` (`76/76` live `sd_nga1` transitions) — `psram_largest` fragmented to `139,264 B` (`< 160 KiB`) while `psram_free` stayed `221,752 B` (0-byte leak proof!)**
  - **Candidate U2.3.1 (Offline / Host / ASan+UBSan / ESP-IDF v6.0.2):** **`PASS` — `HOLD` awaiting Bro's SHA approval before flash**
  - **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**

---

## 1. Benchmark Evaluator Fix & Attempt 3 Re-Evaluation

- **New shared evaluator:** `tools/asset_pipeline/u3_bench_eval.py`
  - Enforces exact firmware source string `"sd_nga1"` (`V2SourceModeToName`), `paired_mode is True`, exact `pack_revision == "u2-approved6-v2"`, exact `pack_slot == "approved6"`.
  - Rejects `sd_static_fallback`, wrong strings (incl. old `"sd_nga1_stream"`), wrong pack/slot, `dma < 4,096 B`, `psram_largest < 163,840 B`, `fft_drops != 0`, and reboots.
  - Explicitly separates `functional_safety_pass` from `perf_12fps_gate_pass` (`fps >= 11.8`, `p95 <= 95 ms`, `underruns == 0`).
- **Unit tests (`tools/asset_pipeline/tests/test_u3_bench_eval.py`):** **`9/9` PASS** (anti-false-PASS & anti-false-FAIL verified).
- **Separate Attempt 3 re-evaluation (`scenarios/dist/nemo_u3_bench/u3_a3_reeval.json`, raw `u3_a3_bench_results.json` UNTOUCHED):**
  - `all_6_functional_ngp1_pass = true`
  - `steady_12fps`: `5/6` `functional_safety_pass = true` (`art_studio` failed safety due to `psram_largest_lt_160kib: 159,744 B`); `0/6` `perf_12fps_gate_pass` (`p95_gt_95ms` on all 6; `underruns_gt_0` on `art_studio`).
  - `soak_10m_strict_eval`: `clean_pass = false` (strictly refuses to overwrite old raw counter `ngp1_live_ok=0/fb=100`); `soak_10m_hw_safety_guards_held = true`.

---

## 2. DB-001 U3.1 Live Bench on Baseline U2.3 (`80f2e3ff…`)

Evidence: `scenarios/dist/nemo_u3_bench/u3_1_bench_results.json`

### A. `Art Studio 60s` Steady-State + Jukebox (`vol=15`)

| Metric | Measured | Gate | Result |
| --- | ---: | --- | --- |
| `source` / `paired_mode` / `pack_slot` | `sd_nga1` / `true` / `approved6` | Exact live NGP1 | **PASS** |
| `eff_unique_fps` | **`12.02 FPS`** | `>= 11.8` | **PASS** |
| `max_p95_ms` | `112.00 ms` | `<= 95.0 ms` | **FAIL (backlog)** |
| `underruns` | `1` | `0` | **FAIL (backlog)** |
| `music_drops_delta` | **`0`** | `0` | **PASS** |
| `dma_min / dma_largest` | **`5,447 / 9,728 B`** | `>= 4,096 B` | **PASS** |
| `psram_free` (`t=10.7 / 30.7 / 55.6 s`) | `220,928 / 221,328 / 221,140 B` | Flat (no leak) | **PASS** |
| `psram_largest` (min across samples) | **`188,416 B`** (`184 KiB`) | `>= 163,840 B` | **PASS** |
| **Func/Safety vs Perf Gate** | **`func=True` / `perf=False`** | — | **Func PASS, Perf FAIL** |

### B. `30-Minute Soak` (`1800 s`, `>=300 tr`, 6 scenes + Jukebox + Library50 every 25 tr)

- **Ran cleanly until real-time guard triggered at `t = 447.5 s`, `76/76` transitions (`ngp1=76`, `fb=0` — 100% live NGP1!), `drops = 0`, `min_dma = 5,447 B`, `min_dma_lg = 5,376 B`, `0` reboots.**
- **Exact abort trigger:** `psram_largest_below_160kib:139264:scene=art_studio`
  - At the exact moment of abort (`t = 442.5 s`, `scene = art_studio`), **`psram_free = 221,752 B`** (identical to `Art Studio 60s`'s `220,928–221,328 B` — **zero byte leak!**), yet **`psram_largest` fragmented down to `139,264 B` (`-24,576 B` below `160 KiB`)**!
- **Teardown after abort (`V2 = OFF`):** `psram_free = 590,448 B`, `psram_largest = 524,288 B`, `dma_free = 11,931 B`, `dma_min = 5,447 B`, `dma_largest = 9,728 B`, `jukebox_playing = false`, `bench_mode_active = false`, `scenarios = 50`, `uptime_s = 3,503 s`.

**Key insight proven on silicon:** Baseline U2.3 has **0-byte leak**, and `Art Studio` actually fits in free PSRAM (`221 KiB` free >= `160 KiB` reserve). The `139 KiB` failure after 76 multi-size scene switches is **purely PSRAM heap fragmentation** caused by allocating 5 separate buffers (`2×L2 + 2×L3 + pair_comp_buf_`) per scene while `Ngp1Reader` metadata is open.

---

## 3. Single PSRAM Optimization Round — Candidate **U2.3.1** (Offline Verified, NOT Flashed)

Changes in `d7b3841` (zero modifications to Voice, Audio, Jukebox, LVGL, `160 KiB` reserve, or CRC32):
1. **`NgaPairedStreamer::AllocatePool()`:** allocates **1 single contiguous PSRAM slab** (`2×Align4(L2) + 2×Align4(L3) + Align4(pair_comp_buf_)`) instead of 5 separate `heap_caps_malloc()` chunks → removes inter-block TLSF headers & splitting holes.
2. **`NgaPairedStreamer::OpenClip()`:** closes `Ngp1Reader` before allocating the slab so `entries_`/`FILE*` buffers never punch a fragmentation hole beneath the slab.
3. **`GraphicsV2Compositor::CancelScene()`:** calls `FreeSlotBuffers()` immediately when a scene stops/switches while keeping the persistent 4 KiB worker task alive (`worker_starts=1`).
4. **`GraphicsV2Compositor::SetEnabledPools(false)`:** frees `l2_.fallback_buf` and `l3_.fallback_buf` immediately on `V2 = OFF`.

| Verification (U2.3.1 Offline) | Result | Evidence |
| --- | --- | --- |
| Host Release `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS]`, `6/6` `u2-approved6-v2` slab freed on stop & worker reused, `120×` `OpenLayer` stress `pools=0 workers=0 rss_delta=+16 KiB`. |
| Host ASan+UBSan `deskbot_graphics_v2_test` | **PASS** | `[ALL PASS]`, `0` sanitizer errors/leaks/UB (`build_asan/` cleaned). |
| `Library50` (`deskbot_voice_test`) | **PASS** | `50` timelines / `88` decoded voices (`PCM cache 10,192,052 B`). |
| ESP-IDF v6.0.2 Build | **PASS** | `xiaozhi_u2_3_1_53d3973d.bin` (`4,674,032 B`, `18.95%` OTA free, `DIRAM 175,871 / 341,760 B` `51.46%` `+0 B`). |
| Xtensa Stack Frames (`objdump`) | **PASS** | `CancelScene=48 B`, `FreeSlotBuffers=32 B`, `AllocatePool=48 B`, `OpenClip=64 B`. |
| Hardware Flash of U2.3.1 on DB-001 | **NOT_RUN** | **Waiting for Bro's SHA approval** (`53d3973d…`). Baseline U2.3 preserved on DB-001. |

---

## 4. Open Backlog & Remaining Physical Acceptance Plan

- **Frame-Pacing Backlog (strict release gate kept at `p95 <= 95 ms`, `0 underrun` — NOT lowered):**
  - Reduce UI/LVGL `tick_slip_p95` (`34–46 ms` → `<15 ms`) and eliminate `art_studio` occasional `1–9` underruns when Jukebox runs concurrently.
- **Next Steps (in order):**
  1. **Voice P4.2** takes DB-001 now (`ota_1 = U2.3 80f2e3ff…`, `V2 = OFF`, `Bench Mode = OFF`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`).
  2. When Voice P4.2 releases DB-001 and Bro approves **U2.3.1 SHA `53d3973dcf8f3bffdf7da48eedd1a4473e6cc63e4fa2f37a0cdf3c08134f84a2`**, flash `ota_1` and re-run `run_u3_1_bench.py` (`Art Studio 60s` + full `30m soak >= 300 tr`) to verify `psram_largest` stays well above `160 KiB` across 300+ multi-size transitions.
  3. Physical acceptance (requires camera + human observer + safe battery/servo rail):
     - AMOLED visual parity / ghosting / eye-prop alignment across 6 approved scenes.
     - Speaker listening QA (Foley, Jukebox, Voice preemption, Alarm).
     - MG90S servo motion within soft-limits under powered rail.
     - User review of remaining 80 props / 34 animations before expanding beyond `u2-approved6-v2`.

---

## 5. Formal DB-001 Handoff Confirmation → Voice P4.2

- **Serial / Port Locks:** `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`.
- **Firmware:** `ota_1` = U2.3 (`f88adec`, `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`). `ota_0`, NVS, SD `Library50` untouched.
- **Runtime State:** `V2 = OFF`, `Bench Mode = OFF`, `Jukebox = stopped`, `scenarios = 50`, `uptime_s = 3,503 s`, `psram_free = 590,448 B`, `psram_largest = 524,288 B`, `dma_free = 11,931 B`, `dma_min = 5,447 B`, `dma_largest = 9,728 B`.
- **Production / Merge Status:** `main` untouched, zero production deploy, zero OTA fleet push.
