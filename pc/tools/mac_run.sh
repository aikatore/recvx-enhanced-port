#!/bin/bash
# mac_run.sh <disc image> [arguments]: runs the macOS build on another machine over ssh, as if it were a local binary, so
# identity_check.sh (BIN_A or BIN_B: this script) compares it with a Linux build: the frame stream and the sound
# (pictures are another OpenGL implementation's). The RECVX_* environment and the arguments go along, the folder of
# --save-dir's run is copied over before and back after it.
# Env: MAC_SSH (the ssh command line with user@host), MAC_RECVX (the program there), MAC_ISO (the disc image there),
#      MAC_TMP (a folder there for the runs; each makes and deletes its own subfolder).
set -u
: "${MAC_SSH:?}" "${MAC_RECVX:?}" "${MAC_ISO:?}" "${MAC_TMP:?}"
shift   # (the disc image here)
a=("$@"); save=
for ((i = 0; i < ${#a[@]}; i++)); do [ "${a[i]}" = --save-dir ] && save=${a[i + 1]}; done
[ -n "$save" ] || { echo "mac_run: no --save-dir"; exit 2; }
d=$(dirname "$save"); r=$MAC_TMP/$(basename "$(dirname "$d")")-$(basename "$d")-$$
cmd="cd $(printf %q "$r") && env"
while IFS='=' read -r -d '' k v; do
  case $k in RECVX_ISO) ;; RECVX_* | SDL_*_DRIVER) cmd+=" $k=$(printf %q "${v//"$d"/$r}")" ;; esac
done < <(env -0)
cmd+=" caffeinate -di $(printf %q "$MAC_RECVX") $(printf %q "$MAC_ISO")"
for x in "$@"; do cmd+=" $(printf %q "${x//"$d"/$r}")"; done
tar -C "$d" -cf - --exclude=log.txt . | $MAC_SSH "mkdir -p $(printf %q "$r") && tar -C $(printf %q "$r") -xf -" || exit 2
$MAC_SSH "$cmd"; status=$?
$MAC_SSH "tar -C $(printf %q "$r") -czf - --exclude='rt*.bmp' --exclude='win_*.bmp' . && find $(printf %q "$r") -depth -delete" | tar -C "$d" -xzf - --exclude=./log.txt
exit $status
