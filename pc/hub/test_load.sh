#!/bin/sh
# ctest hub_load (docs/HUB.md 7.2 M1a): a local recvx-hub and 200 fake players (recvx-hub-client load: the full
# handshake, ENTER, POSE at 15 Hz walking a ring) in 7 halls for 5 minutes, in a rootless network namespace.
# Passes when no session was lost, the hub used < 10 % of a core and < 32 MB RSS, the end-to-end pose age
# (one player's POSE until another sees it in POSES) has p99 < 100 ms, and the hub dropped nothing.
# usage: test_load.sh BIN_DIR   (HUB_LOAD_SECS shortens it; HUB_LOAD_N other player counts; exit 77 without
# user namespaces)
bin=$(cd "$1" && pwd)
if [ -z "${HUB_LOAD_INSIDE:-}" ]; then
    HUB_LOAD_INSIDE=1 unshare -rn true 2>/dev/null || { echo "hub_load: unshare -rn not allowed here"; exit 77; }
    HUB_LOAD_INSIDE=1 exec unshare -rn sh "$0" "$bin"
fi
set -u
secs=${HUB_LOAD_SECS:-300}; n=${HUB_LOAD_N:-200}
tmp=$(mktemp -d); hub=""
cleanup() { [ -n "$hub" ] && kill "$hub" 2>/dev/null; wait 2>/dev/null; find "$tmp" -depth -delete; }
trap cleanup EXIT
ip link set lo up
cat > "$tmp/hub.conf" <<EOF
port = 48400
halls = 7
players_per_hall = 32
hall_fill = 29
max_players = 256
sessions_per_ip = 1000
hello_per_sec = 1000
stats_interval = 60
EOF
"$bin/recvx-hub" --config "$tmp/hub.conf" > "$tmp/hub.log" 2>&1 &
hub=$!
sleep 0.5
kill -0 "$hub" 2>/dev/null || { cat "$tmp/hub.log"; echo "hub_load: the hub did not start"; exit 1; }
tck=$(getconf CLK_TCK)
cpu() { awk '{ print $14 + $15 }' "/proc/$hub/stat"; }
# warm-up: everyone connects and enters, then the measured part
"$bin/recvx-hub-client" 127.0.0.1:48400 load "$n" $((secs + 15)) > "$tmp/load.out" 2> "$tmp/load.err" &
load=$!
sleep 15
c0=$(cpu); t0=$(date +%s.%N)
sleep $((secs / 2))
"$bin/recvx-hub-client" 127.0.0.1:48400 status-json > "$tmp/mid.json"
wait "$load"; lrc=$?
c1=$(cpu); t1=$(date +%s.%N)
"$bin/recvx-hub-client" 127.0.0.1:48400 status-json > "$tmp/end.json"
rss=$(awk '/VmHWM/ { print $2 }' "/proc/$hub/status")
cat "$tmp/load.out"
fails=0
check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); fi; }
pct=$(awk -v a="$c0" -v b="$c1" -v s="$t0" -v e="$t1" -v t="$tck" 'BEGIN { printf "%.2f", 100 * (b - a) / t / (e - s) }')
p99=$(sed -n 's/.*age_p99_ms \([0-9]*\).*/\1/p' "$tmp/load.out")
lost=$(sed -n 's/.*lost \([0-9]*\).*/\1/p' "$tmp/load.out")
walking=$(sed -n 's/.*walking \([0-9]*\).*/\1/p' "$tmp/load.out")
halls=$(sed -n 's/.*"halls_open":\([0-9]*\).*/\1/p' "$tmp/mid.json")
inhalls=$(sed -n 's/.*"players_in_halls":\([0-9]*\).*/\1/p' "$tmp/mid.json")
drops=$(sed -n 's/.*"drops":{\([^}]*\)}.*/\1/p' "$tmp/end.json")
echo "hub: cpu ${pct}% of a core, peak rss ${rss} kB, halls ${halls}, players in halls ${inhalls}, drops {${drops}}"
check $([ "$lrc" = 0 ] && [ "${lost:-1}" = 0 ] && [ "${walking:-0}" = "$n" ] && echo 1) "$n players walked $secs s, none lost"
check $([ "${halls:-0}" = 7 ] && [ "${inhalls:-0}" = "$n" ] && echo 1) "7 halls with all $n players"
check $(awk -v p="$pct" 'BEGIN { print (p < 10) }') "hub CPU ${pct}% < 10% of a core"
check $([ "${rss:-99999}" -lt 32768 ] && echo 1) "hub peak RSS ${rss} kB < 32 MB"
check $([ -n "$p99" ] && [ "$p99" -lt 100 ] && echo 1) "pose age p99 ${p99} ms < 100 ms"
check $(echo "$drops" | tr ',' '\n' | awk -F: '$2 != 0 { bad = 1 } END { print !bad }') "no drops"
kill -TERM "$hub"; wait "$hub"; hub=""
grep -q "recvx-hub: stopped" "$tmp/hub.log" || { echo "FAIL: no clean stop"; fails=$((fails + 1)); }
[ "$fails" = 0 ] && echo "hub_load: passed" || { tail -5 "$tmp/hub.log"; echo "hub_load: $fails failures"; }
[ "$fails" = 0 ]
