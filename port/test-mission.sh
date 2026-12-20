#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
sdk=$PWD/.tools/pinedra-sdk-$SDK_VERSION
out=$(mktemp -d "$PWD/build/mission.XXXXXX")
echo "$out"
unzip -q build/darkforces-mister.zip -d "$out"
mkdir -p "$out/darkforces/game-data"
cmp "$out/darkforces/darkforces-mister" build/game/darkforces-mister
export ZIG_GLOBAL_CACHE_DIR="$PWD/build/zig-cache"
"${ZIG:-$PWD/.tools/ziglang/zig}" cc -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a9 \
    -shared -fPIC -O2 -I"$sdk/include/SDL2" port/test-mission.c "$sdk/lib/libSDL2.so" -ldl -o "$out/check.so"
for profile in hdmi crt; do
    case "$profile" in
        hdmi) mode=800x600 ;;
        crt) mode=640x480 ;;
    esac
    mkdir "$out/$profile"
    docker run --rm --ulimit core=0 --platform linux/arm/v7 --network none --tmpfs /tmp \
        -v "$out/darkforces:/app:ro" -v "${DF_DATA_DIR:-$PWD/game-data}:/app/game-data:ro" \
        -v "$out/check.so:/check.so:ro" -v "$out/$profile:/out" -w /app \
        -e TFE_DATA_HOME=/tmp/user -e SDL_VIDEODRIVER=dummy -e SDL_AUDIODRIVER=dummy \
        debian:bullseye-slim sh -ec '
        ./"$1.sh" --validate-data
        export LD_LIBRARY_PATH=/app/lib PND_MODE="$2"
        timeout -k 2 45 env LD_PRELOAD=/check.so ./darkforces-mister -c0 -lsecbase -skip_load_delay \
            > /out/run.log 2>&1 || { tail -30 /out/run.log; exit 1; }
        grep "Pinedra SDL2: software $2" /out/run.log
        grep "Setting up level .*SECBASE" /out/run.log
        grep "Pinedra] Classic Float 640x400" /out/run.log
        grep "Pinedra] Classic Fixed 320x200" /out/run.log
        grep "Corridor movement" /out/run.log
        test "$(grep -c "Corridor movement" /out/run.log)" = 2
        grep "Game Loop Ended" /out/run.log
        if grep -E "Critical|Error :" /out/run.log; then exit 1; fi
        for frame in start walk float float-walk fixed-again; do
            test -s "/out/$frame.bmp"
        done
        ' sh "$profile" "$mode"
done
