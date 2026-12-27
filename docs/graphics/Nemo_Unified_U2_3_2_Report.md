# Nemo Graphics V2 — U2.3.2 Candidate Report (Persistent Worker-Before-Slab Fix, Strict PSRAM Stack & Offline QA)

- **Branch:** `integration/nemo-voice-graphics-v2`
- **U2.3.2 Firmware Commit:** **`ab9089745c2069ebbcfe423bbcd89300e12b01d3`** (`ab90897`, built on U2.3.1 slab commit `d7b3841`)
- **U2.3.2 Candidate Binary (NOT Flashed — Awaiting SHA + USB-Only Power Approval):**
  - Path: `scenarios/dist/nemo_u2_3_2_candidate/xiaozhi_u2_3_2_90f929f5.bin`
  - Size: **`4,675,344 B`** (`0x475710`) · **OTA free:** `1,091,824 B` (`18.93%`) · **DIRAM:** **`175,871 / 341,760 B`** (`51.46%`, **`+0 B`** vs U2.3 & U2.3.1)
  - Flash Code `.text`: `3,181,508 B` · Flash Data: `1,350,544 B`
  - **SHA-256:** **`90f929f563d6eea8b77399cf93b2d6cb6249f035b8577ba9e836d53c5792d15b`**
  - Manifest: `scenarios/dist/nemo_u2_3_2_candidate/candidate_manifest.json`
- **Active DB-001 Baseline (UNTOUCHED — Zero Flash/Probe in This Turn):**
  - **`ota_1` = U2.3 (`f88adec`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)**, `V2 = OFF`, `Bench Mode = OFF`, `Jukebox = stopped`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`
  - Rollback backups intact: **U2.3** (`80f2e3ff…`), **Rev.12.1** (`cb0640ca…`), `ota_0`, NVS, SD `Library50`, pack `u2-approved6-v2` (`21/21` SHA `b4fc90cc…`).
- **Voice PR #1 (Untouched):** `codex/nemo-voice-studio-p42-review` @ `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25` (`OPEN`, `MERGEABLE`). Zero Voice UI/DSP/API files modified.
- **Decision:**
  - **U2.3.2 Offline / Host Release / ASan+UBSan / Library50 / ESP-IDF v6.0.2:** **`PASS`**
  - **U2.3.2 Hardware Flash & U3.2 Re-Validation:** **`HOLD` (awaiting Bro's explicit USB-only power confirmation + SHA `90f929f5…` approval)**
  - **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**

---

## 1. Root Cause Addressed (From U3.2 Silicon Proof)

On DB-001 in U3.2 (`u3_2_bench_results.json`), U2.3.1 (`53d3973d`) proved `lg_rec_d = 0 B` and `l2_worker_starts = 1` on scenes 2..6, yet split the `557,056 B` PSRAM block into `~196 KiB + 360,448 B` on scene #1 (`coffee`) because `OpenClip()` called `EnsureWorkerStarted()` **after** `AllocatePool()`. When `V2=OFF` called `ShutdownWorker()`, the two halves immediately coalesced back to `524,288 B`.

## 2. Exact U2.3.2 Changes (`ab90897`, 5 files, `+362 / -23`)

1. **`components/deskbot_scenarios/include/deskbot_nga1_streamer.h`:**
   - Added POD `NgaPairedStreamer::AllocTrace` capturing pre/post PSRAM `free`/`largest` across `worker`, `slab`, `reader`, and `stop`, plus `slab_bytes`, `worker_stack_in_psram`, `worker_created_before_slab`, and `worker_idle_before_free`.
   - Made `bool EnsureWorkerStarted()` public; added `GetAllocTrace()`, `IsWorkerBusy()`, and host-only `#ifndef ESP_PLATFORM` fault hooks (`SetFailNextWorkerCreateForTests`, `SetFailNextSlabAllocForTests`).
2. **`components/deskbot_scenarios/src/deskbot_nga1_streamer.cpp`:**
   - **`EnsureWorkerStarted()`:** Idempotent (`worker_starts` stays `1`). Creates `lock_` before spawning task. Under `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y` (verified `=y` in `sdkconfig`), allocates `4096 B` stack **strictly in PSRAM** (`MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`); **removed internal SRAM fallback** so OOM returns `false` with `last_err_ = "ngp1_worker_psram_oom"`.
   - **`OpenClip()`:** Calls `EnsureWorkerStarted()` **before** `reader_.Open()` and `AllocatePool()` when `start_worker == true` (preserves exact `sync_prime_` semantics when `start_worker == false`), and wakes the idle worker only after publishing `open_ = true`.
   - **`WorkerLoop()`:** Keeps `!open_` idle wait loop and adds defense-in-depth invariant checks (`pool_allocated_ && slot_slab_ != nullptr && pair_comp_buf_ != nullptr` and per-slot buffer non-null checks) under `lock_`.
   - **`FreeSlotBuffers()`:** Calls `CloseClip(0U)` first (ensures `WaitWorkerIdle()` + `reader_.Close()`), records `worker_idle_before_free = !worker_busy_`, frees contiguous slab, and records `stop_post_free/largest`.
3. **`components/deskbot_scenarios/include/deskbot_graphics_v2_compositor.h` & `src/deskbot_graphics_v2_compositor.cpp`:**
   - Added `ManifestHasPairedScene()`, `GetPairedStats()`, `GetPairedAllocTrace()`, `PairedStreamerForTests()`.
   - In `SetEnabledPools(true)`: prewarms `paired_streamer_.EnsureWorkerStarted()` strictly while clip is closed (`!sync_prime_ && ManifestHasPairedScene()`), before Jukebox, reader metadata, or slab allocation.
   - In `GraphicsV2Runtime::StatusJson()`: increased `out.reserve(3200)` and emitted 16 `u232_*` allocation-trace fields using the existing reused `char buf[720]`.
4. **`sim/macos_deskbot_sim/src/deskbot_graphics_v2_test.cpp`:**
   - Added `TestU232WorkerBeforeSlabOrderAndFaults`: prewarm + idle safety (`50 ms`), coffee-first 6 approved scenes + `StatusJson` `u232_*` keys, `132×` switch/cancel stress, `sync_prime_=true` semantics, worker-create failure injection (`ngp1_worker_create_fail`), and slab OOM failure injection (`ngp1_slab_oom`).

**Invariants preserved:** `ring_slots = 2`, full ROM CRC32, `kMinPsramReserveBytes = 160 KiB`, `DMA >= 4 KiB`, `psram_dma_direct = false`, `V2 = OFF` default.

## 3. Offline Verification Matrix

| Check | Result | Evidence |
| --- | --- | --- |
| Host Release `deskbot_graphics_v2_test` (default + `--bundle` + `--lz4-bundle` + `--pair-bundle`) | **PASS** | `[ALL PASS]`: `U2.3.2` prewarm + coffee-first 6 scenes + `132×` switch/cancel (`wrk=1`, `idle_free=1`, **`rss_d=+0 KiB`**), `sync_prime` OK, fault injections OK, `R12-C 236/236` pairs, `R12.1`, `R12.2` |
| Host ASan + UBSan `deskbot_graphics_v2_test` (full extended bundles) | **PASS** | `[ALL PASS]`, `0` sanitizer errors/UAF/UB (`quarantine_size_mb=1`, `thread_local_quarantine_size_kb=64`, **`rss_d=+0 KiB`**); `build_asan/` deleted |
| `Library50` (`deskbot_voice_test`) | **PASS** | `50` timelines / `88` decoded voices (`PCM cache 10,192,052 B`) |
| Strict Evaluator (`test_u3_bench_eval.py`, Python 3.13 `unittest`) | **PASS** | `9/9 OK` |
| ESP-IDF v6.0.2 Build (`xiaozhi.bin`) | **PASS** | `4,675,344 B`, OTA free `18.93%` (`1,091,824 B`), DIRAM `175,871 / 341,760 B` (`51.46%`, `+0 B`), `-Werror=frame-larger-than=1536` OK |
| Xtensa Stack Frames (`objdump -C -d`) | **PASS** | `FreeSlotBuffers=32 B`, `AllocatePool=48 B`, `EnsureWorkerStarted=64 B`, `OpenClip=64 B`, `_FUN=32 B`, `ManifestHasPairedScene=32 B`, `SetEnabledPools=48 B`, `StatusJson=1,520 B (0x5f0)`, `DeskbotLcdDisplay::GraphicsV2StatusJson=256 B` |
| DB-001 Flash & Hardware Bench | **NOT_RUN** | Waiting for Bro's USB-only power confirmation + SHA `90f929f5…` approval |

## 4. Allocation Trace Schema (`StatusJson` Fields)

- `u232_slab_b`: exact contiguous slab bytes allocated (`AllocatePool`).
- `u232_wrk_psram`: `true` on ESP32-S3 (strictly `MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT`).
- `u232_wrk_before_slab`: `true` iff worker created while `!open_ && !pool_allocated_ && slot_slab_ == nullptr`.
- `u232_wrk_idle_free`: `true` iff `!worker_busy_` immediately before freeing slab in `FreeSlotBuffers()`.
- `u232_wrk_pre_{free,lg}` → `u232_wrk_post_{free,lg}` → `u232_slab_pre_{free,lg}` → `u232_slab_post_{free,lg}` → `u232_rdr_post_{free,lg}` → `u232_stop_post_{free,lg}`: exact PSRAM headroom trace across every allocation/reclaim transition.

## 5. Phase 2 Bench Harness (Ready — Do NOT Run Until Approved)

- Script: `scenarios/dist/nemo_u3_bench/run_u3_2_u232_bench.py`
- Sequence after Bro approves SHA **`90f929f563d6eea8b77399cf93b2d6cb6249f035b8577ba9e836d53c5792d15b`** + USB-only power:
  1. Verify `ota_0` healthy, flash **only** `ota_1 @ 0x5a0000`, read-back exact `4,675,344 B` SHA match, cold cycle via `uhubctl -l 2-1 -p 2 -a cycle -d 5`, confirm clean boot + `V2=OFF`.
  2. Capture `before_worker` (`V2=OFF`) → `after_worker` (`V2=ON` idle) → **Coffee-first** 6-scene trace → `Art Studio + Jukebox 60s` + all 6 steady scenes.
  3. **Only if all 6 scenes pass functional/safety guards** (`psram_largest >= 160 KiB`, `dma_min/largest >= 4 KiB`, `fft_drops == 0`, live `sd_nga1`): run `30m soak >= 300 transitions` with strict `u3_bench_eval.py`.
  4. If ANY guard fails: **rollback `ota_1` immediately to U2.3 (`80f2e3ff`)**, stop PSRAM tuning, keep `V2=OFF`, report honestly.

## 6. Note on `StatusJson` Stack Frame & Future Polish

- `GraphicsV2Runtime::StatusJson` currently uses `1,520 B` (`0x5f0`) of stack, which passes `-Werror=frame-larger-than=1536` with `16 B` margin. Safe for MCP RPC calls (`main`/cloud task), and noted as a minor cleanup candidate (heap/member scratch or smaller `buf[512]`) if future fields are added.
