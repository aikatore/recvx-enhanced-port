#!/usr/bin/env python3
"""Door leak check of a native BioRand run (docs/BIORAND_INGAME.md M8): every exit of every room file the run wrote
must lead where the run's door decisions say, or where a door no decision moved leads on the disc, or be one the map
keeps (rooms[].exits) or a reload of its own room. Anything else is a leak: a door that still leads to its vanilla
target after door rando moved it, or to a room the run never connected.

  biorand_leaks.py RUN_DIR [REPO_ROOT]       (RECVX_ISO: the disc; exit 77 without, 1 on a leak, 0 clean)

RUN_DIR holds the run's room files (RM_*.RDX) and run.json. The door decisions it reads (run.json "decisions"):
  doors/<room>:<id>   {"target": "ROOM:id", ...} (a door moved: it leads to door id of room ROOM, at that door's
                      entranceId), or "sealed" (or any value without "target": the door keeps its exit, blocked by a lock);
  doors/removed       [room keys]: rooms the run does not use (their files are not checked).
A door without a decision keeps its disc exit. Exits are read as the map maker reads them (pc/tools/biorand_cvx_map.py
scan): trigger records and EtcAtariSet2s that make a trigger a door (type 0), and SetDoorCall instructions, each
SetDoorCall with the trigger of the "player at trigger N" check that encloses it."""
import json, os, re, sys

RUN = sys.argv[1]
ROOT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'pc', 'tools'))
iso = os.environ.get('RECVX_ISO')
if not iso or not os.path.exists(iso):
    print('RECVX_ISO not set: skipped')
    sys.exit(77)
import rdx
import biorand_cvx_map as C

m = json.load(open(os.path.join(ROOT, 'pc', 'biorand', 'data', 'cvx_map.json')))
rooms = m['rooms']
byplace, roomof = {}, {}
for k, r in rooms.items():
    for x in r['rdts']:
        byplace.setdefault(x[:3], k)
        roomof[x] = k
dec = json.load(open(os.path.join(RUN, 'run.json'))).get('decisions', {})
removed = set(dec.get('doors/removed', []))


def door(k, i):
    return next((x for x in rooms[k].get('doors', []) if x['id'] == i), None)


def decided(k, x):
    """where door x of room k leads in the run: (room key, entry position), or None for its disc exit"""
    v = dec.get('doors/%s:%d' % (k, x['id']))
    if not isinstance(v, dict) or 'target' not in v:
        return None
    t, _, i = v['target'].partition(':')
    y = door(t, int(i)) if i else None
    return t, (y or {}).get('entranceId')


class A:
    pass


A.iso = iso
afs = rdx.open_disc(A)
names = rdx.room_names()


def shifts(disc, new):
    """the written file's script code as pieces of the disc's: [(new start, new end, new - disc)]. The writer inserts
    blocks (padded to 64 bytes) at the head of a procedure and before the last 2 bytes (its End) of scd1; everything
    else keeps its bytes, so each procedure's disc code is found behind its head block"""
    b0, o0 = rdx.Room(disc).script_header()
    b1, o1 = rdx.Room(new).script_header()
    procs = sorted((b0 + v, b1 + v1) for v, v1 in zip(o0, o1) if v)
    if not procs:
        return [(0, len(new), 0)]
    res = [(0, procs[0][1], 0)]
    for i, (ds, ns) in enumerate(procs):
        de = procs[i + 1][0] if i + 1 < len(procs) else len(disc)
        ne = procs[i + 1][1] if i + 1 < len(procs) else len(new)
        n, nn = de - ds, ne - ns
        if nn == n:
            res.append((ns, ne, ns - ds))
            continue
        k = min(n, 256)   # (the head block's size: where the disc's code matches best - the run edits some of it)
        h = max(range(0, nn - n + 1, 64), key=lambda h: (sum(x == y for x, y in zip(new[ns + h:ns + h + k], disc[ds:ds + k])), -h))
        e = nn - n - h
        res.append((ns + h, ns + h + n - 2, ns + h - ds))
        res.append((ns + h + n - 2 + e, ne, ns + h + e - ds))
    return res


def to_disc(sh, o):
    """a written file's offset as the disc file's (None: inside an inserted block)"""
    for a, b, d in sh:
        if a <= o < b:
            return o - d
    return None


leaks, checked, files = [], 0, 0
for f in sorted(os.listdir(RUN)):
    mm = re.match(r'^RM_(\d)(\d\d)(\d)\.RDX$', f)
    if not mm:
        continue
    rdt = '%X%02X%s' % (int(mm.group(1)) + 1, int(mm.group(2)), mm.group(3))
    k = roomof.get(rdt)
    if k is None or k in removed:
        continue
    files += 1
    disc = rdx.expand(afs.get(names.index(f)))
    new = rdx.expand(open(os.path.join(RUN, f), 'rb').read())
    sc, dsc = C.scan(rdx.Room(new, f)), C.scan(rdx.Room(disc, f))
    sh = shifts(disc, new)
    room = rooms[k]
    here = [x for x in room.get('doors', []) if rdt in x.get('rdts', room['rdts'])]
    kept_t = {e['trigger'] for e in room.get('exits', []) if e['rdt'] == rdt and 'trigger' in e}
    kept_o = {C.lit(e['at']): e.get('as') for e in room.get('exits', []) if e['rdt'] == rdt and 'at' in e}

    def ok(x, tk, pos):
        """door x leads to (tk, pos): what the run decided, else its map target (a kept door's other story states: the
        disc's exits, checked by the callers)"""
        want = decided(k, x)
        if want:
            return tk == want[0] and (want[1] is None or pos == want[1])
        return tk == x['target'].split(':')[0]

    def where(s, ro, p):
        return '%s pos %d' % (byplace.get(C.place(s, ro), C.place(s, ro)), p)

    for i, v in sorted(sc['doors'].items()):
        for src, s, ro, p in v:
            checked += 1
            tk = byplace.get(C.place(s, ro))
            xs = [x for x in here if i in C.door_ids(x)]
            if tk == k or i in kept_t or (xs and any(ok(x, tk, p) for x in xs)):
                continue
            if all(decided(k, x) is None for x in xs) and sorted(t[1:] for t in v) == sorted(t[1:] for t in dsc['doors'].get(i, [])):
                continue   # (a trigger no moved door names, as the disc has it: every story state of a kept door)
            leaks.append('%s (%s): trigger %d (%s) -> %s' % (f, rdt, i, src if src == 'static' else '0x%X' % src, where(s, ro, p)))
    offs = {}
    for x in here:
        for o in C.expand_spec(x.get('offsets', {}).get(rdt, []), dsc):
            offs[o] = x
    for o, s, ro, p, g in sc['calls']:
        checked += 1
        tk = byplace.get(C.place(s, ro))
        od = to_disc(sh, o)
        if tk == k:
            continue
        if od in kept_o:
            a = kept_o[od]
            if not a:
                continue
            ak, _, ai = a.partition(':')
            y = door(ak, int(ai))
            want = decided(ak, y) if y else None
            if (want and tk == want[0] and (want[1] is None or p == want[1])) or (not want and tk == y['target'].split(':')[0]):
                continue
        else:
            xs = [offs[od]] if od in offs else [x for x in here if g in C.door_ids(x)] if g is not None else []
            if any(ok(x, tk, p) for x in xs):
                continue
            if all(decided(k, x) is None for x in xs) and od is not None and any(c[0] == od and c[1:4] == (s, ro, p) for c in dsc['calls']):
                continue   # (a script exit of no moved door, as the disc has it)
        leaks.append('%s (%s): SetDoorCall at 0x%X%s%s -> %s' % (f, rdt, o, '' if od is None else ' (disc 0x%X)' % od,
                                                               '' if g is None else ' under trigger %d' % g, where(s, ro, p)))

unwritten = sorted({n.split('/')[1].split(':')[0] for n, v in dec.items() if re.match(r'^doors/[0-9A-F]{4}:\d+$', n) and
                    isinstance(v, dict) and 'target' in v} - {roomof.get('%X%02X%s' % (int(f[3]) + 1, int(f[4:6]), f[6]))
                                                              for f in os.listdir(RUN) if re.match(r'^RM_\d{4}\.RDX$', f)})
for k in unwritten:
    leaks.append('%s: a door of it moved, but none of its room files is in the run' % k)
if not files:
    leaks.append('no room file in %s' % RUN)
for l in leaks:
    print('LEAK', l)
print('%d room files, %d exits checked: %s' % (files, checked, '%d leaks' % len(leaks) if leaks else 'no leaks'))
sys.exit(1 if leaks else 0)
