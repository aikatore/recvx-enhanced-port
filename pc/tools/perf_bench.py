#!/usr/bin/env python3
"""Performance regression benchmark: the same rooms, cameras and settings measured on one or two builds, then compared.

  perf_bench.py run SUITE BIN --out DIR [--configs default,heavy,user] [--repeat N]   (resumable: run it again)
  perf_bench.py compare RUN_A RUN_B [--noise RUN_A2] [--rel 10] [--abs-ms 0.5]       (exit 1 on a regression)
  perf_bench.py bench SUITE BIN_A BIN_B --out DIR [...]     (A and B interleaved room by room, then compare)
  perf_bench.py run android APK_LABEL --out DIR --serial S [--install APK] [--dry-run]
  perf_bench.py report A.csv [B.csv ...]                    (the in-game benchmark's reports side by side, B.. against A)

Suites: quick (~10 min a config: the catalogue's pilot rooms and its worst rooms/cameras, fixed cameras + OTS), full
(every room file: every camera, then OTS 2 points x 8 facings; hours, resumable), android (the tablet subset through
adb, the debug app's recvx_env intent extra). The method is the performance catalogue's: a new game, a teleport into
the room, then RECVX_WARP to a point inside each camera's area (fixed: 30 settle + 75 measured game frames each) or
to 2 points x 8 facings (OTS: 12 + 28 frames each), the per-frame `--profile` CSV, benchmark mode (vsync off,
RECVX_DISPLAY_HZ=1000: presents as fast as possible). The camera points come from the player's own disc at run time
(pc/tools/rdx.py; nothing of the disc in the repo; the plan is kept in the run folder). docs/DEV_TOOLS.md has more."""
import argparse, csv, hashlib, io, json, math, os, re, shutil, statistics, subprocess, sys, tempfile, time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, 'pc/tools'))

IGPU = '/usr/share/glvnd/egl_vendor.d/50_mesa.json'
# new game from the title menu (PC; the Android build's menu has one more entry)
NG = '100:down,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-'
NG_ANDROID = '90:down,93:-,100:cross,103:-,110:cross,113:-,160:cross,163:-,200:cross,203:-,240:cross,243:-,280:cross,283:-'
TP_AT, FIRST = 300, 75          # game frame of the teleport; frames in the room before the first warp
SETTLE, MEASURE, OTS_STEP, OTS_SETTLE = 30, 75, 40, 12

# The catalogue's pilot rooms (spiders, rain, main hall, water, plane, crane hall) and its worst rooms by draws /
# triangles / tablet fps (REPORT.md "Worst rooms"). OTS: the rooms whose facings were the heaviest.
SUITES = {
    'quick': {'fixed': ['RM_6090', 'RM_0030', 'RM_1020', 'RM_1130', 'RM_9050', 'RM_9100', 'RM_6040', 'RM_0140', 'RM_1110', 'RM_7030'],
              'ots': ['RM_6090', 'RM_1000', 'RM_0140']},
    'android': {'fixed': ['RM_6090', 'RM_0030', 'RM_1020', 'RM_0140', 'RM_9170', 'RM_0080', 'RM_9100'],
                'ots': ['RM_6090', 'RM_0140', 'RM_1000', 'RM_9100']},
    'full': None,               # every room file, both modes
}
CONFIGS = {   # name: ini lines over the benchmark defaults ('heavy' adds the HD pack when one is given / found)
    'default': '',
    'heavy': 'scale = 4\nanti_aliasing = 2\ninterpolate = 1\nhd_textures = 1\n',
    'user': '',                 # a filtered copy of --user-ini
}

# ---------------------------------------------------------------- the plan (from the disc)
def room_plan(iso, files):
    """per room file: its cameras' standing points (the largest area of each camera with a floor height), as the
    catalogue's rooms.py; None for files the parser refuses"""
    import rdx
    class A: pass
    A.iso, A.mods = iso, None
    out = {}
    for n in files:
        try: j = rdx.load_room(A, n).to_json()
        except (SystemExit, Exception) as e:
            print('plan: %s skipped (%s)' % (n, e), file=sys.stderr); continue
        cuts, g = [], j['room'].get('grand') or [0] * 32
        for i, c in enumerate(j['cuts']):
            if not (c['flg'] & 1) or not c['areas']: continue
            a = max(c['areas'], key=lambda a: (a['atr_tp'] == 0, (a['maxx'] - a['minx']) * (a['maxz'] - a['minz'])))
            x, z = (a['minx'] + a['maxx']) / 2, (a['minz'] + a['maxz']) / 2
            if a['atr_tp']:     # a right-triangle area: halfway towards the corner it keeps
                cx, cz = {1: (a['minx'], a['minz']), 2: (a['maxx'], a['minz']), 3: (a['minx'], a['maxz']), 4: (a['maxx'], a['maxz'])}[a['atr_tp']]
                x, z = x + (cx - x) * 0.5, z + (cz - z) * 0.5
            y = g[a['flr_no'] + 2] if 0 <= a['flr_no'] + 2 < len(g) else 0.0   # the floor's height (cut.c: rom->grand[flr_no + 2])
            cuts.append({'cut': i, 'x': round(x, 1), 'z': round(z, 1), 'y': y, 'flr': a['flr_no'],
                         'area': round((a['maxx'] - a['minx']) * (a['maxz'] - a['minz']))})
        code = n[3:7]
        out[n[:7]] = {'file': n[:7], 'stg': int(code[0]), 'rom': int(code[1:3]), 'case': int(code[3]), 'cuts': cuts,
                      'positions': [(round(p['px'], 1), round(p['pz'], 1)) for p in j['positions']][:2]}
    return out

def warps(room, mode):
    """(x, z, angle, y, floor) per warp"""
    if mode == 'fixed':
        return [(c['x'], c['z'], 32768, c['y'], c['flr']) for c in room['cuts']]
    pts = sorted(room['cuts'], key=lambda c: -c['area'])[:2] or [{'x': p[0], 'z': p[1], 'y': 0.0, 'flr': 0} for p in room['positions'][:1]]
    return [(p['x'], p['z'], a * 8192, p['y'], p['flr']) for p in pts for a in range(8)]

def step(mode): return OTS_STEP if mode == 'ots' else SETTLE + MEASURE

def warp_env(room, mode):
    w = warps(room, mode)
    env = {'RECVX_TELEPORT': '%d:%d:%d:0:%d' % (TP_AT, room['stg'], room['rom'], room['case'])}
    if w:
        env['RECVX_WARP'] = ','.join('%d:%d:%d:%.1f:%.1f:%d:%.1f:%d' % (room['stg'], room['rom'], FIRST + i * step(mode), x, z, a, y, fl)
                                     for i, (x, z, a, y, fl) in enumerate(w))
    if mode == 'ots': env['RECVX_TPS'] = '1'
    return env, FIRST + len(w) * step(mode) + 10    # (frames in the room until done)

def frames_in_room(text, code):
    lines = text.splitlines()
    if not lines or 'room' not in lines[0].split(','): return 0
    ri, n = lines[0].split(',').index('room'), 0
    for l in lines[1:]:
        p = l.split(',')
        if n or (len(p) > ri and p[ri] == code): n += 1
    return n

def load1():
    return float(open('/proc/loadavg').read().split()[0])

# ---------------------------------------------------------------- aggregation (the catalogue's agg.py)
BUSY = ['logic', 'vu0', 'vu1', 'gif', 'scene', 'enemy', 'player', 'effect', 'objitm', 'camera', 'cutchk', 'light', 'event',
        'd_enemy', 'd_eneobj', 'd_effect', 'd_objitm', 'd_water']   # the game thread's steps (exclusive times)
MEAN = ['r_cpu', 'r_interp', 'gpu', 'gpu_img', 'images', 'r_draws', 'r_tris', 'texup', 'texup_mb', 'enemies', 'effects']

def pct(v, p):
    if not v: return float('nan')
    v = sorted(v); k = (len(v) - 1) * p / 100.0; f = math.floor(k); c = min(f + 1, len(v) - 1)
    return v[f] + (v[c] - v[f]) * (k - f)

def num(x):
    try: return float(x)
    except (TypeError, ValueError): return float('nan')

def segments(prof_text, code, mode, nwarps):
    """the room's frames split at the warps: [(seg, rows)]; seg -1 = the entry camera. A warp shows as the position
    jumping > 3 units in a frame; a warp the game refused for a while (a cutscene) shifts the rest, so each boundary
    snaps to a jump within 8 frames of where the schedule puts it."""
    rows = []
    for r in csv.DictReader(io.StringIO(prof_text)):
        if r.get('room') == code:
            rows.append({k[:-3] if k.endswith('_ms') else k: num(v) for k, v in r.items() if k != 'room'})
    if not rows: return []
    jumps = [i for i in range(1, len(rows)) if (rows[i]['px'] - rows[i - 1]['px']) ** 2 + (rows[i]['pz'] - rows[i - 1]['pz']) ** 2 > 9]
    jumps = [j for j in jumps if j >= FIRST - 15]
    segs = [(-1, rows[:jumps[0] if jumps else len(rows)])]
    if not jumps: return segs
    at = jumps[0]
    for k in range(nwarps):
        near = [j for j in jumps if abs(j - at) <= 8]
        if near: at = near[0]
        segs.append((k, rows[at:at + step(mode)]))
        at += step(mode)
    return segs

def summarise(seg, settle):
    body = [r for r in seg[settle:] if r['scene'] > 0]   # in play (the scene step ran): no menu, movie or loading frame
    if len(body) < 10: return None
    o = {'frames': len(body)}
    cuts = [int(r['cut']) for r in body]
    o['cut'] = max(set(cuts), key=cuts.count)
    tot = [r['total'] for r in body]
    busy = [sum(r[c] for c in BUSY) for r in body]
    rc = [r['r_cpu'] for r in body]
    for p in (50, 95, 99): o['frame_p%d' % p] = round(pct(tot, p), 3)
    o['game'] = round(statistics.fmean(busy), 3)
    for p in (50, 95, 99): o['game_p%d' % p] = round(pct(busy, p), 3)
    o['render_p95'] = round(pct(rc, 95), 3)
    for c in MEAN:
        v = [r[c] for r in body if not math.isnan(r[c])]
        o[c] = round(statistics.fmean(v), 4) if v else float('nan')
    o['render'] = o.pop('r_cpu')
    o['shown_fps'] = round(30 * o['images'], 1)    # uncapped presents per game frame x 30
    head = seg[:settle]                            # right after the switch: texture uploads, new shaders
    o['switch_frame_max'] = round(max((r['total'] for r in head), default=0), 2)
    o['switch_texup_mb'] = round(sum(r['texup_mb'] for r in head), 2)
    o['slow_frames'] = sum(t > 40 for t in tot)    # game frames over 40 ms (a missed vblank)
    return o

# ---------------------------------------------------------------- one run folder (one binary)
def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''): h.update(b)
    return h.hexdigest()

def git_describe(path):
    d = os.path.dirname(os.path.abspath(path))
    while d != '/' and not os.path.exists(os.path.join(d, '.git')): d = os.path.dirname(d)
    if d == '/': return 'unknown'
    r = subprocess.run(['git', '-C', d, 'describe', '--always', '--dirty', '--tags'], capture_output=True, text=True)
    return (r.stdout.strip() or 'unknown') + ' (%s)' % d

def write_ini(path, base, extra):
    """settings for one run: a filtered copy of an ini (no co-op, disc paths, window, fps caps) or the defaults,
    then the benchmark mode and the config's lines"""
    with open(path, 'w') as f:
        if base:
            for l in open(base, errors='replace'):
                if not re.match(r'(coop_|iso =|import_.*_iso|update_check|window_|fullscreen|show_fps|fps_limit|vsync|perf_log|'
                                r'gl_debug|dyn_res|tps =)', l):
                    f.write(l)
        f.write('show_fps = 0\nupdate_check = 0\nvsync = 0\nfps_limit = 0\ndyn_res = 0\n' + extra)

def cleanup(d):
    for root, dirs, files in os.walk(d, topdown=False):
        for f in files: os.unlink(os.path.join(root, f))
        for x in dirs: os.rmdir(os.path.join(root, x))
    os.rmdir(d)

class Run:
    """a run folder: meta.json, state.json (resume), plan.json, raw/<config>/<mode>/<room>.r<rep>/ (prof.csv, log.txt,
    meta.json), segments.csv, summary.md"""
    def __init__(self, out, binp, opt, label):
        self.out, self.bin, self.opt, self.label = out, binp, opt, label
        os.makedirs(out, exist_ok=True)
        self.sf = os.path.join(out, 'state.json')
        self.state = json.load(open(self.sf)) if os.path.exists(self.sf) else {}
        mf = os.path.join(out, 'meta.json')
        self.meta = json.load(open(mf)) if os.path.exists(mf) else {}
        if not self.meta:
            self.meta = {'label': label, 'suite': opt.suite, 'configs': opt.configs, 'modes': opt.modes, 'repeat': opt.repeat,
                         'size': opt.size, 'gpu': opt.gpu, 'egl_vendor': IGPU if opt.gpu == 'igpu' else os.environ.get('__EGL_VENDOR_LIBRARY_FILENAMES', ''),
                         'max_load': opt.max_load, 'hd_pack': opt.hd_pack, 'user_ini': opt.user_ini, 'started': time.strftime('%Y-%m-%d %H:%M:%S'),
                         'host': os.uname().nodename, 'nproc': os.cpu_count(), 'loadavg_start': open('/proc/loadavg').read().strip()}
            if opt.suite == 'android':
                self.meta.update(bin=binp, serial=opt.serial)
            else:
                self.meta.update(bin=os.path.abspath(binp), bin_sha256=sha256(binp), git_describe=git_describe(binp))
            self.meta['settings'] = {c: self.config(c)[0] for c in opt.configs}
            self.save_meta()
        self.meta['max_load'] = opt.max_load   # (noisy is judged against the latest --max-load)

    def save_meta(self):
        json.dump(self.meta, open(os.path.join(self.out, 'meta.json'), 'w'), indent=1)

    def save_state(self):
        json.dump(self.state, open(self.sf + '.tmp', 'w'), indent=0); os.replace(self.sf + '.tmp', self.sf)

    def config(self, cfg):
        """(ini lines, env) of a config name; 'name+key=value+...' sets more ini keys or RECVX_ environment variables"""
        base, *over = cfg.split('+')
        extra, env = CONFIGS[base], {}
        if base == 'heavy' and self.opt.hd_pack: env['RECVX_HD_TEXTURES'] = self.opt.hd_pack
        for o in over:
            k, v = o.split('=', 1)
            if k.startswith('RECVX_'): env[k] = v
            else: extra += '%s = %s\n' % (k, v)
        return extra, env

    def raw(self, key): return os.path.join(self.out, 'raw', key)

    def run_room(self, key, room, mode, cfg):
        """one process: new game, teleport, the warps; ended once the CSV has the frames in the room. Returns 'ok' or why not."""
        d = self.raw(key)
        if os.path.exists(d):     # an earlier try: kept aside
            k = 1
            while os.path.exists('%s.try%d' % (d, k)): k += 1
            os.rename(d, '%s.try%d' % (d, k))
        os.makedirs(d)
        env, need = warp_env(room, mode)
        extra, cenv = self.config(cfg)
        env.update(cenv)
        tmp = tempfile.mkdtemp(prefix='perfbench-', dir=d)   # save dir + mods dir: our own, removed after
        os.makedirs(tmp + '/save'); os.makedirs(tmp + '/mods')
        write_ini(tmp + '/save/recvx.ini', self.opt.user_ini if cfg.split('+')[0] == 'user' else None,
                  extra + ('tps = 1\n' if mode == 'ots' else 'tps = 0\n'))
        shutil.copy(tmp + '/save/recvx.ini', d + '/recvx.ini')
        hdc = os.path.join(os.path.dirname(self.out.rstrip('/')), 'hdcache')   # the HD pack's index from an earlier run: no scan at start
        if 'RECVX_HD_TEXTURES' in env and os.path.isdir(hdc):
            for x in os.listdir(hdc): shutil.copy(os.path.join(hdc, x), tmp + '/save/' + x)
        e = dict(os.environ, SDL_VIDEO_DRIVER='offscreen', SDL_AUDIO_DRIVER='dummy', RECVX_SKIP_MOVIES='1', RECVX_UPDATE_CHECK='0',
                 RECVX_INPUT=NG, RECVX_INF_HEALTH='1', RECVX_PERF_LOG='2', RECVX_DISPLAY_HZ='1000', RECVX_MODS=tmp + '/mods',
                 RECVX_SKIP_CINE='30')
        if self.opt.gpu == 'igpu': e['__EGL_VENDOR_LIBRARY_FILENAMES'] = IGPU
        e.update(env)
        rm = {'room': room['file'], 'mode': mode, 'config': cfg, 'env': env, 'warps': len(warps(room, mode)), 't0': time.time(),
              'loadavg_start': open('/proc/loadavg').read().strip()}
        code = '%d%02d%d' % (room['stg'], room['rom'], room['case'])
        loads, why = [], 'ok'
        with open(d + '/log.txt', 'wb') as log:
            p = subprocess.Popen(['unshare', '-rn', os.path.abspath(self.bin), self.opt.iso, '--skip-intro', '--size', self.opt.size,
                                  '--save-dir', tmp + '/save', '--profile=' + d + '/prof.csv'] + (['--third-person'] if mode == 'ots' else []),
                                 env=e, stdout=log, stderr=subprocess.STDOUT, cwd=tmp)
            limit = 60 + (TP_AT + need) / 30.0 * 2.5
            while p.poll() is None:
                time.sleep(2)
                loads.append(load1())
                try: txt = open(d + '/prof.csv').read()
                except OSError: txt = ''
                if frames_in_room(txt, code) >= need: break
                if time.time() - rm['t0'] > limit: why = 'timeout'; break
            if p.poll() is None:
                p.terminate()
                try: p.wait(10)
                except subprocess.TimeoutExpired: p.kill(); p.wait()
            elif p.returncode != 0: why = 'exit %s' % p.returncode
        if os.path.exists(tmp + '/recvx-crash.log') or os.path.exists(tmp + '/save/recvx-crash.log'): why = 'crash'
        if 'RECVX_HD_TEXTURES' in env and not os.path.isdir(hdc) and os.path.exists(tmp + '/save/hd_textures.txt'):
            os.makedirs(hdc)
            for x in ('hd_textures.txt', 'hd_textures_rooms.txt'):
                if os.path.exists(tmp + '/save/' + x): shutil.copy(tmp + '/save/' + x, hdc)
        cleanup(tmp)
        rm.update(loads=loads, load_mean=round(statistics.fmean(loads), 2) if loads else 0, load_max=max(loads, default=0),
                  loadavg_end=open('/proc/loadavg').read().strip(), secs=round(time.time() - rm['t0'], 1), result=why)
        rm['noisy'] = rm['load_mean'] > self.opt.max_load
        json.dump(rm, open(d + '/meta.json', 'w'), indent=1)
        return why

    def record(self, key, why):
        prev = str(self.state.get(key, ''))
        self.state[key] = 'done' if why == 'ok' else ('fail2:' if prev.startswith('fail') else 'fail:') + why
        self.save_state()

    def todo(self, key):
        s = str(self.state.get(key, ''))
        return s != 'done' and not s.startswith('fail2')

    def finalize(self, plan):
        """segments.csv and summary.md from every raw room folder that finished"""
        rows = []
        for key in sorted(k for k, v in self.state.items() if v == 'done'):
            d = self.raw(key)
            rm = json.load(open(d + '/meta.json'))
            room = plan[rm['room']]
            log = open(d + '/log.txt', 'rb').read().decode('utf-8', 'replace')
            if 'gl_line' not in self.meta:
                gl = [l[4:] for l in log.splitlines() if l.startswith('gl: ') and ' / ' in l]
                if gl: self.meta['gl_line'] = gl[0].strip()
                if log.splitlines(): self.meta['version_line'] = log.splitlines()[0].strip()
            m = re.findall(r'\| (\d+x \(?[a-z]*\)? ?\d+x\d+), gpu', log)
            try: prof = open(d + '/prof.csv').read()
            except OSError: continue
            settle = SETTLE if rm['mode'] == 'fixed' else OTS_SETTLE
            for k, seg in segments(prof, '%d%02d%d' % (room['stg'], room['rom'], room['case']), rm['mode'], rm['warps']):
                o = summarise(seg, settle)
                if not o: continue
                rows.append(dict({'config': rm['config'], 'mode': rm['mode'], 'room': rm['room'], 'rep': int(key.rsplit('.r', 1)[1]),
                                  'seg': k, 'res': m[-1] if m else '?', 'load_mean': rm['load_mean'], 'load_max': rm['load_max'],
                                  'noisy': int(rm['load_mean'] > self.opt.max_load)}, **o))
        self.meta['loadavg_end'] = open('/proc/loadavg').read().strip()
        self.meta['finished'] = time.strftime('%Y-%m-%d %H:%M:%S')
        self.meta['failed'] = {k: v for k, v in self.state.items() if v != 'done'}
        self.save_meta()
        if rows:
            with open(os.path.join(self.out, 'segments.csv'), 'w', newline='') as f:
                w = csv.DictWriter(f, list(rows[0])); w.writeheader(); w.writerows(rows)
        open(os.path.join(self.out, 'summary.md'), 'w').write(summary_md(self.meta, rows))
        return rows

def summary_md(meta, rows):
    out = ['# perf_bench %s: %s' % (meta.get('suite'), meta.get('label')), '']
    for k in ('version_line', 'git_describe', 'bin', 'bin_sha256', 'gl_line', 'egl_vendor', 'size', 'configs', 'settings', 'repeat',
              'started', 'finished', 'loadavg_start', 'loadavg_end', 'max_load', 'failed'):
        if k in meta: out.append('* %s: `%s`' % (k, meta[k]))
    out += ['', 'Per room, worst camera / facing (ms per executed game frame; GPU per image; fps = images shown a second):', '',
            '| config | mode | room | segs | noisy | game max (p99) | render max | GPU frame max | GPU image max | fps min | draws max | tris max | frame p99 max |',
            '|---|---|---|---|---|---|---|---|---|---|---|---|---|']
    by = {}
    for r in rows:
        if r['seg'] != -1: by.setdefault((r['config'], r['mode'], r['room']), []).append(r)
    for (c, m, room), v in sorted(by.items()):
        mx = lambda k: max(x[k] for x in v)
        out.append('| %s | %s | %s | %d | %d | %.2f (%.2f) | %.2f | %.2f | %.2f | %.0f | %.0f | %.0f | %.1f |' % (
            c, m, room, len(v), sum(x['noisy'] for x in v), mx('game'), mx('game_p99'), mx('render'), mx('gpu'), mx('gpu_img'),
            min(x['shown_fps'] for x in v), mx('r_draws'), mx('r_tris'), mx('frame_p99')))
    return '\n'.join(out) + '\n'

# ---------------------------------------------------------------- running a suite (one or two binaries)
def suite_rooms(opt, plan_files):
    s = SUITES[opt.suite]
    if opt.rooms: return {m: opt.rooms for m in opt.modes}
    return {m: (plan_files if s is None else s.get(m, [])) for m in opt.modes}

def get_plan(out, opt):
    pf = os.path.join(out, 'plan.json')
    if os.path.exists(pf): return json.load(open(pf))
    if SUITES[opt.suite] is None and not opt.rooms:
        import rdx
        files = [n[:7] for n in rdx.room_names()]
    else:
        files = sorted(set(opt.rooms or sum(SUITES[opt.suite].values(), [])))
    plan = room_plan(opt.iso, files)
    os.makedirs(out, exist_ok=True)
    json.dump(plan, open(pf, 'w'), indent=0)
    return plan

def wait_load(opt):
    waited = 0
    while load1() > opt.max_load and waited < opt.max_wait:
        if waited % 60 == 0: print('  load %.1f > %.1f: waiting' % (load1(), opt.max_load), flush=True)
        time.sleep(10); waited += 10

def run_suite(runs, opt, plan):
    """every (config, mode, room, rep) on each run in turn: ABAB.. for even items, BA for odd (cancels drift between
    the two binaries); then the noisy items once more (both runs), keeping the quieter try"""
    items = []
    for cfg in opt.configs:
        for mode, rooms in suite_rooms(opt, sorted(plan)).items():
            for r in rooms:
                if r not in plan: print('%s: not in the plan, skipped' % r); continue
                for rep in range(opt.repeat): items.append((cfg, mode, r, rep))
    keyof = lambda cfg, mode, r, rep: '%s/%s/%s.r%d' % (cfg, mode, r, rep)
    print('%d items x %d binaries' % (len(items), len(runs)), flush=True)
    for i, (cfg, mode, r, rep) in enumerate(items):
        k = keyof(cfg, mode, r, rep)
        for run in (runs if i % 2 == 0 else runs[::-1]):
            if not run.todo(k): continue
            wait_load(opt)
            why = run.run_room(k, plan[r], mode, cfg)
            run.record(k, why)
            print('%s %s %s (load %s) %s' % (run.label, k, why, open('/proc/loadavg').read().split()[0], time.strftime('%H:%M:%S')), flush=True)
    for _ in range(opt.reruns):
        noisy = [it for it in items if any(r.state.get(keyof(*it)) == 'done' and json.load(open(r.raw(keyof(*it)) + '/meta.json'))['load_mean'] > opt.max_load for r in runs)]
        if noisy: print('%d noisy items: once more' % len(noisy), flush=True)
        for it in noisy:
            k = keyof(*it)
            wait_load(opt)
            for run in runs:
                old = json.load(open(run.raw(k) + '/meta.json'))
                why = run.run_room(k, plan[it[2]], it[1], it[0])
                new = json.load(open(run.raw(k) + '/meta.json'))
                if why != 'ok' or new['load_mean'] >= old['load_mean']:   # the earlier try was quieter: back
                    bad = run.raw(k) + '.rerun'
                    if os.path.exists(bad): cleanup(bad)
                    os.rename(run.raw(k), bad)
                    tries = sorted(x for x in os.listdir(os.path.dirname(run.raw(k))) if x.startswith(os.path.basename(k) + '.try'))
                    os.rename(os.path.join(os.path.dirname(run.raw(k)), tries[-1]), run.raw(k))
                print('%s %s rerun %s (load %.1f, was %.1f)' % (run.label, k, why, new['load_mean'], old['load_mean']), flush=True)
    for run in runs: run.finalize(plan)

# ---------------------------------------------------------------- Android (the tablet)
APP_PKG = 'de.cvxenhanced.recvx'
APP_DIR = '/sdcard/Android/data/%s/files' % APP_PKG
KEEP = ['save/recvx.ini', 'recvx.log', 'recvx-crash.log']   # the files a run changes: backed up and restored byte-identical

class Tablet:
    """the device rules (CLAUDE.md): only `adb install -r` (and only with --install); save/recvx.ini, recvx.log and
    recvx-crash.log backed up before and pushed back after, the app folder's sha256 list identical afterwards; stop at
    the lock screen; nothing else touched; `adb kill-server` at the end. Needs the sandbox off."""
    def __init__(self, opt, out):
        self.adb = [opt.adb, '-s', opt.serial]
        self.opt, self.backup = opt, os.path.join(out, 'android-backup' + ('-dry-run' if opt.dry_run else ''))

    def sh(self, *a, check=False):
        if self.opt.dry_run:
            print('  adb', ' '.join(a)); return subprocess.CompletedProcess(a, 0, '', '')
        r = subprocess.run(self.adb + list(a), capture_output=True, text=True)
        if check and r.returncode: raise SystemExit('adb %s failed: %s' % (' '.join(a), r.stderr.strip()))
        return r

    def locked(self):
        if self.opt.dry_run: return False
        o = self.sh('shell', 'dumpsys', 'window').stdout
        return 'isKeyguardShowing=true' in o or 'mDreamingLockscreen=true' in o

    def hashes(self):
        return self.sh('shell', 'cd %s && find . -type f -exec sha256sum {} +' % APP_DIR).stdout

    def start(self):
        if not self.opt.dry_run and self.opt.serial not in subprocess.run([self.opt.adb, 'devices'], capture_output=True, text=True).stdout:
            raise SystemExit('device %s not connected' % self.opt.serial)
        if self.locked(): raise SystemExit('lock screen showing: stop')
        os.makedirs(self.backup, exist_ok=True)
        if not os.path.exists(self.backup + '/done'):   # (a resumed run keeps its first backup)
            for f in KEEP:
                os.makedirs(os.path.dirname(os.path.join(self.backup, f)), exist_ok=True)
                if self.sh('pull', '%s/%s' % (APP_DIR, f), os.path.join(self.backup, f)).returncode:
                    open(self.backup + '/missing.txt', 'a').write(f + '\n')
            open(self.backup + '/hashes-before.txt', 'w').write(self.hashes())
            open(self.backup + '/done', 'w').close()
        if self.opt.install: self.sh('install', '-r', self.opt.install, check=True)

    def restore(self):
        """the three files back (a file that was missing before is removed), then the hash lists compared"""
        self.sh('shell', 'am', 'force-stop', APP_PKG)
        missing = open(self.backup + '/missing.txt').read().split() if os.path.exists(self.backup + '/missing.txt') else []
        for f in KEEP:
            if f in missing: self.sh('shell', 'rm', '-f', '%s/%s' % (APP_DIR, f))
            else: self.sh('push', os.path.join(self.backup, f), '%s/%s' % (APP_DIR, f))
        after = self.hashes()
        open(self.backup + '/hashes-after.txt', 'w').write(after)
        before = open(self.backup + '/hashes-before.txt').read() if os.path.exists(self.backup + '/hashes-before.txt') else ''
        same = sorted(before.splitlines(), key=lambda l: l[66:]) == sorted(after.splitlines(), key=lambda l: l[66:])
        print('tablet restore: %s (%d files)' % ('identical' if same else 'DIFFERENT - check android-backup/', len(after.splitlines())))
        return same

    def end(self):
        if not self.opt.dry_run: subprocess.run([self.opt.adb, 'kill-server'])

class AndroidRun(Run):
    def run_room(self, key, room, mode, cfg):
        t = self.tablet
        d = self.raw(key)
        os.makedirs(d, exist_ok=True)
        env, need = warp_env(room, mode)
        csvp = '%s/perfbench_%s.csv' % (APP_DIR, room['file'])
        env.update(RECVX_INPUT=NG_ANDROID, RECVX_SKIP_MOVIES='1', RECVX_UPDATE_CHECK='0', RECVX_INF_HEALTH='1', RECVX_PERF_LOG='2',
                   RECVX_SKIP_CINE='30', RECVX_PROFILE_CSV=csvp, RECVX_IMPORT_ASK='0', RECVX_CHD_ASK='0')
        rm = {'room': room['file'], 'mode': mode, 'config': cfg, 'env': env, 'warps': len(warps(room, mode)), 't0': time.time(),
              'load_mean': 0, 'load_max': 0, 'noisy': False}
        t.sh('shell', 'am', 'force-stop', APP_PKG)
        t.sh('shell', 'am', 'start', '-W', '-n', APP_PKG + '/.RecvxActivity', '--es', 'recvx_env',
             "'" + ';'.join('%s=%s' % kv for kv in env.items()) + "'")   # (quoted for the device's shell: the ';')
        why, limit = 'ok', 90 + (TP_AT + need) / 30.0 * 2.5
        while not self.opt.dry_run:
            time.sleep(10)
            if t.locked(): why = 'LOCKED'; break
            if frames_in_room(t.sh('shell', 'cat', csvp).stdout, '%d%02d%d' % (room['stg'], room['rom'], room['case'])) >= need: break
            if time.time() - rm['t0'] > limit: why = 'timeout'; break
        t.sh('shell', 'am', 'force-stop', APP_PKG)
        t.sh('pull', csvp, d + '/prof.csv'); t.sh('pull', APP_DIR + '/recvx.log', d + '/log.txt')
        t.sh('shell', 'rm', '-f', csvp)       # (our own file)
        rm.update(result=why, secs=round(time.time() - rm['t0'], 1))
        json.dump(rm, open(d + '/meta.json', 'w'), indent=1)
        if why == 'LOCKED': raise SystemExit('lock screen showing: stop')
        return 'dry-run' if self.opt.dry_run else why

def run_android(opt):
    plan = get_plan(opt.out, opt)
    run = AndroidRun(opt.out, opt.bin_a, opt, opt.bin_a)
    run.tablet = t = Tablet(opt, opt.out)
    try:
        t.start()
    except SystemExit:
        t.end(); raise
    try:
        for mode, rooms in suite_rooms(opt, sorted(plan)).items():
            for r in rooms:
                k = 'tablet/%s/%s.r0' % (mode, r)
                if r not in plan or not run.todo(k): continue
                why = run.run_room(k, plan[r], mode, 'tablet')
                if not opt.dry_run: run.record(k, why)
                print('tablet %s %s %s' % (k, why, time.strftime('%H:%M:%S')), flush=True)
    finally:
        same = t.restore()
        t.end()
    if not opt.dry_run: run.finalize(plan)
    return 0 if same else 2

# ---------------------------------------------------------------- compare
# metric: (lower is better?, absolute threshold). ms metrics use --abs-ms, counts their own.
METRICS = {'frame_p50': (1, 'ms'), 'frame_p95': (1, 'ms'), 'frame_p99': (1, 'ms'), 'game': (1, 'ms'), 'game_p95': (1, 'ms'),
           'game_p99': (1, 'ms'), 'render': (1, 'ms'), 'render_p95': (1, 'ms'), 'gpu': (1, 'ms'), 'gpu_img': (1, 'ms'),
           'r_draws': (1, 10), 'r_tris': (1, 200), 'texup_mb': (1, 0.5), 'switch_texup_mb': (1, 2.0),
           'shown_fps': (0, None)}   # (None: listed, not judged: images a second also follow other programs on the GPU; GPU ms do not)

def load_run(d):
    """{key: {metric: [value per rep]}}, noisy keys. Fixed cameras compare one by one; OTS per room (a facing does not
    show exactly the same picture twice: the follow camera eases, enemies move), as the mean over its facings."""
    acc, noisy = {}, set()
    with open(os.path.join(d, 'segments.csv')) as f: seg_rows = list(csv.DictReader(f))
    for r in seg_rows:
        if r['seg'] == '-1': continue
        k = (r['config'], r['mode'], r['room'], r['seg'] if r['mode'] == 'fixed' else 'all')
        if r['noisy'] == '1': noisy.add(k)
        a = acc.setdefault(k, {}).setdefault(int(r['rep']), {})
        for m in METRICS: a.setdefault(m, []).append(num(r[m]))
    out = {k: {m: {i: statistics.fmean(rep[m]) for i, rep in reps.items()} for m in METRICS} for k, reps in acc.items()}
    return out, noisy

def best(v, lower):
    """the best of the repeats (and confirmation runs): background work only ever adds time, so the quickest try is
    the one closest to the build's own cost"""
    v = [x for x in v.values() if not math.isnan(x)]
    return (min(v) if lower else max(v)) if v else float('nan')

def noise_of(pairs):
    """per metric: the 90th percentile of |x - y| / mean over (x, y) repeat pairs, in % (0 without pairs)"""
    out = {}
    for m in METRICS:
        d = sorted(abs(x - y) / ((x + y) / 2) * 100 for p in pairs for x, y in [(p[m][0], p[m][1])] if x + y > 0)
        out[m] = d[int(0.9 * (len(d) - 1))] if d else 0.0
    return out

def compare(a_dir, b_dir, rel=10.0, abs_ms=0.5, noise_dir=None):
    """rows of per-key deltas, flagged regressions, the noise thresholds used"""
    A, na = load_run(a_dir)
    B, nb = load_run(b_dir)
    # repeats 0 and 1 (--repeat 2), not the confirmation runs (100+: only the flagged rooms, so not a fair sample)
    pairs = [{m: [v[m][0], v[m][1]] for m in METRICS} for run in (A, B) for v in run.values() if {0, 1} <= set(v['game'])]
    if noise_dir:
        N, _ = load_run(noise_dir)
        pairs += [{m: [A[k][m][0], N[k][m][0]] for m in METRICS} for k in A if k in N and 0 in A[k]['game'] and 0 in N[k]['game']]
    noise = noise_of(pairs)
    rows = []
    for k in sorted(set(A) & set(B)):
        for m, (lower, thr) in METRICS.items():
            a, b = best(A[k][m], lower), best(B[k][m], lower)
            if math.isnan(a) or math.isnan(b): continue
            lim_rel = max(rel, noise[m])
            thr = abs_ms if thr == 'ms' else thr
            worse = (b - a) if lower else (a - b)
            reg = thr is not None and worse > thr and worse > abs(a) * lim_rel / 100
            rows.append({'config': k[0], 'mode': k[1], 'room': k[2], 'seg': k[3], 'metric': m, 'a': round(a, 3), 'b': round(b, 3),
                         'delta': round(b - a, 3), 'delta_pct': round((b - a) / a * 100, 1) if a else float('nan'),
                         'threshold_pct': round(lim_rel, 1), 'regression': int(reg), 'noisy': int(k in na or k in nb)})
    return rows, noise, sorted(set(A) ^ set(B))

def report_md(a_dir, b_dir, rows, noise, unmatched, rel, abs_ms):
    with open(os.path.join(a_dir, 'meta.json')) as fa, open(os.path.join(b_dir, 'meta.json')) as fb: ma, mb = json.load(fa), json.load(fb)
    regs = [r for r in rows if r['regression'] and not r['noisy']]
    sus = [r for r in rows if r['regression'] and r['noisy']]
    out = ['# perf_bench compare', '', '| | A | B |', '|---|---|---|']
    for k in ('label', 'version_line', 'git_describe', 'bin_sha256', 'gl_line', 'egl_vendor', 'size', 'configs', 'loadavg_start', 'loadavg_end'):
        out.append('| %s | `%s` | `%s` |' % (k, ma.get(k, ''), mb.get(k, '')))
    out += ['', 'Thresholds: a metric regresses when B is worse than A by more than max(%g %%, the repeat noise) and more '
            'than its absolute step (ms metrics %g ms; draws 10, triangles 200, uploads 0.5 MB, switch uploads 2 MB; images a second are listed, not judged).' % (rel, abs_ms),
            'Repeat noise (p90 of the repeats\' relative differences, %%): ' + ', '.join('%s %.1f' % (m, v) for m, v in noise.items()), '',
            '## Suite means (B vs A)', '', '| metric | A | B | delta % |', '|---|---|---|---|']
    for m in METRICS:
        a = [r['a'] for r in rows if r['metric'] == m]; b = [r['b'] for r in rows if r['metric'] == m]
        if a: out.append('| %s | %.3f | %.3f | %+.1f |' % (m, statistics.fmean(a), statistics.fmean(b),
                                                         (statistics.fmean(b) / statistics.fmean(a) - 1) * 100 if statistics.fmean(a) else 0))
    out += ['', '## Regressions: %d (and %d on noisy samples, not counted)' % (len(regs), len(sus)), '']
    if regs or sus:
        out += ['| config | mode | room | seg | metric | A | B | delta | delta % | noisy |', '|---|---|---|---|---|---|---|---|---|---|']
        for r in sorted(regs + sus, key=lambda r: -abs(r['delta_pct']) if not math.isnan(r['delta_pct']) else 0)[:200]:
            out.append('| %(config)s | %(mode)s | %(room)s | %(seg)s | %(metric)s | %(a)s | %(b)s | %(delta)+.3f | %(delta_pct)+.1f | %(noisy)d |' % r)
    if unmatched: out += ['', 'Only in one run (not compared): ' + ', '.join('/'.join(k) for k in unmatched[:40])]
    return '\n'.join(out) + '\n', len(regs)

def confirm(a_dir, b_dir, opt, rows):
    """the rooms with a regression once more on both binaries (interleaved; confirmation runs .r100, .r101, ...), so a
    spike from other programs on the CPU or the GPU (which the load average does not see) is not taken for a
    regression: compare takes each side's best try. False when nothing was re-run."""
    flagged = sorted({(r['config'], r['mode'], r['room']) for r in rows if r['regression']})
    if not flagged: return False
    runs = []
    for d in (a_dir, b_dir):
        with open(os.path.join(d, 'meta.json')) as f: m = json.load(f)
        if not os.path.exists(m.get('bin', '')):
            print('confirm: %s is gone, nothing re-run' % m.get('bin')); return False
        o = argparse.Namespace(**vars(opt))
        o.size, o.gpu, o.hd_pack, o.user_ini = m['size'], m['gpu'], m['hd_pack'], m['user_ini']
        run = Run(d, m['bin'], o, m['label'])
        with open(os.path.join(d, 'plan.json')) as f: run.plan = json.load(f)
        runs.append(run)
    print('confirm: %d rooms with a regression once more' % len(flagged), flush=True)
    for i, (cfg, mode, room) in enumerate(flagged):
        rep = 100
        while any('%s/%s/%s.r%d' % (cfg, mode, room, rep) in r.state for r in runs): rep += 1
        k = '%s/%s/%s.r%d' % (cfg, mode, room, rep)
        for run in (runs if i % 2 == 0 else runs[::-1]):
            wait_load(opt)
            why = run.run_room(k, run.plan[room], mode, cfg)
            run.record(k, why)
            print('%s %s %s (load %s)' % (run.label, k, why, open('/proc/loadavg').read().split()[0]), flush=True)
    for run in runs: run.finalize(run.plan)
    return True

def cmd_compare(a_dir, b_dir, opt, out=None):
    for rnd in range(opt.confirm + 1):
        rows, noise, unmatched = compare(a_dir, b_dir, opt.rel, opt.abs_ms, opt.noise)
        if rnd == opt.confirm or not confirm(a_dir, b_dir, opt, rows): break
    md, n = report_md(a_dir, b_dir, rows, noise, unmatched, opt.rel, opt.abs_ms)
    out = out or os.path.join(b_dir, 'compare-vs-' + os.path.basename(os.path.abspath(a_dir)))
    os.makedirs(out, exist_ok=True)
    open(out + '/compare.md', 'w').write(md)
    if rows:
        with open(out + '/compare.csv', 'w', newline='') as f:
            w = csv.DictWriter(f, list(rows[0])); w.writeheader(); w.writerows(rows)
    print(md)
    print('report: %s/compare.md, compare.csv' % out)
    return 1 if n else 0

# ---------------------------------------------------------------- the in-game benchmark's CSV (pc/glue/bench_glue.c)
REPORT_COLS = [('frame_p95', 'frame p95 ms'), ('game', 'game ms'), ('render', 'render ms'), ('gpu', 'GPU ms/frame'),
               ('gpu_img', 'GPU ms/image'), ('shown_fps', 'FPS shown'), ('gpu_busy', 'GPU busy %')]

def read_report(path):
    """{(room, mode): row} of a recvx-benchmark-*.csv (from a player's report or our own run)"""
    with open(path, newline='', encoding='utf-8') as f:
        return {(r['room'], r['mode']): r for r in csv.DictReader(f)}

def cmd_report(paths):
    """the reports' rooms side by side: each metric of A, then of B.. with the change against A in %; markdown"""
    reps = [read_report(p) for p in paths]
    keys = list(reps[0]) + [k for r in reps[1:] for k in r if k not in reps[0]]
    head = ['room', 'camera'] + ['%s %s' % (n, chr(65 + i)) for _, n in REPORT_COLS for i in range(len(reps))]
    out = ['| ' + ' | '.join(head) + ' |', '|' + '---|' * len(head)]
    for k in keys:
        cells = [(reps[0].get(k) or next(r[k] for r in reps if k in r))['name'] + ' (%s)' % k[0], k[1]]
        for m, _ in REPORT_COLS:
            a = num(reps[0][k][m]) if k in reps[0] else float('nan')
            for i, r in enumerate(reps):
                v = num(r[k][m]) if k in r else float('nan')
                cells.append('-' if math.isnan(v) else '%.2f' % v if i == 0 or math.isnan(a) or not a else '%.2f (%+.0f%%)' % (v, (v / a - 1) * 100))
        out.append('| ' + ' | '.join(cells) + ' |')
    print('\n'.join('%s: %s' % (chr(65 + i), p) for i, p in enumerate(paths)) + '\n\n' + '\n'.join(out))
    return 0

# ---------------------------------------------------------------- command line
def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['run', 'bench', 'compare', 'report'])
    ap.add_argument('args', nargs='+', help='run: SUITE BIN; bench: SUITE BIN_A BIN_B; compare: RUN_A RUN_B; report: CSV [CSV ...]')
    ap.add_argument('--out', help='run folder (run; resumed when it exists) or bench folder (A/, B/ and the comparison)')
    ap.add_argument('--configs', default='default', help='comma list: default, heavy (4x + SMAA + Smoother Motion + HD pack), '
                    'user (--user-ini); "name+key=value" adds ini keys or RECVX_ variables (default: default)')
    ap.add_argument('--modes', default='fixed,ots')
    ap.add_argument('--rooms', help='comma list of room files (RM_6090,...) in place of the suite\'s')
    ap.add_argument('--repeat', type=int, default=1, help='runs of each room (2+: the noise threshold from the repeats)')
    ap.add_argument('--iso', default=os.environ.get('RECVX_ISO') or os.path.join(REPO, 'ISO/SLUS-20184 ROM.iso'))
    ap.add_argument('--size', default='1280x720')
    ap.add_argument('--gpu', choices=['igpu', 'default'], default='igpu', help='igpu: Mesa\'s EGL vendor file (%s); default: the EGL default device' % IGPU)
    ap.add_argument('--hd-pack', help='HD texture pack folder for the heavy config (default: mods/textures of the repo if there; read only)')
    ap.add_argument('--user-ini', help='recvx.ini to copy (filtered) for the user config (read only)')
    ap.add_argument('--max-load', type=float, default=max(4.0, (os.cpu_count() or 4) / 4), help='wait while load1 is above; samples above are "noisy"')
    ap.add_argument('--max-wait', type=int, default=600, help='seconds to wait for the load before running anyway')
    ap.add_argument('--reruns', type=int, default=1, help='noisy rooms run again this often, the quieter try kept')
    ap.add_argument('--rel', type=float, default=10.0, help='compare: relative threshold in %% (raised to the repeat noise)')
    ap.add_argument('--abs-ms', type=float, default=0.5, help='compare: absolute threshold of the ms metrics')
    ap.add_argument('--noise', help='compare: a repeat run of A for the noise threshold')
    ap.add_argument('--confirm', type=int, help='rounds of re-running the rooms with a regression on both binaries, each '
                    'side\'s best try counts (bench: 1, compare: 0; compare needs the binaries named in the run folders)')
    ap.add_argument('--serial', default=os.environ.get('ANDROID_SERIAL'), help='android: adb serial')
    ap.add_argument('--adb', default=os.path.join(os.environ.get('ANDROID_HOME', os.path.expanduser('~/.local/opt/android/sdk')), 'platform-tools/adb'))
    ap.add_argument('--install', help='android: `adb install -r` this APK first (never uninstall)')
    ap.add_argument('--dry-run', action='store_true', help='android: print the plan and the adb commands, touch nothing')
    opt = ap.parse_args(argv)
    opt.configs, opt.modes = opt.configs.split(','), opt.modes.split(',')
    opt.rooms = opt.rooms.split(',') if opt.rooms else None
    if opt.hd_pack is None and os.path.isdir(os.path.join(REPO, 'mods/textures')): opt.hd_pack = os.path.join(REPO, 'mods/textures')
    if opt.confirm is None: opt.confirm = 1 if opt.cmd == 'bench' else 0
    if opt.cmd == 'report':
        return cmd_report(opt.args)
    if opt.cmd == 'compare':
        if len(opt.args) != 2: ap.error('compare RUN_A RUN_B')
        return cmd_compare(opt.args[0], opt.args[1], opt, opt.out)
    opt.suite = opt.args[0]
    if opt.suite not in SUITES: ap.error('suite: ' + ', '.join(SUITES))
    for c in opt.configs:
        if c.split('+')[0] not in CONFIGS: ap.error('config %s: %s' % (c, ', '.join(CONFIGS)))
        if c.startswith('user') and not opt.user_ini: ap.error('the user config needs --user-ini')
    if not opt.out: ap.error('--out')
    if not os.path.exists(opt.iso): ap.error('disc image not found: --iso or RECVX_ISO')
    if opt.suite == 'android':
        if opt.cmd != 'run' or len(opt.args) != 2: ap.error('run android LABEL (the installed app; --install APK to install one first)')
        if not opt.serial: ap.error('android: --serial or ANDROID_SERIAL')
        opt.bin_a, opt.configs, opt.repeat = opt.args[1], ['tablet'], 1
        CONFIGS['tablet'] = ''   # the device's own recvx.ini, as it is
        return run_android(opt)
    if opt.cmd == 'run':
        if len(opt.args) != 2: ap.error('run SUITE BIN')
        plan = get_plan(opt.out, opt)
        run_suite([Run(opt.out, opt.args[1], opt, os.path.basename(opt.out.rstrip('/')))], opt, plan)
        print('run: %s (summary.md, segments.csv, meta.json)' % opt.out)
        return 0
    if len(opt.args) != 3: ap.error('bench SUITE BIN_A BIN_B')
    plan = get_plan(opt.out, opt)
    for sub in ('A', 'B'):   # the same plan in both
        os.makedirs(os.path.join(opt.out, sub), exist_ok=True)
        shutil.copy(os.path.join(opt.out, 'plan.json'), os.path.join(opt.out, sub, 'plan.json'))
    runs = [Run(os.path.join(opt.out, 'A'), opt.args[1], opt, 'A'), Run(os.path.join(opt.out, 'B'), opt.args[2], opt, 'B')]
    run_suite(runs, opt, plan)
    return cmd_compare(runs[0].out, runs[1].out, opt, opt.out)

if __name__ == '__main__':
    sys.exit(main())
