#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
export ZIG=${ZIG:-"$PWD/.tools/ziglang/zig"}
export ZIG_GLOBAL_CACHE_DIR="$PWD/build/zig-cache"
out=build/game
probe=OFF
gpu3d=OFF
if [[ ${TFE_GPU_3D:-0} == 1 ]]; then
    [[ ${TFE_GPU_PROBE:-0} != 1 ]] || { echo "Choose one GPU build" >&2; exit 2; }
    out=build/gpu-3d
    gpu3d=ON
fi
if [[ ${TFE_GPU_PROBE:-0} == 1 ]]; then
    out=build/gpu-probe
    probe=ON
fi
cmake -S TheForceEngine -B "$out" -G Ninja -DTFE_GPU_3D="$gpu3d" -DTFE_GPU_PROBE="$probe" -DTFE_PINEDRA_PROFILE="${TFE_PINEDRA_PROFILE:-OFF}" \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/port/armhf.cmake" \
    -DPINEDRA_SDK="$PWD/.tools/pinedra-sdk-$SDK_VERSION" -DTFE_PINEDRA_PORT="$PWD/port" \
    -DENABLE_SYSMIDI=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build "$out" --target tfe -j "${JOBS:-6}" "$@"
