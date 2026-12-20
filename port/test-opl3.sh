#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
src=TheForceEngine/TheForceEngine/TFE_Audio/MidiSynth
mkdir -p build
out=$(mktemp -d build/opl3.XXXXXX)
check_path() {
    local name=$1
    shift
    "${CC:-cc}" -O3 -fwrapv -fno-strict-aliasing "$@" -I"$src" \
        port/test-opl3.c "$src/opl3.c" -lm -o "$out/$name"
    "$out/$name" > "$out/$name.pcm"
}
check_path stock
check_path pinedra -DTFE_PINEDRA
test -s "$out/stock.pcm"
cmp "$out/stock.pcm" "$out/pinedra.pcm"
echo "OPL3 samples match at 44.1 and 48 kHz ($out)"
"${CXX:-c++}" -std=c++14 -O2 port/test-pinedra-audio.cpp -o "$out/effects"
"$out/effects"
