#!/bin/bash
# Host checks for the optional build. Visual and timing checks still need the board.
set -euo pipefail
cd "$(dirname "$0")/.."
src=TheForceEngine/TheForceEngine
"${CXX:-c++}" -std=c++14 -I"$src" port/test-indexed-cell.cpp \
    "$src/TFE_Jedi/Renderer/rcommon.cpp" -o build/test-indexed-cell
build/test-indexed-cell
echo "Indexed sprite packer passed raw and compressed fixtures"
if [[ ${TFE_GPU_3D:-0} == 1 ]]; then
    variant=gpu-3d
else
    variant=gpu-probe
fi
zip=build/darkforces-$variant.zip
bin=build/$variant/darkforces-mister
ninja=build/$variant/build.ninja
unzip -tq "$zip"
unzip -p "$zip" darkforces/darkforces-mister | cmp "$bin" -
if [[ $variant == gpu-3d ]]; then
    "${CXX:-c++}" -std=c++14 -I"$src" port/test-pinedra-video.cpp -o build/test-pinedra-video
    build/test-pinedra-video
    unzip -p "$zip" darkforces/UI_Images/ReticleAtlas.png | cmp "$src/UI_Images/ReticleAtlas.png" -
    grep -Eq '^build .*/PinedraVideo[.]cpp[.]o:' "$ninja"
    LC_ALL=C grep -aqF 'Pinedra 3D:' "$bin"
    for key in msaa coolLasers thinReticle weaponBilinear hudBilinear useBilinear useMipmapping dynamicLighting lightActors smoothLighting lightMaterials lightShadows; do
        LC_ALL=C grep -aqF "$key" "$bin"
    done
    for src in Gpu3D rclassicGPU rsectorGPU frustum sbuffer; do
        grep -Eq "^build .*/$src[.]cpp[.]o:" "$ninja"
    done
    if grep -Eq '^build .*/GpuProbe[.]cpp[.]o:' "$ninja" ||
       grep -E '^build .*/RClassic_GPU/.*[.]cpp[.]o:' "$ninja" |
       grep -Ev '/(rclassicGPU|rsectorGPU|frustum|sbuffer)[.]cpp[.]o:' ||
       LC_ALL=C grep -aqE 'GPU probe:|Shaders/gpu_render_|glCreateShader|glCompileShader' "$bin"; then
        echo "Unexpected legacy probe or shader dependency in 3D build" >&2
        exit 1
    fi
else
    LC_ALL=C grep -aqF 'GPU probe:' "$bin"
    grep -Eq '^build .*/GpuProbe[.]cpp[.]o:' "$ninja"
    if grep -Eq '^build .*/(RClassic_GPU/.*|Gpu3D[.]cpp)[.]o:' "$ninja" ||
       LC_ALL=C grep -aqE 'Pinedra MSAA|coolLasers|thinReticle|weaponBilinear|hudBilinear|useBilinear|useMipmapping|dynamicLighting|lightActors|smoothLighting|lightMaterials|lightShadows' "$bin"; then
        echo "3D code linked into the legacy build" >&2
        exit 1
    fi
fi
if grep -Eq '^build .*[/](TFE_PostProcess|TFE_RenderShared|Win32OpenGL)/.*[.]o:' "$ninja"; then
    echo "Desktop graphics dependencies in $variant" >&2
    exit 1
fi
if unzip -Z1 "$zip" | grep -Ei '([.]gob$|[.]lfd$|/game-data/|/Shaders/)'; then
    echo "Retail data or desktop shaders in the experimental package" >&2
    exit 1
fi
echo "Experimental GPU package verified"
