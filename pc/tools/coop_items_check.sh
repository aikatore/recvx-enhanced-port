#!/bin/bash
# Two-instance co-op check (docs/COOP.md "Saved partner inventories", "Rejoin after a crash"): the guest's items survive the
# host's save, a new session from it, and a rejoin. Session 1: a new game in 0/4 (no enemies), the guest's bag set (RECVX_BAG),
# the host saves (save file 1, with its partners file); session 2 (both started again with session 1's save folders, so the
# same player ids): the host starts save 1 from the lobby's START, the guest in the lobby with Starting Items "Saved with the
# host". Two pairs at once:
#   P  plain; in session 2 the guest joins again at host frame 1200 (a new session of the same player)
#   T  in session 1 the guest sends nothing from host frame 1300 to 1800 (RECVX_COOP_DROP: a stalled game, a link down one
#      way): the host times it out (15 s) while it keeps receiving, so the same session comes back; then only its health
#      changes (the last EV_OWN chunk), and at host frame 2500 it joins again (a new session: it gets the host's record).
#      Before, the host's time-out cleared its copy of the guest's items and that chunk made the record: the guest joined
#      again with an empty inventory, the save kept it (and an empty item box), and session 2 restored nothing.
# Checks: neither side crashed; the host's save holds the guest's bag; T timed out and came back in the same session, joined
# again with the bag, and the record has its later health; the guest joins session 2 with its bag (P: also after joining
# again). About 3 minutes.
#   pc/tools/coop_items_check.sh OUT [PORT]
# Environment: RECVX_ISO (disc image), RECVX_BIN (host), RECVX_BIN2 (guest, default RECVX_BIN).
out=$1; port=${2:-48521}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT [PORT]"; exit 2; }
[ -e "$out" ] && { echo "$out exists"; exit 2; }
newgame="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
lobby="100:down,103:-,106:down,109:-,112:down,115:-,118:down,121:-,130:cross,133:-"
start="200:down,203:-,208:down,211:-,216:down,219:-,224:down,227:-,232:down,235:-,240:cross,243:-"
bag="5:15,12:30,21:1,4:7,31:3"   # the bag from slot 2 on (handgun, its bullets, a green herb, the shotgun, ink ribbons)
grid="0005000f 000c001e 00150001 00040007 001f0003"
fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
run() {   # run DIR INI exitframe args... (the caller exports the test aids; INI is appended: session 2 keeps session 1's ids)
    local d=$1 ini=$2 x=$3; shift 3
    mkdir -p "$d/save" "$d/mods"
    printf "show_fps = 0\n$ini" >> "$d/save/recvx.ini"
    SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" RECVX_EXIT_FRAME=$x \
    timeout -s KILL ${RECVX_TIMEOUT:-600} "$([ "${d##*/}" = guest ] && echo "${RECVX_BIN2:-$bin}" || echo "$bin")" "$iso" --skip-intro --legacy-menu --size 320x240 --vanilla --save-dir "$d/save" --coop-conn direct "$@" > "$d/log.txt" 2>&1
    echo $? > "$d/exit"
}
session1() {   # session1 NAME PORT GUESTENV
    local o=$out/$1/s1
    (export RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$newgame" RECVX_TELEPORT=1:0:4:0 RECVX_INF_HEALTH=1 RECVX_TEST_SAVE=2700:0
     run "$o/host" "" 3500 --coop-host "$2") &
    sleep 2
    (export RECVX_BAG="500:2:$bag" $3; run "$o/guest" "" 3560 --coop-join "127.0.0.1:$2#TEST-KEYS") &
    wait
}
session2() {   # session2 NAME PORT GUESTENV
    local o=$out/$1/s2
    mkdir -p "$o/host" "$o/guest"
    cp -r "$out/$1/s1/host/save" "$o/host/"; cp -r "$out/$1/s1/guest/save" "$o/guest/"
    (export RECVX_COOP_CODE=TEST-KEYS RECVX_INPUT="$lobby,$start" RECVX_INF_HEALTH=1; run "$o/host" "coop_start = 3\n" 1800 --coop-host "$2") &
    sleep 2
    (export RECVX_INPUT="$lobby" RECVX_INF_HEALTH=1 $3; run "$o/guest" "" 1860 --coop-join "127.0.0.1:$2#TEST-KEYS") &
    wait
}
partners() { echo "$out/$1/s1/host/save/saves/001.coop-partners.bin"; }   # the host's records of save 1: 12 bytes, then pid, name, own
inv() { od -A n -t x4 -j 52 -N 20 "$(partners $1)" 2>/dev/null | xargs; }   # the guest's bag in its record (own.itm[2..6])
hp() { od -A n -t d2 -j 1600 -N 2 "$(partners $1)" 2>/dev/null | xargs; }   # its health (own.hp[0])
joined() { grep "coop: trade inventory (joined): equipped [0-9]*, grid $grid " "$out/$1/$2/guest/log.txt" | wc -l; }   # joins with the bag
back() { grep -o 'partner gone (nothing for 15 s)\|back after its session ended without a goodbye\|partner session restarted' "$out/$1/s1/host/log.txt" | head -3 | cut -c1-12 | xargs; }
session1 P "$port" "RECVX_INF_HEALTH=1" &
session1 T "$((port + 1))" "RECVX_COOP_DROP=1300:1800 RECVX_HP=2000:100 RECVX_COOP_REJOIN=2500" &
wait
session2 P "$port" "RECVX_COOP_REJOIN=1200" &
session2 T "$((port + 1))" "" &
wait
for r in P T; do
    check "$r: neither side crashed" "[ \"\$(cat $out/$r/*/*/exit | sort -u)\" = 0 ] && ! grep -q 'fatal signal' $out/$r/*/*/log.txt"
    check "$r: the host saved with the guest's record, which holds its bag" \
          "grep -q 'the saved items of 1 partner written with save 1' $out/$r/s1/host/log.txt && [ '$(inv $r)' = '$grid' ]"
done
check "T: the host timed the guest out and the same session came back" "[ '$(back T)' = 'partner gone back after i partner sess' ]"
check "T: the guest joins again after the time-out with its bag" "[ $(joined T s1) = 1 ] && grep -q 'coop: test: joining again' $out/T/s1/guest/log.txt"
check "T: the record has the guest's health from after the time-out (100)" "[ '$(hp T)' = 100 ]"
for r in P T; do
    check "$r: session 2 restores the record of save 1" "grep -q 'coop: save 1: the saved items of 1 partner' $out/$r/s2/host/log.txt && grep -q 'Restored your saved items from the host' $out/$r/s2/guest/log.txt"
done
check "P: the guest joins session 2 with its bag, and again after joining again" "[ $(joined P s2) = 2 ]"
check "T: the guest joins session 2 with its bag" "[ $(joined T s2) = 1 ]"
exit $fail
