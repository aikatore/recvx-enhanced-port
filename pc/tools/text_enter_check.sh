#!/bin/bash
# text_enter_check.sh BIN OUTDIR [ISO]
# The press that closes a text field is that field's alone (bindings.c kb_typed): headless runs from the title into
# MULTIPLAYER, a field opened with Enter (the character grid), then closed by keyboard Enter (a tap, held, held long
# then a new press), keypad Enter, Escape, the gamepad's Start, a click on OK; in the new menu's Co-op Settings
# (Player Name) and the lobby's JOIN GAME (Room Code or Address). Each case counts the log's "menu: text grid for"
# (the field opened again by the same Enter: one too many) and "menu: back from" (the Esc that cancelled it also
# left the page), and checks the typed name reached recvx.ini. A build before the fix fails the Enter and Esc cases.
# Exit status 1 on a failed case. OUTDIR must not exist (nothing is deleted); never commit it (pictures of the game).
set -u
BIN=$(realpath "$1"); OUT=$(realpath -m "$2")
ISO=${3:-${RECVX_ISO:-$(dirname "$(realpath "$0")")/../../ISO/SLUS-20184 ROM.iso}}
mkdir -p "$(dirname "$OUT")" && mkdir "$OUT" || { echo "text_enter_check: $OUT exists (or cannot be made); give a new folder"; exit 2; }

MP="100:Down,103:-,110:Down,113:-,120:Down,123:-,130:Down,133:-,150:Return,153:-"   # MULTIPLAYER (the title's fifth row)
SET="$MP,200:Down,203:-,210:Down,213:-,220:Down,223:-,240:Return,243:-"            # Co-op Settings: Player Name selected
JOIN="$MP,200:Down,203:-,210:Down,213:-,230:Return,233:-"                          # JOIN GAME: Room Code or Address selected

run() { # NAME LAST KEYS [env...]: the run's log in OUTDIR/NAME
  local d="$OUT/$1" last=$2 keys=$3; shift 3
  mkdir -p "$d/save" "$d/mods" "$d/frames"
  printf "show_fps = 0\nfixed_cam_version = 1\n" > "$d/save/recvx.ini"
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
    RECVX_DUMP_FRAMES="$d/frames" RECVX_DUMP_EVERY=10 RECVX_DUMP_FROM=280 RECVX_EXIT_FRAME="$last" RECVX_KEYS="$keys" "$@" \
    timeout -s KILL 300 "$BIN" "$ISO" --skip-intro --size 640x480 --save-dir "$d/save" > "$d/log.txt" 2>&1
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
exit $status
