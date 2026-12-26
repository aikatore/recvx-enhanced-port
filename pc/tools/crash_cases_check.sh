#!/bin/bash
# The crashes of the playtests with a random player (pc/tools/playtest.py), each as a short scripted game that must reach its
# last frame. About a minute in all.
#   map      the map of 3/21's floor once that room was visited (mp_flg 118): the map's data names an object it does not
#            have; 64-bit builds read behind their converted objects (map.c MapCodeProcess)
#   weapon   the options, map and inventory buttons pressed in the frames after a weapon change in play (weapon wheel, quick knife): the
#            screen's file request failed and the weapon's file was taken for the screen's (system.c bhCheckSubTask)
#   spawn    an enemy added right after a weapon change: its model was written over the weapon's file on its way
#            (spawn_glue.c ready)
#   axe      an Armored Knight in play as a Monster Steve is added: the knight looked for his axe before his first step
#            (en54.c, en55.c CollCheck)
#   widow    a Giant Black Widow added in 6/9: she took the 45 babies of the room's three Black Widows, 30 fit (en23.c Init;
#            crashed 32-bit builds)
#   exit     the game thread ends the game (host_fatal, the decomp's exit(0) when the texture heap is full or a texture list is
#            bad) while the main thread draws: exit() there unmapped the graphics driver's context under the main thread
#            (host.c host_exit). Eight times, OpenGL and OpenGL ES: must end with code 1, not by a signal
#   pc/tools/crash_cases_check.sh OUT [CASES]
# Environment: RECVX_ISO (disc image), RECVX_BIN (binary, default build64/pc/recvx: most need a 64-bit build to crash).
out=$1
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=${RECVX_BIN:-$root/build64/pc/recvx}
[ -f "$iso" ] || { echo "no disc image (RECVX_ISO)"; exit 77; }
[ -n "$out" ] || { echo "usage: $0 OUT [CASES]"; exit 2; }
ng="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
fail=0
run() { # NAME INPUT EXIT [VAR=value ...]
  local d=$out/$1 in=$2 last=$3 n=$1; shift 3
  mkdir -p "$d/save"; rm -f "$d/log.txt" "$d/recvx-crash.log" "$d/save/recvx.ini"
  (cd "$d" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 \
      RECVX_SKIP_CINE=1 RECVX_INPUT="$in" RECVX_EXIT_FRAME=$last "$@" \
      timeout -s KILL 200 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 --save-dir save > log.txt 2>&1)
  if [ $? = ${want:-0} ]; then echo "ok:   $n"; else echo "FAIL: $n: $(grep -am1 'fatal' "$d/log.txt")"; fail=1; fi
}
for c in ${2:-map weapon spawn axe widow exit}; do
  case $c in
  map) run map "$ng,900:triangle,905:-" 1100 RECVX_FLAGS=8:118 RECVX_TELEPORT=30:3:21:0 ;;
  weapon) for b in select triangle start; do for k in 9 10 11 14; do run "weapon-$b-$k" "$ng,$((632 + k)):$b,$((637 + k)):-" 900 RECVX_TELEPORT=30:3:7:0 RECVX_EQUIP="300:9:15"; done; done ;;
  spawn) for k in 1 2; do run "spawn-$k" "$ng" 1300 RECVX_TELEPORT=30:3:7:0 RECVX_EQUIP="300:9:15" RECVX_SPAWN="$((300 + k)):1"; done ;;
  exit) for k in 1 2 3 4 5 6 7 8; do want=1 run "exit-$k" "$ng" 3000 RECVX_TELEPORT=30:3:7:0 RECVX_GLES=$((k % 2)) RECVX_TEST_CRASH=exit:$((400 + k * 25)); done ;;
  axe) run axe "$ng" 1300 RECVX_TELEPORT=30:3:7:0 RECVX_SPAWN="150:55,151:54,300:17" ;;
  widow) run widow "$ng" 1300 RECVX_TELEPORT=30:6:9:0 RECVX_SPAWN=150:23 ;;
  esac
done
exit $fail
