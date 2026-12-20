#!/bin/bash
# Keep the nested checkout's index and branch intact.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
git -C TheForceEngine merge-base --is-ancestor "$TFE_REV" HEAD || { echo "Unexpected engine base" >&2; exit 1; }
if [[ $# -gt 1 || ( $# == 1 && $1 != --check ) ]]; then
    echo "Usage: bash scripts/export-tfe.sh [--check]" >&2
    exit 2
fi
mkdir -p build patches
tmp=$(mktemp -d "$PWD/build/export.XXXXXX")
trap 'rm -f "$tmp/index" "$tmp/engine.patch"; rmdir "$tmp"' EXIT
export GIT_INDEX_FILE="$tmp/index"
patch="$PWD/patches/theforceengine.patch"
engine_git() { git -C TheForceEngine "$@"; }
engine_git read-tree "$TFE_REV"
if [[ ${1:-} == --check ]]; then
    engine_git apply --cached "$patch"
    expected=$(engine_git write-tree)
    engine_git add -A -- CMakeLists.txt TheForceEngine LICENSE
    engine_git diff --cached --name-status --exit-code "$expected" -- CMakeLists.txt TheForceEngine LICENSE
    echo "Engine matches pinned source plus patch"
else
    engine_git add -A -- CMakeLists.txt TheForceEngine LICENSE
    engine_git diff --cached --check "$TFE_REV"
    engine_git diff --cached --no-renames --no-color --no-ext-diff --full-index --binary "$TFE_REV" > "$tmp/engine.patch"
    test -s "$tmp/engine.patch"
    mv "$tmp/engine.patch" "$patch"
    engine_git diff --cached --stat "$TFE_REV"
fi
