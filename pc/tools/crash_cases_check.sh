#!/bin/bash
# The crashes of the playtests with a random player (pc/tools/playtest.py), each as a short scripted game that must reach its
# last frame. About a minute in all.
#   map      the map of 3/21's floor once that room was visited (mp_flg 118): the map's data names an object it does not
#            have; 64-bit builds read behind their converted objects (map.c MapCodeProcess). Then every page of every building
#            in two games: all rooms visited (mp_flg), the arrows' way through the pages of areas 0-6 and 7-9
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
#   shot     Steve's scene at the main gate (0/3) left by a teleport while it runs, its room as BioRand's packs have it (the scene
#            changes no weapon, so the port loads its arms sounds and the player's again after it: biorand_glue.c shot_frame).
#            The player's came during the next room's load and its end set the free memory back below the room: the room's
#            sounds were read over its models (sdfunc.c LoadSoundPackFile)
#   held     a room script opens its door while a zombie holds the player or kills them: the next room posed the player on
#            the zombie's motions, which went with the old room (player.c bhInitRoomChangePlayer; also crashed 32-bit builds)
#   screen   the map or status screen's button one frame after the action button at a door a room script opens (9/8 to 9/11): the
#            door ran under the opening screen, and the next room was read over the screen's memory (room.c bhStartDoorDemo; crashed in
#            the map, map.c MapFuncExec, and drew the room into the status screen; 32-bit builds too). The door comes once the screen is closed;
#            lock: not held up by a script's own menu lock (st_flg 0x8 with no screen, 3/13)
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
      timeout -s KILL 200 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 ${opt:-} --save-dir save > log.txt 2>&1)
  if [ $? = ${want:-0} ]; then echo "ok:   $n"; else echo "FAIL: $n: $(grep -am1 'fatal' "$d/log.txt")"; fail=1; fi
}
for c in ${2:-map weapon spawn axe widow held screen exit shot}; do
  case $c in
  map) run map "$ng,900:triangle,905:-" 1100 RECVX_FLAGS=8:118 RECVX_TELEPORT=30:3:21:0
    all=$(printf '8:%d,' {0..255})
    for t in "3:21 up up left up left left left down right right right down down right right right up up up right up right right up down down" \
             "7:3 right up right down down down down down left left down down down down"; do
      set -- $t; r=$1; shift; in="$ng,900:triangle,905:-"; f=960
      for k; do in+=",$f:$k,$((f + 4)):-"; f=$((f + 40)); done
      run "map-pages-${r/:/-}" "$in" $f RECVX_FLAGS="$all" RECVX_TELEPORT=30:$r:0
    done ;;
  weapon) for b in select triangle start; do for k in 9 10 11 14; do run "weapon-$b-$k" "$ng,$((632 + k)):$b,$((637 + k)):-" 900 RECVX_TELEPORT=30:3:7:0 RECVX_EQUIP="300:9:15"; done; done ;;
  spawn) for k in 1 2; do run "spawn-$k" "$ng" 1300 RECVX_TELEPORT=30:3:7:0 RECVX_EQUIP="300:9:15" RECVX_SPAWN="$((300 + k)):1"; done ;;
  exit) for k in 1 2 3 4 5 6 7 8; do want=1 run "exit-$k" "$ng" 3000 RECVX_TELEPORT=30:3:7:0 RECVX_GLES=$((k % 2)) RECVX_TEST_CRASH=exit:$((400 + k * 25)); done ;;
  axe) run axe "$ng" 1300 RECVX_TELEPORT=30:3:7:0 RECVX_SPAWN="150:55,151:54,300:17" ;;
  widow) run widow "$ng" 1300 RECVX_TELEPORT=30:6:9:0 RECVX_SPAWN=150:23 ;;
  held)
    # (room:entry:case, event, its frame, health, the door's room; 1/12's stairs: the zombie grabs while the event waits)
    for t in "7:8:0:0 10 350 700:160 7090" "7:8:0:0 10 310 230:1 7090" "9:32:0:0 10 540 700:160 9321" "1:12:0:1 0 225 700:160 1000"; do
      set -- $t; n=held-${1//:/}-$3
      run "$n" "$ng" 1000 RECVX_SKIP_CINE=99999 RECVX_TELEPORT=30:$1 RECVX_SPAWN=200:1@3,201:1@3 RECVX_HP=$4 RECVX_TEST_EVENT=$3:0:$2
      grep -aq "player hit" "$out/$n/log.txt" && grep -aq "RM_$5 ready" "$out/$n/log.txt" || { echo "FAIL: $n: not hit, or the door's room was not reached"; fail=1; }
    done ;;
  screen)
    for b in triangle start; do   # (the screen left open, then closed)
      in="$ng,500:cross,501:cross+$b,503:$b,506:-"
      run "screen-$b-open" "$in" 640 RECVX_TELEPORT=30:9:8:0
      grep -aq "door: to 9/11" "$out/screen-$b-open/log.txt" && { echo "FAIL: screen-$b-open: the door ran under the screen"; fail=1; }
      run "screen-$b" "$in,650:$b,655:-" 900 RECVX_TELEPORT=30:9:8:0
      grep -aq "RM_9110 ready" "$out/screen-$b/log.txt" || { echo "FAIL: screen-$b: the door did not come after the screen"; fail=1; }
    done
    opt=--dev run screen-lock "$ng" 1500 RECVX_SKIP_CINE=99999 RECVX_TEST_SCENE=60:RM_3130:0:23,+90:RM_3150:1:0 RECVX_SCENE_TIMEOUT=200   # (a script's menu lock, no screen)
    grep -aq "RM_3150 ready" "$out/screen-lock/log.txt" || { echo "FAIL: screen-lock: the door waits for a screen that is not there"; fail=1; } ;;
  shot)
    mkdir -p "$out/shot-mods"
    RECVX_ISO=$iso python3 -c '
import sys; sys.path.insert(0, sys.argv[1]); import rdx
class A: iso = None
r = rdx.load_room(A, "0030"); d = bytearray(r.d); n = 0
for l in rdx.disasm(r)[0]:
    if " ArmsItemChange" in l: o = int(l.split()[0], 16); d[o:o + 2] = b"\3\0"; n += 1   # Endif, as no operation
assert n == 2
open(sys.argv[2], "wb").write(rdx.compress(bytes(d)))' "$root/pc/tools" "$out/shot-mods/RM_0030.RDX" || { echo "FAIL: shot: no room file"; fail=1; continue; }
    for t in 0 1; do   # (fixed cameras, third person)
      run "shot-$t" "$ng" 1300 RECVX_MODS="$(cd "$out" && pwd)/shot-mods" RECVX_TPS=$t RECVX_TELEPORT="30:0:3:0,200:7:16:0" RECVX_EQUIP=20:7:15 RECVX_WARP=0:3:10:12:45:0 RECVX_SKIP_CINE=99999
      grep -aq "the scene's weapon" "$out/shot-$t/log.txt" && grep -aq "the player's again" "$out/shot-$t/log.txt" || { echo "FAIL: shot-$t: the scene's sounds were not loaded"; fail=1; }
    done ;;
  esac
done
exit $fail
