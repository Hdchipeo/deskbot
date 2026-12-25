# Nemo Graphics V2 — Asset & Pack Format Specification

**Status:** P2 Compiler Proof (static LVGL 9.5 `.bin` verified in native simulator; experimental `NGA1` clip format compiler-verified only — firmware reader scheduled for P4).

## 1. Catalog & Motion Schemas
- `assets/graphics/v2/catalog.json` — 100 unique icons (`p001`–`p100`), 20 `P0` / 80 `P1`.
  - Required fields: `id`, `slug`, `title_vi`, `category`, `priority`, `default_motion`, `source_svg`, `runtime_filename`, `canvas_master` (`[256, 256]`), `native_size_px` (even, `16..466`), `pivot_normalized`, `legacy_aliases`, `color_mode`, `provenance`, `review_status`.
- `assets/graphics/v2/animation_catalog.json` — 40 animation definitions (`12 eye_procedural`, `12 micro_reaction`, `16 mini_scene`). Every `icon_refs` entry must resolve to an existing icon ID.
- `assets/graphics/v2/motion/clips/*.json` — Keyframe tracks targeting named SVG `<g id="...">` layers:
  - Properties: `translate_x`, `translate_y`, `rotate_deg`, `scale`, `scale_x`, `scale_y`, `opacity`.
  - Easings: `linear`, `ease_in`, `ease_out`, `ease_in_out`, `ease_out_back`, `ease_in_out_sine`, `step`.
  - Loop rule: `frame_count = round(duration_ms * fps / 1000)` sampled at `t_ms = round(i * 1000 / fps)` for `i = 0..frame_count-1`. Loop clips must NOT emit a duplicate endpoint frame.

## 2. Asset Lifecycle States
`planned → designed → rendered → validated → review_required → approved → packed → sim_verified → device_verified`

Art assets MUST pause at `review_required` until human approval. Only explicit `--allow-unapproved-pilot` may pack pilot bundles for simulator review.

## 3. Static Sprite Format (LVGL 9.5 `.bin`, Robot-Compatible Today)
Reuses `encode_lvgl9_bin` from `tools/asset_pipeline/deskbot_assets/sprite_pipeline.py`:
- **12-byte little-endian header** (`<BBHHHHH`):
  - `magic = 0x19`
  - `cf = 0x14` (`RGB565A8`) or `0x12` (`RGB565`)
  - `flags = 0`
  - `width`, `height` (even pixels, CO5300 2px rounder safe)
  - `stride = width * 2`
  - `reserved = 0`
- **Pixel planes:** `width * height * 2` bytes little-endian RGB565, followed (for `RGB565A8`) by `width * height` bytes planar A8 alpha.
- **Size example:** `128×128 RGB565A8 = 12 + 49,152 = 49,164 bytes`; `160×160 = 76,812 bytes`.

## 4. Experimental Clip Pack Format (`NGA1`, NOT Yet Firmware-Supported)
Designed for sequential microSD streaming into 2–4 fixed PSRAM buffers with zero per-frame file open/close overhead.

### Header (26 bytes, little-endian `<4sHHHHHHHII`)
| Offset | Size | Field | Description |
| ---: | ---: | --- | --- |
| 0 | 4 | `magic` | ASCII `NGA1` |
| 4 | 2 | `version` | `1` |
| 6 | 2 | `flags` | Bit 0 (`0x0001`): raw sequential frames (`RGB565A8`) |
| 8 | 2 | `frame_count` | Number of frames (`1..2048`) |
| 10 | 2 | `canvas_w` | Even canvas width (`2..466`) |
| 12 | 2 | `canvas_h` | Even canvas height (`2..466`) |
| 14 | 2 | `pivot_x_q8` | Normalized pivot X × 256 (`0..256`) |
| 16 | 2 | `pivot_y_q8` | Normalized pivot Y × 256 (`0..256`) |
| 18 | 4 | `timebase_ms` | Total clip duration in ms |
| 22 | 4 | `header_crc32` | IEEE CRC32 over bytes `0..21` |

### Frame Index Entry (36 bytes, little-endian `<IIHHHHIIIHHI`)
| Field | Type | Description |
| --- | --- | --- |
| `timestamp_ms` | `uint32` | Frame presentation time |
| `duration_ms` | `uint32` | Frame hold duration |
| `rect_x`, `rect_y` | `uint16` | Even top-left offset in canvas |
| `rect_w`, `rect_h` | `uint16` | Even frame rect dimensions |
| `stride` | `uint32` | `rect_w * 2` bytes |
| `data_offset` | `uint32` | Absolute byte offset in `.nga` file |
| `data_length` | `uint32` | `rect_w * rect_h * 3` bytes (RGB565 + A8) |
| `color_format` | `uint16` | `0x14` (`RGB565A8`) |
| `flags` | `uint16` | Reserved (`0`) |
| `frame_crc32` | `uint32` | IEEE CRC32 over frame payload bytes |

### Validation Rules (Enforced by `verify_nga1` and future P4 C++ reader)
1. Exact magic `NGA1`, `version == 1`, `header_crc32` matches.
2. `1 <= frame_count <= 2048`, even `canvas_w/h` in `[2, 466]`.
3. Every frame rect is even-aligned, non-empty, and fits strictly inside `canvas_w × canvas_h`.
4. `stride == rect_w * 2`, `data_length == rect_w * rect_h * 3` (checked with overflow safety).
5. `data_offset >= index_end` and `data_offset + data_length <= file_size`; no overlapping frames.
6. Every frame's IEEE CRC32 matches payload bytes.

## 5. Legacy `.dbs` v3 Compatibility
- `media_asset` is 32 bytes null-terminated (max 31 chars), `bg_media_asset` is 40 bytes (max 39 chars).
- Staging V2 paths use short names: `sprites/nemo_v2/p001.bin` (24 chars — fits cleanly inside 31-char limit!).
- Staging clip packs live under `media/clips/nemo_v2/<clip_id>.nga`, completely isolated from `library50*`.
- Manifest v2 sets `"firmware_clip_reader_ready": false` until P4 reader verification completes.
