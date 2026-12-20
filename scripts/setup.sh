#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
if [[ ! -e TheForceEngine ]]; then
    git clone --single-branch --branch pinedra-mister \
        "https://github.com/$TFE_REPO.git" TheForceEngine
    if [[ $(git -C TheForceEngine rev-parse HEAD) != "$TFE_PORT_REV" ]]; then
        git -C TheForceEngine switch -c standalone "$TFE_PORT_REV"
    fi
fi
if [[ ! -d TheForceEngine/.git || $(git -C TheForceEngine rev-parse HEAD) != "$TFE_PORT_REV" ]]; then
    echo "Expected $TFE_REPO at $TFE_PORT_REV. Existing checkout left untouched." >&2
    exit 1
fi
bash scripts/export-tfe.sh --check
mkdir -p .tools game-data
sdk=pinedra-sdk-$SDK_VERSION
archive=$sdk.tar.gz
if [[ ! -f .tools/$archive ]]; then
    curl -fsSL --retry 3 "https://github.com/catallo/pinedra-driver/releases/download/v$SDK_VERSION/$archive" \
        -o ".tools/$archive.part"
    (cd .tools && printf '%s  %s\n' "$SDK_SHA256" "$archive.part" | shasum -a 256 -c -)
    mv ".tools/$archive.part" ".tools/$archive"
fi
(cd .tools && printf '%s  %s\n' "$SDK_SHA256" "$archive" | shasum -a 256 -c -)
if [[ ! -d .tools/$sdk ]]; then
    tar -xzf ".tools/$archive" -C .tools
fi
test -s ".tools/$sdk/core/Pinedra SDK.rbf"
echo "Sources and SDK ready"
