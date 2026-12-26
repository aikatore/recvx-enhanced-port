#!/usr/bin/env python3
"""playtest.py: headless games played by a random player, to find crashes, hangs and memory errors.

  pc/tools/playtest.py OUT --seeds 1-40 [--bin BIN] [-j 6] [--seconds 240] [--mods DIR]... [--brn-run DIR]... [--hd DIR]
                       [--saves DIR] [--set ENV=VALUE]... [--ini "key = value"]...
  pc/tools/playtest.py OUT --coop --seeds 1-10 [--bin2 BIN] ...

A seed is a game: its settings (cameras, renderer, OpenGL or OpenGL ES, anti-aliasing, enemies, looks, mods folder, lost GL
contexts, settings changed and the window resized while playing, scenes played, with or without the clock) and what the player does
(RECVX_MONKEY, cheat_glue.c monkey_frame: teleports, doors, enemies, deaths, saves, buttons, sticks). The same seed with the same
options is the same game (its timing is not, so a crash can need a few tries); --set and --ini go over the seed's choice.
--coop: two games over a local direct connection, each with its own settings and random player; one of them leaves and joins again
now and then, and with NETEM ("delay 60ms 20ms loss 5%") the loopback is that bad.
  ok     played for --seconds, then ended by us        quit   the random player quit the game in a menu
  CRASH  the game ended by itself or a sanitizer stopped it      HANG   nothing in the log for 60 s (--hang)
OUT/result.txt: a line per game; OUT/sSEED/: log.txt, run.sh (the game again; first save0/ copied over save/), save/. A sanitizer's build: -fsanitize=address,undefined;
undefined behaviour is only listed (OUT/ub.txt), errors of AddressSanitizer stop the game. OUT holds texts of the disc: never commit it.
Environment: RECVX_ISO (disc image). No network (unshare -rn); macOS has no namespaces: there --bin must be a wrapper that
keeps the game off the network, the screen and the loudspeaker, and --set RECVX_GLES= --set RECVX_GLES_NOEXT= (no OpenGL ES)."""
import argparse, collections, os, random, re, shlex, shutil, subprocess, sys, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument('out')
ap.add_argument('--bin', default=ROOT + '/build64/pc/recvx')
ap.add_argument('--bin2', help='co-op: the joining game (default: --bin)')
ap.add_argument('--seeds', default='1-12')
ap.add_argument('-j', type=int, default=6, help='games at once (co-op: sessions)')
ap.add_argument('--seconds', type=int, default=240)
ap.add_argument('--hang', type=int, default=60)
ap.add_argument('--mods', action='append', default=[], help='a COPY of a mods folder; each seed takes one (or none)')
ap.add_argument('--brn-run', action='append', default=[], help='a COPY of a native BioRand run (biorand-runs/ID)')
ap.add_argument('--hd', help='HD texture folder (only read)')
ap.add_argument('--saves', help='a COPY of a save folder\'s saves/, for LOAD GAME')
ap.add_argument('--set', action='append', default=[])
ap.add_argument('--ini', action='append', default=[])
ap.add_argument('--coop', action='store_true')
a = ap.parse_args()
iso = os.environ.get('RECVX_ISO', ROOT + '/ISO/SLUS-20184 ROM.iso')
out = os.path.abspath(a.out)
os.makedirs(out)
NG = '100:down,103:-' + ''.join(',%d:cross,%d:-' % (f, f + 3) for f in [110] + list(range(160, 1000, 40)))   # NEW GAME


def choose(seed, who=0):
    """the environment, settings and arguments of a seed's game (who: 1 the joining one)"""
    r = random.Random(seed * 2 + who)
    one = lambda p: r.random() < p
    e = dict(SDL_VIDEO_DRIVER='offscreen', SDL_AUDIO_DRIVER='dummy', RECVX_UPDATE_CHECK='0', RECVX_INPUT=NG, RECVX_VPAD='1:leftx=0',
             RECVX_MONKEY='%d:%d' % (seed * 2 + who + 1, r.choice([12, 40, 90, 150, 300])))
    if one(.9): e['RECVX_SKIP_MOVIES'] = '1'
    if one(.5): e['RECVX_GLES'] = '1'
    if one(.15): e['RECVX_GLES_NOEXT'] = r.choice(['GL_EXT_buffer_storage', 'GL_EXT_clip_cull_distance', 'GL_EXT_texture_compression_s3tc,GL_EXT_texture_compression_bptc'])
    if one(.3): e['RECVX_TEST_CONTEXT_LOSS'] = str(r.choice([7, 37, 97, 400]))
    if one(.6): e['RECVX_STRESS_SETTINGS'] = str(seed * 2 + who + 2)
    if one(.3): e['RECVX_TEST_READ_HOLD'] = str(r.choice([5, 60, 150]))
    if one(.6) and not a.coop: e.update(RECVX_AUDIO_DUMP='/dev/null', RECVX_DISPLAY_HZ='2000')
    elif one(.5): e['RECVX_DISPLAY_HZ'] = r.choice(['60', '120', '144'])
    if one(.3) and not a.coop:
        e['RECVX_TEST_SCENE'] = ','.join('+%d:#%d' % (r.choice([5, 60, 300]), r.randrange(541)) for _ in range(40))
        e['RECVX_SCENE_TIMEOUT'] = '900'
    elif one(.3): e['RECVX_TELEPORT'] = '1:%d:%d:0' % r.choice([(1, 2), (3, 6), (7, 19), (9, 1), (6, 3)])
    ini = dict(update_check=0, show_fps=int(one(.2)), vsync=int(one(.3)), scale=r.choice([0, 0, 1, 2, 3]), aspect=r.choice([0, 1, 2, 2]), anti_aliasing=r.randrange(3),
               dithering=r.choice([0, 0, 1, 2]), dyn_res=int(one(.4)), native_3d=int(one(.85)), native_tex=int(one(.9)), interpolate=int(one(.7)),
               interpolate_rate=r.randrange(2), interpolate_adaptive=r.randrange(2), frame_blend=r.choice([-1, -1, 0, 1]), model_cull=r.randrange(2), skip_doors=r.randrange(3),
               fast_loading=r.randrange(2), tps=r.choice([0, 1, 1]), tps_first_person=int(one(.2)), fixed_cam_controls=r.randrange(3), menu_style=r.choice([0, 1, 1]),
               enemy_extra=r.choice([0, 2, 8]), enemy_place=r.randrange(2), enemy_random=r.randrange(2), enemy_variety=r.randrange(3), enemy_random_events=r.randrange(2),
               enemy_seed=r.randrange(99999), cast_random=r.randrange(2), cast_models=r.randrange(3), cast_assign=r.randrange(2), cast_enemy_models=r.randrange(4),
               voice_random=r.randrange(2), extra_objects=r.randrange(2), coop_char=r.randrange(600) if one(.6) else 0, save_system=r.randrange(2),
               coop_follow=r.randrange(2), coop_loot=r.randrange(2), coop_shared_enemies=r.randrange(2), coop_upnp=0, battle_unlocked=1)
    mods = r.choice([None] + a.mods)
    if mods and os.path.isdir(mods + '/biorand') and one(.5): ini['biorand'] = 1
    if a.brn_run and not a.coop and one(.25): e['RECVX_BRN_RUN'] = r.choice(a.brn_run)
    if a.hd and one(.35): e['RECVX_HD_TEXTURES'] = a.hd
    size = r.choice(['320x240', '640x480', '1280x720', '801x333'])
    for s in a.set:
        k, v = s.split('=', 1)
        if v: e[k] = v
        else: e.pop(k, None)
    for s in a.ini: ini[s.split('=')[0].strip()] = s.split('=', 1)[1].strip()
    return e, ini, mods, size, one(.6)


def command(d, seed, who, extra_env, extra_args):
    """writes d/run.sh"""
    e, ini, mods, size, saves = choose(seed, who)
    e.update(extra_env)
    os.makedirs(d + '/save')
    os.makedirs(d + '/mods')
    if saves and a.saves: shutil.copytree(a.saves, d + '/save/saves')
    open(d + '/save/recvx.ini', 'w').write(''.join('%s = %s\n' % kv for kv in ini.items()))
    shutil.copytree(d + '/save', d + '/save0')   # (as it was: the game writes into save/)
    e['RECVX_MODS'] = mods or d + '/mods'
    e.setdefault('ASAN_OPTIONS', 'detect_leaks=0:handle_segv=1:allocator_may_return_null=1:max_allocation_size_mb=2048')
    e.setdefault('UBSAN_OPTIONS', 'print_stacktrace=0')
    b = os.path.abspath(a.bin2 if who and a.bin2 else a.bin)
    open(d + '/run.sh', 'w').write('#!/bin/sh\ncd %s\nexec env %s %s %s --skip-intro --size %s --save-dir %s %s\n' % (
        shlex.quote(d), ' '.join('%s=%s' % (k, shlex.quote(v)) for k, v in e.items()), shlex.quote(b), shlex.quote(iso), size,
        shlex.quote(d + '/save'), ' '.join(map(shlex.quote, extra_args))))


def start(d):
    return subprocess.Popen(['sh', d + '/run.sh'], stdout=open(d + '/log.txt', 'ab'), stderr=subprocess.STDOUT)


def verdict(d, p, until, stop):
    size, grown = -1, time.time()
    while True:
        rc = p.poll()
        n = os.path.getsize(d + '/log.txt')
        if rc is not None:
            txt = open(d + '/log.txt', 'rb').read()
            return 'CRASH' if rc or b'AddressSanitizer' in txt or b'fatal signal' in txt else 'quit'
        if n != size: size, grown = n, time.time()
        if time.time() - grown > a.hang:
            if sys.platform == 'darwin': subprocess.run(['sample', str(p.pid), '3', '-file', d + '/hang.txt'], stdout=subprocess.DEVNULL)
            else: subprocess.run('for t in /proc/%d/task/*; do cat $t/comm $t/wchan $t/stat; echo; done >> %s/hang.txt' % (p.pid, shlex.quote(d)), shell=True)
            st = 'HANG'
        elif time.time() >= until or stop.is_set(): st = 'ok'
        else:
            time.sleep(.3)
            continue
        p.kill(); p.wait()
        return st


results, lock = [], threading.Lock()


def done(name, st, d):
    txt = open(d + '/log.txt', errors='replace').read()
    rooms = re.findall(r'room: (RM_\d+)', txt)
    with lock:
        results.append((name, st, len(rooms), set(rooms), d))
        why = ''
        if st == 'CRASH':
            m = re.search(r'(ERROR: AddressSanitizer.*|fatal signal.*|fatal: .*|terminate called.*)', txt)
            why = ' ' + (m.group(1)[:140] if m else txt[-140:].replace('\n', ' '))
        print('%s %s: %d room loads%s' % (name, st, len(rooms), why), flush=True)


def single(seed):
    d = '%s/s%d' % (out, seed)
    command(d, seed, 0, {}, [])
    end, st = time.time() + a.seconds, 'quit'
    while st == 'quit' and time.time() < end: st = verdict(d, start(d), end, threading.Event())   # (left in a menu: started again)
    done('s%d' % seed, st, d)


def session(seed):
    """a co-op session; the joining game leaves at a random moment (killed or by itself) and comes back"""
    r = random.Random(seed)
    port, end, stop = 20000 + seed % 20000, time.time() + a.seconds, threading.Event()
    env = dict(RECVX_COOP_CODE='TEST-KEYS')
    h, g = '%s/s%d-host' % (out, seed), '%s/s%d-guest' % (out, seed)
    command(h, seed, 0, env, ['--coop-conn', 'direct', '--coop-host', str(port)])
    command(g, seed, 1, env, ['--coop-conn', 'direct', '--coop-join', '127.0.0.1:%d#TEST-KEYS' % port])
    st = {}

    def guest():
        time.sleep(r.choice([2, 8, 20]))
        while time.time() < end and not stop.is_set():
            st['g'] = verdict(g, start(g), min(end, time.time() + r.choice([25, 60, 1e9])), stop)
            if st['g'] in ('CRASH', 'HANG'): break
            time.sleep(r.choice([1, 6, 15]))
    t = threading.Thread(target=guest)
    t.start()
    st['h'] = verdict(h, start(h), end, stop)
    stop.set()
    t.join()
    done('s%d-host' % seed, st['h'], h)
    if 'g' in st: done('s%d-guest' % seed, st['g'], g)


def main():
    lo, _, hi = a.seeds.partition('-')
    todo = list(range(int(lo), int(hi or lo) + 1))

    def work():
        while True:
            with lock:
                if not todo: return
                s = todo.pop(0)
            (session if a.coop else single)(s)
    ts = [threading.Thread(target=work) for _ in range(a.j)]
    t0 = time.time()
    for t in ts: t.start()
    for t in ts: t.join()
    ub = collections.Counter()
    for x in results:
        for l in set(re.findall(r'(\S+:\d+:\d+: runtime error: .*)', open(x[4] + '/log.txt', errors='replace').read())): ub[re.sub(r'0x[0-9a-f]+|-?\d{4,}', 'N', l)] += 1
    open(out + '/ub.txt', 'w').write(''.join('%5d %s\n' % (n, l) for l, n in ub.most_common()))
    results.sort()
    with open(out + '/result.txt', 'w') as f:
        for n, st, k, _, d in results: f.write('%s %s %d %s\n' % (n, st, k, d))
        line = '# %s; %d room loads, %d different rooms, %.1f h played, %.0f min' % (
            ' '.join('%s %d' % x for x in sorted(collections.Counter(x[1] for x in results).items())), sum(x[2] for x in results),
            len(set().union(*[x[3] for x in results])) if results else 0, len(results) * a.seconds / 3600, (time.time() - t0) / 60)
        f.write(line + '\n')
    print(line)
    return any(x[1] in ('CRASH', 'HANG') for x in results)


if __name__ == '__main__':
    if sys.platform != 'darwin' and not os.environ.get('PLAYTEST_NS'):   # one namespace without a network for all games
        os.rmdir(out)
        os.environ['PLAYTEST_NS'] = '1'
        os.execvp('unshare', ['unshare', '-rn', 'sh', '-c', 'ip link set lo up; [ -z "$NETEM" ] || tc qdisc add dev lo root netem $NETEM; exec "$@"', 'sh', sys.executable] + sys.argv)
    sys.exit(main())
