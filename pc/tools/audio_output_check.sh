#!/bin/bash
# The search for a sound output (pc/src/audio/audio.c open_output), Linux, silent, no sound server needed:
#   fall     PipeWire's and PulseAudio's libraries missing, ALSA plays (into a null device): ALSA is taken
#   nothing  ALSA's missing too: the game starts all the same, without sound, and names the package to install
#   chosen   SDL_AUDIO_DRIVER with a backend that does not exist: only that one is tried, the game starts without sound
# Usage: audio_output_check.sh BIN [ISO]   (BIN with the alsa and pulseaudio backends)
set -u
BIN=$(realpath "$1"); ISO=$(realpath "${2:-${RECVX_ISO:-$(dirname "$(realpath "$0")")/../../ISO/SLUS-20184 ROM.iso}}")
D=$(mktemp -d); trap 'find "$D" -depth -delete' EXIT
printf 'pcm.!default { type null }\nctl.!default { type null }\n' > "$D/.asoundrc"
mkdir -p "$D/two" "$D/three" "$D/mods"
touch "$D"/{two,three}/{libpipewire-0.3.so.0,libpulse.so.0} "$D/three/libasound.so.2"   # (empty: the loader refuses them)
status=0
run() { # NAME LIBDIR LINE [env...]: LINE must be in the log and the game must reach its last frame
  local n=$1 lib=$2 want=$3; shift 3
  env -u SDL_AUDIO_DRIVER HOME="$D" XDG_RUNTIME_DIR="$D" LD_LIBRARY_PATH="$D/$lib" SDL_VIDEO_DRIVER=offscreen RECVX_UPDATE_CHECK=0 \
    RECVX_MODS="$D/mods" RECVX_SKIP_MOVIES=1 RECVX_EXIT_FRAME=60 "$@" \
    timeout -k 5 60 "$BIN" "$ISO" --skip-intro --size 640x480 --save-dir "$D/$n" > "$D/$n.log" 2>&1
  local r=$?
  if [ $r -eq 0 ] && grep -aqF "$want" "$D/$n.log"; then echo "$n: ok"
  else echo "$n: FAILED (exit $r, expected \"$want\")"; grep -aE '^(audio|fatal):' "$D/$n.log"; status=1; fi
}
run fall two 'audio: alsa, output'
run nothing three 'audio: no output, the game continues without sound; missing: '
run chosen none 'audio: nosuch: no output' SDL_AUDIO_DRIVER=nosuch
exit $status
