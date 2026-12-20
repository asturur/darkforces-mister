#!/bin/sh
set -eu
cd "$(dirname "$0")"
export LD_LIBRARY_PATH="$PWD/lib"
export TFE_DATA_HOME="${TFE_DATA_HOME:-$PWD/user}"
export PND_240P=0 PND_SPLASH=0
# Keep the high-priority SDL mixer off the game and GL submission core.
export PND_AUDIO_CORE="${PND_AUDIO_CORE:-1}" PND_DRIVER_CORE="${PND_DRIVER_CORE:-0}"
unset PND_SCAN_HZ PND_VRR PND_HZ PND_VSYNC
case "${0##*/}" in
    hdmi.sh) export PND_MODE=800x600 ;;
    crt.sh) export PND_MODE=640x480 ;;
    *) exit 2 ;;
esac
if [ "${1:-}" = --validate-data ]; then
    for file in DARK.GOB SOUNDS.GOB TEXTURES.GOB SPRITES.GOB; do
        if [ ! -s "game-data/$file" ]; then
            echo "Missing $PWD/game-data/$file" >&2
            exit 1
        fi
    done
    test -d game-data/LFD || { echo "Missing $PWD/game-data/LFD" >&2; exit 1; }
    exit 0
fi
mkdir -p "$TFE_DATA_HOME"
if [ "${1:-}" = --check ]; then
    export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy TFE_SMOKE_TEST=1 LD_BIND_NOW=1
    exec ./darkforces-mister
fi
./"${0##*/}" --validate-data
exec ./darkforces-mister "$@"
