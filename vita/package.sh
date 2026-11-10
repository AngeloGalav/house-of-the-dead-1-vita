#!/usr/bin/env bash
# The VPK (a zip): eboot.bin, sce_sys (param.sfo, the icon, the LiveArea) and the game's own data/ folder (fonts, menu
# pictures, languages: no game data). Run by the build (CMakeLists.txt, target vpk): package.sh <build dir> <APP_VER>
set -euo pipefail
B=$1
ROOT=$(cd "$(dirname "$0")/.." && pwd)
STAGE=$B/vpk
rm -rf "$STAGE" "$B/hotd-rewrithe.vpk"
mkdir -p "$STAGE/sce_sys"
cp "$B/eboot.bin" "$STAGE/"
cp "$B/param.sfo" "$STAGE/sce_sys/"
cp -r "$ROOT/vita/sce_sys/." "$STAGE/sce_sys/"
cp -r "$ROOT/data" "$STAGE/data"
cp "$ROOT/CHANGELOG.md" "$STAGE/CHANGELOG.md"
(cd "$STAGE" && zip -q -r -X "../hotd-rewrithe.vpk" .)
echo "VPK: $B/hotd-rewrithe.vpk (APP_VER $2, $(du -h "$B/hotd-rewrithe.vpk" | cut -f1))"
