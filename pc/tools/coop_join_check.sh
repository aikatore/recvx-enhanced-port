#!/bin/bash
# Two-instance co-op check (docs/COOP.md "Test aids"): a guest joins a new game during its opening in 0/0. The host's game
# state went only while the host was in control, and 0/0 opens with the prologue, "If I were equipped with a lighter..."
# (a message that waits for a button) and the status screen it opens: the guest waited for minutes, and for good while the
# message stayed open. Now the state goes from a game's start until its first control (coop_glue.c blob_now) too. The host
# never presses a button after the start here. Pairs at once:
#   N  a new game from the title; the guest is in the session before it starts
#   L  the same; the guest joins with F3 at ~1700, while the host's message is open
# With RECVX_BIORAND_MODS (a mods folder holding a BioRand pack in biorand/) also the reported case, a BioRand game from the
# lobby's START (the pack gives the start inventory in 0/0's entry script):
#   B  the guest is in the lobby at START;   BL  the guest joins with F3 at ~1700
# Checks: the host sends its state while in 0/0's opening, the guest joins 0/0 with the new-game inventory (BioRand: the
# pack's start inventory, given once: as many items from events as the host's new game had), neither side crashed.
# About 2 minutes.
#   pc/tools/coop_join_check.sh OUT [PORT]
# Environment: RECVX_ISO (disc image), RECVX_BIN (host), RECVX_BIN2 (guest, default RECVX_BIN), RECVX_BIORAND_MODS (optional).
out=$1; port=${2:-48431}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT [PORT]"; exit 2; }
[ -e "$out" ] && { echo "$out exists"; exit 2; }
newgame="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
lobby="100:down,103:-,106:down,109:-,112:down,115:-,118:down,121:-,130:cross,133:-"
start="200:down,203:-,208:down,211:-,216:down,219:-,224:down,227:-,232:down,235:-,240:cross,243:-"
fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
run() {   # run DIR MODS INI args...
    local d=$1 m=$2 ini=$3; shift 3
    mkdir -p "$d/save"
    printf "show_fps = 0\n$ini" > "$d/save/recvx.ini"
    SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$m" RECVX_EXIT_FRAME=2700 \
    timeout -s KILL ${RECVX_TIMEOUT:-600} "$([ "${d##*/}" = guest ] && echo "${RECVX_BIN2:-$bin}" || echo "$bin")" "$iso" --skip-intro --legacy-menu --size 320x240 --vanilla --save-dir "$d/save" --coop-conn direct "$@" > "$d/log.txt" 2>&1
    echo $? > "$d/exit"
}
pair() {   # pair NAME PORT MODS HOSTINI HOSTINPUT LATE(0: in the session from the start; else the F3 join's hand-off)
    local o=$out/$1 p=$2 m=$3 hi=$4 hin=$5 late=$6
    RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$hin" run "$o/host" "$m" "$hi" --coop-host "$p" &
    sleep 2
    if [ "$late" = 0 ]; then RECVX_INPUT="$([ "$m" = "$out/mods" ] || echo "$lobby")" run "$o/guest" "$m" "" --coop-join "127.0.0.1:$p#TEST-KEYS" &
    else RECVX_TEST_JOIN=$late run "$o/guest" "$m" "coop_join = 127.0.0.1:$p#TEST-KEYS\n" & fi
}
mkdir -p "$out/mods"
pair N "$port" "$out/mods" "" "$newgame" 0
pair L "$((port + 1))" "$out/mods" "" "$newgame" 1700
if [ -n "$RECVX_BIORAND_MODS" ]; then   # the lobby's START THE GAME with the BioRand rule on (the title's NEW GAME is no BioRand game)
    pair B "$((port + 2))" "$RECVX_BIORAND_MODS" "difficulty_select = 0\ncoop_skip_sync = 0\nbiorand = 1\n" "$lobby,$start" 0
    pair BL "$((port + 3))" "$RECVX_BIORAND_MODS" "difficulty_select = 0\ncoop_skip_sync = 0\nbiorand = 1\n" "$lobby,$start" 1700
fi
wait
for n in N L $([ -n "$RECVX_BIORAND_MODS" ] && echo B BL); do
    h=$out/$n/host/log.txt; g=$out/$n/guest/log.txt
    check "$n: neither side crashed" "[ \$(cat $out/$n/host/exit) = 0 ] && [ \$(cat $out/$n/guest/exit) = 0 ] && ! grep -q 'fatal signal' $h $g"
    check "$n: the host sends its state in 0/0's opening" "grep -q 'sent the game state (stage 0 room 0)' $h"
    check "$n: the guest joins 0/0 with the new-game inventory" \
          "grep -q 'joined the host.s game (stage 0 room 0)' $g && grep -q 'no game of our own: starting with the new-game inventory' $g"
done
for n in $([ -n "$RECVX_BIORAND_MODS" ] && echo B BL); do
    h=$out/$n/host/log.txt; g=$out/$n/guest/log.txt
    check "$n: a BioRand game" "grep -q 'biorand: this game plays BioRand' $h"
    check "$n: the guest gets the pack's start inventory once" \
          "[ \$(grep -c 'start inventory from the pack.s room 0/0' $g) = 1 ] && [ \$(grep -c 'coop: an event gave us' $g) = \$(grep -c 'coop: an event gave us' $h) ]"
done
exit $fail
