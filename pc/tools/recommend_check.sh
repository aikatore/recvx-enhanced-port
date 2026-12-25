#!/bin/sh
# recommend_check.sh BUILD_PC_DIR: the first start's recommended settings and the in-game benchmark leave the player's
# settings and saves alone (src/host/recommend.h, pc/glue/bench_glue.c; docs/DEV_TOOLS.md "In-game benchmark"). Headless
# games with the player's disc (RECVX_ISO; exit 77 without it), RECVX_DETECT=1 (the detection also in a test run):
#   fresh     an empty save folder: the detection runs ("recommend: first start" in the log), recvx.ini gets defaults_version;
#             Banding Reduction stays off (dithering = 0)
#   existing  recvx.ini as the game wrote it (the fresh run's, without defaults_version: an older install), with every
#             combination of the five touched keys present or absent (32 starts): byte for byte as before, no detection
#   launcher  a partial recvx.ini as RecompLauncher writes before the first start (its settings page's keys): those keys
#             keep their values, only the others are detected (keys 0x1c: adaptive, dynamic resolution, HD)
#   bench     RECVX_BENCH=2 (the benchmark at the title, 2 rooms, then exit) over an existing install with third person on
#             and a save file: the save folder byte for byte as before (the temporary third person never written), a report
#             (.md and .csv) in the benchmark folder of the data folder (the run's current directory)
set -u
bin=$(cd "$1" && pwd)/recvx
iso=${RECVX_ISO:-}
[ -n "$iso" ] && [ -f "$iso" ] || { echo "recommend_check: RECVX_ISO not set: skipped"; exit 77; }
tmp=$(mktemp -d)
cleanup() { [ -n "${KEEP:-}" ] && echo "kept $tmp" || find "$tmp" -depth -delete; }
trap cleanup EXIT
fails=0
check() { if [ "$1" = 1 ]; then echo "ok:   $2"; else echo "FAIL: $2"; fails=$((fails + 1)); fi; }
# run NAME [env...]: a headless start in $tmp/NAME (its save/ as prepared), to the title and out (RECVX_EXIT_FRAME)
run() {
    d=$tmp/$1; shift
    mkdir -p "$d/save" "$d/mods"
    (cd "$d" && env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_UPDATE_CHECK=0 RECVX_MODS="$d/mods" RECVX_DETECT=1 \
        RECVX_EXIT_FRAME=${EXIT_FRAME:-420} "$@" timeout -s KILL 600 "$bin" "$iso" --skip-intro --size 640x480 --save-dir "$d/save" > "$d/log.txt" 2>&1)
}
has() { grep -aq "$2" "$1" && echo 1 || echo 0; }

# fresh
run fresh
check "$(has "$tmp/fresh/log.txt" 'recommend: first start (keys 0x1f)')" "fresh install: detection ran"
check "$(has "$tmp/fresh/save/recvx.ini" '^defaults_version = 1')" "fresh install: recvx.ini marked"
check "$(has "$tmp/fresh/save/recvx.ini" '^dithering = 0')" "fresh install: Banding Reduction off"

# existing: the fresh file as an older version wrote it (no defaults_version), touched keys taken out in every combination
grep -v '^defaults_version' "$tmp/fresh/save/recvx.ini" > "$tmp/base.ini"
keys="anti_aliasing interpolate_rate interpolate_adaptive dyn_res hd_textures"
bad=0; det=0; c=0
while [ $c -lt 32 ]; do
    rm_re='^$'; i=0
    for k in $keys; do [ $(( (c >> i) & 1 )) = 1 ] && rm_re="$rm_re|^$k ="; i=$((i + 1)); done
    mkdir -p "$tmp/ex$c/save"
    grep -Ev "$rm_re" "$tmp/base.ini" > "$tmp/ex$c/save/recvx.ini"
    cp "$tmp/ex$c/save/recvx.ini" "$tmp/ex$c.before"
    EXIT_FRAME=200 run "ex$c"
    cmp -s "$tmp/ex$c.before" "$tmp/ex$c/save/recvx.ini" || { bad=$((bad + 1)); echo "  changed: combination $c"; }
    grep -aq 'recommend: first start (keys' "$tmp/ex$c/log.txt" && det=$((det + 1))
    [ -z "${KEEP:-}" ] && find "$tmp/ex$c" -depth -delete
    c=$((c + 1))
done
check "$([ $bad = 0 ] && echo 1 || echo 0)" "existing install, 32 combinations of the touched keys: recvx.ini byte for byte ($bad changed)"
check "$([ $det = 0 ] && echo 1 || echo 0)" "existing install: no detection ($det ran)"

# launcher: its settings page's keys first
mkdir -p "$tmp/launcher/save"
printf 'fullscreen = 0\nfullscreen_exclusive = 0\nscale = 0\naspect = 2\nanti_aliasing = 0\ninterpolate = 1\ninterpolate_rate = 0\ntps = 0\ntps_first_person = 0\n' \
    > "$tmp/launcher/save/recvx.ini"
run launcher
check "$(has "$tmp/launcher/log.txt" 'recommend: first start (keys 0x1c)')" "launcher's partial file: only the keys it left out detected"
for kv in 'anti_aliasing = 0' 'interpolate_rate = 0' 'scale = 0' 'interpolate = 1'; do
    check "$(has "$tmp/launcher/save/recvx.ini" "^$kv\$")" "launcher's key kept: $kv"
done

# bench: an existing install (third person on, a save file), the benchmark, then the folder as before
mkdir -p "$tmp/bench/save"
sed -e 's/^tps = .*/tps = 1/' "$tmp/fresh/save/recvx.ini" > "$tmp/bench/save/recvx.ini"
cp "$tmp/fresh/save/recvx.key" "$tmp/bench/save/"   # (an install has its keys: without them the start writes new ones)
head -c 4096 /dev/urandom > "$tmp/bench/save/save00.sav"
(cd "$tmp/bench/save" && find . -type f -exec sha256sum {} + | sort) > "$tmp/bench.before"
EXIT_FRAME=100000 run bench RECVX_BENCH=2 RECVX_BENCH_ROOMS=2
(cd "$tmp/bench/save" && find . -type f -exec sha256sum {} + | sort) > "$tmp/bench.after"
check "$(has "$tmp/bench/log.txt" 'bench: done')" "benchmark: ran to its end"
check "$(cmp -s "$tmp/bench.before" "$tmp/bench.after" && echo 1 || echo 0)" "benchmark: the save folder byte for byte as before"
check "$(ls "$tmp/bench/benchmark/"recvx-benchmark-*.md > /dev/null 2>&1 && ls "$tmp/bench/benchmark/"recvx-benchmark-*.csv > /dev/null 2>&1 && echo 1 || echo 0)" \
    "benchmark: report and CSV in the data folder's benchmark folder"
check "$(has "$tmp/bench/benchmark/"recvx-benchmark-*.md 'Camera Mode (yours, the tour sets its own): Over Shoulder')" "benchmark: the report names the player's camera"
echo "$fails failures"
[ $fails = 0 ]
