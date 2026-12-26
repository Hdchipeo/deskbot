#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
SCENE_NAME="${1:-eureka_idea__v1}"
if [[ ! "${SCENE_NAME}" =~ ^[a-z_0-9]{1,31}$ ]]; then
    echo 'Expected a canonical library50 scene ID.' >&2; exit 2
fi
cmake -S "${ROOT_DIR}/sim/macos_deskbot_sim" -B "${ROOT_DIR}/sim/macos_deskbot_sim/build" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "${ROOT_DIR}/sim/macos_deskbot_sim/build" --target deskbot_sim --parallel
TASK_SD_DIR="$(mktemp -d "${TMPDIR:-/tmp/}deskbot-voice-review.XXXXXX")"
trap 'rm -rf "${TASK_SD_DIR}"' EXIT
SCENE_PATH="$(python3 - "${ROOT_DIR}" "${TASK_SD_DIR}" "${SCENE_NAME}" <<'PY'
import json,shutil,sys
from pathlib import Path
root,dest,name=Path(sys.argv[1]),Path(sys.argv[2]),sys.argv[3]
bundle=root/'scenarios/dist/library50_voice_v5'
catalog=json.loads((root/'scenarios/catalog.library50.json').read_text())
assert (bundle/'config/rig-registry.txt').read_text().strip()==f"{catalog['rig_registry_version']} {catalog['rig_registry_sha256']}", 'Rebuild the matching voice bundle first'
found=list((bundle/'scenarios').rglob(name+'.dbs'));assert len(found)==1,'Canonical scene not found'
shutil.copytree(bundle,dest/'library50_voice_v5')
print(found[0].relative_to(bundle).as_posix())
PY
)"
"${ROOT_DIR}/sim/macos_deskbot_sim/build/Deskbot Studio.app/Contents/MacOS/deskbot_sim" \
    --sd-root "${TASK_SD_DIR}/library50_voice_v5" --play-sd "${SCENE_PATH}"
