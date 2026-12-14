#!/usr/bin/env bash
# From WSL, keep the source mirror and CMake cache on the Linux filesystem.
set -euo pipefail
cd "$(dirname "$0")"
s=${VLM_BUILD:-"$HOME/.cache/virtual-light-machine-vr"}
image=${FV_IMAGE:-vlm-linux}
mkdir -p "$s"/{armdeps,sdk}
bash tools/sdk.sh "$s/sdk"
if ! docker image inspect "$image" >/dev/null 2>&1; then
    docker buildx build --platform linux/arm64 --load -t "$image" -f docker/linux.Dockerfile docker
fi
if [[ ! -f "$s/armdeps/.ready" ]]; then
    docker run --rm --platform linux/arm64 -v "$s/armdeps:/deps" -w /deps "$image" sh -ec '
        apt-get update -qq
        apt-get download libfreetype-dev libfreetype6 libmpg123-dev libmpg123-0 libsndfile1-dev libsndfile1 libsystemd-dev
        for deb in *.deb; do dpkg-deb -x "$deb" .; done
        chown -R "$1:$2" /deps
    ' sh "$(id -u)" "$(id -g)"
    touch "$s/armdeps/.ready"
fi
mkdir -p "$s/src"
rsync -rt --delete CMakeLists.txt *.cpp *.h neon tools src upstream "$s/src/"
docker run --rm --platform linux/arm64 -u "$(id -u):$(id -g)" -v "$s:/work" -w /work -e NEON_GUEST="${NEON_GUEST:-0}" "$image" sh -ec '
    guest=
    if [ "$NEON_GUEST" = 1 ];then guest=/work/narm;fi
    cmake -S src -DNEON_DIR="$guest" -B arm -G Ninja -DCMAKE_BUILD_TYPE=Release -DVLM_DEPS=/work/armdeps -DVLM_SDK=/work/sdk
    cmake --build arm --target vlmvr -j6
'
if [[ ${NEON_GUEST:-0} = 1 ]];then exit 0;fi
out="$s/VirtualLightMachineVR"
mkdir -p "$out/lib" build
file "$s/arm/vlmvr" | grep -i aarch64
install -m755 "$s/arm/vlmvr" "$out/vlmvr"
install -m755 launch.sh "$out/LAUNCH-STEAM-FRAME.sh"
cp upstream/src/vlm/LICENSE-MIT-0.txt "$out/"
cp /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf "$out/"
cp /usr/share/doc/fonts-dejavu-core/copyright "$out/DejaVu-copyright"
cp "$s/sdk/LICENSE" "$out/OpenXR-LICENSE"
docker run --rm --platform linux/arm64 --user "$(id -u):$(id -g)" \
  -v "$out:/package" "${FV_IMAGE:-vlm-linux}" sh -ec '
    cp -L /usr/lib/aarch64-linux-gnu/libGLEW.so.2.2 /package/lib/
    cp /usr/share/doc/libglew2.2/copyright /package/lib/GLEW-copyright
    cd /package
    sha256sum vlmvr LAUNCH-STEAM-FRAME.sh lib/libGLEW.so.2.2 lib/GLEW-copyright LICENSE-MIT-0.txt OpenXR-LICENSE DejaVuSans-Bold.ttf DejaVu-copyright > SHA256SUMS
    sha256sum -c SHA256SUMS'
tar -C "$s" -czf build/VirtualLightMachineVR-arm64.tar.gz \
    VirtualLightMachineVR/{vlmvr,LAUNCH-STEAM-FRAME.sh,lib/libGLEW.so.2.2,lib/GLEW-copyright,LICENSE-MIT-0.txt,OpenXR-LICENSE,DejaVuSans-Bold.ttf,DejaVu-copyright,SHA256SUMS}
sha256sum build/VirtualLightMachineVR-arm64.tar.gz
