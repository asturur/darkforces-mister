#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
export ZIG=${ZIG:-"$PWD/.tools/ziglang/zig"}
export ZIG_GLOBAL_CACHE_DIR="$PWD/build/zig-cache"
cmake -S TheForceEngine -B build/game -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/port/armhf.cmake" \
    -DPINEDRA_SDK="$PWD/.tools/pinedra-sdk-$SDK_VERSION" \
    -DENABLE_SYSMIDI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build/game --target tfe -j "${JOBS:-6}" "$@"
