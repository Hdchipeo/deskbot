#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CLOUD_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
APP_DIR="$(cd "${CLOUD_DIR}/../../app/nemo_app" && pwd)"
WEB_MOUNT="/app/"
case "${1:-}" in
  "") ;;
  --db001-beta) WEB_MOUNT="/app/db001-beta/" ;;
  *) printf 'Usage: %s [--db001-beta]\n' "$0" >&2; exit 2 ;;
esac
OUT_DIR="${CLOUD_DIR}/public${WEB_MOUNT%/}"

echo "Building Deskbot Nemo Web App (base-href ${WEB_MOUNT})..."
(
  cd "${APP_DIR}"
  flutter build web --release --base-href "${WEB_MOUNT}" \
    --dart-define="NEMO_WEB_MOUNT=${WEB_MOUNT}"
)

echo "Syncing build/web -> ${OUT_DIR}..."
rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}"
cp -R "${APP_DIR}/build/web/." "${OUT_DIR}/"
echo "Done: ${OUT_DIR} ($(du -sh "${OUT_DIR}" | awk '{print $1}'))"
