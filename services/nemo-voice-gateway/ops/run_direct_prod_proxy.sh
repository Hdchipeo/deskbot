#!/usr/bin/env bash
# Nemo Direct Gateway Production v1.0 TLS proxy launcher (Mac mini M4).
# DO NOT LOAD into launchd until owner approves exact permanent ingress scope.
set -euo pipefail

PROD_HOST="${NEMO_DIRECT_HOSTNAME:-voice-direct.chotdiy.store}"
DIR_BASE="${NEMO_DIRECT_CONFIG_DIR:-$HOME/.config/nemo-voice-gateway/direct-prod}"
CERT_PATH="${NEMO_PROXY_CERT:-${DIR_BASE}/tls/fullchain.pem}"
KEY_PATH="${NEMO_PROXY_KEY:-${DIR_BASE}/tls/privkey.pem}"
LOCAL_VAL="${NEMO_LOCAL_VALIDATION_CERT:-0}"

if [[ ! -f "$CERT_PATH" || ! -f "$KEY_PATH" ]]; then
  echo "FAIL_CLOSED: TLS cert/key missing (${CERT_PATH})" >&2
  exit 1
fi
if [[ "$LOCAL_VAL" != "1" ]]; then
  SUBJ="$(openssl x509 -in "$CERT_PATH" -noout -subject | sed 's/^subject=//')"
  ISS="$(openssl x509 -in "$CERT_PATH" -noout -issuer | sed 's/^issuer=//')"
  if [[ "$SUBJ" == "$ISS" ]]; then
    echo "FAIL_CLOSED: Refusing self-signed certificate in production mode (${SUBJ})" >&2
    exit 1
  fi
fi

mkdir -p "$DIR_BASE"
echo "$$" > "${DIR_BASE}/tls_proxy.pid"

export NEMO_PROXY_HOST="${NEMO_PROXY_HOST:-192.168.1.7}"
export NEMO_PROXY_PORT="${NEMO_PROXY_PORT:-8444}"
export NEMO_PROXY_UPSTREAM_HOST="${NEMO_PROXY_UPSTREAM_HOST:-127.0.0.1}"
export NEMO_PROXY_UPSTREAM_PORT="${NEMO_PROXY_UPSTREAM_PORT:-8080}"
export NEMO_PROXY_CERT="$CERT_PATH"
export NEMO_PROXY_KEY="$KEY_PATH"
export NEMO_PROXY_ALLOWED_HOSTS="${NEMO_PROXY_ALLOWED_HOSTS:-${PROD_HOST},${PROD_HOST}:8444}"
export NEMO_PROXY_REQUIRE_AUTH="1"
export NEMO_PROXY_ALLOWED_DEVICES="${NEMO_PROXY_ALLOWED_DEVICES:-deskbot-01}"
export NEMO_PROXY_MAX_CONNS="${NEMO_PROXY_MAX_CONNS:-12}"
export NEMO_PROXY_MAX_CONNS_PER_IP="${NEMO_PROXY_MAX_CONNS_PER_IP:-3}"
export NEMO_PROXY_RATE_LIMIT_PER_MIN="${NEMO_PROXY_RATE_LIMIT_PER_MIN:-20}"
export NEMO_PROXY_IDLE_TIMEOUT_S="${NEMO_PROXY_IDLE_TIMEOUT_S:-90}"
export NEMO_PROXY_BIND_RETRY_S="${NEMO_PROXY_BIND_RETRY_S:-30}"
# Production mode runs continuously without pilot expiry file.
unset NEMO_PROXY_EXPIRY_FILE

export PYTHONPATH="/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_direct_prod_v1/services/nemo-voice-gateway"
cd "/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/nemo_direct_prod_v1/services/nemo-voice-gateway"
exec "/Users/dangminhtam/.gemini/antigravity/worktrees/Deskbot-2/feat-nemo-voice-gateway/services/nemo-voice-gateway/.venv/bin/python" -m nemo_gateway.tls_proxy
