#!/bin/sh
# hub_check.sh BUILD_PC_DIR [OUT]: the co-op hub's join and invite end to end (docs/HUB.md 3.8, 5.7-5.10, 7.2 M4). Each case
# runs in its own rootless network namespace (unshare -rn: no internet, its own loopback) with a local recvx-hub, a local
# recvx-server (UDP 47141, the games' Co-op Server, Connection Automatic) and two headless games A and B that enter the hub
# (RECVX_HUB, RECVX_HUB_TEST=1; the terminal's actions by RECVX_HUB_DO, the answers by RECVX_HUB_ANSWER, the lobby's by
# RECVX_HUB_LOBBY), plus a viewer of the public game list (recvx-hub-client list) of this co-op version and one of another
# (only compatible games are listed). The cases:
#   J  B asks to join A's Public game, A accepts: A's room handed over, B joins, A starts, both in 0/0. The listing: A's
#      lobby 1/2, unlisted while full; another version's viewer never sees it. IP privacy: up to the acceptance neither game
#      exchanged a datagram with the other's address (the hub's and the co-op server's only: "test: hub peers")
#   D  A declines: B is told, joins nothing
#   T  A does not answer: the hub's TIMEOUT (proposal_timeout 10 s here), B is told, A's request row goes
#   I  A invites B, B accepts: A's lobby opens (Private: never listed), its room handed over, B in it; A's CLOSE LOBBY
#      takes both back into the hub
#   R  the re-handoff: B holds the handoff (RECVX_HUB_HOLD), the co-op server restarts meanwhile and loses A's room, A
#      opens a new one and hands it over again; B joins the new code
#   L  B joins A's Public lobby and LEAVEs it: B back in the hub, A's game listed again (1/2); A starts alone, the game in
#      progress stays listed ("game 1/2"); its end (RECVX_TEST_TITLE) takes A back into the hub and unlists it
#   G  B joins, A starts; B's game ends (RECVX_TEST_TITLE, as game over "No"): B back in the hub, A's game in progress
#      listed again with its free place; A's end takes A back into the hub too
#   P  A's Public lobby gets a room password: unlisted at once and never again
# B runs RECVX_BIN2 when set (crossplay through the hub: i686 against x86_64; every case checks that no pointer went on
# the wire, RECVX_COOP_PTRSCAN). CASES="J I" picks cases. The disc (RECVX_ISO) and namespaces are needed: exit 77
# without. About 3 minutes (cases in parallel; PAR=1 one by one).
set -u
bin=$(cd "$1" && pwd)
iso=${RECVX_ISO:-}
if [ -n "${HUB_CASE:-}" ]; then   # ---------------------------------------------------------------- one case, inside its namespace
    out=$2
    ip link set lo up
    printf "port = 48400\nlisten = 127.0.0.1\nsessions_per_ip = 64\nhello_per_sec = 200\ngames_per_ip = 64\nproposal_timeout = 10\nhandoff_timeout = 60\nkey_file = $out/hub.key\nban_file = $out/hub.bans\n" > "$out/hub.conf"
    "$bin/hub/recvx-hub" --config "$out/hub.conf" > "$out/hub.log" 2>&1 &
    hub=$!
    "$bin/server/recvx-server" --port 47141 --listen 127.0.0.1 > "$out/rdv.log" 2>&1 &
    echo $! > "$out/rdv.pid"
    sleep 0.5
    game() {   # game NAME FRAMES VAR=value...: a game entering the hub, ending at that presented frame (or the clock's net)
        n=$1; f=$2; shift 2
        mkdir -p "$out/$n/save" "$out/$n/mods"
        printf "coop_name = $n\ncoop_server_choice = custom\ncoop_server_custom = 127.0.0.1:47141\ncoop_conn = 0\nshow_fps = 0\n" > "$out/$n/save/recvx.ini"
        env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$out/$n/mods" \
            RECVX_HUB=127.0.0.1:48400 RECVX_HUB_TEST=1 RECVX_EXIT_FRAME=$f RECVX_COOP_PTRSCAN=1 "$@" \
            timeout -s KILL $((f / 30 * 4 + 60)) "$([ $n = B ] && echo "${RECVX_BIN2:-$bin/recvx}" || echo "$bin/recvx")" "$iso" --skip-intro --size 320x240 --save-dir "$out/$n/save" --log="$out/$n/log.txt" \
            > "$out/$n/out.txt" 2>&1
        echo $? > "$out/$n/exit"
    }
    "$bin/hub/recvx-hub-client" 127.0.0.1:48400 list 300 > "$out/list.txt" 2>/dev/null &
    l1=$!
    "$bin/hub/recvx-hub-client" 127.0.0.1:48400 list 300 1 > "$out/list_other.txt" 2>/dev/null &
    l2=$!
    case $HUB_CASE in
    J) game A 2400 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=accept RECVX_HUB_LOBBY=start:90 & pa=$!
       sleep 1; game B 2400 RECVX_HUB_DO=300:ask ;;
    D) game A 1500 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=decline & pa=$!
       sleep 1; game B 1500 RECVX_HUB_DO=300:ask ;;
    T) game A 1800 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=none & pa=$!
       sleep 1; game B 1800 RECVX_HUB_DO=300:ask ;;
    I) game A 1900 RECVX_HUB_DO=300:invite RECVX_HUB_LOBBY=close:400 & pa=$!
       sleep 1; game B 1900 RECVX_HUB_ANSWER=accept ;;
    R) game A 2600 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=accept & pa=$!
       sleep 1
       (   # the co-op server restarts once A handed its first room over: A's room is lost, A opens a new one
           i=0; while [ $i -lt 600 ] && ! grep -q 'test: hub handed our room' "$out/A/out.txt" 2>/dev/null; do sleep 0.2; i=$((i + 1)); done
           kill "$(cat "$out/rdv.pid")"; sleep 1
           "$bin/server/recvx-server" --port 47141 --listen 127.0.0.1 > "$out/rdv2.log" 2>&1 &
           echo $! > "$out/rdv.pid"
           echo "test: the co-op server restarted" >> "$out/events.txt"
       ) &
       game B 2600 RECVX_HUB_DO=300:ask RECVX_HUB_HOLD=15000 ;;
    L) game A 3000 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=accept RECVX_HUB_LOBBY=solo:900 RECVX_TEST_TITLE=2400 & pa=$!
       sleep 1; game B 2000 RECVX_HUB_DO=300:ask RECVX_HUB_LOBBY=leave:150 ;;
    G) game A 3000 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=accept RECVX_HUB_LOBBY=start:60 RECVX_TEST_TITLE=2500 & pa=$!
       sleep 1; game B 3000 RECVX_HUB_DO=300:ask RECVX_TEST_TITLE=1900 ;;
    P) game A 1200 RECVX_HUB_DO=150:createpub RECVX_HUB_LOBBY=pw:150 & pa=$!
       sleep 1; game B 1200 ;;
    esac
    wait $pa
    sleep 2   # (the viewers see the last change)
    kill $l1 $l2 $hub "$(cat "$out/rdv.pid")" 2>/dev/null
    wait
    exit 0
fi
[ -n "$iso" ] && [ -f "$iso" ] || { echo "hub_check: RECVX_ISO not set: skipped"; exit 77; }
unshare -rn true 2>/dev/null || { echo "hub_check: unshare -rn not allowed here"; exit 77; }
out=${2:-}
tmp=""
[ -n "$out" ] || { tmp=$(mktemp -d); out=$tmp; }
cleanup() { [ -n "$tmp" ] && { [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }; }
trap cleanup EXIT
cases=${CASES:-J D T I R L G P}
for c in $([ -z "${CHECK_ONLY:-}" ] && echo "$cases"); do   # (CHECK_ONLY=1: only the checks, over OUT of an earlier run)
    mkdir -p "$out/$c"
    HUB_CASE=$c RECVX_ISO="$iso" unshare -rn sh "$0" "$bin" "$out/$c" > "$out/$c/case.txt" 2>&1 &
    [ -n "${PAR:-}" ] && wait
done
wait
fails=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fails=$((fails + 1)); fi; }
lg() { echo "$out/$1/$2/log.txt"; }
# the addresses each game exchanged datagrams with up to the acceptance ("test: hub peers asked / accepted"): only the hub
# (48400) and the co-op server (47141), so never the other game's
privacy() {
    grep -h 'test: hub peers' "$out/$1/A/out.txt" "$out/$1/B/out.txt" > "$out/$1/peers.txt" || return 1
    sed 's/.*): //' "$out/$1/peers.txt" | tr ' ' '\n' | grep . | grep -qv ':48400$\|:47141$' && return 1
    return 0
}
ot() { echo "$out/$1/$2/out.txt"; }
for c in $cases; do
    for g in A B; do
        check "$c: $g ran to its end, no crash" "[ \"\$(cat $out/$c/$g/exit 2>/dev/null)\" = 0 ] && ! grep -q 'fatal signal' $(lg $c $g)"
    done
    check "$c: another co-op version's viewer never sees a game" "! grep -q '^list: [1-9]' $out/$c/list_other.txt"
done
for c in $(echo "$cases" | tr ' ' '\n' | grep -x '[JRLG]'); do   # the joins
    check "$c: B joined A's game through the hub" "grep -q 'hub: joining the host.s room from the hub' $(lg $c B) && grep -q 'hub: in the host.s lobby: our proposal is done' $(lg $c B)"
    check "$c: A's partner is B (the co-op session is up)" "grep -q 'coop: partner B is player' $(lg $c A)"
    check "$c: no pointer on the wire" "! grep -q 'pointer on the wire' $(lg $c A) $(lg $c B)"
    # IP privacy (HUB.md 4, 5.2b): until the acceptance each game exchanged datagrams only with the hub (48400) and the co-op
    # server (47141), never with the other game's address (its own port: \"own port N\")
    pa=$(sed -n 's/.*test: hub peers .*(own port \([0-9]*\)).*/\1/p' "$(ot $c A)" | tail -1)
    pb=$(sed -n 's/.*test: hub peers .*(own port \([0-9]*\)).*/\1/p' "$(ot $c B)" | tail -1)
    check "$c: no address but the hub's and the co-op server's before the acceptance (A port $pa, B port $pb)" "privacy $c"
done
if echo " $cases " | grep -q ' J '; then
    check "J: listed while A's lobby had a free place" "grep -q '^list: 1 total: \\[A lobby 1/2\\]' $out/J/list.txt"
    check "J: unlisted while full" "grep -A9 'A lobby 1/2' $out/J/list.txt | grep -q '^list: 0 total'"
    check "J: both in the game (0/0)" "grep -q 'sent the game state (stage 0 room 0)' $(lg J A) && grep -q 'joined the host.s game (stage 0 room 0)' $(lg J B)"
fi
if echo " $cases " | grep -q ' D '; then
    check "D: A declined, B told" "grep -q 'declined B' $(lg D A) && grep -q 'hub: note: A#.... declined.' $(lg D B)"
    check "D: B joined nothing" "! grep -q 'coop: joining' $(lg D B)"
fi
if echo " $cases " | grep -q ' T '; then
    check "T: the request timed out, B told" "grep -Eq 'hub: our proposal(: answer| closed:) 4' $(lg T B) && grep -q 'did not answer' $(lg T B)"
    check "T: A's request closed (TIMEOUT)" "grep -q 'hub: a proposal to us closed: 4' $(lg T A)"
    check "T: B joined nothing" "! grep -q 'coop: joining' $(lg T B)"
fi
if echo " $cases " | grep -q ' I '; then
    check "I: A's invite accepted, A hosts (Private)" "grep -q 'hub: our invite was accepted' $(lg I A) && grep -q 'lobby: hosting for the hub' $(lg I A)"
    check "I: A's room handed over, B in A's lobby" "grep -q 'hub: our room handed to the guest' $(lg I A) && grep -q 'coop: partner B is player' $(lg I A)"
    check "I: a Private lobby is never listed" "! grep -q '^list: [1-9]' $out/I/list.txt"
    check "I: CLOSE LOBBY: both back in the hub" "[ \$(grep -c 'the hub.s game starts' $(lg I A)) = 2 ] && [ \$(grep -c 'the hub.s game starts' $(lg I B)) = 2 ]"
fi
if echo " $cases " | grep -q ' R '; then
    c1=$(sed -n 's/^test: hub handed our room //p' "$(ot R A)" | sed -n 1p); c2=$(sed -n 's/^test: hub handed our room //p' "$(ot R A)" | sed -n 2p)
    check "R: the co-op server lost A's room, A handed a new one ($c1 -> $c2)" "grep -q 'opening a new one' $(lg R A) && [ -n \"$c2\" ] && [ \"$c1\" != \"$c2\" ]"
    check "R: B got both, joined the newer" "grep -q 'room arrived again' $(lg R B) && grep -q 'joining room $c2 through the server' $(lg R B)"
fi
if echo " $cases " | grep -q ' L '; then
    check "L: B's LEAVE: B back in the hub" "grep -q 'lobby: LEAVE' $(lg L B) && [ \$(grep -c 'the hub.s game starts' $(lg L B)) = 2 ]"
    check "L: A's lobby listed again after B left" "grep -c 'A lobby 1/2' $out/L/list.txt | grep -q '^[1-9]' && [ \$(grep -c '^list: 0 total' $out/L/list.txt) -ge 2 ]"
    check "L: A's game in progress listed (game 1/2)" "grep -q 'A game 1/2' $out/L/list.txt"
    check "L: the game's end: A back in the hub, unlisted" "[ \$(grep -c 'the hub.s game starts' $(lg L A)) = 2 ] && tail -1 $out/L/list.txt | grep -q '^list: 0 total'"
fi
if echo " $cases " | grep -q ' G '; then
    check "G: both in the game, then B's game ended: B back in the hub" "grep -q 'joined the host.s game' $(lg G B) && [ \$(grep -c 'the hub.s game starts' $(lg G B)) = 2 ]"
    check "G: A's game in progress listed again (game 1/2) after B left" "grep -q 'A game 1/2' $out/G/list.txt"
    check "G: A's end: back in the hub, unlisted" "[ \$(grep -c 'the hub.s game starts' $(lg G A)) = 2 ] && tail -1 $out/G/list.txt | grep -q '^list: 0 total'"
fi
if echo " $cases " | grep -q ' P '; then
    check "P: listed, then the password unlisted it for good" "grep -q 'A lobby 1/2' $out/P/list.txt && tail -1 $out/P/list.txt | grep -q '^list: 0 total' && grep -q 'a room password: Private' $(lg P A)"
fi
exit $((fails != 0))
