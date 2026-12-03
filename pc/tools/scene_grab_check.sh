#!/bin/bash
# Scene-while-held check: Claire in Rockfort's music box room (1/9) with the password solved (ev_flg 164, 61: the music
# box scene plays at entry), a zombie spawned that grabs her, then the d-pad press that would break free, which also
# drops the Bandersnatch (the room's events 15..19 start its scene on any direction, events 10..12). Passes when the
# scene took the held player and, once it handed her back, the item box opens (the same free-player test as the
# inventory, doors and examining). Before the fix the hold's flag (plp->flg 0x4) outlived the scene: she walked, but no
# menu, door or examine worked again and enemies left her alone (event.c Player_controll PlCtr 128). About 1 minute.
#   pc/tools/scene_grab_check.sh OUT
# Environment: RECVX_ISO (disc image), RECVX_BIN (binary, default build/pc/recvx).
out=$1
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT"; exit 2; }
input="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
input="$input,990:up,993:-"   # (presented frames) the zombie holds her from about 978
mkdir -p "$out/save"; rm -f "$out/log.txt" "$out/recvx-crash.log" "$out/save/recvx.ini"
(cd "$out" && SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_INF_HEALTH=1 \
    RECVX_FLAGS=1:164,1:61 RECVX_TELEPORT=30:1:9:0 RECVX_SPAWN=600:1.2@8 RECVX_SHOVE_TRACE=1 RECVX_CHEAT_BOX=768 \
    RECVX_INPUT="$input" RECVX_EXIT_FRAME=1150 timeout -s KILL 200 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 \
    --save-dir save > log.txt 2>&1)
l=$out/log.txt; fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
check "the zombie grabbed the player" "grep -aq 'test: shove frame [0-9]* grabbed' $l"
check "the Bandersnatch's scene took her out of the hold" "grep -aq 'player free (mode 7, .*no release seen' $l"
check "the item box opens after the scene" "grep -aq 'cheat: item box anywhere in 1/9 .*Opening the item box' $l"
check "no crash" "[ ! -e $out/recvx-crash.log ]"
[ $fail = 0 ] || grep -a 'cheat: item box' $l
exit $fail
