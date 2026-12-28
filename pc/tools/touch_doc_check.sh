#!/bin/bash
# Touch controls on the screens that read buttons a tap does not give (docs/ANDROID.md "Screens that take input"), in
# the desktop's touch simulation (RECVX_TOUCH_SIM), headless:
#   doc:     2/04's Message Card picked up: the reader is the d-pad mode (TM_DPAD 6), the d-pad's right arrow turns to
#            page 1, its left arrow back to page 0, right again, CIRCLE leaves ("You've filed ..."), a tap closes: play
#   closeup: 1/09's close-up (its event 13, "While PadCheck cancel"): the d-pad mode while the script waits, CIRCLE
#            goes back to play
#   oil:     8/00 case 1 with the oil pressure puzzle solved (ev_flg 64): its events 23-28 wait for a direction before the
#            zombies get up (issue 221: no controls, no way on); the d-pad mode, an arrow plays the scene, back to play
#   title:   Load Game and back: the title is a menu again (mode 1), not the inventory with a BACK that leads nowhere
# Before the fix the reader was the menus' compact set (a tap on the stick a click, no page turned) and the close-up a
# cutscene (a tap only confirmed: no way out). About a minute; the ctest touch_doc_check (label disc).
#   pc/tools/touch_doc_check.sh [OUT]
# Environment: RECVX_ISO (disc image; exit 77 without one), RECVX_BIN (binary, default build/pc/recvx). OUT must not
# exist; without it a temporary folder, removed afterwards (KEEP=1 keeps it).
out=${1:-}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-}
bin=$(realpath "${RECVX_BIN:-$root/build/pc/recvx}")
[ -n "$iso" ] && [ -f "$iso" ] || { echo "touch_doc_check: no disc image (RECVX_ISO): skipped"; exit 77; }
if [ -z "$out" ]; then
  out=$(mktemp -d)
  trap '[ -n "${KEEP:-}" ] && echo "kept $out" || find "$out" -depth -delete' EXIT
else
  mkdir -p "$(dirname "$out")" && mkdir "$out" || { echo "$out exists (or cannot be made); give a new folder"; exit 2; }
fi
out=$(realpath "$out"); iso=$(realpath "$iso")
ng="90:down,93:-,100:cross,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
# the default layout at 640x480 (window fractions): the d-pad's arrows right / left, CIRCLE, CROSS
R=0.22:0.62; L=0.12:0.62; O=0.89:0.58; X=0.82:0.70
run() { # NAME EXIT INPUT TOUCH [env...]
  local d=$out/$1 x=$2 in=$3 t=$4; shift 4
  mkdir -p "$d/save" "$d/mods"
  printf 'show_fps = 0\ndifficulty_select = 0\n' > "$d/save/recvx.ini"
  cd "$d" || return   # (recvx-crash.log goes to the working folder)
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
    RECVX_TOUCH_SIM=1 RECVX_TOUCH_SCRIPT="$t" RECVX_INPUT="$ng${in:+,$in}" RECVX_EXIT_FRAME=$x "$@" \
    timeout -s KILL 300 "$bin" "$iso" --skip-intro --size 640x480 --save-dir "$d/save" > "$d/log.txt" 2>&1
}
tap() { echo "$1:down:1:$2,$(($1 + 4)):up:1"; }
run doc 900 "500:cross,503:-" "$(tap 620 $R),$(tap 660 $L),$(tap 690 $R),$(tap 740 $O),$(tap 820 $X)" \
    RECVX_TELEPORT=1:2:4:0 RECVX_WARP=2:4:30:37:3:49152 &
run closeup 800 "" "$(tap 700 $O)" RECVX_TELEPORT=1:1:9:0 RECVX_TEST_EVENT=120:12:13 &
run oil 1200 "" "$(tap 850 0.17:0.54)" RECVX_PLAYER=1 RECVX_FLAGS=1:64 RECVX_TELEPORT=400:8:0:0:1 &
ng=90:down,93:- run title 700 "400:circle,403:-" "$(tap 200 0.50:0.52)" &
wait
fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
seq_in() { # LOG PATTERN... : the patterns appear in this order
  local l=$1 n=0; shift
  for p in "$@"; do n=$(grep -an "$p" "$l" | awk -F: -v n="$n" '$1 > n {print $1; exit}'); [ -n "$n" ] || return 1; done
}
d=$out/doc/log.txt; c=$out/closeup/log.txt
check "doc: the reader takes the d-pad, page 0" "seq_in $d 'touch: frame .* mode 6' 'touch: document page 0'"
check "doc: right, left, right turn the pages" "seq_in $d 'd-pad 2' 'document page 1' 'd-pad 8' 'document page 0' 'd-pad 2' 'document page 1'"
check "doc: CIRCLE leaves the reader, a tap closes" "seq_in $d 'document page 1' 'control 2 down' 'mode 5' 'a tap on the menu' 'mode 2'"
check "closeup: the waiting script takes the d-pad" "seq_in $c 'test: event 13' 'touch: frame .* mode 6'"
check "closeup: CIRCLE goes back to play" "seq_in $c 'mode 6' 'control 2 down' 'mode 2'"
o=$out/oil/log.txt
check "oil: the solved puzzle's script takes the d-pad and waits" "seq_in $o 'room: RM_8001 ready' 'touch: frame .* mode 6' 'd-pad 1' && ! sed -n '/mode 6/,/d-pad 1/p' $o | grep -aq 'mode 2'"
check "oil: an arrow plays the scene, then back to play" "seq_in $o 'mode 6' 'd-pad 1' 'mode 2'"
check "title: a menu again after Load Game" "seq_in $out/title/log.txt 'a tap on the menu' 'mode 0' 'mode 1' && [ \"\$(grep -a 'touch: frame .* mode' $out/title/log.txt | tail -1 | grep -c 'mode 1\$')\" = 1 ]"
check "no crash" "[ ! -e $out/doc/recvx-crash.log ] && [ ! -e $out/closeup/recvx-crash.log ] && [ ! -e $out/oil/recvx-crash.log ] && grep -aq 'test: exit at frame' $d && grep -aq 'test: exit at frame' $c && grep -aq 'test: exit at frame' $o"
exit $fail
