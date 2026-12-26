#!/usr/bin/env python3
"""coop_sync_compare.py HOSTLOG GUESTLOG [--samples 4]: do both games of a co-op session agree?

Compares the "coop: sync" lines (RECVX_COOP_SYNC=n on both sides, coop_glue.c sync_trace) of the same host frame and lists each
difference that stayed for --samples lines in a row with both players in control (shorter ones are on their way): shared flag bits, the partner's room, and
with both in one room and nothing stopping either game, enemies missing, dead on one side only, with other health or more than
15 units apart. Exit 1 with any. --self-test: the comparison itself."""
import argparse, re, sys

LINE = re.compile(r'coop: sync (\d+) in (\d+/\d+)\.(-?\d+) busy (\d+)/(\d+) me (\S+?),(\S+?),(-?\d+) him (-?\d+/-?\d+) \S+ flags(.*?) enemies(.*)')


def parse(text):
    out = {}
    for m in LINE.finditer(text):
        flags, skip, ene = {}, {}, {}
        for w in m.group(10).split():
            k, v = w.lstrip('~').split(':')
            (skip if w[0] == '~' else flags)[int(k)] = int(v, 16)
        for e in m.group(11).split():
            slot, rest = e.split(':', 1)
            what, _, r = rest.partition('@')
            r = r.split(',')
            if len(r) < 4: continue   # (cut at the line's end)
            ene[int(slot)] = (what.split('.')[0], float(r[0]), float(r[1]), int(r[2]), 'D' in r[4:], 'H' in r[4:])
        out[int(m.group(1))] = dict(room=m.group(2), case=m.group(3), busy=(int(m.group(4)), int(m.group(5))), him=m.group(9), flags=flags, skip=skip, ene=ene)
    return out


def differ(h, g):
    """{what: detail} of one frame"""
    d = {}
    if h['him'] != g['room']: d['guest room'] = '%s seen, is %s' % (h['him'], g['room'])
    if g['him'] != h['room']: d['host room'] = '%s seen, is %s' % (g['him'], h['room'])
    for w in range(120):
        x = (h['flags'].get(w, 0) ^ g['flags'].get(w, 0)) & ~(h['skip'].get(w, 0) | g['skip'].get(w, 0)) & 0xffffffff
        for b in range(32):
            if x & (0x80000000 >> b): d['flag %d bit %d' % (w, w * 32 + b)] = 'host %d' % bool(h['flags'].get(w, 0) & (0x80000000 >> b))
    if h['room'] == g['room'] and h['busy'] == (0, 0) and g['busy'] == (0, 0):
        if h['case'] != g['case']: d['room case'] = '%s and %s' % (h['case'], g['case'])
        for s in set(h['ene']) | set(g['ene']):
            a, b = h['ene'].get(s), g['ene'].get(s)
            if not a or not b: d['enemy %d' % s] = 'only at the %s: %s' % ('host' if a else 'guest', a or b)
            elif a[0] != b[0]: d['enemy %d type' % s] = '%s and %s' % (a[0], b[0])
            elif a[4] != b[4]: d['enemy %d dead' % s] = '%s and %s' % (a, b)
            elif not a[4] and a[5] != b[5]: d['enemy %d hidden' % s] = '%s and %s' % (a, b)
            elif not a[4] and not a[5] and a[3] != b[3]:   # (hidden ones get the runner's with their first state)
                d['enemy %d health' % s] = '%s and %s' % (a, b)
            elif not a[4] and not a[5] and max(abs(a[1] - b[1]), abs(a[2] - b[2])) > 15: d['enemy %d place' % s] = '%s and %s' % (a, b)
    return d


def compare(ht, gt, samples):
    h, g = parse(ht), parse(gt)
    both = sorted(set(h) & set(g))
    open_, out = {}, []
    for f in both + [None]:
        if f is not None and (h[f]['busy'][0] or g[f]['busy'][0]): continue   # (a scene, screen or door: what came is taken after it)
        now = differ(h[f], g[f]) if f is not None else {}
        for k in [k for k in open_ if k not in now]:
            first, last, n, text, room = open_.pop(k)
            if n >= samples: out.append('frames %d-%d%s (%s): %s: %s' % (first, last, ' to the end' if f is None else '', room, k, text))
        for k, v in now.items():
            o = open_.setdefault(k, [f, f, 0, v, 'host %s guest %s' % (h[f]['room'], g[f]['room'])])
            o[1] = f; o[2] += 1
    return len(both), out


def self_test():
    line = 'coop: sync %d in 0/6.0 busy 0/0 me 1,2,160 him 0/6 1,2,160 flags 0:%x ~2:60800000 enemies 0:1.0@%d,0,100,1%s\n'
    a = ''.join(line % (i, 0x80000000, 0, '') for i in range(0, 10))
    assert compare(a, a, 4) == (10, [])
    b = ''.join(line % (i, 0 if i > 5 else 0x80000000, 50 if i < 5 else 0, ',D' if i > 7 else '') for i in range(0, 10))
    n, d = compare(a, b, 4)
    assert len(d) == 2 and 'to the end' in ' '.join(d) and 'place' in ' '.join(d), d
    print('ok')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('logs', nargs='*')
    ap.add_argument('--samples', type=int, default=4)
    ap.add_argument('--self-test', action='store_true')
    a = ap.parse_args()
    if a.self_test: sys.exit(self_test())
    n, d = compare(*[open(x, errors='replace').read() for x in a.logs], a.samples)
    print('%d moments compared, %d differences that stayed' % (n, len(d)))
    for x in d: print('  ' + x)
    sys.exit(1 if d or not n else 0)
