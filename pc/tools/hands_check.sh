#!/bin/bash
# Hands check: an imported model with hands of its own (The Darkside Chronicles' Claire and Leon) drawn in place of the
# player, the cutscene double and a cutscene cast record must not show the original character's hand pieces as well
# (pc/glue/cast_glue.c hands_hide, actor_glue.c actor_weapon_hands). The test aid RECVX_HANDS_CHECK logs, at each draw of
# such a model, every hand piece the game draws in the same frame on a hand the model has of its own ("hands: ... drawn
# with the original's hand piece") and, once per room and model, what it looked at ("hands: ... checked: n hand pieces").
# A case passes when its model was checked, nothing of the original's was drawn and the run ended normally:
#   fixed   the player as Claire (Costume 1) in 1/9, handgun drawn, fixed camera (the weapon file's hand pieces)
#   fp      the same in first person with the body, aiming (the hands in view)
#   double  Alfred's first appearance in 1020 (ev 1:1): Claire's double as the look, its cutscene hands 1000 / 1020
#   cast    Steve's scene in 2040 (ev 1:10), the cast of all models and imports (seed 7): Steve's record with his gold Lugers
#           (pieces 1090 / 1095: the hand the root, gun, slide, magazine below it) and Alfred's with his rifle (1152)
#           drawn as imported models (which ones depends on the import's list: with its monsters Steve's is Claire
#           (Costume 1), with the players alone Manuela Hidalgo). Before, pieces of more than one node were kept
#           whole: the original's gloved hands around the imported model's (this case failed, the others passed)
#   pc/tools/hands_check.sh OUT [CASES]   (CASES: default "fixed fp double cast"; about 12 seconds, parallel)
# Environment: RECVX_ISO (disc image), RECVX_BIN (binary, default build/pc/recvx; the x86_64 build too), DSC_IMPORT (a
# Darkside Chronicles import folder, mods/import/darkside of EXTRA > IMPORT; copied, default the repo's mods/import/darkside)
# or DSC_DISC (the Wii disc image: imported into OUT first, the players only). Without either it skips (exit 77).
out=$1; shift
root=$(cd "$(dirname "$0")/../.." && pwd)
iso=${RECVX_ISO:-$root/ISO/SLUS-20184 ROM.iso}
bin=$(realpath "${RECVX_BIN:-$root/build/pc/recvx}")
[ -n "$out" ] || { echo "usage: $0 OUT [CASES]"; exit 2; }
[ -f "$iso" ] || { echo "hands_check: no disc image (RECVX_ISO): skipped"; exit 77; }
mkdir -p "$out/mods/import" && out=$(realpath "$out")
imp=${DSC_IMPORT:-$root/mods/import/darkside}
if [ ! -f "$out/mods/import/darkside/manifest.txt" ]; then
  if [ -f "$imp/manifest.txt" ]; then
    cp -a "$imp" "$out/mods/import/darkside"   # (a copy: nothing of the run is written next to the user's import)
  elif [ -n "${DSC_DISC:-}" ]; then
    mkdir -p "$out/import/save"
    (cd "$out/import" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_UPDATE_CHECK=0 RECVX_MODS="$out/mods" RECVX_IMPORT=darkside \
      RECVX_IMPORT_WHAT=1 RECVX_IMPORT_ISO="$DSC_DISC" timeout -s KILL 900 "$bin" --save-dir save > log.txt 2>&1) || { echo "hands_check: the import failed"; exit 1; }
  else
    echo "hands_check: no Darkside Chronicles import (DSC_IMPORT) or disc (DSC_DISC): skipped"; exit 77
  fi
fi
# "You appear as" values with the Darkside import alone: 68 its first model, Claire (Costume 1); 73 Leon (Costume 1)
grep -q '^item|PCL1|' "$out/mods/import/darkside/manifest.txt" && grep -q '^item|PLO1|' "$out/mods/import/darkside/manifest.txt" ||
  { echo "hands_check: the import has no PCL1 / PLO1"; exit 1; }
ng="100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
run() { # CASE LOOK SEED "INI" LAST [VAR=value ...]
  local d=$out/$1 look=$2 seed=$3 ini=$4 last=$5; shift 5
  mkdir -p "$d/save"; rm -f "$d/log.txt" "$d/recvx-crash.log"
  printf "show_fps = 0\nskip_intro = 1\nupdate_check = 0\nimport_noask = 255\nappear_per_char = 1\nappear_claire = %d\nappear_chris = %d\nappear_in_cutscenes = 1\nenemy_seed = %d\n%b\n" \
    "$look" "$look" "$seed" "$ini" > "$d/save/recvx.ini"
  (cd "$d" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 RECVX_MODS="$out/mods" \
      RECVX_INPUT="$ng" RECVX_INF_HEALTH=1 RECVX_HANDS_CHECK=1 RECVX_CAST_TRACE=1 RECVX_EXIT_FRAME=$last "$@" \
      timeout -s KILL 300 "$bin" "$iso" --skip-intro --legacy-menu --dev --size 320x240 --save-dir save > log.txt 2>&1)
}
cases=${*:-fixed fp double cast}
for c in $cases; do
  case $c in
  fixed)  run fixed 68 1 "tps = 0" 800 RECVX_TELEPORT=30:1:9:0 RECVX_EQUIP=200:5:60 & ;;
  fp)     run fp 68 1 "tps = 1\ntps_first_person = 1\nfp_body = 1" 800 RECVX_TELEPORT=30:1:9:0 RECVX_EQUIP=200:5:60 RECVX_KEYS="600:Mouse_Right" & ;;
  double) run double 68 1 "" 1500 RECVX_TEST_SCENE=100:RM_1020:1:1 & ;;
  cast)   run cast 73 7 "" 1800 RECVX_TEST_SCENE=100:RM_2040:1:10 RECVX_CAST=1:all:imports & ;;
  *) echo "unknown case $c"; exit 2 ;;
  esac
done
wait
fail=0
check() { if eval "$2"; then echo "ok:   $1"; else echo "FAIL: $1"; fail=1; fi; }
for c in $cases; do
  l=$out/$c/log.txt
  case $c in fixed|fp) slot="slot 0 ";; double) slot="slot 2 ";; cast) slot="slot 1[1-6] ";; esac
  echo "case $c"
  check "the model drawn in its place was checked" "grep -aq 'hands: room [0-9]* frame [0-9]*: $slot(model [0-9]*) checked' $l"
  check "no hand piece of the original's drawn on it" "! grep -aq \"drawn with the original's hand piece\" $l"
  check "the run got to its end" "grep -aq 'test: exit at frame' $l && [ ! -e $out/$c/recvx-crash.log ]"
  grep -a "drawn with the original's hand piece" "$l" | head -4
done
exit $fail
