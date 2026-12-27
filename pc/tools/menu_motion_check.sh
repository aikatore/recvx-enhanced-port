#!/bin/bash
# menu_motion_check.sh BIN OUTDIR [ISO]
# Lists that scroll in the in-between images (Smooth Menus, docs/MENUS.md): all pieces of all rows must move as one. Headless,
# the image halfway between two game frames (RECVX_INTERP_T=0.5) while Down is held in EXTRA > BIORAND's ITEMS (names, icons,
# tracks, values) and in its model list: each must be the new frame with the list half a scroll back; without a scroll (only
# the cursor moved) the rows must stand still. Exit status 1 if a column of a list is elsewhere, or nothing scrolled.
# Needs Python with numpy and Pillow. OUTDIR must not exist. Never commit it; it holds pictures of the game.
set -u
BIN=$(realpath "$1"); OUT=$(realpath -m "$2")
ISO=${3:-${RECVX_ISO:-$(dirname "$(realpath "$0")")/../../ISO/SLUS-20184 ROM.iso}}
mkdir -p "$(dirname "$OUT")" && mkdir "$OUT" || { echo "menu_motion_check: $OUT exists (or cannot be made); give a new folder"; exit 2; }
OPEN="100:down,103:-,110:down,113:-,120:down,123:-,130:cross,133:-,170:cross,173:-,200:r1,203:-,210:r1,213:-"   # EXTRA > BIORAND, ITEMS
run() { # NAME INPUT FROM LAST
  local d="$OUT/$1"
  mkdir -p "$d/frames" "$d/mods" "$d/save"
  printf 'show_fps = 0\ndifficulty_select = 0\n' > "$d/save/recvx.ini"
  env SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=dummy RECVX_AUDIO_DUMP=/dev/null RECVX_DISPLAY_HZ=2000 RECVX_SKIP_MOVIES=1 RECVX_UPDATE_CHECK=0 \
    RECVX_MODS="$d/mods" RECVX_INTERP_T=0.5 RECVX_INPUT="$2" RECVX_DUMP_FRAMES="$d/frames" RECVX_DUMP_EVERY=1 RECVX_DUMP_FROM="$3" \
    RECVX_EXIT_FRAME=$(($4 + 3)) timeout -s KILL 300 "$BIN" "$ISO" --skip-intro --size 640x480 --save-dir "$d/save" > "$d/log.txt" 2>&1
}
run items "$OPEN,240:down,320:-" 235 325 &
run models "$OPEN,220:r1,223:-,230:r1,233:-,240:r1,243:-,265:cross,268:-,280:down,370:-" 285 375 &
wait
python3 - "$OUT" <<'PY'
import os, sys
import numpy as np
from PIL import Image
LISTS = {   # y0, y1, the columns
    "items":  (92, 440, {"icons": (37, 65), "names": (72, 215), "tracks": (226, 330), "values": (350, 428)}),
    "models": (88, 370, {"names": (225, 470), "groups": (530, 620)}),
}
bad = 0
def box(d, kind, f, y0, y1, gold=False):
    p = f"{d}/frames/{kind}_{f:05d}.bmp"
    if not os.path.exists(p): return None
    if not gold: return np.asarray(Image.open(p).convert("L")).astype(int)[y0:y1]
    c = np.asarray(Image.open(p).convert("RGB")).astype(int)[y0:y1]
    return (c[..., 0] - c[..., 2]) * 3
def off(a, b, s):   # which part of the bright pixels differs if a is b with the list s px lower
    a, b = (a, b) if s >= 0 else (b, a)
    a, b = a[abs(s):], b[:len(b) - abs(s)]
    m = np.maximum(a, b) > 100
    return (np.abs(a - b)[m] > 60).mean() if m.any() else 0.0
for name, (y0, y1, cols) in LISTS.items():
    d = f"{sys.argv[1]}/{name}"
    scrolls = moves = wrong = 0
    x0, x1 = cols["names"]
    for f in range(236, 376):
        old, new, mid = (box(d, k, n, y0, y1) for k, n in (("frame", f - 1), ("frame", f), ("interp", f)))
        if old is None or new is None or mid is None or (old == new).all(): continue
        s = min(range(-160, 161), key=lambda s: (off(old[:, x0:x1], new[:, x0:x1], s), abs(s)))
        if off(old[:, x0:x1], new[:, x0:x1], s) > 0.2: continue   # (another list)
        if s: scrolls += 1
        else: moves += 1
        for c, (a, b) in cols.items():
            if c == "groups":   # small and dim: by their gold (the lines between them too), as the grey light bar over the background is as bright
                new, mid = (box(d, k, f, y0, y1, True) for k in ("frame", "interp"))
            e = off(mid[:, a:b], new[:, a:b], s // 2)
            if e > 0.2:
                wrong += 1
                if wrong <= 6: print(f"{name}: frame {f}, scrolled {s} px: {e:.0%} of the {c} are not halfway")
    print(f"{name}: {scrolls} scrolls, {moves} cursor moves, {wrong} columns out of place")
    bad |= wrong > 0 or not scrolls
print("FAIL" if bad else "PASS")
sys.exit(bad)
PY
