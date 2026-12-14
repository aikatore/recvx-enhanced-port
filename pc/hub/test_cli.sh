#!/bin/sh
# ctest hub_cli: the recvx-hub binary end to end in a rootless network namespace: a key made at the first start
# (mode 0600, its public key logged), a key readable by others refused, a bad config refused (exit 2), the
# example config accepted (halls_min: 5 halls open from the start), out-of-range halls_min / halls_open_at refused,
# a HELLO round trip, STATUS / status-json / OPER from localhost (and with oper_secret), a ban written to the ban
# file by atomic rename and read again after a restart, SIGHUP applying a new `halls`, SIGTERM stopping cleanly, a key
# rotation (--keys, --new-key, key_index switched by SIGHUP, bans kept).
# usage: test_cli.sh BIN_DIR SOURCE_DIR   (exit 77 without user namespaces)
bin=$(cd "$1" && pwd); src=$(cd "$2" && pwd)
if [ -z "${HUB_CLI_INSIDE:-}" ]; then
    HUB_CLI_INSIDE=1 unshare -rn true 2>/dev/null || { echo "hub_cli: unshare -rn not allowed here"; exit 77; }
    HUB_CLI_INSIDE=1 exec unshare -rn sh "$0" "$bin" "$src"
fi
set -u
tmp=$(mktemp -d); hub=""; fails=0
cleanup() { [ -n "$hub" ] && kill "$hub" 2>/dev/null; wait 2>/dev/null; find "$tmp" -depth -delete; }
trap cleanup EXIT
ip link set lo up
ok() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); fi; }
cli() { "$bin/recvx-hub-client" 127.0.0.1:48400 "$@"; }
start() { "$bin/recvx-hub" --config "$tmp/hub.conf" >> "$tmp/hub.log" 2>&1 & hub=$!; sleep 0.4; }
stop() { kill -TERM "$hub"; wait "$hub"; hub=""; }

cp "$src/recvx-hub.conf.example" "$tmp/hub.conf"
"$bin/recvx-hub" --config "$tmp/hub.conf" --halls 999 > /dev/null 2>&1; ok $([ $? = 2 ] && echo 1) "a bad value: refused (exit 2)"
"$bin/recvx-hub" --config "$tmp/hub.conf" --halls-min 0 > /dev/null 2>&1; ok $([ $? = 2 ] && echo 1) "halls_min 0: refused (exit 2)"
"$bin/recvx-hub" --config "$tmp/hub.conf" --halls-open-at 101 > /dev/null 2>&1; ok $([ $? = 2 ] && echo 1) "halls_open_at 101: refused (exit 2)"
start
ok $(kill -0 "$hub" 2>/dev/null && echo 1) "starts with the example config"
ok $([ "$(stat -c %a "$tmp/key")" = 600 ] && grep -q "made a new key in $tmp/key; its public key (index 0, for pinning in the game): [0-9a-f]\{64\}" "$tmp/hub.log" && echo 1) "a new key, mode 0600, its public key logged"
pk=$(sed -n 's/.*pinning in the game): \([0-9a-f]*\).*/\1/p' "$tmp/hub.log")
ok $(cli hello | grep -q "ok: CHALLENGE in .* static key index 0: $pk" && echo 1) "hello: a CHALLENGE with the logged key"
ok $(cli status | grep -q "^recvxhub_halls_max 8$" && echo 1) "status (Prometheus text)"
sleep 1   # (halls_open: counted once a second)
ok $(cli status-json | grep -q '"halls_open":5,"halls_max":8,"hall_capacity":32,"hall_list":\[{"hall":1,"players":0,.*{"hall":5,"players":0,[^]]*\]' && echo 1) "status-json: halls_min 5 open from the start"
id=0123456789abcdef0123456789abcdef
ok $(cli oper "ban $id 2" | grep -q "^banned $id for 2.0 h$" && echo 1) "oper ban"
sleep 1.5
ok $(grep -q "^ban $id [0-9]*$" "$tmp/bans" && [ "$(stat -c %a "$tmp/bans")" = 600 ] && [ ! -e "$tmp/bans.tmp" ] && echo 1) "the ban file written (atomic, 0600)"
ok $(cli oper "bans" | grep -q "^1 entries" && echo 1) "oper bans"
ok $(cli oper "find Nobody" | grep -q "nobody online" && echo 1) "oper find"
echo "oper_secret = s3cret" >> "$tmp/hub.conf"
kill -HUP "$hub"; sleep 0.4
ok $(cli oper "bans" | grep -q "^refused" && env RECVX_HUB_OPER_SECRET=s3cret "$bin/recvx-hub-client" 127.0.0.1:48400 oper "bans" | grep -q "^1 entries" &&
     echo 1) "oper_secret: OPER without it refused, with it (RECVX_HUB_OPER_SECRET) done"
sed -i '/^oper_secret = s3cret$/d' "$tmp/hub.conf"
echo "halls = 3" >> "$tmp/hub.conf"
kill -HUP "$hub"; sleep 0.4
ok $(cli status | grep -q "^recvxhub_halls_max 3$" && grep -q "reloaded" "$tmp/hub.log" && echo 1) "SIGHUP: halls 3"
sleep 1.2   # (halls 4 and 5 now above halls: empty, they close at once; halls_min 5 is clamped to 3)
ok $(cli status | grep -q "^recvxhub_halls_open 3$" && echo 1) "halls 3: the surplus halls closed, halls_min clamped"
stop
ok $(grep -q "recvx-hub: stopped" "$tmp/hub.log" && echo 1) "SIGTERM: a clean stop"
start
ok $(cli oper "bans" | grep -q "^1 entries" && echo 1) "the ban read again after a restart"
stop
# a key rotation as the server manager does it (HUB.md 3.3): --keys, --new-key, key_index + SIGHUP
hub_bin() { "$bin/recvx-hub" --config "$tmp/hub.conf" "$@"; }
ok $(hub_bin --keys | grep -qx "index 0: $pk (in use)" && echo 1) "--keys: the key in use"
line0=$(sed -n 1p "$tmp/key")
hub_bin --new-key > "$tmp/keys.txt"
pk1=$(sed -n 's/^index 1: \([0-9a-f]\{64\}\) (next)$/\1/p' "$tmp/keys.txt")
ok $([ -n "$pk1" ] && [ "$pk1" != "$pk" ] && grep -qx "index 0: $pk (in use)" "$tmp/keys.txt" && [ "$(sed -n 1p "$tmp/key")" = "$line0" ] &&
     [ "$(wc -l < "$tmp/key")" = 2 ] && [ "$(stat -c %a "$tmp/key")" = 600 ] && [ ! -e "$tmp/key.new" ] && echo 1) "--new-key: line 2 added, line 1 kept, 0600"
start
ok $(cli hello | grep -q "static key index 0: $pk" && echo 1) "with a next key: still index 0 in use"
sed -i 's/^key_index = 0$/key_index = 1/' "$tmp/hub.conf"
kill -HUP "$hub"; sleep 0.4
ok $(cli hello | grep -q "static key index 1: $pk1" && grep -q "static key index 1 in use: $pk1" "$tmp/hub.log" && echo 1) "key_index 1 + SIGHUP: the next key in use"
ok $(cli oper "bans" | grep -q "^1 entries" && echo 1) "bans kept over the switch"
stop
hub_bin --new-key > "$tmp/keys.txt"
ok $(grep -qx "index 1: $pk1 (in use)" "$tmp/keys.txt" && ! grep -q "index 0: $pk" "$tmp/keys.txt" && echo 1) "--new-key with index 1 in use: index 0 replaced"
sed -n 2p "$tmp/key" > "$tmp/key1" && chmod 600 "$tmp/key1"
hub_bin --key-file "$tmp/key1" > "$tmp/bad.log" 2>&1; rc=$?
ok $([ $rc = 1 ] && grep -q "key_index 1 but only 1 key" "$tmp/bad.log" && echo 1) "key_index 1 with one key: refused"
chmod 644 "$tmp/key"
"$bin/recvx-hub" --config "$tmp/hub.conf" > "$tmp/bad.log" 2>&1; rc=$?
ok $([ $rc = 1 ] && grep -q "chmod 600" "$tmp/bad.log" && echo 1) "a key readable by others: refused"
[ "$fails" = 0 ] && echo "hub_cli: passed" || { cat "$tmp/hub.log"; echo "hub_cli: $fails failures"; }
[ "$fails" = 0 ]
