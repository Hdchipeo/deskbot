#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CLOUD_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
APP_DIR="$(cd "${CLOUD_DIR}/../../app/nemo_app" && pwd)"
OUT_DIR="${CLOUD_DIR}/public/app"

echo "Building Deskbot Nemo Web App (base-href /app/)..."
(
  cd "${APP_DIR}"
  flutter build web --release --base-href /app/
)

echo "Syncing build/web -> cloud/deskbot-cloud/public/app..."
rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}"
cp -R "${APP_DIR}/build/web/." "${OUT_DIR}/"
echo "Done: ${OUT_DIR} ($(du -sh "${OUT_DIR}" | awk '{print $1}'))"
