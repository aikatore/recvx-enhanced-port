#!/usr/bin/env python3
"""ctest cvx_map / cvx_map_disc: pc/biorand/data/cvx_map.json, the native BioRand's Code: Veronica X map (its schema:
pc/tools/biorand_cvx_map.py SCHEMA).

  test_cvx_map.py REPO_ROOT          the file alone: strict JSON, the schema, every item type in the catalogue, one
                                     identity (it_flg) per item slot of a place, doors that name each other, the three
                                     segment ends in order, every room file in one room
  test_cvx_map.py REPO_ROOT disc     against the player's disc (RECVX_ISO; 77 without): every door's trigger and script
                                     exits lead to its target and its entranceId is where its other side lands; every
                                     exit of every room file of a door-randomized room is claimed (a door, a nop range
                                     or the room's exits list); every item slot is bound to the flag and record the
                                     room scripts bind its pickup trigger to; every script offset is an instruction of
                                     the expected kind. Reads the disc with the port's own room reader (pc/tools/rdx.py)."""
import json, os, re, sys

root = sys.argv[1]
sys.path.insert(0, os.path.join(root, 'pc', 'tools'))
fails = []


def check(ok, what):
    if not ok:
        fails.append(what)
    return ok


raw = open(os.path.join(root, 'pc', 'biorand', 'data', 'cvx_map.json'), 'rb').read()
check(not raw.startswith(b'\xef\xbb\xbf'), 'the file starts with a BOM')
m = json.loads(raw)   # strict: no comments, no trailing commas
check(m.get('version') == 1, 'version is not 1')
cat, rooms = m['items'], m['rooms']
RID = re.compile(r'^[1-9A][0-9A-F]{2}[0-9]$')
KINDS = re.compile(r'^(weapon|ammo|health)/[a-z0-9]+$|^gunpowder/bowgun$|^(ink|document|special|none)$|^key/(consumable|reusable|removable)$')
ROOM_F = {'name', 'rdts', 'twin', 'tags', 'requires2', 'nop', 'noItems', 'doors', 'items', 'exits'}
DOOR_F = {'id', 'altId', 'target', 'entranceId', 'kind', 'tags', 'segmentOrder', 'requires2', 'condition', 'randomize',
          'doorRando', 'offsets', 'rdts'}
ITEM_F = {'itFlg', 'globalId', 'id', 'record', 'model', 'type', 'amount', 'offsets', 'nop', 'requires2', 'priority',
          'doorRando', 'rdts'}

# ---------------------------------------------------------------- the catalogue
for k, e in cat.items():
    check(k.isdigit() and 0 < int(k) < 255 and e.get('name'), 'item %s: id or name' % k)
    check(KINDS.match(e.get('kind', '')), 'item %s: kind %r' % (k, e.get('kind')))
    for a in e.get('ammo', []):
        check(str(a) in cat and cat[str(a)]['kind'].startswith(('ammo/', 'gunpowder/')), 'item %s: ammo %s' % (k, a))
    if e['kind'].startswith('key/'):
        check(e.get('group') == 1, 'item %s: a key without group' % k)
removable = [e['name'] for e in cat.values() if e['kind'] == 'key/removable']
check(removable == ['EaglePlate'], 'the removable keys are %s, only the Eagle Plate is one' % removable)
check(cat['56'].get('amount') == 3, 'the Eagle Plate needs 3 with door rando')


def req_ok(lst, where):
    for q in lst:
        mm = re.match(r'^(item|room)\(([^()]+)\)$', q)
        check(mm and (mm.group(2) in cat if mm.group(1) == 'item' else mm.group(2) in rooms), '%s: requirement %r' % (where, q))


# ---------------------------------------------------------------- rooms, doors, items
seen_rdt = {}
for k, r in rooms.items():
    check(RID.match(k) and r['rdts'][0] == k and set(r) <= ROOM_F, 'room %s: key / rdts / fields' % k)
    for x in r['rdts']:
        check(RID.match(x) and x not in seen_rdt, 'room %s: room file %s (also in %s)' % (k, x, seen_rdt.get(x)))
        seen_rdt[x] = k
    check(set(r['tags']) <= {'begin', 'end', 'box', 'exclude', 'segment'}, 'room %s: tags %s' % (k, r['tags']))
    req_ok(r.get('requires2', []), k)
    check(set(r.get('nop', {})) <= set(r['rdts']), 'room %s: nop of another room file' % k)
    check(all(cat.get(str(i), {}).get('kind', '').startswith('key/') for i in r.get('noItems', [])), 'room %s: noItems' % k)
for be in m['beginEndRooms']:
    check(be['start'] in rooms and be['end'] in rooms, 'beginEndRooms %s' % be)
check(rooms['1000'].get('noItems') == [104], "1000: the Hemostatic would start Rodrigo's scene in the pickup")
check('begin' in rooms['1000']['tags'] and 'end' in rooms['A1E0']['tags'], 'begin / end tags')
for a, b in (('1021', '1020'), ('1031', '1030'), ('5000', '5001'), ('5010', '5011'), ('7050', '7051')):
    check(seen_rdt.get(b) == a, 'the room files %s and %s are not one room (one place)' % (a, b))
for k, r in rooms.items():
    if 'twin' in r:   # Claire's and Chris's visit of one place: two rooms that name each other
        check(rooms.get(r['twin'], {}).get('twin') == k, 'room %s: twin %s' % (k, r['twin']))
check(rooms['7070'].get('twin') == 'A070', 'the generator room\'s twins')

ends = []
for k, r in rooms.items():
    ids = {}
    for x in r.get('doors', []):
        w = '%s:%s' % (k, x.get('id'))
        check(set(x) <= DOOR_F and isinstance(x.get('id'), int) and 0 <= x['id'] < 512, '%s: fields / id' % w)
        key = (x['id'], x.get('doorRando'))
        check(key not in ids or ids[key] == x['target'].split(':')[0], '%s: two doors with one id' % w)
        ids[key] = x['target'].split(':')[0]
        check(set(x.get('rdts', r['rdts'])) <= set(r['rdts']) and set(x.get('offsets', {})) <= set(x.get('rdts', r['rdts'])),
              '%s: rdts / offsets of a room file it is not in' % w)
        t, _, d = x['target'].partition(':')
        if check(t in rooms, '%s: target %s' % (w, x['target'])) and d:
            back = [y for y in rooms[t].get('doors', []) if y['id'] == int(d)]
            check(back and all(y['target'].split(':')[0] == k for y in back), '%s: %s does not lead back' % (w, x['target']))
        req_ok(x.get('requires2', []), w)
        check(x.get('kind') in (None, 'locked', 'unblock', 'blocked', 'noreturn'), '%s: kind' % w)
        if 'segment-end' in x.get('tags', []):
            ends.append((x['segmentOrder'], k, x['target'].split(':')[0], x.get('kind')))
    flags = {}
    for x in r.get('items', []):
        w = '%s item %s' % (k, x.get('itFlg', x.get('globalId')))
        check(set(x) <= ITEM_F, '%s: fields %s' % (w, sorted(set(x) - ITEM_F)))
        check(('itFlg' in x) != ('globalId' in x), '%s: one identity (itFlg, or a script item\'s globalId)' % w)
        check('itFlg' not in x or 0 <= x['itFlg'] < 512, '%s: it_flg above 511 (ItmSetCk masks 9 bits)' % w)
        check('globalId' not in x or x['globalId'] >= 1000, '%s: globalId below 1000' % w)
        check(str(x['type']) in cat, '%s: type %s not in the catalogue' % (w, x['type']))
        for rr in x.get('rdts', r['rdts']):
            ident = (rr, x.get('itFlg', 'g%s' % x.get('globalId')), x.get('doorRando'))
            check(ident not in flags, '%s: two slots with one identity in %s' % (w, rr))
            flags[ident] = 1
        check(set(x.get('rdts', r['rdts'])) <= set(r['rdts']), '%s: rdts' % w)
        req_ok(x.get('requires2', []), w)
    for e in r.get('exits', []):
        check(e['rdt'] in r['rdts'] and e.get('why') and ('at' in e) != ('trigger' in e), '%s: exit %s' % (k, e))
check(sorted(ends) == [(1, '6000', '7000', 'noreturn'), (2, '7060', '70A0', 'noreturn'), (3, '8080', 'A090', 'noreturn')],
      'the segment ends: %s' % sorted(ends))
# the dragonfly wing (audit A6): 4050's floor pickup is record 2, not its trigger's static record 0
w4050 = [x for x in rooms['4050']['items'] if x.get('itFlg') == 207]
check(len(w4050) == 1 and w4050[0]['record'] == 2, '4050 it_flg 207 is not bound to record 2')

if len(sys.argv) < 3:
    for f in fails:
        print('FAIL', f)
    print('%d rooms, %d doors, %d item slots, %d items in the catalogue: %s' % (
        len(rooms), sum(len(r.get('doors', [])) for r in rooms.values()), sum(len(r.get('items', [])) for r in rooms.values()),
        len(cat), 'FAIL' if fails else 'ok'))
    sys.exit(1 if fails else 0)

# ---------------------------------------------------------------- against the disc
iso = os.environ.get('RECVX_ISO')
if not iso or not os.path.exists(iso):
    print('RECVX_ISO not set: skipped')
    sys.exit(77)
import biorand_cvx_map as C
disc = C.load_disc(iso)
byplace = {}
for k, r in rooms.items():
    for x in r['rdts']:
        byplace.setdefault(x[:3], k)
OPS = C.OP
DOOR_OPS = {OPS['SetDoorCall'], OPS['RoomCaseNo'], OPS['RoomSoundCase']}
ITEM_OPS = {OPS['Sv'], OPS['CmpB'], OPS['PlItemCheck'], OPS['PlItemChangeM']}
nexit = nbind = 0


def offs(sc, spec, w, allowed):
    res = C.expand_spec(spec, sc)
    for o in res:
        check(sc['insns'].get(o) in allowed, '%s: 0x%X is no %s instruction' % (w, o, '/'.join(C.rdx.OP_NAMES[a] for a in allowed)))
    for v in spec:   # a range starts and ends on instructions
        if isinstance(v, str) and '-' in v:
            a, b = (C.lit(q) for q in v.split('-'))
            check(a in sc['insns'], '%s: range %s does not start on an instruction' % (w, v))
    return set(res)


for k, r in rooms.items():
    for rr in r['rdts']:
        check(rr in disc, '%s: no room file %s on the disc' % (k, rr))
    for x in r.get('doors', []):
        t = x['target'].split(':')[0]
        for rr in x.get('rdts', r['rdts']):
            sc = disc[rr]
            w = '%s:%d (%s) -> %s' % (k, x['id'], rr, x['target'])
            ex = C.exits_to(sc, t, byplace)
            # the door's trigger leads to its target, or to nowhere (made a door by the writer / a closed back side,
            # an event's trigger), or to where another door of this trigger goes (one trigger, a door with door rando
            # and another without): never to a room nothing names
            for i in C.door_ids(x):
                if i < 255 and i not in ex:
                    other = {byplace.get(C.place(s, ro), C.place(s, ro)) for _, s, ro, _ in sc['doors'].get(i, [])} | \
                            {byplace.get(C.place(s, ro), C.place(s, ro)) for _, s, ro, _, g in sc['calls'] if g == i}
                    named = {y['target'].split(':')[0] for y in r['doors'] if i in C.door_ids(y)}
                    check(not other - named - {k}, '%s: trigger %d leads to %s' % (w, i, sorted(other)))
            o = offs(sc, x.get('offsets', {}).get(rr, []), w, DOOR_OPS)
            calls = {c[0]: c for c in sc['calls']}
            for c in o & set(calls):   # (rooms without door rando are never rewritten)
                check('exclude' in r['tags'] or byplace.get(C.place(calls[c][1], calls[c][2])) == t
                      or calls[c][4] in C.door_ids(x), '%s: the script exit at 0x%X leads to %s and is no other story '
                      'state of the door (under its trigger)' % (w, c, C.place(calls[c][1], calls[c][2])))
            check(x.get('entranceId') is None or x['entranceId'] < sc['pos'] or not sc['pos'], '%s: entranceId %s' % (w, x.get('entranceId')))
        # entranceId: the other side's exits land there
        if ':' in x['target'] and x.get('entranceId') is not None and 'exclude' not in r['tags'] + rooms[t]['tags']:
            y = next((y for y in rooms[t].get('doors', []) if y['id'] == int(x['target'].split(':')[1])), None)
            pos = C.arrival(disc, rooms[t], y, byplace) if y else set()   # (no such door: the schema part says so)
            check(not pos or x['entranceId'] in pos, '%s:%d: entranceId %d, its other side %s leads to %s' % (
                k, x['id'], x['entranceId'], x['target'], sorted(pos)))
    # every exit of a door-randomized room's files is claimed
    for rr in r['rdts']:
        sc = disc[rr]
        trig, claimed = C.claimed(r, rr, sc)
        nop = r.get('nop', {}).get(rr, [])
        offs(sc, nop, '%s nop' % rr, set(sc['insns'].values()))
        kept_t = {e['trigger'] for e in r.get('exits', []) if e['rdt'] == rr and 'trigger' in e}
        kept_o = {C.lit(e['at']) for e in r.get('exits', []) if e['rdt'] == rr and 'at' in e}
        for e in r.get('exits', []):
            if e['rdt'] == rr and 'as' in e:
                a, _, d = e['as'].partition(':')
                check(any(y['id'] == int(d) for y in rooms.get(a, {}).get('doors', [])), '%s: exit as %s' % (rr, e['as']))
        if 'exclude' in r['tags']:
            continue
        for i, v in sc['doors'].items():
            nexit += 1
            check(i in trig or i in kept_t, '%s: trigger %d -> %s is claimed by nothing' % (
                rr, i, sorted({(C.place(s, ro), p) for _, s, ro, p in v})))
        for o, s, ro, p, g in sc['calls']:
            nexit += 1
            check(o in claimed or o in kept_o or C.ranges_hit(o, nop), '%s: the script exit at 0x%X -> %s pos %d is '
                  'claimed by nothing' % (rr, o, C.place(s, ro), p))
    # item slots: the flag and record the scripts bind
    for x in r.get('items', []):
        for rr in x.get('rdts', r['rdts']):
            sc = disc[rr]
            w = '%s item %s (%s, trigger %d)' % (k, x.get('itFlg', x.get('globalId')), rr, x['id'])
            nbind += 1
            offs(sc, x.get('offsets', {}).get(rr, []), w, ITEM_OPS)
            offs(sc, x.get('nop', {}).get(rr, []), w, set(sc['insns'].values()))
            if 'itFlg' in x:
                bound = {f for _, f in sc['pickups'].get(x['id'], ())}
                check(x['itFlg'] in bound if bound else x['itFlg'] in sc['itflags'],
                      '%s: it_flg %d, the scripts bind %s' % (w, x['itFlg'], sorted(bound) or 'none'))
            if 'record' in x:
                check(x['record'] < sc['nrec'], '%s: record %d of %d' % (w, x['record'], sc['nrec']))
                gives = sc['gives'].get(x['id'])
                check(not gives or x['record'] in gives, '%s: record %d, the pickup gives %s' % (w, x['record'], sorted(gives or ())))
            if 'model' in x:
                check((x['model'], x['itFlg']) in sc['pickups'].get(x['id'], ()), '%s: model %d' % (w, x['model']))

for f in fails:
    print('FAIL', f)
print('%d room files: %d exits of door-randomized rooms claimed, %d item bindings checked: %s' % (
    len(seen_rdt), nexit, nbind, 'FAIL' if fails else 'ok'))
sys.exit(1 if fails else 0)
