#!/bin/bash
# The touch controls' "Aim" Toggle (docs/ANDROID.md "Aiming") in the desktop's touch simulation (RECVX_TOUCH_SIM), headless:
#   fire     fixed cameras: a tap on R1 aims and stays, the stick turns, CROSS fires, CIRCLE (run) ends it and she runs; free aim (L2) alike
#   tps      Over Shoulder: L2 aims, R2 fires, SQUARE (run) ends it
#   bound    aim on TRIANGLE (own bindings): the toggle follows it
#   menu     START with the aim on: it ends, the weapon comes down, the inventory opens
#   weapon   a weapon shortcut with the aim on: the weapon comes down, the other one goes up, still on
#   grab     a zombie's grab ends it for good
#   hit      a plain hit does not: the weapon goes up again
#   room     a room change ends it
#   scene    a scene that starts with the aim on (the music box room's) ends it for good
#   lighter  nothing that aims in the hand: the button is only held
#   hold     the setting on Hold
# About a minute; the ctest touch_aim_check (label disc).
#   pc/tools/touch_aim_check.sh [OUT]
# Environment: RECVX_ISO (disc image; exit 77 without one), RECVX_BIN (binary, default build/pc/recvx). OUT must not
# exist; without it a temporary folder, removed afterwards (KEEP=1 keeps it).
out=${1:-}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-}
bin=$(realpath "${RECVX_BIN:-$root/build/pc/recvx}")
[ -n "$iso" ] && [ -f "$iso" ] || { echo "touch_aim_check: no disc image (RECVX_ISO): skipped"; exit 77; }
if [ -z "$out" ]; then
  out=$(mktemp -d)
  trap '[ -n "${KEEP:-}" ] && echo "kept $out" || find "$out" -depth -delete' EXIT
else
  mkdir -p "$(dirname "$out")" && mkdir "$out" || { echo "$out exists (or cannot be made); give a new folder"; exit 2; }
fi
out=$(realpath "$out"); iso=$(realpath "$iso")
ng="90:down,93:-,100:cross,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
# the default layout at 640x480 (window fractions)
R1=0.8875:0.383 L2=0.1125:0.2917 R2=0.8875:0.2917 X=0.8188:0.704 O=0.90:0.596 T=0.8188:0.4875 Q=0.7375:0.596 START=0.903:0.0625
run() { # NAME EXIT INI TOUCH [env...]
  local d=$out/$1 x=$2 ini=$3 t=$4; shift 4
  mkdir -p "$d/save" "$d/mods"
  printf "show_fps = 0\ndifficulty_select = 0\n$ini" > "$d/save/recvx.ini"
  cd "$d" || return   # (recvx-crash.log goes to the working folder)
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" RECVX_DISPLAY_HZ=2000 \
    RECVX_TOUCH_SIM=1 RECVX_TOUCH_SCRIPT="$t" RECVX_INPUT="$ng" RECVX_PAD_TRACE=1 RECVX_TELEPORT=30:1:9:0 RECVX_EQUIP=300:5:60 RECVX_INF_HEALTH=1 \
    RECVX_EXIT_FRAME=$x "$@" timeout -s KILL 300 "$bin" "$iso" --skip-intro --size 640x480 --save-dir "$d/save" > "$d/log.txt" 2>&1
}
tap() { echo "$1:down:2:$2,$(($1 + 4)):up:2"; }
stick() { echo "$1:down:1:0.175:0.62,$(($1 + 2)):move:1:$3,$2:up:1"; }
A=$(tap 620 $R1)
run fire 1300 "" "$A,$(stick 700 740 0.05:0.62),$(tap 760 $X),$(tap 790 $X),$(tap 850 $O),$(stick 900 940 0.175:0.45),$(tap 1000 $L2),$(tap 1080 $X),$(tap 1150 $L2)" &
run tps 1000 "tps = 1\n" "$(tap 620 $L2),$(tap 700 $R2),$(tap 800 $Q)" &
run bound 1000 "pad_freeaim = none\npad_triangle = none\npad_reload = none\npad_r1 = north\nbindings_version = 5\n" "$(tap 620 $T),$(tap 700 $X),$(tap 800 $T)" &
run menu 900 "" "$A,$(tap 700 $START)" &
wait
run weapon 1000 "weapon_slots_claire = 8 0 0 0 0 0 0 0\n" "$A,$(tap 850 $X)" "RECVX_BAG=301:2:5:60,8:1" RECVX_KEYS=700:1,705:- &
run grab 1100 "" "$(tap 740 $R1)" RECVX_SPAWN=450:1.2@8 &
run hit 1100 "" "$A" RECVX_SPAWN=450:9@12 &
run room 1000 "" "$A" RECVX_TELEPORT=30:1:9:0,420:3:7:0 &
wait
run lighter 800 "" "$A" RECVX_EQUIP=300:55:1 &
run scene 1700 "" "$(tap 900 $R1)" RECVX_FLAGS=1:164,1:61 "RECVX_INPUT=$ng,1000:left,1010:-,1100:left,1103:-" &   # (the entry scene runs until about 820)
run hold 800 "touch_aim = 0\n" "620:down:2:$R1,700:up:2" &
wait
fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
seq_in() { # CASE PATTERN... : the patterns appear in this order
  local l=$out/$1/log.txt n=0; shift
  for p in "$@"; do n=$(grep -an "$p" "$l" | awk -F: -v n="$n" '$1 > n {print $1; exit}'); [ -n "$n" ] || return 1; done
}
none_after() { ! awk -v a="$2" -v b="$3" 'p && $0 ~ b {f = 1} $0 ~ a {p = 1} END {exit !f}' "$out/$1/log.txt"; }   # CASE A B: no B after A
up='game pad 00010 mode 1/6[45]' shot='game pad 00b1. mode 1/69' down='game pad .* mode 1/68'
check "fire: a tap aims, the stick turns, CROSS fires twice, still up" "seq_in fire 'aim on (control 6)' '$up' 'game pad 00014 mode 1/65' '$shot' 'game pad 00010' '$shot' 'game pad 00010'"
check "fire: run lowers the weapon, the stick runs or walks" "seq_in fire 'aim off (run)' '$down' 'game pad 00021 mode 0/3'"
check "fire: free aim is a toggle too" "seq_in fire 'aim on (control 7)' '$up' '$shot' 'aim off (control 7)' '$down'"
check "tps: L2 aims, R2 fires, run ends it" "seq_in tps 'aim on (control 7)' '$up' '$shot' 'game pad 00010' 'aim off (run)' '$down'"
check "bound: TRIANGLE aims" "seq_in bound 'aim on (control 4)' '$up' '$shot' 'game pad 00010' 'aim off (control 4)' '$down'"
check "menu: START ends the aim and opens the inventory" "seq_in menu 'aim on' '$up' \"aim off (a menu's button)\" '$down' 'mode 5'"
check "weapon: changed with the aim on, up again" "seq_in weapon 'aim on' '$up' '$down' 'weapons: Combat Knife' '$up' '$shot' && ! grep -aq 'aim off' $out/weapon/log.txt"
check "grab: ends it, the weapon stays down after it" "seq_in grab 'aim on' '$up' 'aim off (grabbed or dead)' && none_after grab 'aim off' 'mode 1/64'"
check "hit: the weapon goes up again" "seq_in hit 'aim on' '$up' 'test: exit at frame' && ! grep -aq 'aim off' $out/hit/log.txt"
check "room: ends it" "seq_in room 'aim on' '$up' 'aim off' && none_after room 'aim off' 'mode 1/64'"
check "scene: ends it, she is free after it" "seq_in scene 'aim on' '$up' 'aim off (no control)' 'game pad .* mode 0/2' && none_after scene 'aim off' '$up'"
check "lighter: no aim" "! grep -aq 'aim on' $out/lighter/log.txt && ! grep -aq 'mode 1/' $out/lighter/log.txt"
check "hold: up while held" "seq_in hold 'control 6 down' '$up' 'control 6 up' '$down' && ! grep -aq 'aim on' $out/hold/log.txt"
check "no crash" "[ -z \"\$(find $out -name recvx-crash.log)\" ] && [ \$(grep -al 'test: exit at frame' $out/*/log.txt | wc -l) = 11 ]"
exit $fail
