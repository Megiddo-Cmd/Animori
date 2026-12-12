#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "$0")/.." && pwd)"
ENGINE="$ROOT/engine/tilefinch"
if [[ -z "${PSPDEV:-}" || ! -f "$PSPDEV/psp/share/pspdev.cmake" ]]; then
  echo "Set PSPDEV to an installed PSPDEV toolchain (expected psp/share/pspdev.cmake)." >&2
  exit 2
fi

"$ROOT/scripts/apply-tilefinch-patch.sh"
cd "$ENGINE"
./scripts/fetch-psp-transport-deps.sh
cmake --preset psp -DPSP_BROWSER_ENABLE_PSP_VOICE=OFF \
  -DPSP_BROWSER_ENABLE_WEB_FONTS=OFF -DPSP_BROWSER_ENABLE_GIF=OFF
cmake --build build-preset-psp --parallel "${JOBS:-2}" \
  --target psp-browser-script tilefinch-psp-install-tree

BUILD_ID="${GITHUB_SHA:-$(git -C "$ROOT" rev-parse --short HEAD)}"
OUT="$ROOT/build/Animori"
rm -rf "$OUT"
mkdir -p "$OUT"
cp -a "$ENGINE/build-preset-psp/tilefinch-install/Tilefinch/." "$OUT/"
cp "$ROOT/README.md" "$OUT/README.txt"
mkdir -p "$ROOT/build"
python3 - "$ROOT/build/Animori-PSP-${BUILD_ID}.zip" "$OUT" <<'PY'
from pathlib import Path
import sys
import zipfile

archive = Path(sys.argv[1])
directory = Path(sys.argv[2])
with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
    zf.write(directory, directory.name)
    for path in sorted(directory.rglob("*")):
        zf.write(path, path.relative_to(directory.parent))
PY
printf 'PSP install tree: %s\n' "$OUT"
printf 'ZIP package: %s\n' "$ROOT/build/Animori-PSP-${BUILD_ID}.zip"
