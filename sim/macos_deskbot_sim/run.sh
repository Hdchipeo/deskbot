#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${SCRIPT_DIR}/build"

cmake -S "${SCRIPT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "${BUILD_DIR}" -j"$(sysctl -n hw.ncpu)"
if [[ "$(uname -s)" == "Darwin" ]]; then
    exec "${BUILD_DIR}/Deskbot Studio.app/Contents/MacOS/deskbot_sim" "$@"
fi
exec "${BUILD_DIR}/deskbot_sim" "$@"
