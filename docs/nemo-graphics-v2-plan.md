# Nemo Graphics V2 — Implementation Plan (Versioned)

**Branch:** `feat/nemo-graphics-v2`
**Base ref:** `origin/feat/nemo-voice-gateway` @ `8d169d75c9d935c65fd12be522c83d16fedc941a`
**Source specs:** `Nemo_Graphics_V2_Master_Implementation_Plan.md`, `Nemo_Asset_Factory_100_Icon_40_Animation_v1.0.md`, `Nemo_Asset_Factory_Catalog_v1.0.json`
**Target hardware:** Waveshare `ESP32-S3-Touch-AMOLED-1.75` (466×466 CO5300, LVGL 9.5.0, 8 MB PSRAM, 16 MB Flash, microSD 8 GB, 2× MG90S pan/tilt)

## Architecture Summary (Hybrid, Non-Breaking)
- Keep existing **SDF eyes + LVGL 9.5 compositor + ScenarioEngine + IdleDirector + Voice Gateway + legacy IDs/aliases**.
- Add host-side **Asset Factory** (`tools/asset_pipeline/deskbot_assets/`): SVG master 256×256 → motion JSON evaluation → `resvg-py` RGBA rasterization → LVGL 9.5 `RGB565A8` static `.bin` and experimental `NGA1` sequential clip pack → QA contact sheets & silent previews.
- Add runtime modules in later phases (P3/P4, behind feature flag `graphics_v2_enabled` default `off`): pose mixer, stateful animation director, prop streaming player with PSRAM fixed ring buffers, atomic staging/rollback.

## Phase & Gate Plan

| Phase | Deliverable | Gate Criteria | Status |
| --- | --- | --- | --- |
| **P0** | Branch, recovery plan, toolchain inventory, host/sim/firmware baseline | Clean isolated worktree, all host/sim tests pass, firmware builds cleanly (no flash) | In progress |
| **P1** | `design_tokens.json`, 5 hero SVGs (`p001`, `p011`, `p021`, `p061`, `p092`), 5 pilot motions, 6 eye storyboards | Contact sheet + A/B legacy + silent previews ready; **STOP at `review_required`** | Pending |
| **P2** | `nemo-assets` compiler, NGA1 packer/verifier, QA & tests, native LVGL `.bin` verification | Unit/fuzz/reproducibility tests pass; real LVGL 9.5 decodes all 5 V2 `.bin` sprites | Pending |
| **P3** | Eye Engine V2 (`EyePoseV2`, pose mixer) & Animation Director | Native tests, ESP sim A/B, 100 switch/cancel tests, firmware build | Gated on P1 art approval |
| **P4** | Native Prop Player & microSD streaming (`NGA1` reader, PSRAM buffers, fallback) | ASan/UBSan fuzz tests, slow/missing/corrupt SD recovery, native LVGL playback | Gated on P2/P3 |
| **P5** | Batch A (20 P0), Batch B (40 P1), Batch C (40 P1), 40 animations | 100 unique approved icons, 40 runtime defs, 20 P0 pilot hardware verified | Gated on P1 art approval |
| **P6** | Scenario Studio, Web Nemo & App Nemo published catalog sync | Staging author/play/stop/rollback, cross-client version gating | Gated on P4/P5 |
| **P7** | Integrated QA, DB-001 canary benchmark & rollout | Hardware FPS/latency/memory/voice/rollback checks + user sign-off | Gated on user approval |

## Key Architectural Decisions & Trade-offs
1. **Use `resvg-py` 0.5.0 as primary headless SVG rasterizer** (`inkscape` is not installed on this Mac mini; `blender` 5.3.1 is available for optional 2.5D hero props in P5). Trade-off: avoids heavy GUI/Inkscape dependency and keeps builds fast and deterministic; requires pure inline SVG with no external refs/system fonts.
2. **Pre-rendered `RGB565A8` `.bin` (static) + experimental `NGA1` (animated clip)** instead of runtime SVG/Lottie/full-screen GIF. Trade-off: trades microSD space (8 GB available; ~48 KiB/frame @ 128px) for predictable CPU and zero heap churn on ESP32-S3.
3. **Hard `review_required` stop after 5 hero concepts** before rendering the remaining 15 P0 or 80 P1 icons. Avoids wasted rework if silhouette, contrast, or color tokens need tuning after A/B review.
4. **Never mutate `feat/nemo-voice-gateway` or existing `library50*` bundles.** All V2 packs stage under isolated directories (`media/sprites/nemo_v2/`, `media/clips/nemo_v2/`).

## Hard Safety & Governance Rules
- No DB-001 flashing without explicit approval and USB/battery/servo electrical isolation check.
- No Cloudflare production deployment, no merging to production, no deleting old SD bundles before verification and user approval.
- Keep `scenarios/dist/`, build trees, keys, MACs, and Flash/NVS dumps out of Git.
