#!/usr/bin/env python3
"""light_check.py: light and effects with 8-bit render targets (Dithering off) against RGBA16F ones, frame by frame.

  pc/tools/light_check.py OUT [--bin BIN] [-w PAIRS] [--parts lighter,rooms,weapons,scenes] [--off MASK] [--base MASK]
                          [--limit PERCENT] [--ini "key=value ..."] [--env "RECVX_X=1 ..."] [--every N]

Each run plays the same script twice, with RECVX_AB_OFF=<base> and =<base | off> (default 0 and 8192: 8 bits, 16F), headless and
without waiting for the clock, so frame n is the same frame in both. Parts:
  lighter  the lighter must light the room: the cell block passage after a new game and after a scene started with
           RECVX_TEST_SCENE, with the lighter in the hand and without (this one needs no second side: each must be brighter)
  rooms    every story room of the disc entered with the lighter in the hand (Chris from stage 7 on), scenes on entry included
  weapons  handgun, shotgun, grenade launcher and its three rounds, linear launcher and others fired in light and dark rooms
  scenes   all 541 cutscenes in chains (about 10 minutes with -w 5)
OUT/result.txt: per run its worst frames (share of pixels more than 8 of 255 levels off, mean, largest difference); OUT/worst/: those
pairs with the difference x8 as pictures. All other pictures are deleted as soon as they are compared. Exit status 1: the
lighter lights nothing, a run did not get to its end, or a frame of lighter, rooms or weapons has more than --limit pixels off.
Not judged, or only up to 30 %: scenes and the linear launcher, whose fades and green scope lie over light brighter than
white. 16F keeps the excess under them, 8 bits cut it after each draw as the GS does (COLCLAMP 1; docs/ARCHITECTURE.md
"GS emulation").
OUT holds pictures of the game: never commit it. Needs numpy and Pillow. Environment: RECVX_ISO."""
import argparse, glob, os, re, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NG = '100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-'
ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument('out')
ap.add_argument('--bin', default=ROOT + '/build/pc/recvx')
ap.add_argument('-w', type=int, default=3)
ap.add_argument('--parts', default='lighter,rooms,weapons')
ap.add_argument('--off', type=int, default=8192)
ap.add_argument('--base', type=int, default=0)
ap.add_argument('--limit', type=float, default=1.0)
ap.add_argument('--ini', default='')
ap.add_argument('--env', default='')
ap.add_argument('--every', type=int, default=20)
a = ap.parse_args()
iso = os.environ.get('RECVX_ISO', ROOT + '/ISO/SLUS-20184 ROM.iso')
out, binp = os.path.abspath(a.out), os.path.abspath(a.bin)
os.makedirs(out + '/worst')   # (a new folder: nothing is overwritten)


def load(f):
    try:
        return np.asarray(Image.open(f).convert('RGB')).astype(np.int16)
    except OSError:   # (missing, or cut off by the exit)
        return None


def save(f, im):
    Image.fromarray(im.astype(np.uint8)).save(f, quality=90)


def start(d, mask, last, env, every):
    for s in ('save', 'mods', 'frames'):
        os.makedirs(d + '/' + s)
    with open(d + '/save/recvx.ini', 'w') as f:
        f.write('show_fps = 0\ndev_cutscene_overlay = 0\ndifficulty_select = 0\ndithering = 0\nfixed_cam_version = 1\nfixed_cam_controls = 1\nupdate_check = 0\n')
        f.write(''.join('%s\n' % s for s in a.ini.split()))
    e = dict(os.environ, SDL_VIDEO_DRIVER='offscreen', SDL_AUDIO_DRIVER='dummy', RECVX_SKIP_MOVIES='1', RECVX_UPDATE_CHECK='0',
             RECVX_AUDIO_DUMP='/dev/null', RECVX_DISPLAY_HZ='2000', RECVX_MODS=d + '/mods', RECVX_INF_HEALTH='1', RECVX_INTERP_T='0.5',
             RECVX_DUMP_FRAMES=d + '/frames', RECVX_DUMP_EVERY=str(every), RECVX_DUMP_FROM='300', RECVX_AB_OFF=str(mask))
    e.update(s.split('=', 1) for s in a.env.split())
    e.update(env)
    e['RECVX_INPUT'] = NG + ',' + env['RECVX_INPUT'] if env.get('RECVX_INPUT') else NG
    if last:
        e['RECVX_EXIT_FRAME'] = str(last + 5)
    with open(d + '/log.txt', 'wb') as log:
        return subprocess.Popen(['unshare', '-rn', binp, iso, '--skip-intro', '--size', '640x480', '--enhanced', '--legacy-menu', '--dev',
                                 '--save-dir', d + '/save'], env=e, stdout=log, stderr=subprocess.STDOUT, cwd=d)


DONE = re.compile(rb'\(#99999\)|test: the chain is stuck').search


def finish(p, d, last):
    """to its exit frame; a chain of scenes (last 0): to the line of the entry after its last, or until a scene has left a
    screen open that nothing closes (the rest of that chain is not played: counted in the result)"""
    t = time.time()
    while p.poll() is None and time.time() - t < 1500:
        if not last and DONE(open(d + '/log.txt', 'rb').read()[-4000:]):
            break
        time.sleep(0.3)
    p.kill()
    p.wait()
    txt = open(d + '/log.txt', 'rb').read()
    return b'test: exit at frame' in txt if last else bool(DONE(txt))


def run(job):
    name, last, env, every = job
    ds = [out + '/' + name + s for s in ('-a', '-b')]
    ps = [start(d, m, last, env, every) for d, m in zip(ds, (a.base, a.base | a.off))]
    ok = all([finish(p, d, last) for p, d in zip(ps, ds)])
    rows = []
    for fa in sorted(glob.glob(ds[0] + '/frames/*_*.bmp')):
        fb = fa.replace(ds[0], ds[1])
        if os.path.basename(fa).split('_')[0] not in ('frame', 'interp') or not os.path.exists(fb):
            continue
        x, y = load(fa), load(fb)
        if x is None or y is None or x.shape != y.shape:
            continue
        d = np.abs(x - y).max(2)
        rows.append(((d > 8).mean() * 100, float(d.mean()), int(d.max()), os.path.basename(fa)[:-4]))
    n = len(rows)
    if not last:
        name += ' (%d scenes)' % open(ds[0] + '/log.txt', 'rb').read().count(b': started ')
    rows = sorted(rows, reverse=True)[:3]
    for k, r in enumerate(rows):
        x, y = (load('%s/frames/%s.bmp' % (d, r[3])) for d in ds)
        save('%s/worst/%s-%d-%s.jpg' % (out, name.split()[0], k, r[3]), np.hstack([y, x, np.minimum(np.abs(x - y) * 8, 255)]))
    for d in ds:
        for f in glob.glob(d + '/frames/*'):
            os.remove(f)
    return name, ok and n > 0, n, rows


def story_rooms():
    txt = subprocess.run([sys.executable, ROOT + '/pc/tools/rdx.py', '--iso', iso, 'list'], capture_output=True, text=True, check=True).stdout
    r = [int(w[3:7]) for w in txt.split() if w.startswith('RM_')]
    return [x for x in r if not 5500 <= x < 6000]   # (the Battle Game's rooms: only from the Battle Game)


jobs, parts = [], a.parts.split(',')
if 'rooms' in parts:
    rooms = story_rooms()
    for who, rs in ((0, [r for r in rooms if r < 7000]), (1, [r for r in rooms if r >= 7000])):
        for i in range(0, len(rs), 8):
            part = rs[i:i + 8]
            tp = ','.join('%d:%d:%d:0:%d' % (90 if k else 1, r // 1000, r // 10 % 100, r % 10) for k, r in enumerate(part))
            jobs.append(('rooms-%04d' % part[0], 420 + 150 * len(part), dict(RECVX_TELEPORT=tp, RECVX_PLAYER=str(who), RECVX_EQUIP='20:55:1'), a.every))
if 'weapons' in parts:
    fire = ','.join('%d:r1,%d:r1+cross,%d:r1' % (f, f + 10, f + 14) for f in range(460, 940, 34)) + ',950:-'
    for item in (9, 2, 8, 6, 0x1006, 0x2006, 0x4006, 11, 5, 7, 0x2007, 10, 32, 4, 142):   # (sub1.c WeaponSet's item numbers)
        for r in ('0:6', '1:2', '3:6'):
            jobs.append(('weapon-%x-%s' % (item, r.replace(':', '')), 960, dict(RECVX_TELEPORT='1:%s:0' % r, RECVX_EQUIP='20:%d:90' % item,
                                                                                 RECVX_INF_AMMO='1', RECVX_INPUT=fire), 3))
if 'scenes' in parts:
    for i in range(0, 541, 6):
        chain = ','.join('+%d:#%d' % (60 if k > i else 90, k) for k in list(range(i, min(i + 6, 541))) + [99999])
        jobs.append(('scenes-%03d' % i, 0, dict(RECVX_TEST_SCENE=chain, RECVX_SCENE_TIMEOUT='1500', RECVX_NOCLIP='1:0'), 60))

bad = 0
if 'lighter' in parts:
    press = ','.join('%d:cross,%d:-' % (f, f + 3) for f in range(640, 920, 40))
    for name, last, env in (('newgame', 900, dict(RECVX_TELEPORT='1:0:1:0')),
                            ('scene', 1450, dict(RECVX_TEST_SCENE='60:RM_0030:0:0', RECVX_SKIP_CINE='300', RECVX_INPUT=press, RECVX_TELEPORT='700:0:1:0'))):
        light = []
        for item in ('55', ''):
            d = '%s/lighter-%s-%s' % (out, name, 'on' if item else 'off')
            at = '60' if name == 'newgame' else '420'
            finish(start(d, a.base, last, dict(env, **({'RECVX_EQUIP': at + ':55:1'} if item else {})), 20), d, last)
            im = load('%s/frames/frame_%05d.bmp' % (d, last // 20 * 20))
            light.append(-1.0 if im is None else float(im.mean()))
            if im is not None:
                save('%s/worst/lighter-%s-%s.jpg' % (out, name, 'on' if item else 'off'), im)
            for f in glob.glob(d + '/frames/*'):
                os.remove(f)
        ok = light[1] > 0 and light[0] > 1.5 * light[1]
        bad += not ok
        print('lighter-%s: mean level %.1f with it, %.1f without: %s' % (name, light[0], light[1], 'ok' if ok else 'IT LIGHTS NOTHING'), flush=True)

with ThreadPoolExecutor(a.w) as ex, open(out + '/result.txt', 'w') as res:
    for name, ok, n, rows in ex.map(run, jobs):
        over = not name.startswith('scenes') and rows and rows[0][0] > (30 if name.startswith('weapon-b-') else a.limit)   # (b: see above)
        bad += not ok or bool(over)
        s = '%s: %d pictures%s; worst %s' % (name, n, '' if ok else ' DID NOT GET TO ITS END', ', '.join('%s %.2f %% (mean %.2f, max %d)' % (r[3], *r[:3]) for r in rows))
        print(s + (' OVER THE LIMIT' if over else ''), flush=True)
        res.write(s + '\n')
print('light_check:', 'ok' if not bad else '%d FAILED' % bad)
sys.exit(1 if bad else 0)
