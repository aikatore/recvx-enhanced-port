#!/usr/bin/env python3
"""brn_door_walk.py BIN RUN_DIR OUT [N] [DOOR...]: a headless door walk in a native BioRand run (docs/BIORAND_INGAME.md
"M8"). For each door tested (run.json's doors/<room>:<id> leading somewhere, not a locked side, a key door, a script-only
door or the start room's cell door; N of them picked by name order with a stride, or the doors given as ROOM:ID): a new
game playing the run (RECVX_BRN_RUN), RECVX_TELEPORT into the door's room (its first room file), RECVX_WARP just
outside each side of its trigger in turn facing into it (the game tests a point ahead of the player), the action button
pressed every 10 frames, the room's enemies killed (RECVX_ENEMY_KILL); the first room the game loads after it (the noclip
log's room and case) must be the door's target. "stayed" is the harness not getting through (an enemy, a cutscene, a
trigger out of reach), "went to" a wrong door. JOBS games at once (default 4). RECVX_ISO: the disc.
Never commit OUT: it holds logs of the game."""
import json, math, os, re, subprocess, sys, struct
WT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ISO = os.environ.get('RECVX_ISO') or os.path.join(WT, 'ISO', 'SLUS-20184 ROM.iso')
sys.path.insert(0, WT + '/pc/tools')
import argparse, rdx

BIN, RUN, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
N = int(sys.argv[4]) if len(sys.argv) > 4 else 8
want = sys.argv[5:]
m = json.load(open(WT + '/pc/biorand/data/cvx_map.json'))
rooms = m['rooms']
dec = json.load(open(os.path.join(RUN, 'run.json')))['decisions']
args = argparse.Namespace(iso=ISO)


def door(k, i):
    return next((x for x in rooms[k]['doors'] if x['id'] == i and x.get('doorRando') is not False), None)


def sr(key):
    return int(key[0], 16) - 1, int(key[1:3], 16), int(key[3])


cands = []
for name, v in sorted(dec.items()):
    mm = re.match(r'^doors/([0-9A-F]{4}):(\d+)$', name)
    if not mm or not isinstance(v, dict) or 'target' not in v:
        continue
    k, i = mm.group(1), int(mm.group(2))
    if v.get('kind') == 'locked':
        continue   # (locked from this side until opened from the other)
    x = door(k, i)
    if x is None or x.get('requires2') or i >= 255:
        continue   # (a key door needs its key: not walked here)
    cands.append((k, i, v['target']))
if want:
    cands = [c for c in cands if '%s:%d' % (c[0], c[1]) in want]
elif len(cands) > N:
    step = len(cands) / N
    cands = [cands[int(j * step)] for j in range(N)]

os.makedirs(OUT, exist_ok=True)
newgame = "100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-"
res = []
JOBS = int(os.environ.get('JOBS', '4'))
import concurrent.futures


def one(c):
    k, i, tgt = c
    tk, ti = tgt.split(':')
    rdt = rooms[k]['rdts'][0]
    x = door(k, i)
    if rdt not in x.get('rdts', rooms[k]['rdts']):
        rdt = x['rdts'][0]
    s, r, c = sr(rdt)
    room = rdx.load_room(args, 'RM_%d%02d%d.RDX' % (s, r, c)).to_json()
    trig = room['triggers'][i] if i < len(room['triggers']) else None
    if trig is None:
        return (k, i, tgt, 'no trigger %d in the file' % i)
    # the player just outside each side of the trigger box in turn, facing into it: the game tests a point 1.5..4.5 units
    # ahead of the player (hitchk.c bhCheckExmAtari: fpx - sin(ay) * ...), and a door's box often lies in a wall
    cx, cz = trig['px'] + trig['w'] / 2, trig['pz'] + trig['d'] / 2
    warps = []
    for n, (x, z) in enumerate([(trig['px'] - 1.0, cz), (trig['px'] + trig['w'] + 1.0, cz), (cx, trig['pz'] - 1.0), (cx, trig['pz'] + trig['d'] + 1.0)]):
        dx, dz = cx - x, cz - z
        ang = int(round(math.atan2(-dx, -dz) / (2 * math.pi) * 65536)) & 0xFFFF
        warps.append('%d:%d:%d:%.1f:%.1f:%d:%.1f:%d' % (s, r, 200 + 100 * n, x, z, ang, trig['py'], trig['flr_no']))
    d = os.path.join(OUT, '%s_%d' % (k, i))
    os.makedirs(d + '/save', exist_ok=True)
    open(d + '/save/recvx.ini', 'w').write('show_fps = 0\n')
    presses = ','.join('%d:cross,%d:-' % (f, f + 3) for f in range(900, 4000, 10))
    env = dict(os.environ, SDL_VIDEO_DRIVER='offscreen', SDL_AUDIO_DRIVER='dummy', RECVX_SKIP_MOVIES='1', RECVX_SKIP_CINE='30',
               RECVX_UPDATE_CHECK='0', RECVX_BRN_RUN=RUN, RECVX_INPUT=newgame + ',' + presses,
               RECVX_TELEPORT='300:%d:%d:0:%d' % (s, r, c), RECVX_WARP=','.join(warps),
               RECVX_NOCLIP='1:0', RECVX_EXIT_FRAME='3000', RECVX_INF_HEALTH='1', RECVX_ENEMY_KILL='20')
    if (s, r) == (0, 0):   # (the start room: no teleport, the warp once the opening is over)
        del env['RECVX_TELEPORT']
        env['RECVX_WARP'] = ','.join(w.replace('0:0:', '0:0:4', 1) for w in warps)
    with open(d + '/log.txt', 'w') as lf:
        subprocess.run(['timeout', '-s', 'KILL', '240', BIN, ISO, '--skip-intro', '--legacy-menu', '--size', '320x240', '--save-dir', d + '/save'],
                       env=env, stdout=lf, stderr=subprocess.STDOUT)
    log = open(d + '/log.txt', errors='replace').read()
    seen = []
    for mm in re.finditer(r'test: game frame (\d+) room (\d+)/(\d+) pos ([-\d.]+) ([-\d.]+) ([-\d.]+) floor (-?\d+) noclip \d+(?: case (\d+))?', log):
        here = (int(mm.group(2)), int(mm.group(3)), int(mm.group(8) or -1))
        if not seen or seen[-1][0] != here:
            seen.append((here, float(mm.group(4)), float(mm.group(6))))
    ts, tr, tc = sr(tk)
    warped = 'test: warp to' in log
    first = next((j for j, h in enumerate(seen) if h[0][:2] == (s, r)), len(seen))
    after = [h for h in seen[first:] if (h[0][0], h[0][1]) != (s, r)]
    got = after[0][0] if after else None
    tele = any(h[0][:2] == (s, r) for h in seen)
    ok = got is not None and got[0] == ts and got[1] == tr and (got[2] < 0 or got[2] == tc)
    why = 'ok' if ok else 'not teleported' if not tele else 'not warped' if not warped else 'stayed' if got is None else 'went to %d/%d case %d' % got
    lock = 'doorlock:' in log and re.search(r'doorlock: .*', log)
    r_ = (k, i, tgt, why + (' (%s)' % lock.group(0) if lock else ''))
    print('%s:%d -> %s (%s %d/%d case %d): %s' % (k, i, tgt, tk, ts, tr, tc, r_[3]), flush=True)
    return r_


cands = [c for c in cands if c[0] != '1000']   # (the start room: its cell door opens in the opening's story)
with concurrent.futures.ThreadPoolExecutor(JOBS) as ex:
    res = list(ex.map(one, cands))
print('%d doors, %d ok' % (len(res), sum(1 for r in res if r[3] == 'ok')))
