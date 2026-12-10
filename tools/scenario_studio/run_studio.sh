#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORT="${STUDIO_PORT:-19880}"
NO_OPEN=0
for arg in "$@"; do
    if [ "$arg" = "--no-open" ]; then
        NO_OPEN=1
    fi
done

if [ "$NO_OPEN" -eq 0 ] && command -v open >/dev/null 2>&1; then
    (sleep 0.7 && open "http://127.0.0.1:${PORT}") &
fi

exec python3 "${SCRIPT_DIR}/server.py" --port "${PORT}"
