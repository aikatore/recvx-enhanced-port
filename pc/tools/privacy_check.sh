#!/bin/sh
# privacy_check.sh BUILD_PC_DIR: what a player posts holds neither their keys nor their name. Headless games with the
# player's disc (RECVX_ISO; exit 77 without it):
#   keys   a recvx.ini from before recvx.key, with coop_player_key and hub_identity in it (src/host/config.c key_load): after
#          a start both are in recvx.key (mode 600, the same values) and gone from recvx.ini, whose other lines are byte for
#          byte as before; a second start changes neither file. A new install's recvx.ini never has them, its name is Player
#   crash  RECVX_TEST_CRASH with the home folder set to the run's: recvx-crash.log and recvx.log's backtrace name the
#          program without its folders, the kept messages say "~" for the home folder (src/host/log.c)
set -u
bin=$(cd "$1" && pwd)/recvx
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "privacy_check: RECVX_ISO not set: skipped"; exit 77; }
tmp=$(mktemp -d)
cleanup() { [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
fails=0
check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); fi; }
# run NAME [env...]: a headless start in $tmp/NAME (the home folder too), to the title and out
run() {
    d=$tmp/$1; shift
    mkdir -p "$d/save" "$d/mods"
    (cd "$d" && env HOME="$d" SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_UPDATE_CHECK=0 \
        RECVX_MODS="$d/mods" RECVX_EXIT_FRAME=300 "$@" timeout -s KILL 600 "$bin" "$iso" --skip-intro --size 640x480 --save-dir "$d/save" --log > "$d/out.txt" 2>&1) 2>/dev/null   # (the shell's own line about the crash)
}
sums() { (cd "$1" && sha256sum recvx.ini recvx.key && { stat -c '%a %Y %n' recvx.ini recvx.key 2>/dev/null || stat -f '%Lp %m %N' recvx.ini recvx.key; }); }   # (GNU, macOS)

# keys
run new
s=$tmp/new/save
check "$([ -f "$s/recvx.key" ] && ! grep -Eq 'coop_player_key|hub_identity' "$s/recvx.ini" && echo 1 || echo 0)" "new install: the secret in recvx.key, not in recvx.ini"
check "$(grep -q '^coop_name = Player$' "$s/recvx.ini" && echo 1 || echo 0)" "new install: the co-op name is Player"
k1=$(printf '%064d' 0 | tr 0 5); k2=$(printf '%064d' 0 | tr 0 c)
mkdir -p "$tmp/old/save"
{ sed -n '1,20p' "$s/recvx.ini"; echo "coop_player_key = $k1"; echo "hub_key = my.hub:48400 $k2"; echo "hub_identity = $k2"; sed -e '1,20d' -e 's/^coop_name = .*/coop_name = Somebody/' "$s/recvx.ini"; } > "$tmp/old/save/recvx.ini"
grep -Ev '^(coop_player_key|hub_identity) ' "$tmp/old/save/recvx.ini" > "$tmp/old.rest"
run old
s=$tmp/old/save
check "$(cmp -s "$tmp/old.rest" "$s/recvx.ini" && echo 1 || echo 0)" "older install: the two lines gone from recvx.ini, the others byte for byte (the name, a custom hub's public key too)"
check "$([ "$(sort "$s/recvx.key" 2>/dev/null)" = "$(printf 'coop_player_key = %s\nhub_identity = %s\n' "$k1" "$k2")" ] && echo 1 || echo 0)" "older install: recvx.key has both values"
check "$([ "$(stat -c %a "$s/recvx.key" 2>/dev/null || stat -f %Lp "$s/recvx.key")" = 600 ] && echo 1 || echo 0)" "older install: recvx.key is the owner's alone (600)"
sums "$s" > "$tmp/old.sums"
sleep 1
run old
check "$(sums "$s" | cmp -s - "$tmp/old.sums" && echo 1 || echo 0)" "older install: a second start changes neither file"

# crash
run crash RECVX_TEST_CRASH=null:120
d=$tmp/crash
check "$([ -s "$d/recvx-crash.log" ] && echo 1 || echo 0)" "crash: recvx-crash.log written"
check "$(grep -q '^recvx([a-zA-Z0-9_]*+0x[0-9a-f]*) \[0x[0-9a-f]*\]$' "$d/recvx-crash.log" && echo 1 || echo 0)" "crash: backtrace lines name recvx"
check "$(grep -Fq '~/save' "$d/recvx-crash.log" && echo 1 || echo 0)" "crash: the home folder is ~ in the last messages"
check "$(grep -Fq "$tmp" "$d/recvx-crash.log" && echo 0 || echo 1)" "crash: no folder of the run in recvx-crash.log"
check "$(sed -n '/^backtrace:/,$p' "$d/recvx.log" | grep -q / && echo 0 || echo 1)" "crash: no path in recvx.log's backtrace"

[ $fails = 0 ] && echo "privacy_check: all ok" || echo "$fails failures"
[ $fails = 0 ]
