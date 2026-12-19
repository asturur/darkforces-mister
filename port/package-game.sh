#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
bash scripts/export-tfe.sh --check
bash port/build-game.sh
sdk=$PWD/.tools/pinedra-sdk-$SDK_VERSION
out=$(mktemp -d "$PWD/build/card.XXXXXX")
app=$out/darkforces
mkdir -p "$app/core" "$app/lib" "$out/_Other"
cp "$sdk/core/Pinedra SDK.rbf" "$app/core/PinedraDF.rbf"
cp "$sdk/lib/libSDL2-2.0.so.0" "$sdk/lib/libSDL2_image-2.0.so.0" "$sdk/lib/libGL.so.1" "$app/lib/"
cp port/start-game.sh "$sdk/VERSIONS" build/game/darkforces-mister "$app/"
cp LICENSE port/licenses/COPYING* "$app/"
cp port/imgui/LICENSE.txt "$app/ImGui-LICENSE.txt"
cp README.md "$app/"
for dir in Captions Documentation ExternalData Fonts UI_Images UI_Text SoundFonts; do
    cp -R "TheForceEngine/TheForceEngine/$dir" "$app/"
done
for mode in hdmi crt; do
    name="Dark Forces $(echo "$mode" | tr '[:lower:]' '[:upper:]')"
    cp port/run-game.sh "$app/$mode.sh"
    printf '<mistergamedescription>\n  <rbf>darkforces/core/PinedraDF</rbf>\n  <setname same_dir="1">%s</setname>\n</mistergamedescription>\n' "$name" > "$out/_Other/$name.mgl"
done
chmod +x "$app/"*.sh "$app/darkforces-mister"
(cd "$out" && zip -qr card.zip _Other darkforces -x '*/.DS_Store' '*/._*')
mv "$out/card.zip" build/darkforces-mister.zip
echo "Built build/darkforces-mister.zip"
