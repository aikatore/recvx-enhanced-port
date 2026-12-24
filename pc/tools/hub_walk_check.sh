#!/bin/sh
# hub_walk_check.sh BUILD_PC_DIR: the hub hall's walkable floor against its bounds (docs/HUB.md 6.4), in the game itself:
# one headless game in the hub (a local recvx-hub in a rootless network namespace, no internet: unshare -rn; the player's
# disc RECVX_ISO; exit 77 without either) is put at the start of each walk (RECVX_HUB_TEST=1: RECVX_WARP acts in the
# hub) and walks forward (up held) for 11 s. Each walk must get where the open floor lets it (its target line: the
# room's collision stops it there, not before) and the game must never put the player back on a spawn point (the
# out-of-the-hall rule: a walkable spot outside hub_hall.h's boxes). The walks: the arcade's passage behind each
# colonnade end to end through the niche under the landing (where the story's cocoon lies: no invisible wall there),
# into the passage through the colonnade's gaps on both sides, behind the pillars along both side walls, both lanes
# between the pillars, across the front of the stairs and the hall, along the entrance wall (from the lockers up to the
# desk: the props' boxes stop it there), the gallery's wings and its bridge, and up the main stairs (last: the climb
# ends on the landing).
set -u
bin=$(cd "$1" && pwd)
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "hub_walk_check: RECVX_ISO not set: skipped"; exit 77; }
if [ -z "${HUB_WALK_INSIDE:-}" ]; then
    HUB_WALK_INSIDE=1 unshare -rn true 2>/dev/null || { echo "hub_walk_check: unshare -rn not allowed here"; exit 77; }
    HUB_WALK_INSIDE=1 exec unshare -rn sh "$0" "$@"
fi
ip link set lo up
tmp=$(mktemp -d); hub=""
cleanup() { [ -n "$hub" ] && kill "$hub" 2>/dev/null; wait 2>/dev/null; [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
cat > "$tmp/hub.conf" <<EOF
port = 48401
listen = 127.0.0.1
sessions_per_ip = 8
key_file = $tmp/hub.key
ban_file = $tmp/hub.bans
EOF
"$bin/hub/recvx-hub" --config "$tmp/hub.conf" > "$tmp/hub.log" 2>&1 &
hub=$!
sleep 0.5
# the walks: start x z facing y floor, then the axis and the line it must reach (x< / x> / z< / z>). ay: 0 faces -z,
# 16384 -x, 32768 +z, 49152 +x. The player's radius is about 5.5: walls stop it that far off.
walks="
134 5 16384 0 0 x< 45 east passage, the niche, on west
6 5 49152 0 0 x> 95 west passage, the niche, on east
70 5 32768 0 0 z> 9 into the niche to its back wall
96 60 0 0 0 z< 8 through the east colonnade's gap into the passage
45 60 0 0 0 z< 8 through the west colonnade's gap into the passage
134 60 0 0 0 z< 25 behind the east pillars along the wall
6 60 0 0 0 z< 25 behind the west pillars along the wall
112 115 0 0 0 z< 25 the lane between the east pillars
26 115 0 0 0 z< 25 the lane between the west pillars
6 72 49152 0 0 x> 120 across the front of the stairs
14 97 49152 0 0 x> 120 in front of the lockers and the desk, across the hall
14 116 49152 0 0 x> 105 along the entrance wall from the lockers up to the desk
10 52 0 44 2 z< 8 the gallery's west wing
130 52 0 44 2 z< 8 the gallery's east wing
6 47 49152 44 2 x> 120 the gallery's bridge
70 110 0 0 0 z< 66 up the main stairs
"
warp=""; k=0
echo "$walks" | { while read -r x z a y f rest; do
    [ -n "$x" ] || continue
    warp="$warp${warp:+,}1:90:$((60 + 330 * k)):$x:$z:$a:$y:$f"; k=$((k + 1))
done; echo "$warp" > "$tmp/warp"; echo "$k" > "$tmp/n"; }
n=$(cat "$tmp/n")
# Up only from presented frame 340, some 50 after the first warp (hub frame 60, about presented frame 291): held from the
# start, a player whom the clock put on a spawn point near the main stairs was climbing them at the warp, and the climb went
# on there, out of the hall. Walk 1 (so some 9 s long) needs about 230 of its 330 frames.
env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$tmp/mods" \
    RECVX_HUB=127.0.0.1:48401 RECVX_HUB_TEST=1 RECVX_WARP="$(cat "$tmp/warp")" RECVX_NOCLIP=0:0 RECVX_INPUT=340:up \
    RECVX_EXIT_FRAME=$((60 + 330 * n + 450)) \
    timeout -s KILL 900 "$bin/recvx" "$iso" --skip-intro --size 320x240 --save-dir "$tmp/save" --log="$tmp/log.txt" > "$tmp/out.txt" 2>&1
# per walk (the lines from its warp to the next): the farthest it got on its axis, any spawn placement in between
echo "$walks" > "$tmp/walks"
awk -v len=330 '
    FNR == NR { if (NF >= 6) { w++; ax[w] = $6; lim[w] = $7; name[w] = ""; for (i = 8; i <= NF; i++) name[w] = name[w] " " $i }; next }
    /test: game frame / { k = int(($4 - 60) / len) + 1; if ($4 % len == 60 % len) k = 0 }   # (the warp frame itself: neither walk)
    k < 1 || k > w { next }
    /hub: placed on the spawn point/ { spawn[k]++ }
    /test: game frame .* pos / && ($4 - 60) % len >= 15 {   # (after the warp has acted)
        split(substr($0, index($0, " pos ") + 5), p, " ")
        v = (substr(ax[k], 1, 1) == "x" ? p[1] : p[3]) + 0
        if (!(k in best) || (substr(ax[k], 2) == "<" ? v < best[k] : v > best[k])) best[k] = v
    }
    END {
        for (k = 1; k <= w; k++) {
            ok = (k in best) && (substr(ax[k], 2) == "<" ? best[k] <= lim[k] : best[k] >= lim[k]) && !spawn[k]
            printf "%s walk %d%s: %s %s (reached %s)%s\n", ok ? "ok:  " : "FAIL:", k, name[k], ax[k], lim[k], (k in best) ? best[k] : "nothing",
                spawn[k] ? ", put back on a spawn point" : ""
            bad += !ok
        }
        exit bad != 0
    }' "$tmp/walks" "$tmp/out.txt"
r=$?
grep -q 'test: exit at frame' "$tmp/log.txt" || { echo "FAIL: the game did not end at its frame"; r=1; }
[ $r = 0 ] && echo "hub_walk_check: all walks ok" || echo "hub_walk_check: FAILED"
exit $r
