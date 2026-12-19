#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/versions.sh
if [[ ! -e TheForceEngine ]]; then
    gh repo clone "$TFE_REPO" TheForceEngine --no-upstream -- \
        --branch "darkforces-mister-base-${TFE_REV:0:8}" --depth 1
fi
if [[ ! -d TheForceEngine/.git || $(git -C TheForceEngine rev-parse HEAD) != "$TFE_REV" ]]; then
    echo "Expected $TFE_REPO at $TFE_REV. Existing checkout left untouched." >&2
    exit 1
fi
patch="$PWD/patches/theforceengine.patch"
if git -C TheForceEngine apply --reverse --check "$patch" 2>/dev/null; then
    echo "Engine patch already applied"
else
    git -C TheForceEngine apply --check "$patch"
    git -C TheForceEngine apply "$patch"
fi
mkdir -p .tools game-data
sdk=pinedra-sdk-$SDK_VERSION
archive=$sdk.tar.gz
if [[ ! -f .tools/$archive ]]; then
    gh release download "v$SDK_VERSION" -R catallo/pinedra-driver --pattern "$archive" --dir .tools
fi
(cd .tools && printf '%s  %s\n' "$SDK_SHA256" "$archive" | shasum -a 256 -c -)
if [[ ! -d .tools/$sdk ]]; then
    tar -xzf ".tools/$archive" -C .tools
fi
test -s ".tools/$sdk/core/Pinedra SDK.rbf"
echo "Sources and SDK ready"
