#!/bin/sh
# hub_check.sh BUILD_PC_DIR [OUT]: the co-op hub's join and invite end to end (docs/HUB.md 3.8, 5.7-5.10, 7.2 M4). Each case
# runs in its own rootless network namespace (unshare -rn: no internet, its own loopback) with a local recvx-hub, a local
# recvx-server (UDP 47141, the games' Co-op Server, Connection Automatic) and two headless games A and B that enter the hub
# (RECVX_HUB, RECVX_HUB_TEST=1; the terminal's actions by RECVX_HUB_DO, the answers by RECVX_HUB_ANSWER, the lobby's by
# RECVX_HUB_LOBBY), plus a viewer of the public game list (recvx-hub-client list) of this co-op version and one of another
# (only compatible games are listed). A's CREATE GAME (createpub) opens its game in the hub (M6, HUB.md 5.17): A stays in
# the hub, listed, until it accepts a request; then its lobby opens, hosts and hands the room over. The cases:
#   J  B asks to join A's Public game, A accepts: A's room handed over, B joins, A starts, both in 0/0. The listing: A's
#      lobby 1/2, unlisted while full; another version's viewer never sees it. IP privacy: up to the acceptance neither game
#      exchanged a datagram with the other's address (the hub's and the co-op server's only: "test: hub peers")
#   D  A declines: B is told, joins nothing; A stays in the hub, listed, until its CANCEL GAME unlists it
#   T  A does not answer: the hub's TIMEOUT (proposal_timeout 10 s here), B is told, A's request row goes
#   V  A's game is listed in the hub and A invites B: B's prompt carries the game's setup, B accepts, A's lobby opens
#      (Public, as listed), its room handed over, B in it
#   Z  the user's bug: A's co-op port is the co-op server's (a server on the same machine), B asks, A accepts: A's lobby
#      cannot host ("Port 47141 is in use"): A stays on MULTIPLAYER with the reason, no bounce into the hub
# Every way through the title (A to its lobby, B to its join, back into the hub) passes PRESS START at once: the lobby or
# the hub within 4 s of leaving (the bug: the title waited for a button there).
#   I  A invites B, B accepts: A's lobby opens (Private: never listed), its room handed over, B in it; A's CLOSE LOBBY
#      takes both back into the hub
#   R  the re-handoff: B holds the handoff (RECVX_HUB_HOLD), the co-op server restarts meanwhile and loses A's room, A
#      opens a new one and hands it over again; B joins the new code
#   L  B joins A's Public lobby and LEAVEs it: B back in the hub, A's game listed again (1/2); A starts alone, the game in
#      progress stays listed ("game 1/2"); its end (RECVX_TEST_TITLE) takes A back into the hub and unlists it
#   G  B joins, A starts; B's game ends (RECVX_TEST_TITLE, as game over "No"): B back in the hub, A's game in progress
#      listed again with its free place; A's end takes A back into the hub too
#   P  A's Public lobby (OPEN LOBBY: lobbypub) gets a room password: unlisted at once and never again
#   N  invites in a row, both ways, with cancels and time-outs: B walking, in the HUB TERMINAL, in the locker
#      (RECVX_HUB_MENU closes them), A in the terminal; every invite reaches the other's prompt, every one ends for the
#      inviter (an answer, TIMEOUT or its cancel). A's fourth invite within two minutes is in B's list but does not open
#      B's pause by itself (three in a row do, then one every 3 minutes)
#   X  A invites B three times; B accepts each, A's lobby opens and closes (both back into the hub, new sockets)
#   Y  both opened a lobby and closed it (their addresses changed by hosting once), then A invites B three times
#   W  A's Public game: B joins, both play, B's game ends first, A's later (A's session stays: its new socket is a
#      rebinding of its session); then B invites A, A accepts
#   S  a stale acceptance: A accepts B's request, its lobby hosts and hands the room over, B holds it (RECVX_HUB_HOLD);
#      A's CLOSE LOBBY ends that co-op session, A opens another lobby: its room code goes to nobody (the acceptance was
#      for the closed one), and the closed session's Public listing does not carry over (Private again)
# B runs RECVX_BIN2 when set (crossplay through the hub: i686 against x86_64; every case checks that no pointer went on
# the wire, RECVX_COOP_PTRSCAN). CASES="J I" picks cases. The disc (RECVX_ISO) and namespaces are needed: exit 77
# without. About 3 minutes (cases in parallel; PAR=1 one by one). HUB_LIMITS= runs the hub with its default limits
# (sessions_per_ip 4, hello_per_sec 10, games_per_ip 2, proposal_timeout 60: a hub as the user runs it); the hub logs
# verbose (hub.log: sessions, proposals, "moved (NAT rebinding)"), and its counters land in status.txt.
set -u
bin=$(cd "$1" && pwd)
iso=${RECVX_ISO:-}
if [ -n "${HUB_CASE:-}" ]; then   # ---------------------------------------------------------------- one case, inside its namespace
    out=$2
    ip link set lo up
    printf "port = 48400\nlisten = 127.0.0.1\n${HUB_LIMITS-sessions_per_ip = 64\nhello_per_sec = 200\ngames_per_ip = 64\nproposal_timeout = 10\n}verbose = yes\nhandoff_timeout = 60\nkey_file = $out/hub.key\nban_file = $out/hub.bans\n" > "$out/hub.conf"
    "$bin/hub/recvx-hub" --config "$out/hub.conf" > "$out/hub.log" 2>&1 &
    hub=$!
    "$bin/server/recvx-server" --port 47141 --listen 127.0.0.1 > "$out/rdv.log" 2>&1 &
    echo $! > "$out/rdv.pid"
    sleep 0.5
    game() {   # game NAME FRAMES VAR=value...: a game entering the hub, ending at that presented frame (or the clock's net)
        n=$1; f=$2; shift 2
        mkdir -p "$out/$n/save" "$out/$n/mods"
        printf "coop_name = $n\ncoop_server_choice = custom\ncoop_server_custom = 127.0.0.1:47141\ncoop_conn = 0\nshow_fps = 0\n${GINI:-}" > "$out/$n/save/recvx.ini"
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
    D) game A 1500 RECVX_HUB_DO=150:createpub,900:uncreate RECVX_HUB_ANSWER=decline & pa=$!
       sleep 1; game B 1500 RECVX_HUB_DO=300:ask ;;
    V) game A 1900 RECVX_HUB_DO=150:createpub,300:invite & pa=$!
       sleep 1; game B 1900 RECVX_HUB_ANSWER=accept ;;
    Z) GINI="coop_port = 47141\n" game A 1500 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=accept & pa=$!
       sleep 1; game B 1500 RECVX_HUB_DO=300:ask ;;
    T) game A 1800 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=none & pa=$!
       sleep 1; game B 1800 RECVX_HUB_DO=300:ask ;;
    X) game A 4500 RECVX_HUB_DO=300:invite,900:invite,1500:invite RECVX_HUB_LOBBY=close:300 & pa=$!
       sleep 1; game B 4500 RECVX_HUB_ANSWER=accept ;;
    N) game A 4100 RECVX_HUB_MENU=900 RECVX_HUB_ANSWER=none RECVX_HUB_DO=200:invite,500:cancel,1300:invite,1600:cancel,2000:invite,2200:cancel,2300:terminal,2400:invite,2600:cancel & pa=$!   # (hub frames: none pass while the terminal is open)
       sleep 1; game B 4100 RECVX_HUB_MENU=900 RECVX_HUB_ANSWER=none RECVX_INPUT=1:up RECVX_HUB_DO=100:terminal,101:locker,600:invite,900:cancel ;;
    Y) game A 3000 RECVX_HUB_ANSWER=none RECVX_HUB_DO=150:lobby,600:invite,900:cancel,1000:invite,1300:cancel,1400:invite,1700:cancel RECVX_HUB_LOBBY=close:150 & pa=$!
       sleep 1; GINI="coop_port = 7142\n" game B 3000 RECVX_HUB_ANSWER=none RECVX_HUB_DO=150:lobby RECVX_HUB_LOBBY=close:200 ;;
    W) game A 4000 RECVX_HUB_DO=150:createpub RECVX_HUB_ANSWER=accept RECVX_HUB_LOBBY=start:60 RECVX_TEST_TITLE=2500 & pa=$!
       sleep 1; game B 4000 RECVX_HUB_ANSWER=none RECVX_HUB_DO=300:ask,1400:invite RECVX_TEST_TITLE=1900 ;;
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
    P) game A 1200 RECVX_HUB_DO=150:lobbypub RECVX_HUB_LOBBY=pw:150 & pa=$!
       sleep 1; game B 1200 ;;
    S) game A 2700 RECVX_HUB_DO=150:createpub,700:lobby RECVX_HUB_ANSWER=accept RECVX_HUB_LOBBY=close:300 & pa=$!   # (700: a hub frame of its second visit; the first ends with the acceptance)
       sleep 1; game B 2700 RECVX_HUB_DO=300:ask RECVX_HUB_HOLD=50000 ;;
    esac
    wait $pa
    sleep 2   # (the viewers see the last change)
    "$bin/hub/recvx-hub-client" 127.0.0.1:48400 status > "$out/status.txt" 2>&1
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
cases=${CASES:-J D T I R L G P V Z S N X Y W}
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
# order FILE RE...: the log has a line matching each RE, in this order
order() { f=$1; shift; awk -v n=$# 'BEGIN { for (i = 1; i < ARGC; i++) re[i] = ARGV[i]; ARGC = 1; k = 1 } k <= n && $0 ~ re[k] { k++ } END { exit k <= n }' "$@" < "$f"; }
# quick FILE FROM TO: every line matching FROM is followed by one matching TO within 4 s of the log's clock (a way through
# the title that does not wait at PRESS START: HUB.md 5.17)
quick() { awk -v a="$2" -v b="$3" '{ t = substr($0, 2, index($0, "]") - 2) + 0 } $0 ~ a { if (at) bad = 1; at = t; next } at && $0 ~ b { if (t - at > 4) bad = 1; at = 0 } END { exit bad || at }' "$1"; }
for c in $cases; do
    for g in A B; do
        check "$c: $g ran to its end, no crash" "[ \"\$(cat $out/$c/$g/exit 2>/dev/null)\" = 0 ] && ! grep -q 'fatal signal' $(lg $c $g)"
        check "$c: $g's ways through the title do not stop at PRESS START" "quick $(lg $c $g) 'hub: leaving for a game we host' 'lobby: hosting for the hub' && quick $(lg $c $g) 'hub: leaving for a game we join' 'lobby: joining from the hub' && quick $(lg $c $g) 'back into the hub' 'hub: entering'"
    done
    check "$c: another co-op version's viewer never sees a game" "! grep -q '^list: [1-9]' $out/$c/list_other.txt"
done
for c in $(echo "$cases" | tr ' ' '\n' | grep -x '[JRLGZ]'); do   # A's game listed from the hub: A stays there until it accepts
    check "$c: A's game listed while A stayed in the hub; A left only after accepting" "order $(lg $c A) 'our game in the hub opened .Public' 'hub: our game is listed' 'a join request from B' 'accepted B#.* join request' 'a request accepted: to our lobby' 'leaving for a game we host'"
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
    check "D: A stayed in the hub, listed, after declining" "! grep -q 'leaving for' $(lg D A) && order $(lg D A) 'our game is listed' 'declined B' 'our game in the hub cancelled' 'our game is no longer listed' && ! order $(lg D A) 'declined B' 'no longer listed' 'cancelled'"
    check "D: CANCEL GAME unlisted it" "grep -A99 'A lobby 1/2' $out/D/list.txt | grep -q '^list: 0 total' && tail -1 $out/D/list.txt | grep -q '^list: 0 total'"
fi
if echo " $cases " | grep -q ' V '; then
    check "V: A's game listed in the hub, A invites B: B's prompt has its setup" "order $(lg V A) 'our game is listed' 'hub: invited a player' && grep -q 'an invite from A#.... (with its game.s setup)' $(lg V B)"
    check "V: B accepted: A's lobby opens (Public, listed as before), A's room handed over, B in it" "order $(lg V A) 'our invite was accepted' 'leaving for a game we host' 'lobby: hosting for the hub' 'our room handed to the guest' 'coop: partner B is player' && grep -q 'A lobby 1/2' $out/V/list.txt && ! grep -q 'lobby: listing Private' $(lg V A)"
fi
if echo " $cases " | grep -q ' Z '; then
    check "Z: A's lobby could not host: A stays on MULTIPLAYER with the reason, no bounce into the hub" "grep -q 'lobby: hosting for the hub failed: Port 47141 is in use' $(lg Z A) && ! grep -q 'back into the hub' $(lg Z A) && [ \$(grep -c 'the hub.s game starts' $(lg Z A)) = 1 ]"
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
# invites (the user's bug: an invite that never showed while the inviter waited): every invite one game sent reached the
# other's prompt (as many "an invite from" as "invited a player"), and every one ended for the inviter: an answer,
# TIMEOUT, its cancel or its acceptance
invites() { grep -c 'hub: invited a player' "$(lg $1 $2)"; }
got() { grep -c "hub: an invite from $3#" "$(lg $1 $2)"; }
ends() { grep -c 'hub: our proposal: answer\|hub: our invite was accepted\|hub: note: Request cancelled' "$(lg $1 $2)"; }
for c in $(echo "$cases" | tr ' ' '\n' | grep -x '[NXYW]'); do
    case $c in N) na=4; nb=1 ;; X|Y) na=3; nb=0 ;; W) na=0; nb=1 ;; esac
    check "$c: A sent $na+ invites, B $nb+ ($(invites $c A), $(invites $c B))" "[ $(invites $c A) -ge $na ] && [ $(invites $c B) -ge $nb ]"
    quiet=$(grep -c 'its prompt does not open by itself' "$(lg $c B)")   # (past three in a row: the note and INVITES only)
    check "$c: every invite reached the other's prompt" "[ $(got $c B A) = $(invites $c A) ] && [ $(got $c A B) = $(invites $c B) ] && [ $(grep -c 'hub menu: INVITES' $(lg $c B)) -ge $(($(got $c B A) - quiet)) ] && [ $(grep -c 'hub menu: INVITES' $(lg $c A)) -ge $(got $c A B) ]"
    [ $c = N ] && check "N: B's pause opened by itself for three invites, not for the fourth ($(got N B A) invites, $quiet without)" "[ $(got N B A) = 4 ] && [ $quiet = 1 ]"
    [ $c = N ] || check "$c: no invite without its prompt" "[ $quiet = 0 ]"
    check "$c: every invite ended for the inviter" "[ $(ends $c A) -ge $(invites $c A) ] && [ $(ends $c B) -ge $(invites $c B) ]"
done
if echo " $cases " | grep -q ' S '; then
    check "S: A handed its first lobby's room, then closed it: the session ended, Private again" "order $(lg S A) 'our room handed to the guest' 'lobby: CLOSE LOBBY' 'its co-op session ended' && grep -q 'the co-op session ended: Private again' $(lg S A)"
    check "S: A's second lobby hosted, its room handed to nobody" "[ \$(grep -c 'lobby: hosting for the hub' $(lg S A)) = 2 ] && [ \$(grep -c '^test: hub handed our room' $(ot S A)) = 1 ] && ! grep -q 'room arrived again' $(lg S B)"
fi
exit $((fails != 0))
