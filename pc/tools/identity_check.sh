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
#   movie  new game with its opening movie played (no RECVX_SKIP_MOVIES: the decoder, the movie's sound); 1500 frames, vanilla
#   water  1/13, its water surface (bhObj005: the VU0 WAVE programs), walking; 1200 frames, enhanced
#   tour   14 rooms of every stage, 140 game frames each, walking (texture and effect variety: the CPU strips, scissor,
#          point projection); 2500 frames, vanilla
#   pipes  the pipe corridor 9/10, its four cameras (warps): ~330 groups of an alpha-tested, blended mesh (gs_flush's two-pass
#          runs); 1100 frames, enhanced
#   spawn  RECVX_SPAWN of four enemy types (Cerberus, Hunter, Bandersnatch, Bat) between 0/6 and 0/7, six room
#          changes: the spawned types' textures uploaded and released with the rooms; also compares each room arrival's
#          "texture entries and heap free" (64-bit: texture lists kept by copy keep their PC_SLOT cells); 2300 frames, vanilla
# Env: SCENARIOS (default the first four), EVERY (default 10), MAX_SECS per run (default 900), ENV (extra environment for both, e.g.
#      "RECVX_NATIVE3D=0", "RECVX_GLES=1"; ENV_A / ENV_B for one), ARGS (extra arguments for both), MENU legacy (default) or new,
#      INI (extra recvx.ini settings for both, e.g. "anti_aliasing=2 dithering=2"), ISO_B (side b's disc image: another
#      image of the same disc, e.g. its CHD; BIN_A and BIN_B may then be the same build).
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
  local bin=$1 d=$2 last=$3 mode=$4 in=$5 extra disc skip="RECVX_SKIP_MOVIES=1 RECVX_DISPLAY_HZ=2000"; shift 5
  [ -n "${movies:-}" ] && skip=
  [ "$d" = "${d%-a}" ] && extra=${ENV_B:-} disc=${ISO_B:-$ISO} || extra=${ENV_A:-} disc=$ISO
  mkdir -p "$d/save" "$d/frames" "$d/mods"
  { echo "show_fps = 0"; echo "difficulty_select = 0"; echo "fixed_cam_version = 1"; echo "fixed_cam_controls = 1"; printf "%s\n" ${INI:-}; } > "$d/save/recvx.ini"
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy $skip RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" \
    RECVX_INPUT="$in" RECVX_INTERP_T=0.5 RECVX_STREAM_HASH="$d/stream.txt" RECVX_AUDIO_DUMP="$d/audio.raw" \
    RECVX_DUMP_FRAMES="$d/frames" RECVX_DUMP_EVERY=$EVERY RECVX_DUMP_FROM=300 RECVX_EXIT_FRAME=$((last + 10)) "$@" ${ENV:-} $extra \
    timeout -s KILL "$MAX_SECS" "$bin" "$disc" --skip-intro --size 640x480 --"$mode" --save-dir "$d/save" $MARG ${ARGS:-} > "$d/log.txt" 2>&1
  rm -f "$d"/frames/rt*.bmp "$d"/frames/win_*.bmp
  for f in "$d"/frames/*.bmp; do [ -e "$f" ] || continue; n=${f##*_}; n=${n%.bmp}; [ $((10#$n)) -gt "$last" ] && rm -f "$f"; done   # (the exit races the last dumps)
  [ -f "$d/frames/$(printf frame_%05d.bmp "$last")" ] || { echo "$d: did not reach frame $last"; touch "$d/MISSING"; }
}
scenario() { # NAME BIN SIDE
  local d="$OUT/$1-$3"
  case $1 in
  intro) run "$2" "$d" 3000 vanilla "$NG" ;;
  play)  run "$2" "$d" 1800 enhanced "$NG,$WALK" RECVX_TELEPORT=1:0:6:0 RECVX_EQUIP=20:5:60 RECVX_INF_AMMO=1 ;;
  door)  run "$2" "$d" 1200 vanilla "$NG,400:up,412:-,420:cross,423:-,600:up,700:up+right,760:-,800:down,880:-" RECVX_TELEPORT=1:0:6:0 ;;
  fx)    run "$2" "$d" 1200 enhanced "$NG,400:up,460:right,500:-,700:down,760:-" RECVX_TELEPORT=1:0:3:0 RECVX_EFFECT=500:110:0:1 ;;
  movie) movies=1 run "$2" "$d" 1500 vanilla "$NG" ;;
  water) run "$2" "$d" 1200 enhanced "$NG,400:up,520:up+right,600:-,700:down,800:left,900:-" RECVX_TELEPORT=1:1:13:0 ;;
  pipes) run "$2" "$d" 1100 enhanced "$NG" RECVX_TELEPORT=1:9:10:0 RECVX_WARP=9:10:75:9.5:115:32768,9:10:180:35:80.5:32768,9:10:285:80.5:69.5:32768,9:10:390:81:24:32768 ;;
  spawn) run "$2" "$d" 2300 vanilla "$NG" RECVX_TELEPORT=1:0:6:0,300:0:7:0,300:0:6:0,300:0:7:0,300:0:6:0,300:0:7:0,300:0:6:0 RECVX_SPAWN=450:4,750:5,1050:9,1350:7,1650:4,1950:5 ;;
  tour)  run "$2" "$d" 2500 vanilla "$NG,340:up,380:up+left,405:up,435:-,490:up,530:up+left,555:up,585:-,640:up,680:up+left,705:up,735:-,790:up,830:up+left,855:up,885:-,940:up,980:up+left,1005:up,1035:-,1090:up,1130:up+left,1155:up,1185:-,1240:up,1280:up+left,1305:up,1335:-,1390:up,1430:up+left,1455:up,1485:-,1540:up,1580:up+left,1605:up,1635:-,1690:up,1730:up+left,1755:up,1785:-,1840:up,1880:up+left,1905:up,1935:-,1990:up,2030:up+left,2055:up,2085:-,2140:up,2180:up+left,2205:up,2235:-,2290:up,2330:up+left,2355:up,2385:-" RECVX_TELEPORT=1:0:11:0,140:1:2:0,140:1:13:0,140:2:1:0,140:3:6:0,140:3:19:0,140:4:1:0,140:6:5:0,140:6:9:0,140:7:10:0,140:7:23:0,140:9:5:0,140:9:13:0,140:9:16:0 ;;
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
  tex() { sed -n 's/^test: game frame [0-9]* in \(RM_[0-9]*: [0-9]* texture entries and [0-9]* KB heap free\).*/\1/p' "$1/log.txt"; }
  ta=$(tex "$a"); tb=$(tex "$b")
  if [ -n "$ta$tb" ]; then   # (RECVX_SPAWN's room arrivals; the room memory free differs by architecture: 64-bit works are larger)
    if [ "$ta" = "$tb" ]; then echo "$s: texture budgets identical over $(echo "$ta" | wc -l) room arrivals, last $(echo "$ta" | tail -1)"
    else echo "$s: texture budgets DIFFER:"; diff <(echo "$ta") <(echo "$tb") | sed 's/^/  /'; status=1; fi
  fi
done
ls "$OUT"/*/MISSING >/dev/null 2>&1 && status=1
exit $status
