# Nemo Graphics V2 — U3 Attempt 3 DB-001 Hardware Acceptance Report (U2.3 `f88adec` / `80f2e3ff…`)

- **Branch:** `integration/nemo-voice-graphics-v2`
- **Firmware Commit:** `f88adecae1433fc81dd2160df35f99ab3e656736` (`f88adec`)
- **Candidate Binary:** `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin`
  - **Size:** `4,673,968 B` (`0x4751b0`)
  - **SHA-256 (local & `ota_1` read-back):** **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`** (`EXACT_MATCH`)
- **Approved6 Pack:** **`u2-approved6-v2`** (`21/21` files, `10,254,507 B`, `SHA256SUMS = b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51`, `pack_slot = "approved6"`)
- **Evidence Files (local + artifacts):**
  - `scenarios/dist/nemo_u3_bench/u3_a3_ota0_boot.log` (`19,639 B`, `PANIC=False`, `I2C_ERR=False`)
  - `scenarios/dist/nemo_u3_bench/u3_a3_cold_boot.log` (`21,757 B`, `PANIC_PRESENT=False`, `I2C_ERR=False`, `CRC32 self-test: PASS`)
  - `scenarios/dist/nemo_u3_bench/u3_a3_idle_v2off.json` (`150 s` `V2=OFF` idle soak: `PASS`)
  - `scenarios/dist/nemo_u3_bench/u3_a3_pull_approved6.json` (`21/21` LAN pull in `261.9 s` + rollback: `PASS`)
  - `scenarios/dist/nemo_u3_bench/u3_a3_bench_results.json` (full 6-scene + 60s steady + 10m soak + teardown)
- **Current DB-001 State:** `ota_1` running **U2.3 (`80f2e3ff…`)**, **`V2 = OFF`**, `jukebox = stopped`, `bench_mode = OFF`, `pack_revision = "u2-approved6-v2"`, `pack_slot = "approved6"`, `scenarios = 50`, `uptime_s = 1,651 s`, `psram_free = 590,448 B`, `psram_largest = 524,288 B`, `dma_free = 20,939 B`, `dma_min = 5,447 B`, `dma_largest = 9,728 B`. `ota_0`, NVS, SD `Library50` untouched. Host locks clean (`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`).
- **GO / HOLD Decision:**
  - **U2.3 Functional / NGP1 Live Playback / Stability (U3 Attempt 3):** **`PASS` (6/6 live NGP1, 0 leaks, 10m soak 100/100 stable, Jukebox + Library50 PASS)**
  - **12 FPS Performance Gate (`p95 <= 95 ms`, `0 underrun`, `psram_lg >= 160 KiB` on `art_studio`):** **`FAIL` (performance backlog — NOT a functional/crash bug; zero gate lowering)**
  - **30m Release Soak & Physical Visual/Speaker/Servo/Alarm QA:** **`NOT_RUN`**
  - **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**

---

## 1. Preflight, Flash, Read-Back & Cold Boot Summary

| Step | Result | Exact Evidence |
| --- | --- | --- |
| Power / exclusivity / locks | **PASS** | `external_power_good=true`, `battery_pct=0`, `charging=false`, `discharging=false` (USB-only); `/dev/cu.usbmodem21201`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`. |
| `ota_0` healthy boot check | **PASS** | Switched to `ota_0`, cold cycle via `uhubctl -l 2-1 -p 2 -a cycle -d 5`, `19,639 B` log, `PANIC=False`, `I2C_ERR=False`. |
| Flash U2.3 to `ota_1 @ 0x5a0000` | **PASS** | `4,673,968 B` written; read-back SHA-256 = **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`** (`EXACT_MATCH`). |
| Cold boot U2.3 (`ota_1`) | **PASS** | `21,757 B` log, `PANIC_PRESENT=False`, `I2C_ERR=False`, zero IWDT, `CRC32 self-test: PASS`, `sfx_stack_hwm=15692 B`, `MusicStackFree=3384 B`, `V2 = OFF` default. |
| `150 s` `V2 = OFF` idle soak | **PASS** | `up=45→175 s`, `crc=True`, `dma_min=8,415 B`, `dma_lg=11,264 B`, `psram_free=598,476 B`, `drops=0`, `scenarios=50`. |
| LAN pull `u2-approved6-v2` | **PASS** | `21/21` files, `10,254,507 B` in `261.9 s` via `http://192.168.1.7:8765`; HTTP server closed (`PORT_8765_CLOSED`). |
| `pack_slot` & pack rollback | **PASS** | `approved6` (`rev=u2-approved6-v2`) → `raw` → `pair` → `approved6`. |

---

## 2. Functional, Live NGP1 & Memory-per-Scene Verification

> **Important audit note on `source` string in raw JSON:** The firmware's `V2SourceModeToName(V2SourceMode::kSdNga1Stream)` in `components/deskbot_scenarios/include/deskbot_graphics_v2_types.h:108` returns **`"sd_nga1"`** (not `"sd_nga1_stream"`). Because `run_u3_a3_bench.py` checked `"sd_nga1_stream"`, the raw JSON boolean flags (`ngp1_live_pass`, `functional_safety_pass`, `soak_10m.clean_pass`) were recorded as `false` and `soak_30m` was auto-skipped. **Actual device telemetry proves ALL 6 scenes & ALL 100 soak transitions ran live NGP1 (`source: "sd_nga1"`, `paired_mode: true`, `pack_revision: "u2-approved6-v2"`, `pack_slot: "approved6"`), with ZERO `sd_static_fallback`.** Raw JSON is preserved untouched for auditability.

| Scene | `source` / `paired` | `l2_disp` | `und` | `psram_free` before → during → after | `dma_min` / `dma_lg` | `last_error` |
| --- | --- | ---: | ---: | --- | --- | --- |
| `coffee` | `sd_nga1` / `true` | `41` | `0` | `597,744 → 412,400 → 412,308` | `5,447 / 9,728` | `""` |
| `water` | `sd_nga1` / `true` | `36` | `0` | `412,400 → 387,632 → 395,804` | `5,447 / 9,728` | `""` |
| `coding` | `sd_nga1` / `true` | `65` | `0` | `395,620 → 387,032 → 388,188` | `5,447 / 9,728` | `""` |
| `art_studio` | `sd_nga1` / `true` | `68` | `0` | `388,188 → 266,196 → 275,120` | `5,447 / 9,728` | `""` |
| `bedtime` | `sd_nga1` / `true` | `18` | `0` | `275,120 → 555,944 → 546,984` | `5,447 / 9,728` | `""` |
| `workout` | `sd_nga1` / `true` | `44` | `0` | `550,496 → 388,068 → 388,068` | `5,447 / 9,728` | `""` |

*(PSRAM stays right-sized for the active scene while `V2=ON` — note `bedtime` shrinks and frees `271,864 B` immediately; disabling `V2=OFF` frees the full pool back to **`590,448 B` free / `524,288 B` largest**, matching cold-boot `597,744 B` within `7.3 KiB`.)*

- **`review_required` reject:** `4/4` rejected (`s04_reading`, `p003`, `reading`, `s05_puzzle` → `play_rejected`).
- **Rapid switch + double stop:** monotonic generations `[13, 15, 17, 19, 21, 23]`, `after=idle`, `psram_delta=+212 B`, `last_error="mcp_stop"`.
- **`Jukebox + V2 Coffee + stop`:** `survived=True`, **`source="sd_nga1"`**, `vol=15 → 15 → 15`, `music_drops_delta=0`.
- **`Library50` preemption:** **`PASS`** (`greet_hello__v1`, `pre=0 → 1`, `v2_state="idle"`, `scenarios=50`).
- **Alarm read-only:** `ok=True`, `ringing=False`, `rtc_present=True` (loud ring `NOT_RUN` — no physical observer).

---

## 3. 12 FPS Steady-State Benchmark (`60 s/scene` + Jukebox `vol=15`)

| Scene | Mode | `eff_fps` (`>=11.8`) | `max_p95_ms` (`<=95`) | `und` (`==0`) | `fft_d` (`==0`) | `dma_min / lg` (`>=4 KiB`) | `psram_lg` (`>=160 KiB`) | `worker_late` / `tick_slip` p95 | Func/Safety | 12 FPS Gate |
| --- | --- | ---: | ---: | ---: | ---: | --- | ---: | --- | --- | --- |
| `coffee` | Dual (`sd_nga1`) | **`12.00`** | `120.0` | `0` | `0` | `5,447 / 9,728` | `311,296` | `2.0 / 46.0 ms` | **PASS** | **FAIL (`p95`)** |
| `water` | Single (`sd_nga1`) | **`11.99`** | `114.0` | `0` | `0` | `5,447 / 9,728` | `245,760` | `2.0 / 38.0 ms` | **PASS** | **FAIL (`p95`)** |
| `coding` | Dual (`sd_nga1`) | **`12.01`** | `118.0` | `0` | `0` | `5,447 / 9,728` | `249,856` | `2.0 / 38.0 ms` | **PASS** | **FAIL (`p95`)** |
| `art_studio` | Dual (`sd_nga1`) | **`11.89`** | `116.0` | **`9`** | `0` | `5,447 / 9,728` | **`159,744`** | `14.0 / 42.0 ms` | **PARTIAL** (`-4 KiB` vs 160 KiB) | **FAIL (`p95`, `und`, `psram_lg`)** |
| `bedtime` | Single (`sd_nga1`) | **`11.99`** | `118.0` | `0` | `0` | `5,447 / 9,728` | `327,680` | `2.0 / 40.0 ms` | **PASS** | **FAIL (`p95`)** |
| `workout` | Single (`sd_nga1`) | **`12.01`** | `112.0` | `0` | `0` | `5,447 / 9,728` | `237,568` | `2.0 / 34.0 ms` | **PASS** | **FAIL (`p95`)** |

**Diagnosis (Performance vs Safety):**
- **Average throughput IS 12 FPS on all 6 scenes (`11.89–12.01 FPS`, `0` FFT drops, `DMA >= 5,447 B`).**
- **`p95 = 112–120 ms` (`> 95 ms`)** matches the known Rev.12.2 LVGL/main-loop tick pacing profile (`worker_late_p95 = 2.0 ms` on 5/6 scenes while **`tick_slip_p95 = 34–46 ms`** — bottleneck is UI-thread tick scheduling, NOT NGP1 decode or SD reads).
- **`art_studio` steady-state + Jukebox:** reached `und=9` (`worker_late_p95=14 ms`, `l2_read=19.3 ms`, `l2_dec=9.8 ms`, `l2_crc=11.2 ms`) and `psram_largest=159,744 B` (`4,096 B` below `163,840 B` = 1 page).
- **Per plan:** Do NOT lower gates and do NOT start an unbounded FPS optimization loop here; log both items to the performance backlog.

---

## 4. 10-Minute Soak (`645.5 s`, `100/100` Transitions) & 30-Minute Soak

| Metric | 10-Minute Soak (Measured) | Gate |
| --- | ---: | --- |
| Duration | **`645.5 s`** | `>= 600 s` |
| Transitions | **`100 / 100`** (`5` `Library50` preemption probes) | `>= 100` |
| Live NGP1 (`source="sd_nga1"`, `paired_mode=true`) | **`100 / 100`** *(script checked `"sd_nga1_stream"`)* | `100%` |
| Reboots / Panics / Aborts | **`0`** (`up=999 → 1,644 s`) | `0` |
| `min_dma_seen_b` / `min_dma_largest_seen_b` | **`5,447 B / 9,216 B`** (`0` polls `< 4 KiB`) | `>= 4,096 B` |
| `min_psram_largest_seen_b` | **`167,936 B`** (`164 KiB`) | `>= 163,840 B` |
| `music_drops_delta` | **`0`** | `0` |
| `psram_free` delta (active → teardown `V2=OFF`) | `325,664 → 275,544` (active), **`590,448 B` (`524,288 B` largest)** at `V2=OFF` | No leak |
| **10m Soak Assessment** | **Functional/Safety: PASS** *(raw script flag `false` due to `"sd_nga1_stream"` typo)* | — |
| **30m Release Soak** | **`NOT_RUN`** *(auto-skipped due to script typo above)* | Pending re-run |

---

## 5. Before / After U3 Attempt 2 (U2.2) vs U3 Attempt 3 (U2.3)

| Item | U3 Attempt 2 (`U2.2` / `u2-approved6-v1`) | U3 Attempt 3 (`U2.3` / `u2-approved6-v2`) |
| --- | --- | --- |
| 6 approved scenes playback | `sd_static_fallback` (`0.00 FPS`, `ngp1_bad_raw_cap`) | **6/6 live NGP1 (`sd_nga1`, `paired_mode=true`, `11.89–12.01 FPS`)** |
| `pack_slot` for `v2_approved6` | `"raw"` | **`"approved6"`** |
| `art_studio` admission | `psram_admission_denied` (leaked `225–437 KiB`) | **Played 60 s steady (`11.89 FPS`, `und=9`, `psram_lg=159,744 B`)** |
| 10-minute soak | Aborted at `18.3 s` (`psram_lg=77,824 B`) | **Completed `645.5 s`, `100/100` tr, `min_psram_lg=167,936 B`, `drops=0`, `0` reboots** |
| Teardown `psram_free` (`V2=OFF`) | `428,880 B` | **`590,448 B` (`524,288 B` largest)** |
| `dma_min / dma_largest` | `5,123 / 9,216 B` | **`5,447 / 9,728 B`** |

---

## 6. Physical Acceptance & `NOT_RUN` Items

- **Physical AMOLED visual check (ghosting, color, prop/eye alignment):** **`NOT_RUN`** (no camera attached to Mac mini).
- **Physical speaker listening (Foley/Jukebox/Voice/Alarm):** **`NOT_RUN`** (no physical observer; loud alarm skipped).
- **Physical MG90S servo motion:** **`NOT_RUN`** (USB-only bench, battery/servo/boost rail disconnected).
- **30-minute release soak:** **`NOT_RUN`** (fix `"sd_nga1_stream"` → `"sd_nga1"` in bench script before running 30m soak).
- **Live Gemini Voice / Cloud staging E2E / signed iOS:** **`NOT_RUN`** (separate scope).

---

## 7. Teardown, Rollback & GO / HOLD Decision

- **Teardown Verified:** `v2_enabled=false`, `v2_state="idle"`, `jukebox_playing=false`, `bench_mode_active=false`, `scenarios=50`, `uptime_s=1,651 s`, `psram_free=590,448 B`, `psram_largest=524,288 B`, `dma_free=20,939 B`, `dma_min=5,447 B`, `dma_largest=9,728 B`. Host locks clean (`NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`).
- **Rollback:** `ota_0` healthy & never overwritten; U2.2 (`2ad9781b…`) & Rev.12.1 (`cb0640ca…`) preserved as fallback options.
- **Decision:**
  - **U2.3 Functional / NGP1 / Stability:** **`PASS`** (safe baseline to replace U2.2 on `ota_1` with `V2=OFF` default).
  - **12 FPS Performance Gate:** **`FAIL`** → Backlog: (1) reduce main-loop `tick_slip_p95` (`34–46 ms` → `<15 ms`), (2) reclaim `>= 16–32 KiB` PSRAM margin for `art_studio` + Jukebox (`159,744 B` → `>= 180 KiB`) and eliminate `art_studio` `9` underruns.
  - **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`** pending (a) 30m soak with fixed `"sd_nga1"` check, (b) 12 FPS pacing backlog decision, (c) physical visual/audio/servo sign-off, and (d) remaining 80 props / 34 anims user review.
