#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
out=$(mktemp -d "$PWD/build/check.XXXXXX")
unzip -q build/darkforces-mister.zip -d "$out"
app=$out/darkforces
cmp "$app/darkforces-mister" build/game/darkforces-mister
cmp "$app/core/PinedraDF.rbf" ".tools/pinedra-sdk-$SDK_VERSION/core/Pinedra SDK.rbf"
# Enforce both the build inputs and the contents of the stripped executable.
for renderer in RClassic_Fixed RClassic_Float; do
    grep -Eq "^build .*/$renderer/.*[.]o:" build/game/build.ninja
done
if grep -Eq '^build .*/(GpuProbe|Gpu3D)[.]cpp[.]o:|^build .*[/](RClassic_GPU|TFE_PostProcess|TFE_RenderShared|Win32OpenGL)/.*[.]o:' build/game/build.ninja; then
    echo "Unexpected GPU renderer in standard ARM build" >&2
    exit 1
fi
if LC_ALL=C grep -aEq 'GPU probe:|Pinedra 3D:|Pinedra GPU prototype|Shaders/gpu_render_|Classic_GPU|rsetSubRenderer|Use HD Textures|HudStatusLeftAddon|bloomEnabled|reticleOpacity|useMipmapping|GIF Record Framerate' "$app/darkforces-mister"; then
    echo "Desktop graphics options in ARM executable" >&2
    exit 1
fi
test ! -e "$app/Shaders"
test ! -e "$app/game-data"
test ! -e "$out/Scripts"
test -z "$(find "$out" -iname '*.gob' -o -iname '*.lfd')"
test -x "$app/start-game.sh"
for script in "$app/"*.sh; do bash -n "$script"; done
for profile in HDMI CRT; do
    entry="$out/_Pinedra Collection/Dark Forces $profile.mgl"
    mode=$(echo "$profile" | tr '[:upper:]' '[:lower:]')
    grep -qF '<rbf>pinedra/config/Pinedra Collection</rbf>' "$entry"
    grep -qF "<setname same_dir=\"1\">Dark Forces $profile</setname>" "$entry"
    grep -qxF "Dark Forces $profile|darkforces/$mode.sh" "$out/pinedra/cores.d/darkforces.txt"
    test -x "$app/$mode.sh"
    grep -qF '<rbf>darkforces/core/PinedraDF</rbf>' "$app/core/$mode.mgl"
    grep -qF "<setname same_dir=\"1\">Dark Forces $profile</setname>" "$app/core/$mode.mgl"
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
