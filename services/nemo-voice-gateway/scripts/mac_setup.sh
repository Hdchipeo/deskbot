#!/usr/bin/env bash
set -euo pipefail

# Turnkey P0 setup for Nemo Voice Gateway on macOS Apple Silicon (Mac mini M4).
# Non-destructive: never overwrites an existing ~/.config/nemo-voice-gateway/env.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GW_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
CONFIG_DIR="${HOME}/.config/nemo-voice-gateway"
ENV_FILE="${CONFIG_DIR}/env"
TEST_PORT="${NEMO_SETUP_PORT:-18765}"

if [[ "$(uname -s)" != "Darwin" ]]; then
    echo "ERROR: This script is intended for macOS (Mac mini M4). Detected: $(uname -s)" >&2
    exit 1
fi

ARCH="$(uname -m)"
echo "==> Host: macOS (${ARCH})"
if [[ "${ARCH}" != "arm64" ]]; then
    echo "WARN: Expected arm64 (Apple Silicon M4), got ${ARCH}." >&2
fi

if ! command -v python3 >/dev/null 2>&1; then
    echo "ERROR: python3 not found. Install Python 3.12+ first (e.g. brew install python@3.12)." >&2
    exit 1
fi

if [[ ! -f /opt/homebrew/opt/opus/lib/libopus.dylib ]] && [[ ! -f /usr/local/opt/opus/lib/libopus.dylib ]]; then
    if command -v brew >/dev/null 2>&1; then
        echo "==> Installing libopus via Homebrew..."
        brew install opus
    else
        echo "ERROR: libopus not found and Homebrew is missing. Install Homebrew and run: brew install opus" >&2
        exit 1
    fi
else
    echo "==> libopus found."
fi

if [[ -f /opt/homebrew/opt/opus/lib/libopus.dylib ]]; then
    export OPUS_LIB="${OPUS_LIB:-/opt/homebrew/opt/opus/lib/libopus.dylib}"
fi

echo "==> Creating isolated virtualenv in ${GW_DIR}/.venv"
if [[ ! -d "${GW_DIR}/.venv" ]]; then
    python3 -m venv "${GW_DIR}/.venv"
fi
VENV_PY="${GW_DIR}/.venv/bin/python"
"${VENV_PY}" -m pip install -q --upgrade pip
"${VENV_PY}" -m pip install -q -r "${GW_DIR}/requirements.txt"

echo "==> Running unit & integration tests (mock only, no API charges)..."
PYTHONPATH="${GW_DIR}" "${VENV_PY}" -m unittest discover -s "${GW_DIR}/tests" -v

umask 077
mkdir -p "${CONFIG_DIR}"
chmod 700 "${CONFIG_DIR}"
if [[ ! -f "${ENV_FILE}" ]]; then
    TOKEN="$("${VENV_PY}" -c 'import secrets; print(secrets.token_urlsafe(32))')"
    cat > "${ENV_FILE}" <<EOF
# Managed outside git. Permissions must stay 600.
export NEMO_TOKEN="${TOKEN}"
export NEMO_LANGUAGE="vi-VN"
export NEMO_GEMINI_MODEL="gemini-live-1"
# Optional voice name:
# export NEMO_GEMINI_VOICE=""
# Optional for launchd production/always-on mode ONLY (never store keys in git):
# export NEMO_PROVIDER="mock"
# export NEMO_HOST="127.0.0.1"
# export NEMO_PORT="8080"
# export NEMO_DEVICE_ALLOWLIST="DB-001"
EOF
    chmod 600 "${ENV_FILE}"
    echo "==> Generated new NEMO_TOKEN in ${ENV_FILE} (chmod 600)."
else
    chmod 600 "${ENV_FILE}"
    echo "==> Keeping existing ${ENV_FILE} (chmod 600 verified)."
fi

# shellcheck disable=SC1090
source "${ENV_FILE}"

echo "==> Running localhost mock smoke test on 127.0.0.1:${TEST_PORT}..."
SMOKE_LOG="$(mktemp)"
SMOKE_WAV="$(mktemp "${TMPDIR:-/tmp}/nemo_mock_XXXXXX.wav")"
NEMO_PROVIDER=mock NEMO_HOST=127.0.0.1 NEMO_PORT="${TEST_PORT}" \
    NEMO_DEVICE_ALLOWLIST=DB-001-sim \
    PYTHONPATH="${GW_DIR}" "${VENV_PY}" -m nemo_gateway.server >"${SMOKE_LOG}" 2>&1 &
SRV_PID=$!

cleanup() {
    kill "${SRV_PID}" 2>/dev/null || true
    wait "${SRV_PID}" 2>/dev/null || true
    rm -f "${SMOKE_LOG}" "${SMOKE_WAV}"
}
trap cleanup EXIT

for _ in $(seq 1 30); do
    if curl -fsS "http://127.0.0.1:${TEST_PORT}/healthz" >/dev/null 2>&1; then
        break
    fi
    sleep 0.1
done

HEALTH="$(curl -fsS "http://127.0.0.1:${TEST_PORT}/healthz")"
echo "healthz: ${HEALTH}"

URL="ws://127.0.0.1:${TEST_PORT}/voice"
PYTHONPATH="${GW_DIR}" "${VENV_PY}" "${GW_DIR}/pilot_client.py" --url "${URL}" --version 1 --output "${SMOKE_WAV}"
PYTHONPATH="${GW_DIR}" "${VENV_PY}" "${GW_DIR}/pilot_client.py" --url "${URL}" --version 2 --mode auto
PYTHONPATH="${GW_DIR}" "${VENV_PY}" "${GW_DIR}/pilot_client.py" --url "${URL}" --version 3 --test-barge-in

echo ""
echo "PASS: Mac mini M4 P0 setup and mock smoke test completed."
echo "Next step (P1 single-turn Gemini Live test):"
echo "  ./scripts/mac_p1_gemini_trial.sh"
