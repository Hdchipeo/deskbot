#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUNDLE_DIR="${ROOT_DIR}/scenarios/dist/neon_candidate"
SCENE_NAME="${1:-neon_cafe_preview}"
if [[ ! "${SCENE_NAME}" =~ ^[a-zA-Z0-9_]{1,31}$ ]]; then
    echo "Expected a preview scenario name (letters, digits, underscores; max 31)." >&2
    exit 2
fi
if [[ ! -f "${BUNDLE_DIR}/deskbot.json" ]]; then
    python3 "${ROOT_DIR}/tools/asset_pipeline/fetch_graphics_sources.py"
    (cd "${ROOT_DIR}/tools/asset_pipeline" && uv run python -m deskbot_assets.graphics_preview)
fi
"${ROOT_DIR}/tools/asset_pipeline/build_sd_pack.sh" verify-bundle --bundle-dir "${BUNDLE_DIR}"
exec "${ROOT_DIR}/sim/macos_deskbot_sim/run.sh" --sd-root "${BUNDLE_DIR}" --play-sd "scenarios/custom/${SCENE_NAME}.dbs"
