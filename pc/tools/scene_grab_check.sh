#!/bin/bash
# Scene-while-held checks: Claire in Rockfort's music box room (1/9) with the password solved (ev_flg 164, 61: the music
# box scene plays at entry), spawned zombies (added enemies), and the d-pad press that drops the Bandersnatch (the
# room's events 15..19 start its scene on any direction, events 10..12). About 15 seconds in all.
#   1 held: the zombie grabs her, then the press. Passes when the scene took the held player and, once it handed her
#     back, the item box opens (the same free-player test as the inventory, doors and examining). Before the fix the
#     hold's flag (plp->flg 0x4) outlived the scene: she walked, but no menu, door or examine worked again and enemies
#     left her alone (event.c Player_controll PlCtr 128).
#   2 scene: the press before the grab. An added enemy must not grab the player a scene drives (mode0 7, stflg 0x10000:
#     eneset.c pc_call_enemy); before, the grab replaced mode 7 and the zombie bit her inside the scene.
#   3 low health: three zombies, health 5, no Infinite Health. Before, their bites inside the scene took her below 0
#     with the zombie's kill sequence cut off (stflg 0x40000): she walked on at negative health, the item box refused.
#     Passes when no "hp<0 while mode0 1" is seen and the run ends normally (a death before the scene is fine).
#   4 out of a scene: a teleport from the cargo hold (5/1) while its entry scene has the player's objects 0..2 on a
#     double (bhObjLinkSet), to 7/0 (entry 1), where that work has no model. Before, a segfault in bhControlObjItm
#     (njCalcPoint on mlwP NULL) at about game frame 230; passes when the run gets to its end.
#   5 a kill cut off: health 5, the zombie's bites take her below 0 and its kill sequence starts (stflg 0x40000: the
#     zombie plays the death), then the press. Before, the scene's hand-back left her walking at negative health
#     (player.c skips the death while 0x40000 is set); passes when she dies after the scene (mode0 3: the game over).
#   6 below 0 in the hold: as 5 with the press after the bite but before the kill sequence. Before, the zombie's
#     refused step set mode0 6 on the player the scene drives (mode2 8) and en01's PlayerControl called through
#     PlyDmgMode[8]: the game thread looped for good (the run never ended). Passes as 5.
#   7 no scene, a zombie's worm: Chris in the Antarctic passage (9/6, its zombies awake: flag 395) with Extra Enemies. The
#     worm that jumps on him must let him move again (issue 218). Before, eneset.c pc_call_enemy undid its hand-back (it
#     was not taken for its zombie's family) and he stood in the hold (mode0 4) for good. Passes when no hold lasts 600 frames.
#   pc/tools/scene_grab_check.sh OUT [CASES]   (CASES: default "1 2 3 4 5 6 7")
# Environment: RECVX_ISO (disc image), RECVX_BIN (binary, default build/pc/recvx).
out=$1
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build/pc/recvx}
[ -n "$out" ] || { echo "usage: $0 OUT [CASES]"; exit 2; }
ng="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
fail=0
run() { # CASE INPUT EXIT [VAR=value ...]
  local d=$out/$1 in=$2 last=$3; shift 3
  mkdir -p "$d/save"; rm -f "$d/log.txt" "$d/recvx-crash.log" "$d/save/recvx.ini"
  (cd "$d" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 \
      RECVX_FLAGS=1:164,1:61 RECVX_TELEPORT=30:1:9:0 RECVX_SHOVE_TRACE=1 RECVX_INPUT="$in" RECVX_EXIT_FRAME=$last "$@" \
      timeout -s KILL 200 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 --save-dir save > log.txt 2>&1)
  l=$d/log.txt
}
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
for c in ${2:-1 2 3 4 5 6 7}; do
  echo "case $c"
  case $c in
  1) run 1 "$ng,990:up,993:-" 1150 RECVX_INF_HEALTH=1 RECVX_SPAWN=600:1.2@8 RECVX_CHEAT_BOX=768   # (presented frames) the zombie holds her from about 978
     check "the zombie grabbed the player" "grep -aq 'test: shove frame [0-9]* grabbed' $l"
     check "the Bandersnatch's scene took her out of the hold" "grep -aq 'player free (mode 7, .*no release seen' $l"
     check "the item box opens after the scene" "grep -aq 'cheat: item box anywhere in 1/9 .*Opening the item box' $l"
     check "no crash" "[ ! -e $out/1/recvx-crash.log ]" ;;
  2) run 2 "$ng,940:up,943:-" 1400 RECVX_INF_HEALTH=1 RECVX_SPAWN=600:1.2@8 RECVX_CHEAT_BOX=900,1000,1100   # (the zombie may hold her after the scene)
     check "no grab while the scene drives her" "! grep -aq 'grabbed from mode 7' $l"
     check "the item box opens after the scene" "grep -aq 'cheat: item box anywhere in 1/9 .*Opening the item box' $l"
     check "no crash" "[ ! -e $out/2/recvx-crash.log ]" ;;
  3) run 3 "$ng,940:up,943:-" 1400 RECVX_HP=590:5 RECVX_SPAWN=600:1.2@8,602:1.2@6,604:1.2@10
     check "not alive at negative health" "! grep -aq 'hp<0 while mode0 1' $l"
     check "the run ended normally" "grep -aq 'test: exit at frame' $l"
     check "no crash" "[ ! -e $out/3/recvx-crash.log ]" ;;
  4) run 4 "$ng" 900 RECVX_FLAGS= RECVX_TELEPORT=1:5:1:0,150:7:0:1
     check "the run got to its end" "grep -aq 'test: exit at frame' $l"
     check "no crash" "[ ! -e $out/4/recvx-crash.log ]" ;;
  5|6) [ $c = 5 ] && p=1045 || p=1015   # (the zombie holds her from about 978 and bites at game frames 663 and 698)
     run $c "$ng,$p:up,$((p + 3)):-" 1300 RECVX_HP=590:5 RECVX_SPAWN=600:1.2@8
     check "below 0 in the zombie's hold" "grep -aq 'player hit, hp 5 -> -' $l"
     check "not alive at negative health" "! grep -aq 'hp<0 while mode0 1' $l"
     check "she dies after the scene" "grep -aq 'shove frame [0-9]* dying (from mode 1' $l"
     check "the run got to its end" "grep -aq 'test: exit at frame' $l"
     check "no crash" "[ ! -e $out/$c/recvx-crash.log ]" ;;
  7) run 7 "$ng" 3000 RECVX_FLAGS=1:395 RECVX_TELEPORT=30:9:6:0 RECVX_WARP=9:6:60:82:80:16384:28:1 RECVX_PLAYER=1 RECVX_INF_HEALTH=1 \
         RECVX_ENEMY_EXTRA=8 RECVX_ENEMY_SEED=3 RECVX_POSE_TRACE=pose.txt
     check "the worm climbs on him" "awk '\$7 == 445 { f = 1 } END { exit !f }' $out/7/pose.txt"
     check "he can move again after every hold" "awk '{ n = \$2 == 4 ? n + 1 : 0; if (n > m) m = n } END { exit !(NR > 2000 && m < 600) }' $out/7/pose.txt"
     check "no crash" "[ ! -e $out/7/recvx-crash.log ]" ;;
  esac
  [ $fail = 0 ] || grep -a 'cheat: item box\|grabbed\|hp<0\|dying' "$l" | head -5
done
exit $fail
