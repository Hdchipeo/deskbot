#!/usr/bin/env bash
set -euo pipefail

# Turnkey P2 LAN bench server for DB-001 on Mac mini M4.
# Foreground only (Ctrl+C to stop). Default provider is mock; pass --provider gemini after P1 PASS.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GW_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
VENV_PY="${GW_DIR}/.venv/bin/python"
CONFIG_ENV="${HOME}/.config/nemo-voice-gateway/env"

PROVIDER="mock"
DEVICE_ID="DB-001"
PORT="${NEMO_PORT:-8080}"
LANGUAGE="${NEMO_LANGUAGE:-vi-VN}"
MODEL="${NEMO_GEMINI_MODEL:-gemini-live-1}"
VOICE="${NEMO_GEMINI_VOICE:-}"
SHOW_TOKEN_IN_RPC=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --provider) PROVIDER="$2"; shift 2 ;;
        --device-id) DEVICE_ID="$2"; shift 2 ;;
        --port) PORT="$2"; shift 2 ;;
        --language) LANGUAGE="$2"; shift 2 ;;
        --model) MODEL="$2"; shift 2 ;;
        --voice) VOICE="$2"; shift 2 ;;
        --print-rpc-with-token) SHOW_TOKEN_IN_RPC=1; shift ;;
        -h|--help)
            cat <<'EOF'
Usage: ./scripts/mac_p2_lan_bench.sh [options]
  --provider mock|gemini   Default: mock
  --device-id <id>         Allowlisted robot ID (default: DB-001)
  --port <port>            Listen port (default: 8080)
  --language <code>        Default: vi-VN
  --model <name>           Default: gemini-live-1
  --voice <name>           Optional prebuilt Gemini voice name
  --print-rpc-with-token   Include raw NEMO_TOKEN in printed RPC JSON (default masks it)
EOF
            exit 0
            ;;
        *) echo "ERROR: Unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [[ "${PROVIDER}" != "mock" && "${PROVIDER}" != "gemini" ]]; then
    echo "ERROR: --provider must be mock or gemini" >&2
    exit 2
fi

if [[ ! -x "${VENV_PY}" ]]; then
    echo "ERROR: Virtualenv missing. Run ./scripts/mac_setup.sh first." >&2
    exit 1
fi

if [[ -f "${CONFIG_ENV}" ]]; then
    # shellcheck disable=SC1090
    source "${CONFIG_ENV}"
elif [[ -f "${GW_DIR}/.env" ]]; then
    # shellcheck disable=SC1090
    source "${GW_DIR}/.env"
else
    echo "ERROR: NEMO_TOKEN env file not found. Run ./scripts/mac_setup.sh first." >&2
    exit 1
fi

if [[ -f /opt/homebrew/opt/opus/lib/libopus.dylib ]]; then
    export OPUS_LIB="${OPUS_LIB:-/opt/homebrew/opt/opus/lib/libopus.dylib}"
fi

KEY_PROMPTED=0
if [[ "${PROVIDER}" == "gemini" ]]; then
    if [[ -z "${GEMINI_API_KEY:-}" ]]; then
        printf 'Enter GEMINI_API_KEY (hidden, kept in memory only): '
        read -rs GEMINI_API_KEY
        printf '\n'
        KEY_PROMPTED=1
    fi
    if [[ -z "${GEMINI_API_KEY}" ]]; then
        echo "ERROR: GEMINI_API_KEY is required for --provider gemini" >&2
        exit 1
    fi
    export GEMINI_API_KEY
    export NEMO_LIVE_CONFIRM=YES
else
    unset NEMO_LIVE_CONFIRM
fi

cleanup() {
    if [[ "${KEY_PROMPTED}" -eq 1 ]]; then
        unset GEMINI_API_KEY
    fi
    unset NEMO_LIVE_CONFIRM
}
trap cleanup EXIT

MAC_IP="<MAC_LAN_IP>"
if command -v ipconfig >/dev/null 2>&1; then
    DETECTED="$(ipconfig getifaddr en0 2>/dev/null || ipconfig getifaddr en1 2>/dev/null || true)"
    if [[ -n "${DETECTED}" ]]; then
        MAC_IP="${DETECTED}"
    fi
fi

RPC_TOKEN="<NEMO_TOKEN_FROM_${CONFIG_ENV}>"
if [[ "${SHOW_TOKEN_IN_RPC}" -eq 1 ]]; then
    RPC_TOKEN="${NEMO_TOKEN}"
fi

echo "==> Starting LAN bench Gateway (provider=${PROVIDER}, allowlist=${DEVICE_ID}, port=${PORT})"
echo "    Reminder: disconnect/turn off servo power during initial DB-001 bench tests."
echo ""
echo "Cloud RPC to enable Nemo Voice Gateway on ${DEVICE_ID}:"
cat <<EOF
{"type":"rpc","cmd":"voice_gateway_config","params":{"action":"set","mode":"nemo_pilot","url":"ws://${MAC_IP}:${PORT}/voice","token":"${RPC_TOKEN}","protocol_version":2,"fallback_to_xiaozhi":true,"hello_timeout_ms":3000,"cooldown_sec":30}}
EOF
echo ""
echo "Cloud RPC to rollback immediately to XiaoZhi:"
echo '{"type":"rpc","cmd":"voice_gateway_config","params":{"action":"reset"}}'
echo ""
echo "Press Ctrl+C to stop (DB-001 will auto-fallback to XiaoZhi when Gateway stops)."
echo ""

export NEMO_PROVIDER="${PROVIDER}"
export NEMO_HOST="0.0.0.0"
export NEMO_PORT="${PORT}"
export NEMO_DEVICE_ALLOWLIST="${DEVICE_ID}"
export NEMO_LANGUAGE="${LANGUAGE}"
export NEMO_GEMINI_MODEL="${MODEL}"
export NEMO_GEMINI_VOICE="${VOICE}"
export PYTHONPATH="${GW_DIR}"

exec "${VENV_PY}" -m nemo_gateway.server
