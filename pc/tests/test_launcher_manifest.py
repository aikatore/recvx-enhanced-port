#!/usr/bin/env python3
"""ctest "launcher_manifest": recomplauncher.json (RecompLauncher's description of the game, docs/USER_GUIDE.md
"RecompLauncher") against the sources, and in every release archive.
- the programs are the ones package.sh packs, every option it passes is one host.c takes, every path is under {data}
  (the launcher's data folder: nothing beside the program), every folder an action opens is listed;
- every settings row writes recvx.ini keys config.c knows, with values in their ranges, and none of the keys that mark the file as
  the game's own (recommend.c: a launcher's partial file before the first start keeps the first start's recommended settings);
- pc/tools/package.sh, run on made-up builds of every desktop kind (a copy of the repository's files with a made-up
  version, so the version's changelog section is not needed), puts the same file at the top of each game archive.
The schema itself: `uvx check-jsonschema --schemafile https://recomplauncher.com/schema/recomplauncher.json
recomplauncher.json` (docs/BUILDING.md "Release packages"; needs the network, so not here).
   test_launcher_manifest.py <repository root>"""
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

root = sys.argv[1]
fails = []


def check(ok, what):
    if not ok:
        fails.append(what)


def read(rel):
    with open(os.path.join(root, rel), encoding='utf-8') as f:
        return f.read()


m = json.loads(read('recomplauncher.json'))
check(m.get('format') == 1 and m.get('repo') == 'aikatore/recvx-enhanced-port', 'format 1 and our repo')
check(m['start']['program'] == ['recvx.exe', 'recvx'], 'start.program: the programs package.sh packs')
host = read('pc/src/host/host.c')
for a in m['start'].get('args', []):
    flag = a.split('=')[0] + ('=' if '=' in a else '')
    check(f'"{flag}"' in host or f'"{flag.rstrip("=")}"' in host, f'host.c takes {flag}')
paths = [p for p in m.get('saves', [])] + [e['path'] for c in m.get('config', []) for e in c['file']] + \
        [e['path'] for v in m.get('folders', {}).values() for e in v]
for p in paths:
    check(re.fullmatch(r'\{data\}(/[^/.][^/]*)*', p) is not None, f'{p}: under {{data}}, no ".."')
for a in m.get('actions', []):
    check(a.get('open', a.get('clear', '')).split('/')[0] in m.get('folders', {}), f'action {a["id"]}: a listed folder')
check('mods' in m.get('folders', {}) and any(a.get('open') == 'mods' for a in m.get('actions', [])), 'mods folder and its button')

# settings rows: config.c's keys table { "key", &var, lo, hi }
ranges = {k: (int(lo), int(hi)) for k, lo, hi in
          re.findall(r'\{ "(\w+)", [^,]+, (-?\d+), (-?\d+) \}', read('pc/src/host/config.c'))}
for s in m.get('settings', []):
    check(s.get('in', 'main') == 'main', f'setting {s["id"]}: recvx.ini')
    values = [c.get('set', {}) for c in s.get('choices', [])] + [s.get('defaults', {})]
    for kv in values:
        for k, v in kv.items():
            lo, hi = ranges.get(k, (1, 0))
            check(k in ranges and v.lstrip('-').isdigit() and lo <= int(v) <= hi, f'setting {s["id"]}: {k} = {v} (config.c {k} {lo}..{hi})')
    check(len({json.dumps(c['set'], sort_keys=True) for c in s['choices']}) == len(s['choices']), f'setting {s["id"]}: distinct choices')
    # the keys that mark recvx.ini as the game's own file (src/host/recommend.c ours[]): a launcher that wrote one would make its
    # partial file before the first start look like an existing install, and the first start's recommended settings would not run
    for kv in values:
        for k in kv:
            check(k not in ('window_w', 'fixed_cam_version', 'coop_player_id', 'defaults_version'), f'setting {s["id"]}: {k} is the game\'s own marker')

# package.sh on made-up builds
tmp = tempfile.mkdtemp(prefix='launcher_manifest.')
try:
    for f in ['pc/tools/package.sh', 'README.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'docs/USER_GUIDE.md', 'recomplauncher.json']:
        os.makedirs(os.path.join(tmp, 'src', os.path.dirname(f)), exist_ok=True)
        shutil.copy(os.path.join(root, f), os.path.join(tmp, 'src', f))
    with open(os.path.join(tmp, 'src/CMakeLists.txt'), 'w') as f:
        f.write('project(recvx_pc VERSION 9.8.7 LANGUAGES C)\n')
    with open(os.path.join(tmp, 'src/CHANGELOG.md'), 'w') as f:
        f.write('# Changelog\n\n## 9.8.7\n\n- made up\n')
    strip = os.path.join(tmp, 'strip')
    with open(strip, 'w') as f:
        f.write('#!/bin/sh\ncp "$3" "$2"\n')   # strip -o OUT IN
    os.chmod(strip, 0o755)
    kinds = {'--linux': ('recvx', 'linux-i686.tar.gz'), '--linux64': ('recvx', 'linux-x86_64.tar.gz'),
             '--linuxarm64': ('recvx', 'linux-arm64.tar.gz'), '--windows': ('recvx.exe', 'windows-x86.zip'),
             '--windows64': ('recvx.exe', 'windows-x64.zip')}
    module = {'recvx': 'librecvx_biorand.so', 'recvx.exe': 'recvx_biorand.dll'}   # (native BioRand's generator, next to it)
    if not shutil.which('zip'):
        print('no zip: the Windows archives are not made')
        kinds = {k: v for k, v in kinds.items() if v[0] == 'recvx'}
    args = []
    for opt, (exe, _) in kinds.items():
        b = os.path.join(tmp, 'build' + opt.replace('-', '_'))
        os.makedirs(os.path.join(b, 'pc'))
        os.makedirs(os.path.join(b, 'licenses'))
        for n in (exe, module[exe]):
            with open(os.path.join(b, 'pc', n), 'wb') as f:
                f.write(b'made up')
        with open(os.path.join(b, 'licenses', 'x.txt'), 'w') as f:
            f.write('licence\n')
        args += [opt, b]
    env = dict(os.environ, STRIP=strip, WIN_STRIP=strip, WIN64_STRIP=strip, ARM64_STRIP=strip)
    out = os.path.join(tmp, 'dist')
    r = subprocess.run(['sh', os.path.join(tmp, 'src/pc/tools/package.sh'), out] + args, env=env, capture_output=True, text=True)
    check(r.returncode == 0, 'package.sh ran: ' + r.stderr[-500:])
    want = read('recomplauncher.json').encode()
    for opt, (exe, tail) in kinds.items():
        name = 'recvx-enhanced-port-9.8.7-' + tail
        top = name.rsplit('.tar.gz', 1)[0].rsplit('.zip', 1)[0]
        p = os.path.join(out, name)
        if not os.path.exists(p):
            check(False, f'{name} made')
            continue
        if tail.endswith('.zip'):
            with zipfile.ZipFile(p) as z:
                names, got = z.namelist(), z.read(f'{top}/recomplauncher.json') if f'{top}/recomplauncher.json' in z.namelist() else None
        else:
            with tarfile.open(p) as t:
                names = t.getnames()
                got = t.extractfile(f'{top}/recomplauncher.json').read() if f'{top}/recomplauncher.json' in names else None
        check(f'{top}/{exe}' in names, f'{name}: {top}/{exe}')
        check(f'{top}/{module[exe]}' in names, f'{name}: {top}/{module[exe]}')
        check(got == want, f'{name}: {top}/recomplauncher.json, the repository\'s, next to {exe}')
finally:
    shutil.rmtree(tmp)

for f in fails:
    print('FAIL', f)
print(f'{len(fails)} failures')
sys.exit(1 if fails else 0)
