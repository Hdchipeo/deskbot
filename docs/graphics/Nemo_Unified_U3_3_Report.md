# Nemo Graphics V2 — U3.3 Hardware Acceptance Report (U2.3.2 `90f929f5`, PSRAM Split Solved, FFT/Perf Regression & Rollback to U2.3)

- **Branch / Base HEAD:** `integration/nemo-voice-graphics-v2` (code `ab90897`, docs `e0edde6`)
- **Open Voice PR (Verified Untouched):** PR #1 — `Nemo Voice Studio P4.2 · Final Customize UI` (`codex/nemo-voice-studio-p42-review` @ `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25`, `OPEN`, `MERGEABLE`). Zero Voice UI/DSP/API files modified.
- **Tested Candidate U2.3.2:** commit `ab9089745c2069ebbcfe423bbcd89300e12b01d3` · `scenarios/dist/nemo_u2_3_2_candidate/xiaozhi_u2_3_2_90f929f5.bin` (`4,675,344 B`, SHA-256 `90f929f563d6eea8b77399cf93b2d6cb6249f035b8577ba9e836d53c5792d15b`)
- **Rolled-Back Active DB-001 Firmware:** **`ota_1` = U2.3 (`f88adec`, `4,673,968 B`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)** — exact read-back SHA match + cold boot clean.
- **Carried Backups (Verified Intact):**
  - U2.3: `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` (`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)
  - Rev.12.1: `~/.nemo_bench_backups/db001_rev12_1_145a023/ota1_rev12_1_cb0640ca.bin` (`cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`)
  - Pack `u2-approved6-v2` (SD `/sdcard/media/v2_approved6` untouched, host `SHA256SUMS` `21/21 OK`): `b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51`
- **Decision:**
  - **U2.3.2 PSRAM Worker-Before-Slab Fix:** **`PASS` on silicon** (`wrk_psram=True`, `before_slab=True`, `idle_free=True`, `wrk=1`, `art_studio + JB` **`180,224 B` / `gap=36,432 B`**, `water/coding/bedtime/workout` `286–458 KiB`, `lg_rec_d = 0 B` across 5/6 scenes + `12×` switch + `10×` cancel).
  - **U2.3.2 Full Hardware Acceptance Gate:** **`FAIL / ROLLED BACK`** — `STEADY-6` hit **`fft_drops_nonzero`** on 5/6 scenes (`art_studio=219`, `coffee=42`, `water=69`, `coding=59`, `workout=67`, plus `JB+V2 aux=1`), FPS dropped to **`6.55–10.02 FPS`**, and `l2_read`/`l2_dec`/`l2_crc` all slowed down **`2.2×–2.7×`** simultaneously; `30m soak` was automatically skipped by guard (`NOT_RUN`).
  - **Action Taken (per U3.3 rule):** **Rolled back `ota_1` to `U2.3 (80f2e3ff)`** and **STOPPED PSRAM optimization round**.
  - **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**

---

## 1. Preflight, Flash, Cold Boot & Idle Verification

| Step | Evidence | Result |
| --- | --- | --- |
| USB-only power & locks | `/dev/cu.usbmodem21201` (Hub `2-1` Port 2), `ext_pwr=true`, `batt=0`, `chg=false`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED` | **PASS** |
| `ota_0` healthy cold boot | `scenarios/dist/nemo_u3_bench/u3_3_ota0_boot.log` (redacted): `PANIC=0`, `I2C_ERR=0`, `ESP_ERR=0`, `50` scenarios, `Display registered`, `DeskbotCloud` online | **PASS** |
| Flash ONLY `ota_1 @ 0x5a0000` with U2.3.2 (`90f929f5…`) | Read back `4,675,344 B`, `shasum -a 256` = `90f929f563d6eea8b77399cf93b2d6cb6249f035b8577ba9e836d53c5792d15b` (`EXACT_MATCH`) | **PASS** |
| U2.3.2 cold boot (`uhubctl -l 2-1 -p 2 -a cycle -d 5`) | `scenarios/dist/nemo_u3_bench/u3_3_cold_boot.log` (redacted): `PANIC=0`, `I2C_ERR=0`, `ESP_ERR=0`, `CRC32 self-test: PASS`, `sfx_stack_hwm=15,692 B`, `MusicStackFree=3,256 B`, `50` scenarios, `DeskbotCloud` online | **PASS** |
| `150 s` `V2=OFF` idle soak (U2.3.2) | `scenarios/dist/nemo_u3_bench/u3_3_idle_v2off.json`: `free=593,976 B`, `lg=540,672 B`, `dma_min=7,943 B`, `dma_lg=11,776 B`, `drops=0`, `crc=true`, `sc=50`, uptime monotonic (`36..186 s`) | **PASS** |

---

## 2. U2.3.2 `worker → slab → reader → stop` Allocation Trace (Coffee-First)

Evidence: `scenarios/dist/nemo_u3_bench/u3_3_bench_results.json`.

- **Prewarm transition:** `V2=OFF` (`free=593,964 B`, `lg=540,672 B`) → `V2=ON` idle (`free=589,864 B`, **`lg=540,672 B`**, `-4,100 B` stack, **`0 B` split**, `u232_wrk_psram=true`, `u232_wrk_before_slab=true`).

| Scene | `slab_b` (B) | `wrk_pre → post` `lg` | `slab_pre → post` `lg` | `rdr_post` `lg` | `stop_post` `lg` | `lg_rec_d` (B) | `wrk` / `psram` / `before` / `idle_free` |
| --- | ---: | --- | --- | ---: | ---: | ---: | --- |
| `coffee` *(first)* | `177,552` | `540,672 → 540,672` | `540,672 → 368,640` | `360,448` | **`540,672`** | **`0`** | `1 / T / T / T` |
| `art_studio` | `307,724` | `540,672 → 540,672` | `524,288 → 217,088` | `217,088` | **`524,288`** | `-16,384` | `1 / T / T / T` |
| `water` | `194,220` | `540,672 → 540,672` | `524,288 → 327,680` | `327,680` | **`524,288`** | **`0`** | `1 / T / T / T` |
| `coding` | `198,328` | `540,672 → 540,672` | `524,288 → 327,680` | `327,680` | **`524,288`** | **`0`** | `1 / T / T / T` |
| `bedtime` | `29,036` | `540,672 → 540,672` | `524,288 → 491,520` | `491,520` | **`524,288`** | **`0`** | `1 / T / T / T` |
| `workout` | `193,912` | `540,672 → 540,672` | `524,288 → 327,680` | `327,680` | **`524,288`** | **`0`** | `1 / T / T / T` |

- **Aux checks:** `review_required` reject `4/4` (`play_rejected`, **PASS**); `12×` switch mono `[13..35]` `wrk=1` `psram_d=-10,452 B` **`lg_d=0 B`** `idle_free=true`; `5×` cancel stress mono `[37..55]` `wrk=1` `psram_d=+5,592 B` **`lg_d=0 B`** `idle_free=true`; `Library50` preempt `pre=0→1` `scenarios=50` (**PASS**); **`JB+V2` `vol=[15,15,15]` `music_drops_delta=1` (`jukebox_survived=false`, FAIL)**.
- **Teardown on U2.3.2 (`V2=OFF`):** `free=585,856 B`, `lg=524,288 B`, `dma_min=5,091 B`, `dma_lg=10,752 B`.

---

## 3. Three-Way Comparison: U2.3 vs U2.3.1 vs U2.3.2 (`STEADY-6` + Jukebox `vol=15`)

| Scene / Metric | U2.3 (`80f2e3ff`) | U2.3.1 (`53d3973d`) | **U2.3.2 (`90f929f5`)** |
| --- | --- | --- | --- |
| `art_studio` FPS / `p95` / `und` / **`drops`** | `12.02` / `112 ms` / `1` / **`0`** *(A3: `11.89/116/9/0`)* | `12.02` / `114 ms` / `6` / **`0`** | `6.55` / `198 ms` / `398` / **`219`** |
| `art_studio` `psram_lg` / `gap` | `188,416 B` *(A3: `159,744 B`)* | `131,072 B` / `89,696 B` | **`180,224 B` / `36,432 B`** |
| `art_studio` `read / dec / crc` (ms) | `19.3 / 9.8 / 11.2` *(A3)* | `19.5 / 9.5 / 11.4` | **`49.6 / 23.7 / 27.0` (`2.5×` slower!)** |
| `coffee` FPS / `p95` / `und` / **`drops`** | `12.00` / `120 ms` / `0` / **`0`** | `12.00` / `116 ms` / `0` / **`0`** | `9.76` / `154 ms` / `645` / **`42`** |
| `coffee` `psram_lg` / `read/dec/crc` | `311,296 B` / `13.6/5.4/6.2 ms` | `184,320 B` / `13.5/5.3/6.1 ms` | **`294,912 B`** / `32.3/12.2/16.3 ms` |
| `water` FPS / `p95` / `und` / **`drops`** | `11.99` / `114 ms` / **`0`** / **`0`** | `11.95` / `114 ms` / `5` / **`0`** | `7.89` / `168 ms` / `477` / **`69`** |
| `water` `psram_lg` / `read/dec/crc` | `245,760 B` / `21.0/6.5/6.4 ms` | `167,936 B` / `21.1/6.6/6.4 ms` | **`294,912 B`** / `51.7/15.9/17.3 ms` |
| `coding` FPS / `p95` / `und` / **`drops`** | `12.01` / `118 ms` / `0` / **`0`** | `12.01` / `112 ms` / `0` / **`0`** | `9.19` / `154 ms` / `557` / **`59`** |
| `coding` `psram_lg` / `read/dec/crc` | `249,856 B` / `13.1/5.9/7.0 ms` | `163,840 B` / `13.3/6.0/7.1 ms` | **`286,720 B`** / `32.3/14.7/17.3 ms` |
| `bedtime` FPS / `p95` / `und` / **`drops`** | `11.99` / `118 ms` / `0` / **`0`** | `11.99` / `116 ms` / `0` / **`0`** | `12.00` / `128 ms` / `2` / **`0`** |
| `bedtime` `psram_lg` / `read/dec/crc` | `327,680 B` / `2.9/0.6/0.9 ms` | `360,448 B` / `3.1/0.6/0.8 ms` | **`458,752 B`** / `6.4/1.7/1.9 ms` |
| `workout` FPS / `p95` / `und` / **`drops`** | `12.01` / `112 ms` / `0` / **`0`** | `12.01` / `118 ms` / `0` / **`0`** | `10.02` / `142 ms` / `612` / **`67`** |
| `workout` `psram_lg` / `read/dec/crc` | `237,568 B` / `10.6/5.0/7.2 ms` | `167,936 B` / `10.9/5.3/7.2 ms` | **`286,720 B`** / `26.6/12.8/19.1 ms` |
| `worker_late_p95` (`art_studio`) | `2.0 ms` *(A3: `14 ms`)* | `4.0 ms` | **`240.0 ms`** |
| `dma_min / dma_largest` | `5,447 / 9,728 B` | `5,479 / 11,776 B` | `5,091 / 10,752 B` |
| `30m Soak` (`>=300 tr`) | Abort `447.5 s` / **`76 tr`** (`139,264 B`) | Abort `28.9 s` / `4 tr` (`131,072 B`) | **`NOT_RUN`** (skipped on `steady_ok=False`) |

### Analysis of the `2.2×–2.7×` Simultaneous Slowdown (Facts vs Hypotheses)

- **Proven facts:**
  - `git diff ab90897` made **zero** changes to `ReadPairRaw`, `DecodeLayer`, `VerifyLayerCrc`, `worker_prio`, Core 0 pinning, mutex locking, Jukebox, or Audio/FFT code.
  - Yet **all three** wall-clock timers (`read`, `dec`, and ROM `crc`) slowed down by **`2.2×–2.7×`** on **every** scene in `STEADY-6` — even `bedtime` (`crc`: `797 → 1,893 µs`, `2.38×`), while `render_avg_ms` stayed nearly normal (`8.65–12.72 ms`).
  - `u232_wrk_psram=true`, `u232_wrk_before_slab=true`, `u232_wrk_idle_free=true`, `l2_worker_starts=1`, and PSRAM fragmentation dropped drastically (`frag_gap` only `36–53 KiB` vs `142–168 KiB` in U2.3.1!).
- **Unproven hypotheses (NOT claimed as root cause without a dedicated trace):**
  1. Core-0 CPU preemption / contention (e.g., Wi-Fi PM `type: 1`, `MusicMgr`, or Jukebox task running at higher priority or coinciding with `ngp1_stream` during that run).
  2. Transient SD/MSPI/PSRAM bus/cache slowdown or lower `dma_min` (`5,091 B` vs `5,479 B`).
  3. Subtle effect of `ESP32-S3` clock/DFS or task/stack virtual address alignment affecting PSRAM cache hit rate when `ngp1_stream` stack moved before the slab.

---

## 4. Rollback to U2.3 (`80f2e3ff`) & Final DB-001 State

- Flashed **ONLY** `ota_1 @ 0x5a0000` with `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` (`4,673,968 B`). `ota_0`, NVS, SD `Library50`, and `v2_approved6` untouched.
- Read-back SHA-256: **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` (`U3_3_ROLLBACK_SHA_EXACT_MATCH`)**.
- Cold boot `scenarios/dist/nemo_u3_bench/u3_3_rollback_u2_3_boot.log` (redacted, `NO_NET_LEAKS`): `PANIC=0`, `I2C_ERR=0`, `ESP_ERR=0`, `CRC32 self-test: PASS`, `Indexed 50 valid .dbs scenarios`, `Display registered`, `DeskbotCloud` connected.
- Final Cloud RPC read-back: `v2_enabled=false`, `v2_state="idle"`, `pack_revision="none"`, `pack_slot="raw"`, `crc_selftest_ok=true`, `music_drops=0`, `jukebox_playing=false`, `bench_mode_active=false`, `voice_state="idle"`, `scenario="none"`, `scenarios=50`, `sd_mounted=true`, `ext_pwr=true`, `batt=0`, `uptime_s=32`, `psram_free=593,656 B`, `psram_largest=557,056 B`, `dma_free=24,159 B`, `dma_min=9,051 B`, `dma_largest=11,776 B`.
- Host locks released: **`NO_SERIAL_LOCKS`**, **`PORT_8765_CLOSED`**, **`NO_BENCH_PROCS`**.

---

## 5. Gate Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Gate | Status | Evidence |
| --- | --- | --- |
| `ota_0` healthy + U2.3.2 flash/readback + cold boot + `150 s` idle | **PASS** | Exact SHA `90f929f5…`, `PANIC=0`, `I2C_ERR=0`, `CRC32 PASS` |
| U2.3.2 PSRAM worker-before-slab ordering & stop-time reclaim | **PASS** | `wrk_psram=T`, `before_slab=T`, `idle_free=T`, `wrk=1`, `lg_rec_d=0` (5/6), `art_studio=180,224 B` (`gap=36,432 B`) |
| `review_required` reject `4/4`, `12×` switch, `5×` cancel, `Library50` preempt | **PASS** | `lg_d=0`, `wrk=1`, `pre=0→1`, `scenarios=50` |
| `DMA >= 4 KiB` | **PASS** | `dma_min=5,091 B`, `dma_largest=10,752 B` |
| **`JB+V2` & `STEADY-6` `FFT drops == 0` / Audio coexistence** | **FAIL** | `drops=1` (aux), `219/42/69/59/0/67` (`STEADY-6`); `2.2–2.7×` slowdown on `read/dec/crc` |
| `12 FPS` Pacing Gate (`fps>=11.8`, `p95<=95 ms`, `0 underrun`) | **FAIL** | U2.3.2: `6.55–12.00 FPS`, `128–198 ms`, `und=2..645` (U2.3 backlog: `112–120 ms`) |
| `30m Soak` (`>=300 tr`) | **NOT_RUN** | Skipped automatically because `steady_ok=False` |
| Rollback to `U2.3 (80f2e3ff)` + read-back SHA + clean teardown | **PASS** | Exact SHA match, cold boot clean, `V2=OFF`, locks released |
| Physical AMOLED / Speaker / Servo / Alarm QA | **NOT_RUN** | No camera / human observer / USB-only rail |
| **PSRAM Optimization Loop** | **STOPPED** | Per U3.3 rule after U2.3.2 rollback |
| **Release / Merge `main` / Production / OTA Fleet** | **HOLD** | Voice PR #1 untouched |

---

## 6. Recommended Follow-Up (Outside This Closed PSRAM Round)

1. Because **U2.3.2 genuinely solved the PSRAM TLSF split** (`art_studio 131→180 KiB`, `water/coding/workout 164–168→286–295 KiB`, `frag_gap 36–53 KiB`), do **not** discard `ab90897` blindly — **first** run a separate diagnostic A/B trace (outside the closed PSRAM round) comparing Core-0 CPU load / CPU clock frequency / Jukebox track / `Wi-Fi PM` between `U2.3` and `U2.3.2` to isolate why `read/dec/crc` all slowed by `2.2–2.7×` simultaneously.
2. Until that regression is explained and eliminated, keep DB-001 safely on **`U2.3 (80f2e3ff)`** (`V2=OFF`, `Bench Mode=OFF`), proceed with isolated physical QA / Voice P4.2 window as scheduled.
