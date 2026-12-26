#!/bin/bash
# Game over retry check: Chris (part 2) in the prison's main gate (0/3 case 1) with "Extra Item Boxes and Herbs" on (an
# extra item box and planter stand there), a retry point there, killed by two zombies, "Yes" on the retry. Passes when
# the retry sets the room up again from the same file (both loads expand to the same size) and nothing crashed. Before
# the fix the extras' models loaded their textures while the retry read the room; the texture swizzle scratch lay at
# the room arena's top, over the packed room file, and the room set up from it crashed (bhSetRoom).
# Then a warp (F2, the scene runner) asked for during a game over: Claire's retry point in 6/0, dead in 0/5, a teleport to
# 5/1 while the game over runs (102 frames after the death: the door never ran, stuck for good) and as the continue starts
# (113: 6/0's scene took the motions the warp had put back, SetMtnNormal crashed in 5/1). Passes when the continue's room
# and then 5/1 are ready.
# Last, a warp out of a scene just skipped: the scene's end opened its own door (9/37 to 9/36) across the
# warp, and the warp's room drew the freed objects of the scene's. And a warp 2 frames after arriving in 3/18: during the fade
# its script changed the weapon, and that request took the place of the room's load (a black screen for good). Passes
# when the warp's rooms alone come up. About 30 seconds in all.
#   pc/tools/retry_check.sh OUT
# Environment: RECVX_ISO (disc image), RECVX_BIN (binary, default build/pc/recvx).
out=$1
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT"; exit 2; }
input="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
for f in $(seq 900 40 2500); do input="$input,$f:cross,$((f + 3)):-"; done   # the retry's "Yes" (its default)
rm -rf "$out"; mkdir -p "$out/save"
printf 'extra_objects = 1\nshow_fps = 0\n' > "$out/save/recvx.ini"
(cd "$out" && SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_SKIP_CINE=30 \
    RECVX_TELEPORT=1:0:3:0:1 RECVX_PLAYER=1 RECVX_RETRY=300 RECVX_HP=380:1 RECVX_SPAWN=400:1@3,410:1@3 RECVX_INPUT="$input" \
    RECVX_EXIT_FRAME=2600 timeout -s KILL 300 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 --save-dir save > log.txt 2>&1)
l=$out/log.txt; fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
check "the extras are in the room" "grep -aq 'extras: item_box in 0/3 case 1' $l"
check "the player died (health set, zombies hit)" "[ \$(grep -ac 'player hit' $l) -ge 2 ]"
check "the retry set the room up again" "grep -aq 'room: RM_0031 ready .* after the game start' $l"
check "both loads expanded the same file" "[ \$(grep -a 'room: RM_0031 .* KB expanded' $l | sed 's/,.*//' | sort -u | wc -l) -eq 1 ]"
check "no crash" "[ ! -e $out/recvx-crash.log ]"

input="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
for f in $(seq 1150 20 2590); do input="$input,$f:cross,$((f + 3)):-"; done
for x in 102 113; do
    d=$out/warp$x; mkdir -p "$d/save"
    (cd "$d" && SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 \
        RECVX_TELEPORT=300:6:0:0:0,100:0:5:0:0,$((300 + x)):5:1:0:0 RECVX_HP=700:-1 RECVX_INPUT="$input" \
        RECVX_EXIT_FRAME=2700 timeout -s KILL 300 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 --save-dir save > log.txt 2>&1)
    check "a warp $x frames after a death: the continue's room, then the warp's" \
        "[ \"\$(grep -aoE 'RM_[0-9]+ ready' $d/log.txt | tail -2 | tr '\n' ' ')\" = 'RM_6000 ready RM_5010 ready ' ]"
    check "no crash" "[ ! -e $d/recvx-crash.log ]"
done
input="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
for x in "9:37:0 20 21" "3:18:1 5 2"; do   # the scene's room and entry, skipped after, warp after (game frames)
    set -- $x; r=${1%:*}; d=$out/scene${r/:/}; mkdir -p "$d/save"
    (cd "$d" && SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 \
        RECVX_SKIP_CINE=$2 RECVX_TELEPORT=300:$1:0,$3:6:2:0:0,60:2:5:0:0 RECVX_INPUT="$input" \
        RECVX_EXIT_FRAME=1500 timeout -s KILL 300 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 --save-dir save > log.txt 2>&1)
    check "a warp out of the scene of ${r/://} as it is skipped or begins: the warp's rooms, not the scene's next" \
        "[ \"\$(grep -aoE 'RM_[0-9]+ ready' $d/log.txt | tail -3 | tr '\n' ' ')\" = 'RM_${r/:/}0 ready RM_6020 ready RM_2050 ready ' ]"
    check "no crash" "[ ! -e $d/recvx-crash.log ]"
done
exit $fail
