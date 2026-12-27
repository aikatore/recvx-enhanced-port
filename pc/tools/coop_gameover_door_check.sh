#!/bin/bash
# Two-instance co-op check ("Game over: Both", docs/COOP.md): one player dies every 450 frames, the other, alive, keeps walking through
# doors (RECVX_MONKEY 1), so some fall in the first frames of its own, shared, game over. No door may start there: the next
# room was read over the game over screen's memory (crashes in bhSetMotion, bhMnbBinRealize, 2 of 4 runs before the fix).
#   A, B  the host dies, the guest walks (two seeds); C, D  the other way
# About 4 minutes. Run it under unshare -rn.
#   pc/tools/coop_gameover_door_check.sh OUT [PORT]        OUT must not exist
# Environment: RECVX_ISO (disc image), RECVX_BIN (host, default build/pc/recvx), RECVX_BIN2 (guest, default RECVX_BIN).
out=$1; port=${2:-48531}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}; bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] && mkdir "$out" || { echo "usage: $0 OUT [PORT] (OUT must not exist)"; exit 2; }
ng="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
press=$(for ((f = 700; f < 9000; f += 14)); do printf ',%d:cross,%d:-' $f $((f + 3)); done)
hp=$(for ((f = 900; f < 9000; f += 450)); do printf '%d:-1,' $f; done)
fail=0
run() {   # run DIR BIN args... (the caller exports the test aids)
    local d=$1 b=$2; shift 2
    mkdir -p "$d/save"
    printf 'show_fps = 0\ncoop_follow = 0\ncoop_gameover = 1\nskip_doors = 1\n' > "$d/save/recvx.ini"
    SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
    timeout -s KILL 100 "$b" "$iso" --skip-intro --size 320x240 --save-dir "$d/save" --coop-conn direct "$@" > "$d/log.txt" 2>&1
}
as() { if [ "$1" = dies ]; then export RECVX_HP=${hp%,}; else export RECVX_INF_HEALTH=1 RECVX_SKIP_CINE=5 RECVX_MONKEY=$2:8:1; press=; fi; }
pair() {   # pair NAME PORT HOST GUEST SEED
    (as $3 $5; export RECVX_COOP_CODE=TEST-KEYS RECVX_TELEPORT=60:0:6:0 RECVX_RETRY=400 RECVX_INPUT="$ng$press"
     run "$out/$1/host" "$bin" --coop-host $2) 2>/dev/null &
    sleep 9
    (as $4 $5; export RECVX_TELEPORT=30:0:6:0 RECVX_INPUT="1:-$press"
     run "$out/$1/guest" "${RECVX_BIN2:-$bin}" --coop-join "127.0.0.1:$2#TEST-KEYS") 2>/dev/null &
    wait
    local w=host n; [ $4 = walks ] && w=guest
    n=$(grep -ac "the partner's game is over, ours too" "$out/$1/$w/log.txt")
    if grep -aq "fatal signal" "$out/$1"/*/log.txt; then echo "FAIL: $1: a crash"; fail=1
    elif [ "$n" -lt 1 ]; then echo "FAIL: $1: no shared game over came"; fail=1
    else echo "ok:   $1: $n shared game overs, $(grep -ac 'door: to' "$out/$1/$w/log.txt") doors, no crash"; fi
}
pair A $port dies walks 11; pair B $((port + 1)) dies walks 12
pair C $((port + 2)) walks dies 21; pair D $((port + 3)) walks dies 22
exit $fail
