#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUNDLE_DIR="${ROOT_DIR}/scenarios/dist/neon_stories_v2"
SCENE_NAME="${1:-story_morning_cafe}"
if [[ ! "${SCENE_NAME}" =~ ^[a-zA-Z0-9_]{1,31}$ ]]; then
    echo "Expected a scenario name: letters, digits, underscores; max 31." >&2
    exit 2
fi
if [[ ! -f "${BUNDLE_DIR}/deskbot.json" ]]; then
    python3 "${ROOT_DIR}/tools/asset_pipeline/fetch_graphics_sources.py"
    if [[ ! -f "${ROOT_DIR}/scenarios/dist/neon_candidate/deskbot.json" ]]; then
        (cd "${ROOT_DIR}/tools/asset_pipeline" && uv run python -m deskbot_assets.graphics_preview)
    fi
    (cd "${ROOT_DIR}/tools/asset_pipeline" && uv run python -m deskbot_assets.story_pack --out-dir "${BUNDLE_DIR}")
fi
SCENE_PATH="$(python3 - "${BUNDLE_DIR}" "${SCENE_NAME}" <<'PY'
from pathlib import Path
import sys
root=Path(sys.argv[1])
matches=list((root/'scenarios').rglob(sys.argv[2]+'.dbs'))
if len(matches)!=1:
    raise SystemExit('Expected exactly one scenario with this name')
print(matches[0].relative_to(root).as_posix())
PY
)"
"${ROOT_DIR}/tools/asset_pipeline/build_sd_pack.sh" verify-bundle --bundle-dir "${BUNDLE_DIR}"
exec "${ROOT_DIR}/sim/macos_deskbot_sim/run.sh" --sd-root "${BUNDLE_DIR}" --play-sd "${SCENE_PATH}"
