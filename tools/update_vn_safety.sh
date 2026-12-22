#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
PBF_PATH="/tmp/vietnam-latest.osm.pbf"
BIN_TOOL="/tmp/extract_vn_safety"
OUT_DIR="$ROOT_DIR/ios/HUDNavigator/Resources"
OUT_FILE="$OUT_DIR/vn_safety.bin"
URL="https://download.geofabrik.de/asia/vietnam-latest.osm.pbf"

FORCE=0
if [[ "${1:-}" == "--force" ]]; then
  FORCE=1
fi

mkdir -p "$OUT_DIR"

NEED_DOWNLOAD=1
if [[ $FORCE -eq 0 && -f "$PBF_PATH" ]]; then
  NOW=$(date +%s)
  MTIME=$(stat -f %m "$PBF_PATH" 2>/dev/null || stat -c %Y "$PBF_PATH")
  AGE=$((NOW - MTIME))
  if (( AGE < 86400 )); then
    echo "Reusing cached $PBF_PATH (${AGE}s old)"
    NEED_DOWNLOAD=0
  fi
fi

if [[ $NEED_DOWNLOAD -eq 1 ]]; then
  echo "Downloading $URL ..."
  curl -fL --retry 3 --retry-delay 2 -A "HUDConnect/0.1" -o "${PBF_PATH}.part" "$URL"
  mv "${PBF_PATH}.part" "$PBF_PATH"
fi

echo "Compiling tools/extract_vn_safety.cpp ..."
clang++ -O3 -std=c++17 "$ROOT_DIR/tools/extract_vn_safety.cpp" -lz -o "$BIN_TOOL"

echo "Extracting offline Vietnam safety dataset ..."
"$BIN_TOOL" "$PBF_PATH" "$OUT_FILE"

ls -lh "$OUT_FILE"
