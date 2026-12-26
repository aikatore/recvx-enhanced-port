#!/bin/bash
# The co-op crashes of the playtests with random players (pc/tools/playtest.py --coop), each as a scripted session of two games:
#   triangle-*, start-*   the host changes rooms again and again while the guest opens and closes its map or status screen at its
#            own pace. The guest follows only with no screen up or opening (coop_glue.c follow): in the few frames between the button
#            and the screen the follow's door ran together with the screen and freed the room under it (crashes in bhExitMap, StatusMain)
#   jump     the host leaves the barracks (0/6, randomized enemies) as its Hunters jump to a ledge: the guest's game takes them in the jump, with the
#            ledge's record (coop_own.c own_types atr; kept as the guest's own before, NULL: a crash in en05 MV07)
#   ghost    (no crash) the host spawns a Hunter (F2), goes out and in while the guest stays, and spawns a Bandersnatch: the guest's Hunter,
#            which the host's fresh load of the room does not have, goes, and the guest has the Bandersnatch in its slot (coop_own.c hin_answer).
#            Before, the Hunter stood there frozen and the Bandersnatch was invisible to the guest
# About 3 minutes.
#   pc/tools/coop_crash_cases_check.sh OUT [PORT]
# Environment: RECVX_ISO (disc image), RECVX_BIN (host, default build/pc/recvx), RECVX_BIN2 (guest, default RECVX_BIN).
out=$1; port=${2:-48481}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT [PORT]"; exit 2; }
ng="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
fail=0
run() {   # run DIR BIN exitframe args...
    local d=$1 b=$2 x=$3; shift 3
    mkdir -p "$d/save"; printf "show_fps = 0\n${INI:-coop_follow = 1}\n" > "$d/save/recvx.ini"
    SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_EXIT_FRAME=$x RECVX_INF_HEALTH=1 \
    RECVX_SKIP_CINE=1 timeout -s KILL 300 "$b" "$iso" --skip-intro --legacy-menu --size 320x240 --vanilla --save-dir "$d/save" --coop-conn direct "$@" > "$d/log.txt" 2>&1
    echo $? > "$d/exit"
}
tp=30:3:7:0; for ((i = 0; i < 30; i++)); do tp+=",60:0:$((i % 2 ? 7 : 6)):0"; done
i=0
for c in triangle:23 triangle:29 start:23 start:29; do
    b=${c%:*}; p=${c#*:}; o=$out/$b-$p; q=$((port + i)); i=$((i + 1)); mkdir -p "$o"
    in=1:-; for ((k = 700; k < 3700; k += p)); do in+=",$k:$b,$((k + 4)):-"; done
    RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$ng" RECVX_TELEPORT=$tp run "$o/host" "$bin" 4000 --coop-host "$q" &
    (sleep 2; RECVX_INPUT="$in" run "$o/guest" "${RECVX_BIN2:-$bin}" 3800 --coop-join "127.0.0.1:$q#TEST-KEYS") &
done
o=$out/jump; q=$((port + i)); mkdir -p "$o"
INI="enemy_random = 1\nenemy_seed = 88119" RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$ng" RECVX_TELEPORT=30:0:6:0 RECVX_COOP_JUMP=1300 run "$o/host" "$bin" 1700 --coop-host "$q" &
(sleep 2; INI="coop_follow = 0" RECVX_TELEPORT=30:0:6:0 run "$o/guest" "${RECVX_BIN2:-$bin}" 1800 --coop-join "127.0.0.1:$q#TEST-KEYS") &
o=$out/ghost; q=$((port + i + 1)); mkdir -p "$o"
RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$ng" RECVX_TELEPORT=60:0:6:0,500:0:7:0,250:0:6:0 RECVX_SPAWN=200:5@300,1000:9@200 run "$o/host" "$bin" 3200 --coop-host "$q" &
(sleep 2; INI="coop_follow = 0" RECVX_TELEPORT=60:0:6:0 RECVX_COOP_ENEPOS=700,1540 run "$o/guest" "${RECVX_BIN2:-$bin}" 3200 --coop-join "127.0.0.1:$q#TEST-KEYS") &
wait
g=$(grep 'test: enemies in 0/6' "$out/ghost/guest/log.txt")
if [ "$(cat "$out/ghost/host/exit" "$out/ghost/guest/exit" | tr '\n' ' ')" = "0 0 " ] && head -1 <<< "$g" | grep -q ' 30:5\.' && tail -1 <<< "$g" | grep -q ' 30:9\.'; then echo "ok:   ghost"
else echo "FAIL: ghost: the guest has$(tail -1 <<< "$g" | cut -d: -f5-)"; fail=1; fi
g=$out/jump/guest/log.txt; n=$(grep -c '(id 5) comes from the partner.s game (it leaves)' "$g")
if [ "$(cat "$out/jump/host/exit" "$out/jump/guest/exit" | tr '\n' ' ')" = "0 0 " ] && [ "$n" -ge 1 ]; then echo "ok:   jump ($n Hunters)"
else echo "FAIL: jump: $n Hunters came with their state, exits $(cat "$out/jump/host/exit" "$out/jump/guest/exit" | tr '\n' ' ') $(grep -am1 'fatal' "$g")"; fail=1; fi
for o in "$out"/triangle-* "$out"/start-*; do
    n=$(grep -c 'following the host to stage 0' "$o/guest/log.txt")
    if [ "$(cat "$o/host/exit" "$o/guest/exit" | tr '\n' ' ')" = "0 0 " ] && [ "$n" -ge 3 ]; then echo "ok:   $(basename "$o") ($n rooms followed)"
    else echo "FAIL: $(basename "$o"): $n rooms followed, exits $(cat "$o/host/exit" "$o/guest/exit" | tr '\n' ' ') $(grep -ahm1 'fatal' "$o"/*/log.txt)"; fail=1; fi
done
exit $fail
