#!/bin/sh
# hd_pack_dir_check.sh BUILD_PC_DIR: where the game finds an HD texture pack (pc/src/gs/hdpack.c setup; docs/HD_PACK.md
# "Loading"). An install as the download makes it (the program copied into a folder with mods/textures/ beside it) and a
# made-up pack of one file (only its name is read: the index; nothing in it is ever drawn), started headless with the
# player's disc (RECVX_ISO; exit 77 without it) up to the title:
#   plain     from the program's folder: the pack beside the program
#   launcher  as RecompLauncher starts it (RECOMPLAUNCHER=1, RECOMPLAUNCHER_DATA, another current directory): the data
#             folder has no pack, so the one beside the program (0.9.0 found none and said nothing)
#   data      the same with a pack in the data folder's mods/textures as well: the data folder's
set -u
src=$(cd "$1" && pwd)/recvx
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "hd_pack_dir_check: RECVX_ISO not set: skipped"; exit 77; }
tmp=$(mktemp -d)
cleanup() { [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
fails=0
check() { if grep -aq "$2" "$1"; then echo "ok:   $3"; else echo "FAIL: $3"; fails=$((fails + 1)); fi; }
pack() { mkdir -p "$1/pack"; echo "HD texture packs go here" > "$1/README.txt"; : > "$1/pack/0123456789abcdef-fedcba9876543210-$2.dds"; }
g=$tmp/game
mkdir -p "$g/mods/textures" "$tmp/elsewhere"
cp "$src" "$g/recvx"   # (a copy, not a link: the program's folder is where the file is)
pack "$g/mods/textures" 00002213
# run NAME DIR [env...]: from DIR to the title and out
run() {
    n=$1; d=$2; shift 2
    (cd "$d" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_UPDATE_CHECK=0 RECVX_IMPORT_ASK=0 RECVX_CHD_ASK=0 \
        RECVX_EXIT_FRAME=${EXIT_FRAME:-120} "$@" timeout -s KILL 300 "$g/recvx" "$iso" --skip-intro --size 640x480 > "$tmp/$n.txt" 2>&1)
}
run plain "$g"
check "$tmp/plain.txt" "hd textures: 1 replacements in mods/textures " "plain start: the pack beside the program"
run launcher "$tmp/elsewhere" RECOMPLAUNCHER=1 RECOMPLAUNCHER_DATA="$g/recompdata"
check "$tmp/launcher.txt" "hd textures: 1 replacements in $g/mods/textures " "RecompLauncher, no pack in its data folder: the one beside the program"
pack "$g/recompdata/mods/textures" 00002214
: > "$g/recompdata/mods/textures/pack/0123456789abcdef-fedcba9876543211-00002214.dds"
run data "$tmp/elsewhere" RECOMPLAUNCHER=1 RECOMPLAUNCHER_DATA="$g/recompdata"
check "$tmp/data.txt" "hd textures: 2 replacements in mods/textures " "RecompLauncher, a pack in its data folder: that one"
[ $fails = 0 ] && echo "hd_pack_dir_check: all passed" || { echo "hd_pack_dir_check: $fails failed (KEEP=1 keeps $tmp)"; exit 1; }
