# Nemo Graphics V2 — Asset Provenance & Licensing

## Policy
- All master SVG artwork, motion JSON specs, design tokens, and compiled staging assets under `assets/graphics/v2/` are **original Nemo creations** (`provenance: "original_nemo"`).
- **Zero proprietary rips:** No sprites, frames, SVG paths, textures, or audio cues are copied or derived from LivingAI EMO or any other commercial robot. Public demonstrations may only inform general acting principles (anticipation, overshoot, settle, prop interaction).
- **Zero unlicensed third-party marks or fonts:** Master SVGs use pure vector geometry and inline gradients only (`<path>`, `<circle>`, `<ellipse>`, `<rect>`, `<g>`, `<linearGradient>`, `<radialGradient>`). No `<text>`, no system fonts, no external URLs, no `<image>`, and no `<script>` elements are permitted.
- **Offline deterministic rendering:** All rasterization runs offline via `resvg-py` (`skip_system_fonts=True`) or pinned local Blender scenes; no remote asset fetches happen during compilation.

## Legacy Reference Mapping
- `legacy_aliases` in `catalog.json` map V2 IDs (`p001`–`p100`) to existing repo identifiers in `tools/asset_pipeline/deskbot_assets/media_designer.py` (`SPRITE_MOTIFS`), `components/deskbot_scenarios/include/deskbot_scenario_types.h` (`IconType`), and `components/deskbot_scenarios/include/deskbot_pixel_sprites.h` (`PixelSpriteId`).
- Existing `assets/graphics/neon/source/` (Lucide MIT icons, see `assets/graphics/licenses/LUCIDE-LICENSE.txt`) remain untouched for legacy A/B comparisons and backward compatibility.

## Tool Licenses
- `resvg` / `resvg-py`: MIT / Apache-2.0
- `Pillow`, `NumPy`, `svg-path`: permissive open-source licenses pinned via `tools/asset_pipeline/uv.lock`
- `FFmpeg`: preview-only host tool (not linked into firmware)
