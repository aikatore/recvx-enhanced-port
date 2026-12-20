/* "Show Randomized Item Models" (GAME SETUP > BIORAND, ini biorand_item_models, default 1; docs/BIORAND_INGAME.md "Item models (2026-11-21)"):
 * in a BioRand game an item spot whose pickup BioRand changed (its record's type, docs/modding/ROOM_FORMAT.md "Generated
 * pickups"; the id stays the model shown) shows the new item's ground model instead, where some room has one.
 *
 * The models come from the catalogue biorand.c reads once per run (biorand_item_model: per item id the MLB of its first
 * floor record in the room files and that record's texture list). At the end of the room load (enemyopt_glue.c
 * enemy_room_finished, after bhFinishRoom) each changed spot gets a copy of it, realized as room.c bhSetItmMdl does, its
 * textures uploaded (item textures carry their own CLUT: no palette bank of the room is touched) and its O_WORKs from
 * the room arena. An item no floor record has (gunpowder) shows its display model (display_model: the same mesh). The
 * spot moves up or down so the new model rests where the original did (rest_shift); a really small one is drawn bigger
 * first (grow). Only the model (and that height) is swapped: id, type, amount and the pickup stay the record's. The same
 * file has "Item Glint" (itemmdl_glint), which acts on every pickup.
 *
 * Lifetime: the copy lives in the spawn pool (spawn_glue.c, emptied when the next room is set up, as the room arena is
 * overwritten), its O_WORKs in the room arena, its texture list kept by spawn_keep_texlist (released with the room's,
 * bhReleaseMainTexture -> spawn_release). Before that release, and on njReleaseTextureAll, every swapped spot gets its
 * original ML_WORK back (itemmdl_release), so the room's own release frees the original's textures exactly as without the
 * setting, and nothing points at the copy any more. The new model's O_WORK array has at least the original's node count
 * (a script or link may name a node of the original). Game thread.
 */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/item.h"
#include "../../decomp/include/ps2/veronica/prog/binfunc.h"
#include "../../decomp/include/ps2/veronica/prog/dread.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_texture.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaTextureFunction.h"
#include "../src/host/actors.h"
#include "../src/host/biorand.h"
#include "../include/pc_rules.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
unsigned char* spawn_pool_alloc(int len, int mis);   /* spawn_glue.c */
int spawn_keep_texlist(const NJS_TEXLIST* l);
int spawn_room_left(void);
Sint32 ADXF_ReadNw32(ADXF adxf, Sint32 nsct, void* buf);   /* PC: synchronous */
int spawn_pool_owns(const void* p);
int spawn_texlist_kept(const NJS_TEXLIST* l);

#define SPOTS 32                        /* sys->itwp records a room uses (coop_glue.c ITWP_N; retail max 13) */
#define TEX_KEEP 16                     /* texture entries and heap left for the room's own uses, as spawn_glue.c */
#define HEAP_KEEP (1 << 20)
#define ROOM_KEEP (512 << 10)

#define GLINT_ASPD 100
int pc_item_glint(void);

static struct { int spot, glint; ML_WORK orig; float dy, side, k; } swapped[SPOTS];   /* glint: ours (own_glint) */
static int nswapped;

/* swapped spot k as the room has it: its model, its height and (own_glint) no glint */
static void unswap(int k)
{
    O_WRK* op = &sys->itwp[swapped[k].spot];
    op->mdl[0] = swapped[k].orig;
    op->mlwP = &op->mdl[0];
    op->py -= swapped[k].dy;
    if (swapped[k].glint) { op->aspd = 0; op->ct0 = op->ct1 = 0; op->mdflg &= ~0x80; }
}

/* the swapped spots' own models back (bhReleaseMainTexture before the room's item textures, njReleaseTextureAll) */
void itemmdl_release(void)
{
    for (int k = 0; k < nswapped; k++) unswap(k);   /* (also right should the room stay) */
    nswapped = 0;
}

void itemmdl_room_setup(void) { nswapped = 0; }   /* room.c bhSetRoom (spawn_room_setup): the records are set up anew */

/* objitm.c bhSetAlphaFadeObject: a script fades a pickup's model by the joints of the room's own (pv: first joint, count)
   and reads each node's polygon list; a swapped spot's model has other nodes (fewer, or none with polygons: a display
   model), which read past its node array and crashed the fade (x86_64, a key item's spot in RM_7050's scenes). The spot
   shows its own model again for good (this room) before the fade starts. */
void pc_itemmdl_fade(void* p)
{
    for (int k = 0; k < nswapped; k++)
        if ((O_WRK*)p == &sys->itwp[swapped[k].spot]) {
            host_log("items: spot %d is faded by a script: its own model again\n", swapped[k].spot);
            unswap(k);
            swapped[k] = swapped[--nswapped];
            return;
        }
}

/* "Item Glint" (DISPLAY / GRAPHICS, ini item_glint, default 1 Brighter; 0 Original: nothing is touched). A pickup's
   glint is objitm.c's: a spot with aspd waits ct2 = 60..89 game frames (ct0 1, ct1 counting), then for 8 frames
   (ct0 2) a light of 0.1 * aspd sweeps once around it (mdflg 0x80, its direction ayp += 8192 a frame; bhDrawObjItm
   lights the model with it), then waits again. Most pickups have aspd 100; some 5..60, a faint glint (0/11's knife 10,
   7/10's 5). Brighter adds the same sweep halfway through each wait, so the glint comes twice as often, and lights a
   faint one as the others (aspd 100: the game only tests it for 0 besides; a spot without a glint keeps none). Only
   what is drawn: the wait's counters and its rand() are the game's, untouched (the game never has 0x80 set while ct0
   is 1, so clearing it there is the original state); no extra draw, light or pass. Every frame from biorand_frame
   (after the frame's control, before the next one's: a one-frame lag). Back to Original, the faint ones get their
   record's aspd back (objitm.c bhSetItem's). Each player's own; nothing is sent. */
void itemmdl_glint(void)
{
    static int was;
    int on = pc_item_glint();
    if ((!on && !was) || !sys || !rom || !sys->itwp) return;
    was = on;
    for (int i = 0; i < rom->itm_n && i < SPOTS; i++) {
        O_WRK* op = &sys->itwp[i];
        int k = op->ct1 - op->ct2 / 2;
        int own = rom->itmp ? rom->itmp[i].aspd : 0;
        if (own > 0 && own < GLINT_ASPD && (op->aspd == own || op->aspd == GLINT_ASPD)) op->aspd = on ? GLINT_ASPD : own;
        if (!op->aspd || op->ct0 != 1) continue;   /* (the game's own sweep, or not set up yet) */
        if (on && k >= 0 && k < 8) { op->mdflg |= 0x80; op->ayp = (k + 1) * 8192; }
        else op->mdflg &= ~0x80;
    }
}

/* A swapped spot whose record has no glint (aspd 0: every green herb's, the game's plants don't glint) would show its new
   item without one, unlike that item's own pickups: it gets ours, the game's sweep (8 frames of a light of 0.1 * aspd
   around it) every 80 game frames (Item Glint Brighter: every 40), each spot at its own phase. aspd is set so
   bhDrawObjItm lights it; the spot's counters are held in the game's sweep state (ct0 2, ct1 1), whose step then
   never ends a sweep, so objitm.c draws no rand() for it (a spot without a glint draws none in the game either) and
   only mdflg 0x80 and ayp, set here after the frame's control, decide what is drawn. unswap gives the record's back. */
static void own_glint(int k, unsigned tick, int brighter)
{
    O_WRK* op = &sys->itwp[swapped[k].spot];
    int t = (int)((tick + 23u * (unsigned)k) % 80u);
    if (brighter) t %= 40;
    op->ct0 = 2; op->ct1 = 1;
    if (t < 8) { op->mdflg |= 0x80; op->ayp = (t + 1) * 8192; }
    else op->mdflg &= ~0x80;
}

/* every frame (biorand_glue.c biorand_frame, before the frame is drawn): a swapped spot whose copy or texture list is no
   longer held (never expected: the release puts the originals back first) logs and shows its original again; the
   others' own_glint (tick: this call's, one a game frame) */
void itemmdl_check(void)
{
    static int logged;
    static unsigned tick;
    tick++;
    for (int k = 0; k < nswapped; k++) {
        const ML_WORK* m = &sys->itwp[swapped[k].spot].mdl[0];
        if (spawn_pool_owns(m->datP) && (!m->texP || spawn_texlist_kept(m->texP))) {
            if (swapped[k].glint) own_glint(k, tick, pc_item_glint());
            continue;
        }
        if (logged++ < 8) host_log("items: spot %d's model or textures were released while shown: its original is back\n", swapped[k].spot);
        unswap(k);
        swapped[k--] = swapped[--nswapped];
    }
}

/* The model's extent (lo[3], hi[3]) in its own space: chunk vertex lists 51 (ROOM_FORMAT.md) and 41 of every node, the
   nodes' translations applied (not their scales: bhCalcTree draws without them; ponytail: nor their rotations, item
   nodes are rarely rotated). Returns the
   vertices found; *odd counts vertex chunks of other kinds. k != 1 (only on our own copy, grow): the model is first
   scaled by k about its origin: the vertices, the node translations and the bounding spheres (each vertex list once:
   nodes may share one). Normals stay (a uniform scale), so its lighting is the same. */
static int extent_node(NJS_CNK_OBJECT* o, const float at[3], float lo[3], float hi[3], float k, int* odd, int depth)
{
    static const void* done[256];
    static int ndone;
    int n = 0;
    if (!depth) ndone = 0;
    for (; o && depth < 32; o = o->sibling) {
        float p[3];
        unsigned char* v = o->model ? (unsigned char*)o->model->vlist : NULL;
        int seen = 0;
        for (int d = 0; d < ndone && v; d++) seen |= done[d] == v;
        if (k != 1 && v && !seen) {
            done[ndone++] = v;   /* (grow: at most 256 nodes) */
            o->model->center.x *= k; o->model->center.y *= k; o->model->center.z *= k; o->model->r *= k;
        }
        for (int a = 0; a < 3; a++) {
            if (k != 1) o->pos[a] *= k;
            p[a] = at[a] + o->pos[a];
        }
        for (int guard = 0; v && v[0] != 0xFF && guard < 64; guard++) {
            unsigned size = (unsigned)(v[2] | v[3] << 8), count = (unsigned)(v[6] | v[7] << 8);
            unsigned at0 = v[0] == 51 ? 64 : 8, step = v[0] == 51 ? 32 : 24;   /* (41: x y z nx ny nz, the display models') */
            if ((v[0] == 51 || v[0] == 41) && at0 + 1ull * step * count <= 4 + 4ull * size)
                for (unsigned i = 0; i < count; i++, n++)
                    for (int a = 0; a < 3; a++) {
                        float c;
                        memcpy(&c, v + at0 + step * i + 4 * a, 4);
                        if (k != 1 && !seen) { c *= k; memcpy(v + at0 + step * i + 4 * a, &c, 4); }
                        c = p[a] + c;
                        if (c < lo[a]) lo[a] = c;   /* (lo/hi start empty: extent; a count of this call alone would */
                        if (c > hi[a]) hi[a] = c;   /*  restart them at each child's first vertex) */
                    }
            else ++*odd;
            v += 4 + 4 * size;
        }
        n += extent_node(o->child, p, lo, hi, k, odd, depth + 1);
    }
    return n;
}

static void extent_empty(float lo[3], float hi[3]) { for (int a = 0; a < 3; a++) lo[a] = 1e30f, hi[a] = -1e30f; }

static int extent(const ML_WORK* m, float lo[3], float hi[3], int* odd)
{
    static const float zero[3];
    *odd = 0;
    extent_empty(lo, hi);
    return m->objP ? extent_node(m->objP, zero, lo, hi, 1, odd, 0) : 0;
}

/* how far the new model is moved up or down so that it rests where the original did: its lowest point where the
   original's was (y is up: a record's py is about the floor or shelf it lies on, the player's floor is y 0, and a green
   herb's pot reaches down to it from py 3); 0 when either has no vertices or a vertex chunk of another kind */
static float rest_shift(const ML_WORK* old, const ML_WORK* nw)
{
    float lo0[3], hi0[3], lo1[3], hi1[3], dy;
    int odd0, odd1;
    if (!extent(old, lo0, hi0, &odd0) || !extent(nw, lo1, hi1, &odd1) || odd0 || odd1) return 0;
    dy = lo0[1] - lo1[1];
    return dy > -20 && dy < 20 ? dy : 0;
}

/* A really small new model is drawn bigger (always on: only a spot BioRand changed, and only what is drawn; the pickup's
   trigger is the room's own record). Its largest side is brought up to GROW_FLOOR, by at most GROW_MAX; rest_shift then
   puts its lowest point where the original's was, so it grows up from the floor or shelf, not into it. A model with a
   vertex chunk of another kind is left as it is (it would be scaled in part). Mixed herbs (items 24-29) always grow by
   GROW_HERBS: their models are hard to see on the floor (the user). Returns the factor (1: as it is). */
#define GROW_FLOOR 1.5f
#define GROW_MAX   1.6f
#define GROW_HERBS 4.0f
static float grow(ML_WORK* m, int item, float* side)
{
    static const float zero[3];
    float lo[3], hi[3], k;
    int odd;
    *side = 0;
    if (m->obj_num > 256 || !extent(m, lo, hi, &odd) || odd) return 1;
    for (int a = 0; a < 3; a++) if (hi[a] - lo[a] > *side) *side = hi[a] - lo[a];
    if (item >= 24 && item <= 29 && *side > 0) k = GROW_HERBS;
    else if (*side <= 0 || *side >= GROW_FLOOR) return 1;
    else k = GROW_FLOOR / *side < GROW_MAX ? GROW_FLOOR / *side : GROW_MAX;
    extent_empty(lo, hi);
    extent_node(m->objP, zero, lo, hi, k, &odd, 0);
    return k;
}

/* a room effect or light follows a node of spot i that a model of `nodes` nodes does not have (the spot keeps its own;
   most spots have one on node 0: the glint) */
static int linked(int i, int nodes)
{
    for (int k = 0; k < rom->eff_n; k++) if (rom->effp[k].lkflg == 4 && rom->effp[k].lkno == i && rom->effp[k].lkono >= nodes) return 1;
    for (int k = 0; k < rom->lgt_n; k++) if (rom->lgtp[k].lkflg == 4 && rom->lgtp[k].lkno == i && rom->lgtp[k].lkono >= nodes) return 1;
    return 0;
}

/* a spot's tilt (ax or az, 65536 a turn) past 15 degrees: its model is not moved to rest (at a small tilt, as many
   records lie on a slanted floor or a heap, the lowest points still meet) */
static int tilted(int a)
{
    a &= 0xFFFF;
    return a > 2731 && a < 65536 - 2731;
}

/* spot i shows model m (the catalogue's of item id); NULL done, else why not */
static const char* swap(int i, const BrItemModel* m, int item)
{
    O_WRK* op = &sys->itwp[i];
    ML_WORK nm;
    unsigned char *mlb, *raw = NULL, *tex = NULL;
    int entries, heap, owb = (int)(op->mdl[0].obj_num > 64 ? op->mdl[0].obj_num : 64) * 80 + 16;
    unsigned int nodes;
    if (spawn_room_left() < owb * 2 + ROOM_KEEP) return "not enough room memory";
    actor_tex_free(&entries, &heap);
    if (entries < 8 + TEX_KEEP || heap < HEAP_KEEP) return "not enough texture memory";
    if (m->tex && !(raw = malloc((size_t)m->tlen + 128))) return "out of memory";
    if (!(mlb = spawn_pool_alloc(m->mlen, m->mmis))) { free(raw); return "spawn memory full"; }
    memcpy(mlb, m->mlb, (size_t)m->mlen);
    memset(&nm, 0, sizeof(nm));
    bhMlbBinRealize(mlb, &nm);
    if ((nm.texP != NULL) != (m->tex != NULL) || !nm.objP || (nm.texP && (nm.texP->nbTexture == 0 || nm.texP->nbTexture > 64))) {
        free(raw);
        return "not a model";   /* (the pool bytes go with the room) */
    }
    if (nm.texP) {   /* uploaded from a copy at the list's alignment (bhSetMemPvpTexture writes into its data) */
        int got;
        tex = (unsigned char*)(((size_t)raw + 63) & ~(size_t)63) + m->tmis;
        memcpy(tex, m->tex, (size_t)m->tlen);
        got = bhSetMemPvpTexture(nm.texP, tex, 0);
        free(raw);
        if (got != (int)nm.texP->nbTexture) {   /* (only what was loaded is released) */
            NJS_TEXLIST t = { nm.texP->textures, (unsigned int)(got > 0 ? got : 0) };
            if (got > 0) njReleaseTexture(&t);
            static char why[64];
            snprintf(why, sizeof(why), "its texture list does not fit it (%d of %d)", got, (int)nm.texP->nbTexture);
            return why;
        }
        if (!spawn_keep_texlist(nm.texP)) { njReleaseTexture(nm.texP); return "texture list table full"; }
    }
    swapped[nswapped].spot = i;
    swapped[nswapped].k = grow(&nm, item, &swapped[nswapped].side);   /* (before the rest: it rests as the original grown) */
    swapped[nswapped].dy = tilted(op->ax) || tilted(op->az) ? 0 : rest_shift(&op->mdl[0], &nm);   /* (a spot tilted further: as it is) */
    op->py += swapped[nswapped].dy;
    if ((swapped[nswapped].glint = !op->aspd)) { op->aspd = GLINT_ASPD; op->ct0 = 2; op->ct1 = 1; }   /* (own_glint) */
    swapped[nswapped++].orig = op->mdl[0];
    nodes = nm.obj_num;
    if (op->mdl[0].obj_num > nm.obj_num) nm.obj_num = op->mdl[0].obj_num;   /* (O_WORKs for every node the original had) */
    sys->memp = bhKeepObjWork(&nm, sys->memp);
    nm.obj_num = nodes;
    nm.flg &= ~0x200;   /* (not the owner of a room texture list: spawn_release frees it) */
    op->mdl[0] = nm;
    op->mlwP = &op->mdl[0];
    return NULL;
}

/* An item no room has on its floor (gunpowder, gunpowder arrows): its display model, the one the status screen shows
   (ITEM AFS file display id - 1, chosen as sub1.c and coop_glue.c grant_model do: the same kind of MLB with its texture
   pack behind it), read from the disc at the room load into a buffer kept for the run (room 0: from the item archive).
   NULL: none. */
static const BrItemModel* display_model(int item)
{
    static BrItemModel dm[160];
    static unsigned char tried[160];
    int disp, n, dt;
    unsigned char *buf, *p;
    ADXF h;
    if (item <= 0 || item >= 156) return NULL;
    if (tried[item]) return dm[item].mlb ? &dm[item] : NULL;
    tried[item] = 1;
    disp = itemidtbl[itemflg[dsptbl[item].hide][6]];
    if (!disp) disp = item;
    if (disp == 131) disp = 5;    /* (sub1.c: the Enhanced Handgun shows the handgun's) */
    if (disp == 136) disp = 33;
    if (!(h = ADXF_OpenAfs(sys->itm_partid, disp - 1))) return NULL;
    n = ADXF_GetFsizeByte(h);
    buf = n > 16 && n < (4 << 20) ? malloc((size_t)ADXF_GetFsizeSct(h) * 2048 + 8) : NULL;
    if (buf) {
        ADXF_ReadNw32(h, ADXF_GetFsizeSct(h), buf);   /* synchronous on the PC */
        if (ADXF_GetStat(h) != 3) { free(buf); buf = NULL; }
    }
    ADXF_Close(h);
    if (!buf) return NULL;
    dt = *(int*)buf;
    p = buf + 4 + dt;
    if (dt < 16 || dt > n - 8 || memcmp(buf + 4, "MDL", 3)) { free(buf); return NULL; }
    p = (*(int*)p & 0x80000000) ? buf + ((p - buf + 4 + 31) & ~31) : p + 4;   /* (system.c's reader; 32-aligned in the file as read there) */
    memset(buf + n, 0xFF, 8);   /* (the pack's end, should it have no code -1) */
    dm[item].mlb = buf + 4; dm[item].mlen = dt; dm[item].mmis = 4;   /* (as read into a 64-aligned buffer) */
    dm[item].tex = p < buf + n ? p : NULL; dm[item].tlen = p < buf + n ? (int)(buf + n + 8 - p) : 0; dm[item].tmis = (int)((p - buf) & 63);
    dm[item].room = -1;   /* (not a room's) */
    return &dm[item];
}

/* the end of the room load (enemyopt_glue.c enemy_room_finished) */
void itemmdl_room(void)
{
    double t0;
    int n, done = 0, kept = 0, none = 0;
    if (nswapped) return;   /* (this load's done: their originals are what itemmdl_release puts back) */
    if (!sys || !rom || !sys->itwp || !rom->itmp || !biorand_item_models_on()) return;
    if (!biorand_item_models_want()) { host_log("items: the item model catalogue is not read yet: this room keeps its models\n"); return; }
    t0 = biorand_ms();
    n = rom->itm_n < SPOTS ? rom->itm_n : SPOTS;
    for (int i = 0; i < n; i++) {
        const ETTY_WORK* r = &rom->itmp[i];
        const O_WRK* op = &sys->itwp[i];
        int give = pc_pickup_item(r->type, r->id);
        const BrItemModel* m;
        const char* why;
        if (give == r->id || !(op->flg & 0x1) || op->mlwP != &op->mdl[0]) continue;
        if (!(m = biorand_item_model(give)) && !(m = display_model(give))) {
            none++;
            host_log("items: spot %d (%d) gives %d: no model of it, kept\n", i, r->id, give);
            continue;
        }
        if (linked(i, m->mlb[6] | m->mlb[7] << 8)) { kept++; host_log("items: spot %d (%d) gives %d: an effect or light follows a node its model lacks, kept\n", i, r->id, give); continue; }
        if ((why = swap(i, m, give))) { kept++; host_log("items: spot %d (%d) gives %d: %s, kept\n", i, r->id, give, why); continue; }
        done++;
        {
            char src[24];
            snprintf(src, sizeof(src), m->room < 0 ? "its display model" : "from RM_%04d", m->room);
            host_log("items: spot %d (%d) shows %d (%s) at %.0f %.0f floor %d, moved %+.2f to rest as the original, size %.1f x%.2f%s\n", i, r->id, give,
                     src, r->px, r->pz, r->flr_no, sys->itwp[i].py - r->py, swapped[nswapped - 1].side, swapped[nswapped - 1].k,
                     swapped[nswapped - 1].glint ? ", our glint (the record has none)" : "");
        }
    }
    if (done || kept || none)
        host_log("items: %d spots show their new item, %d kept, %d without a model (%.2f ms; %d KB room memory left)\n", done, kept, none,
                 biorand_ms() - t0, spawn_room_left() >> 10);
}
