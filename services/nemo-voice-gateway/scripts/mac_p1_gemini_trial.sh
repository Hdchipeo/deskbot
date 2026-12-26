#!/usr/bin/env bash
set -euo pipefail

# Turnkey P1 single-turn live Gemini Live test on Mac mini M4.
# Uses synthetic macOS speech (no mic capture) and cleans up server + temp audio + key env on exit.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GW_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
VENV_PY="${GW_DIR}/.venv/bin/python"
CONFIG_ENV="${HOME}/.config/nemo-voice-gateway/env"

LANGUAGE="${NEMO_LANGUAGE:-vi-VN}"
MODEL="${NEMO_GEMINI_MODEL:-gemini-live-1}"
VOICE="${NEMO_GEMINI_VOICE:-}"
TEXT="Hello Nemo. What can a friendly robot do?"
PORT="${NEMO_P1_PORT:-18766}"
PLAY_AUDIO=1

while [[ $# -gt 0 ]]; do
    case "$1" in
        --language) LANGUAGE="$2"; shift 2 ;;
        --model) MODEL="$2"; shift 2 ;;
        --voice) VOICE="$2"; shift 2 ;;
        --text) TEXT="$2"; shift 2 ;;
        --port) PORT="$2"; shift 2 ;;
        --no-play) PLAY_AUDIO=0; shift ;;
        -h|--help)
            cat <<'EOF'
Usage: ./scripts/mac_p1_gemini_trial.sh [options]
  --language <code>   Default: vi-VN (or NEMO_LANGUAGE)
  --model <name>      Default: gemini-live-1 (or NEMO_GEMINI_MODEL)
  --voice <name>      Optional prebuilt Gemini voice name
  --text "<phrase>"   Synthetic input phrase (macOS `say`)
  --port <port>       Localhost test port (default: 18766)
  --no-play           Skip `afplay` on reply.wav
EOF
            exit 0
            ;;
        *) echo "ERROR: Unknown argument: $1" >&2; exit 2 ;;
    esac
done

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "ERROR: This script requires macOS (say, afconvert, afplay)." >&2
    exit 1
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
if [[ -z "${GEMINI_API_KEY:-}" ]]; then
    printf 'Enter GEMINI_API_KEY (hidden, kept in memory only): '
    read -rs GEMINI_API_KEY
    printf '\n'
    KEY_PROMPTED=1
fi
if [[ -z "${GEMINI_API_KEY}" ]]; then
    echo "ERROR: GEMINI_API_KEY is empty." >&2
    exit 1
fi

TMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/nemo_p1_XXXXXX")"
SRV_LOG="${TMP_DIR}/server.log"
INPUT_AIFF="${TMP_DIR}/pilot.aiff"
INPUT_WAV="${TMP_DIR}/pilot.wav"
REPLY_WAV="${TMP_DIR}/reply.wav"
SRV_PID=""

cleanup() {
    if [[ -n "${SRV_PID}" ]]; then
        kill "${SRV_PID}" 2>/dev/null || true
        wait "${SRV_PID}" 2>/dev/null || true
    fi
    if [[ -f "${SRV_LOG}" ]]; then
        echo "--- Server metrics (secrets excluded) ---"
        cat "${SRV_LOG}"
    fi
    rm -rf "${TMP_DIR}"
    if [[ "${KEY_PROMPTED}" -eq 1 ]]; then
        unset GEMINI_API_KEY
    fi
    unset NEMO_LIVE_CONFIRM
}
trap cleanup EXIT

echo "==> Generating synthetic 16 kHz mono PCM16 input..."
say -o "${INPUT_AIFF}" "${TEXT}"
afconvert -f WAVE -d LEI16@16000 -c 1 "${INPUT_AIFF}" "${INPUT_WAV}"

echo "==> Starting local Gateway (provider=gemini, model=${MODEL}, lang=${LANGUAGE}, port=${PORT})..."
GEMINI_API_KEY="${GEMINI_API_KEY}" \
NEMO_PROVIDER=gemini \
NEMO_LIVE_CONFIRM=YES \
NEMO_GEMINI_MODEL="${MODEL}" \
NEMO_GEMINI_VOICE="${VOICE}" \
NEMO_LANGUAGE="${LANGUAGE}" \
NEMO_HOST=127.0.0.1 \
NEMO_PORT="${PORT}" \
NEMO_DEVICE_ALLOWLIST=DB-001-sim \
PYTHONPATH="${GW_DIR}" "${VENV_PY}" -m nemo_gateway.server >"${SRV_LOG}" 2>&1 &
SRV_PID=$!

for _ in $(seq 1 30); do
    if curl -fsS "http://127.0.0.1:${PORT}/healthz" >/dev/null 2>&1; then
        break
    fi
    sleep 0.1
done

curl -fsS "http://127.0.0.1:${PORT}/healthz" >/dev/null
echo "==> Running single-turn live trial..."
PYTHONPATH="${GW_DIR}" "${VENV_PY}" "${GW_DIR}/pilot_client.py" \
    --url "ws://127.0.0.1:${PORT}/voice" \
    --version 2 \
    --mode manual \
    --input "${INPUT_WAV}" \
    --output "${REPLY_WAV}"

if [[ "${PLAY_AUDIO}" -eq 1 ]] && command -v afplay >/dev/null 2>&1 && [[ -s "${REPLY_WAV}" ]]; then
    echo "==> Playing reply.wav..."
    afplay "${REPLY_WAV}"
fi

echo ""
echo "PASS: P1 live Gemini trial finished. Check Google AI Studio billing/usage before proceeding to P2."
