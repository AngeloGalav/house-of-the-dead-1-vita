#!/usr/bin/env bash
# The Vita's data folder from your own game files, in the build container (docs/vita.md):
#
#   vita/repack.sh <arcade hotd.zip> <PC game: .cue / .bin / installed folder> [out folder, default build-vita/data]
#   vita/repack.sh --arcade-sound <arcade hotd.zip> [out folder]     only the arcade board's sound (arcade_snd/)
#
# Then copy <out>/hotd-rewrithe/ to ux0:data/ on the console (VitaShell's FTP or USB).
set -euo pipefail
cd "$(dirname "$0")/.."
[ $# -ge 2 ] || { sed -n 2,7p "$0"; exit 1; }
DOCKER=${HOTD_DOCKER:-docker}
TAG="hotd-vita-build:$(sha256sum vita/Dockerfile | cut -c1-12)"
"$DOCKER" image inspect "$TAG" >/dev/null 2>&1 || "$DOCKER" build -t "$TAG" -f vita/Dockerfile vita
if [ "$1" = --arcade-sound ]; then
    ARC=$(realpath "$2"); OUT=$(realpath -m "${3:-build-vita/data}")
    mkdir -p "$OUT"
    exec "$DOCKER" run --rm -v "$PWD":/work:ro -v "$(dirname "$ARC")":/in/arcade:ro -v "$OUT":/out \
        -e HOME=/tmp --user "$(id -u):$(id -g)" "$TAG" \
        python3 -I /work/vita/repack.py --only-arcade-sound --arcade "/in/arcade/$(basename "$ARC")" --out /out
fi
ARC=$(realpath "$1"); PC=$(realpath "$2"); OUT=$(realpath -m "${3:-build-vita/data}")
mkdir -p "$OUT"
PCDIR=$PC; [ -d "$PC" ] || PCDIR=$(dirname "$PC")
exec "$DOCKER" run --rm -v "$PWD":/work:ro -v "$(dirname "$ARC")":/in/arcade:ro -v "$PCDIR":/in/pc:ro -v "$OUT":/out \
    -e HOME=/tmp --user "$(id -u):$(id -g)" "$TAG" \
    python3 -I /work/vita/repack.py --arcade "/in/arcade/$(basename "$ARC")" \
    --pc "/in/pc$([ -d "$PC" ] || echo "/$(basename "$PC")")" --out /out "${@:4}"
