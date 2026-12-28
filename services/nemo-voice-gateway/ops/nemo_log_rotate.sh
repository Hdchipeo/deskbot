#!/usr/bin/env bash
# Copytruncate log rotation for launchd-managed Nemo Direct Production v1.0 logs.
# Safe for open file descriptors; caps each log at 10 MiB with 5 gzipped generations.
set -euo pipefail

MAX_BYTES="${NEMO_LOG_MAX_BYTES:-10485760}"
KEEP_GENS="${NEMO_LOG_KEEP_GENS:-5}"
LOG_DIR="${NEMO_LOG_DIR:-$HOME/Library/Logs}"

rotate_one() {
  local f="$1"
  [[ -f "$f" ]] || return 0
  local sz
  sz="$(stat -f%z "$f" 2>/dev/null || stat -c%s "$f")"
  if (( sz < MAX_BYTES )); then
    return 0
  fi
  local i
  for (( i = KEEP_GENS - 1; i >= 1; i-- )); do
    if [[ -f "${f}.${i}.gz" ]]; then
      mv -f "${f}.${i}.gz" "${f}.$((i + 1)).gz"
    fi
  done
  gzip -c "$f" > "${f}.1.gz"
  : > "$f"
  echo "rotated ${f} (${sz} bytes -> ${f}.1.gz)"
}

rotate_one "${LOG_DIR}/nemo-direct-proxy.log"
rotate_one "${LOG_DIR}/nemo-direct-proxy.err.log"
rotate_one "${LOG_DIR}/nemo-direct-ddns.log"
rotate_one "${LOG_DIR}/nemo-direct-tls-renew.log"
rotate_one "${LOG_DIR}/nemo-direct-health.jsonl"
rotate_one "${LOG_DIR}/nemo-voice-gateway.err.log"
rotate_one "${LOG_DIR}/nemo-voice-gateway.out.log"
