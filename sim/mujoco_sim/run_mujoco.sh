#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# Always update the native MotionEngine before verification or the viewer loads it.
# CMake rebuilds changed sources incrementally; set -e stops launch on build failure.
cmake -S "${SCRIPT_DIR}/../macos_deskbot_sim" -B "${SCRIPT_DIR}/../macos_deskbot_sim/build" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "${SCRIPT_DIR}/../macos_deskbot_sim/build" --target deskbot_motion_c --parallel

# On macOS, MuJoCo's interactive passive viewer requires mjpython for the Cocoa main thread.
# Export the backing uv CPython lib directory so mjpython.app resolves @rpath/libpython3.12.dylib cleanly.
if [[ "${1:-}" == "--verify" ]]; then
    exec "${SCRIPT_DIR}/.venv/bin/python" "${SCRIPT_DIR}/run_mujoco_sim.py" "$@"
else
    PY_LIBDIR="$("${SCRIPT_DIR}/.venv/bin/python" -c "import sysconfig; print(sysconfig.get_config_var('LIBDIR') or '')")"
    if [ -n "${PY_LIBDIR}" ]; then
        export DYLD_FALLBACK_LIBRARY_PATH="${PY_LIBDIR}:${DYLD_FALLBACK_LIBRARY_PATH:-}"
    fi
    exec "${SCRIPT_DIR}/.venv/bin/mjpython" "${SCRIPT_DIR}/run_mujoco_sim.py" "$@"
fi
