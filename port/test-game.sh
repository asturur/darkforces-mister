#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
out=$(mktemp -d "$PWD/build/check.XXXXXX")
unzip -q build/darkforces-mister.zip -d "$out"
app=$out/darkforces
cmp "$app/darkforces-mister" build/game/darkforces-mister
cmp "$app/core/PinedraDF.rbf" ".tools/pinedra-sdk-$SDK_VERSION/core/Pinedra SDK.rbf"
test ! -e "$app/game-data"
test ! -e "$out/Scripts"
test -z "$(find "$out" -iname '*.gob' -o -iname '*.lfd')"
test -x "$app/start-game.sh"
for script in "$app/"*.sh; do bash -n "$script"; done
for profile in HDMI CRT; do
    entry="$out/_Other/Dark Forces $profile.mgl"
    grep -qF '<rbf>darkforces/core/PinedraDF</rbf>' "$entry"
    grep -qF "<setname same_dir=\"1\">Dark Forces $profile</setname>" "$entry"
done
docker run --rm --ulimit core=0 --platform linux/arm/v7 --network none --tmpfs /tmp \
    -v "$out:/card:ro" -w /card/darkforces -e TFE_DATA_HOME=/tmp/user \
    debian:bullseye-slim sh -ec '
    for mode in hdmi crt; do
        if ./$mode.sh --validate-data >/tmp/data 2>&1; then exit 1; fi
        grep -q "game-data/DARK.GOB" /tmp/data
        timeout 20 ./$mode.sh --check >/tmp/run 2>&1 || { cat /tmp/run; exit 1; }
        case "$mode" in
            hdmi) size=800x600 ;;
            crt) size=640x480 ;;
        esac
        grep "Classic framebuffer verified at $size" /tmp/run
        grep -q "total size is .*8388608" /tmp/run
        grep "Game Loop Started" /tmp/run
        grep "Game Loop Ended" /tmp/run
        if grep -E "Critical|Error :" /tmp/run | grep -v "DARK.GOB"; then exit 1; fi
    done'
