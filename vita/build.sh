#!/usr/bin/env bash
# Builds the PS Vita VPK in Docker (docs/vita.md):
#
#   vita/build.sh             configure (first time) and build: build-vita/hotd-rewrithe.vpk
#   vita/build.sh clean       wipe build-vita/ first
#   vita/build.sh shell       a shell in the build container (the repository at /work)
#   vita/build.sh shadertest  the Cg test homebrew: build-vita-shadertest/shadertest.vpk
#   vita/build.sh gldebug     the game on vitaGL with its checks (every GL error logged: Vita3K's log, or a console
#                             plugin that shows sceClibPrintf): build-vita-gldebug/hotd-rewrithe.vpk
#
# Needs Docker (or podman: HOTD_DOCKER=podman). The image (vita/Dockerfile) is built once and tagged by the hash of
# the Dockerfile, so an edit to it makes a new one. Outputs belong to you (the container runs with your uid).
set -euo pipefail
cd "$(dirname "$0")/.."
DOCKER=${HOTD_DOCKER:-docker}
JOBS=${HOTD_JOBS:-$(nproc 2>/dev/null || echo 4)}
TAG="hotd-vita-build:$(sha256sum vita/Dockerfile | cut -c1-12)"

if ! "$DOCKER" image inspect "$TAG" >/dev/null 2>&1; then
    echo "Building the Docker image $TAG (once)..."
    "$DOCKER" build -t "$TAG" -f vita/Dockerfile vita
fi

run() {
    local tty=()
    [ -t 0 ] && tty=(-it)
    "$DOCKER" run --rm "${tty[@]}" -v "$PWD":/work -w /work -e HOME=/tmp --user "$(id -u):$(id -g)" "$TAG" "$@"
}

case "${1:-}" in
    shell) run bash; exit ;;
    shadertest)   # the Cg test homebrew (vita/shadertest): build-vita-shadertest/shadertest.vpk
        run bash -c "cmake -S vita/shadertest -B build-vita-shadertest -G Ninja -DCMAKE_TOOLCHAIN_FILE=\$VITASDK/share/vita.toolchain.cmake && cmake --build build-vita-shadertest"
        exit ;;
    clean) rm -rf build-vita; shift ;;
esac
BUILD=build-vita EXTRA=
if [ "${1:-}" = gldebug ]; then BUILD=build-vita-gldebug EXTRA=-DHOTD_VITA_GLDEBUG=ON; shift; fi

run bash -c "
set -e
if [ ! -f $BUILD/CMakeCache.txt ]; then
    cmake -S . -B $BUILD -G Ninja $EXTRA \
        -DCMAKE_TOOLCHAIN_FILE=\$VITASDK/share/vita.toolchain.cmake -DCMAKE_BUILD_TYPE=Release \
        -DHOTD_EXPERIMENTAL_MODES=OFF -DHOTD_TOTD_MODE=ON -DHOTD_SURVIVAL_MODE=ON \
        -DHOTD_STB_DIR=\$HOTD_DEPS/stb -DHOTD_DR_LIBS_DIR=\$HOTD_DEPS/dr_libs \
        -DHOTD_ARCADE_SOUND=ON -DHOTD_MUSASHI_DIR=\$HOTD_DEPS/musashi -DHOTD_SCSP_DIR=\$HOTD_DEPS/mame_scsp \
        -DHOTD_M68KOPS_DIR=\$HOTD_DEPS/m68kgen
fi
cmake --build $BUILD --parallel $JOBS $*
"
