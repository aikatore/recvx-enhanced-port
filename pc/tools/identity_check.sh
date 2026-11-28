#!/bin/bash
# identity_check.sh BIN_A BIN_B OUTDIR [ISO]
# Render and audio identity of two builds (docs/ARCHITECTURE.md "Determinism"): scripted runs, headless, each binary
# with the same input, recording
#   - the frame stream's hash per game frame (RECVX_STREAM_HASH: everything the render thread gets, layout-independent),
#   - the audio mix, sample for sample (RECVX_AUDIO_DUMP: in step with the game's vblanks, see audio.c),
#   - every EVERY-th presented frame from 300 on as a BMP (in-between images at RECVX_INTERP_T=0.5 in enhanced mode),
# and compares them. Exit status 1 if anything differs or a run did not get to its last frame.
# Scenarios (SCENARIOS, default all):
#   intro  new game: the opening cutscene (voices, music), Claire's cell; 3000 frames, vanilla
#   play   layout_check.sh's run in 0/6 (walk, shoot, zombies; SE, MIDI); 1800 frames, enhanced
#   door   0/6 through the door to 0/7 (the door animation and its sounds), walking on; 1200 frames, vanilla
#   fx     the courtyard 0/3 (rain, fire) with a full-screen distortion (effect 110); 1200 frames, enhanced
# Env: SCENARIOS, EVERY (default 10), MAX_SECS per run (default 900), ENV (extra environment for both, e.g.
#      "RECVX_NATIVE3D=0"; ENV_A / ENV_B for one), ARGS (extra arguments for both), MENU legacy (default) or new.
# OUTDIR must not exist (nothing is deleted). Never commit it: it holds pictures and sound of the game.
set -u
A=$(realpath "$1"); B=$(realpath "$2"); OUT=$(realpath -m "$3")
ISO=${4:-${RECVX_ISO:-$(dirname "$(realpath "$0")")/../../ISO/SLUS-20184 ROM.iso}}
MAX_SECS=${MAX_SECS:-900}; EVERY=${EVERY:-10}; MENU=${MENU:-legacy}
mkdir -p "$(dirname "$OUT")" && mkdir "$OUT" || { echo "identity_check: $OUT exists (or cannot be made); give a new folder"; exit 2; }
if [ "$MENU" = new ]; then
  NG="90:down,93:-,100:cross,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"; MARG=
else
  NG="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"; MARG=--legacy-menu
fi
WALK="400:up,520:up+right,560:up,640:up+circle,760:left,800:up+circle,900:down,960:-,1000:r1,1020:r1+cross,1024:r1,1040:r1+cross,1044:r1,1060:-,1100:up+left,1200:up,1300:-"

run() { # BIN DIR LAST MODE INPUT [env...]
  local bin=$1 d=$2 last=$3 mode=$4 in=$5 extra; shift 5
  [ "$d" = "${d%-a}" ] && extra=${ENV_B:-} || extra=${ENV_A:-}
  mkdir -p "$d/save" "$d/frames" "$d/mods"
  { echo "show_fps = 0"; echo "difficulty_select = 0"; echo "fixed_cam_version = 1"; echo "fixed_cam_controls = 1"; } > "$d/save/recvx.ini"
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
    RECVX_INPUT="$in" RECVX_INTERP_T=0.5 RECVX_STREAM_HASH="$d/stream.txt" RECVX_AUDIO_DUMP="$d/audio.raw" \
    RECVX_DUMP_FRAMES="$d/frames" RECVX_DUMP_EVERY=$EVERY RECVX_DUMP_FROM=300 RECVX_EXIT_FRAME=$((last + 10)) "$@" ${ENV:-} $extra \
    timeout -s KILL "$MAX_SECS" "$bin" "$ISO" --skip-intro --size 640x480 --"$mode" --save-dir "$d/save" $MARG ${ARGS:-} > "$d/log.txt" 2>&1
  rm -f "$d"/frames/rt*.bmp "$d"/frames/win_*.bmp
  for f in "$d"/frames/*.bmp; do n=${f##*_}; n=${n%.bmp}; [ $((10#$n)) -gt "$last" ] && rm -f "$f"; done   # (the exit races the last dumps)
  [ -f "$d/frames/$(printf frame_%05d.bmp "$last")" ] || { echo "$d: did not reach frame $last"; touch "$d/MISSING"; }
}
scenario() { # NAME BIN SIDE
  local d="$OUT/$1-$3"
  case $1 in
  intro) run "$2" "$d" 3000 vanilla "$NG" ;;
  play)  run "$2" "$d" 1800 enhanced "$NG,$WALK" RECVX_TELEPORT=1:0:6:0 RECVX_EQUIP=20:5:60 RECVX_INF_AMMO=1 ;;
  door)  run "$2" "$d" 1200 vanilla "$NG,400:up,412:-,420:cross,423:-,600:up,700:up+right,760:-,800:down,880:-" RECVX_TELEPORT=1:0:6:0 ;;
  fx)    run "$2" "$d" 1200 enhanced "$NG,400:up,460:right,500:-,700:down,760:-" RECVX_TELEPORT=1:0:3:0 RECVX_EFFECT=500:110:0:1 ;;
  esac
}
status=0
for s in ${SCENARIOS:-intro play door fx}; do
  scenario $s "$A" a & scenario $s "$B" b & wait
  a=$OUT/$s-a; b=$OUT/$s-b
  same=0; diff=0; list=""
  for f in $(cd "$a/frames" && ls); do
    [ -f "$b/frames/$f" ] || { diff=$((diff + 1)); list="$list ${f%.bmp}(only a)"; continue; }
    if cmp -s "$a/frames/$f" "$b/frames/$f"; then same=$((same + 1)); else diff=$((diff + 1)); list="$list ${f%.bmp}"; fi
  done
  sd=$(diff "$a/stream.txt" "$b/stream.txt" | grep -c '^<')
  first=$(diff "$a/stream.txt" "$b/stream.txt" | grep -m1 '^<' | cut -d' ' -f2)
  if cmp -s "$a/audio.raw" "$b/audio.raw"; then au="identical"; else au="DIFFER ($(cmp "$a/audio.raw" "$b/audio.raw" 2>&1 | head -1))"; status=1; fi
  echo "$s: frames $same identical, $diff differ${list:+:$list}; stream $(wc -l < "$a/stream.txt") frames, $sd differ${first:+ (first: frame $first)}; audio $(($(stat -c %s "$a/audio.raw") / 4)) samples, $au"
  [ $diff -eq 0 ] && [ $same -gt 0 ] && [ "$sd" -eq 0 ] || status=1
done
ls "$OUT"/*/MISSING >/dev/null 2>&1 && status=1
exit $status
