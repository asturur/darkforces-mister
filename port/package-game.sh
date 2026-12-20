#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
bash scripts/export-tfe.sh --check
bash port/build-game.sh
binary=build/game/darkforces-mister
archive=build/darkforces-mister.zip
if [[ ${TFE_GPU_PROBE:-0} == 1 ]]; then
    binary=build/gpu-probe/darkforces-mister
    archive=build/darkforces-gpu-probe.zip
fi
if [[ ${TFE_GPU_3D:-0} == 1 ]]; then
    binary=build/gpu-3d/darkforces-mister
    archive=build/darkforces-gpu-3d.zip
fi
sdk=$PWD/.tools/pinedra-sdk-$SDK_VERSION
out=$(mktemp -d "$PWD/build/card.XXXXXX")
app=$out/darkforces
mkdir -p "$app/core" "$app/lib" "$out/_Pinedra Collection" "$out/pinedra/cores.d"
cp "$sdk/core/Pinedra SDK.rbf" "$app/core/PinedraDF.rbf"
cp "$sdk/lib/libSDL2-2.0.so.0" "$sdk/lib/libSDL2_image-2.0.so.0" "$sdk/lib/libGL.so.1" "$app/lib/"
cp port/start-game.sh "$sdk/VERSIONS" "$binary" "$app/"
cp LICENSE port/licenses/COPYING* "$app/"
cp port/imgui/LICENSE.txt "$app/ImGui-LICENSE.txt"
cp README.md "$app/"
for dir in Captions Documentation ExternalData Fonts UI_Images UI_Text SoundFonts; do
    cp -R "TheForceEngine/TheForceEngine/$dir" "$app/"
done
shortcut() {
    printf '<mistergamedescription>\n  <rbf>%s</rbf>\n  <setname same_dir="1">%s</setname>\n</mistergamedescription>\n' "$1" "$2" > "$3"
}
for mode in hdmi crt; do
    name="Dark Forces $(echo "$mode" | tr '[:lower:]' '[:upper:]')"
    cp port/run-game.sh "$app/$mode.sh"
    # pinedrad only runs third-party entries on the shared Collection core.
    # Keep manual launches on the SDK core so only one launcher owns a session.
    shortcut 'pinedra/config/Pinedra Collection' "$name" "$out/_Pinedra Collection/$name.mgl"
    printf '%s|darkforces/%s.sh\n' "$name" "$mode" >> "$out/pinedra/cores.d/darkforces.txt"
    shortcut 'darkforces/core/PinedraDF' "$name" "$app/core/$mode.mgl"
done
chmod +x "$app/"*.sh "$app/darkforces-mister"
(cd "$out" && zip -qr card.zip "_Pinedra Collection" darkforces pinedra/cores.d/darkforces.txt -x '*/.DS_Store' '*/._*')
mv "$out/card.zip" "$archive"
echo "Built $archive"
