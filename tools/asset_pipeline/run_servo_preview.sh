#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SCENE_NAME="${1:-mus_edm_rave__v1}"
if [[ ! "${SCENE_NAME}" =~ ^[a-z_0-9]{1,31}$ ]]; then
    echo 'Expected a canonical library50 scene ID.' >&2; exit 2
fi
cmake --build "${ROOT_DIR}/sim/macos_deskbot_sim/build" --target deskbot_sim --parallel
TASK_SD_DIR="$(mktemp -d "${TMPDIR:-/tmp/}deskbot-servo-review.XXXXXX")"
trap 'rm -rf "${TASK_SD_DIR}"' EXIT
SCENE_PATH="$(python3 - "${ROOT_DIR}" "${TASK_SD_DIR}" "${SCENE_NAME}" <<'PY'
import json,shutil,sys
from pathlib import Path
root,dest,name=Path(sys.argv[1]),Path(sys.argv[2]),sys.argv[3]
catalog=json.loads((root/'scenarios/catalog.library50.json').read_text());bundle=root/'scenarios/dist'/('library50_voice_v5' if catalog['rig_registry_version']>=5 else 'library50')
assert (bundle/'config/rig-registry.txt').read_text().strip()==f"{catalog['rig_registry_version']} {catalog['rig_registry_sha256']}", 'Rebuild the matching bundle first'
found=list((bundle/'scenarios').rglob(name+'.dbs'));assert len(found)==1,'Canonical scene not found'
shutil.copytree(bundle,dest/'library50')
print(found[0].relative_to(bundle).as_posix())
PY
)"
# A private mirror avoids Documents read stalls when launched as a macOS app.
"${ROOT_DIR}/sim/macos_deskbot_sim/build/Deskbot Studio.app/Contents/MacOS/deskbot_sim" \
    --sd-root "${TASK_SD_DIR}/library50" --play-sd "${SCENE_PATH}"
