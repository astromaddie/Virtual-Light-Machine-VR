#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build "$1"
archive=build/release-1.1.63.tar.gz
if [[ ! -f $archive ]]; then
    curl -fL --retry 3 https://codeload.github.com/KhronosGroup/OpenXR-SDK/tar.gz/refs/tags/release-1.1.63 -o "$archive"
fi
grep -F "  $archive" inputs.sha256 | sha256sum -c -
tar -xzf "$archive" --strip-components=1 -C "$1"
