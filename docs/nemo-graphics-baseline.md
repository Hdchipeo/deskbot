# Nemo Graphics V2 — P0 Baseline & Recovery Plan

**Date:** 2026-12-25
**Branch:** `feat/nemo-graphics-v2` (isolated worktree `/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_graphics_v2_implementation`)
**Confirmed base commit:** `origin/feat/nemo-voice-gateway` @ `8d169d75c9d935c65fd12be522c83d16fedc941a`
**Untouched refs/worktrees:**
- `feat/nemo-voice-gateway` (`/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/feat-nemo-voice-gateway`) — clean, untouched at `8d169d7`
- Main repo `codex/nemo-idle-policy` (`/Users/dangminhtam/Documents/Deskbot-2`) — uncommitted work preserved untouched

## 1. Toolchain Inventory
| Component | Version / Status |
| --- | --- |
| Host OS / Arch | macOS 26.2 (25C56), `arm64` (Mac mini M4) |
| Free disk space | 27 GiB available (`/` APFS 228 GiB, 87% used) |
| Python (`uv` venv) | CPython 3.12.13 (`uv sync --locked`) |
| `numpy` / `pillow` | `2.5.5` / `13.0.0` |
| `resvg-py` / `svg-path` | `0.5.0` / `7.1` (primary headless SVG rasterizer) |
| `inkscape` | **NOT FOUND** (`resvg-py` used as canonical offline rasterizer) |
| `ffmpeg` / `ffprobe` | `8.1.1` / `8.1.1` |
| `blender` | `5.3.1` (available for optional 2.5D hero renders in P5) |
| `cmake` / `SDL2` | `4.3.2` / `2.32.10` |
| LVGL (host sim) | `v9.5.0` (`85aa60d18b3d5e5588d7b247abf90198f07c8a63`) |
| ESP-IDF | `v6.0.2` (`~/esp/esp-idf-v6.0.2`, isolated from 5.x shell env) |
| Target board | `CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y` |
| Partition table | `partitions/v2/deskbot-16m.csv` (dual 5.5 MiB OTA slots) |
| Build number | `18` (`firmware/nemo-build-number`, unchanged) |
| Serial port detected | `/dev/cu.usbmodem21201` (**NOT flashed, NOT probed**) |

## 2. Host & Simulator Baseline Results (All PASS)
| Check | Result | Key Metrics |
| --- | --- | --- |
| `python3 tools/scenario_studio/codec.py --self-test` | **PASS** | 50 scenarios round-trip + CRC32 |
| `./tools/asset_pipeline/build_sd_pack.sh self-test` | **PASS** | scenarios=1, gifs=2, music=1, sounds=2, LVGL9 RGB565A8/RGB565 verified |
| `(cd tools/asset_pipeline && uv run python -m unittest discover -s tests -v)` | **PASS** | `Ran 17 tests in 1.655s — OK` |
| `cmake --build sim/macos_deskbot_sim/build -j8` | **PASS** | RelWithDebInfo, LVGL 9.5.0 |
| `deskbot_sim --smoke-test` | **PASS** | 21 emotions, Spring Eyes, 2-DOF Min-Jerk, CO5300 2px rounder (2371 flushes), 69 audio cues, .dbs v1/v2/v3, Touch/IMU/Wi-Fi/Drawer |
| `deskbot_music_test` | **PASS** | `[ALL PASS]` DSP/Dance/PLL/MEMS/Stop-Exit |
| `deskbot_servo_test` | **PASS** | Exit 0 |
| `deskbot_autoplay_test` | **PASS** | Exit 0 |
| `deskbot_sim --verify-acting` | **PASS** | 50 acting performances; native LVGL eyes + hands + props + servo |
| `verify_library50.py --native-eye-contract` (read-only `library50_voice_v5`) | **PASS** | `rig_registry_sha256: a6a198b343babe7394bf9428ee15db812ea811ad4a9ad3b3191021e1aa7b24f3`, 308 C++ routes, 50 `.dbs`, 168 native runtime contract PASS, `eye_identity_matches_original: true` |

## 3. ESP-IDF v6.0.2 Firmware Baseline Build (Build ONLY — NO Flash)
Command: `./firmware/build_deskbot.sh build size` → **Exit 0** (2m05s)

- **`xiaozhi.bin`:** `0x430320` bytes (4,391,712 B), SHA256 `8af8677c1d29b6129d0a9f85c837ae25138347b53826a11f0d2a59b9783c9be2`
- **OTA slot headroom:** `0x14fce0` bytes (**24% / 1,375,456 B free** in `0x580000` / 5.5 MiB slot)
- **Bootloader:** `0x4120` bytes (`0x3ee0` / 49% free)
- **Static memory (`esp_idf_size`):**
  - Flash Code (`.text`): `2,930,960 B`
  - Flash Data (`.rodata` + `.appdesc` + `.tdata`): `1,317,624 B`
  - **DIRAM:** `171,423 / 341,760 B` (**50.16% used, 170,337 B remaining**) — `.text 105,383`, `.data 36,564`, `.bss 28,448`, `.vectors 1,028`
  - RTC FAST: `40 / 8,192 B` (0.49%); RTC SLOW: `36 / 8,192 B` (0.44%)
- **Signing status:** Unsigned bootstrap overlay (`NEMO_RELEASE_KEY` not set in environment). `build/deskbot-sd.zip` packaged; `check_release.py` passed (`known keys checked: 0`).
- **Partition layout (`partitions/v2/deskbot-16m.csv`):** `nvs 0x9000 (16 KiB)`, `otadata 0xd000 (8 KiB)`, `phy_init 0xf000 (4 KiB)`, `ota_0 0x20000 (5.5 MiB)`, `ota_1 0x5a0000 (5.5 MiB)`, `assets 0xb20000 (4.875 MiB)`.

## 4. Known-Good Backup & Recovery Plan
1. **No secrets/dumps in Git:** Never commit signing keys, Wi-Fi creds, MACs, raw recordings, or 16 MiB Flash/NVS dumps.
2. **Firmware rollback (when hardware testing is authorized):**
   - Dual 5.5 MiB OTA slots (`ota_0`, `ota_1`): keep known-good Voice Gateway firmware slot intact until new build confirms `VALID` after reboot.
   - USB full-flash recovery: before any layout/full flash, take an offline 16 MiB backup outside Git and verify checksum; never erase NVS/otadata separately.
3. **SD bundle isolation & rollback:**
   - Existing `library50_voice_v5` (`rig_registry_sha256: a6a198b3...`) remains untouched.
   - Graphics V2 assets stage only under `media/sprites/nemo_v2/` and `media/clips/nemo_v2/` with `manifest.json` + `SHA256SUMS`.
   - Disable `graphics_v2_enabled` (default `off`) to instantly fall back to legacy rendering without touching firmware slots.
4. **Electrical safety rule for DB-001:**
   - Disconnect battery and external 5V servo rail before USB-only tests. Never plug native USB-C simultaneously with a 5V boost backfeeding H2 VBUS.

## 5. Tests NOT Yet Run & Blockers
- **DB-001 hardware baseline** (60s idle, 6 emotions, wake, SD prop read p95, audio underrun, heap/PSRAM min, SDF/flush µs, concurrent voice/servo): **NOT RUN** — hardware flashing/probing is explicitly blocked pending user approval and power isolation check.
- **Signed SD OTA check** (`tools/firmware_checks/test_deskbot_sd.py`): **NOT RUN** — `NEMO_RELEASE_KEY` is unset (unsigned build).
- **Gemini Live API voice check:** Independent of P0–P2 graphics proof; mock/offline only until billing/quota verified.
- **Cloud / App tests:** Not in scope for P0–P2 (no cloud/app changes made).
- **NGA1 firmware clip reader:** Not yet implemented (scheduled for P4); only P2 compiler verification runs now.
