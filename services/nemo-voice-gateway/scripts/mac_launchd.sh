#!/usr/bin/env bash
set -euo pipefail

# Manage optional macOS LaunchAgent for Nemo Voice Gateway on Mac mini M4.
# Secrets stay exclusively in ~/.config/nemo-voice-gateway/env (chmod 600),
# never embedded inside the plist file.
# Only install AFTER P1 and P2 bench gates pass.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GW_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
PLIST_TEMPLATE="${GW_DIR}/deploy/mac/com.deskbot.nemo-voice-gateway.plist.template"
LABEL="com.deskbot.nemo-voice-gateway"
AGENT_DIR="${HOME}/Library/LaunchAgents"
PLIST_DEST="${AGENT_DIR}/${LABEL}.plist"
CONFIG_DIR="${HOME}/.config/nemo-voice-gateway"
ENV_FILE="${CONFIG_DIR}/env"
RUNNER="${CONFIG_DIR}/run.sh"
LOG_DIR="${HOME}/Library/Logs"

ACTION="${1:-status}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "ERROR: launchd management requires macOS." >&2
    exit 1
fi

case "${ACTION}" in
    install)
        if [[ ! -x "${GW_DIR}/.venv/bin/python" ]]; then
            echo "ERROR: Virtualenv missing. Run ./scripts/mac_setup.sh first." >&2
            exit 1
        fi
        if [[ ! -f "${ENV_FILE}" ]]; then
            echo "ERROR: ${ENV_FILE} missing. Run ./scripts/mac_setup.sh first." >&2
            exit 1
        fi
        chmod 700 "${CONFIG_DIR}"
        chmod 600 "${ENV_FILE}"
        mkdir -p "${AGENT_DIR}" "${LOG_DIR}"

        cat > "${RUNNER}" <<EOF
#!/usr/bin/env bash
set -euo pipefail
# shellcheck disable=SC1090
source "${ENV_FILE}"
export OPUS_LIB="\${OPUS_LIB:-/opt/homebrew/opt/opus/lib/libopus.dylib}"
export NEMO_PROVIDER="\${NEMO_PROVIDER:-mock}"
export NEMO_HOST="\${NEMO_HOST:-127.0.0.1}"
export NEMO_PORT="\${NEMO_PORT:-8080}"
export PYTHONPATH="${GW_DIR}"
exec "${GW_DIR}/.venv/bin/python" -m nemo_gateway.server
EOF
        chmod 700 "${RUNNER}"

        sed \
            -e "s|__RUNNER_PATH__|${RUNNER}|g" \
            -e "s|__GW_DIR__|${GW_DIR}|g" \
            -e "s|__LOG_DIR__|${LOG_DIR}|g" \
            "${PLIST_TEMPLATE}" > "${PLIST_DEST}"
        chmod 644 "${PLIST_DEST}"

        launchctl bootout "gui/$(id -u)/${LABEL}" 2>/dev/null || true
        launchctl bootstrap "gui/$(id -u)" "${PLIST_DEST}"
        launchctl kickstart -k "gui/$(id -u)/${LABEL}"
        echo "Installed and started ${LABEL}."
        echo "NOTE: Prevent Mac sleep while serving DB-001 (System Settings -> Energy / pmset)."
        echo "Check logs: $0 logs"
        ;;
    uninstall)
        launchctl bootout "gui/$(id -u)/${LABEL}" 2>/dev/null || true
        rm -f "${PLIST_DEST}" "${RUNNER}"
        echo "Uninstalled ${LABEL} (kept ${ENV_FILE} untouched)."
        ;;
    status)
        launchctl print "gui/$(id -u)/${LABEL}" 2>&1 || echo "${LABEL} is not loaded."
        ;;
    logs)
        tail -n 60 "${LOG_DIR}/nemo-voice-gateway.out.log" "${LOG_DIR}/nemo-voice-gateway.err.log" 2>/dev/null || echo "No logs yet."
        ;;
    *)
        echo "Usage: $0 {install|uninstall|status|logs}" >&2
        exit 2
        ;;
esac
