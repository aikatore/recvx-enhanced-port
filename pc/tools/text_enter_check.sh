#!/bin/bash
# text_enter_check.sh BIN OUTDIR [ISO]
# The press that closes a text field is that field's alone (bindings.c kb_typed): headless runs from the title into
# MULTIPLAYER, a field opened with Enter (the character grid), then closed by keyboard Enter (a tap, held, held long
# then a new press), keypad Enter, Escape, the gamepad's Start, a click on OK; in the new menu's Co-op Settings
# (Player Name) and the lobby's JOIN GAME (Room Code or Address). Each case counts the log's "menu: text grid for"
# (the field opened again by the same Enter: one too many) and "menu: back from" (the Esc that cancelled it also
# left the page), and checks the typed name reached recvx.ini. A build before the fix fails the Enter and Esc cases.
# Also EXTRA > BIORAND's "experimental" notice (brn_menu.c): the Enter that opened the screen does not close it, OK (Enter,
# Esc, a pad's buttons, a tap) shows it again at the next opening, DON'T SHOW AGAIN never again, after a restart neither;
# not in BIORAND LEGACY and not in a scripted run (RECVX_INPUT).
# Exit status 1 on a failed case. OUTDIR must not exist (nothing is deleted); never commit it (pictures of the game).
set -u
BIN=$(realpath "$1"); OUT=$(realpath -m "$2")
ISO=${3:-${RECVX_ISO:-$(dirname "$(realpath "$0")")/../../ISO/SLUS-20184 ROM.iso}}
mkdir -p "$(dirname "$OUT")" && mkdir "$OUT" || { echo "text_enter_check: $OUT exists (or cannot be made); give a new folder"; exit 2; }

MP="100:Down,103:-,110:Down,113:-,120:Down,123:-,130:Down,133:-,150:Return,153:-"   # MULTIPLAYER (the title's fifth row)
SET="$MP,200:Down,203:-,210:Down,213:-,220:Down,223:-,240:Return,243:-"            # Co-op Settings: Player Name selected
JOIN="$MP,200:Down,203:-,210:Down,213:-,230:Return,233:-"                          # JOIN GAME: Room Code or Address selected

run() { # NAME LAST KEYS [env...]: the run's log in OUTDIR/NAME (SAVE: the save folder of an earlier run, a restart)
  local d="$OUT/$1" last=$2 keys=$3 save=${SAVE:-$OUT/$1/save}; shift 3
  mkdir -p "$save" "$d/mods" "$d/frames"
  [ -n "${SAVE:-}" ] || printf "show_fps = 0\nfixed_cam_version = 1\n" > "$save/recvx.ini"
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
    RECVX_DUMP_FRAMES="$d/frames" RECVX_DUMP_EVERY=10 RECVX_DUMP_FROM=280 RECVX_EXIT_FRAME="$last" RECVX_KEYS="$keys" "$@" \
    timeout -s KILL 300 "$BIN" "$ISO" --skip-intro --size 640x480 --save-dir "$save" > "$d/log.txt" 2>&1
}

# name last keys [env]: the field opened at 300 (settings) / 280 (JOIN), "AB" typed at 330
run set_return   420 "$SET,300:Return,303:-,350:Return,356:-" RECVX_LOBBY_KEYS="330:AB" &
run set_tap      420 "$SET,300:Return,303:-,350:Return,351:-" RECVX_LOBBY_KEYS="330:AB" &
run set_hold     500 "$SET,300:Return,303:-,350:Return,420:-,450:Return,453:-" RECVX_LOBBY_KEYS="330:AB" &
run set_kpenter  420 "$SET,300:Return,303:-,350:Keypad_Enter,356:-" RECVX_LOBBY_KEYS="330:AB" &
run set_escape   420 "$SET,300:Return,303:-,350:Escape,356:-" RECVX_LOBBY_KEYS="330:AB" &
run set_pad      420 "$SET" RECVX_VPAD="300:south,303:-,350:start,356:-" RECVX_LOBBY_KEYS="330:AB" &
run set_click    420 "$SET,300:Return,303:-" RECVX_MENU_MOUSE="340:510:310,350:510:310:l" RECVX_LOBBY_KEYS="330:AB" &
run join_return  400 "$JOIN,280:Return,286:-,330:Return,336:-" &
run join_escape  400 "$JOIN,280:Return,286:-,330:Escape,336:-" &
wait

# EXTRA > BIORAND's notice; bn_ok, bn_off and bn_after share a save folder: restarts of one installation
EX="100:Down,103:-,110:Down,113:-,120:Down,123:-,130:Return,133:-"   # EXTRA, on BIORAND
{ run bn_ok 480 "$EX,170:Return,230:-,240:Return,243:-,270:Escape,273:-,340:Return,343:-,400:Escape,403:-"
  cp "$OUT/bn_ok/save/recvx.ini" "$OUT/bn_ok/first.ini"
  SAVE="$OUT/bn_ok/save" run bn_off 480 "$EX,170:Return,173:-,210:Right,213:-,240:Return,243:-,270:Escape,273:-,340:Return,343:-"
  SAVE="$OUT/bn_ok/save" run bn_after 300 "$EX,170:Return,173:-"; } &
run bn_pad    480 "$EX" RECVX_VPAD="170:south,173:-,210:south,213:-,270:east,273:-,340:south,343:-,400:east,403:-" &
run bn_tap    300 "$EX,170:Return,173:-" RECVX_TOUCH_SIM=1 RECVX_TOUCH_SCRIPT="240:down:1:0.25:0.60,244:up:1" &
run bn_tapoff 300 "$EX,170:Return,173:-" RECVX_TOUCH_SIM=1 RECVX_TOUCH_SCRIPT="240:down:1:0.60:0.60,244:up:1" &
run bn_legacy 300 "$EX,160:Down,163:-,170:Return,173:-" &
run bn_script 300 "" RECVX_INPUT="100:down,103:-,110:down,113:-,120:down,123:-,130:cross,133:-,170:cross,173:-" &
wait

status=0
check() { # NAME GRIDS BACKS NAME_IN_INI
  local d="$OUT/$1" g b n
  g=$(grep -ac "menu: text grid for" "$d/log.txt"); b=$(grep -ac "menu: back from" "$d/log.txt")
  n=$(sed -n 's/^coop_name = //p' "$d/save/recvx.ini")
  if [ "$g" = "$2" ] && [ "$b" = "$3" ] && { [ -z "$4" ] || [ "$n" = "$4" ]; }; then echo "$1: ok"
  else echo "$1: FAIL (text grids opened $g, want $2; backs $b, want $3; coop_name '$n'${4:+, want '$4'})"; status=1; fi
}
check set_return  1 0 PlayerAB
check set_tap     1 0 PlayerAB
check set_hold    2 0 PlayerAB   # (held to 420: no second grid; the new press at 450 opens it, Enter on a row)
check set_kpenter 1 0 PlayerAB
check set_escape  1 0 ""
check set_pad     1 0 PlayerAB
check set_click   1 0 PlayerAB
check join_return 1 0 ""
check join_escape 1 0 ""
notice() { # NAME OPENED ANSWERS INI: the notice's log lines in order (s shown, o OK, x DON'T SHOW AGAIN); INI 1: never again is saved
  local log="$OUT/$1/log.txt" ini=${5:-$OUT/$1/save/recvx.ini} n a off
  n=$(grep -ac "biorand: native screen open" "$log")
  a=$(sed -n "s/.*biorand: notice shown.*/s/p; s/.*biorand: notice: OK.*/o/p; s/.*biorand: notice: DON'T.*/x/p" "$log" | tr -d '\n')
  off=$(grep -c "^biorand_notice_off = 1" "$ini")
  if [ "$n" = "$2" ] && [ "$a" = "$3" ] && [ "$off" = "$4" ]; then echo "$1: ok"
  else echo "$1: FAIL (BIORAND opened $n, want $2; notice '$a', want '$3'; saved off $off, want $4)"; status=1; fi
}
notice bn_ok     2 soso 0 "$OUT/bn_ok/first.ini"
notice bn_off    2 sx 1 "$OUT/bn_ok/save/recvx.ini"
notice bn_after  1 "" 1 "$OUT/bn_ok/save/recvx.ini"
notice bn_pad    2 soso 0
notice bn_tap    1 so 0
notice bn_tapoff 1 sx 1
notice bn_legacy 0 "" 0
notice bn_script 1 "" 0
exit $status
