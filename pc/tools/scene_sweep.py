#!/usr/bin/env python3
"""scene_sweep.py: every cutscene of the disc (541) played to its end in headless games, to find crashes and stalls.

  pc/tools/scene_sweep.py OUT [--bin BIN] [--config vanilla|cast|extra] [-w WORKERS] [--first N] [--last N]
                          [--compare OLD/result.txt] [--real-time]
                          [--ini recvx.ini] [--mods DIR] [--looks 415,404,345]        (cast)
                          [--scenes 7,13,... --settings-of W]                         (one chain again, a repro)

Each worker is one game at a time that plays its scenes one after the other (RECVX_TEST_SCENE's "+frames:#k" chain). After
a crash, a stall or a hang it goes on with a new game from the next scene. OUT/result.txt: a line per scene (index, status,
the game's folder, the scene), OUT/wW_N/log.txt: each game's log. OUT holds texts of the disc: never commit it.
  ok            the scene ended, or its room started another one
  timeout       still running after 6000 game frames (Battle Game rooms, scenes that wait for a fight or an answer)
  not-reached   the room did not load
  battle-game   Battle Game only, not played
  STUCK         no way back to a room for 3600 game frames (a screen, a game over): expected for a fixed set of scenes, so
                give an earlier result to --compare, which lists every scene whose status changed
  HANG          the game logged nothing for a while: a deadlock or an endless loop
  CRASH         the game ended by itself
Exit status 1 with a crash, a hang, a scene not run, or a status --compare does not know.

The games do not wait for the clock: the sound goes to RECVX_AUDIO_DUMP=/dev/null (one vblank per frame asked for, the
driver's clock is the sample count) and RECVX_DISPLAY_HZ=2000 lets the render thread present at once. All game code and the
renderer run as always. NOT seen that way: the sound device's callback thread (its races, underruns), alarms and fades by
the wall clock, movies (skipped in both modes), and anything that depends on images presented between two game frames.
--real-time runs them as a player's game does (about 80 minutes with 6 workers).
Configs: vanilla; cast (the settings of --ini, --mods = a COPY of a mods folder with imported looks, Claire and Chris swapped
for --looks by worker, every fourth worker with the emulated renderer); extra (extra enemies and objects, odd workers with
every random option too).
Environment: RECVX_ISO (disc image). No network (unshare -rn; on a Mac: no update check, no co-op)."""
import argparse, os, re, subprocess, sys, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NG = '100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-'
TIMEOUT = 6000      # game frames (30 a second) a scene may run before the next one starts anyway; the longest that ends takes 5415
SEEDS = [30576, 1, 7, 12345]
END = 99999         # no such scene: the entry after the last one, logged when that one is over
NOT_OURS = re.compile(r'(coop_(join|server|name|player|port|upnp|conn|start|remember)|iso =|import_.*_iso|update_check|window_|fullscreen'
                      r'|scale|show_fps|fps_limit|vsync|appear_c(laire|hris) =|enemy_seed =)')

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument('out')
ap.add_argument('--bin', default=ROOT + '/build/pc/recvx')
ap.add_argument('--config', choices=['vanilla', 'cast', 'extra'], default='extra')
ap.add_argument('-w', '--workers', type=int, default=4)
ap.add_argument('--first', type=int, default=0)
ap.add_argument('--last', type=int, default=None)
ap.add_argument('--compare')
ap.add_argument('--real-time', action='store_true')
ap.add_argument('--ini')
ap.add_argument('--mods')
ap.add_argument('--looks', default='5,9,14')
ap.add_argument('--scenes')
ap.add_argument('--settings-of', type=int, default=0)
a = ap.parse_args()
iso = os.environ.get('RECVX_ISO', ROOT + '/ISO/SLUS-20184 ROM.iso')
out, binp = os.path.abspath(a.out), os.path.abspath(a.bin)
hang = 240 if a.real_time else 90   # seconds without a line in the log (a quiet scene runs into TIMEOUT first: 200 s in real time)
os.makedirs(out)   # (a new folder: nothing is overwritten)


def settings(w):
    if a.config == 'vanilla':
        return ''
    if a.config == 'cast':
        looks = a.looks.split(',')
        own = ''.join(l for l in open(a.ini, errors='replace') if not NOT_OURS.match(l)) if a.ini else ''
        return own + 'appear_claire = {0}\nappear_chris = {0}\nenemy_seed = {1}\n'.format(looks[w % len(looks)], SEEDS[w % 4])
    s = 'enemy_extra = 2\nenemy_place = 1\nextra_objects = 1\nenemy_seed = %d\n' % SEEDS[w % 4]
    if w % 2:
        s += 'enemy_random = 1\nenemy_variety = 1\nenemy_random_events = 1\ncast_random = 1\ncast_models = 1\nvoice_random = 1\n'
    return s


def start(d, w, **env):
    os.makedirs(d + '/save')
    os.makedirs(d + '/mods')
    with open(d + '/save/recvx.ini', 'w') as f:
        f.write(settings(w) + 'show_fps = 0\nupdate_check = 0\nvsync = 0\n')
    e = dict(os.environ, SDL_VIDEO_DRIVER='offscreen', SDL_AUDIO_DRIVER='dummy', RECVX_SKIP_MOVIES='1', RECVX_UPDATE_CHECK='0',
             RECVX_MODS=os.path.abspath(a.mods) if a.mods else d + '/mods', RECVX_INPUT=NG, RECVX_INF_HEALTH='1', RECVX_NOCLIP='1:0', **env)
    if not a.real_time:
        e.update(RECVX_AUDIO_DUMP='/dev/null', RECVX_DISPLAY_HZ='2000')
    if a.config == 'cast' and w % 4 == 3:
        e['RECVX_NATIVE3D'] = '0'
    with open(d + '/log.txt', 'wb') as log:
        return subprocess.Popen((['unshare', '-rn'] if sys.platform == 'linux' else []) + [binp, iso, '--skip-intro', '--size', '320x240', '--enhanced', '--dev', '--save-dir', d + '/save'],
                                env=e, stdout=log, stderr=subprocess.STDOUT, cwd=d)


def wait(p, d, last):
    """until the log has the line `last` ('done'), the chain is stuck ('STUCK'), nothing new for `hang` s ('HANG') or the game ended ('CRASH')"""
    seen = b''
    grown = time.time()
    with open(d + '/log.txt', 'rb') as log:
        while True:
            over = p.poll() is not None
            new = log.read()
            seen = seen[-200:] + new
            if last in seen:
                st = 'done'
            elif b'test: the chain is stuck' in seen:
                st = 'STUCK'
            elif over:
                return 'CRASH'
            elif time.time() - grown > hang and not new:
                st = 'HANG'
            else:
                if new:
                    grown = time.time()
                time.sleep(0.2)
                continue
            p.kill()
            p.wait()
            return st


def play(w, todo):
    n_game = before = 0
    while todo and before < 3:
        n_game += 1
        d = '%s/w%d_%d' % (out, w, n_game)
        chain = ','.join('+%d:#%d' % (90 if i else 900, k) for i, k in enumerate(todo + [END]))
        st = wait(start(d, w, RECVX_TEST_SCENE=chain, RECVX_SCENE_TIMEOUT=str(TIMEOUT)), d, b'(#%d)' % END)
        txt = open(d + '/log.txt', errors='replace').read()
        segs = re.split(r'(?=devcine: RM_\d+ ev \d+:\d+: teleporting|devcine: A Battle Game room)', txt)[1:]
        if st == 'STUCK' and len(segs) > 1 and 'was not reached' in segs[-1] and 'test: scene timeout' in segs[-2]:
            segs.pop()   # the scene before it left a screen open that never closes: that one is stuck, this one gets a new game
        for k, seg in zip(todo, segs):
            r = ('battle-game' if seg.startswith('devcine: A Battle') else 'timeout' if 'test: scene timeout' in seg else
                 'not-reached' if 'was not reached' in seg else 'ok')
            results[k] = (st if st != 'done' and seg is segs[-1] else r, d)
        before = 0 if segs else before + 1   # (over before its first scene: tried again, three times)
        if st == 'done' and len(segs) != len(todo):
            print('%s: %d scenes started of %d: not all are counted' % (d, len(segs), len(todo)))
            break
        todo = todo[len(segs):]


t0 = time.time()
d = out + '/list'
if wait(start(d, 0, RECVX_SCENE_LIST=d + '/scenes.txt'), d, b'devcine: the list ->') != 'done':
    sys.exit('no scene list: see %s/log.txt' % d)
names = open(d + '/scenes.txt', errors='replace').read().splitlines()[1:]
results = {}
idx = list(range(a.first, len(names) if a.last is None else a.last + 1))
if a.scenes:
    idx = [int(x) for x in a.scenes.split(',')]
    games = [(a.settings_of, idx)]
else:
    games = [(w, idx[w::a.workers]) for w in range(a.workers)]
threads = [threading.Thread(target=play, args=g) for g in games]
for t in threads:
    t.start()
for t in threads:
    t.join()

count, bad = {}, 0
old = {}
if a.compare:
    old = {int(l.split()[0]): l.split()[1] for l in open(a.compare) if l[0].isdigit()}
with open(out + '/result.txt', 'w') as f:
    for k in idx:
        st, d = results.get(k, ('not-run', '-'))
        count[st] = count.get(st, 0) + 1
        f.write('%d %s %s | %s\n' % (k, st, d, names[k]))
        if st != old.get(k, st) or st in ('CRASH', 'HANG', 'not-run'):
            bad += 1
            print('%d %s%s %s | %s' % (k, st, ' (was %s)' % old[k] if old.get(k, st) != st else '', d, names[k][:90]))
    line = '# %s: %s (%.1f min, %d games at once, %s)' % (a.config, ' '.join('%s %d' % x for x in sorted(count.items())), (time.time() - t0) / 60,
                                                       len(games), 'real time' if a.real_time else 'fast')
    f.write(line + '\n')
print(line)
sys.exit(bad > 0)
