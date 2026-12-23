#!/usr/bin/env bash
# The game on a PS Vita over Wi-Fi, and its logs back (docs/vita.md "On the console"). From sh2-vita's tool.
#
#   vita/console.sh ip <address>    remember the console's address (or set VITA_IP)
#   vita/console.sh vpk             upload build-vita/hotd-rewrithe.vpk to ux0:data/, to install it in VitaShell
#   vita/console.sh install         replace the installed game's eboot.bin with the one just built (read back)
#   vita/console.sh data [folder]   upload the repacked game files (default build-vita/data/hotd-rewrithe) to
#                                   ux0:data/hotd-rewrithe/ (vita/repack.sh makes them; only once)
#   vita/console.sh sound           upload only the recorded arcade sound (arcade_snd/, 19 MB; repack.sh --arcade-sound)
#   vita/console.sh pull [dir]      download the logs (default build-vita/logs/<date-time>; logs/latest points at it)
#   vita/console.sh ls [path]       list a folder (default ux0:/data/hotd-rewrithe/)
#   vita/console.sh get <path> [dir]  download one file, e.g. ux0:/data/psp2core-....psp2dmp
#   vita/console.sh run | stop      start or close the game (vitacompanion only)
#   vita/console.sh flag <name>     make an empty switch file in ux0:data/hotd-rewrithe/ (e.g. wfs_flat.txt)
#   vita/console.sh unflag <name>   delete it
#   vita/console.sh flags           list the .txt files there
#   vita/console.sh shot [n]        download the newest n (default 1) screenshots of ux0:picture/ to
#                                   build-vita/shots/ (PS + START on the console takes one)
#
# The FTP server is VitaShell's (SELECT, with START > Main settings > SELECT button set to FTP; stay in it) or the
# vitacompanion plugin's (always on). Both use port 1337 (VITA_FTP_PORT).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TITLE=HOTD00001
PACK=ux0:/data/hotd-rewrithe
BUILD=$ROOT/build-vita
IP_FILE=$ROOT/.vita_ip
PORT=${VITA_FTP_PORT:-1337}
LOGS="vita_boot.txt stderr.txt stdout.txt settings/hotd.log settings/hotd.prev.log settings/launcher.ini"

usage() { sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
[ $# -ge 1 ] || usage
case "$1" in ip|install|vpk|data|sound|pull|ls|get|run|stop|flag|unflag|flags|shot) ;; *) usage ;; esac

if [ "$1" = ip ]; then
    [ -n "${2:-}" ] || { echo "usage: $0 ip <address>" >&2; exit 2; }
    echo "$2" > "$IP_FILE"
    echo "console address: $2"
    exit
fi

IP=${VITA_IP:-$(cat "$IP_FILE" 2>/dev/null || true)}
[ -n "$IP" ] || { echo "no address yet: $0 ip <address> (VitaShell shows it after SELECT)" >&2; exit 2; }
URL=ftp://$IP:$PORT
ftp() { curl -sS --connect-timeout 5 --ftp-method nocwd "$@"; }
need_ftp() {
    curl -s --connect-timeout 5 -o /dev/null "$URL/" && return
    echo "no FTP at $IP:$PORT: open VitaShell and press SELECT, or check that vitacompanion is on" >&2
    exit 1
}
send() { timeout 3 bash -c 'printf "%s\n" "$2" > "/dev/tcp/$1/1338"' _ "$IP" "$1" 2>/dev/null; }

case "$1" in
vpk)
    [ -f "$BUILD/hotd-rewrithe.vpk" ] || { echo "no VPK: run vita/build.sh first" >&2; exit 1; }
    need_ftp
    ftp -T "$BUILD/hotd-rewrithe.vpk" "$URL/ux0:/data/hotd-rewrithe.vpk"
    echo "in ux0:data/hotd-rewrithe.vpk: open it in VitaShell to install it"
    ;;
install)
    [ -f "$BUILD/eboot.bin" ] || { echo "no eboot.bin: run vita/build.sh first" >&2; exit 1; }
    need_ftp
    curl -sS --connect-timeout 5 "$URL/ux0:/app/" | grep "$TITLE" >/dev/null || { echo "$TITLE is not installed: the first time needs the VPK ($0 vpk)" >&2; exit 1; }
    companion=""
    if send destroy; then companion=1; sleep 2; fi
    ftp -T "$BUILD/eboot.bin" "$URL/ux0:/app/$TITLE/eboot.bin"
    back=$(mktemp); trap 'rm -f "$back"' EXIT
    ftp "$URL/ux0:/app/$TITLE/eboot.bin" -o "$back"
    cmp -s "$BUILD/eboot.bin" "$back" || { echo "eboot.bin on the console differs: run install again" >&2; exit 1; }
    echo "eboot.bin installed and read back"
    # (never started from here: the player starts it, or "run")
    [ -z "$companion" ] || echo "the game was closed if it was running: start it on the console"
    ;;
data)
    SRC=${2:-$BUILD/data/hotd-rewrithe}
    [ -f "$SRC/hotd.zip" ] || { echo "no $SRC/hotd.zip: run vita/repack.sh first" >&2; exit 1; }
    need_ftp
    n=0
    while IFS= read -r -d '' f; do
        rel=${f#"$SRC"/}
        ftp --ftp-create-dirs -T "$f" "$URL/$PACK/$rel"
        n=$((n + 1)); printf '\r%d files' "$n"
    done < <(find "$SRC" -type f -print0)
    echo; echo "$n files in $PACK"
    ;;
sound)
    SRC=$BUILD/data/hotd-rewrithe/arcade_snd
    [ -f "$SRC/fx.bin" ] || { echo "no $SRC/fx.bin: run vita/repack.sh --arcade-sound first" >&2; exit 1; }
    need_ftp
    for f in "$SRC"/*; do
        ftp --ftp-create-dirs -T "$f" "$URL/$PACK/arcade_snd/$(basename "$f")"
    done
    echo "$(ls "$SRC" | wc -l) files in $PACK/arcade_snd"
    ;;
pull)
    need_ftp
    # (the game makes ux0:data/hotd-rewrithe and settings/ in main: missing, it never got that far)
    if ! listing=$(curl -s --connect-timeout 5 "$URL/$PACK/"); then
        echo "no $PACK on the console: the game files are not copied ($0 data) and the game never reached main" >&2
        exit 1
    fi
    echo "$listing" | grep -q 'vita_boot.txt' ||
        echo "no vita_boot.txt in $PACK: the game never reached main (it stopped while loading, before any log)"
    OUT=${2:-$BUILD/logs/$(date +%Y%m%d-%H%M%S)}
    mkdir -p "$OUT"
    n=0
    for f in $LOGS; do
        if ftp -f "$URL/$PACK/$f" -o "$OUT/$(basename "$f")" 2>/dev/null; then
            echo "got $f ($(ftp -s -I "$URL/$PACK/$f" 2>/dev/null | grep -i '^Last-Modified' | cut -d' ' -f2- | tr -d '\r'))"
            n=$((n + 1))
        else
            rm -f "$OUT/$(basename "$f")"
        fi
    done
    [ "$n" -gt 0 ] || echo "no log files on the console"
    for c in $(curl -s --connect-timeout 5 "$URL/$PACK/settings/" | grep -oE 'crash-[^ ]+\.txt' || true); do
        ftp -f "$URL/$PACK/settings/$c" -o "$OUT/$c" && echo "got settings/$c"
    done
    [ -z "${2:-}" ] && ln -sfn "$(basename "$OUT")" "$BUILD/logs/latest"
    dumps=$(curl -s --connect-timeout 5 "$URL/ux0:/data/" | grep -oE '[^ ]+\.psp2dmp(\.gz)?' || true)
    [ -n "$dumps" ] && { echo "crash dumps on the console ($0 get ux0:/data/<name>):"; echo "$dumps" | sed 's/^/  /'; }
    echo "logs in $OUT"
    ;;
ls)
    need_ftp
    p=${2:-$PACK/}
    curl -sS --connect-timeout 5 "$URL/${p%/}/"
    ;;
get)
    [ -n "${2:-}" ] || { echo "usage: $0 get <path> [dir]" >&2; exit 2; }
    need_ftp
    OUT=${3:-.}; mkdir -p "$OUT"
    ftp -f "$URL/$2" -o "$OUT/$(basename "$2")"
    echo "got $OUT/$(basename "$2")"
    ;;
flag)
    [ -n "${2:-}" ] || { echo "usage: $0 flag <name>" >&2; exit 2; }
    need_ftp
    ftp -T /dev/null "$URL/$PACK/$2"
    echo "$PACK/$2 made"
    ;;
unflag)
    [ -n "${2:-}" ] || { echo "usage: $0 unflag <name>" >&2; exit 2; }
    need_ftp
    ftp "$URL/" -Q "DELE $PACK/$2" -o /dev/null
    echo "$PACK/$2 deleted"
    ;;
flags)
    need_ftp
    curl -sS --connect-timeout 5 "$URL/$PACK/" | grep -E '\.txt$' | grep -vE 'vita_boot|stderr|stdout' || echo "no switch files"
    ;;
shot)
    need_ftp
    n=${2:-1}
    SHOTS=ux0:/picture
    mkdir -p "$BUILD/shots"
    names() { curl -s --connect-timeout 5 "$URL/${1// /%20}/" | tr -d '\r' |
              awk '{ $1 = $2 = $3 = $4 = $5 = $6 = $7 = $8 = ""; sub(/^ +/, ""); if ($0 != "." && $0 != "..") print }'; }
    # the pictures in a folder and in its subfolders, two levels down: "name<TAB>path"
    walk() {
        local e
        names "$1" | while IFS= read -r e; do
            case "$e" in
            '') ;;
            *.jpg|*.JPG|*.png|*.PNG|*.bmp|*.BMP) printf '%s\t%s\n' "$e" "$1/$e" ;;
            *.*) ;;
            *) [ "$2" -gt 0 ] && walk "$1/$e" $(($2 - 1)) ;;
            esac
        done
    }
    # newest last: the names carry the date and time
    list=$(walk "$SHOTS" 2 | sort | tail -n "$n" | cut -f2)
    [ -n "$list" ] || { echo "no pictures in $SHOTS" >&2; exit 1; }
    while IFS= read -r f; do
        out="$BUILD/shots/$(basename "$f")"
        ftp -f "$URL/${f// /%20}" -o "$out" && echo "got $out"
    done <<< "$list"
    ;;
run) send "launch $TITLE" || { echo "no vitacompanion at $IP: start the game on the console" >&2; exit 1; } ;;
stop) send destroy || { echo "no vitacompanion at $IP: close the game on the console" >&2; exit 1; } ;;
esac
