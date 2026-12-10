#!/usr/bin/env bash
# Launches BOTH the macOS LVGL 9.5 Round Display Studio AND the MuJoCo 3D DeskBot-2 viewer
# linked live at 50 Hz over localhost UDP 19876.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

cmake -S "${SCRIPT_DIR}/macos_deskbot_sim" -B "${SCRIPT_DIR}/macos_deskbot_sim/build" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "${SCRIPT_DIR}/macos_deskbot_sim/build" -j"$(sysctl -n hw.ncpu)"

"${SCRIPT_DIR}/macos_deskbot_sim/build/deskbot_sim" &
SIM_PID=$!
trap 'kill ${SIM_PID} 2>/dev/null || true' EXIT

"${SCRIPT_DIR}/mujoco_sim/run_mujoco.sh"
