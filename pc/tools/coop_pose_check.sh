#!/bin/bash
# Two-instance co-op check (issue 5): an enemy the room script holds in its event pose stays in it when it changes hands. In
# 3/5 (RM_3050) enemy record 0 is a zombie the room's entry event pauses for good (MotionPauseSet: mode0 5, on the room's
# motion set). Both are in the room, the host runs the enemies; at SCENE (900) the host's game stops them as a scene does
# (RECVX_COOP_SCENE) and hands them to the joiner (leaving); that zombie goes without its state (its upper half's does not
# fit). It fails unless the joiner keeps it in mode 5 (RECVX_COOP_ENEPOS), and neither side crashes. Main before: the joiner
# put it back to standing (mode 1) - the zombie AI on the room's set, whose walk motions 40 and 41 are empty: a walk type of
# 2 or 4 (rand) crashed bhEne01_MV00 (integer division by zero) at its next stop, in the game running it and, when that one
# was gone, in the other.
# dead: in the same room the host dies at SCENE and stays at its game over screen; the joiner plays on. It fails unless the zombies the
# room's scripts act on (1 to 4) go to the joiner's game and stay there. Main before: the joiner gave them back at once (the host's), the
# host's game, standing still, gave them away again, thousands of hand-overs a minute, and the zombies hardly moved.
# 300 frames later the joiner dies too: both games stand still, and neither gives them to the other then (before: thousands as well).
# retry: the host dies there and continues, the joiner still in the room. It fails if an enemy waits out the 10 s without a snapshot.
# Before: the joiner claimed what it ran, then loaded the room again with the host's state; nobody ran them.
#   pc/tools/coop_pose_check.sh OUT [PORT] [SCENE]
# Environment: RECVX_ISO (disc image), RECVX_BIN (host, default build/pc/recvx), RECVX_BIN2 (joiner, default RECVX_BIN), RECVX_TIMEOUT (s, 600).
# Needs a network namespace of its own: unshare -rn sh -c 'ip link set lo up; pc/tools/coop_pose_check.sh OUT'
out=$1; port=${2:-48495}; scene=${3:-900}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT [PORT] [SCENE]"; exit 2; }
[ -e "$out" ] && { echo "$out exists"; exit 2; }
newgame="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
mkdir -p "$out/host/save" "$out/guest/save" "$out/dead/host/save" "$out/dead/guest/save" "$out/retry/host/save" "$out/retry/guest/save" "$out/mods"
run() {   # run DIR BIN exitframe args...
    local d=$1 b=$2 x=$3; shift 3
    printf "show_fps = 0\ncoop_follow = 0\n" > "$d/save/recvx.ini"
    SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$out/mods" \
    RECVX_EXIT_FRAME=$x RECVX_COOP_ENEPOS="$(seq -s, $((scene + 200)) 50 $((scene + 1000)))" \
    env ${INF-RECVX_INF_HEALTH=1} timeout -s KILL ${RECVX_TIMEOUT:-600} "$b" "$iso" --skip-intro --legacy-menu --size 320x240 --vanilla --save-dir "$d/save" --coop-conn direct "$@" > "$d/log.txt" 2>&1
    echo $? > "$d/exit"
}
RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$newgame" RECVX_TELEPORT=1:3:5:0 RECVX_COOP_SCENE="$scene:200:300" run "$out/host" "$bin" $((scene + 1100)) --coop-host "$port" &
sleep 2
run "$out/guest" "${RECVX_BIN2:-$bin}" $((scene + 1200)) --coop-join "127.0.0.1:$port#TEST-KEYS" &
d=$out/dead
INF= RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$newgame" RECVX_TELEPORT=1:3:5:0 RECVX_HP="$scene:-1" run "$d/host" "$bin" $((scene + 1100)) --coop-host "$((port + 1))" &
sleep 2
INF= RECVX_HP="$(seq -s, -f '%.0f:160' 300 20 $((scene + 280))),$((scene + 300)):-1" run "$d/guest" "${RECVX_BIN2:-$bin}" $((scene + 1200)) --coop-join "127.0.0.1:$((port + 1))#TEST-KEYS" &
r=$out/retry
INF= RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$newgame$(for f in $(seq $scene 40 $((scene + 1000))); do printf ',%d:cross,%d:-' $f $((f + 3)); done)" \
    RECVX_TELEPORT=1:3:5:0 RECVX_RETRY=700 RECVX_HP="$scene:-1" run "$r/host" "$bin" $((scene + 1100)) --coop-host "$((port + 2))" &
sleep 2
run "$r/guest" "${RECVX_BIN2:-$bin}" $((scene + 1200)) --coop-join "127.0.0.1:$((port + 2))#TEST-KEYS" &
wait
h=$out/host/log.txt; g=$out/guest/log.txt; fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
check "neither side crashed" "[ \$(cat $out/host/exit) = 0 ] && [ \$(cat $out/guest/exit) = 0 ] && ! grep -q 'fatal signal' $h $g"
check "the host's scene gave the posed zombie away" "grep -q 'own: enemy 0 (id 1) handed to the partner.s game (our game stops its enemies) .*(mode 5\.' $h"
check "the joiner took it" "grep -q 'own: enemy 0 is ours now' $g"
# the joiner's samples of slot 0 (slot:type.look@x,z,hp,mode0[,flags]) from 200 frames after the scene on: all mode0 5
m=$(grep -o 'coop: test: enemies in 3/5 at host frame [0-9]*:.* 0:[^ ]*' $g | sed 's/.* 0:[^@]*@[^,]*,[^,]*,[^,]*,\([0-9]*\).*/\1/')
check "the joiner keeps it in its event pose (mode0 of its samples: $(echo $m))" "[ -n \"\$m\" ] && ! echo \"\$m\" | grep -qv '^5\$'"
h=$d/host/log.txt; g=$d/guest/log.txt; n=$(grep -c 'handed to the partner' $h); k=$(grep -c "scripts act on: the host's" $g)
check "dead: neither side crashed" "[ \$(cat $d/host/exit) = 0 ] && [ \$(cat $d/guest/exit) = 0 ] && ! grep -q 'fatal signal' $h $g"
check "dead: the host's zombies go to the joiner's game and stay there ($n handed over, $k given back)" "[ $n -ge 2 ] && [ $n -le 12 ] && [ $k -le 4 ]"
h=$r/host/log.txt; g=$r/guest/log.txt; n=$(grep -c 'no snapshot of it for 10 s' $h)
check "retry: neither side crashed" "[ \$(cat $r/host/exit) = 0 ] && [ \$(cat $r/guest/exit) = 0 ] && ! grep -q 'fatal signal' $h $g"
check "retry: the host came back into the joiner's room" "grep -q 'own: room 3/5 loaded, the guest in it already' $h && [ \$(grep -c 'joined the host.s game (stage 3 room 5)' $g) -ge 1 ]"
check "retry: every enemy is run by one of the two games ($n waited 10 s for a snapshot)" "[ $n = 0 ]"
exit $fail
