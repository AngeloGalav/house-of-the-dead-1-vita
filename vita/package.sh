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
# left out on the Vita:
#   Chinese, Japanese, Korean, Arabic and Hebrew: their fonts (18 MB; the game loads every font in data/fonts into
#     RAM too) and texts; Noto Sans (Latin, Cyrillic, Greek, Vietnamese) is the one font left. The language list is
#     the files in data/lang, so they are gone from Options; a console set to one of them starts in English.
#   the button pictures of other controllers (the game draws its own glyphs where a picture is missing): the
#     PlayStation sets alone
find "$STAGE/data/fonts" -type f ! -name NotoSans-Bold.ttf ! -name OFL.txt -delete
rm -f "$STAGE"/data/lang/{zh,ja,ko,ar,he}.txt
find "$STAGE/data/ui/prompts/kenney" -mindepth 1 -maxdepth 1 -type d ! -name playstation -exec rm -rf {} +
find "$STAGE/data/ui/prompts/xelu" -mindepth 1 -maxdepth 1 -type d ! -name ps4 ! -name ps5 -exec rm -rf {} +
cp "$ROOT/CHANGELOG.md" "$STAGE/CHANGELOG.md"
cp "$ROOT/LICENSE" "$STAGE/LICENSE.txt"
cp "$ROOT/LICENSE-MIT.txt" "$ROOT/NOTICE.md" "$ROOT/docs/release/CREDITS.txt" "$STAGE/"
# vita-pack-vpk as sh2-vita: param.sfo, eboot.bin, then every other file at its own path
args=()
while IFS= read -r -d '' f; do
    rel=${f#"$STAGE"/}
    case "$rel" in eboot.bin | sce_sys/param.sfo) continue ;; esac
    args+=(-a "$f=$rel")
done < <(find "$STAGE" -type f -print0 | sort -z)
vita-pack-vpk -s "$STAGE/sce_sys/param.sfo" -b "$STAGE/eboot.bin" "${args[@]}" "$B/hotd-rewrithe.vpk" >/dev/null
echo "VPK: $B/hotd-rewrithe.vpk (APP_VER $2, $(du -h "$B/hotd-rewrithe.vpk" | cut -f1))"
