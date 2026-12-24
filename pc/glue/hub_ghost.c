/* The co-op hub's ghosts (docs/HUB.md 5.3-5.5): the other players of our hall as the hub sends them (hub_client.h
 * hubc_ghosts: interpolated, validated, inside the hall, nearest first, locally hidden ones never), drawn only: no work in
 * ene[], ply or the object works, no collision, no hit capsule, no sound. Only pose and look come from the network.
 *
 * One shared skeleton: Claire's model and motion set in the co-op partner's work (coop_look.c coop_ghost_*; co-op is
 * off in the hub), posed for each ghost in turn (motion, frame, place, turn) and drawn: as Claire herself, or as the
 * ghost's own look through the model cache, display-actor slots ACTOR_HUB.. (actors.h: one per distinct model, shared by
 * every ghost wearing it, posed from the skeleton as the enemy variants' slots are). A look this game does not have (an
 * import it lacks or hides, an unknown catalogue name), one that does not load or does not fit the budget: Claire (D5).
 *
 * Budgets (HUB.md 5.4): at most HUB_MODELS models, 24 MB of model memory (the spawner's pool: the hub's room has no
 * enemies), 128 texture entries and 16 MB of texture heap for them; 40,000 triangles drawn per frame for all ghosts
 * (the strips' count, actor_model_tris); the nearest "Players Drawn" (g_hub.drawn) in view. A model leaves the cache 30 s
 * after the last ghost wearing it, or when a new one needs its place (the least recently used first). */
#include "coop_int.h"
#include "../src/host/hub.h"
#include "../src/net/hub_client.h"
#include "../src/host/placer.h"         /* the props' placements and shapes (extras.c: extras_hub_get) */
#include "../src/host/hub_room.h"

BH_PWORK* coop_ghost_source(void);      /* coop_look.c */
void coop_ghost_release(void);
void coop_ghost_pose(float x, float y, float z, int ay, int mtn, float frame);
void coop_ghost_put(void);
int coop_ghost_hands_tris(void);
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);   /* lobby_glue.c (640 x 480) */
float pc_ui_text_w(const char* s, float sc);
void pc_ui_raw(int on);
void pc_ui_tight_apos(int on);           /* lobby_glue.c: a name's apostrophe without the font's wide cell */
int bhCheckCutArea(float px, float pz, char flr_no);   /* cut.h */
int spawn_pool_free(void);              /* spawn_glue.c */

#define GHOSTS_MAX 32
#define IDLE_MS 30000                   /* a model nobody wore for this long leaves the cache */
#define REFUSE_MS 30000                 /* a model that did not load or fit: Claire for this long, then tried again */
#define LOAD_BURST HUB_MODELS           /* models loaded at once (a hall's looks when we enter), then ... */
#define LOAD_GAP_MS 2000                /* ... one more this often: a load stalls the frame, and players who keep changing
                                           looks (the hub allows each one every 2 s) must not stall ours again and again */
#define BUDGET_MEM (24 << 20)
#define BUDGET_TEXN 128
#define BUDGET_HEAP (16 << 20)
#define BUDGET_TRIS 40000
#define TAG_RANGE 80.0f                 /* name tags within this many units (HUB.md 5.5) */
#define TAG_NEAREST 4                   /* "Nearby" (hub_name_tags 1): only the nearest ones' tags */
#define TAG_ABOVE 4.0f                  /* above the head node (as the co-op partner's tag) */

typedef struct Cached {
    int idx;                            /* the actor index it shows (actor_set), -1 free */
    uint32_t last;                      /* ms: a ghost in the hall wore it */
    int tris, mem, texn, heap;          /* its cost, measured at its load */
} Cached;
static Cached cache[HUB_MODELS] = { [0 ... HUB_MODELS - 1] = { .idx = -1 } };
static struct { int idx; uint32_t until; } refused[16];
static int refused_n;
static float load_tok = LOAD_BURST;     /* the loads left (cached) */
static uint32_t load_ms;
static int claire_tris;                 /* the shared Claire's (with her ponytail) */
static int src_ok;                      /* the shared skeleton is loaded (hub_ghost_frame) */

/* this frame's ghosts (hub_ghost_frame at the hand-off; drawn in the next frame's bhAllDrawModel) */
static struct Ghost { HubGhostView v; int slot; } gh[GHOSTS_MAX];
static int gh_n, drawn, last_drawn, last_tris;
static struct { float x, y, sc, w, a, gw; int label; char text[HUB_NAME_LEN + 8]; } tags[HUB_PROPS + GHOSTS_MAX];   /* x, y: its
                                                   top left (640 x 480); gw: the width of the host's "Game" mark after the name
                                                   (0 none: HUB.md 5.5); label: a prop's label (text: its English key, looked
                                                   up when drawn), first in the list, so the ghosts' tags make room for them */
#define TAG_GAME() tr_ctx("Game", "name tag")
static int tags_n;

int hub_ghost_drawn(void) { return last_drawn; }

/* Each drawn ghost's ponytail swing. bhObjClpn (objitm.c) swings Claire's ponytail (id 1211) from its own work: a history
   of 128 head movements and four springs in exp0, the head's last place and turn in exp3 (HAIR_WORK), a few O_WRK fields,
   and the ponytail model's node angles it writes. The head part is one per shared model (the Claire skeleton's p2obj[2],
   a cache slot's), so each ghost keeps that work of its own here, by player id, swapped in around one bhObjClpn per frame
   (hub_ghost_frame's count): the swing as the game's for the player, from the ghost's interpolated pose, nothing on the
   wire. Before, the shared head part was posed unswung: every ponytail stiff. On the heap (0.5 MB, made at the first
   swing, freed at hub exit): the i686 window's static memory has no room for it, and only bhObjClpn's own code reads it. */
static struct Swing {
    uint8_t id[16];
    uint32_t tick;                      /* the frame it last swung in (0: free) */
    float xn, yn, zn, spd;
    int ct0, mode0;
    short ang[4][2];                    /* the ponytail's four nodes' x, y angles its swing gave */
    unsigned char exp0[0x4000];         /* (bhObjClpn's size: its reset clears all of it) */
    unsigned char exp3[64];             /* (HAIR_WORK: 48) */
} *swing_w;
static uint32_t ticks;                  /* frames (hub_ghost_frame) */

/* head part op (linked to the ghost's head, its skeleton just posed) placed at the head, swung once a frame with ghost
   id's own work, and its nodes computed */
static void hair(O_WRK* op, const uint8_t id[16])
{
    struct Swing* s = NULL;
    BH_PWORK* pp = op ? (BH_PWORK*)op->lkwkp : NULL;
    int i;
    if (!pp || !(op->flg & 0x1) || !op->mlwP || !op->mlwP->objP || !pp->mlwP || !pp->mlwP->owP) return;
    njCalcPoint(&pp->mlwP->owP[op->lkono].mtx, (NJS_POINT3*)&op->lox, (NJS_POINT3*)&op->px);
    bhCalcModel((BH_PWORK*)op);   /* (its root at this ghost's head: the swing starts from there) */
    if (op->id != 1211 || !(op->flg & 0x100000) || op->mlwP->obj_num < 4) return;   /* (rigid: Wesker's sunglasses) */
    if (!swing_w && !(swing_w = calloc(GHOSTS_MAX, sizeof(*swing_w)))) return;   /* (none: held as the head leaves it) */
    for (i = 0; i < GHOSTS_MAX && !s; i++)
        if (swing_w[i].tick && !memcmp(swing_w[i].id, id, 16)) s = &swing_w[i];
    if (!s) {   /* a new one: a free work, else the one unused longest (32 works for at most 32 drawn) */
        for (s = &swing_w[0], i = 1; i < GHOSTS_MAX; i++) if (swing_w[i].tick < s->tick) s = &swing_w[i];
        memset(s, 0, sizeof(*s));   /* (mode0 0: bhObjClpn starts it) */
        memcpy(s->id, id, 16);
    }
    if (s->tick != ticks) {
        unsigned char *e0 = op->exp0, *e3 = op->exp3;
        float xn = op->xn, yn = op->yn, zn = op->zn, spd = op->spd;
        int ct0 = op->ct0, mode0 = op->mode0;
        op->exp0 = s->exp0; op->exp3 = s->exp3;
        op->xn = s->xn; op->yn = s->yn; op->zn = s->zn; op->spd = s->spd; op->ct0 = s->ct0; op->mode0 = (unsigned char)s->mode0;
        bhObjClpn(op);
        s->xn = op->xn; s->yn = op->yn; s->zn = op->zn; s->spd = op->spd; s->ct0 = op->ct0; s->mode0 = op->mode0;
        for (i = 0; i < 4; i++) { s->ang[i][0] = (short)op->mlwP->objP[i].ang[0]; s->ang[i][1] = (short)op->mlwP->objP[i].ang[1]; }
        op->exp0 = e0; op->exp3 = e3;
        op->xn = xn; op->yn = yn; op->zn = zn; op->spd = spd; op->ct0 = ct0; op->mode0 = (unsigned char)mode0;
        s->tick = ticks;
    }
    for (i = 0; i < 4; i++) { op->mlwP->objP[i].ang[0] = s->ang[i][0]; op->mlwP->objP[i].ang[1] = s->ang[i][1]; }
    bhCalcModel((BH_PWORK*)op);
}

/* the actor index a look is drawn with: -1 the shared Claire (her own look), -2 not here (Claire too: D5) */
static int resolve(const HubModel* m)
{
    char k[HUB_KEY_LEN + 16];
    int i;
    switch (m->kind) {
    case 1:   /* a player file: num 1..5 as "You appear as" 1..5, 6 the Dreamcast Steve (an import of its own) */
        if (m->num == 1) return -1;
        if (m->num == 6) return actor_dc_part ? ACTOR_PART + ACTOR_DC_PART : -2;
        return m->num >= 2 && m->num <= 5 ? ACTOR_PART + appear_file(m->num) : -2;
    case 2:   /* a catalogue entry by its name (num a hint) */
        if (m->num < ACTOR_MODELS && !strcmp(cast_entry_key(m->num, k, sizeof(k)), m->key)) return m->num;
        for (i = 0; i < ACTOR_MODELS; i++) if (!strcmp(cast_entry_key(i, k, sizeof(k)), m->key)) return i;
        return -2;
    case 3:   /* an import by its source and folder, one this game has and shows */
        for (i = 0; i < actor_import_n; i++)
            if (actor_import_shown(i) && !strcmp(cast_entry_key(ACTOR_MODELS + i, k, sizeof(k)), m->key)) return ACTOR_MODELS + i;
        return -2;
    }
    return -1;
}

static int is_refused(int idx, uint32_t now)
{
    for (int i = 0; i < refused_n; i++) if (refused[i].idx == idx && (int32_t)(refused[i].until - now) > 0) return 1;
    return 0;
}
static void refuse(int idx, uint32_t now)
{
    int i;
    for (i = 0; i < refused_n && refused[i].idx != idx && (int32_t)(refused[i].until - now) > 0; i++) {}
    if (i == refused_n) { if (refused_n < 16) refused_n++; else i = 0; }
    refused[i].idx = idx;
    refused[i].until = now + REFUSE_MS;
}

static void drop(int i)
{
    if (cache[i].idx < 0) return;
    host_log("hub: model %d leaves the cache (slot %d)\n", cache[i].idx, i);
    actor_set(ACTOR_HUB + i, -1);
    cache[i].idx = -1;
}

/* the cache slot showing look m (loaded now if it fits), -1: drawn as Claire */
static int cached(const HubModel* m, uint32_t now)
{
    int idx = resolve(m), i, at = -1, mem = 0, texn = 0, heap = 0, e0, h0, e1, h1, p0, ok;
    if (idx < 0 || is_refused(idx, now)) return -1;
    for (i = 0; i < HUB_MODELS; i++)
        if (cache[i].idx == idx) { cache[i].last = now; return i; }
    load_tok += (float)(uint32_t)(now - load_ms) / LOAD_GAP_MS;
    load_ms = now;
    if (load_tok > LOAD_BURST) load_tok = LOAD_BURST;
    if (load_tok < 1) return -1;   /* (Claire for now, and nothing leaves the cache for it: asked again next frame) */
    for (i = 0; i < HUB_MODELS; i++) {   /* a free slot, else the least recently worn; the cache's cost so far */
        if (cache[i].idx < 0) { if (at < 0 || cache[at].idx >= 0) at = i; continue; }
        mem += cache[i].mem; texn += cache[i].texn; heap += cache[i].heap;
        if (at < 0 || (cache[at].idx >= 0 && cache[i].last < cache[at].last)) at = i;
    }
    if (mem >= BUDGET_MEM || texn >= BUDGET_TEXN || heap >= BUDGET_HEAP) { refuse(idx, now); return -1; }   /* (full: checked before loading) */
    if (cache[at].idx >= 0) {   /* all taken: the least recently worn gives way, unless a ghost wears it this frame */
        if (cache[at].last == now) { refuse(idx, now); return -1; }
        mem -= cache[at].mem; texn -= cache[at].texn; heap -= cache[at].heap;
        drop(at);
    }
    actor_tex_free(&e0, &h0);
    p0 = spawn_pool_free();
    load_tok -= 1;
    ok = actor_set(ACTOR_HUB + at, idx);
    if (ok) actor_cast_hands(ACTOR_HUB + at);   /* (a model without hands of its own, a player file's: a character's unarmed
                                                   pieces, as the cast's; an import keeps its own) */
    actor_tex_free(&e1, &h1);
    cache[at].mem = p0 - spawn_pool_free();
    cache[at].texn = e0 - e1;
    cache[at].heap = h0 - h1;
    cache[at].tris = actor_tris(ACTOR_HUB + at);
    cache[at].last = now;
    cache[at].idx = idx;
    if (!ok || mem + cache[at].mem > BUDGET_MEM || texn + cache[at].texn > BUDGET_TEXN || heap + cache[at].heap > BUDGET_HEAP) {
        host_log("hub: model %d %s: Claire for now\n", idx, ok ? "over the budget" : "cannot be shown");
        drop(at);
        refuse(idx, now);
        return -1;
    }
    host_log("hub: model %d in the cache (slot %d): %d KB, %d textures, %d KB texture heap, %d triangles\n", idx, at,
             cache[at].mem >> 10, cache[at].texn, cache[at].heap >> 10, cache[at].tris);
    return at;
}

/* the frame hand-off (hub_glue.c hub_frame, in the hub's room): the skeleton loaded, the ghosts of the next frame taken
   from the hub and their looks loaded (loads happen here, between frames, as the co-op partner's) */
void hub_ghost_frame(void)
{
    uint32_t now = (uint32_t)net_ms();
    HubGhostView v[GHOSTS_MAX];
    int n, i;
    ticks++;
    if (!src_ok) {
        BH_PWORK* s = coop_ghost_source();
        if (!s) { gh_n = 0; return; }
        src_ok = 1;
        claire_tris = actor_model_tris(s->mlwP) + (p2obj[2].mlwP ? actor_model_tris(p2obj[2].mlwP) : 0) + coop_ghost_hands_tris();
        host_log("hub: the ghosts' skeleton loaded (Claire, %d triangles)\n", claire_tris);
    }
    if (!ply2.mlwP) { src_ok = 0; gh_n = 0; return; }   /* (its textures went: loaded again next frame) */
    for (i = 0; i < HUB_MODELS; i++)   /* (a room set-up empties the pool with the slots in it, a texture release unloads them) */
        if (cache[i].idx >= 0 && actor_shown_model(ACTOR_HUB + i) != cache[i].idx) cache[i].idx = -1;
    n = hubc_ghosts(v, GHOSTS_MAX, now);
    for (i = gh_n = 0; i < n; i++) {
        gh[gh_n].v = v[i];
        gh[gh_n].slot = cached(&v[i].model, now);
        gh_n++;
    }
    for (i = 0; i < HUB_MODELS; i++)
        if (cache[i].idx >= 0 && now - cache[i].last > IDLE_MS) drop(i);
}

/* a point in view: in front of the camera (the side our own player is on) and within the screen (+ margin); its 640 x 480
   place */
static int on_screen(const NJS_POINT3* p, float margin, float* sx, float* sy)
{
    NJS_POINT2 sc;
    NJS_POINT3 v, vm, me = { plp->px, plp->py, plp->pz };
    njProjectScreen((NJS_MATRIX*)cam.mtx, (NJS_POINT3*)p, &sc);
    njCalcPoint((NJS_MATRIX*)cam.mtx, (NJS_POINT3*)p, &v);
    njCalcPoint((NJS_MATRIX*)cam.mtx, &me, &vm);
    *sx = sc.x - 1728.0f;   /* (GS coordinates: the screen's first pixel is at 1728/1808) */
    *sy = sc.y - 1808.0f;
    if ((v.z < 0) != (vm.z < 0) || fabsf(v.z) < 1.0f) return 0;
    return *sx > -margin && *sx < 640 + margin && *sy > -margin && *sy < 480 + margin;
}

/* ghost g's tag centred above sx, sy (its head's place on screen): smaller and fainter farther away; where a nearer one's
   tag already is (the ghosts come nearest first), lifted above it once, else left out */
static void tag_add(const HubGhostView* g, float sx, float sy)
{
    char sfx[5];
    float k = g->dist <= 20 ? 1.0f : 1.0f - (g->dist - 20) / (TAG_RANGE - 20), sc = 0.3f + 0.22f * k, w, h = 28 * sc;   /* (h: a line of the game's font at sc) */
    int i, tries;
    hub_id_suffix(g->id, sfx);
    snprintf(tags[tags_n].text, sizeof(tags[0].text), "%s#%s", g->name, sfx);
    pc_ui_raw(1);   /* (a name: never translated) */
    pc_ui_tight_apos(1);
    w = pc_ui_text_w(tags[tags_n].text, sc);
    tags[tags_n].gw = g->rflags & HUB_RF_HOSTING ? pc_ui_text_w(TAG_GAME(), sc * 0.8f) + 10 * sc : 0;   /* (the host of a listed game) */
    w += tags[tags_n].gw;
    pc_ui_tight_apos(0);
    pc_ui_raw(0);
    tags[tags_n].x = sx - w / 2;
    tags[tags_n].y = sy - h;
    for (tries = 0; tries < 2; tries++) {
        for (i = 0; i < tags_n; i++)
            if (tags[tags_n].x < tags[i].x + tags[i].w && tags[i].x < tags[tags_n].x + w &&
                tags[tags_n].y < tags[i].y + 28 * tags[i].sc && tags[i].y < tags[tags_n].y + h) break;
        if (i == tags_n) break;
        tags[tags_n].y = tags[i].y - h;   /* (above the one in the way) */
    }
    if (tries == 2 || tags[tags_n].y < 0 || tags[tags_n].x + w < 0 || tags[tags_n].x > 640) return;
    tags[tags_n].sc = sc;
    tags[tags_n].w = w;
    tags[tags_n].a = k < 0.5f ? 0.35f + 1.3f * k : 1.0f;   /* (fading over the far half) */
    tags[tags_n].label = 0;
    tags_n++;
}

/* the props' labels (HUB.md 6.5), as the name tags: above each prop in view (a fixed camera: where its cut shows it) within
   TAG_RANGE, smaller and fainter farther away, in the language, gold; added before the ghosts' tags, which make room */
static int labels_n;
static void prop_labels(void)
{
    static const char* const key[HUB_PROPS] = { "Create Game", "Change Character" };   /* HUB_PROP_TERMINAL, HUB_PROP_LOCKER */
    Placement p;
    unsigned cases;
    const ExtraShape* sh;
    labels_n = 0;
    for (int i = 0; i < extras_hub_n(); i++) {
        float sx, sy, d, k, sc, w;
        NJS_POINT3 top;
        if (!extras_hub_get(i, &p, &cases, &sh) || sh->hub < 1 || sh->hub > HUB_PROPS) continue;
        d = sqrtf((p.pos[0] - plp->px) * (p.pos[0] - plp->px) + (p.pos[2] - plp->pz) * (p.pos[2] - plp->pz));
        top.x = p.pos[0]; top.y = p.pos[1] + sh->wall_h + 3.0f; top.z = p.pos[2];
        if (d > TAG_RANGE || !(g_tps.on || bhCheckCutArea(p.pos[0], p.pos[2], (char)p.flr) == cam.ncut) || !on_screen(&top, 0, &sx, &sy))
            continue;
        k = d <= 20 ? 1.0f : 1.0f - (d - 20) / (TAG_RANGE - 20);
        sc = 0.34f + 0.22f * k;
        w = pc_ui_text_w(key[sh->hub - 1], sc);   /* (looked up: the language's width) */
        snprintf(tags[tags_n].text, sizeof(tags[0].text), "%s", key[sh->hub - 1]);
        tags[tags_n].x = sx - w / 2; tags[tags_n].y = sy - 28 * sc;
        tags[tags_n].sc = sc; tags[tags_n].w = w; tags[tags_n].gw = 0; tags[tags_n].label = 1;
        tags[tags_n].a = k < 0.5f ? 0.35f + 1.3f * k : 1.0f;
        tags_n++; labels_n++;
    }
}

/* placer_glue.c placer_draw (bhAllDrawModel, after the room's objects): the nearest ghosts in view, posed and drawn */
void hub_ghost_draw(void)
{
    BH_PWORK* src = &ply2;
    int i, tris = 0, want = g_hub.drawn < 1 ? 16 : g_hub.drawn;
    drawn = tags_n = 0;
    prop_labels();
    if (!src_ok || !ply2.mlwP || !gh_n) { last_drawn = 0; return; }
    njControl3D(0);
    bhSetHalfLight();   /* (lit as the players are) */
    /* ... with the characters' ambient (bhAllDrawModel sets it only after placer_draw: the items' was still on) */
    {
        int a = (unsigned char)rom->amb_chr;
        njCnkSetEasyMultiAmbient(rom->amb_r[a], rom->amb_g[a], rom->amb_b[a]);
        njCnkSetSimpleMultiAmbient(rom->amb_r[a], rom->amb_g[a], rom->amb_b[a]);
    }
    for (i = 0; i < gh_n && drawn < want; i++) {
        const HubGhostView* g = &gh[i].v;
        int slot = gh[i].slot, cost;
        float sx, sy, y = g->y;   /* (y up, as the hub's) */
        NJS_POINT3 feet = { g->x, y, g->z }, mid = { g->x, y + 9, g->z }, top = { g->x, y + 18, g->z };
        if (!on_screen(&feet, 60, &sx, &sy) && !on_screen(&mid, 60, &sx, &sy) && !on_screen(&top, 60, &sx, &sy)) continue;
        if (slot >= 0 && cache[slot].idx < 0) slot = -1;
        cost = slot >= 0 ? cache[slot].tris : claire_tris;
        if (tris + cost > BUDGET_TRIS) {   /* over the frame's triangles: Claire if she still fits, else no more ghosts */
            if (slot < 0 || tris + claire_tris > BUDGET_TRIS) break;
            slot = -1;
            cost = claire_tris;
        }
        coop_ghost_pose(g->x, y, g->z, (int)g->ay, g->motion, g->frame);
        if (slot >= 0) { actor_pose(ACTOR_HUB + slot, src); hair(actor_head_part(ACTOR_HUB + slot), g->id); actor_draw(ACTOR_HUB + slot); }
        else { hair(&p2obj[2], g->id); coop_ghost_put(); }
        tris += cost;
        drawn++;
        if (g_hub.nametags != HUB_TAGS_OFF && g->dist <= TAG_RANGE &&
            (g_tps.on || bhCheckCutArea(g->x, g->z, (char)bhCheckFloorNum(y)) == cam.ncut)) {   /* (a fixed camera: only where
                                                    its cut shows, else the walls and stairs between hide the ghost, not its tag) */
            /* its tag above the head (node 5 of the skeleton just posed; a cached model's own head where it has one) */
            float* m = (float*)&ply2.mlwP->owP[5].mtx, hp[3], h;
            NJS_POINT3 head = { m[12], m[13], m[14] };
            if (slot >= 0 && actor_head(ACTOR_HUB + slot, hp)) { head.x = hp[0]; head.y = hp[1]; head.z = hp[2]; }
            h = fabsf(head.y - y);
            head.y += (head.y < y ? -TAG_ABOVE : TAG_ABOVE) * (h > 16 ? h / 16 : 1.0f);
            if (on_screen(&head, 0, &sx, &sy) && tags_n - labels_n < (g_hub.nametags == HUB_TAGS_NEARBY ? TAG_NEAREST : GHOSTS_MAX))
                tag_add(g, sx, sy);
        }
    }
    last_drawn = drawn;
    last_tris = tris;
    {   /* test aid / perf: every 5 s, what was drawn (RECVX_HUB_TEST) */
        static uint32_t t;
        uint32_t now = (uint32_t)net_ms();
        if (hub_test() && now - t >= 5000) {
            t = now;
            printf("test: hub ghosts %d in the hall, %d drawn, %d triangles, %d models cached\n", gh_n, drawn, tris,
                   (cache[0].idx >= 0) + (cache[1].idx >= 0) + (cache[2].idx >= 0) + (cache[3].idx >= 0) + (cache[4].idx >= 0) +
                   (cache[5].idx >= 0) + (cache[6].idx >= 0) + (cache[7].idx >= 0));
            fflush(stdout);
        }
    }
}

/* weapon_glue.c wpn_draw (2D, after the 3D): the props' labels and the tags of the ghosts drawn, smaller farther away */
void hub_tags_draw(void)
{
    for (int i = 0; i < tags_n; i++)   /* (the labels: our texts, in the language) */
        if (tags[i].label) pc_ui_text(tags[i].x, tags[i].y, tags[i].text, tags[i].sc, ((unsigned int)(tags[i].a * 255.0f) & 0xFF) << 24 | 0xE8C878);
    pc_ui_raw(1);   /* (names: never translated) */
    pc_ui_tight_apos(1);
    for (int i = 0; i < tags_n; i++) {
        unsigned int a = ((unsigned int)(tags[i].a * 255.0f) & 0xFF) << 24;
        if (tags[i].label) continue;
        float gx = lang_rtl_text() ? tags[i].x : tags[i].x + tags[i].w - tags[i].gw + 10 * tags[i].sc;   /* (Arabic: the mark first) */
        pc_ui_text(lang_rtl_text() && tags[i].gw ? tags[i].x + tags[i].gw : tags[i].x, tags[i].y, tags[i].text, tags[i].sc, a | 0xFFFFFF);
        if (tags[i].gw) pc_ui_text(gx, tags[i].y + 3 * tags[i].sc, TAG_GAME(), tags[i].sc * 0.8f, a | 0xD6B668);   /* (gold, as the menus' marks) */
    }
    pc_ui_tight_apos(0);
    pc_ui_raw(0);
}

void hub_ghost_free(void)
{
    for (int i = 0; i < HUB_MODELS; i++) drop(i);
    if (src_ok) coop_ghost_release();
    src_ok = 0;
    gh_n = tags_n = labels_n = drawn = last_drawn = 0;
    refused_n = 0;
    free(swing_w);
    swing_w = NULL;
}
