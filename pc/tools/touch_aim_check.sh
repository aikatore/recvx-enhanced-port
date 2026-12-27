#!/bin/bash
# The touch controls' "Aim" Toggle and weapon wheel (docs/ANDROID.md "Aiming", "Weapon wheel") in the desktop's touch simulation (RECVX_TOUCH_SIM), headless:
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
#   wheel    a tap on R3 leaves the wheel open: a tap on a weapon takes it; a tap beside it, on R3 again: closed without one; with the aim on
#            the weapon goes down for it and up again
#   wstick   the stick picks (also with R3 held) and does not walk, neither while it is up nor on after the pick; a new touch walks
#   wpage    the page button in the middle, R1 too
#   wassign  a tap on an empty place, a weapon and a slot in the screen that opens, BACK clears nothing
#   wgrab    a grab closes it
#   message  while a message shows a tap on R1 or R3 leaves nothing on; after it R1 aims
#   knife    Quick Knife (R2) alike: drawn and up, the stick aims it down, CROSS slashes, slashes again, the gun is back after the second tap;
#            with the aim on: straight to the knife, back to the aimed gun
#   kbag     START with the knife out: the gun is back before the inventory opens
#   kwheel   a weapon from the wheel with the knife out: that one comes, not the gun before
#   words    fixed cameras: START says Inventory and opens it, SELECT the PAUSE menu; owords: Over Shoulder START says PAUSE and opens it, TRIANGLE
#            says Inventory and opens it, SELECT the map
#   kroom    a room change, kdeath: death, with the knife out: the gun is the weapon in the bag again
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
R1=0.8875:0.383 L2=0.1125:0.2917 R2=0.8875:0.2917 X=0.8188:0.704 O=0.90:0.596 T=0.8188:0.4875 Q=0.7375:0.596 START=0.903:0.0625 SELECT=0.194:0.0625
R3=0.6875:0.9125 WU=0.4875:0.3958 WR=0.628:0.5 WC=0.4875:0.5 FREE=0.55:0.75   # the wheel: up, right, the page, beside it
export RECVX_INF_HEALTH=1
run() { # NAME EXIT INI TOUCH [env...]
  local d=$out/$1 x=$2 ini=$3 t=$4; shift 4
  mkdir -p "$d/save" "$d/mods"
  printf "show_fps = 0\ndifficulty_select = 0\n$ini" > "$d/save/recvx.ini"
  cd "$d" || return   # (recvx-crash.log goes to the working folder)
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" RECVX_DISPLAY_HZ=2000 \
    RECVX_TOUCH_SIM=1 RECVX_TOUCH_SCRIPT="$t" RECVX_INPUT="$ng" RECVX_PAD_TRACE=1 RECVX_TELEPORT=30:1:9:0 RECVX_EQUIP=300:5:60 \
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
bag="RECVX_BAG=301:2:5:60,8:1,4:7,14:50" slots="weapon_slots_claire = 8 4 0 0 0 0 0 0\n"
run wheel 1300 "$slots" "$(tap 620 $R3),$(tap 680 $FREE),$(tap 720 $R3),$(tap 760 $R3),$(tap 800 $R3),$(tap 860 $WU),$(tap 960 $R1),$(tap 1040 $R3),$(tap 1100 $WR),$(tap 1220 $X)" "$bag" &
run wstick 1300 "$slots" "620:down:1:0.175:0.62,622:move:1:0.05:0.62,$(tap 660 $R3),720:up:1,$(stick 760 800 0.30:0.62),$(stick 880 920 0.05:0.62),1000:down:2:$R3,$(stick 1040 1060 0.175:0.45),1100:up:2,$(stick 1160 1200 0.05:0.62)" "$bag" &
run wpage 1000 "weapon_slots_claire = 8 0 0 0 0 4 0 0\n" "$(tap 620 $R3),$(tap 660 $WC),$(tap 700 $R1),$(tap 740 $WC),$(tap 780 $WR)" "$bag" &
run wassign 1100 "" "$(tap 620 $R3),$(tap 680 $WU),$(tap 820 0.272:0.25),$(tap 860 0.625:0.225),$(tap 920 0.925:0.04),$(tap 1000 0.925:0.04)" "$bag" &
wait
run wgrab 1100 "$slots" "$(tap 700 $R3)" RECVX_SPAWN=450:1.2@8 "$bag" &
run message 1200 "" "$(tap 800 $R1),$(tap 840 $R3),$(tap 900 $X),$(tap 960 $X),$(tap 1100 $R1)" RECVX_TEST_EXAMINE=450:4 &
k="RECVX_KNIFE_TRACE=1"
run knife 1480 "" "$(tap 620 $R2),700:down:1:0.175:0.62,702:move:1:0.175:0.80,$(tap 740 $X),$(tap 840 $X),940:up:1,$(tap 980 $R2),$(tap 1080 $R1),$(tap 1140 $R2),$(tap 1240 $R2),$(tap 1340 $X)" "$bag" $k &
run kbag 1000 "" "$(tap 620 $R2),$(tap 720 $START)" "$bag" $k &
wait
run kwheel 1100 "$slots" "$(tap 620 $R2),$(tap 720 $R3),$(tap 800 $WR)" "$bag" $k &
run kroom 1000 "" "$(tap 620 $R2)" "$bag" $k RECVX_TELEPORT=30:1:9:0,420:3:7:0 &
(unset RECVX_INF_HEALTH; run kdeath 1000 "" "$(tap 620 $R2)" "$bag" $k RECVX_HP=460:-5) &
wait
run words 1000 "" "$(tap 620 $START),$(tap 720 0.94:0.045),$(tap 820 $SELECT)" &
run owords 1100 "tps = 1\n" "$(tap 620 $T),$(tap 720 0.94:0.045),$(tap 820 $START)" &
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
check "wheel: a tap opens it, one beside it or on R3 closes it, one on a weapon takes it" "seq_in wheel 'wheel left open' 'wheel closed (a tap beside it)' 'wheel left open' 'wheel closed (its button)' 'wheel left open' 'wheel closed (picked)' 'weapons: Combat Knife' && [ \$(grep -ac 'for item' $out/wheel/log.txt) = 2 ]"
check "wheel: with the aim on, up again with the other weapon" "seq_in wheel 'aim on' '$up' '$down' 'wheel up' 'weapons: Shotgun' '$up' '$shot'"
check "wstick: a walking thumb stops and picks nothing, then the stick picks, a new touch walks" "seq_in wstick 'stick -1.00' 'wheel up' 'stick 0.00' 'd-pad 2' 'wheel closed (picked)' 'weapons: Shotgun' 'stick -1.00' 'game pad 00401'"
check "wstick: held R3 and the stick" "seq_in wstick 'weapons: Shotgun' 'stick -1.00' 'wheel up' 'd-pad 1' 'weapons: Combat Knife' 'wheel down' 'stick -1.00'"
check "wstick: no step while it is up" "! awk '/wheel up/ {u = 1} /wheel down/ {u = 0} u && /game pad/ && !/game pad 0000[04] / {f = 1} END {exit !f}' $out/wstick/log.txt"
check "wpage: the middle and R1 turn the page" "seq_in wpage 'wheel left open' 'part 4' 'control 6 down' 'part 4' 'part 1' 'weapons: Shotgun'"
check "wassign: an empty place leads to the shortcuts, BACK keeps them" "seq_in wassign 'an empty place' 'shortcut screen open' 'Combat Knife: shortcut 1' 'shortcut screen closed' && grep -q 'weapon_slots_claire = 8 0 0 0' $out/wassign/save/recvx.ini && ! grep -aq 'shortcut 1 cleared' $out/wassign/log.txt"
check "wgrab: ends it, it stays away" "seq_in wgrab 'wheel left open' 'wheel closed (not in play' && none_after wgrab 'wheel closed' 'wheel up'"
check "message: a tap in it leaves nothing on" "seq_in message 'control 6 down' 'control 9 down' 'control 1 down' 'aim on' '$up' && [ \$(grep -ac 'aim on' $out/message/log.txt) = 1 ] && ! grep -aq 'wheel left open' $out/message/log.txt"
kd='game pad 00052 mode 1/67'
check "knife: a tap draws it, the stick aims down, CROSS slashes twice, the gun is back after the second" "seq_in knife 'aim on (control 8)' 'knife: drawn' '$up' '$kd' 'game pad 00b52 mode 1/69' 'game pad 00052' 'game pad 00b52 mode 1/69' 'knife: back to the weapon before (slot 2'"
check "knife: from the aim to it and back to the aimed gun, which fires" "seq_in knife 'aim on (control 6)' '$up' 'knife: drawn' '$up' 'knife off, aim 6' 'knife: back' '$up' '$shot'"
check "kbag: the gun is back, then the inventory" "seq_in kbag 'knife: drawn' 'knife: back to the weapon before (slot 2' 'mode 5'"
check "kwheel: the weapon chosen comes" "seq_in kwheel 'knife: drawn' 'wheel closed (picked)' 'Shotgun' && ! grep -aq 'weapons: Combat Knife' $out/kwheel/log.txt"
check "kroom: the gun is back, the knife stays away" "seq_in kroom 'knife: drawn' 'aim off' 'knife: back to the weapon before (slot 2' && none_after kroom 'aim off' 'mode 1/64'"
check "kdeath: the gun is the weapon again" "seq_in kdeath 'knife: drawn' 'knife: out as the player died or changed: slot 2'"
check "words: fixed cameras: START the inventory, SELECT the PAUSE menu" "seq_in words 'words start=Inventory .*triangle=\$' 'control 10 down' 'mode 5' 'mode 2' 'control 11 down' 'mode 1'"
check "words: Over Shoulder: TRIANGLE the inventory, START the PAUSE menu" "seq_in owords 'words start=PAUSE select=Map triangle=Inventory' 'control 4 down' 'mode 5' 'mode 3' 'control 10 down' 'mode 1'"
check "no crash" "[ -z \"\$(find $out -name recvx-crash.log)\" ] && [ \$(grep -al 'test: exit at frame' $out/*/log.txt | wc -l) = 24 ]"
exit $fail
