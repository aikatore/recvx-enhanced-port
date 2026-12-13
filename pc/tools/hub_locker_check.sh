#!/bin/sh
# hub_locker_check.sh BUILD_PC_DIR: the co-op hub's locker (docs/HUB.md 5.14: the title's 3D look picker over PAUSE) and
# the rule for announcing our look: browsing announces nothing, a confirmed choice goes out once when the page closes,
# cancel sends nothing, and MODEL goes out at most once in 3 s (the last look wins). A local recvx-hub in a rootless
# network namespace (unshare -rn) and the player's disc (RECVX_ISO; exit 77 without either). Three headless games, each
# warped in front of the locker and pressing the action button there (RECVX_HUB_TEST=1: RECVX_WARP, RECVX_INPUT):
#   browse  twelve fast steps down the list, a page (R1), one more, confirm: several previews shown (in slot 1, never
#           slot 0), exactly one "hub: our look" line (one hubc_model call), after the preview was released
#   cancel  steps down, then Select: no "hub: our look", the save folder (recvx.ini: the setting) byte for byte as before
#   twice   a look confirmed, the locker again at once and another confirmed 2.5 s later: two lines, 3 s apart or more,
#           the second the later look (Claire, kind 0)
set -u
bin=$(cd "$1" && pwd)
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "hub_locker_check: RECVX_ISO not set: skipped"; exit 77; }
if [ -z "${HUB_LK_INSIDE:-}" ]; then
    HUB_LK_INSIDE=1 unshare -rn true 2>/dev/null || { echo "hub_locker_check: unshare -rn not allowed here"; exit 77; }
    HUB_LK_INSIDE=1 exec unshare -rn sh "$0" "$@"
fi
ip link set lo up
tmp=$(mktemp -d); hub=""
cleanup() { [ -n "$hub" ] && kill "$hub" 2>/dev/null; wait 2>/dev/null; [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
cat > "$tmp/hub.conf" <<EOF
port = 48400
listen = 127.0.0.1
sessions_per_ip = 64
key_file = $tmp/hub.key
ban_file = $tmp/hub.bans
EOF
"$bin/hub/recvx-hub" --config "$tmp/hub.conf" > "$tmp/hub.log" 2>&1 &
hub=$!
sleep 0.5
fails=0
check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); return 1; fi; }
sums() { (cd "$1" && find . -type f | LC_ALL=C sort | xargs sha256sum); }
# run NAME SECS INPUT: a game in the hub (its folder $tmp/NAME; the save folder of a first visit, prep's), in front of the
# locker, with that input; it ends at that presented frame (RECVX_EXIT_FRAME), the clock is only a net. The save folder's
# sums before and after: $tmp/NAME/{before,after}
run() {
    d="$tmp/$1"
    mkdir -p "$d/mods"
    if [ "$1" = prep ]; then mkdir -p "$d/save"; printf 'skip_intro = 1\nupdate_check = 0\n' > "$d/save/recvx.ini"; else cp -a "$tmp/prep/save" "$d/save"; fi
    sums "$d/save" > "$d/before"
    env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
        RECVX_HUB=127.0.0.1:48400 RECVX_HUB_FAKE=2 RECVX_HUB_TEST=1 RECVX_EXIT_FRAME=$(($2 * 30)) \
        RECVX_WARP=1:90:30:13:100:16384 RECVX_INPUT="$3" \
        timeout -s KILL $(($2 * 4 + 60)) "$bin/recvx" "$iso" --skip-intro --size 320x240 --save-dir "$d/save" --log="$d/log.txt" > "$d/out.txt" 2>&1
    sums "$d/save" > "$d/after"
    grep -q 'test: exit at frame' "$d/log.txt" || echo "note: $1 ended by the clock, not at its frame"
    grep -q 'fatal\|Segmentation\|recvx-crash' "$d/log.txt" && check 0 "$1: no crash"
    [ "$1" = prep ] && return
    check "$(grep -q 'hub menu: CHARACTER MODEL' "$d/log.txt" && grep -q 'lobby: model page' "$d/log.txt" && echo 1)" "$1: the locker opened the 3D picker"
    check "$(grep -q "hub: the locker's preview released" "$d/log.txt" && ! grep -q 'lobby: preview 0 ' "$d/log.txt" && echo 1)" "$1: the preview in slot 1 (never our player's slot 0), released"
}
looks() { grep -c 'hub: our look' "$1"; }
run prep 20 "0:-"   # (a first visit writes recvx.ini: the hub identity, the settings)
steps="700:down,702:-,704:down,706:-,708:down,710:-,712:down,714:-,716:down,718:-,720:down,722:-"
steps="$steps,724:down,726:-,728:down,730:-,732:down,734:-,736:down,738:-,740:down,742:-,744:down,746:-"

run browse 40 "600:cross,604:-,$steps,800:r1,804:-,900:down,904:-,1000:cross,1004:-"
l="$tmp/browse/log.txt"
check "$([ "$(grep -c 'lobby: preview 1 shows' "$l")" -ge 3 ] && echo 1)" "browse: the looks browsed shown in the viewer"
check "$([ "$(looks "$l")" = 1 ] && echo 1)" "browse: one MODEL for the whole browse ($(looks "$l") sent)"
check "$(awk '/preview released/ { r = 1 } /hub: our look/ { exit !r }' "$l" && echo 1)" "browse: sent when the page closed, not while browsing"

run cancel 35 "600:cross,604:-,700:down,702:-,704:down,706:-,708:down,710:-,800:down,804:-,900:select,904:-"
l="$tmp/cancel/log.txt"
check "$([ "$(looks "$l")" = 0 ] && echo 1)" "cancel: no MODEL ($(looks "$l") sent)"
check "$(cmp -s "$tmp/cancel/before" "$tmp/cancel/after" && echo 1)" "cancel: the look (recvx.ini) unchanged"

run twice 35 "600:cross,604:-,640:down,644:-,700:cross,704:-,735:cross,739:-,760:down,764:-,775:cross,779:-"
l="$tmp/twice/log.txt"
t=$(sed -n 's/^\[ *\([0-9.]*\)\] hub: our look.*/\1/p' "$l" | tr '\n' ' ')
check "$([ "$(looks "$l")" = 2 ] && [ "$(grep -c 'BioRand screen: Character Model' "$l")" = 2 ] && echo 1)" "twice: two confirmed looks, two MODELs"
check "$(echo "$t" | awk '{ exit !(NF == 2 && $2 - $1 >= 2.99) }' && echo 1)" "twice: the second waited for the 3 s (at $t)"
check "$(grep 'hub: our look' "$l" | tail -n 1 | grep -q 'kind 0 num 0' && echo 1)" "twice: the last look won (Claire)"

[ "$fails" = 0 ] && echo "hub_locker_check: all passed" || echo "hub_locker_check: $fails failed"
[ "$fails" = 0 ]
