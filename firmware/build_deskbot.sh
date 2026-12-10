#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IDF_DIR="${IDF_V6_PATH:-$HOME/esp/esp-idf-v6.0.2}"
FW_DIR="${SCRIPT_DIR}/xiaozhi-esp32"

if [ ! -f "${IDF_DIR}/export.sh" ]; then
    echo "ERROR: Isolated ESP-IDF v6.0.2 not found at ${IDF_DIR}" >&2
    exit 1
fi

# Sanitize any active ESP-IDF 5.x environment from user shell before loading isolated v6.0.2
unset IDF_PATH IDF_PYTHON_ENV_PATH VIRTUAL_ENV OPENOCD_SCRIPTS
export PATH="/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:${PATH}"

# shellcheck disable=SC1090
source "${IDF_DIR}/export.sh"

cd "${FW_DIR}"
export SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.esp32s3;../sdkconfig.defaults.deskbot"

if [ ! -f sdkconfig ] || [ ../sdkconfig.defaults.deskbot -nt sdkconfig ] || ! grep -q "CONFIG_BOARD_TYPE_WAVESHARE_ESP32_S3_TOUCH_AMOLED_1_75_DESKBOT=y" sdkconfig; then
    rm -f sdkconfig
    idf.py -D IDF_TARGET=esp32s3 reconfigure
fi

idf.py "$@"
