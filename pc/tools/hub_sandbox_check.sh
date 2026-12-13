#!/bin/sh
# hub_sandbox_check.sh BUILD_PC_DIR: the co-op hub's sandbox rules (docs/HUB.md 5.2, 5.2a, 5.2b), each tried and shown
# refused, with a local recvx-hub in a rootless network namespace (no internet: unshare -rn) and the player's disc
# (RECVX_ISO; exit 77 without it or without namespaces). Three headless games:
#   tries  RECVX_HUB_TEST=1: RECVX_HUB_TRY does what the F2 window, its keys, a hit, a script or a trigger would (give,
#          spawn, teleport, save, box, load, noclip, unlock, f2, f3, hurt, poison, dead, map, status, typewriter,
#          computer), and RECVX_INPUT presses every game button but SELECT (PAUSE) (status, map, aim, fire, the quick knife);
#          every "test: hub state" line must show: the hub's room, full health, not dying, an empty bag, no weapon, not
#          aiming, no game screen open (status, map, typewriter, computer, item box), no enemy, no noclip, no window
#   aids   without RECVX_HUB_TEST: the test aids RECVX_TELEPORT, RECVX_WARP, RECVX_SPAWN, RECVX_EQUIP, RECVX_INF_AMMO
#          do nothing in the hub (RECVX_HUB_STATE=1 prints the state lines alone)
#   lobby  RECVX_HUB_LEAVE leaves for a plain new game "from the hub"; its end (RECVX_TEST_TITLE) brings the player
#          back into the hub (D6, hub_return)
# and the save folder of each run byte for byte as before (a save file and recvx.ini put there first).
set -u
bin=$(cd "$1" && pwd)
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "hub_sandbox_check: RECVX_ISO not set: skipped"; exit 77; }
if [ -z "${HUB_SB_INSIDE:-}" ]; then
    HUB_SB_INSIDE=1 unshare -rn true 2>/dev/null || { echo "hub_sandbox_check: unshare -rn not allowed here"; exit 77; }
    HUB_SB_INSIDE=1 exec unshare -rn sh "$0" "$@"
fi
ip link set lo up
tmp=$(mktemp -d); hub=""
cleanup() { [ -n "$hub" ] && kill "$hub" 2>/dev/null; wait 2>/dev/null; [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
cat > "$tmp/hub.conf" <<EOF
port = 48400
listen = 127.0.0.1
sessions_per_ip = 64
hall_fill = 32
ghosts_k = 32
key_file = $tmp/hub.key
ban_file = $tmp/hub.bans
EOF
"$bin/hub/recvx-hub" --config "$tmp/hub.conf" > "$tmp/hub.log" 2>&1 &
hub=$!
sleep 0.5
fails=0
check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); return 1; fi; }
sums() { (cd "$1" && find . | LC_ALL=C sort && find . -type f | LC_ALL=C sort | xargs sha256sum); }
# game NAME SECS [VAR=value...]: one game entering the hub (its folder $tmp/NAME, save folder in it), SECS of play at 30
# frames a second: it ends at that presented frame (RECVX_EXIT_FRAME), not by the clock, so a loaded machine (a parallel
# ctest) only makes it slower; the clock's limit (four times as long, plus a minute) is the safety net
game() {
    name=$1; secs=$2; shift 2
    d="$tmp/$name"
    env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
        RECVX_HUB=127.0.0.1:48400 RECVX_HUB_FAKE=2 RECVX_EXIT_FRAME=$((secs * 30)) "$@" \
        timeout -s KILL $((secs * 4 + 60)) "$bin/recvx" "$iso" --skip-intro --size 320x240 --save-dir "$d/save" --log="$d/log.txt" > "$d/out.txt" 2>&1
    grep -q 'test: exit at frame' "$d/log.txt" || echo "note: $name ended by the clock, not at its frame"
}
# a save folder as a player's is after a first visit of the hub (recvx.ini written, the hub identity made), plus a save
mkdir -p "$tmp/prep/save" "$tmp/prep/mods"
printf 'skip_intro = 1\nupdate_check = 0\n' > "$tmp/prep/save/recvx.ini"
game prep 20
head -c 4096 /dev/urandom > "$tmp/prep/save/recvx_save_01.bin"
grep -q '^hub_identity = ' "$tmp/prep/save/recvx.ini" || check 0 "prep: the hub identity in recvx.ini"
# run NAME SECS [VAR=value...]: a game in the hub from that save folder; the folder byte for byte as before after it
run() {
    d="$tmp/$1"
    mkdir -p "$d/mods"
    cp -a "$tmp/prep/save" "$d/save"
    sums "$d/save" > "$d/before"
    game "$@"
    sums "$d/save" > "$d/after"
    check "$(cmp -s "$d/before" "$d/after" && echo 1)" "$name: the save folder unchanged byte for byte" || diff "$d/before" "$d/after"
    grep -q 'fatal\|Segmentation\|recvx-crash' "$d/log.txt" && check 0 "$name: no crash"
}
# every state line of a run in the hub, as the rules want it (none: fail)
states() {
    awk -v name="$1" '
        /test: hub state/ {
            n++
            for (i = 1; i <= NF; i++) v[$i] = $(i + 1)
            bad = ""
            if (v["room"] != "1/90") bad = bad " room"
            if (v["hp"] != 160) bad = bad " hp"
            if (v["mode0"] == 3) bad = bad " dying"
            if (v["mode1"] != 0) bad = bad " aiming"
            if (v["items"] != 0 || v["equipped"] != 0 || v["weapon"] != 0) bad = bad " items"
            if (and(strtonum("0x" v["st"]), 0x1C040008)) bad = bad " screen"
            if (and(strtonum("0x" v["stflg"]), 0x281000)) bad = bad " poisoned"
            if (v["enemies"] != 0) bad = bad " enemies"
            if (v["noclip"] != 0) bad = bad " noclip"
            if (v["windows"] != 0) bad = bad " windows"
            if (bad != "") { print "  " name ":" bad ": " $0; b++ }
        }
        END { exit !(n > 0 && b == 0) }' "$2"
}

tries="60:give,70:spawn,80:teleport,90:save,100:box,110:load,120:noclip,130:unlock,140:f2,150:f3,160:hurt,170:poison,180:dead"
tries="$tries,190:map,200:status,210:typewriter,220:computer,230:hurt,240:dead"
presses=""
f=420
for b in triangle circle square start l1 l2 r2 l3 r3 r1 r1+cross r1+square r1+circle l1+r1 up+triangle; do
    presses="$presses${presses:+,}$f:$b,$((f + 8)):-"
    f=$((f + 20))
done
run tries 45 RECVX_HUB_TEST=1 RECVX_HUB_TRY="$tries" RECVX_INPUT="$presses"
check "$(states tries "$tmp/tries/log.txt" && echo 1)" "tries: every state line in the hub's rules"
for w in give spawn teleport save box load noclip unlock f2 f3 hurt poison dead map status typewriter computer; do
    grep -q "test: hub try $w " "$tmp/tries/log.txt" || check 0 "tries: $w was not tried"
done
check "$(grep -q 'cheat: request .* refused: not in the co-op hub' "$tmp/tries/log.txt" && echo 1)" "tries: the F2 requests refused"
check "$(grep -q 'hub: the status button: the HUB TERMINAL' "$tmp/tries/log.txt" && grep -q 'hub menu: HUB TERMINAL' "$tmp/tries/log.txt" && echo 1)" "tries: the status button opens the HUB TERMINAL, not the status screen"
check "$(grep -q 'test: hub state' "$tmp/tries/log.txt" && ! grep -q 'test: warp\|teleporting' "$tmp/tries/log.txt" && echo 1)" "tries: no warp"

run aids 30 RECVX_HUB_STATE=1 RECVX_TELEPORT="400:0:6:0" RECVX_WARP="1:90:30:2:2:0" RECVX_SPAWN="90:1" RECVX_EQUIP="90:3:10" RECVX_INF_AMMO=1
check "$(states aids "$tmp/aids/log.txt" && echo 1)" "aids: test aids without RECVX_HUB_TEST do nothing in the hub"

run lobby 75 RECVX_HUB_TEST=1 RECVX_HUB_LEAVE="60:game" RECVX_TEST_TITLE=1500
l="$tmp/lobby/log.txt"
check "$(grep -q 'hub: a new game from the hub' "$l" && echo 1)" "lobby: a plain game started from the hub"
check "$(grep -q 'hub: the game from the hub ended: back into the hub' "$l" && [ "$(grep -c 'hub: in hall' "$l")" -ge 2 ] && echo 1)" "lobby: back into the hub after it"

# ghosts touch nothing (5.2b): the same walk past the crowd at the east spawn points up to the terminal's desk, and its use
# (the action button facing it opens the HUB TERMINAL, not a ghost's menu: the prop wins),
# alone and among 31 fake players: every position the same, the terminal used both times
walk="RECVX_WARP=1:90:30:126:86:32768 RECVX_INPUT=520:up,580:-,620:cross,624:-,700:select,704:-"   # (the terminal: its HUB TERMINAL opens, Select closes it)
run alone 40 RECVX_HUB_TEST=1 RECVX_HUB_FAKE=0 $walk
run crowd 40 RECVX_HUB_TEST=1 RECVX_HUB_FAKE=31 $walk
# (from hub frame 60 on: before the warp each run stands on a spawn point of its own)
pos() { grep -v "state frame [0-5][0-9] " "$1" | sed -n 's/.*test: hub state frame \([0-9]*\) room [^ ]* pos \([^ ]* [^ ]* [^ ]*\) .*/\1 \2/p'; }
pos "$tmp/alone/log.txt" > "$tmp/alone.pos"; pos "$tmp/crowd/log.txt" > "$tmp/crowd.pos"
check "$([ "$(wc -l < "$tmp/alone.pos")" -ge 15 ] && cmp -s "$tmp/alone.pos" "$tmp/crowd.pos" && echo 1)" "ghosts: the walk among 31 ghosts as alone (no collision)" || diff "$tmp/alone.pos" "$tmp/crowd.pos" | head
check "$(grep -q 'hub menu: HUB TERMINAL' "$tmp/alone/log.txt" && grep -q 'hub menu: HUB TERMINAL' "$tmp/crowd/log.txt" && grep -q 'test: hub ghosts 31 in the hall, [1-9]' "$tmp/crowd/log.txt" && echo 1)" "ghosts: the terminal used among them"

# out of the hall and back (5.2b): put outside its boxes again and again (a test warp onto floor 1 east of the landing, in
# the air over the east colonnade, where no walk gets), the player comes back on a spawn
# point each time, and the hub keeps the session (the jump starts its speed check over: own_pose enters the hall again)
run respawn 75 RECVX_HUB_TEST=1 RECVX_WARP="1:90:300:125:30:0:32:1,1:90:600:125:30:0:32:1,1:90:900:125:30:0:32:1,1:90:1200:125:30:0:32:1,1:90:1500:125:30:0:32:1"
r="$tmp/respawn/log.txt"
check "$([ "$(grep -c 'hub: placed on the spawn point' "$r")" -ge 6 ] && ! grep -q 'hub: failed' "$r" && tail -n 50 "$r" | grep -q 'test: hub state.* hub 3 ' && echo 1)" "respawn: out of the hall back to a spawn point, five times, the session kept"

# the hub's room saved beside the imports (HUB.md 6.2): the first run made and saved it, the next one loads it; a data
# folder where nothing can be written (a file where the imports' folder would be): made in memory, the hub works
check "$(grep -q 'hub: room saved as' "$tmp/prep/log.txt" && echo 1)" "cache: the first start made and saved the hub's room"
run cache 25 RECVX_HUB_TEST=1 RECVX_MODS="$tmp/prep/mods"
check "$(grep -q 'hub: room RM_1900 loaded from' "$tmp/cache/log.txt" && grep -q 'hub: in hall' "$tmp/cache/log.txt" && echo 1)" "cache: the next start loads it"
mkdir -p "$tmp/romods" && : > "$tmp/romods/import"
run rodir 25 RECVX_HUB_TEST=1 RECVX_MODS="$tmp/romods"
check "$(grep -q 'hub: cannot save' "$tmp/rodir/log.txt" && grep -q 'hub: in hall' "$tmp/rodir/log.txt" && echo 1)" "cache: a folder not writable: made in memory, the hub works"

[ "$fails" = 0 ] && echo "hub_sandbox_check: all passed" || echo "hub_sandbox_check: $fails failed"
[ "$fails" = 0 ]
