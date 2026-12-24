#!/bin/bash
# Pushing with the analog stick pushed all the way (which runs): boxes are pushed from the run (player.c bhCPM2_act_run), the
# statue is turned from the walk that modern_glue.c push_pad makes of it. Eight games at once, some seconds.
#   the statue of RM_0150 (the game's only object to turn, objitm.c bhObj007), after its gas trap began: a full stick has
#     to turn it half round, which plays the scene that ends the trap. modern: the fixed cameras' Modern controls (the
#     stick follows the turn); tps: third person; fp: first person (its view stays, so only the turn's start is asked for).
#   the crate of RM_1080 (a box, bhObj001): box: Modern; boxtps: third person.
#   the original controls: classic: the walk turns the statue; classicrun, boxrun: the same and the crate with the run
#     button held (on the PS2 nothing moves then).
# The ctest push_check (label disc).
#   pc/tools/push_check.sh [OUT]
# Environment: RECVX_ISO (disc image; exit 77 without one), RECVX_BIN (binary, default build/pc/recvx). OUT must not
# exist; without it a temporary folder, removed afterwards (KEEP=1 keeps it).
out=${1:-}
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-}
bin=$(realpath "${RECVX_BIN:-$root/build/pc/recvx}")
[ -n "$iso" ] && [ -f "$iso" ] || { echo "push_check: no disc image (RECVX_ISO): skipped"; exit 77; }
if [ -z "$out" ]; then
  out=$(mktemp -d)
  trap '[ -n "${KEEP:-}" ] && echo "kept $out" || find "$out" -depth -delete' EXIT
else
  mkdir -p "$(dirname "$out")" && mkdir "$out" || { echo "$out exists (or cannot be made); give a new folder"; exit 2; }
fi
out=$(realpath "$out"); iso=$(realpath "$iso")
ng="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
run() { # CASE EXIT INI [VAR=value ...]
  local d=$out/$1 last=$2 ini=$3; shift 3
  mkdir -p "$d/save" "$d/mods"; printf '%b\n' "fixed_cam_version = 1\n$ini" > "$d/save/recvx.ini"
  (cd "$d" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 \
      RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" RECVX_INF_HEALTH=1 RECVX_MODERN_TRACE=1 RECVX_POSE_TRACE="$d/pose.txt" RECVX_INPUT="$ng" \
      RECVX_EXIT_FRAME=$last "$@" timeout -s KILL 300 "$bin" "$iso" --skip-intro --legacy-menu --size 320x240 --save-dir save > log.txt 2>&1) &
}
# it_flg 8: the sword was taken, so the room starts the trap's scene (about 500 frames); then beside the statue, facing it
statue="RECVX_FLAGS=7:8 RECVX_TELEPORT=30:0:15:0 RECVX_WARP=0:15:560:24:35:-16384"
box="RECVX_TELEPORT=30:1:8:0 RECVX_WARP=1:8:60:27.5:1:0"
tps="tps = 1\ntps_pad_controls = 1\ntps_pad_free_camera = 0"
run modern 1500 "fixed_cam_controls = 1" $statue RECVX_VPAD="1:leftx=0,960:leftx=0.5+lefty=-0.85,1120:leftx=1+lefty=0"
run tps 1500 "$tps" $statue RECVX_VPAD="1:leftx=0" RECVX_TPS_STICKS="1:0:0:0:0,960:0:1:0:0"
run fp 1200 "$tps\ntps_first_person = 1" $statue RECVX_VPAD="1:leftx=0" RECVX_TPS_STICKS="1:0:0:0:0,960:0:1:0:0"
run box 900 "fixed_cam_controls = 1" $box RECVX_VPAD="1:leftx=0,460:leftx=-0.9+lefty=-0.44"
run boxtps 900 "$tps" $box RECVX_VPAD="1:leftx=0" RECVX_TPS_STICKS="1:0:0:0:0,460:0:1:0:0"
run classic 1500 "fixed_cam_controls = 0" $statue RECVX_INPUT="$ng,960:up"
run classicrun 1500 "fixed_cam_controls = 0" $statue RECVX_INPUT="$ng,960:up+circle"
run boxrun 900 "fixed_cam_controls = 0" $box RECVX_INPUT="$ng,460:up+circle"
wait
fail=0
# pose.txt: frame mode0 mode1 mode2 mode3 ...; mode2 6 runs, 18 pushes a box, 22 turns the statue (mode3 5: it moves)
check() { # CASE TEXT AWK-CONDITION (ran, box, turn: frames of each; scene: the player taken by a scene after a turn)
  local r="CASE NOT RUN"
  [ -s "$out/$1/pose.txt" ] && grep -aq "test: exit at frame" "$out/$1/log.txt" && r=$(awk '$2 == 1 && $4 == 6 { ran++ } $2 == 1 && $4 == 18 && $5 == 5 { box++ }
    $2 == 1 && $4 == 22 && $5 == 5 { turn++ } $2 == 7 && turn { scene = 1 } END { print ('"$3"' ? "ok" : "FAIL"), "(run " ran+0 ", box " box+0 ", turn " turn+0 ", scene " scene+0 ")" }' "$out/$1/pose.txt")
  case $r in ok*) ;; *) fail=1 ;; esac
  echo "$1: $2: $r"
}
check modern "a full stick turns the statue all the way" "scene"
check tps "a full stick turns it in third person" "scene"
check fp "a full stick turns it in first person" "turn > 60"
check box "a full stick pushes a box" "box > 10"
check boxtps "a full stick pushes a box in third person" "box > 10"
check classic "Classic: walking turns the statue" "scene"
check classicrun "Classic: the run button held turns it too" "scene"
check boxrun "Classic: the run button held pushes a box" "box > 10"
exit $fail
