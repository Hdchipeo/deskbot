# Nemo Unified Integration — U3 Attempt 2 DB-001 Hardware Acceptance Report

- **Branch:** `integration/nemo-voice-graphics-v2` (**NO merge `main`, NO production deploy, NO OTA fleet**)
- **Candidate Tested:** **`nemo-u2-2-rc1`** (`6b236a18700c39dbce65d6ae56e7028bd1d4ee0d`, `2.6.0-nemo.18`, ESP-IDF **`v6.0.2`**)
  - Binary: `scenarios/dist/nemo_u2_2_candidate/xiaozhi_u2_2_2ad9781b.bin` (`4,673,440 B` / `0x474fa0`)
  - SHA-256 (verified read-back `EXACT_MATCH` on `ota_1 @ 0x5a0000`): **`2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`**
- **Approved-6 Pack Tested:** `u2-approved6-v1` (`21` files, `10,254,507 B`, digest `3667f0442dd9e18027d32e666e6f1dcb83be84cda9d3f2dd43483b598d113ee4`) — **NGP1 wire-format bug found** (see Section 3!)
- **DB-001 Final State:** `ota_1` running **U2.2 (`2ad9781b…`)**, **`V2 = OFF`**, `jukebox_playing = false`, `scenarios = 50` (`Library50` intact), `uptime_s = 1,248 s` (zero panics/reboots), `psram_free = 428,880 B`, `dma_free = 18,139 B`, **`dma_min = 5,123 B`**, **`dma_largest = 9,216 B`**. `ota_0` untouched. Backup Rev.12.1 (`cb0640ca…`) verified intact.
- **Evidence Files (local, gitignored; copies in artifacts):**
  - `scenarios/dist/nemo_u3_bench/u3_a2_cold_boot.log`
  - `scenarios/dist/nemo_u3_bench/u3_a2_idle_v2off.json`
  - `scenarios/dist/nemo_u3_bench/u3_a2_pull_approved6.json`
  - `scenarios/dist/nemo_u3_bench/u3_bench_results.json`
- **Decision:** **U2.2 Firmware Boot, Stack Fix, `V2=OFF` Idle, LAN Pull `21/21`, U2.1 Jukebox/Library50 Coexistence = `PASS`** · **6-Scene NGP1 Playback / 12 FPS Gate / 10m Soak = `FAIL` (due to `p5b_canary.py` NGP1 header bug + `OpenLayer` pool leak on fallback)** · **30m Soak & Physical Visual/Audio/Servo = `NOT_RUN`** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

---

## 1. Flash, Read-Back SHA, Cold Boot & `150 s` `V2 = OFF` Idle Soak

| Bước | Kết quả | Bằng chứng thực tế |
| --- | --- | --- |
| Write `ota_1 @ 0x5a0000` + Read-back SHA | **PASS** | `READ_SHA == EXP_SHA == 2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35` (`4,673,440 B`, `EXACT_MATCH`) |
| Cold Power Cycle (`uhubctl -l 2-1 -p 2 -a cycle -d 5`) | **PASS** | `PANIC_PRESENT=False`, zero IWDT, zero I2C errors (`AXP2101`, `QMI8658 @ 0x6B`, `CST9217 466×466`, `DeskbotSD 7,446 MB`, `50 .dbs`) |
| Boot Defaults & Self-Test | **PASS** | **`enabled=false` (`V2 = OFF`)**, `crc_selftest_ok=true`, `sfx_stack_hwm=15,692 B`, `MusicStackFree=3,320 B`, `music_drops=0` |
| `150 s` `V2 = OFF` Idle Soak | **PASS** | `uptime_s: 29 → 185 s`, `v2=False`, `psram_free: 598,936 → 597,912 B` (`lg=557,056 B`), **`dma_min=8,127 B`**, **`dma_largest=11,776 B`**, `drops=0` |

> **Stack overflow fixed & confirmed on hardware:** U2.1 (`1593d9cc…`) panicked at `t=3.6 s` with `Core 0 IWDT`. U2.2 (`2ad9781b…`) booted cleanly and ran `> 1,248 s` (`20.8 min`) without a single reset or watchdog event.

---

## 2. LAN `pull_approved6` (`21/21`) & Functional / U2.1 Preemption Suite

| Hạng mục | Kết quả | Bằng chứng thực tế |
| --- | --- | --- |
| LAN `pull_approved6` (`192.168.1.7:8765` → `192.168.1.12`) | **PASS** | **`21/21` files**, **`10,254,507 B`**, `298.79 s`, `state=activating → completed`, `err=""`, **`pack_revision="u2-approved6-v1"`**, `PORT_8765_CLOSED` *(attempt #1 returned `scenario_busy` while idle scenario ran; stopped cleanly first)* |
| Pack switching (`pack_approved6 ↔ pack_raw ↔ pack_pair`) | **PASS** | All transitions succeeded cleanly; `Library50` (`scenarios=50`) untouched *(cosmetic note: `pack_slot` prints `"raw"` for `v2_approved6` while `pack_revision` correctly reports `"u2-approved6-v1"`)* |
| Reject `review_required` names | **PASS** | `s04_reading`, `p003`, `reading`, `s05_puzzle` → all `ok=False, err=play_rejected` |
| Rapid `scene→scene` + double cancel | **PASS** | `gens=[13, 15, 17, 19, 20, 22]` strictly monotonic, `state_after_double_stop="idle"` |
| **`Jukebox + V2 Coffee + stop` (U2.1 owner-scoped audio!)** | **PASS** | **`survived=True`**, `before=True/15` (`campfire folk`), `during=True/15`, `after=True/15` — **proves U2.1 does NOT kill Jukebox on cancel** |
| **`Library50` preemption** | **PASS** | `greet_hello__v1` preempted `coffee`: `preemptions: 0 → 1`, `v2_state="idle"`, `scenarios=50` |
| DMA & Audio Drop Floor (entire U3 run) | **PASS** | **`dma_min=5,123 B` (`> 4 KiB`)**, **`dma_largest=9,216 B` (`> 4 KiB`)**, **`music_drops_delta=0`** |
| Alarm (read-only) | **PARTIAL** | `rtc_present=true`, `ringing=false`; loud ring test **`NOT_RUN`** (quiet hours / no observer) |
| Physical Speaker / Eye / Servo Visual QA | **NOT_RUN** | No camera on Mac mini; USB-only (no confirmed 5V servo rail) |

---

## 3. Root Causes Caught on Live Hardware (`NGP1` `0.00 FPS` & `PSRAM` Abort)

### Bug #1 (CRITICAL — Asset Generator): `p5b_canary.py` NGP1 wire-format mismatch
- **Observed on DB-001:** Every one of the 6 scenes in `u2-approved6-v1` entered **`source="sd_static_fallback"`** with `l2_displayed=0`, `l3_displayed=0`, `eff_unique_fps=0.00`.
- **Verified locally with real C++ `Ngp1Reader::Open`:**
  - All 6 files (`art_pair.ngp`, `cof_pair.ngp`, `wrk_pair.ngp`, `wat_pair.ngp`, `cod_pair.ngp`, `bed_pair.ngp`) failed with **`err='ngp1_bad_raw_cap'`**.
  - **Root cause:** `tools/asset_pipeline/deskbot_assets/p5b_canary.py:211-228` omitted `timebase_ms=1000` in the 38-byte `Ngp1Header` (AND shifted fields in `Ngp1Entry`), unlike `build_rev12_paired_pack.py:177-189` (which built Rev.12's working `staging_pack_pair/*.ngp`: `(b'NGP1', 1, 2, 92, 192, 158, 100, 136, 1000, 4600, 91008, 40800, crc)`).
  - `p5f_final_qa.py` only validated `magic`, `ver`, `count` — it never called the real C++ `Ngp1Reader::Open`.

### Bug #2 (Firmware Resource Hygiene): `OpenLayer` leaks `AllocatePool()` when `OpenClip` fails
- **Observed on DB-001:** When `paired_streamer_.OpenClip` returned `false`, `BeginScene` fell through to `OpenLayer(l2_, scene.l2)` (`deskbot_graphics_v2_compositor.cpp:609`), which called `slot.streamer.AllocatePool(needed)` **before** calling `slot.streamer.OpenClip("cof_pair.ngp")`. When `OpenClip` failed (because the file is NGP1, not NGA1), `OpenLayer` loaded `fallback_bin` **without calling `slot.streamer.FreePool()`**, trapping `225–437 KiB` of PSRAM until the next scene!
- That caused `art_studio` steady-state to fail with **`psram_admission_denied`** (`psram_free=160,016 B`, `psram_largest=73,728 B`) and caused the **10-minute soak** to abort safely at **`18.3 s` (`tr=2/2`, `psram_largest_below_160kib:77824`)**.

---

## 4. 12 FPS Steady-State & Soak Table (Honest Results — Zero Threshold Lowering)

| Scene / Phase | `valid` | `eff_fps` | `p95` (ms) | `underrun` | `fft_d` | `dma_min / dma_lg` | `psram_lg` | Gate |
| --- | --- | ---: | ---: | ---: | ---: | --- | ---: | --- |
| `coffee` (60s) | `true` (`fallback`) | `0.00` | `0.00` | `0` | `0` | `5,123 / 9,216 B` | `184,320 B` | **FAIL** (Bug #1) |
| `water` (60s) | `true` (`fallback`) | `0.00` | `0.00` | `0` | `0` | `5,123 / 9,216 B` | `77,824 B` | **FAIL** (Bug #1+#2) |
| `coding` (60s) | `true` (`fallback`) | `0.00` | `0.00` | `0` | `0` | `5,123 / 9,216 B` | `106,496 B` | **FAIL** (Bug #1+#2) |
| `art_studio` (60s) | `false` | — | — | — | — | — | — | **FAIL** (`psram_admission_denied`, Bug #2) |
| `bedtime` (60s) | `true` (`fallback`) | `0.00` | `0.00` | `0` | `0` | `5,123 / 9,216 B` | `184,320 B` | **FAIL** (Bug #1) |
| `workout` (60s) | `true` (`fallback`) | `0.00` | `0.00` | `0` | `0` | `5,123 / 9,216 B` | `77,824 B` | **FAIL** (Bug #1+#2) |
| **10m Soak** | Aborted `18.3 s` | — | — | — | `0` | `5,123 / 9,216 B` | `77,824 B` | **FAIL** (`tr=2/2`, Bug #2) |
| **30m Soak** | — | — | — | — | — | — | — | **NOT_RUN** (gated on 10m soak) |

---

## 5. Next Minimal Fix Plan (U2.3 → U3 Attempt 3)
1. **Fix `p5b_canary.py` NGP1 writer** to match `build_rev12_paired_pack.py` (`timebase_ms=1000` in header + exact `Ngp1Entry` field order), rebuild `u2-approved6-v2` (and verify **all 6 `.ngp` files** pass real C++ `Ngp1Reader::Open` + frame 0/last decode + CRC32 in host tests!).
2. **Fix `OpenLayer` leak** (`deskbot_graphics_v2_compositor.cpp:609`): call `slot.streamer.FreePool()` whenever `OpenClip` or `PrimeFirstFrame` fails before falling back to `fallback_bin`, and skip `OpenLayer` NGA1 attempt when `asset_nga` ends in `.ngp`. Also update `PackSlotName()` to report `"approved6"` for `v2_approved6`.
3. **Add `u2-approved6-v2` allowlist hashes**, rebuild firmware U2.3 + host/ASan tests, get Bro's SHA approval, flash `ota_1`, LAN pull `u2-approved6-v2`, and re-run 6-scene 12 FPS gate + 10m/30m soak!

---

## 6. GO / HOLD Decision
- **U2.2 Firmware Stability / Stack Fix / LAN `pull_approved6` / U2.1 Preemption:** **`PASS`**
- **6-Scene NGP1 Playback / 12 FPS Gate / 10m Soak:** **`FAIL`** (fixable: Bug #1 `p5b_canary.py` + Bug #2 `OpenLayer::FreePool()`)
- **30m Soak & Physical Visual/Speaker/Servo QA:** **`NOT_RUN`**
- **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**
