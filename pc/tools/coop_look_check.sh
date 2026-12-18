#!/bin/bash
# Two-instance co-op check (protocol 64, docs/COOP.md "PoseExt"): the partner's imported look. Reported against 0.9.0: imported
# models (Umbrella / Darkside Chronicles) showed in the co-op hub but the partner turned into Claire in the game - an import
# went on the wire as the character played (its index in the sender's list means nothing to the receiver, whose list is in
# the order it imported its games). Now PoseExt.look carries the import's key and the receiver draws it when it has it too.
# Both players' "Character Model" is their first import (coop_char 68); the host teleports to 3/5, the guest joins it there:
#   K  host: Darkside only; guest: Umbrella and Darkside. The host's import is at another index in the guest's list: the guest
#      shows it (its own index: player-2 model 4 + ACTOR_MODELS + k), not the guest's import at the host's index. The host
#      lacks the guest's Umbrella model: it shows the guest as played (model 0)
#   M  host: Umbrella and Darkside; guest: Darkside only. The guest lacks the host's import: as played (model 0)
#   L  as K, the guest in the lobby (its LOBBY from the title, the host starting a new game): its preview of the partner
#      shows the host's import (lobby_glue.c pv_set; before: "a player model", Claire)
# Checks: each side's own look is its import, the partner's as above (in the lobby's preview too), neither side crashed. About a minute.
#   pc/tools/coop_look_check.sh OUT [PORT]
# Environment: RECVX_IMPORT_MODS (a mods folder whose import/ holds umbrella/ and darkside/; read only: linked), RECVX_ISO,
# RECVX_BIN (host), RECVX_BIN2 (guest, default RECVX_BIN), RECVX_TIMEOUT (s, 600).
# Needs a network namespace of its own: unshare -rn sh -c 'ip link set lo up; pc/tools/coop_look_check.sh OUT'
out=$1; port=${2:-48541}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
imp=${RECVX_IMPORT_MODS:-$root/mods}/import
[ -n "$out" ] || { echo "usage: $0 OUT [PORT]"; exit 2; }
[ -e "$out" ] && { echo "$out exists"; exit 2; }
[ -d "$imp/umbrella" ] && [ -d "$imp/darkside" ] || { echo "skipped: no Umbrella and Darkside imports in $imp (RECVX_IMPORT_MODS)"; exit 0; }
lobby="100:down,103:-,106:down,109:-,112:down,115:-,118:down,121:-,130:cross,133:-"
newgame="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
mkdir -p "$out/both/import" "$out/ds/import"
ln -s "$imp/umbrella" "$out/both/import/umbrella"; ln -s "$imp/darkside" "$out/both/import/darkside"; ln -s "$imp/darkside" "$out/ds/import/darkside"
fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
run() {   # run DIR BIN MODS args...
    local d=$1 b=$2 m=$3; shift 3
    mkdir -p "$d/save"
    printf "show_fps = 0\ncoop_follow = 0\ncoop_char = 68\n" > "$d/save/recvx.ini"
    SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$m" RECVX_EXIT_FRAME=${exitf:-2000} \
    timeout -s KILL ${RECVX_TIMEOUT:-600} "$b" "$iso" --skip-intro --legacy-menu --size 320x240 --vanilla --save-dir "$d/save" --coop-conn direct "$@" > "$d/log.txt" 2>&1
    echo $? > "$d/exit"
}
pair() {   # pair NAME PORT HOSTMODS GUESTMODS [GUESTINPUT: the lobby, the host in 0/0]
    if [ -n "$5" ]; then RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$newgame" exitf=900 run "$out/$1/host" "$bin" "$3" --coop-host "$2" &
    else RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$newgame" RECVX_TELEPORT=1:3:5:0 run "$out/$1/host" "$bin" "$3" --coop-host "$2" & fi
    sleep 2
    if [ -n "$5" ]; then RECVX_INPUT="$5" exitf=900 run "$out/$1/guest" "${RECVX_BIN2:-$bin}" "$4" --coop-join "127.0.0.1:$2#TEST-KEYS" &
    else run "$out/$1/guest" "${RECVX_BIN2:-$bin}" "$4" --coop-join "127.0.0.1:$2#TEST-KEYS" & fi
}
pair K "$port" "$out/ds" "$out/both"
pair M "$((port + 1))" "$out/both" "$out/ds"
pair L "$((port + 2))" "$out/ds" "$out/both" "$lobby"
wait
for n in K M; do
    h=$out/$n/host/log.txt; g=$out/$n/guest/log.txt
    check "$n: neither side crashed" "[ \$(cat $out/$n/host/exit) = 0 ] && [ \$(cat $out/$n/guest/exit) = 0 ] && ! grep -q 'fatal signal' $h $g"
    check "$n: the guest joined" "grep -q 'joined the host.s game (stage 3 room 5)' $g"
    check "$n: each side wears its own import" "grep -q '^actor: .* loaded' $h && grep -q '^actor: .* loaded' $g"
done
h=$out/K/host/log.txt; g=$out/K/guest/log.txt
k=$(grep -o "coop: the partner's look: our import [0-9]*" $g | head -1 | grep -o '[0-9]*$')
name=$(grep -o "coop: the partner's look: our import [0-9]* (.*)" $g | head -1 | sed 's/^[^(]*(\(.*\))$/\1/')
check "K: the guest finds the host's import in its own list (import ${k:-none}: $name), at another index than the host's" "[ -n \"$k\" ] && [ \"$k\" != 0 ]"
check "K: it is the model the host wears" "[ -n \"\$name\" ] && grep -qF \"actor: \$name loaded\" $h"
check "K: the guest shows it (player-2 model $((66 + ${k:-0})))" "[ -n \"$k\" ] && grep -q 'coop: loaded player-2 model $((66 + ${k:-0})) ' $g"
check "K: the host lacks the guest's import: as played" "grep -q 'partner.s look is an import we do not have' $h && grep -q 'coop: loaded player-2 model 0 ' $h"
h=$out/M/host/log.txt; g=$out/M/guest/log.txt
check "M: the guest lacks the host's import: as played" "grep -q 'partner.s look is an import we do not have' $g && grep -q 'coop: loaded player-2 model 0 ' $g"
check "M: the host finds the guest's import" "grep -q \"coop: the partner's look: our import\" $h && ! grep -q 'coop: loaded player-2 model 0 ' $h"
g=$out/L/guest/log.txt
check "L: neither side crashed" "[ \$(cat $out/L/host/exit) = 0 ] && [ \$(cat $out/L/guest/exit) = 0 ] && ! grep -q 'fatal signal' $out/L/host/log.txt $g"
check "L: the guest's lobby shows the host's import ($name)" "[ -n \"\$name\" ] && grep -qF \"lobby: preview 1 shows \$name\" $g"
exit $fail
