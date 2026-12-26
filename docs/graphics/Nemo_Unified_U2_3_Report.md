# Nemo Graphics V2 — U2.3 Report (Canonical NGP1 Serializer, Leak-Free `OpenLayer`, `u2-approved6-v2` & Candidate Build)

- **Branch:** `integration/nemo-voice-graphics-v2`
- **U2.3 Code Commit:** `f88adecae1433fc81dd2160df35f99ab3e656736` (`f88adec`)
- **Baseline U2.2 Commit:** `6b236a18700c39dbce65d6ae56e7028bd1d4ee0d` (binary SHA `2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`)
- **Baseline U3 Attempt 2 Report Commit:** `f799fe8ef29b26bd8004d44974f350d5569527c3`
- **U2.3 Candidate Binary:** `scenarios/dist/nemo_u2_3_candidate/xiaozhi_u2_3_80f2e3ff.bin`
  - **Size:** `4,673,968 B` (`0x4751b0`)
  - **SHA-256:** `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8`
  - **Manifest:** `scenarios/dist/nemo_u2_3_candidate/candidate_manifest.json` (`SHA-256: 4089477b31354ddbc81cc078b8c555e77aa54fc2a2841ecd2073f4f4f1d6e569`)
  - **IDF Version:** `ESP-IDF v6.0.2` (`esp32s3`, `2.6.0-nemo.18`)
- **Approved6 Pack:** `u2-approved6-v2` (`scenarios/dist/nemo_p7_staging_approved6/`, `21` files, `10,254,507 B`, `SHA256SUMS` digest **`b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51`**)
- **DB-001 Current State:** **`ota_1` running U2.2 (`6b236a1`, SHA `2ad9781b…`), `V2 = OFF`**, `jukebox=stopped`, `scenarios=50` (untouched during U2.3). `ota_0` untouched. Rev.12.1 backup (`cb0640ca…`) and SD `Library50` intact.
- **Decision:** **`GO` for U3 Attempt 3 (pending Bro's approval of U2.3 SHA `80f2e3ff…` + USB-only power confirmation)** · **Release / Merge `main` / Production / OTA Fleet = `HOLD`**

---

## 1. Root Causes Fixed from U3 Attempt 2

1. **NGP1 wire-format divergence (`p5b_canary.py` vs C++ `Ngp1Reader`):**
   - `p5b_canary.py` had a duplicated NGP1 writer that omitted `timebase_ms=1000` in the 38-byte `Ngp1Header` and shifted `Ngp1Entry` fields, causing all 6 `.ngp` files in `u2-approved6-v1` to fail `Ngp1Reader::Open` with `ngp1_bad_raw_cap` (`0.00 FPS`, `sd_static_fallback`).
2. **`OpenLayer` PSRAM/worker leak & `.ngp` misrouting (`deskbot_graphics_v2_compositor.cpp`):**
   - When `paired_streamer_` failed, `BeginScene` fell through to `OpenLayer`, passing `.ngp` into single-layer `Nga1ClipStreamer` and never calling `CloseClip`/`FreePool()` when `OpenClip` or `PrimeFirstFrame` failed — trapping `225–437 KiB` PSRAM (`art_studio psram_admission_denied` and 10m soak abort at `18.3 s`).
3. **`PackSlotName()` misreporting `approved6` as `raw`:**
   - `/sdcard/media/v2_approved6` fell through to `"raw"` because only `"pair"` and `"lz4"` suffixes were checked.

---

## 2. Technical Changes (`f88adec`)

| File | Change |
| --- | --- |
| `tools/asset_pipeline/deskbot_assets/clip_packer.py` | Added **single canonical NGP1 serializer & strict verifier** matching `deskbot_nga1_reader.h` verbatim: `NGP1_HEADER_FMT = "<4sHHHHHHHIIIII"` (`38 B`), `NGP1_ENTRY_FMT = "<IIIIIHHIIIHHHHI"` (`48 B`), `pack_ngp1_header()`, `pack_ngp1_entry()`, `verify_ngp1_bytes()` (full payload decode + CRC32), `pack_ngp1_from_raw_ngas()` (`timebase_ms=1000`, atomic write). |
| `tools/asset_pipeline/deskbot_assets/p5b_canary.py` | Replaced duplicate writer body in `_pack_ngp1_from_raw_ngas()` with delegation to `clip_packer.pack_ngp1_from_raw_ngas()` (unifies all P5 callers: `p5b`, `p5b1`, `p5c`, `p5d`, `p5e`). |
| `tools/asset_pipeline/build_rev12_paired_pack.py` | Replaced duplicate writer with `clip_packer.pack_ngp1_from_raw_ngas()`. Verified **bit-for-bit identical SHA-256** against Rev.12-C `kV2PilotPairTrustedFiles` (`0` diff). |
| `tools/asset_pipeline/deskbot_assets/p5f_final_qa.py` | Upgraded `_verify_ngp1_crc()` to call strict `verify_ngp1_bytes()` for all `NGP1` packs. |
| `components/deskbot_scenarios/include/deskbot_v2_pilot_pull_spec.h` | Updated `kV2Approved6TrustedFiles[21]` allowlist digests to `u2-approved6-v2` (strictly 6 approved scenes + 14 approved `.bin` props; `0` `review_required`). Preserved `kV2PilotTrustedFiles`, `kV2PilotLz4TrustedFiles`, `kV2PilotPairTrustedFiles`. |
| `components/deskbot_scenarios/include/deskbot_nga1_streamer.h` | Added const diagnostic getters `IsPoolAllocated()` and `HasActiveWorker()` on `Nga1ClipStreamer` and `NgaPairedStreamer`. |
| `components/deskbot_scenarios/src/deskbot_nga1_streamer.cpp` | `NgaPairedStreamer::OpenClip()` now calls `FreeSlotBuffers()` if re-opening `reader_` after pool allocation fails or `pair_comp_buf_` OOMs. |
| `components/deskbot_scenarios/include/deskbot_graphics_v2_compositor.h` | Added `IsL2PoolAllocated()`, `IsL3PoolAllocated()`, `IsPairedPoolAllocated()`, `HasAnyActiveWorker()`. |
| `components/deskbot_scenarios/src/deskbot_graphics_v2_compositor.cpp` | Added `HasSuffixIgnoreCase()`. `PackSlotName()` trims trailing `/` and returns `"approved6"` / `"pair"` / `"lz4"` / `"raw"`. `LoadFallbackBin()` frees `fallback_buf` on `fread`/validation failure. `OpenLayer()` blocks `.ngp` from entering `Nga1ClipStreamer`, preserves exact `LastError()`, and calls `CloseClip()+FreePool()` on every error branch. `BeginScene()` paired NGP1 failure path preserves `LastError()` and calls `CloseClip()+FreePool()`. |
| `sim/macos_deskbot_sim/src/deskbot_graphics_v2_test.cpp` | Added `--verify-ngp1-manifest` (real C++ `Ngp1Reader` full-frame pixel/CRC/timestamp parity + 14 malformed negative cases) and `TestU23OpenLayerLeakFreeAndApproved6V2()` (`PackSlotName`, 120× `OpenLayer` leak-free stress, 6/6 `u2-approved6-v2` NGP1 playback + on-disk `SHA256SUMS` check). |

*Note:* Generated pack directories (`scenarios/dist/`) are gitignored; all 28 `.ngp` packs (`19,382,139 B`), P5-F bundle (`131` files), `u2-approved6-v2` (`21` files), and `nemo_u2_3_candidate/` are built & staged locally and reproducible deterministically from `f88adec`.

---

## 3. Before / After Comparison (U2.2 vs U2.3)

| Metric | U2.2 (`6b236a1` / U3 Attempt 2) | U2.3 (`f88adec` Candidate) | Delta / Notes |
| --- | ---: | ---: | --- |
| Firmware Binary Size | `4,673,440 B` | `4,673,968 B` | `+528 B` |
| OTA Slot Free (`0x580000`) | `1,093,728 B` (`18.96%`) | `1,093,200 B` (`18.96%`) | `-528 B` |
| DIRAM Used | `175,871 / 341,760 B` (`51.46%`) | `175,871 / 341,760 B` (`51.46%`) | **`+0 B`** |
| Flash Code (`.text`) | `3,180,064 B` | `3,180,564 B` | `+500 B` |
| Flash Data | `1,350,096 B` | `1,350,112 B` | `+16 B` |
| `RegisterBuiltinPilotTimelines` stack | `<= 512 B` (objdump fix) | **`176 B`** (`entry a1, 0xb0`) | Verified safe |
| `LoadFromFile` stack | `768 B` | **`816 B`** (`entry a1, 0x330`) | Verified safe |
| `OpenLayer` / `BeginScene` / `PackSlotName` stack | — | **`560 B` / `336 B` / `48 B`** | Well below `1,536 B` |
| Approved6 `NGP1` wire format | Shifted (`ngp1_bad_raw_cap` 6/6) | **Canonical (`timebase_ms=1000`, 28/28)** | Exact C++ parity |
| `OpenLayer` error/fallback cleanup | Leaks `225–437 KiB` PSRAM | **`pools=0`, `workers=0`, `rss_delta=+16 KiB` (120×)** | Leak eliminated |
| `.ngp` passed to `Nga1ClipStreamer` | Yes (bug) | **Blocked (`io_errors=0`, `worker_starts=0`)** | Hard guard |
| `PackSlotName("/sdcard/media/v2_approved6")` | `"raw"` | **`"approved6"`** (handles trailing `/`) | Fixed |
| `u2-approved6-v2` pack size | `10,254,507 B` (`v1` broken) | **`10,254,507 B`** (`v2` valid, `21` files) | Same size, valid layout |
| Runtime Defaults | `V2=OFF`, reserve `160 KiB`, DMA `>=4 KiB`, `psram_dma_direct=false`, ROM CRC32 | **Unchanged** | Safety invariants kept |

---

## 4. `u2-approved6-v2` 21-File SHA-256 Manifest

- **Pack Root on SD (U3 Attempt 3):** `/sdcard/media/v2_approved6`
- **Total Size:** `10,254,507 B` (`<= 16 MiB` `kV2Approved6MaxTotalBytes`)
- **`SHA256SUMS` Digest:** `b4fc90cc7eddd139ffe219fc2fc78a4d64552d3fa89c6984aa95a93824251d51`
- **Review Policy:** `approved_only_enforced: true`, `review_required_included: 0`

| File | SHA-256 |
| --- | --- |
| `manifest.json` | `3d4cb8937156b19d2abf9d01afb64ffba18503f06dfe70e8e6a2449b45ed85ed` |
| `art_pair.ngp` | `5d7cf07842adb4100192e21aba0e273886913ecd1a2197dae99bb613b7239822` |
| `bed_pair.ngp` | `1185aca2d4e04bac16e4e9c762905b6fbf97cc541466fcaa810b7c2b3386bda2` |
| `cod_pair.ngp` | `7b1ebb71f2a3af372a9ff5a3b5e69ad87f2501b5cefcec8abb5a668178de9c23` |
| `cof_pair.ngp` | `d40fc667741f5a59c7e8e89ee1635ecd93ada0b91e5bb9e87b0c5b5a2c8f01e2` |
| `wat_pair.ngp` | `718310392f6fc85b72f5646c4d334b9b5c841daeb114b0affc7d4b08feb81d54` |
| `wrk_pair.ngp` | `9913ceea5926c71799899ceed7896c7fbb0dd12bfcbb0f809634595c0f2b0dd8` |
| `p001.bin` | `137831813363e54309e3994c3142cd1290ea08eb031906f75611f198aad49d1b` |
| `p002.bin` | `cc65c2d47c3f1f97ff6948019a820e6f7f2493c07e119b97cfba612ca60469fd` |
| `p011.bin` | `86d26e632a9618d7d0f11e6212cb7b897a0c1aa5a46cdf45643a8d780e7dbf19` |
| `p012.bin` | `e83492da76efa594bbb6c2122034a7e686b78f71266a7de32284ae5fa623d4a9` |
| `p014.bin` | `a8060364bbcef84a92fa640305031c7e394df8b12bac0347568a596a0f7984c2` |
| `p015.bin` | `b8af6e03a3e681e1c6e72bc5294d06cd2db136b37c63a3ad848cf9bfa315e799` |
| `p021.bin` | `33ab370211a5a91d048cb310910924df00fea56e4df05eeb9ab6fc76b431e4c9` |
| `p035.bin` | `21d2ba5589ae8e955db8e4de720bed8b9cafa7ddb6c0301d6c61b90bae588618` |
| `p042.bin` | `dec5bcac94828859046c53a2597c15591599f0c16ae08d5bdf27bbbb21e9365f` |
| `p044.bin` | `ac8096215d3153b315f6034773de9078872d02095da1886d08c1f1524325bf64` |
| `p045.bin` | `cd24fe84da1d1320ec3a61da213fc68d56f54bae11e3dfd21864fdc101a87f0f` |
| `p062.bin` | `55c0de9f254452ea5a62e82cd2fdd802a178e1d0cafbdac99346f335a189b691` |
| `p080.bin` | `2bf84964738a7794fc8df4973eca4669e04d43c49e81a86a7c44e041eb23e4ca` |
| `p089.bin` | `d341a7ce1ead4ccc4f4e85d4ff404d2fc2844a1151d7e4681acd17525fc6c387` |

---

## 5. Verification Matrix (`PASS / FAIL / PARTIAL / NOT_RUN`)

| Test / Gate | Result | Evidence |
| --- | --- | --- |
| Canonical serializer vs Rev.12-C trusted SHAs | **PASS** | `build_rev12_paired_pack.py` reproduced exact bit-for-bit SHAs for all 9 Rev.12-C files (`0` diff). |
| Rebuild all 28 NGP1 packs + determinism check | **PASS** | `28/28` rebuilt (`19,382,139 B` total), `28/28` exact SHA-256 match across 2 independent rebuilds. |
| P5-F strict audit (`verify_ngp1_bytes`) | **PASS** | `ok=true`, `100` props, `28` NGP1, `40` timelines, `80` master WAVs, `40` mix WAVs, `131` hashed files, `0` `/Users/` leaks. |
| C++ `Ngp1Reader` 28-pack full-frame decode (Release) | **PASS** | `28/28` packs (`1,294` pairs, `886` L3 layers, 100% pixel/CRC/timestamp parity) + `14` malformed negative tests rejected (incl. `ngp1_bad_raw_cap`). |
| C++ `Ngp1Reader` 28-pack full-frame decode (ASan+UBSan) | **PASS** | Same `28/28` (`1,294` pairs, `886` L3 layers) + `14` malformed tests; `0` sanitizer errors/leaks/UB. |
| Host Release `deskbot_graphics_v2_test` (full suite) | **PASS** | All checks PASS incl. `U2.1` owner-scoped cue arbiter, `U2.3` `120×` `OpenLayer` stress (`pools=0 workers=0 rss_delta=+16 KiB`), `6/6` `u2-approved6-v2` NGP1 playback (`0` errors, `21/21` SHA), `R12-C`, `R12.1`, `R12.2`. |
| Host ASan+UBSan `deskbot_graphics_v2_test` (full suite) | **PASS** | `[ALL PASS]` with `0` ASan/UBSan/LSan findings. |
| `Library50` voice regression (`deskbot_voice_test`) | **PASS** | `50` timelines / `88` decoded voices PASS read-only on `library50_voice_v5` (`PCM cache 10,192,052 B`). |
| Cloud regression (`npm --prefix cloud/deskbot-cloud test`) | **PASS** | `151/151` PASS (`0` fail, `0` skipped). |
| Flutter regression (`flutter test`) | **PASS** | `42/42` PASS. |
| Voice Gateway Python unit tests | **PARTIAL** | `41` OK, `9` skipped (native DSP binary not built in U2.3). |
| ESP-IDF v6.0.2 U2.3 firmware build & stack check | **PASS** | `xiaozhi_u2_3_80f2e3ff.bin` (`4,673,968 B`, `18.96%` OTA free, `DIRAM 51.46%` `+0 B`, `OpenLayer=560 B`, `BeginScene=336 B`, `RegisterBuiltinPilotTimelines=176 B`). |
| DB-001 U3 Attempt 3 flash & `u2-approved6-v2` pull | **NOT_RUN** | Waiting for Bro's approval of SHA `80f2e3ff…` + USB-only power confirmation. |
| DB-001 6-scene NGP1 playback / 12 FPS / 10m & 30m soak | **NOT_RUN** | Gated behind U3 Attempt 3. |
| Physical visual / speaker / servo / alarm / live Gemini Voice | **NOT_RUN** | Not executed in U2.3 offline scope. |

---

## 6. Current DB-001 State & Rollback Plan

- **Current DB-001 State (unchanged during U2.3):** `ota_1` running **U2.2 (`6b236a1`, SHA `2ad9781b9bb8e6533af3f8a021b4440affb9287c2c888e3c166384dec34dce35`)**, `V2 = OFF`, `jukebox=stopped`, `scenarios=50`, `uptime_s=1,248 s` at U3 Attempt 2 teardown.
- **Preserved Partitions / Data:** `ota_0` untouched (`NEVER_OVERWRITE`), NVS untouched, SD `Library50` untouched, backup **Rev.12.1 (`145a023`, SHA `cb0640caed0a9d6486a2c80de87ebdfe59e9df30fdf8578d3619d0773991210d`)** intact.
- **Rollback Plan for U3 Attempt 3:** Only flash `ota_1 @ 0x5a0000` after verifying `ota_0` boots healthy & USB-only power is confirmed. On any boot panic/IWDT, regression, or guard violation, switch boot back to `ota_0` (or restore U2.2 `2ad9781b…` / Rev.12.1 `cb0640ca…` via USB) and keep `V2 = OFF`.

---

## 7. GO / HOLD Decision & Next Steps

- **U3 Attempt 3 Hardware Bench:** **`GO` (conditional — awaiting Bro's explicit approval of U2.3 binary SHA `80f2e3ffeafffa03599ccac72877998109a652a9b76f5ea3b9235b1da14bcfc8` and USB-only power confirmation)**.
- **Release / Merge `main` / Production Deploy / OTA Fleet:** **`HOLD`**.
- **U3 Attempt 3 Checklist (once approved):**
  1. Confirm USB-only (battery & servo/boost disconnected), verify `ota_0` healthy, flash U2.3 (`80f2e3ff…`) only to `ota_1 @ 0x5a0000`, verify read-back SHA, cold power cycle (`uhubctl`), verify boot + `V2=OFF` + `crc_selftest_ok=true`.
  2. LAN pull `u2-approved6-v2` (`21/21` files, `SHA256SUMS = b4fc90cc…`) into `/sdcard/media/v2_approved6` and confirm `pack_slot="approved6"`.
  3. Test all 6 approved scenes in NGP1 paired mode (steady-state FPS, p95, underrun, DMA `>= 4 KiB`, PSRAM reserve `>= 160 KiB`), `Jukebox + V2`, `Library50` preemption, and `10 m` soak (`>= 100` transitions) followed by `30 m` soak if stable.
  4. Teardown back to `V2 = OFF`, stop Jukebox, disable `bench_mode`, publish U3 Attempt 3 report.
