#!/usr/bin/env bash
# Build only for local use. The generated guest object files contain dashboard code.
set -euo pipefail
cd "$(dirname "$0")/.."
s=${NEON_BUILD:-"$HOME/.cache/neon-vr"}
adapter="$PWD/neon"
dash=game/Neon/dash.xex
hash=38f9d594b923d2aaee0a0b79cc2a511172c6b8ed48d6ad4f243d8d05033f3ad1
echo "$hash  $dash" | sha256sum -c -
obj="$s/narm"
target=--target=aarch64-linux-gnu
if [[ ${NEON_HOST:-0} == 1 ]]; then
    obj="$s/host"
    target=--target=x86_64-linux-gnu
fi
mkdir -p "$obj" "$s"/{rex,hostdeps}
rev=bccf0723b569252dac164a5353d895c31b8d2438
if [[ ! -d "$s/lights/.git" ]]; then
    git clone --no-checkout https://github.com/jedeyesniv-art/Lightsynth-Collection.git "$s/lights"
    git -C "$s/lights" checkout --detach "$rev"
fi
test "$(git -C "$s/lights" rev-parse HEAD)" = "$rev"
git -C "$s/lights" diff --exit-code HEAD -- neon src/shaders
test "$(git -C "$s/lights" rev-parse HEAD:neon)" = 6129622986c0e69a4d21a69f0c710ce9e74c0e2d
test "$(git -C "$s/lights" rev-parse HEAD:src/shaders)" = b38d9021a6333d194049f4c1a7bcdb466da3cf9b
game_root=$(awk -F'"' '/^game_root = / {print $2}' "$s/lights/neon/neon_manifest.toml")
mkdir -p "$s/lights/neon/$game_root"
cp "$dash" "$s/lights/neon/$game_root/dash.xex"
if [[ ! -f "$s/rex.zip" ]]; then
    curl -fL https://github.com/rexglue/rexglue-sdk/releases/download/v0.10.0/rexglue-sdk-0.10.0-linux-amd64.zip -o "$s/rex.zip"
fi
echo "0388edb3f8fb1444f1b0ad5d440cb02d9690ac20a76b04fd6b7dcc19f59328a6  $s/rex.zip" | sha256sum -c -
if [[ ! -x "$s/rex/linux-amd64/bin/rexglue" ]];then
    python3 -m zipfile -e "$s/rex.zip" "$s/rex"
    chmod +x "$s/rex/linux-amd64/bin/rexglue"
fi
export adapter REX_INCLUDE="$s/rex/linux-amd64/include" STB="$s/hostdeps/usr/include/stb"
if [[ ! -f "$STB/stb_image.h" ]]; then
    (cd "$s/hostdeps"; apt-get download libstb-dev; dpkg-deb -x libstb-dev*.deb .)
fi
(
    cd "$s/lights/neon"
    "$s/rex/linux-amd64/bin/rexglue" codegen neon_manifest.toml
    python3 -I Tools/trim.py "$game_root/dash.xex" Tools/trim_traces/*.txt
    python3 -I Tools/lite.py
    python3 - "$obj" <<'PY'
import sys,pathlib
files=sorted(pathlib.Path("generated/lite").glob("neon_recomp.*.cpp"))
for i in range(6):
    pathlib.Path(sys.argv[1],f"part{i}.cpp").write_text(''.join(f'#include "{p.name}"\n' for p in files[i::6]))
PY
printf '%s\n' "$obj"/part*.cpp generated/lite/neon_init.cpp | xargs -P3 -I% sh -c 'dest=$1;shift; file="%";clang++-18 "$@" -std=c++23 -O2 -fno-strict-aliasing -Isrc/lite -Igenerated/lite -I"${REX_INCLUDE:?}" -DFMT_HEADER_ONLY -Wno-everything -c "$file" -o "$dest/$(basename "$file" .cpp).o"' sh "$obj" "$target"
    python3 "$adapter/prepare.py" "$obj"
    printf '%s\n' "$obj"/{lite_runtime,native_driver}.cpp src/nd3d.cpp | xargs -P3 -I% sh -c 'dest=$1;shift; file="%";clang++-18 "$@" -std=c++23 -O2 -fno-strict-aliasing -Isrc/lite -Isrc -Igenerated/lite -I"$adapter" -I"$REX_INCLUDE" -I"$STB" -DFMT_HEADER_ONLY -Wno-everything -c "$file" -o "$dest/$(basename "$file" .cpp).o"' sh "$obj" "$target"
    ar rcs "$obj/libneon.a" "$obj"/{native_driver,lite_runtime,nd3d,neon_init,part*}.o
)
if [[ ${NEON_HOST:-0} == 1 ]]; then
    echo "Use -DNEON_DIR=$obj for the host build."
    exit 0
fi
VLM_BUILD="$s" NEON_GUEST=1 bash build-frame.sh
out="$s/NeonVR"
mkdir -p "$out/lib" build
file "$s/arm/neonvr" | grep -i aarch64
install -m755 "$s/arm/neonvr" "$out/neonvr"
sed 's/vlmvr/neonvr/g' launch.sh > "$out/LAUNCH-STEAM-FRAME.sh"
chmod 755 "$out/LAUNCH-STEAM-FRAME.sh"
cp upstream/src/vlm/LICENSE-MIT-0.txt "$out/VLM-LICENSE"
cp "$s/lights/LICENSE" "$out/LICENSE-MIT-0.txt"
cp /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf "$out/"
cp /usr/share/doc/fonts-dejavu-core/copyright "$out/DejaVu-copyright"
cp "$s/sdk/LICENSE" "$out/OpenXR-LICENSE"
docker run --rm --platform linux/arm64 --user "$(id -u):$(id -g)" \
  -v "$out:/package" "${FV_IMAGE:-vlm-linux}" sh -ec '
    cp -L /usr/lib/aarch64-linux-gnu/libGLEW.so.2.2 /package/lib/
    cp /usr/share/doc/libglew2.2/copyright /package/lib/GLEW-copyright
    cd /package
    sha256sum VLM-LICENSE neonvr LAUNCH-STEAM-FRAME.sh lib/libGLEW.so.2.2 lib/GLEW-copyright LICENSE-MIT-0.txt OpenXR-LICENSE DejaVuSans-Bold.ttf DejaVu-copyright > SHA256SUMS
    sha256sum -c SHA256SUMS'
tar -C "$s" -czf build/NeonVR-arm64.tar.gz \
    NeonVR/{VLM-LICENSE,neonvr,LAUNCH-STEAM-FRAME.sh,lib/libGLEW.so.2.2,lib/GLEW-copyright,LICENSE-MIT-0.txt,OpenXR-LICENSE,DejaVuSans-Bold.ttf,DejaVu-copyright,SHA256SUMS}
sha256sum build/NeonVR-arm64.tar.gz
