#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd -- "$(dirname -- "$0")/.." && pwd)"
ENGINE="$ROOT/engine/tilefinch"
PATCH="$ROOT/patches/tilefinch/animori.patch"
if [[ ! -d "$ENGINE/.git" && ! -f "$ENGINE/.git" ]]; then
  echo "Tilefinch submodule is missing; clone with --recurse-submodules or run git submodule update --init." >&2
  exit 2
fi
if git -C "$ENGINE" apply --unidiff-zero --reverse --check "$PATCH" >/dev/null 2>&1; then
  echo "Animori Tilefinch patch is already applied."
  exit 0
fi
git -C "$ENGINE" apply --unidiff-zero --check "$PATCH"
git -C "$ENGINE" apply --unidiff-zero "$PATCH"
echo "Applied Animori Tilefinch patch."
