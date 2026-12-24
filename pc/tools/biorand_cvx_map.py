#!/usr/bin/env python3
"""pc/biorand/data/cvx_map.json, the native BioRand's Code: Veronica X map, from BioRand classic's
data/recv/rdt.json and RECV/ReCvItemIds.cs + ReCvItemHelper.cs (https://github.com/biorand/classic, master 1e6f5d7,
MIT, Copyright (c) 2022-2026 Ted John), checked against and completed from the player's own disc.

One-time converter: its output is reviewed and committed, and pc/tests/test_cvx_map.py checks the committed file
(the schema without a disc; every exit and item binding against the disc's rooms with RECVX_ISO). From the disc it
takes only facts (trigger, record and entry position indices, item flags, script instruction offsets); no bytes of
the disc go into the file. The schema is SCHEMA below (also the file's "about").

usage: biorand_cvx_map.py CLASSIC_DIR OUT.json [--iso ISO] [--report OUT.md] [--cache scan.pickle]
  CLASSIC_DIR: classic's IntelOrca.Biohazard.BioRand folder (data/recv/rdt.json, RECV/ReCvItemIds.cs, ReCvItemHelper.cs)

What it changes in classic's data (each change is a line of the report, which feeds the issue report to BioRand):
  - strict JSON (classic's file has a BOM, // comments and trailing commas);
  - one room per physical place (audit A3): a room's story cases (RM_xxx0/1/2) and Claire's/Chris's generator room
    (7070/A070) are one room whose "rdts" lists every room file of the place (the first is the room's key); doors
    and item slots are merged, each with the room files it is in;
  - doors: target "ROOM:door" (the other side, as staging's schema), classic's lock/noReturn as staging's kinds,
    doorRando categories as tags, the story segment ends tagged with their order, script offsets and nop ranges
    per room file, a door without a trigger id given the one the disc has;
  - every exit of every room file of a door-randomized room is claimed (audit A2): by a door (its trigger id, or
    its script call in the door's "offsets"), by a "nop" range, or by the room's "exits" list saying why it stays;
  - item slots keyed by their it_flg bit, found from the room scripts, and bound to the record the pickup trigger
    really gives (the script's binding, not the trigger's static prm0: audit A6, the dragonfly wing);
  - the item catalogue from ReCvItemIds.cs / ReCvItemHelper.cs, a key's kind (consumed or not) from the scripts.
"""
import json, os, pickle, re, struct, sys
from collections import defaultdict
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdx

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))

SCHEMA = """\
cvx_map.json, version 1: BioRand's map of Code: Veronica X for the native generator (pc/biorand). Classic staging's
schema (Map.cs, meta/re1/rdt.json) plus what CVX needs. Room ids are BioRand's SRRV (stage + 1 and room in hex, then
the case); the room file is RM_<stage><room in decimal><case>.RDX. Script offsets are instruction offsets in the
expanded room file, given per room file ("rdt"). A list "rdts" on a door or item names the room files it is in (absent:
all of the room's).
items: the catalogue by item id. name (ReCvItemIds); kind: weapon/<k>, ammo/<k>, gunpowder/bowgun, health/<k>, ink,
  document, special, none, key/consumable|reusable|removable (consumable: a room script takes it away when used);
  max (largest stack); ammo (a weapon's ammo items); size (inventory cells); group (key routing group); amount (copies
  of a key with door rando, ReCvItemHelper GetItemQuantity; the Eagle Plate needs 2 without); weapon (a key that is
  also a weapon); discard (a generic key of the lock randomizer, staging's discard keys: the door keys, chosen for the
  port as classic's CVX helper names none).
beginEndRooms: start and end room; doorRando filters (true: only with door rando, false: only without).
rooms.<key>: name; rdts (every room file of the place, the key first: story cases, and Claire's/Chris's generator
  room); tags (begin, end, box, exclude = not door-randomized, segment = holds a segment end); requires2; nop
  {rdt: [offset or "a-b"]} (script removed when doors are randomized); noItems [item id] (keys never placed in the
  room's slots: its script reacts at once to the item in the bag); doors; items; exits.
doors[]: id (the trigger; 255 and up: a door that is script exits only, classic's 255); altId (a second trigger);
  target "ROOM:door" (the other side), or "ROOM"; entranceId (the entry position of its own room where a player
  coming through it appears); kind (locked: locked from this side, unblock, blocked, noreturn); tags (segment-end,
  segment-entry); segmentOrder (1 the plane, 2 Claire to Chris, 3 to Antarctica: fixed story order); requires2
  (item(id), room(key)); condition (classic's ScdCondition, "!1:106": while ev_flg 106 is clear); randomize (false:
  never moved); doorRando (filter: a door only without door rando is not in that graph, and the door writer seals its
  exit when doors are randomized); offsets {rdt: [offset]} (the SetDoorCall, RoomCaseNo and RoomSoundCase the door
  writer rewrites). A door whose trigger is no exit on the disc is either made one by the door writer (classic's
  OverrideDoor) or the closed back side of a story transition (randomize or doorRando false).
items[]: itFlg (the slot's it_flg bit: its identity, staging's globalId), or globalId (classic's own number, 1000 and
  up, for an item a script gives without an it_flg); id (the pickup trigger; 252 and up: a script gives it); record
  (the item record the pickup gives, from the script's binding); model (the record ItmCk hides on pickup when that
  is another); type, amount (the vanilla item); offsets {rdt: [offset]} (Sv sb_id, CmpB, PlItemCheck, PlItemChangeM
  holding the item); nop; requires2; priority (low, fixed); doorRando.
exits[]: an exit no door owns, kept as it is: rdt; at (script offset) or trigger; target ("PLACE pos N"); as (the
  door whose target it takes, "ROOM:door"); why."""


# ---------------------------------------------------------------- ids
# slots classic lacks: Claire's side of one it has in Chris's copy of the room (the same it_flg: taking the vanilla item
# there made Chris's randomized one, maybe a key, count as taken)
ITEM_ADD = {'5040': [{'id': 8, 'globalId': 256, 'type': 15, 'amount': 6}]}


def rm(b):
    """BioRand's room id 'SRRV' -> the room file's 'SRRC' (RM_SRRC.RDX)"""
    return '%d%02d%s' % (int(b[0], 16) - 1, int(b[1:3], 16), b[3])


def bid(r):
    return '%X%02X%s' % (int(r[0]) + 1, int(r[1:3]), r[3])


def place(stage, room):
    return '%X%02X' % (stage + 1, room)


def lit(s):
    return int(s, 16) if isinstance(s, str) and s.startswith('0x') else int(s)


def load_loose_json(path):
    """classic's JSON: BOM, // comments (also after values) and trailing commas"""
    t = open(path, encoding='utf-8-sig').read()
    t = re.sub(r'("(?:[^"\\]|\\.)*")|//[^\n]*', lambda m: m.group(1) or '', t)
    t = re.sub(r',(\s*[}\]])', r'\1', t)
    return json.loads(t)


# ---------------------------------------------------------------- room scripts
OP = {n: i for i, n in enumerate(rdx.OP_NAMES) if n != 'dm0'}
CASE_OPS = (OP['RoomCaseNo'], OP['RoomSoundCase'])


def scan(room):
    """the facts of one expanded room file the map needs (pc/tests/test_cvx_map.py uses it too):
      insns     offset -> opcode of every script instruction (rdx.disasm's linear sweep)
      blocks    [(start, end, name)]: scd0, scd1, event N
      doors     trigger -> [(source, stage, room, pos)]: its static target when it is a door (type 0, source
                'static') and every EtcAtariSet2 that makes it one (source: the instruction's offset)
      calls     [(offset, stage, room, pos, guard)]: SetDoorCall, with the trigger of the "player at trigger N"
                check that encloses it (None: no such check, as in events and story exits)
      cases     [(offset, guard)]: RoomCaseNo / RoomSoundCase
      pickups   trigger -> {(record, it_flg)}: ItmCk / ItmSetCk (the record hidden and the flag set on pickup)
      gives     trigger -> {record}: what a pickup trigger gives (type 4 prm0, static and by EtcAtariSet2; not
                object slots, attr bit 1)
      itflags   every it_flg bit a script names; setflags: offset -> bit of each "Set it_flg N set"
      lost      items a script takes away (PlItemLost / PlItemLostEx); used: items it checks (UseItemCheck,
                PlItemCheck)
      trig      the trigger records (type, flg, attr, prm0..2); pos, nrec: the entry position and item record counts
      recid     each item record's id (its model)"""
    d = room.d
    seen = []
    rdx.disasm(room, seen)
    base, offs = room.script_header()
    starts = sorted(set(base + o for o in offs))
    names = {}
    for i, o in enumerate(offs):
        names.setdefault(base + o, 'scd0' if i == 0 else 'scd1' if i == 1 else 'event %d' % (i - 2))
    blocks = [(s, starts[k + 1] if k + 1 < len(starts) else len(d), names[s]) for k, s in enumerate(starts)]
    trig = room.records('triggers')
    out = {'insns': {}, 'blocks': blocks, 'doors': defaultdict(list), 'calls': [], 'cases': [],
           'pickups': defaultdict(set), 'gives': defaultdict(set), 'itflags': set(), 'setflags': {}, 'lost': set(), 'used': set(),
           'trig': [(t['type'], t['flg'], t['attr'], t['prm0'], t['prm1'], t['prm2']) for t in trig],
           'pos': room.cnt['pos'], 'nrec': room.cnt['itm'],
           'recid': [it['id'] for it in room.records('items')]}
    for i, t in enumerate(trig):
        if t['type'] == 0:
            out['doors'][i].append(('static', t['prm0'], t['prm1'], t['prm2']))
        if t['type'] == 4 and not t['attr'] & 2:
            out['gives'][i].add(t['prm0'])
    bi = 0
    stack = []   # open IfelCk / ElseCk blocks: [end offset, guard trigger or None]
    for o in seen:
        while bi + 1 < len(blocks) and o >= blocks[bi + 1][0]:
            bi += 1
            stack = []
        while stack and stack[-1][0] <= o:
            stack.pop()
        op = d[o]
        out['insns'][o] = op
        guard = next((g for _, g in reversed(stack) if g is not None), None)
        if op == OP['IfelCk']:
            stack.append([o + d[o + 1] + 1, None])
        elif op == OP['ElseCk']:
            if stack:
                stack.pop()
            stack.append([o + d[o + 1], None])
        elif op == OP['Endif'] and stack:
            stack.pop()
        elif op == OP['Ck'] and d[o + 1] == 10 and d[o + 2] == 23 and d[o + 5] == 0 and stack:
            stack[-1][1] = d[o + 4]
        elif op in (OP['Ck'], OP['Set']) and d[o + 1] == 7:
            f = struct.unpack_from('<H', d, o + 2)[0] & 0x3FF
            out['itflags'].add(f)
            if op == OP['Set'] and d[o + 5] == 0:
                out['setflags'][o] = f
        elif op == OP['SetDoorCall']:
            out['calls'].append((o, d[o + 4], d[o + 5], d[o + 6], guard))
        elif op in CASE_OPS:
            out['cases'].append((o, guard))
        elif op == OP['EtcAtariSet2']:
            if d[o + 8] == 0:
                out['doors'][d[o + 1]].append((o, d[o + 4], d[o + 5], d[o + 6]))
            elif d[o + 8] == 4 and not struct.unpack_from('<H', d, o + 2)[0] & 2:
                out['gives'][d[o + 1]].add(d[o + 4])
        elif op in (OP['ItmCk'], OP['ItmSetCk']):
            f = struct.unpack_from('<H', d, o + 2)[0] & (0x3FF if op == OP['ItmCk'] else 0x1FF)
            out['pickups'][d[o + 4]].add((d[o + 1], f))
            out['itflags'].add(f)
        elif op in (OP['PlItemLost'], OP['PlItemLostEx']):
            out['lost'].add(d[o + 1])
        elif op in (OP['UseItemCheck'], OP['PlItemCheck']):
            out['used'].add(d[o + 1])
    out['doors'] = dict(out['doors'])
    out['pickups'] = dict(out['pickups'])
    out['gives'] = dict(out['gives'])
    return out


def block_of(sc, o):
    return next(b for b in sc['blocks'] if b[0] <= o < b[1])


def load_disc(iso=None, cache=None):
    """every room file of the disc, scanned: BioRand id -> scan()"""
    if cache and os.path.exists(cache):
        return pickle.load(open(cache, 'rb'))

    class A:
        pass
    A.iso = iso
    afs = rdx.open_disc(A)
    res = {bid(nm[3:7]): scan(rdx.Room(rdx.expand(afs.get(i)), nm)) for i, nm in enumerate(rdx.room_names())}
    if cache:
        pickle.dump(res, open(cache, 'wb'))
    return res


def hexs(spec):
    """classic's offsets (numbers or "0x.." strings) as "0x.." strings"""
    return ['0x%X' % v if isinstance(v, int) else v for v in spec]


def ranges_hit(o, spec):
    for v in spec:
        if isinstance(v, str) and '-' in v:
            a, b = (lit(x) for x in v.split('-'))
            if a <= o <= b:
                return True
        elif lit(v) == o:
            return True
    return False


def expand_spec(spec, sc):
    """offsets / nop list (numbers, "0x..", "0xA-0xB") -> the instruction offsets it names"""
    res = []
    for v in spec:
        if isinstance(v, str) and '-' in v:
            a, b = (lit(x) for x in v.split('-'))
            res += [o for o in sorted(sc['insns']) if a <= o <= b]
        else:
            res.append(lit(v))
    return res


# ---------------------------------------------------------------- places
# Story cases of one place (plan A3). The first is the room's key: classic's door-randomized one. Room files classic
# does not know (20C1, 20C2, 4010, 5012, 8030, A091, A1E1, A1E2) join theirs.
GROUPS = [
    ['1021', '1020'], ['1031', '1030'], ['2000', '2001', '2002'], ['2020', '2021'], ['20C0', '20C1', '20C2'],
    ['3010', '3011'], ['3030', '3031'], ['4011', '4010'], ['4090', '4091'], ['5000', '5001'],
    ['5010', '5011', '5012'], ['6000', '6001'], ['7050', '7051'], ['8031', '8030'],
    ['8070', '8071'], ['8080', '8081'], ['8120', '8121'], ['8130', '8131'], ['8160', '8161'], ['8170', '8171'],
    ['9000', '9001'], ['A090', 'A091'], ['A1E0', 'A1E1', 'A1E2'], ['A200', 'A201'],
]
# Claire's and Chris's visit of the same place (plan A3 wanted one room): their room files number their triggers
# independently (7070's trigger 0 leads to 7060, A070's to A060), so one room would give one id two doors. They stay
# two rooms that name each other ("twin"): door rando must not give one room doors into both.
TWINS = {'7070': 'A070', 'A070': '7070'}
SEGMENT_ENDS = {('6000', 255): 1, ('7060', 255): 2, ('8080', 0): 3}   # plane, Claire -> Chris, to Antarctica
KINDS = {'side': 'locked', 'unblock': 'unblock', 'always': 'blocked'}

# ---- corrections decided by hand (each one is printed to the report with its reason)
# exits that stay: (rdt, offset or 'trigger N') -> why
EXCURSION = ('a story excursion, not a door: trigger 5 of 40C0 (once it_flg 24 is set, while ev_flg 219 is clear) '
             'shows an event in 40E0, whose events 0, 1, 4 and 11 return to 40C0 position 3')
CUTSCENE_7060 = ('a story transition, not a door: the cutscene of 7060 event 18 ends in 7040 (rm_flg 2), and 7040 '
                 'event 24 returns to 7060 (rm_flg 3); the door writer must keep both rooms of it together')
EXITS_KEEP = {
    ('20E0', 0x52D00): {'as': '5050:0', 'why': 'the end of the submarine trip (event 20): the player gets out at the '
                        'airport\'s submarine dock as through the airport submarine\'s door 0, whose target it takes'},
    ('40C0', 0x1AB426): EXCURSION, ('40C0', 0x1AB452): EXCURSION,
    ('40E0', 0x1B2252): EXCURSION, ('40E0', 0x1B2288): EXCURSION, ('40E0', 0x1B25EE): EXCURSION,
    ('40E0', 0x1B27B6): EXCURSION,
    ('7040', 0x1AAA5E): CUTSCENE_7060, ('7060', 0x1E6A84): CUTSCENE_7060,
    ('6001', 0x1BE0D8): 'a story exit of the plane\'s case-1 file (event 0) to 4020; the plane is a segment end whose '
                        'doors are never moved (randomize false)',
    ('6001', 0x1BF248): 'a story exit of the plane\'s case-1 file (event 23) to 4020; the plane is a segment end whose '
                        'doors are never moved (randomize false)',
    ('7080', 0x1BEF0C): 'event 19 (a pad check while the player is on floor 4) leads to Chris\'s A0B0: not a door of '
                        'Claire\'s file; kept',
}
# classic's door (rdt, id, target) changed: {field: value (None: removed), 'why': ...}
DOOR_FIX = {
    ('7060', 1, '7051'): {'doorRando': None, 'why': 'classic kept it out of door rando because 7051 was an excluded '
                          'room; 7050 and 7051 are one room now, so it is an ordinary door (its exit stayed vanilla: '
                          'audit A2)'},
    ('40A0', None, '4100'): {'id': 3, 'target': '4120', 'why': 'no exit of 40A0 leads to 4100: its trigger 3 and the '
                             'script exits of events 5, 27 and 28 lead to 4120 (positions 3 and 1)'},
}


# ---- doors and their exits (the test uses these too)
def exits_to(sc, tk, byplace):
    """the triggers of a room file that lead to room tk: doors (type 0, or made one by a script) and triggers whose
    "player at trigger N" check guards a script exit to it (scripted doors); None: an unguarded script exit"""
    res = {i for i, v in sc['doors'].items() if any(byplace.get(place(s, ro)) == tk for _, s, ro, _ in v)}
    return res | {g for _, s, ro, _, g in sc['calls'] if byplace.get(place(s, ro)) == tk}


def script_id(room):
    """the id of a new door that is a script exit only: 255 as classic, then 256, 257, ... (unique in its room)"""
    used = {x['id'] for x in room['doors']}
    return next(i for i in range(255, 512) if i not in used)


def door_ids(x):
    return {x['id']} | ({x['altId']} if x.get('altId') is not None else set())


def arrival(disc, room, x, byplace):
    """the entry positions of its target room that door x's triggers and script exits lead to"""
    tk = x['target'].split(':')[0]
    pos = set()
    for r in x.get('rdts', room['rdts']):
        sc = disc[r]
        offs = set(expand_spec(x.get('offsets', {}).get(r, []), sc))
        for i in door_ids(x):
            pos |= {p for _, s, ro, p in sc['doors'].get(i, []) if byplace.get(place(s, ro)) == tk}
        pos |= {p for o, s, ro, p, g in sc['calls'] if byplace.get(place(s, ro)) == tk and (g in door_ids(x) or o in offs)}
    return pos


def claimed(room, r, sc):
    """the triggers and script instructions the room's doors claim in its room file r"""
    trig, offs = set(), set()
    for x in room.get('doors', []):
        if r in x.get('rdts', room['rdts']):
            trig |= door_ids(x)
            offs |= set(expand_spec(x.get('offsets', {}).get(r, []), sc))
    return trig, offs


# ---------------------------------------------------------------- the catalogue
WEAPON_KIND = {   # item -> the kind's second part (staging: weapon/<k>, ammo/<k> share it)
    'Handgun': 'handgun', 'HandgunGlock17': 'glock17', 'CustomHandgun': 'customhandgun',
    'EnhancedHandgun': 'enhancedhandgun', 'M93RPart': 'm93rpart', 'DuraluminCaseM93RParts': 'm93rpart',
    'RocketLauncher': 'rocketlauncher', 'AssaultRifle': 'assaultrifle', 'SniperRifle': 'sniperrifle',
    'Shotgun': 'shotgun', 'GrenadeLauncher': 'grenadelauncher', 'BowGun': 'bowgun', 'CombatKnife': 'knife',
    'LinearLauncher': 'linearlauncher', 'Magnum': 'magnum', 'GoldLugers': 'goldlugers', 'SubMachineGun': 'smg',
    'M1P': 'm1p',
}
AMMO_KIND = {'MagnumBulletsInsideCase': 'magnum', 'DuraluminCaseMagnumRounds': 'magnum', 'MGunBullets': 'smg',
             'CalicoBullets': 'm1p'}   # ammo GetAmmoTypeForWeapon does not list
HEALTH_KIND = {'FAidSpray': 'fas', 'GreenHerb': 'g', 'RedHerb': 'r', 'BlueHerb': 'b', 'MixedHerb2Green': 'gg',
               'MixedHerbRedGreen': 'gr', 'MixedHerbBlueGreen': 'gb', 'MixedHerb2GreenBlue': 'ggb',
               'MixedHerb3Green': 'ggg', 'MixedHerbGreenBlueRed': 'grb'}


def cs_switch(body):
    """name -> value of a C# switch over ReCvItemIds ("case X: case Y: return V;" or "X => V,")"""
    arms = re.findall(r'ReCvItemIds\.(\w+) => ([^,\n]+),', body)
    if arms:
        res = {}
        for n, v in arms:
            res.setdefault(n, v.strip())   # (GetItemQuantity: the first arm is the door-rando one)
        return res
    res, pend = {}, []
    for tok in re.finditer(r'case ReCvItemIds\.(\w+):|return ([^;]+);', body):
        if tok.group(1):
            pend.append(tok.group(1))
        else:
            for n in pend:
                res[n] = tok.group(2).strip()
            pend = []
    return res


def method(src, name):
    i = src.index(' ' + name + '(')
    j = src.index('\n        }\n', i)
    return src[i:j]


# the generic keys a randomized lock may take (staging's "discard" items; classic's CVX helper names none): the keys
# that open plain doors in the game. Not the Airport Key (its slot is fixed), the Crane Key (no door), the Machine Room
# Key (no slot in the map), the cards, plates and puzzle objects, nor the unused Crest Keys (no inventory icon).
DISCARD = {'SilverKey', 'GoldKey', 'KeyWithTag', 'PadlockKey', 'MiningRoomKey', 'SterileRoomKey', 'TurnTableKey', 'ChemStorageKey'}


def catalogue(cdir, disc):
    ids_src = open(os.path.join(cdir, 'RECV', 'ReCvItemIds.cs'), encoding='utf-8-sig').read()
    helper = open(os.path.join(cdir, 'RECV', 'ReCvItemHelper.cs'), encoding='utf-8-sig').read()
    ids = {}
    for nm, v in re.findall(r'public const byte (\w+) = 0x([0-9A-Fa-f]+);', ids_src):
        ids.setdefault(int(v, 16), nm)
    num = {v: k for k, v in ids.items()}
    attrs = cs_switch(method(helper, 'GetItemAttributes'))
    maxes = cs_switch(method(helper, 'GetMaxAmmoForAmmoType'))
    sizes = cs_switch(method(helper, 'GetItemSize'))
    ammo = cs_switch(method(helper, 'GetAmmoTypeForWeapon'))
    amounts = cs_switch(method(helper, 'GetItemQuantity'))   # the first arm: with door rando
    ammo_of = {}
    for w, v in ammo.items():
        for a in re.findall(r'ReCvItemIds\.(\w+)', v):
            ammo_of.setdefault(a, WEAPON_KIND[w])
    # consumed: a room that uses the key (UseItemCheck / PlItemCheck) takes it away (PlItemLost), or no script checks
    # it and one takes it away (its use is the game's code); 1090's metal detector checks are no use; the Lighter, the start kit's key (ReCvItemHelper
    # GetInitialKeyItems), stays: only the intro takes away the vanilla one
    used, lost, both = set(), set(), set()
    for k, sc in disc.items():
        if k == '1090':   # its metal detector checks what the player carries: no use
            sc = dict(sc, used=set())
        used |= sc['used']
        lost |= sc['lost']
        both |= sc['used'] & sc['lost']
    lost = (both | (lost - used)) - {num['Lighter']}
    items = {}
    for i in sorted(ids):
        nm = ids[i]
        if i == 0 or i >= 0xFF:
            continue
        a = attrs.get(nm, '0')
        e = {'name': nm}
        if 'Weapon' in a and 'Key' not in a:
            e['kind'] = 'weapon/' + WEAPON_KIND[nm]
            if nm in ammo:
                e['ammo'] = [num[x] for x in re.findall(r'ReCvItemIds\.(\w+)', ammo[nm])]
        elif 'Ammo' in a:
            e['kind'] = 'ammo/' + ammo_of.get(nm, AMMO_KIND.get(nm, nm.lower()))
        elif 'Gunpowder' in a:
            e['kind'] = 'gunpowder/bowgun'
        elif 'Heal' in a:
            e['kind'] = 'health/' + HEALTH_KIND[nm]
        elif 'InkRibbon' in a:
            e['kind'] = 'ink'
        elif 'Document' in a:
            e['kind'] = 'document'
        elif 'Special' in a:
            e['kind'] = 'special'
        elif 'Key' in a:
            # the Eagle Plate is used and taken back (Removable, requirement 4); a key a room script takes away
            # (PlItemLost) is used up, else it stays in the inventory (reusable)
            e['kind'] = 'key/removable' if nm == 'EaglePlate' else 'key/consumable' if i in lost else 'key/reusable'
            e['group'] = 1
            if 'Weapon' in a:
                e['weapon'] = True
            if nm in DISCARD:
                e['discard'] = True
        else:
            e['kind'] = 'none'   # no attribute in ReCvItemHelper: unused ids, files, the case variants
        mx = maxes.get(nm)
        if mx and mx != '0':
            e['max'] = int(mx)
        if nm == 'M1P':   # (staging knows neither its load nor its ammo: a starting pair came with 0%)
            e['ammo'] = [num['CalicoBullets']]
        # classic caps these at 255; the game's full load (getbulletmax, Normal) is more, so 100% would show 63% (user)
        e['max'] = {'AssaultRifle': 300, 'SubMachineGun': 400, 'MGunBullets': 600, 'M1P': 100}.get(nm, e.get('max'))
        if e['max'] is None:
            del e['max']
        if sizes.get(nm) == '2':
            e['size'] = 2
        if nm in amounts and amounts[nm] != '1':
            e['amount'] = int(amounts[nm])
        items[str(i)] = e
    return items, ids


# ---------------------------------------------------------------- the conversion
def labels():
    src = open(os.path.join(REPO, 'pc', 'src', 'host', 'teleport.c')).read()
    return {(int(s), int(r)): n for s, r, n in re.findall(r'\{ (\d+), (\d+), "([^"]+)" \}', src)}


class Conv:
    def __init__(self, classic, disc):
        self.c = classic['rooms']
        self.disc = disc
        self.rep = []
        self.key = {}
        for g in GROUPS:
            for r in g:
                self.key[r] = g[0]
        for r in self.c:
            self.key.setdefault(r, r)
        self.byplace = {}   # place (stage+room, no case) -> room key
        for r, k in sorted(self.key.items()):
            self.byplace.setdefault(r[:3], k)
        for g in GROUPS:
            for r in g:
                self.byplace[r[:3]] = g[0]
        self.rooms = {}

    def note(self, kind, where, what):
        self.rep.append((kind, where, what))

    def tkey(self, target):
        """classic's target room -> room key (a case of a place is the place's room)"""
        return self.key.get(target) or self.byplace.get(target[:3]) or target

    def rdts(self, k):
        g = next((g for g in GROUPS if g[0] == k), [k])
        return [r for r in g if r in self.disc]

    # ---- rooms
    def build(self):
        names = labels()
        for k in sorted(set(self.key.values())):
            rdts = self.rdts(k)
            cl = [r for r in rdts if r in self.c]
            if len(rdts) > 1:
                self.note('place', k, 'one room for the room files %s (classic: %s)' % (
                    ', '.join(rdts), ', '.join('%s%s' % (r, ' excluded' if self.cat(r) == 'exclude' else '')
                                             for r in cl) or 'none'))
            room = {'name': names.get((int(k[0], 16) - 1, int(k[1:3], 16)), ''), 'rdts': rdts}
            if k in TWINS:
                room['twin'] = TWINS[k]
            cats = [self.cat(r) for r in cl]
            tags = set(x for x in cats if x and x != 'exclude')
            if cats and all(x == 'exclude' for x in cats):
                tags.add('exclude')
            if k == '1000':
                tags.add('begin')
            if k == 'A1E0':
                tags.add('end')
            room['tags'] = sorted(tags)
            req = []
            for r in cl:
                req += ['item(%d)' % x for x in self.c[r].get('requires', [])]
                req += ['room(%s)' % self.tkey(x) for x in self.c[r].get('requiresRoom', [])]
            if req:
                room['requires2'] = sorted(set(req))
            nop = {}
            for r in cl:
                for s in self.c[r].get('doorRando', []):
                    if s.get('nop'):
                        nop.setdefault(r, []).extend(s['nop'])
            if nop:
                room['nop'] = nop
            room['doors'] = []
            room['items'] = []
            room['exits'] = []
            self.rooms[k] = room
        for k, room in self.rooms.items():
            for r in [r for r in room['rdts'] if r in self.c]:
                for x in self.c[r].get('doors', []):
                    self.door(k, r, x)
                for x in self.c[r].get('items', []) + ITEM_ADD.get(r, []):
                    self.item(k, r, x)
        self.door_rdts()
        self.cover_exits()
        self.other_sides()
        return self.rooms

    def cat(self, r):
        for s in self.c.get(r, {}).get('doorRando', []):
            c = s.get('category') or s.get('type')
            if c:
                if 'type' in s:
                    self.note('typo', r, 'doorRando "type": "%s" read as "category" (classic reads only category, so '
                              'the room was not excluded; audit A5)' % c)
                return c
        return None

    # ---- doors
    def door(self, k, r, x):
        sc = self.disc[r]
        room = self.rooms[k]
        tk = self.tkey(x['target'])
        did = x.get('id')
        offsets = hexs(x.get('offsets', []))
        if did is None:
            cand = sorted(i for i in exits_to(sc, tk, self.byplace) if i is not None)
            calls = [o for o, s, ro, p, g in sc['calls'] if self.byplace.get(place(s, ro)) == tk and g is None]
            if offsets:
                did = 255
                self.note('door', '%s->%s' % (r, x['target']), 'no id: 255 (a script exit, its offsets)')
            elif len(cand) == 1:
                did = cand[0]
                self.note('door', '%s->%s' % (r, x['target']), 'no id: trigger %d (the room file\'s door to it)' % did)
            elif calls and not cand:
                did = 255
                offsets = ['0x%X' % o for o in calls]
                self.note('door', '%s->%s' % (r, x['target']), 'no id: 255 with the script exits %s' % offsets)
            elif (r, did, x['target']) not in DOOR_FIX:
                self.note('ERROR', r, 'door to %s without id, triggers %s' % (x['target'], cand))
        e = {'id': did}
        if x.get('altId') is not None:
            e['altId'] = x['altId']
        e['target'] = tk
        if tk != x['target']:
            self.note('target', '%s:%s' % (r, did), 'target %s is a room file of the room %s' % (x['target'], tk))
        if x.get('entranceId') is not None:
            e['entranceId'] = x['entranceId']
        kind = 'noreturn' if x.get('noReturn') else KINDS.get(x.get('lock'))
        if kind:
            e['kind'] = kind
        tags = []
        so = SEGMENT_ENDS.get((r, did))
        if so and x.get('doorRando', True) is not False:
            tags.append('segment-end')
            e['segmentOrder'] = so
        if x.get('isBridgeEntry'):
            tags.append('segment-entry')
        if tags:
            e['tags'] = tags
        req = ['item(%d)' % i for i in x.get('requires', [])] + ['room(%s)' % self.tkey(q) for q in x.get('requiresRoom', [])]
        if req:
            e['requires2'] = req
        for f in ('condition', 'randomize', 'doorRando'):
            if f in x:
                e[f] = x[f]
        if offsets:
            e['offsets'] = {r: offsets}
        e['_from'] = [r]
        fix = DOOR_FIX.get((r, did, x['target']))
        if fix:
            for f, v in fix.items():
                if f != 'why':
                    if v is None:
                        e.pop(f, None)
                    else:
                        e[f] = v
            self.note('door', '%s:%s->%s' % (r, did, x['target']), '%s: %s' % (
                ', '.join('%s %s' % (f, json.dumps(v)) for f, v in fix.items() if f != 'why'), fix['why']))
        # the same door from another case of the place: one door
        for o in room['doors']:
            if all(o.get(f) == e.get(f) for f in ('id', 'altId', 'target', 'entranceId', 'kind', 'requires2',
                                                   'condition', 'randomize', 'doorRando')):
                for rr, v in e.get('offsets', {}).items():
                    o.setdefault('offsets', {})[rr] = v
                o['_from'].append(r)
                return
        room['doors'].append(e)

    def door_rdts(self):
        """a door is in the room files where its trigger leads to its target (or that hold its offsets)"""
        for k, room in self.rooms.items():
            for x in room['doors']:
                if x.get('offsets') and x['id'] is not None and x['id'] < 255 and not any(
                        door_ids(x) & exits_to(self.disc[r], x['target'], self.byplace) for r in room['rdts']):
                    # its offsets are its exits (an event the trigger starts, mostly): the id stays, unless one free
                    # trigger is a door to the target, or the id's trigger is a door to elsewhere (two doors, one id)
                    r = x['_from'][0]
                    used = set().union(*[door_ids(y) for y in room['doors'] if y is not x])
                    free = sorted(i for i in exits_to(self.disc[r], x['target'], self.byplace) if i is not None and i not in used)
                    elsewhere = sorted({place(s2, ro) for rr in room['rdts'] for _, s2, ro, _ in self.disc[rr]['doors'].get(x['id'], [])})
                    old = x['id']
                    if len(free) == 1:
                        x['id'] = free[0]
                        self.note('id', '%s:%d->%s' % (r, old, x['target']), 'classic\'s trigger %d is no exit to %s; '
                                  'trigger %d is: id %d' % (old, x['target'], x['id'], x['id']))
                    elif elsewhere:
                        x['id'] = script_id(room)
                        self.note('id', '%s:%d->%s' % (r, old, x['target']), 'classic\'s trigger %d is a door to %s, its '
                                  'offsets lead to %s: a script door, id %d' % (old, elsewhere, x['target'], x['id']))
                if x['id'] == 255 and sum(1 for y in room['doors'] if y['id'] == 255) > 1 and room['doors'].index(x) != \
                        next(i for i, y in enumerate(room['doors']) if y['id'] == 255):
                    x['id'] = script_id(room)
                    self.note('id', '%s:255->%s' % (k, x['target']), 'a second script door with id 255: id %d' % x['id'])
                ins = set(x.get('offsets', {}))
                ids = door_ids(x) if x['id'] < 255 else {None}   # 255 and up: unguarded script exits
                ins |= {r for r in room['rdts'] if ids & exits_to(self.disc[r], x['target'], self.byplace)}
                if not ins:
                    ins = set(x['_from'])
                    r = x['_from'][0]
                    sc = self.disc[r]
                    cand = sorted(i for i in exits_to(sc, x['target'], self.byplace) if i is not None)
                    calls = [o for o, s, ro, p, g in sc['calls'] if g is None and self.byplace.get(place(s, ro)) == x['target']]
                    where = '%s:%s->%s' % (r, x['id'], x['target'])
                    used = set().union(*[door_ids(y) for y in room['doors'] if y is not x and y['target'] == x['target']])
                    free = [i for i in cand if i not in used]
                    own = sorted({place(s2, ro) for _, s2, ro, _ in sc['doors'].get(x['id'], [])}) if x['id'] is not None else []
                    if len(free) == 1:
                        self.note('id', where, 'classic\'s trigger %s is no exit to %s; trigger %d is: id %d' % (
                            x['id'], x['target'], free[0], free[0]))
                        x['id'] = free[0]
                        ins = {r for r in room['rdts'] if door_ids(x) & exits_to(self.disc[r], x['target'], self.byplace)}
                    elif calls and not cand:
                        x['id'] = script_id(room)
                        x['offsets'] = {r: ['0x%X' % o for o in calls]}
                        self.note('id', where, 'no trigger leads to %s, the script exits %s do: a script door, id %d' % (
                            x['target'], x['offsets'][r], x['id']))
                    elif len(own) == 1 and self.byplace.get(own[0]) in self.rooms and not cand:
                        self.note('target', where, 'classic\'s target %s: trigger %d leads to %s' % (
                            x['target'], x['id'], self.byplace[own[0]]))
                        x['target'] = self.byplace[own[0]]
                        ins = {r for r in room['rdts'] if door_ids(x) & exits_to(self.disc[r], x['target'], self.byplace)}
                    elif cand:
                        self.note('ERROR', k, 'door %s -> %s: no exit there; the room file\'s exits to it are triggers %s' % (
                            x['id'], x['target'], cand))
                    elif x.get('randomize') is False or x.get('kind') == 'blocked' or x.get('doorRando') is False:
                        self.note('virtual', where, 'no exit in the room files: the back side of a story transition '
                                  '(randomize false / blocked / only without door rando), kept as classic has it')
                    elif x['id'] != 255 and x['id'] < len(sc['trig']):
                        self.note('made', where, 'trigger %d (type %d) is no exit on the disc: the door writer makes it '
                                  'one (classic\'s OverrideDoor)' % (x['id'], sc['trig'][x['id']][0]))
                    else:
                        self.note('ERROR', k, 'door %s -> %s is a door in none of %s' % (x['id'], x['target'], room['rdts']))
                for r in x['_from']:
                    if r not in ins:
                        self.note('door', '%s:%s->%s' % (r, x['id'], x['target']), 'classic has it in %s, but only %s '
                                  'have it' % (r, ', '.join(sorted(ins))))
                if sorted(ins) != sorted(room['rdts']):
                    x['rdts'] = [r for r in room['rdts'] if r in ins]

    def other_sides(self):
        """target "ROOM:door": the door of the target room at which this door's exit puts the player (the one whose
        entranceId is the position this door's trigger / script exit leads to)"""
        for k, room in self.rooms.items():
            for x in room['doors']:
                npos = min(self.disc[r]['pos'] for r in x.get('rdts', room['rdts']))
                if x.get('entranceId') is not None and npos and x['entranceId'] >= npos:
                    self.note('entrance', '%s:%s' % (k, x['id']), 'entranceId %d is no position of the room (%d): removed'
                              % (x['entranceId'], npos))
                    del x['entranceId']
                if ':' in x['target']:
                    continue
                t = x['target']
                if t not in self.rooms:
                    self.note('ERROR', k, 'door %s: target %s is no room' % (x['id'], t))
                    continue
                pos = arrival(self.disc, room, x, self.byplace)
                allback = [y for y in self.rooms[t]['doors'] if y['target'].split(':')[0] == k]
                ids = sorted({y['id'] for y in allback if y.get('entranceId') in pos})
                strict = 'exclude' not in room['tags'] and 'exclude' not in self.rooms[t]['tags']
                if len(ids) == 1:
                    x['target'] = '%s:%d' % (t, ids[0])
                elif len(allback) == 1 and allback[0].get('entranceId') is None and len(pos) == 1:
                    y = allback[0]
                    y['entranceId'] = next(iter(pos))
                    x['target'] = '%s:%d' % (t, y['id'])
                    self.note('door', '%s:%s' % (t, y['id']), 'no entranceId: %d (where %s:%s leads)' % (y['entranceId'], k, x['id']))
                elif len(allback) == 1 and not pos and (x.get('randomize') is False or x.get('doorRando') is False):
                    x['target'] = '%s:%d' % (t, allback[0]['id'])   # (a story transition's back side: no exit)
                elif len(allback) == 1 and len(pos) == 1 and allback[0]['id'] is not None:
                    y = allback[0]
                    self.note('entrance', '%s:%s' % (t, y['id']), 'entranceId %s, but %s:%s (its only door back) leads to '
                              'position %d: entranceId %d' % (y.get('entranceId'), k, x['id'], next(iter(pos)), next(iter(pos))))
                    y['entranceId'] = next(iter(pos))
                    x['target'] = '%s:%d' % (t, y['id'])
                elif allback:
                    what = 'door %s -> %s leads to position %s; doors back (id, entranceId): %s' % (
                        x['id'], t, sorted(pos), [(y['id'], y.get('entranceId')) for y in allback])
                    if strict:
                        self.note('ERROR', k, what)
                    elif len({y['id'] for y in allback}) == 1 and allback[0]['id'] is not None:
                        x['target'] = '%s:%d' % (t, allback[0]['id'])
                        self.note('entrance', k, what + ' (a room without door rando: the only door back taken)')
                    else:
                        self.note('entrance', k, what + ' (a room without door rando: left without a door)')

    # ---- exits
    def cover_exits(self):
        """every exit of every room file of a door-randomized room: a door's trigger, a door's offsets, a nop range or
        the room's exits list; door blocks and story exits are given to the door they belong to"""
        for k, room in self.rooms.items():
            if 'exclude' in room['tags']:
                continue
            for r in room['rdts']:
                sc = self.disc[r]
                nop = room.get('nop', {}).get(r, [])
                for i, v in sorted(sc['doors'].items()):
                    trig, offs = claimed(room, r, sc)
                    if i in trig:
                        continue
                    tg = sorted({(place(s, ro), p) for _, s, ro, p in v})
                    why = EXITS_KEEP.get((r, 'trigger %d' % i))
                    if not why and all(t == ('100', 0) for t in tg):
                        why = 'trigger %d is a door to stage 0 room 0 position 0: all zero, an unused trigger (%s)' % (
                            i, 'off at load' if not sc['trig'][i][1] & 1 else 'on at load, no script uses it')
                    if not why and all(self.byplace.get(t) == k for t, _ in tg):
                        why = 'trigger %d leads into its own room (a story reload)' % i
                    if why:
                        room['exits'].append({'rdt': r, 'trigger': i, 'target': ' '.join('%s pos %d' % t for t in tg), 'why': why})
                        self.note('exit', '%s trigger %d' % (r, i), 'kept: ' + why)
                        continue
                    t, p = tg[0]
                    tk = self.byplace.get(t)
                    back = [y for y in self.rooms.get(tk, {}).get('doors', []) if y['target'].split(':')[0] == k
                            and y.get('entranceId') == p] if len(tg) == 1 and tk else []
                    if len(back) == 1:
                        y = back[0]
                        here = arrival(self.disc, self.rooms[tk], y, self.byplace)
                        ins = [rr for rr in room['rdts'] if i in exits_to(self.disc[rr], tk, self.byplace)]
                        twin = [x for x in room['doors'] if x['target'].split(':')[0] == tk and x.get('altId') is None
                                and set(x.get('rdts', room['rdts'])) == set(ins)
                                and p in arrival(self.disc, room, x, self.byplace)]
                        if len(twin) == 1:
                            twin[0]['altId'] = i
                            self.note('door', '%s:%d' % (r, i), 'trigger %d -> %s pos %d leads where door %d does: its altId'
                                      % (i, t, p, twin[0]['id']))
                            continue
                        e = {'id': i, 'target': '%s:%d' % (tk, y['id'])}
                        if len(here) == 1:
                            e['entranceId'] = next(iter(here))
                        if len(ins) != len(room['rdts']):
                            e['rdts'] = ins
                        room['doors'].append(e)
                        if not y['target'].count(':'):
                            y['target'] += ':%d' % i
                        self.note('door', '%s:%d' % (r, i), 'trigger %d -> %s pos %d is the other side of %s:%d, '
                                  'which classic has: added %s' % (i, t, p, tk, y['id'], json.dumps(e)))
                        continue
                    self.note('EXIT', r, 'trigger %d -> %s is claimed by no door' % (i, tg))
                for o, s, ro, p, g in sc['calls']:
                    trig, offs = claimed(room, r, sc)
                    if o in offs or ranges_hit(o, nop):
                        continue
                    tk = self.byplace.get(place(s, ro))
                    why = EXITS_KEEP.get((r, o))
                    alias = None
                    if isinstance(why, dict):
                        why, alias = why['why'], why['as']
                    if not why and tk == k:
                        why = 'leads into its own room (a story reload)'
                    if not why and tk not in self.rooms:
                        why = 'leads to %s, a room outside the map (a cutscene)' % place(s, ro)
                    if why:
                        room['exits'].append(dict({'rdt': r, 'at': '0x%X' % o, 'target': '%s pos %d' % (place(s, ro), p)},
                                                  **({'as': alias} if alias else {}), why=why))
                        self.note('exit', '%s 0x%X' % (r, o), '%s -> %s pos %d kept: %s' % (block_of(sc, o)[2], place(s, ro), p, why))
                        continue
                    # the door it belongs to: the one of the trigger whose check guards it, else the room's one door
                    # to that room
                    cand = [x for x in room['doors'] if r in x.get('rdts', room['rdts'])
                            and x['target'].split(':')[0] == tk]
                    door = next((x for x in cand if g is not None and g in (x['id'], x.get('altId'))), None) or \
                        (cand[0] if len(cand) == 1 and g is None else None)
                    how = None
                    if not door:
                        same = [x for x in room['doors'] if x['target'].split(':')[0] == tk
                                and p in arrival(self.disc, room, x, self.byplace)]
                        if len(same) == 1:
                            door = same[0]
                            how = '%s, the same position as door %d\'s own exits' % (
                                'under "player at trigger %d"' % g if g is not None else 'no trigger check', door['id'])
                    if door:
                        add = [o] + [c for c, cg in sc['cases'] if cg == g and g is not None
                                     and block_of(sc, c) == block_of(sc, o) and c not in offs and not ranges_hit(c, nop)]
                        lst = door.setdefault('offsets', {}).setdefault(r, [])
                        new = [a for a in add if not any(lit(q) == a for q in lst)]
                        lst += ['0x%X' % a for a in new]
                        if door.get('rdts') and r not in door['rdts']:
                            door['rdts'].append(r)
                        self.note('offsets', '%s:%d' % (r, door['id']), 'the script exit at 0x%X (%s, %s) -> %s pos %d '
                                  'added to the door\'s offsets%s' % (
                                      o, block_of(sc, o)[2],
                                      how or ('under "player at trigger %d"' % g if g is not None else
                                              'the room\'s only door to %s' % tk),
                                      place(s, ro), p,
                                      ' with its case ops %s' % ['0x%X' % a for a in new[1:]] if len(new) > 1 else ''))
                        continue
                    self.note('EXIT', r, 'script exit at 0x%X (%s, guard %s) -> %s pos %d is claimed by nothing; '
                              'doors to it: %s' % (o, block_of(sc, o)[2], g, place(s, ro), p, [x['id'] for x in cand]))

    # ---- items
    def item(self, k, r, x):
        sc = self.disc[r]
        room = self.rooms[k]
        t = x['id']
        gid = x.get('globalId')
        why = None
        flags = {f for _, f in sc['pickups'].get(t, ())} if t < 252 else set()
        if not flags and t < 252 and gid is not None and not x.get('offsets'):
            bound = [tt for tt, v in sc['pickups'].items() if any(f == gid for _, f in v)]
            if len(bound) == 1:
                self.note('item', '%s:%d' % (r, t), 'trigger %d is no pickup; the scripts bind it_flg %d to trigger %d: '
                          'id %d' % (t, gid, bound[0], bound[0]))
                t = bound[0]
                flags = {f for _, f in sc['pickups'][t]}
        if len(flags) == 1:
            flg = next(iter(flags))
        elif len(flags) > 1:
            flg = gid if gid in flags else None
            why = 'trigger %d is two pickups by story state (flags %s)' % (t, sorted(flags))
        elif gid is not None and gid < 512 and gid in sc['itflags']:
            flg = gid
        else:
            fs = set()
            for o in expand_spec(x.get('offsets', []), sc)[:1]:
                b = block_of(sc, o)
                fs = {f for oo, f in sc['setflags'].items() if b[0] <= oo < b[1]}
            flg = next(iter(fs)) if len(fs) == 1 else None
            if flg is not None:
                why = 'the script giving it sets it_flg %d' % flg
        if flg is None and gid is not None and gid >= 1000:
            self.note('itflg', '%s:%d' % (r, t), 'given by a script that sets no it_flg: classic\'s globalId %d is its '
                      'identity' % gid)
        elif flg is None:
            self.note('ERROR', '%s:%d' % (r, t), 'no it_flg found (classic globalId %s)' % gid)
        elif flg != gid:
            self.note('itflg', '%s:%d' % (r, t), 'it_flg %d, classic\'s globalId %s%s' % (flg, gid, ' (%s)' % why if why else ''))
        e = {'itFlg': flg, 'id': t} if flg is not None else {'globalId': gid, 'id': t}
        if t < 252:
            gives = sc['gives'].get(t, set())
            recs = {rec for rec, f in sc['pickups'].get(t, ()) if f == flg}
            pickup = t < len(sc['trig']) and sc['trig'][t][0] == 4
            written = x.get('itemId', sc['trig'][t][3] if pickup else None)
            if len(gives) == 1:
                rec = next(iter(gives))
            elif gives:
                rec = written if written in gives else next(iter(recs & gives), None)
            else:
                rec = written
            if rec is not None:
                e['record'] = rec
            if recs and rec not in recs:
                e['model'] = sorted(recs)[0]
            if not x.get('offsets') and written != rec and rec is not None:
                self.note('record', '%s:%d' % (r, t), 'the pickup gives record %d (script binding), classic writes '
                          'record %s (%s)' % (rec, written, 'itemId' if 'itemId' in x else 'the trigger\'s static prm0'))
        elif 'itemId' in x and x['itemId'] < 252:
            e['record'] = x['itemId']
        e['type'] = x['type']
        e['amount'] = x['amount']
        if x.get('offsets'):
            e['offsets'] = {r: hexs(x['offsets'])}
        if x.get('nop'):
            e['nop'] = {r: hexs(x['nop'])}
        req = ['item(%d)' % i for i in x.get('requires', [])] + ['room(%s)' % self.tkey(q) for q in x.get('requiresRoom', [])]
        if req:
            e['requires2'] = req
        for f in ('priority', 'doorRando'):
            if f in x:
                e[f] = x[f]
        # the same slot in another case of the place: one slot
        for o in room['items']:
            if o.get('itFlg') == flg and o.get('globalId') == e.get('globalId') and o.get('doorRando') == e.get('doorRando') and o['id'] == t and o.get('record') == e.get('record'):
                for f in ('offsets', 'nop'):
                    for rr, v in e.get(f, {}).items():
                        o.setdefault(f, {})[rr] = v
                o['rdts'] = sorted(set(o['rdts']) | {r})
                return
        e['rdts'] = [r]
        room['items'].append(e)


def item_rdts(conv):
    """an item slot is in the room files whose scripts bind the same flag to its trigger (or that hold its offsets)"""
    for k, room in conv.rooms.items():
        for x in room['items']:
            ins = set(x['rdts'])
            if x['id'] < 252:
                for r in room['rdts']:
                    if any(f == x.get('itFlg') for _, f in conv.disc[r]['pickups'].get(x['id'], ())) \
                            and x.get('record') in conv.disc[r]['gives'].get(x['id'], {x.get('record')}):
                        ins.add(r)
            if sorted(ins) == sorted(room['rdts']):
                del x['rdts']
            else:
                x['rdts'] = [r for r in room['rdts'] if r in ins]
        # pickups of the disc no slot names (their vanilla item stays): for the report
        have = {x.get('itFlg') for x in room['items']}
        for r in room['rdts']:
            for t, v in sorted(conv.disc[r]['pickups'].items()):
                for rec, f in sorted(v):
                    if f not in have:
                        have.add(f)
                        conv.note('slot', '%s:%d' % (r, t), 'it_flg %d (record %d, item %d) is no slot of classic\'s: its '
                                  'vanilla item stays' % (f, rec, conv.disc[r]['recid'][rec] if rec < len(conv.disc[r]['recid']) else -1))


# ---------------------------------------------------------------- output
def dump(obj, ind=0):
    """JSON with one door / item / exit / catalogue entry per line"""
    sp = '  ' * ind
    if isinstance(obj, dict) and ind >= 3 or isinstance(obj, list) and ind > 1 and all(not isinstance(v, (dict, list)) for v in obj):
        return json.dumps(obj, separators=(', ', ': '))
    if isinstance(obj, dict):
        if not obj:
            return '{}'
        return '{\n' + ',\n'.join('%s  %s: %s' % (sp, json.dumps(k), dump(v, ind + 1)) for k, v in obj.items()) + '\n' + sp + '}'
    if isinstance(obj, list):
        if not obj:
            return '[]'
        return '[\n' + ',\n'.join('%s  %s' % (sp, dump(v, ind + 1)) for v in obj) + '\n' + sp + ']'
    return json.dumps(obj)


def main():
    cdir, outp = sys.argv[1], sys.argv[2]
    opt = lambda n: sys.argv[sys.argv.index(n) + 1] if n in sys.argv else None
    classic = load_loose_json(os.path.join(cdir, 'data', 'recv', 'rdt.json'))
    disc = load_disc(opt('--iso'), opt('--cache'))
    conv = Conv(classic, disc)
    rooms = conv.build()
    item_rdts(conv)
    items, _ = catalogue(cdir, disc)
    for room in rooms.values():
        for x in room['doors']:
            x.pop('_from', None)
        for f in ('doors', 'items', 'exits'):
            if not room[f]:
                del room[f]
    be = [{k: v for k, v in x.items()} for x in classic['beginEndRooms']]
    out = {'version': 1,
           'about': ['Code: Veronica X map for the native BioRand generator (pc/biorand). Converted from BioRand classic '
                     '(https://github.com/biorand/classic, master 1e6f5d7, data/recv/rdt.json, RECV/ReCvItemIds.cs, '
                     'RECV/ReCvItemHelper.cs; MIT, Copyright (c) 2022-2026 Ted John) by pc/tools/biorand_cvx_map.py, '
                     'checked against the game by pc/tests/test_cvx_map.py.'] + SCHEMA.split('\n'),
           'beginEndRooms': be, 'items': items, 'rooms': rooms}
    open(outp, 'w').write(dump(out) + '\n')
    lines = list(dict.fromkeys('- **%s** %s: %s' % (kind, where, what) for kind, where, what in conv.rep))
    if opt('--report'):
        open(opt('--report'), 'w').write('\n'.join(lines) + '\n')
    errs = [l for l in lines if '**ERROR**' in l or '**EXIT**' in l]
    print('%d rooms, %d doors, %d item slots, %d exits kept; %d notes, %d open' % (
        len(rooms), sum(len(r.get('doors', [])) for r in rooms.values()), sum(len(r.get('items', [])) for r in rooms.values()),
        sum(len(r.get('exits', [])) for r in rooms.values()), len(lines), len(errs)))
    for l in errs:
        print(l)


if __name__ == '__main__':
    main()
