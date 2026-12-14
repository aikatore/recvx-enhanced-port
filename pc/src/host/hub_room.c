/* The co-op hub's room (hub_room.h, docs/HUB.md 6).
 *
 * At hub entry the disc's RM_5820 is read and expanded (actor_room_file: the disc's room files, never the mods
 * folder's or a BioRand pack's), copied, changed in place by hub_room_patch (record and script bytes only: no
 * section moves, so every offset of the file stays valid) and wrapped as an all-literal PRS stream, the form the
 * loader expects (system.c: pc_prs_decode; 12.5 % larger, no compressor). adx.c then gives the game that copy from
 * memory for RM_1900.RDX while the hub is on. Nothing is written anywhere, the repository carries no byte of it. */
#include "hub_room.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "pc_parse.h"
#include "fileio.h"
#include "../net/coop_proto.h"   /* coop_insn_len_raw: the room script instructions' lengths */
#include "../net/hub_client.h"   /* g_hub.seed: this install's secret, the saved copy's key */
#include "../net/rdv_proto.h"    /* rdv_random */
#include "monocypher.h"
void settings_save_later(void);

void host_log(const char* fmt, ...);
const unsigned char* actor_room_file(int rm, int* len, unsigned char** scratch, int* cap);   /* actor_glue.c */

/* ---------------------------------------------------------------- the hub version (pure) */
#define ROM_PTR(k) (4 * (k))            /* ROM_WORK: 16 section offsets, then (at 0x80) the counts */
#define ROM_CNT(k) (0x80 + 4 * (k))
enum { P_ETC = 7, C_ENE = 2, C_ITM = 4, C_ETC = 7 };
#define ATR_SIZE 0x24                   /* ATR_WORK: flg u8 at 0, type u8 at 1 */

/* ---------------------------------------------------------------- the repair of the hall (pure)
 * RM_5820 shows the hall after Alexia's fight: debris on the floor, a broken pillar, the east gallery's floor, rails and
 * side stair broken, the main stairs closed by a wall. The hall is mirror-symmetric about x = 70, so the hub's copy is
 * repaired from its own intact west side: the broken room-model nodes are hidden, intact west nodes are drawn again on
 * the east (a node's model repointed, its transform mirrored: x -> 140 - x, scale -1 on x; the renderers cull by the
 * transformed normal, so a mirror draws right), nodes with an intact west and a broken east half are split (the strips
 * of the broken half dropped in place, the intact half's strips written as a new model into the room of a hidden
 * node), and walls, triggers and two cut masks are changed to match (the stairs open, the debris walls gone). Only
 * for the disc's exact file (size and FNV-1a hash): another revision gets the hall as it is.
 * Numbers below: indices of RM_5820's room-model nodes, walls, triggers and cuts (docs/HUB.md 6.2). */
#define REPAIR_SIZE 6516600u
#define REPAIR_FNV 0xECEDA755u
#define NODE_SIZE 0x34   /* NJS_CNK_OBJECT: evalflags u32, model s32, pos 3f, ang 3s32, scl 3f, child, sibling */

static uint32_t fnv1a(const unsigned char* p, uint32_t n)
{
    uint32_t h = 0x811C9DC5u;
    while (n--) h = (h ^ *p++) * 0x01000193u;
    return h;
}
static void put32(unsigned char* p, uint32_t v) { memcpy(p, &v, 4); }   /* (little-endian hosts, as the game) */
static void putf(unsigned char* p, float v) { memcpy(p, &v, 4); }
static float getf(const unsigned char* p) { float v; memcpy(&v, p, 4); return v; }

typedef struct { unsigned char* f; uint32_t n, top, nodes; float vx[8192][3]; unsigned char vok[8192]; } Mlb;

static unsigned char* node(Mlb* m, int k) { return m->f + m->nodes + NODE_SIZE * k; }

/* the world positions of model `mo`'s vertices (vertex chunk 51, as every room model), moved by t */
static int verts(Mlb* m, uint32_t mo, const float* t)
{
    uint32_t p = m->top + pc_rd32(m->f + m->top + mo);
    memset(m->vok, 0, sizeof m->vok);
    while (pc_range_ok(p, 8, m->n) && m->f[p] != 0xFF) {
        uint32_t words = pc_rd16(m->f + p + 2), first = pc_rd16(m->f + p + 4), cnt = pc_rd16(m->f + p + 6), k;
        if (m->f[p] != 51 || first + cnt > 8192 || !pc_range_ok(p + 64, 32 * (uint64_t)cnt, m->n)) return 0;
        for (k = 0; k < cnt; k++) {
            const unsigned char* v = m->f + p + 64 + 32 * k;
            m->vx[first + k][0] = getf(v) + t[0]; m->vx[first + k][1] = getf(v + 4) + t[1]; m->vx[first + k][2] = getf(v + 8) + t[2];
            m->vok[first + k] = 1;
        }
        p += 4 + 4 * words;
    }
    return 1;
}

enum { K_X82, M_X60, K_FLOOR, M_FLOOR, K_WALL, M_WALL };   /* which triangles a rebuilt strip list keeps */
static int keep(Mlb* m, int how, const unsigned short* ix)
{
    float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f };
    int i, k;
    for (i = 0; i < 3; i++) {
        if (ix[i] >= 8192 || !m->vok[ix[i]]) return 0;
        for (k = 0; k < 3; k++) { if (m->vx[ix[i]][k] < lo[k]) lo[k] = m->vx[ix[i]][k]; if (m->vx[ix[i]][k] > hi[k]) hi[k] = m->vx[ix[i]][k]; }
    }
    switch (how) {
    case K_X82: return hi[0] <= 82.01f;                        /* the source: all but the broken east */
    case M_X60: return hi[0] <= 60.01f && !(lo[0] >= 57.99f);  /* its mirror: the west part */
    case K_FLOOR: return !(lo[0] >= 79.99f && hi[2] <= 60.01f);   /* the floor: the scorched east tiles out */
    case M_FLOOR: return hi[0] <= 60.01f && hi[2] <= 60.01f;   /* ... drawn as the west's mirror */
    case K_WALL: return !(lo[1] >= 53.9f && lo[2] >= 59.9f);   /* the east wall: its cracked upper south part out */
    default: return lo[1] >= 53.9f && lo[2] >= 59.9f;          /* ... the west wall's same part mirrored */
    }
}

/* the strip list (plist) at p rebuilt into out with the triangles `how` keeps (each kept run of a strip a strip of
   its own, its winding kept); the size, 0 if the list is not what the room models have (type 66 strips, no user data) */
static uint32_t rebuild(Mlb* m, uint32_t p, int how, unsigned char* out, uint32_t cap)
{
    uint32_t o = 0;
    for (;;) {
        unsigned t;
        uint32_t len;
        if (!pc_range_ok(p, 4, m->n)) return 0;
        t = m->f[p];
        len = t < 8 || t == 255 ? 2 : t < 16 ? 4 : 4 + 2 * (uint32_t)pc_rd16(m->f + p + 2);
        if (!pc_range_ok(p, len, m->n) || o + len + 8 > cap) return 0;
        if (t >= 64 && t < 76) {
            uint32_t q = p + 6, s, ns = pc_rd16(m->f + p + 4), o0 = o, nnew = 0;
            if (t != 66 || ns >> 14) return 0;
            o += 6;
            for (s = 0; s < (ns & 0x3FFF); s++) {
                int cnt = (int16_t)pc_rd16(m->f + q), rev = cnt < 0, n = rev ? -cnt : cnt, i = 0, j, k;
                const unsigned char* v = m->f + q + 2;
                unsigned short ix[3];
                q += 2 + 6 * (uint32_t)n;
                if (q > p + len) return 0;
                while (i < n - 2) {
                    for (k = 0; k < 3; k++) ix[k] = pc_rd16(v + 6 * (i + k));
                    if (!keep(m, how, ix)) { i++; continue; }
                    for (j = i; j + 1 < n - 2; j++) {
                        for (k = 0; k < 3; k++) ix[k] = pc_rd16(v + 6 * (j + 1 + k));
                        if (!keep(m, how, ix)) break;
                    }
                    if (o + 2 + 6 * (uint32_t)(j + 3 - i) + 8 > cap) return 0;
                    {   /* a run starting at an odd triangle turns the strip's winding */
                        int16_t c = (int16_t)(j + 3 - i);
                        if (rev ^ (i & 1)) c = (int16_t)-c;
                        memcpy(out + o, &c, 2);
                    }
                    memcpy(out + o + 2, v + 6 * i, 6 * (size_t)(j + 3 - i));
                    o += 2 + 6 * (uint32_t)(j + 3 - i);
                    nnew++;
                    i = j + 1;
                }
            }
            if (!nnew) { o = o0; p += len; continue; }
            if ((o - o0) % 4) { out[o] = out[o + 1] = 0; o += 2; }   /* (4-byte chunks, as retail pads them) */
            out[o0] = (unsigned char)t; out[o0 + 1] = m->f[p + 1];
            out[o0 + 2] = (unsigned char)((o - o0 - 4) / 2); out[o0 + 3] = (unsigned char)((o - o0 - 4) / 2 >> 8);
            out[o0 + 4] = (unsigned char)nnew; out[o0 + 5] = (unsigned char)(nnew >> 8);
        } else {
            memcpy(out + o, m->f + p, len);
            o += len;
            if (t == 255) return o;
        }
        p += len;
    }
}

static int repaired;   /* the last file patched (or loaded saved) was the disc's RM_5820, now repaired */
static int hub_room_repair(unsigned char* f, uint32_t n)
{
    static Mlb mlb;
    static unsigned char buf[16384];
    static const int hide[] = { 22, 67, 75, 76, 78, 79, 92, 95, 99 };
    static const struct { int slot, src; float scl[3], pos[3]; } mirror[] = {   /* pos: under node 66 (moved by its pos) */
        { 93, 4, { -1, 1, 1 }, { 70, 0, 0 } }, { 86, 14, { -1, 1, 1 }, { 70, 0, 0 } }, { 80, 18, { -1, 1, 1 }, { 70, 0, 0 } },
        { 83, 20, { -1, 1, 1 }, { 70, 0, 0 } }, { 84, 30, { -1, 1, 1 }, { 70, 0, 0 } }, { 87, 11, { -1, 1, 1 }, { 70, 0, 0 } },
        { 85, 19, { -1, 1, 1 }, { 70, 0, 0 } },
        { 81, 41, { 1, 1, -1 }, { -70, 0, 0 } }, { 82, 37, { 1, 1, -1 }, { -70, 0, 0 } }, { 88, 43, { 1, 1, -1 }, { -70, 0, 0 } },   /* (the arcade, turned in the room) */
    };
    static const struct { int slot, src, cut, keep_how, mir_how; } split[] = {   /* cut: the node whose strips lose the broken part */
        { 91, 66, 66, K_X82, M_X60 }, { 77, 98, 98, K_X82, M_X60 }, { 70, 97, 97, K_X82, M_X60 }, { 72, 96, 96, K_X82, M_X60 },
        { 71, 90, 90, K_X82, M_X60 }, { 73, 89, 89, K_X82, M_X60 }, { 74, 23, 23, K_X82, M_X60 }, { 69, 0, 0, K_FLOOR, M_FLOOR },
        { 68, 47, 94, K_WALL, M_WALL },
    };
    Mlb* m = &mlb;
    uint32_t h1, base, k, scr, scr_end, h0, walp, etcp, cutp;
    float p66[3], zero[3] = { 0, 0, 0 };
    if (n != REPAIR_SIZE || fnv1a(f, n) != REPAIR_FNV) return 0;
    m->f = f; m->n = n;
    h1 = pc_rd32(f + 0x14); base = pc_rd32(f + h1);   /* the room model, the model table's first entry */
    m->top = base + pc_rd16(f + base + 4);
    m->nodes = m->top + pc_rd32(f + base + 12);
    for (k = 0; k < 3; k++) p66[k] = getf(node(m, 66) + 8 + 4 * k);
    /* scratch for the new models: node 95's vertices and strips (it is hidden) */
    {
        uint32_t mo = (uint32_t)pc_rd32(node(m, 95) + 4);
        scr = m->top + pc_rd32(f + m->top + mo);
        scr_end = m->top + pc_rd32(f + m->top + mo + 4);
        while (f[scr_end] != 0xFF) { unsigned t = f[scr_end]; scr_end += t < 8 ? 2 : t < 16 ? 4 : 4 + 2 * pc_rd16(f + scr_end + 2); }
        scr_end += 2;
    }
    /* the splits first (they read the source models before anything changes them) */
    for (k = 0; k < sizeof split / sizeof split[0]; k++) {
        uint32_t mo = (uint32_t)pc_rd32(node(m, split[k].src) + 4), pl, len, hdr;
        float t[3];
        int i;
        for (i = 0; i < 3; i++) t[i] = split[k].src == 66 ? p66[i] : 0;   /* (66 is the one placed by a pos) */
        if (split[k].cut != split[k].src) {   /* the broken node is another than the mirror's source */
            uint32_t mc = (uint32_t)pc_rd32(node(m, split[k].cut) + 4);
            if (!verts(m, mc, zero) || !(len = rebuild(m, pl = m->top + pc_rd32(f + m->top + mc + 4), split[k].keep_how, buf, sizeof buf))) return -1;
            memcpy(f + pl, buf, len);
        } else {
            if (!verts(m, mo, t) || !(len = rebuild(m, pl = m->top + pc_rd32(f + m->top + mo + 4), split[k].keep_how, buf, sizeof buf))) return -1;
            memcpy(f + pl, buf, len);   /* (never longer than it was: triangles only dropped) */
        }
        if (!verts(m, mo, t) || !(len = rebuild(m, m->top + pc_rd32(f + m->top + mo + 4), split[k].mir_how, buf, sizeof buf))) return -1;
        scr = (scr + 3) & ~3u;
        hdr = scr;
        if (scr + 24 + len > scr_end) return -1;
        memcpy(f + hdr, f + m->top + mo, 24);   /* the source's model: its vertices, centre and radius */
        put32(f + hdr + 4, hdr + 24 - m->top);    /* ... with the new strips */
        memcpy(f + hdr + 24, buf, len);
        scr = hdr + 24 + len;
        {
            unsigned char* o = node(m, split[k].slot);
            put32(o, (pc_rd32(o) & 0x10) | 0x2);
            put32(o + 4, hdr - m->top);
            putf(o + 8, split[k].src == 66 ? 0 : 70); putf(o + 12, split[k].src == 66 ? 0 : -p66[1]); putf(o + 16, split[k].src == 66 ? 0 : -p66[2]);
            memset(o + 20, 0, 12);
            putf(o + 32, -1); putf(o + 36, 1); putf(o + 40, 1);
        }
    }
    for (k = 0; k < sizeof hide / sizeof hide[0]; k++) {   /* hidden: no model (a cut's mask would show it again) */
        unsigned char* o = node(m, hide[k]);
        put32(o, pc_rd32(o) | 0x8);
        put32(o + 4, 0xFFFFFFFFu);
    }
    {   /* the broken pillar: pillar 61 moved 65 to +x; the broken inner rail: rail 21 turned about (70, 47.5) */
        unsigned char *o = node(m, 57), *s = node(m, 61);
        put32(o, 0x14); memcpy(o + 4, s + 4, 4); putf(o + 8, getf(s + 8) + 65); memcpy(o + 12, s + 12, 20);
        o = node(m, 16); s = node(m, 21);
        put32(o, 0x14); memcpy(o + 4, s + 4, 4); putf(o + 8, 140); putf(o + 12, 0); putf(o + 16, 95);
        put32(o + 20, 0); put32(o + 24, 32768); put32(o + 28, 0);
    }
    for (k = 0; k < sizeof mirror / sizeof mirror[0]; k++) {   /* whole west nodes mirrored onto the east */
        unsigned char *o = node(m, mirror[k].slot), *s = node(m, mirror[k].src);
        int i;
        put32(o, (pc_rd32(o) & 0x10) | 0x2);
        memcpy(o + 4, s + 4, 4);
        for (i = 0; i < 3; i++) { putf(o + 8 + 4 * i, mirror[k].pos[i] - (i ? p66[i] : 0)); putf(o + 32 + 4 * i, mirror[k].scl[i]); }
        memset(o + 20, 0, 12);
    }
    /* records: walls, triggers (ROM_WORK pointers 6 walls, 7 triggers, 0 cuts) */
    h0 = pc_rd32(f + 0x10);
    walp = pc_rd32(f + h0 + 4 * 6); etcp = pc_rd32(f + h0 + 4 * 7); cutp = pc_rd32(f + h0);
#define WAL(i) (f + walp + ATR_SIZE * (i))
#define ATR(p, fl, ty, fn, x, y, z, w, h, d) do { unsigned char* a_ = (p); memset(a_, 0, ATR_SIZE); a_[0] = (fl); a_[1] = (ty); a_[3] = (unsigned char)(fn); \
        putf(a_ + 8, x); putf(a_ + 12, y); putf(a_ + 16, z); putf(a_ + 20, w); putf(a_ + 24, h); putf(a_ + 28, d); } while (0)
    {
        static const int off[] = { 71, 20, 23, 34 };   /* the stairs' blocker, a debris slope, the gallery hole's edges */
        for (k = 0; k < 4; k++) WAL(off[k])[0] = 0;
    }
    ATR(WAL(22), 1, 0, 0, 59.5f, 0, 15, 21, 26, 3);    /* (debris) -> the back of the niche under the landing (where the
                                                           cocoon lies in the story, its own cut 6): the niche open, the
                                                           hollow under the main stairs behind it closed */
    ATR(WAL(16), 1, 1, 1, 82, 32, 14.5f, 6, 10, 2);    /* (debris) -> the east side stair's rails, as walls 42..44 west */
    ATR(WAL(17), 1, 1, 1, 88, 32, 14.5f, 6, 14, 2);
    ATR(WAL(18), 1, 1, 1, 94, 32, 14.5f, 6, 18, 2);
    ATR(WAL(21), 1, 0, 2, 89, 44, 38.5f, 2, 12, 2);    /* (debris) -> the two gallery posts back */
    ATR(WAL(58), 1, 0, 2, 118.5f, 44, 54.5f, 2, 12, 2);
    putf(WAL(8) + 24, 38);                              /* the pillar whole again */
    putf(WAL(35) + 24, 38);
    putf(WAL(49) + 8, 49); putf(WAL(49) + 20, 92.5f);   /* the gallery's front rail closed */
    putf(WAL(25) + 20, 100);
    putf(WAL(48) + 8, 118.5f); putf(WAL(48) + 20, 2);
    putf(WAL(52) + 8, 80.5f); putf(WAL(52) + 20, 40);
    putf(WAL(50) + 8, 96); putf(WAL(50) + 20, 2); putf(WAL(50) + 16, 0); putf(WAL(50) + 28, 14.5f);   /* stair-top lips */
    putf(WAL(53) + 8, 87); putf(WAL(53) + 20, 2); putf(WAL(53) + 16, 0); putf(WAL(53) + 28, 14.5f);
    putf(WAL(55) + 8, 100); putf(WAL(55) + 20, 40); putf(WAL(55) + 16, 0); putf(WAL(55) + 28, 16.5f);
    putf(WAL(54) + 20, 141);
    putf(WAL(19) + 8, 80.5f); putf(WAL(19) + 16, 10.5f); putf(WAL(19) + 20, 8); putf(WAL(19) + 28, 5); putf(WAL(19) + 24, 30);
#undef WAL
    /* triggers: the east side stair's pair (up from the landing facing +x, down from the gallery facing -x; prm3 the
       partner), the west pair's partner fixed (trigger 4's is 5) */
    {
        unsigned char* t = f + etcp + ATR_SIZE * 1;
        ATR(t, 1, 1, 1, 83, 32, 2, 6, 0, 10.5f); t[32] = 0; t[33] = 1; t[34] = 6; t[35] = 6;
        t = f + etcp + ATR_SIZE * 6;
        ATR(t, 1, 1, 2, 96, 44, 2, 6, 0, 10.5f); t[32] = 1; t[33] = 3; t[34] = 6; t[35] = 1;
        f[etcp + ATR_SIZE * 4 + 35] = 5;
    }
#undef ATR
    {   /* cut masks: the mirrored east front rail and post hide where the west ones do (cam[0] and cam[1] hidobj word 2) */
        static const struct { int cut; uint32_t old, now; } mask[] = { { 0, 0x00008002u, 0x00000502u }, { 2, 0x13739392u, 0x10130502u } };
        int c, cam;
        for (c = 0; c < 2; c++)
            for (cam = 0; cam < 2; cam++) {
                unsigned char* w = f + cutp + 0x2A8 * mask[c].cut + 0x20 + 0xC4 * cam + 88 + 8;
                if (pc_rd32(w) == mask[c].old) put32(w, mask[c].now);
            }
    }
    return 1;
}

/* ---------------------------------------------------------------- the lobby's light (pure)
 * RM_5820 is lit for the end of a boss fight: a grey ambient (0.4 the room, 0.3 the characters), a dim blue fill light,
 * its fires and sconces flickering at random (light types 4 and 5: +-25 / +-50 % each frame by rand()), a cold blue-grey
 * fog from the camera itself to 140..310 units, and a dark vignette on three cuts. The hub's copy keeps the hall and its
 * own lights (where they are, their colours, which cut shows which) and makes it a lit, warm lobby (HUB.md 6.2b):
 *   ambients: the room, objects and items 0.4 grey -> warm 0.60/0.56/0.51 (slot 0); the characters (the player and
 *     every ghost, hub_ghost.c sets it too) 0.3 grey -> 0.56/0.52/0.48 (slot 1), so faces and name tags read;
 *   lights 4..: the random flicker becomes a slow sine pulse (type 1, +-12.5 % around 87.5 %, one of three periods,
 *     1.4..4.3 s, so they do not breathe together), the point lights a third brighter and reaching a quarter farther;
 *     the directional fill (the first one on wins) a soft warm light instead of the dim blue;
 *   fog: the same near start, its far end twice as far, a warm haze colour (the room's and each cut camera's), so depth
 *     still fades but the hall is not swallowed; it scales with the Fog Intensity setting as any room's (100 % = this);
 *   vignette (fil_no 2): cut 0's 0x2F alpha down to the other cuts' 0x1F.
 * Only for a room with RM_5820's record counts (9 cuts, 27 lights); anything else keeps its light. 1 changed, 0 not. */
#define LGT_SIZE 0xE0
#define CUT_SIZE 0x2A8
#define CAM_SIZE 0xC4
static int hub_room_light(unsigned char* f, uint32_t n, uint32_t h0)
{
    static const float amb[3][2] = { { 0.60f, 0.56f }, { 0.56f, 0.52f }, { 0.51f, 0.48f } };   /* r g b of slots 0, 1 */
    uint32_t cutp = pc_rd32(f + h0), lgtp = pc_rd32(f + h0 + 4), k, c;
    unsigned char* r = f + h0;
    if (pc_rd32(f + h0 + ROM_CNT(0)) != 9 || pc_rd32(f + h0 + ROM_CNT(1)) != 27 || !pc_range_ok(h0, 0x3EC, n) ||
        !pc_range_ok(cutp, 9 * CUT_SIZE, n) || !pc_range_ok(lgtp, 27 * LGT_SIZE, n))
        return 0;
    for (k = 0; k < 3; k++) { putf(r + 0x3BC + 16 * k, amb[k][0]); putf(r + 0x3BC + 16 * k + 4, amb[k][1]); }
    put32(r + 0x108, 0x443D36u);                                  /* the room's fog (first person): warm, twice as far */
    putf(r + 0x110, 2 * getf(r + 0x110));
    for (k = 4; k < 27; k++) {
        unsigned char* l = f + lgtp + LGT_SIZE * k;
        uint32_t type = pc_rd32(l + 4), src = pc_rd32(l + 24);
        int i;
        if (type == 4 || type == 5) { put32(l + 4, 1); put32(l + 8, 1 + k % 3); }   /* (aspd: a half sine in 128/aspd frames) */
        if (src == 4) {
            for (i = 0; i < 3; i++) putf(l + 76 + 4 * i, 1.33f * getf(l + 76 + 4 * i));
            putf(l + 92, 1.25f * getf(l + 92));
        } else if (src == 2) {
            putf(l + 76, 0.30f); putf(l + 80, 0.27f); putf(l + 84, 0.22f);
        }
    }
    for (c = 0; c < 9; c++)
        for (k = 0; k < 2; k++) {
            unsigned char* m = f + cutp + CUT_SIZE * c + 0x20 + CAM_SIZE * k;
            put32(m + 184, 0x443D36u);
            putf(m + 192, 2 * getf(m + 192));
            if (m[81] == 2 && m[82] > 0x1F) m[82] = 0x10 | (m[82] & 0xF);
        }
    return 1;
}

int hub_room_patch(unsigned char* f, uint32_t n, unsigned char* effs, char* why, size_t whyn)
{
    uint32_t h0, h3, h4, etcp, etc_n, ene_n, itm_n, s0, s1, end, first, i, k, need, neff;
    unsigned char* p;
    if (n < 0x80 || pc_rd32(f) != 0x41200000u) { snprintf(why, whyn, "not a room file"); return -1; }   /* (ver 10.0) */
    h0 = pc_rd32(f + 0x10); h3 = pc_rd32(f + 0x1C); h4 = pc_rd32(f + 0x20);
    if (!pc_range_ok(h0, 0xC0, n) || !pc_range_ok(h3, 8, n) || h4 > n || h3 >= h4) { snprintf(why, whyn, "damaged header"); return -1; }
    etcp = pc_rd32(f + h0 + ROM_PTR(P_ETC)); etc_n = pc_rd32(f + h0 + ROM_CNT(C_ETC));
    ene_n = pc_rd32(f + h0 + ROM_CNT(C_ENE)); itm_n = pc_rd32(f + h0 + ROM_CNT(C_ITM));
    if (etc_n > 256 || ene_n > 128 || itm_n > 32 || !pc_range_ok(etcp, (uint64_t)etc_n * ATR_SIZE, n)) { snprintf(why, whyn, "damaged records"); return -1; }
    /* (before the trigger loop below: the repair's new stair triggers stay on) */
    if ((repaired = hub_room_repair(f, n)) < 0) { snprintf(why, whyn, "the hall's repair did not fit this file"); return -1; }
    hub_room_light(f, n, h0);
    /* the script table at hed03: offsets from hed03, the first code offset ends it (word 0 scd0, word 1 scd1) */
    first = pc_rd32(f + h3);
    if (first < 8 || first % 4 || !pc_range_ok(h3, first, h4)) { snprintf(why, whyn, "damaged script table"); return -1; }
    s0 = h3 + first;
    s1 = h3 + pc_rd32(f + h3 + 4);
    for (end = h4, i = 0; i < first / 4; i++) {   /* scd0's room: up to the next script (or the section's end) */
        uint32_t o = h3 + pc_rd32(f + h3 + 4 * i);
        if (o > s0 && o < end) end = o;
    }
    {   /* every effect a script of the room switches (EffDispSet, op 0x43: effect, 0 hide / 1 show) belongs to its story
           (RM_5820: the blood and debris of the fight, shown and hidden by its events): hidden in the hub (effs[k] = 1; the
           glue hides them at the room's set-up, extras_glue.c). The effects no script touches (the room's lasting look)
           stay as the records have them. A linear sweep of each script (all 205
           retail rooms' scripts sweep cleanly, docs/modding/ROOM_FORMAT.md); an unknown op ends that script's sweep. */
        uint32_t q, e, lim;
        int len;
        memset(effs, 0, 256);
        for (i = 0; i < first / 4; i++) {
            q = h3 + pc_rd32(f + h3 + 4 * i);
            for (lim = h4, k = 0; k < first / 4; k++) {   /* up to the next script */
                e = h3 + pc_rd32(f + h3 + 4 * k);
                if (e > q && e < lim) lim = e;
            }
            for (; q + 4 <= lim && (len = coop_insn_len_raw(f + q)) > 0 && q + (uint32_t)len <= lim; q += (uint32_t)len)
                if (f[q] == 0x43) effs[f[q + 1]] = 1;
        }
        for (neff = 0, k = 0; k < 256; k++) neff += effs[k];
    }
    need = 4 + 4 * (ene_n + itm_n) + 2;
    if (end - s0 < need || !pc_range_ok(s1, 2, h4)) { snprintf(why, whyn, "its scripts are too short"); return -1; }
    /* scd0: BgmOn2 3 (op 149: track, two operands 0, as RM_1080), every enemy and item hidden
       (InitModelSet, op 36: class 1 enemy / 3 item, record, 0 hide), End (op 0). Nothing else of the room's entry runs:
       no events (EvtOn), no cutscene (CineSet), no story flags; the room's lights and fog stay as its records have them. */
    p = f + s0;
    *p++ = 0x95; *p++ = 3; *p++ = 0; *p++ = 0;
    for (k = 0; k < ene_n; k++) { *p++ = 0x24; *p++ = 1; *p++ = (unsigned char)k; *p++ = 0; }
    for (k = 0; k < itm_n; k++) { *p++ = 0x24; *p++ = 3; *p++ = (unsigned char)k; *p++ = 0; }
    *p++ = 0; *p = 0;
    f[s1] = f[s1 + 1] = 0;   /* scd1: End (no per-frame story logic) */
    /* triggers: the stairs and steps stay, the rest (doors, examine texts and events, pickups) off */
    for (i = 0; i < etc_n; i++) {
        unsigned char* t = f + etcp + i * ATR_SIZE;
        if (t[1] != 1 && t[1] != 2) t[0] &= (unsigned char)~0x1;
    }
    return (int)neff;
}

/* ---------------------------------------------------------------- serving */
/* ---------------------------------------------------------------- the saved copy (HUB.md 6.2)
   Made once from the disc, the hub's room is kept in the data folder beside the imports (import_base_dir()/hub/RM_1900.hub;
   generated on the player's machine only, as an import): a 300-byte header, then the hub's version of the room file as
   expanded. Header (little-endian): "RVXHUBRM", the build (HUB_ROOM_BUILD), the source's size and FNV-1a 64 hash, the
   size and MAC of what follows, the count of hidden effects, the repair flag, the 256 effect flags. Used only when the
   build and the source (the disc's RM_5820 as read now) match and the MAC checks; anything else (an older build, another
   disc, a short or damaged file, one made elsewhere) is made again from the disc and the file replaced (pc_save_file: a
   temporary file renamed over it). A folder that cannot be written: the room is made in memory each run, as before.
   The MAC (cache_mac) is keyed with this install's secret (derived from hub_identity's seed): a file someone shares or
   crafts never checks, so only a room this game made reaches the retail loader. No seed yet (the first hub entry ever):
   drawn here, as the first hub contact would. */
#define HUB_ROOM_BUILD 4        /* (2: the lobby's light; 3: the niche under the landing open; 4: the keyed MAC) bump when hub_room_patch / hub_room_repair change what they make (saved copies made again) */
#define CACHE_HEAD 300
void import_base_dir(char* out, int n);   /* import.c: the imports' folder (ini import_dir, else <mods>/import) */

uint64_t hub_room_hash(const unsigned char* p, uint32_t n)
{
    uint64_t h = 0xCBF29CE484222325ull;
    while (n--) h = (h ^ *p++) * 0x100000001B3ull;
    return h;
}

/* BLAKE2b keyed, 8 bytes, over the header (its own MAC field zero) and the room */
static uint64_t cache_mac(const unsigned char key[32], const unsigned char* head, const unsigned char* room, uint32_t n)
{
    crypto_blake2b_ctx x;
    unsigned char h[CACHE_HEAD], m[8];
    uint64_t r;
    memcpy(h, head, CACHE_HEAD);
    memset(h + 36, 0, 8);
    crypto_blake2b_keyed_init(&x, 8, key, 32);
    crypto_blake2b_update(&x, h, CACHE_HEAD);
    crypto_blake2b_update(&x, room, n);
    crypto_blake2b_final(&x, m);
    memcpy(&r, m, 8);
    return r;
}

int hub_room_cache_load(const char* path, const unsigned char key[32], uint32_t src_size, uint64_t src_hash, unsigned char* out, uint32_t cap,
                        unsigned char* effs, int* neff, int* rep, char* why, size_t whyn)
{
    unsigned char h[CACHE_HEAD];
    uint32_t build, ssz, size, ne, rp;
    uint64_t sh, hash;
    FILE* f = pc_fopen(path, "rb");
    int ok = 0;
    if (!f) { snprintf(why, whyn, "none saved"); return 0; }
    if (fread(h, 1, CACHE_HEAD, f) != CACHE_HEAD || memcmp(h, "RVXHUBRM", 8)) snprintf(why, whyn, "not a saved hub room");
    else {
        memcpy(&build, h + 8, 4); memcpy(&ssz, h + 12, 4); memcpy(&sh, h + 16, 8); memcpy(&size, h + 24, 4);
        memcpy(&ne, h + 28, 4); memcpy(&rp, h + 32, 4); memcpy(&hash, h + 36, 8);
        if (build != HUB_ROOM_BUILD) snprintf(why, whyn, "made by another version (%u, now %u)", build, HUB_ROOM_BUILD);
        else if (ssz != src_size || sh != src_hash) snprintf(why, whyn, "made from another disc's file");
        else if (size != src_size || size > cap || ne > 256 || rp > 1) snprintf(why, whyn, "damaged header");
        else if (fread(out, 1, size, f) != size || fgetc(f) != EOF) snprintf(why, whyn, "not the size it says");
        else if (cache_mac(key, h, out, size) != hash) snprintf(why, whyn, "damaged or made elsewhere");
        else { memcpy(effs, h + 44, 256); *neff = (int)ne; *rep = (int)rp; ok = 1; }
    }
    fclose(f);
    return ok;
}

typedef struct { const unsigned char *head, *room; uint32_t n; } CacheOut;
static int cache_fill(FILE* f, void* ud)
{
    const CacheOut* c = ud;
    return fwrite(c->head, 1, CACHE_HEAD, f) == CACHE_HEAD && fwrite(c->room, 1, c->n, f) == c->n ? 0 : -1;
}
int hub_room_cache_save(const char* path, const unsigned char key[32], uint32_t src_size, uint64_t src_hash, const unsigned char* room, uint32_t n,
                        const unsigned char* effs, int neff, int rep)
{
    unsigned char h[CACHE_HEAD];
    uint32_t build = HUB_ROOM_BUILD, ne = (uint32_t)neff, rp = rep ? 1 : 0;
    uint64_t hash;
    char dir[1100];
    CacheOut c = { h, room, n };
    memset(h, 0, sizeof h);
    memcpy(h, "RVXHUBRM", 8); memcpy(h + 8, &build, 4); memcpy(h + 12, &src_size, 4); memcpy(h + 16, &src_hash, 8);
    memcpy(h + 24, &n, 4); memcpy(h + 28, &ne, 4); memcpy(h + 32, &rp, 4); memcpy(h + 44, effs, 256);
    hash = cache_mac(key, h, room, n);
    memcpy(h + 36, &hash, 8);
    snprintf(dir, sizeof dir, "%s", path);
    if (strrchr(dir, '/')) { *strrchr(dir, '/') = 0; SDL_CreateDirectory(dir); }
    return pc_save_file(path, "wb", cache_fill, &c) == 0;
}

static unsigned char* packed;   /* RM_1900.RDX as the loader reads it (made once a run) */
static unsigned char eff_hide[256];   /* its effects a script switches: hidden (hub_room_effect_hidden) */
static uint32_t packed_n;
static int active;
static char err[160];

int hub_room_set(int on)
{
    unsigned char *scratch, *room;
    const unsigned char* rf;
    int len, cap, neff;
    uint64_t t0 = SDL_GetTicksNS();
    active = 0;
    if (!on) return 0;
    if (!packed) {
        if (!(rf = actor_room_file(HUB_ROOM_SOURCE, &len, &scratch, &cap)) || len <= 0) {
            snprintf(err, sizeof err, "RM_%04d.RDX cannot be read from the disc", HUB_ROOM_SOURCE);
            host_log("hub: %s\n", err);
            return -1;
        }
        if (!(room = malloc((size_t)len))) { snprintf(err, sizeof err, "out of memory"); return -1; }
        {   /* the saved copy, if it is this build's and of this disc's file; else made and saved */
            char path[1100], why[96];
            uint64_t sh = hub_room_hash(rf, (uint32_t)len);
            unsigned char key[32];
            static const unsigned char zero[32];
            int keyed = crypto_verify32(g_hub.seed, zero) != 0;
            if (!keyed && rdv_random(g_hub.seed, 32)) { keyed = 1; settings_save_later(); }   /* (drawn here as at the first hub contact) */
            if (keyed) crypto_blake2b_keyed(key, 32, g_hub.seed, 32, (const uint8_t*)"recvx hub room", 14);
            else snprintf(why, sizeof why, "no install secret");
            import_base_dir(path, 1000);
            snprintf(path + strlen(path), sizeof(path) - strlen(path), "/hub/RM_%04d.hub", HUB_ROOM_FILE);
            if (keyed && hub_room_cache_load(path, key, (uint32_t)len, sh, room, (uint32_t)len, eff_hide, &neff, &repaired, why, sizeof why))
                host_log("hub: room RM_%04d loaded from %s\n", HUB_ROOM_FILE, path);
            else {
                host_log("hub: room RM_%04d made from the disc (the saved one: %s)\n", HUB_ROOM_FILE, why);
                memcpy(room, rf, (size_t)len);
                if ((neff = hub_room_patch(room, (uint32_t)len, eff_hide, err, sizeof err)) < 0) {
                    host_log("hub: RM_%04d.RDX of this disc: %s\n", HUB_ROOM_SOURCE, err);
                    free(room);
                    return -1;
                }
                if (!keyed) host_log("hub: room not saved (no install secret)\n");
                else if (hub_room_cache_save(path, key, (uint32_t)len, sh, room, (uint32_t)len, eff_hide, neff, repaired)) host_log("hub: room saved as %s\n", path);
                else host_log("hub: cannot save %s: made in memory each run\n", path);
            }
        }
        if ((packed = malloc(PC_PRS_PACKED((uint32_t)len)))) packed_n = pc_prs_pack_literals(room, (uint32_t)len, packed);
        free(room);
        if (!packed) { snprintf(err, sizeof err, "out of memory"); return -1; }
        host_log("hub: room RM_%04d ready from RM_%04d (%d KB, %d story effects hidden, %s), %.1f ms\n", HUB_ROOM_FILE, HUB_ROOM_SOURCE,
                 len >> 10, neff, repaired ? "the hall repaired" : "not the known disc file: the hall as it is", (double)(SDL_GetTicksNS() - t0) / 1e6);
    }
    active = 1;
    return 0;
}

int hub_room_active(void) { return active; }
int hub_room_effect_hidden(int k) { return active && k >= 0 && k < 256 && eff_hide[k]; }
const char* hub_room_error(void) { return err; }
int hub_room_here(int stg, int rom) { return active && stg == HUB_ROOM_STAGE && rom == HUB_ROOM_NO; }

const unsigned char* hub_room_file(const char* name, uint32_t* size)
{
    static int aid = -1;
    char want[16];
    if (!name || (!active && !aid)) return NULL;
    while (*name == '\\' || *name == '/') name++;
    snprintf(want, sizeof want, "RM_%04d.RDX", HUB_ROOM_FILE);
    if (SDL_strcasecmp(name, want)) return NULL;
    if (!active) {   /* test aid until the hub mode exists (docs/HUB.md M2): RECVX_HUB_ROOM=1 serves it when the game asks */
        if (aid < 0) aid = SDL_getenv("RECVX_HUB_ROOM") && SDL_getenv("RECVX_HUB_ROOM")[0] == '1';
        if (!aid || hub_room_set(1)) return NULL;
    }
    *size = packed_n;
    return packed;
}

int hub_room_sound_key(int key)
{
    if (active && key == HUB_ROOM_FILE) {
        host_log("hub: room sound key %d uses %d\n", key, HUB_ROOM_SPQ);
        return HUB_ROOM_SPQ;
    }
    return key;
}
