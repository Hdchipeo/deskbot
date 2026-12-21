#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUNDLE_DIR="${ROOT_DIR}/scenarios/dist/library50_voice_v5"
SCENE_NAME="${1:-act_breakfast}"
if [[ ! "${SCENE_NAME}" =~ ^[a-z_0-9]{1,31}$ ]]; then
    echo "Expected a library50 scene ID." >&2
    exit 2
fi
if [[ ! -f "${BUNDLE_DIR}/deskbot.json" ]]; then
    (cd "${ROOT_DIR}/tools/asset_pipeline" && uv run python -m deskbot_assets.library50 --base "${ROOT_DIR}/scenarios/dist/library50" --out-dir "${BUNDLE_DIR}")
fi
SCENE_PATH="$(python3 - "${BUNDLE_DIR}" "${SCENE_NAME}" <<'PY'
from pathlib import Path
import sys
root=Path(sys.argv[1]);matches=list((root/'scenarios').rglob(sys.argv[2]+'.dbs'))
if len(matches)!=1:raise SystemExit('Performance not found')
print(matches[0].relative_to(root).as_posix())
PY
)"
exec "${ROOT_DIR}/sim/macos_deskbot_sim/run.sh" --sd-root "${BUNDLE_DIR}" --play-sd "${SCENE_PATH}"
