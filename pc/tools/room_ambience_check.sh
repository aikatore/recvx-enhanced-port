#!/bin/sh
# room_ambience_check.sh BUILD_PC_DIR: a room's background SE (its MIDI ambience on port 0, BGSeOn2 in the entry script)
# starts when the room before faded its own out at the door (sdfunc.c StopThePsgSound / PcStopFadingBgSe). Headless
# games with the player's disc (RECVX_ISO; exit 77 without it), RECVX_TRACE_SND for the sound driver's commands:
#   airport  Chris in the airport office 8/0 (BG SE 0x1C, faded out by BGSeOff2 when a door starts) through its door
#            to the submarine dock 8/5 (BG SE 0x0A): port 0 must start in 8/5 (SdrBgmReq "20 00 03 ...")
#   stairs   the palace passage 1/10 with ev_flg 163 (set in the office 1/9: its wind, BG SE 0x04), the stairs' event
#            (its BGSeOff2(0)) into the residence's front garden 2/0, which asks for 0x04 again: port 0 must start there
# Before the fix both rooms stayed silent: the next room's sound pack was read while the door's fade-out still ran, and
# StopBackGroundSeEx cleared the BG SE the room had just asked for.
set -u
bin=$(cd "$1" && pwd)/recvx
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "room_ambience_check: RECVX_ISO not set: skipped"; exit 77; }
tmp=$(mktemp -d)
cleanup() { [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
fails=0
check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); fi; }
# a new game (legacy menu), then from frame 500 the action button every 40 frames and a short left turn every 160
in="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
f=500
while [ $f -lt 1800 ]; do
    if [ $(( (f - 500) % 160 )) = 120 ]; then in="$in,$f:left,$((f + 6)):-"; else in="$in,$f:cross,$((f + 3)):-"; fi
    f=$((f + 40))
done
# run NAME [env...]: a headless game in $tmp/NAME
run() {
    d=$tmp/$1; shift
    mkdir -p "$d/save" "$d/mods"
    env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
        RECVX_TRACE_SND=1 RECVX_INPUT="$in" RECVX_EXIT_FRAME=1500 "$@" \
        timeout -s KILL 600 "$bin" "$iso" --skip-intro --size 640x480 --legacy-menu --save-dir "$d/save" > "$d/log.txt" 2>&1
}
# started ROOM LOG: port 0 got a bank 3 sequence while in that room (from its first entry to the next room's load)
started() { awk -v r="room: $1 ready" 'index($0, r) { s++; next } s == 1 && /^room: RM_/ { s++ } s == 1 && /^tsnd: 20 00 03 / { ok = 1 } END { print ok + 0 }' "$2"; }
entered() { grep -aq "room: $1 ready" "$2" && echo 1 || echo 0; }

run airport RECVX_PLAYER=1 RECVX_TELEPORT=1:8:0:0 RECVX_WARP=8:0:100:0:30:0
check "$(entered RM_8050 "$tmp/airport/log.txt")" "airport: through the office's door into the submarine dock (8/5)"
check "$(started RM_8050 "$tmp/airport/log.txt")" "airport: the submarine dock's background SE starts"

run stairs RECVX_FLAGS=1:163 RECVX_TELEPORT=1:1:10:0 RECVX_WARP=1:10:60:12:18:0
check "$(entered RM_2000 "$tmp/stairs/log.txt")" "stairs: down the passage's stairs into the front garden (2/0)"
check "$(started RM_2000 "$tmp/stairs/log.txt")" "stairs: the front garden's background SE starts"

[ $fails = 0 ] && echo "room_ambience_check: all passed" || echo "room_ambience_check: $fails failed"
[ $fails = 0 ]
