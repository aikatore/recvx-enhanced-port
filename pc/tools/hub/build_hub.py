#!/usr/bin/env python3
"""The co-op hub's room (RM_1900, docs/HUB.md section 6): a recreation of the RPD main hall as our own geometry.

The whole room is generated here from numbers (no disc, no other game's files): boxes and tiled rectangles for the
shell, the statue, the reception counter, the stairs and the balcony; collision boxes, camera cuts, lights, fog,
triggers and the entry script. rdxbuild.py compiles it. Textures are NOT in the output: its texture section is a
donor table ("HUBT": room, list, index of a native Code: Veronica texture per material) that the game resolves
from the player's own disc at each hub entry (pc/src/host/hub_room.c). So the file contains nothing from any disc.

  build_hub.py --bin OUT.bin [--c OUT.c]   the room file with the donor table (and the C array the game embeds)
  build_hub.py --report                    budgets of docs/HUB.md 6.3, entries, camera coverage (no disc needed)
  build_hub.py --mods DIR [--iso ISO]      a complete RM_1900.RDX with the disc's textures, for rdx.py/previews
  build_hub.py --obj DIR                   the generated mesh as OBJ (inspection in Blender)

Budget (6.3): <= 12,000 triangles (target 9,000), <= 96 compact nodes, one chunk per texture per node, <= 64
textures, <= 4 alpha textures / 300 alpha triangles, <= 3 point lights per cut, <= 10 cuts, <= 120 walls, <= 3 MB
expanded. check() enforces them and fails the build otherwise.
"""
import argparse
import math
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import rdx        # noqa: E402
import rdxbuild   # noqa: E402
from rdxbuild import zero   # noqa: E402

HALL_H = HERE / 'hub_hall_recreation.h'   # (parked: the recreation's own bounds; pc/src/net/hub_hall.h is the retail room's)
STAGE, ROOM = 1, 90             # RM_1900 (docs/HUB.md 6.2)
GINDEX = 0x00B00000             # the donors' Gindex in the hub room: apart from retail (< 0x10000) and the imports (0x00C..0x00F)
DONOR_MAGIC = b'HUBT'

# Materials: donor textures from the player's disc (room, list, index), checked by --mods: 8-bit, own CLUT.
TEXTURES = [
    ('door', 1020, 0, 1),        # double door with brass handles
    ('carpet', 1020, 0, 8),      # red carpet with a border
    ('banner', 1020, 0, 10),     # blue cloth with a crest
    ('stone', 1020, 0, 25),      # pale stone
    ('plaster', 1020, 0, 26),    # stone tiles / plaster
    ('wainscot', 1020, 0, 47),   # dark wood panelling
    ('planks', 1020, 0, 49),     # dark planks
    ('monitor', 1020, 0, 52),    # monitor and keyboard atlas
    ('ceiling', 1020, 0, 57),    # wood ceiling
    ('paintings', 1020, 0, 58),  # four paintings atlas
    ('windows', 1020, 0, 60),    # tall dark windows
    ('arch', 1020, 0, 67),       # arched window
    ('granite', 3010, 0, 32),    # grey granite (statue, basin)
    ('metal', 1080, 0, 38),      # grey metal panels (lockers)
    ('railing', 1000, 0, 22),    # iron cutout (alpha)
]
TEX = {name: i for i, (name, *_) in enumerate(TEXTURES)}
ALPHA = {TEX['railing']}
STRIP_ALPHA = 0x08 | 0x10       # NJD_FST_UA | NJD_FST_DB, as retail cutouts (both sides)

# The hall (game units, ~10 per metre): interior x -100..100, z 0..240, entrance south, reception north.
X0, X1, Z0, Z1, TOP = -100.0, 100.0, 0.0, 240.0, 84.0
UP = 36.0                       # balcony floor (floor 1): 18 stair steps of 2 (retail max, as RM_3010)
SLAB = 3.0                      # balcony slab thickness
BAL_N = 196.0                   # north balcony: z 196..240
BAL_E = 72.0                    # east balcony: x 72..100, z STAIR_TOP..196
STEPS, STEP_H = 18, 2.0
STAIR_X0, STAIR_X1 = 74.0, 98.0
# The climb animation (player.c bhCPM2_act_kdu/kdd) moves Claire 3 units forward per step of 2 (measured in game:
# 56 units for 18 steps, foot z 104.5 -> landing 160.5 and back): the treads are 3 deep, the first riser just ahead
# of the foot, and the collision holds the player exactly at the foot (a low box: 3.5 units) and at the landing.
STAIR_FOOT = 104.5              # where the player stands to climb, and lands coming down
STAIR_RUN = 3.0
STAIR_Z0 = STAIR_FOOT + 1.0     # first riser
STAIR_TOP = STAIR_Z0 + STEPS * STAIR_RUN   # 159.5: the landing starts here (the player lands at 160.5)
WP = (-130.0, 110.0, -100.0, 140.0)   # west side passage x0 z0 x1 z1
EP = (100.0, 30.0, 130.0, 60.0)       # east side passage
STATUE = (0.0, 100.0)
COUNTER = (-36.0, 160.0, 36.0, 180.0, 11.0)   # reception counter x0 z0 x1 z1 height
LOCKERS = (-100.0, 40.0, -94.0, 72.0, 22.0)   # west wall lockers x0 z0 x1 z1 height
COLUMNS = [(-66.0, BAL_N), (-14.0, BAL_N), (BAL_E, BAL_N), (BAL_E, 172.0)]
BENCHES = [(-56.0, 88.0, -50.0, 112.0), (50.0, 88.0, 56.0, 112.0)]


# ---------------------------------------------------------------- hub_hall.h (shared with the server and the game)
def read_hall(path=HALL_H):
    text = re.sub(r'/\*.*?\*/', '', Path(path).read_text(), flags=re.S)
    def table(name):
        start = text.index('= {', text.index(name)) + 3
        return [int(v) for v in re.findall(r'-?\d+', text[start:text.index('};', start)])]
    rev = int(re.search(r'#define HUB_HALL_REV (\d+)', text).group(1))
    b = table('hub_hall_boxes[')
    if 'hub_hall_spawns[' in text:   # (pc/src/net/hub_hall.h: x, y, z, ay)
        s = table('hub_hall_spawns[')
        spawns = [(s[i], s[i + 2], s[i + 3]) for i in range(0, len(s), 4)]
    else:                            # (the parked recreation's: x, z, ay)
        s = table('hub_spawns[')
        spawns = [tuple(s[i:i + 3]) for i in range(0, len(s), 3)]
    return rev, [tuple(b[i:i + 6]) for i in range(0, len(b), 6)], spawns


# ---------------------------------------------------------------- geometry
# A face: bottom-left corner o, unit vectors r (to the right) and u (up) as seen from its front; the normal r x u
# faces the viewer (the game draws one side unless the strip has NJD_FST_DB).
FACES = {   # normal: (u, r)
    '+x': ((0, 1, 0), (0, 0, -1)), '-x': ((0, 1, 0), (0, 0, 1)),
    '+z': ((0, 1, 0), (1, 0, 0)), '-z': ((0, 1, 0), (-1, 0, 0)),
    '+y': ((0, 0, 1), (-1, 0, 0)), '-y': ((0, 0, 1), (1, 0, 0)),
}


class Mesh:
    def __init__(self):
        self.tris = []   # (tex, [(pos, uv)] x3)

    def rect(self, tex, o, r, u, w, h, tile=None, uv=(0, 0, 1, 1)):
        """w x h units from o, one texture repeat per tile (UVs stay in 0..1: the game clamps room textures)."""
        tw, th = tile or (w, h)
        u0, v0, u1, v1 = uv
        nx, ny = max(1, math.ceil(w / tw - 1e-6)), max(1, math.ceil(h / th - 1e-6))
        def at(x, y, i, j):
            p = tuple(round(o[k] + r[k] * x + u[k] * y, 4) + 0. for k in range(3))
            return p, (u0 + (x - i * tw) / tw * (u1 - u0), v1 - (y - j * th) / th * (v1 - v0))
        for i in range(nx):
            xa, xb = i * tw, min(w, (i + 1) * tw)
            for j in range(ny):
                ya, yb = j * th, min(h, (j + 1) * th)
                bl, br, tr, tl = at(xa, ya, i, j), at(xb, ya, i, j), at(xb, yb, i, j), at(xa, yb, i, j)
                self.tris += [(tex, [bl, br, tr]), (tex, [bl, tr, tl])]

    def face(self, n, lo, hi, tex, tile=None, uv=(0, 0, 1, 1)):
        """an axis-aligned rectangle lo..hi (one coordinate equal) facing n ('+x' .. '-z')"""
        u, r = FACES[n]
        o = [lo[k] if (r[k] > 0 or u[k] > 0) else hi[k] if r[k] < 0 else lo[k] for k in range(3)]
        w = sum(abs(r[k]) * (hi[k] - lo[k]) for k in range(3))
        h = sum(abs(u[k]) * (hi[k] - lo[k]) for k in range(3))
        if w > 1e-6 and h > 1e-6:
            self.rect(TEX[tex] if isinstance(tex, str) else tex, o, r, u, w, h, tile, uv)

    def box(self, lo, hi, tex, sides='+x -x +y -y +z -z', tile=None, uv=(0, 0, 1, 1)):
        """the outside of a box; tex: a material or {side: material}"""
        for n in sides.split():
            k = 'xyz'.index(n[1])
            a, b = list(lo), list(hi)
            if n[0] == '+': a[k] = hi[k]
            else: b[k] = lo[k]
            t = tex.get(n, tex.get('*')) if isinstance(tex, dict) else tex
            if t is not None:
                self.face(n, a, b, t, tile, uv)


def build_mesh():
    m = Mesh()
    # Floors: stone tiles (16 units), carpet runner from the entrance to the statue and in front of the counter.
    for (x0, z0, x1, z1) in [(X0, Z0, X1, Z1), WP, EP]:
        m.face('+y', (x0, 0, z0), (x1, 0, z1), 'plaster', (16, 16))
    m.face('+y', (-12, 0.05, 2), (12, 0.05, 74), 'carpet', (24, 24))
    # Walls: dark panelling to 12, stone above, a dark band at the balcony height; window rows high on the south wall.
    def wall(n, lo, hi, gaps=()):
        """wall from lo to hi along its axis, leaving the gaps (a0, a1, y1) open below y1"""
        k = 0 if n[1] == 'z' else 2   # the axis it runs along
        a0, a1 = lo[k], hi[k]
        cuts = sorted([a0, a1] + [g for gap in gaps for g in gap[:2]])
        for s0, s1 in zip(cuts[::2], cuts[1::2]):   # the solid stretches
            for y0, y1, tex, tile in [(0, 12, 'wainscot', (32, 12)), (12, TOP, 'plaster', (24, 24))]:
                a, b = list(lo), list(hi)
                a[k], b[k], a[1], b[1] = s0, s1, y0, y1
                m.face(n, a, b, tex, tile)
        for g0, g1, gy in gaps:   # above the openings
            a, b = list(lo), list(hi)
            a[k], b[k], a[1], b[1] = g0, g1, gy, TOP
            m.face(n, a, b, 'plaster', (24, 24))
    wall('+z', (X0, 0, Z0), (X1, TOP, Z0))
    wall('-z', (X0, 0, Z1), (X1, TOP, Z1))
    wall('+x', (X0, 0, Z0), (X0, TOP, Z1), [(WP[1], WP[3], 30)])
    wall('-x', (X1, 0, Z0), (X1, TOP, Z1), [(EP[1], EP[3], 30)])
    # The side passages: 30 high, plain, a closed double door at the end.
    for (x0, z0, x1, z1), out, end in [(WP, '-x', X0 - 30), (EP, '+x', X1 + 30)]:
        m.face('-z', (x0, 0, z1), (x1, 30, z1), 'wainscot', (32, 30))
        m.face('+z', (x0, 0, z0), (x1, 30, z0), 'wainscot', (32, 30))
        m.face('-y', (x0, 30, z0), (x1, 30, z1), 'ceiling', (30, 30))
        n = '+x' if out == '-x' else '-x'
        m.face(n, (end, 0, z0), (end, 30, z1), 'plaster', (30, 30))
        zc = (z0 + z1) / 2
        m.face(n, (end + (0.1 if n == '+x' else -0.1), 0, zc - 10), (end + (0.1 if n == '+x' else -0.1), 22, zc + 10), 'door')
    # Main entrance doors (south) and the window rows above them and on the side walls.
    m.face('+z', (-14, 0, 0.1), (14, 26, 0.1), 'door')
    for x in (-80, -50, 50, 80):
        m.face('+z', (x - 9, 44, 0.1), (x + 9, 76, 0.1), 'arch')
    for z in (30, 70):
        m.face('+x', (X0 + 0.1, 46, z - 8), (X0 + 0.1, 76, z + 8), 'windows')
    # Ceiling (dark wood) and cornice.
    m.face('-y', (X0, TOP, Z0), (X1, TOP, Z1), 'ceiling', (30, 30))
    # Balconies: slab top (carpet), underside, edge; railing (alpha, both sides) on the open edges.
    for x0, z0, x1, z1 in [(X0, BAL_N, X1, Z1), (BAL_E, STAIR_TOP, X1, BAL_N)]:
        m.face('+y', (x0, UP, z0), (x1, UP, z1), 'carpet', (24, 24))
        m.face('-y', (x0, UP - SLAB, z0), (x1, UP - SLAB, z1), 'ceiling', (40, 40))
    m.face('-z', (X0, UP - SLAB, BAL_N), (BAL_E, UP, BAL_N), 'wainscot', (32, 3), (0, 0, 1, .2))
    m.face('-x', (BAL_E, UP - SLAB, STAIR_TOP), (BAL_E, UP, BAL_N), 'wainscot', (32, 3), (0, 0, 1, .2))
    m.face('-z', (STAIR_X0, UP - SLAB, STAIR_TOP), (X1, UP, STAIR_TOP), 'wainscot', (32, 3), (0, 0, 1, .2))
    rail = (0, 0, 1, .25)
    m.face('-z', (X0, UP, BAL_N), (BAL_E, UP + 10, BAL_N), TEX['railing'], (20, 10), rail)
    m.face('-x', (BAL_E, UP, STAIR_TOP), (BAL_E, UP + 10, BAL_N), TEX['railing'], (20, 10), rail)
    m.box((X0, UP + 10, BAL_N - 1), (BAL_E + 1, UP + 11, BAL_N + 1), 'planks', '+y -z +z', (32, 2))   # hand rail
    m.box((BAL_E - 1, UP + 10, STAIR_TOP), (BAL_E + 1, UP + 11, BAL_N - 1), 'planks', '+y -x +x', (32, 2))
    # Columns under the balcony edges.
    for cx, cz in COLUMNS:
        m.box((cx - 3, 0, cz - 3), (cx + 3, UP - SLAB, cz + 3), {'*': 'stone'}, '+x -x +z -z', (6, 11))
        m.box((cx - 4, 0, cz - 4), (cx + 4, 3, cz + 4), 'granite', '+x -x +y +z -z', (8, 3), (0, 0, 1, .1))
    # Stairs on the east wall, rising north: carpet treads, wood risers, a closed stepped side.
    for i in range(STEPS):
        za, zb, y = STAIR_Z0 + i * STAIR_RUN, STAIR_Z0 + (i + 1) * STAIR_RUN, (i + 1) * STEP_H
        m.face('+y', (STAIR_X0, y, za), (STAIR_X1, y, zb), 'carpet', (24, 2.5), (0, .3, 1, .4))
        m.face('-z', (STAIR_X0, y - STEP_H, za), (STAIR_X1, y, za), 'planks', (24, 2), (0, 0, 1, .1))
        m.face('-x', (STAIR_X0 - 2, 0 if i == 0 else y - STEP_H, za), (STAIR_X0 - 2, y + 4, zb), 'wainscot', (2.5, 40), (0, 0, .1, 1))
        m.face('+y', (STAIR_X0 - 2, y + 4, za), (STAIR_X0, y + 4, zb), 'planks', (2, 2.5), (0, 0, .1, .1))
    m.face('-x', (STAIR_X0 - 2, 0, STAIR_Z0), (STAIR_X0 - 2, 4, STAIR_Z0 + STAIR_RUN), 'wainscot', (2.5, 4), (0, 0, .1, .1))
    m.face('-z', (STAIR_X0 - 2, 0, STAIR_Z0), (STAIR_X0, 6, STAIR_Z0), 'planks', (2, 6), (0, 0, .1, .2))
    # The statue: a square basin (granite), a pedestal and a robed figure holding up a jar.
    sx, sz = STATUE
    for (a, b) in [((sx - 16, 0, sz - 16), (sx + 16, 4, sz - 13)), ((sx - 16, 0, sz + 13), (sx + 16, 4, sz + 16)),
                   ((sx - 16, 0, sz - 13), (sx - 13, 4, sz + 13)), ((sx + 13, 0, sz - 13), (sx + 16, 4, sz + 13))]:
        m.box(a, b, 'granite', '+x -x +y +z -z', (16, 4), (0, 0, 1, .25))
    m.face('+y', (sx - 13, 2, sz - 13), (sx + 13, 2, sz + 13), 'granite', (26, 26), (.5, 0, 1, 1))   # water level, dark half
    m.box((sx - 5, 0, sz - 5), (sx + 5, 14, sz + 5), 'granite', '+x -x +y +z -z', (10, 14))
    for lo, hi in [((-3.5, 14, -2.5), (3.5, 24, 2.5)), ((-3, 24, -2), (3, 33, 2)), ((-1.5, 33, -1.5), (1.5, 37, 1.5)),
                   ((3, 27, -1), (5, 38, 1)), ((-5, 25, -1), (-3, 32, 1)), ((2.5, 38, -2), (6, 41, 2))]:
        m.box((sx + lo[0], lo[1], sz + lo[2]), (sx + hi[0], hi[1], sz + hi[2]), 'stone', '+x -x +y -y +z -z', (8, 12))
    # Reception counter (wood) with the PC (monitor on the counter, facing the hall).
    cx0, cz0, cx1, cz1, ch = COUNTER
    m.box((cx0, 0, cz0), (cx1, ch, cz1), {'-z': 'wainscot', '+x': 'wainscot', '-x': 'wainscot', '+z': 'wainscot'},
          '+x -x +z -z', (24, 11), (0, 0, 1, .9))
    m.box((cx0 - 1, ch, cz0 - 1), (cx1 + 1, ch + 1, cz1 + 1), 'planks', '+x -x +y +z -z', (24, 24))
    m.box((-4, ch + 1, cz0 + 2), (4, ch + 7, cz0 + 6), {'-z': 'monitor', '*': 'metal'}, '+x -x +y +z -z',
          None, (0, 0, .4, .3))
    m.box((-5, ch + 1, cz0 - 0.5), (5, ch + 1.5, cz0 + 1.5), 'metal', '+y -z', None, (0, .7, .5, 1))
    # Wall decoration: banners left and right of the counter, paintings on the side walls.
    for x in (-60, 60):
        m.face('-z', (x - 8, 44, Z1 - 0.1), (x + 8, 74, Z1 - 0.1), 'banner', None, (0, 0, .5, 1))
    m.face('-x', (X1 - 0.1, 14, 74), (X1 - 0.1, 30, 94), 'paintings', None, (0, 0, .5, .5))
    m.face('+x', (X0 + 0.1, 14, 160), (X0 + 0.1, 30, 180), 'paintings', None, (.5, 0, 1, .5))
    # Lockers (the look select) on the west wall: grey metal doors.
    lx0, lz0, lx1, lz1, lh = LOCKERS
    m.box((lx0, 0, lz0), (lx1, lh, lz1), 'metal', '+x +y +z -z', (8, 22))
    # Benches.
    for x0, z0, x1, z1 in BENCHES:
        m.box((x0, 3, z0), (x1, 4.5, z1), 'planks', '+x -x +y +z -z', (6, 24), (0, 0, .5, 1))
        for z in (z0 + 1, z1 - 3):
            m.box((x0 + 1, 0, z), (x1 - 1, 3, z + 2), 'metal', '+x -x +z -z', (4, 3), (0, 0, .2, .2))
    return m


# ---------------------------------------------------------------- nodes (camera-hideable, compact)
CELL_X, CELL_Z, BAND_Y = 60.0, 60.0, 34.0


def node_key(tri):
    c = [sum(p[k] for p, _ in tri[1]) / 3 for k in range(3)]
    return (int(c[1] >= BAND_Y), int((c[0] - X0 + 30) // CELL_X), max(0, int(c[2] // CELL_Z)))


def nodes(mesh):
    groups = {}
    for tri in mesh.tris:
        groups.setdefault(node_key(tri), []).append(tri)
    keys = sorted(groups)
    return keys, [[(t, [(p, uv) for p, uv in face]) for t, face in groups[k]] for k in keys]


def node_spheres(groups):
    out = []
    for g in groups:
        pts = {p for _, f in g for p, _ in f}
        c = tuple(sum(p[k] for p in pts) / len(pts) for k in range(3))
        out.append((c, max(math.dist(p, c) for p in pts), pts))
    return out


# ---------------------------------------------------------------- collision (per floor; attr 1: only on its floor)
def walls():
    W = []
    def box(x0, z0, x1, z1, flr, h=None):
        W.append((x0, z0, x1, z1, flr, h))
    for f in (0, 1):
        box(X0 - 6, Z1, X1 + 6, Z1 + 6, f)          # north
        box(X0 - 6, Z0 - 6, X1 + 6, Z0, f)          # south
        if f == 0:
            box(X0 - 6, Z0, X0, WP[1], f); box(X0 - 6, WP[3], X0, Z1, f)   # west, open at the passage
            box(X1, Z0, X1 + 6, EP[1], f); box(X1, EP[3], X1 + 6, Z1, f)   # east, open at the passage
        else:
            box(X0 - 6, Z0, X0, Z1, f); box(X1, Z0, X1 + 6, Z1, f)
    x0, z0, x1, z1 = WP
    box(x0, z0 - 6, x1, z0, 0); box(x0, z1, x1, z1 + 6, 0); box(x0 - 6, z0 - 6, x0, z1 + 6, 0)
    x0, z0, x1, z1 = EP
    box(x0, z0 - 6, x1, z0, 0); box(x0, z1, x1, z1 + 6, 0); box(x1, z0 - 6, x1 + 6, z1 + 6, 0)
    sx, sz = STATUE
    box(sx - 16, sz - 16, sx + 16, sz + 16, 0, 4.)    # basin (low: the player stops 3.5 away)
    box(*COUNTER[:4], 0, COUNTER[4])
    box(*LOCKERS[:4], 0, LOCKERS[4])
    for b in BENCHES:
        box(*b, 0, 4.5)
    for cx, cz in COLUMNS:
        box(cx - 3, cz - 3, cx + 3, cz + 3, 0)
    box(BAL_E, STAIR_FOOT + PLAYER_R, X1, STAIR_TOP, 0, 10.)   # the staircase from below (low: holds the player at the foot)
    # balcony: railings on its open edges and the stairwell's top
    box(X0, BAL_N - 3, BAL_E, BAL_N, 1)
    box(BAL_E, STAIR_TOP, BAL_E + 3, BAL_N, 1)
    box(BAL_E + 3, STAIR_TOP - 6, X1, STAIR_TOP - 3, 1, 10.)   # over the stairwell: holds the player at the landing
    return W


PLAYER_R, TALL_R = 3.5, 5.5     # the player stops this far from low (<= 10 high) and tall boxes (BUILDING_ROOMS.md)


def wall_records(W):
    out = []
    for x0, z0, x1, z1, flr, h in W:
        y = 0. if flr == 0 else UP
        out.append(zero(rdx.ATR, flg=1, type=0, flr_no=flr, attr=1, px=x0, py=y, pz=z0, w=x1 - x0, d=z1 - z0,
                        h=h if h else (TOP if flr == 0 else TOP - UP)))
    return out


def clear(x, z, flr, W, r=PLAYER_R):
    """the player (radius r) can stand at x/z on that floor: inside a walkable box and clear of every wall"""
    for x0, z0, x1, z1, f, h in W:
        if f != flr: continue
        rr = r if h and h <= 10 else TALL_R
        if x0 - rr < x < x1 + rr and z0 - rr < z < z1 + rr:
            return False
    return True


# ---------------------------------------------------------------- cameras
# (floor, areas (x0 z0 x1 z1), camera position, look-at point, pers): fixed cuts in the shell, pitched down.
CUTS = [
    (0, [(X0, Z0, X1, 64)], (86, 66, 112), (28, 6, 38), 14500),                 # 0 entrance, from over the stairs
    (0, [(X0, 64, 0, 160), WP], (-80, 60, 12), (-50, 4, 120), 13000),         # 1 west half, statue, west passage
    (0, [(0, 64, X1, STAIR_FOOT + 1), (0, STAIR_FOOT + 1, BAL_E, 160)], (80, 60, 10), (40, 4, 115), 12000),   # 2 east half, the PC, the stairs' foot
    (0, [(X0, 160, -14, Z1)], (-69, 45, 55), (-32, 8, 206), 10012),         # 3 reception west, under the balcony
    (0, [(-14, 160, BAL_E, Z1), (BAL_E, STAIR_TOP, X1, Z1)], (-9, 48, 142), (70, -12, 247), 14500),   # 4 reception east, behind the counter
    (0, [EP], (64, 40, 70), (124, 4, 42), 10012),                            # 5 east passage
    (0, [(BAL_E, STAIR_FOOT + 1, X1, STAIR_TOP)], (24, 56, 96), (86, 16, 132), 11000),   # 6 the stairs (climbing), from the hall
    (1, [(BAL_E, 150, X1, BAL_N)], (30, 70, 120), (88, UP + 6, 176), 11000),  # 7 the landing, from over the hall
    (1, [(X0, BAL_N, 0, Z1)], (60, 74, 160), (-50, UP + 4, 222), 12000),     # 8 balcony west
    (1, [(0, BAL_N, X1, Z1)], (-60, 74, 160), (50, UP + 4, 222), 12000),     # 9 balcony east
]


def cam_angles(pos, at):
    dx, dy, dz = (at[k] - pos[k] for k in range(3))
    theta = math.atan2(dx, dz)              # 0 = +z, 90 degrees = +x
    pitch = math.atan2(-dy, math.hypot(dx, dz))
    return (round(pitch * 32768 / math.pi) & 0xFFFF, round(32768 - theta * 32768 / math.pi) & 0xFFFF)


def occluders():
    """boxes (x0 y0 z0 x1 y1 z1) that hide the player from a camera: columns, counter, statue, stairs, lockers, the
    balconies' slabs"""
    o = [(cx - 3, 0, cz - 3, cx + 3, UP, cz + 3) for cx, cz in COLUMNS]
    o += [(COUNTER[0], 0, COUNTER[1], COUNTER[2], COUNTER[4] + 1, COUNTER[3]),
          (STATUE[0] - 5, 0, STATUE[1] - 5, STATUE[0] + 5, 41, STATUE[1] + 5),
          (STAIR_X0 - 2, 0, STAIR_Z0, STAIR_X1, UP, STAIR_TOP), (LOCKERS[0], 0, LOCKERS[1], LOCKERS[2], LOCKERS[4], LOCKERS[3]),
          (X0, UP - SLAB, BAL_N, X1, UP, Z1), (BAL_E, UP - SLAB, STAIR_TOP, X1, UP, BAL_N)]
    return o


def hidden(pos, p, boxes):
    """the segment pos..p crosses one of the boxes (slab test; the ends themselves excluded)"""
    for b in boxes:
        t0, t1 = 0.02, 0.98
        for k in range(3):
            d = p[k] - pos[k]
            if abs(d) < 1e-9:
                if not b[k] <= pos[k] <= b[k + 3]: break
                continue
            a, c = (b[k] - pos[k]) / d, (b[k + 3] - pos[k]) / d
            t0, t1 = max(t0, min(a, c)), min(t1, max(a, c))
            if t0 > t1: break
        else:
            return True
    return False


def view_ok(pos, at, pers, p, aspect=4 / 3):
    """p inside the camera's view (pers = the horizontal field of view, 65536 = 360 degrees; a 4:3 picture)"""
    f = [at[k] - pos[k] for k in range(3)]
    n = math.sqrt(sum(x * x for x in f)); f = [x / n for x in f]
    r = [f[2], 0., -f[0]]; rn = math.hypot(r[0], r[2]); r = [x / rn for x in r]
    u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]]
    v = [p[k] - pos[k] for k in range(3)]
    z = sum(v[k] * f[k] for k in range(3))
    if z < 1: return False
    th = math.tan(pers * math.pi / 65536)
    return abs(sum(v[k] * r[k] for k in range(3)) / z) <= th and abs(sum(v[k] * u[k] for k in range(3)) / z) <= th / aspect


# lights: 0..3 are the game's (bhInitLight switches them off); ours from 4. (lsrc 2 directional, 4 point)
LIGHTS = [
    dict(lsrc=2, v=(0.0, -0.55, 0.83), rgb=(0.34, 0.38, 0.52)),                                   # 4 moonlight through the south windows
    dict(lsrc=4, p=(0, 56, 172), rgb=(4.0, 3.3, 2.2), nr=10, fr=110),                            # 5 warm lamp over the reception
    dict(lsrc=4, p=(0, 64, 96), rgb=(3.0, 2.8, 2.4), nr=10, fr=90, type=1, aspd=2),               # 6 statue, a slow breathing light
    dict(lsrc=4, p=(-118, 26, 125), rgb=(4.0, 3.0, 1.8), nr=4, fr=46, type=10, aspd=4),           # 7 west passage: a failing bulb (flicker)
    dict(lsrc=4, p=(118, 26, 45), rgb=(3.0, 3.2, 4.0), nr=4, fr=46, type=12, aspd=20),            # 8 east passage: blinking strip light
    dict(lsrc=4, p=(0, 72, 222), rgb=(3.6, 3.0, 2.2), nr=10, fr=90),                             # 9 balcony
    dict(lsrc=4, p=(0, 50, 30), rgb=(3.2, 2.9, 2.4), nr=10, fr=100),                             # 10 entrance
]
FOG = (0x0E1016, 0., -420.)     # colour, near, far (signed camera z, as retail: 0/-115 in a small room)


def light_records():
    recs = [zero(rdx.LGT) for _ in range(4)]
    for L in LIGHTS:
        r = zero(rdx.LGT, flg=3, type=L.get('type', 0), aspd=L.get('aspd', 0), lsrc=L['lsrc'], spc=.5, dif=.5, amb=.05)
        r['r'], r['g'], r['b'] = L['rgb']
        if L['lsrc'] == 2:
            r['vx'], r['vy'], r['vz'] = L['v']
        else:
            r['px'], r['py'], r['pz'] = L['p']
            r['nr'], r['fr'] = L['nr'], L['fr']
            r['vy'] = -1.
        recs.append(r)
    return recs


def lights_for(areas, flr):
    """the hidlgt mask of a cut: the 3 point lights nearest its areas' middle stay, the other point lights hide"""
    cx = sum((a[0] + a[2]) / 2 for a in areas) / len(areas)
    cz = sum((a[1] + a[3]) / 2 for a in areas) / len(areas)
    cy = 10 + (UP if flr else 0)
    pts = sorted((math.dist((cx, cy, cz), L['p']), 4 + i) for i, L in enumerate(LIGHTS) if L['lsrc'] == 4)
    mask = [0] * 8
    for _, i in pts[3:]:
        mask[i >> 5] |= 0x80000000 >> (i & 31)
    return mask, [i for _, i in pts[:3]]


def cut_records(spheres):
    out = []
    for flr, areas, pos, at, pers in CUTS:
        ax, ay = cam_angles(pos, at)
        hid = [0] * 16
        for i, (c, rad, _) in enumerate(spheres):   # nodes wholly outside the view are never drawn from here: hide them
            fwd = [at[k] - pos[k] for k in range(3)]
            n = math.sqrt(sum(x * x for x in fwd))
            if sum((c[k] - pos[k]) * fwd[k] / n for k in range(3)) < -rad:
                hid[i >> 5] |= 0x80000000 >> (i & 31)
        hidlgt, _ = lights_for(areas, flr)
        cam = zero(rdx.CAM, flg=0x109, px=float(pos[0]), py=float(pos[1]), pz=float(pos[2]), ax=ax, ay=ay, pers=pers,
                   h=12., am_spd=.3, aa_spd=30, hidobj=hid, hidlgt=hidlgt, fog_col=FOG[0], fog_nr=FOG[1], fog_fr=FOG[2])
        xs = [a[0] for a in areas] + [a[2] for a in areas]
        zs = [a[1] for a in areas] + [a[3] for a in areas]
        out.append(dict(zero(rdx.CUT, flg=1, flr_no=flr, cx=min(xs), cz=min(zs), cw=max(xs) - min(xs), cd=max(zs) - min(zs)),
                        cam=[cam, dict(cam)], exd='00' * 256,
                        areas=[zero(rdx.CTAB, flr_no=flr, minx=float(a[0]), minz=float(a[1]), maxx=float(a[2]), maxz=float(a[3]))
                               for a in areas]))
    return out


# ---------------------------------------------------------------- triggers, floors, entries, script
TRIG_PC, TRIG_LOCKER, TRIG_UP, TRIG_DOWN = 0, 1, 2, 3   # pc/src/host/hub_room.h HUB_TRIG_*
NOT_PZ, NOT_MX, NOT_MZ, NOT_PX = 0x400, 0x800, 0x1000, 0x2000   # trigger attr: not usable facing +z / -x / -z / +x


def trigger_records():
    t = lambda **kw: zero(rdx.ATR, flg=1, **kw)
    cx0, cz0 = COUNTER[0], COUNTER[1]
    return [
        # the PC: examine from the hall side facing +z (the probe is 4.5 units ahead)
        t(type=3, attr=NOT_MX | NOT_MZ | NOT_PX, px=-6., pz=cz0 - 3, w=12., d=8.),
        # the lockers: examine facing -x
        t(type=3, attr=NOT_PZ | NOT_MZ | NOT_PX, px=LOCKERS[2] + 1, pz=LOCKERS[1] + 2, w=8., d=LOCKERS[3] - LOCKERS[1] - 4),
        # stairs up from the foot (facing +z: prm1 2) and down from the landing (facing -z: prm1 0); probe 0.75 ahead
        t(type=1, px=STAIR_X0 + 2, pz=STAIR_FOOT - 4, w=STAIR_X1 - STAIR_X0 - 4, d=8., prm0=0, prm1=2, prm2=STEPS),
        t(type=1, flr_no=1, py=UP, px=STAIR_X0 + 2, pz=STAIR_TOP, w=STAIR_X1 - STAIR_X0 - 4, d=8., prm0=1, prm1=0, prm2=STEPS),
    ]


def floor_records():
    f = lambda **kw: zero(rdx.ATR, flg=1, type=1, **kw)
    return [f(px=X0 - 30, pz=Z0, w=X1 - X0 + 60, d=Z1 - Z0, prm0=2),                     # stone
            f(flr_no=1, py=UP, px=X0, pz=STAIR_TOP, w=X1 - X0, d=Z1 - STAIR_TOP, prm0=1)]  # carpet


# scd0: BgmOn2 track 3 (the save room theme, as RM_1080's entry script), End; scd1: End
SCRIPTS = ['95030000' + '0000', '0000']


def room_json(hall):
    rev, boxes, spawns = hall
    W = walls()
    mesh = build_mesh()
    keys, groups = nodes(mesh)
    spheres = node_spheres(groups)
    j = {'format': 'recvx-room-1', 'budget': 'pc',
         'room': dict(w=10000., h=TOP, d=10000., flg=2, bak_col=0x080A0E, fog_col=FOG[0], fog_nr=FOG[1], fog_fr=FOG[2],
                      grand=[0., 0., 0., UP] + [0.] * 28, amb_rom=0, amb_chr=1, amb_obj=2, amb_itm=3,
                      amb_r=[.30, .42, .40, .40], amb_g=[.30, .42, .40, .40], amb_b=[.36, .48, .44, .44]),
         'cuts': cut_records(spheres), 'lights': light_records(), 'walls': wall_records(W),
         'triggers': trigger_records(), 'floors': floor_records(),
         'positions': [zero(rdx.POS, px=float(x), py=0., pz=float(z), ay=ay) for x, z, ay in spawns],
         'objects': [zero(rdx.ETTY) for _ in range(4)], 'items': [], 'enemies': [], 'effects': [],
         'routes': [], 'route_next': [], 'scripts': SCRIPTS}
    return j, mesh, groups, spheres, W


# ---------------------------------------------------------------- compile
def compile_room(hall=None):
    """-> (expanded room file with the donor table as its texture section, report dict)"""
    hall = hall or read_hall()
    j, mesh, groups, spheres, W = room_json(hall)
    j['room']['flg'] |= rdxbuild.ROOM_SLOPES   # (as every "pc" budget room; no slopes here)
    flags = {t: STRIP_ALPHA for t in ALPHA}
    model = rdxbuild.mesh_mlb(groups, len(TEXTURES), 'pc', flags)
    donors = struct.pack('<I', 0) + DONOR_MAGIC + struct.pack('<I', len(TEXTURES))
    donors += b''.join(struct.pack('<HBBI', r, l, k, GINDEX + i) for i, (_, r, l, k) in enumerate(TEXTURES))
    repl = {1: rdxbuild.table_blob([model]), 2: rdxbuild.table_blob([b'', b'', b'']),
            3: rdxbuild.table_blob([bytes.fromhex(s) for s in j['scripts']], alignment=2), 4: donors}
    data = rdxbuild.relayout(rdxbuild.blank_room(), j, repl, 'pc')
    data = bytearray(data)
    data[0x60:0x80] = b'recvx hub'.ljust(32, b'\0')   # author tag (a mods-only room in the teleport lists)
    data = bytes(data)
    rdxbuild.validate_authored(rdx.Room(data), True, 'pc')
    return data, dict(json=j, mesh=mesh, groups=groups, spheres=spheres, walls=W, hall=hall)


# ---------------------------------------------------------------- checks (docs/HUB.md 6.3 and 7.2 M1c)
BUDGET = dict(triangles=12000, nodes=96, node_triangles=2729, node_span=150, textures=64, alpha_textures=4,
              alpha_triangles=300, cuts=10, walls=120, expanded=3 << 20, point_lights_per_cut=3)


def check(data, info, verbose=False):
    """the budgets, clear entries and triggers, every walkable point of every box in a cut's view; -> (report, errors)"""
    j, groups, spheres, W = info['json'], info['groups'], info['spheres'], info['walls']
    rev, boxes, spawns = info['hall']
    err = []
    tris = sum(len(g) for g in groups)
    alpha = sum(1 for g in groups for t, _ in g if t in ALPHA)
    chunks = sum(len({t for t, _ in g}) for g in groups)
    spans = [2 * r for _, r, _ in spheres]
    verts = sum(len(pts) for *_, pts in spheres)
    rep = dict(triangles=tris, nodes=len(groups), chunks=chunks, vertices=verts, max_node_triangles=max(len(g) for g in groups),
               max_node_span=round(max(spans), 1), textures=len(TEXTURES), alpha_textures=len(ALPHA), alpha_triangles=alpha,
               cuts=len(j['cuts']), walls=len(j['walls']), lights=len(j['lights']), expanded=len(data), hall_rev=rev)
    for k, lim in [('triangles', 'triangles'), ('nodes', 'nodes'), ('max_node_triangles', 'node_triangles'),
                   ('max_node_span', 'node_span'), ('textures', 'textures'), ('alpha_textures', 'alpha_textures'),
                   ('alpha_triangles', 'alpha_triangles'), ('cuts', 'cuts'), ('walls', 'walls'), ('expanded', 'expanded')]:
        if rep[k] > BUDGET[lim]:
            err.append('%s %s over the budget %s' % (k, rep[k], BUDGET[lim]))
    # the expanded file with the donors' textures in it (all of them 256x256 8-bit at most: 66,816 bytes each)
    rep['expanded_with_textures_max'] = len(data) + 32 * len(TEXTURES) + 66816 * len(TEXTURES)
    if rep['expanded_with_textures_max'] > BUDGET['expanded']:
        err.append('expanded file with textures may exceed 3 MB')
    for flr, areas, *_ in CUTS:
        if len(lights_for(areas, flr)[1]) > BUDGET['point_lights_per_cut']:
            err.append('a cut keeps more than 3 point lights')
    # entries clear of every wall
    for i, (x, z, _) in enumerate(spawns):
        if not clear(x, z, 0, W):
            err.append('spawn %d at %d,%d is not clear' % (i, x, z))
        if not any(b[0] <= x <= b[2] and b[1] <= z <= b[3] and b[4] == 0 for b in boxes):
            err.append('spawn %d outside the hall bounds' % i)
    # triggers reachable: some clear standing point whose probe (4.5 / 0.75 ahead) lies in the trigger box
    for i, t in enumerate(j['triggers']):
        probe = 4.5 if t['type'] == 3 else 0.75
        ok = False
        for ay in range(0, 65536, 4096):
            if (t['attr'] >> 10) & (1 << (ay // 16384)) and ay % 16384 == 0:
                continue
            s, c = math.sin(ay * math.pi / 32768), math.cos(ay * math.pi / 32768)
            for gx in range(int(t['px']) - 12, int(t['px'] + t['w']) + 13):
                for gz in range(int(t['pz']) - 12, int(t['pz'] + t['d']) + 13):
                    px, pz = gx - probe * s, gz - probe * c
                    if t['px'] <= px <= t['px'] + t['w'] and t['pz'] <= pz <= t['pz'] + t['d'] and clear(gx, gz, t['flr_no'], W):
                        ok = True; break
                if ok: break
            if ok: break
        if not ok:
            err.append('trigger %d cannot be reached' % i)
    # every clear point of the walkable boxes: inside a cut area of its floor whose camera sees feet and head
    missing, seen, total, occl = [], 0, 0, {}
    occ = occluders()
    for b in boxes:
        flr = 1 if b[4] == UP and b[5] == UP else 0
        if b[4] != b[5]:
            continue   # the staircase: walked only by the stair animation
        for x in range(b[0], b[2] + 1, 2):
            for z in range(b[1], b[3] + 1, 2):
                if not clear(x, z, flr, W):
                    continue
                total += 1
                y = UP if flr else 0.
                # its cut, or near an area's edge the neighbour's (a switch waits until 1 unit past the edge: cut.c)
                near = [c for c in CUTS if c[0] == flr and any(a[0] - 2 <= x < a[2] + 2 and a[1] - 2 <= z < a[3] + 2 for a in c[1])]
                see = [c for c in near if view_ok(c[2], c[3], c[4], (x, y, z)) and view_ok(c[2], c[3], c[4], (x, y + 16.5, z))]
                cut = (see or near or [None])[0]
                if see:
                    seen += 1
                    k = CUTS.index(cut)
                    occl.setdefault(k, [0, 0])[1] += 1
                    if hidden(cut[2], (x, y + 15, z), occ):   # the head hidden behind a column, the counter, the statue
                        occl[k][0] += 1
                else:
                    missing.append((x, z, flr, 'no cut' if not cut else 'cut %d' % CUTS.index(cut)))
    rep['walk_points'] = total
    rep['walk_points_seen'] = seen
    rep['walk_points_occluded'] = sum(h for h, _ in occl.values())
    for k, (h, n) in sorted(occl.items()):
        if h > 0.10 * n:   # a fixed shot may lose the player's head behind a column for a few steps (retail does), not more
            err.append('cut %d: the player is hidden at %d of its %d points' % (k, h, n))
    if missing:
        err.append('%d of %d walkable points not seen by their cut, e.g. %s' % (len(missing), total, missing[:6]))
    # walkable boxes are reachable floor: their middles (ground and balcony) clear or the stairs
    if verbose:
        for i, (c, r, _) in enumerate(spheres):
            print('node %2d centre %s span %.0f triangles %d' % (i, tuple(round(x) for x in c), 2 * r, len(groups[i])))
    return rep, err


def donor_bytes_present(data, iso=None):
    """(offline, with the disc) whether any 64-byte run of a donor texture occurs in data: the shipped file must
    carry none (docs/HUB.md 6.5)"""
    args = argparse.Namespace(iso=iso)
    found = []
    for name, r, l, k in TEXTURES:
        room = rdx.load_room(args, str(r))
        t = rdx.texture_blocks(room)[l][1][k]
        payload = bytes(room.d[t['ofs']:t['ofs'] + t['size']])
        for o in range(0, len(payload) - 64, 997):
            if payload[o:o + 64] in data and len(set(payload[o:o + 64])) > 4:
                found.append(name); break
    return found


def with_textures(data, iso=None):
    """the room as the game builds it at hub entry (hub_room.c): the donors' TIM2s, Gindex renumbered, as the
    one texture list of the room model"""
    args = argparse.Namespace(iso=iso)
    hed4 = rdx.u32(data, 0x20)
    if data[hed4 + 4:hed4 + 8] != DONOR_MAGIC:
        raise ValueError('no donor table')
    n = rdx.u32(data, hed4 + 8)
    out = bytearray(struct.pack('<II', 1, hed4 + 16) + bytes(8))
    for i in range(n):
        r, l, k, g = struct.unpack_from('<HBBI', data, hed4 + 12 + 8 * i)
        room = rdx.load_room(args, '%04d' % r)
        t = rdx.texture_blocks(room)[l][1][k]
        h = room.d[t['ofs']:t['ofs'] + 0xD0]
        if t['type'] not in (4, 5) or 5 <= h[0x90] <= 8:
            raise ValueError('donor %d:%d:%d is not an own-CLUT 4/8-bit TIM2' % (r, l, k))
        p = bytearray(room.d[t['ofs']:t['ofs'] + t['size']])
        struct.pack_into('<I', p, 8, g)
        out += struct.pack('<4sI24x', b'TIM2', len(p)) + p
    out += struct.pack('<i28x', -1)
    return bytes(data[:hed4]) + bytes(out)


def write_obj(mesh, groups, d):
    d.mkdir(parents=True, exist_ok=True)
    lines, n = ['mtllib hub.mtl'], 0
    for i, g in enumerate(groups):
        lines.append('o node%d' % i)
        for t, f in g:
            lines.append('usemtl tex%d' % t)
            for p, uv in f:
                lines += ['v %g %g %g' % p, 'vt %g %g' % (uv[0], 1 - uv[1])]
            lines.append('f %d/%d %d/%d %d/%d' % (n + 1, n + 1, n + 2, n + 2, n + 3, n + 3))
            n += 3
    (d / 'hub.obj').write_text('\n'.join(lines) + '\n')
    (d / 'hub.mtl').write_text(''.join('newmtl tex%d\n# %s %d:%d:%d\n' % (i, *t) for i, t in enumerate(TEXTURES)))


def c_array(data):
    rows = [', '.join('%d' % b for b in data[i:i + 24]) for i in range(0, len(data), 24)]
    return ('/* generated by pc/tools/hub/build_hub.py from our own geometry: the hub room RM_1900 without textures\n'
            '   (its texture section is a donor table resolved from the player\'s disc, pc/src/host/hub_room.c) */\n'
            '#include <stddef.h>\nconst unsigned char hub_room_bin[] = {\n' + ',\n'.join(rows) + '\n};\n'
            'const size_t hub_room_bin_size = sizeof(hub_room_bin);\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--bin'); ap.add_argument('--c'); ap.add_argument('--mods'); ap.add_argument('--iso')
    ap.add_argument('--obj'); ap.add_argument('--report', action='store_true'); ap.add_argument('-v', action='store_true')
    a = ap.parse_args()
    data, info = compile_room()
    rep, err = check(data, info, a.v)
    if a.report or err:
        for k, v in rep.items():
            print('%-26s %s' % (k, v))
    if err:
        sys.exit('build_hub.py: ' + '\n  '.join(err))
    if a.bin:
        Path(a.bin).write_bytes(data)
    if a.c:
        p = Path(a.c); tmp = p.with_suffix('.tmp'); tmp.write_text(c_array(data)); tmp.replace(p)
    if a.obj:
        write_obj(info['mesh'], info['groups'], Path(a.obj))
    if a.mods:
        full = with_textures(data, a.iso)
        Path(a.mods).mkdir(parents=True, exist_ok=True)
        (Path(a.mods) / 'RM_1900.RDX').write_bytes(rdx.compress(full))
        (Path(a.mods) / 'RM_1900.SPQ.key').write_text('1080\n')
        print('RM_1900.RDX: %d bytes expanded; donor bytes in the shipped file: %s' % (len(full), donor_bytes_present(data, a.iso) or 'none'))


if __name__ == '__main__':
    main()
