# Nemo Graphics V2 — U3.2 Report (DB-001 Validation of U2.3.1, TLSF Root Cause & Rollback to U2.3)

- **Branch / Base HEAD:** `integration/nemo-voice-graphics-v2` @ `867f7256bdd52cd15919a5b2772b8fc63d088e0f`
- **Open Voice PR (Verified Untouched):** PR #1 — `Nemo Voice Studio P4.2 · Final Customize UI` (`codex/nemo-voice-studio-p42-review` @ `09a69b0d4af8f0ffc8b27847cf7b6a15e8ccce25`, `OPEN`, `MERGEABLE` -> `integration/nemo-voice-graphics-v2`). Zero Voice UI/DSP/API files modified.
- **Tested Candidate U2.3.1:** commit `d7b3841b08cc443c7a1d142c6bb3219e753c7490` · `scenarios/dist/nemo_u2_3_1_candidate/xiaozhi_u2_3_1_53d3973d.bin` (`4,674,032 B`, SHA-256 `53d3973dcf8f3bffdf7da48eedd1a4473e6cc63e4fa2f37a0cdf3c08134f84a2`)
- **Rolled-Back Active DB-001 Firmware:** **`ota_1` = U2.3 (`f88adec`, `4,673,968 B`, SHA-256 `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)** — exact read-back SHA match + cold boot clean.
- **Carried Backups (Verified Intact):**
  - U2.3: `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` (`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`)
  - Rev.12.1: `~/.nemo_bench_backups/db001_rev12_1_145a023/ota1_rev12_1_cb0640ca.bin` (`cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`)
  - Pack `u2-approved6-v2` (SD `/sdcard/media/v2_approved6` untouched, host `SHA256SUMS` `21/21 OK`): `b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51`
- **Decision:**
  - **U2.3.1 (`53d3973d`) Hardware Gate:** **`FAIL / ROLLED BACK`** (regressed contiguous `psram_largest` on `art_studio` from `188,416 B` → `131,072 B` and aborted 30m soak at `t=22.7 s` / `tr=4`, due to exact 1-object worker-stack TLSF split).
  - **DB-001 Baseline Kept:** **U2.3 (`80f2e3ff`)** on `ota_1`, **`V2 = OFF`**, `Bench Mode = OFF`, `Jukebox = stopped`, `scenarios = 50`, `NO_SERIAL_LOCKS`, `PORT_8765_CLOSED`, `NO_BENCH_PROCS`.
  - **12 FPS Pacing Gate (`p95 <= 95 ms`, `0 underrun`):** **`FAIL` (kept in backlog — no infinite tuning)**
  - **Release / Merge `main` / Production / OTA Fleet:** **`HOLD`**

---

## 1. Preflight, Flash, Cold Boot & Idle Verification

| Step | Evidence | Result |
| --- | --- | --- |
| Stop active scenario (`morning_wakeup__v1`) & verify USB-only | `ext_pwr=true`, `batt=0`, `chg=false`, `sd_mounted=true`, `scenarios=50`, `V2=OFF` | **PASS** |
| `ota_0` healthy cold-boot check | `scenarios/dist/nemo_u3_bench/u3_2_ota0_boot.log` (redacted): `PANIC=0`, `I2C_ERR=0`, `ESP_ERR=0`, `50` scenarios, `Display registered`, `DeskbotCloud` online | **PASS** |
| Flash ONLY `ota_1 @ 0x5a0000` with U2.3.1 (`53d3973d…`) & exact read-back | Read back `4,674,032 B`, `shasum -a 256` = `53d3973dcf8f3bffdf7da48eedd1a4473e6cc63e4fa2f37a0cdf3c08134f84a2` (`EXACT_MATCH`) | **PASS** |
| U2.3.1 cold boot (`uhubctl -l 2-1 -p 2 -a cycle -d 5`) | `scenarios/dist/nemo_u3_bench/u3_2_cold_boot.log` (redacted): `PANIC=0`, `I2C_ERR=0`, `ESP_ERR=0`, `CRC32 self-test: PASS`, `sfx_stack_hwm=15,692 B`, `MusicStackFree=3,384 B`, `50` scenarios, `DeskbotCloud` online | **PASS** |
| `150 s` `V2=OFF` idle soak (U2.3.1) | `scenarios/dist/nemo_u3_bench/u3_2_idle_v2off.json`: `free=597,988 B`, `lg=557,056 B`, `dma_min=8,267 B`, `dma_lg=11,776 B`, `drops=0`, `crc=true`, `sc=50`, uptime monotonic (`35..185 s`) | **PASS** |
| Host pack `u2-approved6-v2` verification | `21/21` SHA256SUMS OK, digest `b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51` | **PASS** |

---

## 2. U2.3.1 Slab Allocation, Stop-Time Reclaim & Worker Reuse Probe

Evidence: `scenarios/dist/nemo_u3_bench/u3_2_bench_results.json` (sampled mid-playback at `1.2 s`; `bedtime` at `3.2 s` because `enter_ms=2600`).

| Scene | `theo_slab` (B) | `alloc_d` (B) | `reclaim` (B) | `rec_d` (B) | `psram_lg` (`before → during → after`) | `lg_rec_d` (B) | `wrk` | `ngp1_live` |
| --- | ---: | ---: | ---: | ---: | --- | ---: | ---: | --- |
| `coffee` *(first play)* | `177,552` | `+196,308` | `+188,544` | `-7,764` | **`557,056 → 360,448 → 360,448`** | **`-196,608`** | `0→1→1` | **PASS** |
| `water` | `194,220` | `+205,324` | `+205,324` | `0` | `360,448 → 188,416 → 360,448` | **`0`** | `1` | **PASS** |
| `coding` | `198,328` | `+211,404` | `+209,420` | `-1,984` | `360,448 → 167,936 → 360,448` | **`0`** | `1` | **PASS** |
| `art_studio` | `307,724` | `+323,000` | `+320,012` | `-2,988` | `360,448 → 151,552 → 360,448` | **`0`** | `1` | **FAIL (`<160 KiB`)** |
| `bedtime` | `29,036` | `+37,916` | `+37,916` | `0` | `360,448 → 360,448 → 360,448` | **`0`** | `1` | **PASS** |
| `workout` | `193,912` | `+205,324` | `+205,324` | `0` | `360,448 → 167,936 → 360,448` | **`0`** | `1` | **PASS** |

- `review_required` reject (`s04_reading`, `p003`, `reading`, `s05_puzzle`): **`4/4` rejected (PASS)**.
- Rapid switch `12×` (`2` cycles × `6` scenes) + double-stop: monotonic generations `[13..35]`, `state="idle"`, `wrk=1`, `psram_d=+120 B`, **`lg_d=0 B` (PASS)**.
- Cancel stress `5×` (`art_studio`/`coding`, `10` play-stop pairs): monotonic `[37..55]`, `state="idle"`, `wrk=1`, `psram_d=+17,008 B` (background TLS/net fluctuation), **`lg_d=0 B` (PASS)**.
- `Jukebox (vol=15) + V2 Coffee`: `survived=True`, `vol=[15,15,15]`, `src="sd_nga1"`, `drops=0` (**PASS**).
- `Library50` preemption: `greet_hello__v1` preempted V2 (`pre=0→1`, `state="idle"`, `scenarios=50`, **PASS**).
- Alarm read-only: `ok=True`, `ringing=false`, `rtc_present=true` (loud ring test `NOT_RUN`).

---

## 3. Exact Root Cause Proven on Silicon (Why U2.3.1 Hit `131,072 B`)

1. In `components/deskbot_scenarios/src/deskbot_nga1_streamer.cpp` (`NgaPairedStreamer::OpenClip()`, lines `1291–1336`), **U2.3.1 allocates the contiguous `177,552 B` slab FIRST (`AllocatePool`), and calls `EnsureWorkerStarted()` AFTERWARD.**
2. On the very first scene (`coffee`), the `177,552 B` slab lands at the bottom of the single contiguous `557,056 B` free PSRAM block. Then `EnsureWorkerStarted()` allocates the persistent `4 KiB` `ngp1_stream` PSRAM stack (plus FreeRTOS TCB/overhead, `~7,764 B` total) **right above `coffee`'s slab** at offset `~196 KiB`.
3. When `coffee` stops, `FreeSlotBuffers()` cleanly reclaims the entire `177,552 B` slab — **leaving the persistent `4 KiB` worker stack pinned right in the middle of the `557 KiB` region**, permanently splitting it into **`~196 KiB` + `360,448 B`** (`lg_rec_d = -196,608 B`).
4. Every subsequent scene (`water`, `coding`, `art_studio`, `bedtime`, `workout`), 12× rapid switches, and 10× cancel stress had **`lg_rec_d = 0 B`** — proving **0-byte leak and 0 progressive fragmentation** from the contiguous slab itself!
5. With Jukebox running, `art_studio`'s `307,724 B` slab lands in the `360,448 B` upper half, leaving the lower half at **`131,072 B`** (`free = 220,768 B`, `frag_gap = 89,696 B`) — even though total free PSRAM (`220.8 KiB`) exceeds the `160 KiB` reserve by `+60.8 KiB`.
6. **Irrefutable proof on teardown (`V2 = OFF`):** the instant `FreePool()` called `ShutdownWorker()` and freed the `4 KiB` worker stack, the two halves **coalesced immediately from `360,448 B` → `524,288 B` (`psram_free = 589,960 B`)**.

---

## 4. Side-by-Side Comparison: U2.3 (`80f2e3ff`) vs U2.3.1 (`53d3973d`)

Sources: `u3_a3_bench_results.json` & `u3_1_bench_results.json` (U2.3) vs `u3_2_bench_results.json` (U2.3.1).

| Scene / Metric | U2.3 (`80f2e3ff`) FPS / `p95` / `und` | U2.3.1 (`53d3973d`) FPS / `p95` / `und` | U2.3 `psram_lg` (B) | U2.3.1 `psram_lg` / `gap` (B) | U2.3 `dma_min/lg` | U2.3.1 `dma_min/lg` |
| --- | --- | --- | ---: | ---: | --- | --- |
| `art_studio` (60s + JB) | `12.02` / `112.0 ms` / `1` *(A3: `11.89/116/9`)* | `12.02` / `114.0 ms` / `6` | **`188,416`** *(A3: `159,744`)* | `131,072` / `89,696` | `5,447 / 9,728` | `5,575 / 11,776` |
| `coffee` (60s + JB) | `12.00` / `120.0 ms` / `0` | `12.00` / `116.0 ms` / `0` | **`311,296`** | `184,320` / `167,744` | `5,447 / 9,728` | `5,575 / 11,776` |
| `water` (60s + JB) | `11.99` / `114.0 ms` / **`0`** | `11.95` / `114.0 ms` / `5` | **`245,760`** | `167,936` / `167,732` | `5,447 / 9,728` | `5,479 / 11,776` |
| `coding` (60s + JB) | `12.01` / `118.0 ms` / `0` | `12.01` / `112.0 ms` / `0` | **`249,856`** | `163,840` / `167,956` | `5,447 / 9,728` | `5,479 / 11,776` |
| `bedtime` (60s + JB) | `11.99` / `118.0 ms` / `0` | `11.99` / `116.0 ms` / `0` | `327,680` | **`360,448`** / `142,664` | `5,447 / 9,728` | `5,479 / 10,752` |
| `workout` (60s + JB) | `12.01` / `112.0 ms` / `0` | `12.01` / `118.0 ms` / `0` | **`237,568`** | `167,936` / `167,884` | `5,447 / 9,728` | `5,479 / 11,776` |
| `worker_late_p95` (`art_studio`) | `2.0 ms` *(A3: `14.0 ms`)* | `4.0 ms` (`2.0 ms` other 5) | — | — | — | — |
| `tick_slip_p95` (`art_studio`) | `40.0 ms` *(A3: `42.0 ms`)* | `38.0 ms` (`2.0–40.0 ms`) | — | — | — | — |
| `music_drops` (FFT) | **`0`** | **`0`** | — | — | — | — |
| Stop-time `lg_rec_d` (scenes 2..6) | Fragmented progressively over 76 tr | **`0 B` every single scene** | — | — | — | — |
| `30m Soak` (`>=300 tr`) | Aborted `447.5 s` / **`76/76` tr** (`139,264 B`) | Aborted `28.9 s` / `4/4` tr (`131,072 B`) | `139,264` min | `131,072` min | `5,447 / 5,376` | `5,479 / 10,752` |

**Baseline selection:** Under Bro's rule ("Giữ candidate tốt nhất"), **`U2.3 (80f2e3ff)`** outperformed `U2.3.1 (53d3973d)` on DB-001 contiguous `psram_largest` (5/6 scenes), underruns (`water 0 vs 5`, `art_studio 1 vs 6`), and soak continuity (`76 vs 4 tr`). Therefore `ota_1` was **rolled back to `U2.3 (80f2e3ff)`**.

---

## 5. Rollback to U2.3 (`80f2e3ff`) & Final DB-001 State

- Flashed **ONLY** `ota_1 @ 0x5a0000` with `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin` (`4,673,968 B`). `ota_0`, NVS, SD `Library50`, and `v2_approved6` untouched.
- Read-back SHA-256: **`80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` (`EXACT_MATCH`)**.
- Cold boot log `scenarios/dist/nemo_u3_bench/u3_2_rollback_u2_3_boot.log` (redacted): `PANIC=0`, `I2C_ERR=0`, `ESP_ERR=0`, `CRC32 self-test: PASS`, `Indexed 50 valid .dbs scenarios`, `Display registered`, `DeskbotCloud` connected.
- Final Cloud RPC read-back: `v2_enabled=false`, `v2_state="idle"`, `pack_revision="none"`, `pack_slot="raw"` (default until bench calls `pack_approved6`), `crc_selftest_ok=true`, `music_drops=0`, `jukebox_playing=false`, `bench_mode_active=false`, `voice_state="idle"`, `scenario="none"`, `scenarios=50`, `sd_mounted=true`, `ext_pwr=true`, `batt=0`, `uptime_s=37`, `psram_free=598,780 B`, `psram_largest=557,056 B`, `dma_free=25,775 B`, `dma_min=9,279 B`, `dma_largest=11,776 B`.
- Host locks released: **`NO_SERIAL_LOCKS`**, **`PORT_8765_CLOSED`**, **`NO_BENCH_PROCS`**.

---

## 6. Gate Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Gate | Status | Evidence / Notes |
| --- | --- | --- |
| Branch / PR #1 / Voice DSP/UI/API preserved | **PASS** | `0` C++/Voice/Cloud/UI files touched; PR #1 `09a69b0d` untouched |
| `ota_0` healthy + `ota_1` SHA read-back + rollback | **PASS** | Both U2.3.1 flash (`53d3973d`) and U2.3 rollback (`80f2e3ff`) exact SHA match & clean cold boot |
| `u2-approved6-v2` 21/21 SHA256SUMS + SD integrity | **PASS** | `b4fc90cc…`, `0` static fallback across all live runs |
| U2.3.1 stop-time reclaim & persistent worker (`wrk=1`) | **PASS** | `lg_rec_d = 0 B` on scenes 2..6, `12×` switch, `10×` cancel; full coalesce `524,288 B` on `V2=OFF` |
| `review_required` reject, Jukebox+V2, Library50 preempt | **PASS** | `4/4` rejected, `JB` survived `drops=0`, `pre=0→1`, `scenarios=50` |
| `DMA >= 4 KiB` & `FFT drops == 0` | **PASS** | U2.3.1: `dma_min=5,479 B`, `dma_lg=10,752 B`, `drops=0` |
| U2.3.1 `psram_largest >= 160 KiB` & `30m Soak >= 300 tr` | **FAIL** | Aborted at `28.9 s` (`t=22.7 s`, `tr=4/4`) on `art_studio` `131,072 B` (worker-stack split) |
| 12 FPS Pacing Release Gate (`p95 <= 95 ms`, `0 underrun`) | **FAIL (backlog)** | All 6 scenes `11.95–12.02 FPS`, `p95=112–118 ms` (UI `tick_slip_p95` dominated); no infinite tuning |
| Physical AMOLED / Speaker / Servo / Alarm QA | **NOT_RUN** | No camera / human observer / USB-only rail |
| Voice P4.2 speaker/mic & XiaoZhi fallback | **HOLD** | Separate isolated staging window |
| **Release / Merge `main` / Production / OTA Fleet** | **HOLD** | Waiting on Option 1 (`U2.3.2`) or Option 2 decision + pacing/physical gates |

---

## 7. Next-Step Options (No Unapproved Changes)

- **Option 1 — Targeted 1-line `U2.3.2` fix (requires Bro approval before build/flash):**
  Move `EnsureWorkerStarted()` inside `SetEnabledPools(true)` (or BEFORE `AllocatePool()` inside `OpenClip()`), so the persistent `4 KiB` `ngp1_stream` PSRAM stack is allocated ONCE at the edge of the `557 KiB` region instead of splitting it after `coffee`'s `177 KiB` slab. Combined with U2.3.1's verified contiguous slab + `lg_rec_d = 0 B` stop-time reclaim, `art_studio` should hold `~220 KiB` contiguous (`+60 KiB` above the `160 KiB` reserve) across 300+ transitions!
- **Option 2 — Freeze PSRAM optimization on `U2.3` (`80f2e3ff`):**
  Keep `U2.3` (`V2 = OFF` default), defer both `worker_stack` split and `tick_slip_p95` pacing to a later milestone, and proceed to isolated physical QA / Voice P4.2 sign-off.
