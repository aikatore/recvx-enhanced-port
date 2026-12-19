/*
 * HD texture census (docs/HD_PACK.md "Census"). A pack's replacements are named after the texture as the GS samples it
 * (hdpack.c make_key), which is known only once the texture is drawn. The game's own textures come from TIM2 pictures in
 * the room files' texture lists, uploaded the same way every time (bhSetMemPvpTexture: Ps2CheckTextureAlpha on the
 * palette, Set_GsTex: TBW, TW/TH; Clut_Load_Func: the palette as a 16-wide CT32 image read back in CSM1 order). So the
 * key of each picture can be computed from the file: the 256-byte GS memory blocks of its texels (their arrangement in a
 * block depends only on the texel's place in it, not on TBP or TBW) and its palette as the CLUT buffer would hold it.
 */
#include "hdcensus.h"
#include "gs.h"
#include "../import/chd.h"
#include <string.h>
#define XXH_INLINE_ALL
#include <xxhash.h>

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t rd16(const uint8_t* p) { return p[0] | p[1] << 8; }
static int lg2(uint32_t v) { for (int i = 0; i <= 10; i++) if (v == 1u << i) return i; return -1; }

int hdc_key_cmp(const HdcKey* a, const HdcKey* b)
{
    return a->tex != b->tex ? (a->tex < b->tex ? -1 : 1) : a->clut != b->clut ? (a->clut < b->clut ? -1 : 1)
         : a->bits != b->bits ? (a->bits < b->bits ? -1 : 1) : 0;
}

int hdc_tim2_key(const uint8_t* d, size_t n, size_t t, HdcKey* k, uint32_t* orig, uint32_t* wp, uint32_t* hp)
{
    const uint8_t* p = d + t;
    uint32_t csz, isz, hsz, ncol, w, h, need, rows, pal[256] = { 0 }, np, psm, bw, bh;
    int tw, th;
    size_t img, cl, al;
    XXH3_state_t st;
    if (t > n || n - t < 0xD0) return 0;
    csz = rd32(p + 0x84); isz = rd32(p + 0x88); hsz = rd16(p + 0x8C); ncol = rd16(p + 0x8E);
    w = rd16(p + 0x94); h = rd16(p + 0x96);
    tw = lg2(w); th = lg2(h);
    /* PictFormat 5..8: a palette of the shared banks (sys->ef_pbnk, the PLI chunk), not the picture's: learned in play */
    if ((p[0x90] >= 5 && p[0x90] < 9) || (p[0x93] != 4 && p[0x93] != 5) || p[0x92] != 3 || tw < 0 || th < 0) return 0;
    psm = p[0x93] == 5 ? PSMT8 : PSMT4;   /* (ClutType 3: CT32, as Clut_Load_Func needs; Set_GsTex: sides a power of 2) */
    need = psm == PSMT8 ? w * h : w * h / 2;
    img = t + 0x80 + hsz;
    if (img > n || n - img < need || isz < need) return 0;
    *wp = w; *hp = h;
    /* the palette: Clut_Load_Func loads 16 x rows CT32 texels from after the image, the CLUT load (CSM1) reads entry i at
       (x, y) of them (gs_mem.c clut_pos); Ps2CheckTextureAlpha changed the alpha of ClutSize / 4 entries from + 256 + the
       image first (ClutChange 0: not done yet) */
    np = psm == PSMT8 ? 256 : 16;
    rows = ncol >= 256 ? 16 : ncol / 8;
    cl = img + isz; al = t + 0x100 + isz;
    for (uint32_t i = 0; i < np; i++) {
        uint32_t x = psm == PSMT4 ? (i & 7) : (i & 7) | ((i & 0x10) >> 1), y = psm == PSMT4 ? i >> 3 : ((i & 8) >> 3) | ((i & 0xE0) >> 4);
        size_t at = cl + (size_t)(y * 16 + x) * 4;
        uint8_t c[4];
        if (y >= rows || at > n - 4) continue;   /* (not loaded: what the CLUT buffer held before, unknown) */
        memcpy(c, d + at, 4);
        if (!rd16(p + 0x0E) && at >= al && at - al < csz && !((at - al) & 3)) {
            if (p[0x0C] == 2) c[3] |= c[3] >> 4;                    /* Ps2Alpha4to8 */
            if (p[0x0C] == 2 || p[0x0C] == 6) c[3] = (uint8_t)((c[3] + 1) >> 1);   /* Ps2AlphaIsHalf */
        }
        memcpy(&pal[i], c, 4);
    }
    /* the texels as make_key hashes them: GS memory blocks (16 x 16 T8, 32 x 16 T4) when the texture fills one, else
       the indices row by row */
    bw = psm == PSMT8 ? 16 : 32; bh = 16;
    XXH3_64bits_reset(&st);
    if (w >= bw && h >= bh) {
        uint16_t off[16][32];   /* a texel's byte (T8) / nibble (T4) in its block */
        for (uint32_t y = 0; y < bh; y++)
            for (uint32_t x = 0; x < bw; x++) off[y][x] = (uint16_t)gs_pixel_addr((int)psm, 0, 2, x, y);
        for (uint32_t by = 0; by < h; by += bh)
            for (uint32_t bx = 0; bx < w; bx += bw) {
                uint8_t blk[256];
                memset(blk, 0, sizeof(blk));
                for (uint32_t y = 0; y < bh; y++)
                    for (uint32_t x = 0; x < bw; x++) {
                        size_t px = (size_t)(by + y) * w + bx + x;
                        if (psm == PSMT8) blk[off[y][x]] = d[img + px];
                        else blk[off[y][x] >> 1] |= (uint8_t)(((d[img + px / 2] >> ((px & 1) * 4)) & 15) << ((off[y][x] & 1) * 4));
                    }
                XXH3_64bits_update(&st, blk, 256);
            }
    } else {
        uint8_t row[32];
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                size_t px = (size_t)y * w + x;
                row[x] = psm == PSMT8 ? d[img + px] : (d[img + px / 2] >> ((px & 1) * 4)) & 15;
            }
            XXH3_64bits_update(&st, row, w);
        }
    }
    k->tex = XXH3_64bits_digest(&st);
    k->clut = XXH3_64bits(pal, np * 4);
    k->bits = psm | (uint32_t)tw << 6 | (uint32_t)th << 10;
    if (orig)
        for (size_t i = 0; i < (size_t)w * h; i++)
            orig[i] = pal[psm == PSMT8 ? d[img + i] : (d[img + i / 2] >> ((i & 1) * 4)) & 15];
    return 1;
}

int hdc_room_walk(const uint8_t* d, size_t n, void (*fn)(void* ud, int ent, uint32_t ofs, size_t t), void* ud)
{
    uint32_t tab, cnt;
    if (n < 0x24 || (tab = rd32(d + 0x20)) > n - 4 || (cnt = rd32(d + tab)) > (n - tab - 4) / 4) return 0;
    for (uint32_t i = 0; i < cnt; i++) {   /* bhSetMemPvpTexture: 32-byte chunk headers (code, size), up to code -1 */
        uint32_t o = rd32(d + tab + 4 + 4 * i);
        for (size_t q = o; q <= n - 32 && q >= o;) {
            uint32_t sz = rd32(d + q + 4);
            if (!memcmp(d + q, "TIM2", 4)) fn(ud, (int)i, o, q + 32);
            else if (memcmp(d + q, "PLI", 4)) break;   /* (-1 and anything else end it) */
            if (sz > n - q - 32) break;
            q += 32 + sz;
        }
    }
    return 1;
}

#ifndef HDC_PURE   /* (the tests: the functions above alone) */
/* ---------------- the census in the game ----------------
   A thread of low priority reads every room file of the active set (teleport.c room_each_of: the
   disc's, the mods folder's over them, BioRand's pack over those) and the global files SYSTEM.AFS (the player models,
   weapons; entries as the mods folder or BioRand's pack serve them) and SYSEFF.ALD (the effects), every picture keyed;
   or reads <save>/hd_census.bin (hd_census_br.bin with BioRand's pack) when its key matches: the room files'
   (room_set_key), the global files' (places on the disc, mods files' sizes and times) and this version. The census does
   not depend on the pack: hdpack.c joins the keys with its index as it uses them. A worker thread reads the originals of
   pictures for the content check of replacements loaded ahead (hdcensus_originals). */
#include "../ps2_platform.h"
#include "../audio/audio.h"
#include "../host/biorand.h"
#include "../host/modpack.h"
#include "../host/cast.h"
#include "../host/fileio.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

#define CENSUS_VERSION 1u
#define ORIG_MAX (64u << 20)   /* original texels one request makes at most (the rest are checked when drawn) */
enum { G_SYSTEM, G_SYSEFF, G_FILES };
static const char* const gfile[G_FILES] = { "SYSTEM.AFS", "SYSEFF.ALD" };

typedef struct { HdcKey k; uint16_t file, ent; } Tex;                /* a picture of RM_<file>'s texture table entry `ent` */
typedef struct { uint16_t file, ent; uint32_t ofs, first, n; } Ent;  /* that entry: its offset in the file; its keys fk[first..] */
typedef struct { HdcKey k; uint16_t src, entry; uint32_t ofs; } Glob; /* a picture of gfile[src] (its AFS entry) at ofs */
typedef struct { int room, first, n, nhold; } Room;                   /* the room's keys rk[first..] */
typedef struct Set {
    int br;
    Tex* t; int nt;          /* by file, ent */
    HdcKey* fk;              /* t[i].k */
    Ent* e; int ne;          /* by file, ent */
    Glob* g; int ng;         /* by file, entry, offset */
    HdcKey* gek;             /* g[i].k */
    HdcKey* gk; int ngk;     /* g's keys, each once */
    Room* r; int nr; int nrk;
    HdcKey* rk;
    int* byk; int nbyk;      /* t (i) and g (-1 - i) by key */
} Set;
/* the Set published (ponytail: one replaced by a later census is never freed, a reader may hold it; a census is made once a
   session, again only when BioRand's pack or choice changes) */
static void* set_;
static Set* cur(void) { return SDL_GetAtomicPointer(&set_); }

static const char* mods_dir(void) { return SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods"; }
static int room_of(int file) { return (file / 1000) << 8 | (file / 10) % 100; }   /* RM_SRRC: stage S, room RR, case C */

/* ---- the global files: the disc image's (ISO 9660 root), or the mods folder's / BioRand's pack's (as adx.c serves them) */
typedef struct { uint32_t lsn, size, n; uint32_t ofs[512], len[512]; } Disc;   /* gfile's place; an AFS's entries */
static int iso_find(FILE* iso, const char* name, uint32_t* lsn, uint32_t* size)
{
    uint8_t s[2048], *d;
    uint32_t rl, rs, nl = (uint32_t)strlen(name);
    int ok = 0;
    if (!pc_disc_read(iso, 16 * 2048, s, 2048) || memcmp(s + 1, "CD001", 5)) return 0;
    rl = rd32(s + 158); rs = rd32(s + 166);
    if (rs > (1u << 20) || !(d = malloc(rs))) return 0;
    if (pc_disc_read(iso, (int64_t)rl * 2048, d, rs))
        for (uint32_t p = 0; p + 33 < rs && !ok;) {
            uint8_t len = d[p];
            if (!len) { p = (p / 2048 + 1) * 2048; continue; }
            if (p + len <= rs && d[p + 32] >= nl && !SDL_strncasecmp((const char*)d + p + 33, name, nl) && (d[p + 32] == nl || d[p + 33 + nl] == ';')) {
                *lsn = rd32(d + p + 2); *size = rd32(d + p + 10); ok = 1;
            }
            p += len;
        }
    free(d);
    return ok;
}
static void disc_open(FILE* iso, int src, Disc* g)
{
    uint8_t h[8], e[8 * 512];
    memset(g, 0, sizeof(*g));
    if (!iso || !iso_find(iso, gfile[src], &g->lsn, &g->size)) return;
    if (src != G_SYSTEM) { g->n = 1; g->len[0] = g->size; return; }
    if (!pc_disc_read(iso, (int64_t)g->lsn * 2048, h, 8) || memcmp(h, "AFS", 3)) return;
    g->n = rd32(h + 4) < 512 ? rd32(h + 4) : 512;
    if (!pc_disc_read(iso, (int64_t)g->lsn * 2048 + 8, e, 8 * g->n)) { g->n = 0; return; }   /* (the table in one read: a CHD's hunk once) */
    for (uint32_t i = 0; i < g->n; i++) {
        g->ofs[i] = rd32(e + 8 * i); g->len[i] = rd32(e + 8 * i + 4);
        if (g->ofs[i] > g->size || g->len[i] > g->size - g->ofs[i]) g->len[i] = 0;
    }
}
/* entry i of gfile[src] from a file: the mods folder's or the mod pack's (br, modpack.h), as adx.c serves them; 0: the disc's */
static int global_path(int br, int src, uint32_t i, char* path, size_t n)
{
    char name[64];
    if (src == G_SYSTEM) snprintf(name, sizeof(name), "%s/%u", gfile[src], i); else snprintf(name, sizeof(name), "%s", gfile[src]);
    if (br && pack_path() && pack_serves(name)) { snprintf(path, n, "%s/%s", pack_path(), name); if (SDL_GetPathInfo(path, NULL)) return 1; }
    snprintf(path, n, "%s/%s", mods_dir(), name);
    if (SDL_GetPathInfo(path, NULL)) return 1;
    path[0] = 0;
    return 0;
}
static uint8_t* global_read(FILE* iso, int br, int src, const Disc* g, uint32_t i, size_t* n)
{
    char path[1100];
    uint8_t* d = NULL;
    *n = 0;
    if (global_path(br, src, i, path, sizeof(path))) return SDL_LoadFile(path, n);
    if (i >= g->n || !g->len[i] || !(d = SDL_malloc(g->len[i]))) return NULL;
    if (!pc_disc_read(iso, (int64_t)g->lsn * 2048 + g->ofs[i], d, g->len[i])) { SDL_free(d); return NULL; }
    *n = g->len[i];
    return d;
}
static unsigned fnv(unsigned h, const void* p, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t*)p)[i]) * 16777619u; return h; }
static unsigned global_key(FILE* iso, int br, unsigned h)
{
    for (int s = 0; s < G_FILES; s++) {
        Disc g;
        disc_open(iso, s, &g);
        h = fnv(h, &g.lsn, 4); h = fnv(h, &g.n, 4);
        for (uint32_t i = 0; i < g.n; i++) {
            char path[1100];
            SDL_PathInfo pi;
            uint64_t v[2] = { (uint64_t)g.ofs[i] << 32 | g.len[i], 0 };
            if (global_path(br, s, i, path, sizeof(path)) && SDL_GetPathInfo(path, &pi)) { v[0] = (uint64_t)pi.size; v[1] = (uint64_t)pi.modify_time; h = fnv(h, path, strlen(path)); }
            h = fnv(h, v, sizeof(v));
        }
    }
    return h;
}

/* ---- building */
typedef struct { Tex* t; int nt, ct; Ent* e; int ne, ce; Glob* g; int ng, cg; int file; const uint8_t* d; size_t n; } Build;
static int grow(void** p, int* cap, int n, size_t sz)
{
    void* q;
    if (n < *cap) return 1;
    if (!(q = realloc(*p, (size_t)(*cap * 2 + 256) * sz))) return 0;
    *p = q; *cap = *cap * 2 + 256;
    return 1;
}
static void walk_pic(void* ud, int ent, uint32_t ofs, size_t t)
{
    Build* b = ud;
    HdcKey k;
    uint32_t w, h;
    if (!hdc_tim2_key(b->d, b->n, t, &k, NULL, &w, &h)) return;
    if ((!b->ne || b->e[b->ne - 1].file != b->file || b->e[b->ne - 1].ent != ent) && grow((void**)&b->e, &b->ce, b->ne, sizeof(Ent)))
        b->e[b->ne++] = (Ent){ .file = (uint16_t)b->file, .ent = (uint16_t)ent, .ofs = ofs };
    if (grow((void**)&b->t, &b->ct, b->nt, sizeof(Tex))) b->t[b->nt++] = (Tex){ .k = k, .file = (uint16_t)b->file, .ent = (uint16_t)ent };
}
static void census_room(int file, const unsigned char* d, int n, void* ud)
{
    Build* b = ud;
    b->file = file; b->d = d; b->n = (size_t)n;
    hdc_room_walk(d, (size_t)n, walk_pic, b);
}
static void census_global(FILE* iso, int br, Build* b)
{
    for (int s = 0; s < G_FILES; s++) {
        Disc g;
        disc_open(iso, s, &g);
        for (uint32_t i = 0; i < g.n; i++) {
            size_t n;
            uint8_t* d = global_read(iso, br, s, &g, i, &n);
            for (size_t p = 0; d && p + 0xD0 <= n; p += 4) {   /* (TIM2 pictures wherever they are in it: models' lists, effect lists) */
                HdcKey k;
                uint32_t w, h;
                if (memcmp(d + p, "TIM2", 4) || !hdc_tim2_key(d, n, p, &k, NULL, &w, &h) || !grow((void**)&b->g, &b->cg, b->ng, sizeof(Glob))) continue;
                b->g[b->ng++] = (Glob){ .k = k, .src = (uint16_t)s, .entry = (uint16_t)i, .ofs = (uint32_t)p };
            }
            SDL_free(d);
        }
    }
}

static int tex_cmp(const void* a, const void* b)
{
    const Tex *x = a, *y = b;
    return x->file != y->file ? x->file - y->file : x->ent != y->ent ? x->ent - y->ent : hdc_key_cmp(&x->k, &y->k);
}
static int key_cmp_v(const void* a, const void* b) { return hdc_key_cmp(a, b); }
typedef struct { HdcKey k; int ent; } RoomKey;
static int rkey_cmp(const void* a, const void* b) { int c = hdc_key_cmp(&((const RoomKey*)a)->k, &((const RoomKey*)b)->k); return c ? c : ((const RoomKey*)a)->ent - ((const RoomKey*)b)->ent; }
static int rent_cmp(const void* a, const void* b) { int c = ((const RoomKey*)a)->ent - ((const RoomKey*)b)->ent; return c ? c : hdc_key_cmp(&((const RoomKey*)a)->k, &((const RoomKey*)b)->k); }
static int SDLCALL byk_cmp(void* ud, const void* a, const void* b)
{
    const Set* s = ud;
    int x = *(const int*)a, y = *(const int*)b;
    return hdc_key_cmp(x >= 0 ? &s->t[x].k : &s->g[-1 - x].k, y >= 0 ? &s->t[y].k : &s->g[-1 - y].k);
}
/* the Set of b's pictures (b's arrays become its); NULL out of memory */
static Set* build(Build* b, int br)
{
    Set* s = calloc(1, sizeof(Set));
    RoomKey* tmp;
    int i, k;
    if (!s) return NULL;
    s->br = br;
    s->t = b->t; s->nt = b->nt; s->e = b->e; s->ne = b->ne; s->g = b->g; s->ng = b->ng;
    if (s->nt) qsort(s->t, (size_t)s->nt, sizeof(Tex), tex_cmp);
    s->fk = malloc((size_t)(s->nt + 1) * sizeof(HdcKey));
    s->rk = malloc((size_t)(s->nt + 1) * sizeof(HdcKey));
    s->r = malloc((size_t)(s->nt + 1) * sizeof(Room));
    s->gk = malloc((size_t)(s->ng + 1) * sizeof(HdcKey));
    s->gek = malloc((size_t)(s->ng + 1) * sizeof(HdcKey));
    s->byk = malloc((size_t)(s->nt + s->ng + 1) * sizeof(int));
    tmp = malloc((size_t)(s->nt + 1) * sizeof(RoomKey));
    if (!s->fk || !s->rk || !s->r || !s->gk || !s->gek || !s->byk || !tmp) { free(tmp); return NULL; }   /* (ponytail: the rest leaks) */
    for (i = 0; i < s->nt; i++) s->fk[i] = s->t[i].k;
    for (i = k = 0; i < s->ne; i++) {   /* (e is in file, entry order as walked, t sorted the same way) */
        while (k < s->nt && (s->t[k].file < s->e[i].file || (s->t[k].file == s->e[i].file && s->t[k].ent < s->e[i].ent))) k++;
        s->e[i].first = (uint32_t)k;
        while (k < s->nt && s->t[k].file == s->e[i].file && s->t[k].ent == s->e[i].ent) k++;
        s->e[i].n = (uint32_t)k - s->e[i].first;
    }
    for (i = 0; i < s->nt;) {   /* rooms: the keys of all their files (story cases), each once at its lowest entry, in entry order */
        int room = room_of(s->t[i].file), n = 0, u = 0;
        for (; i < s->nt && room_of(s->t[i].file) == room; i++) tmp[n++] = (RoomKey){ s->t[i].k, s->t[i].ent };
        qsort(tmp, (size_t)n, sizeof(RoomKey), rkey_cmp);
        for (k = 0; k < n; k++) if (!u || hdc_key_cmp(&tmp[u - 1].k, &tmp[k].k)) tmp[u++] = tmp[k];
        qsort(tmp, (size_t)u, sizeof(RoomKey), rent_cmp);
        s->r[s->nr] = (Room){ .room = room, .first = s->nrk, .n = u };
        for (k = 0; k < u; k++) { s->rk[s->nrk++] = tmp[k].k; s->r[s->nr].nhold += !tmp[k].ent; }
        s->nr++;
    }
    free(tmp);
    for (i = 0; i < s->ng; i++) s->gk[i] = s->gek[i] = s->g[i].k;
    if (s->ng) qsort(s->gk, (size_t)s->ng, sizeof(HdcKey), key_cmp_v);
    for (i = k = 0; i < s->ng; i++) if (!k || hdc_key_cmp(&s->gk[k - 1], &s->gk[i])) s->gk[k++] = s->gk[i];
    s->ngk = k;
    for (i = 0; i < s->nt; i++) s->byk[s->nbyk++] = i;
    for (i = 0; i < s->ng; i++) s->byk[s->nbyk++] = -1 - i;
    SDL_qsort_r(s->byk, (size_t)s->nbyk, sizeof(int), byk_cmp, s);
    return s;
}

/* ---- <save>/hd_census.bin: "HDC1", version, key, counts; the pictures (24 bytes: key, file, entry), the entries (8: file,
   entry, offset), the global pictures (28: key, file, entry, offset); little-endian, as the CPUs this runs on */
static void cache_path(int br, char* p, size_t n) { snprintf(p, n, "%s/hd_census%s.bin", g_config.save_dir, br ? "_br" : ""); }
typedef struct { const Build* b; unsigned key; } SaveCtx;
static int cache_fill(FILE* f, void* ud)
{
    const SaveCtx* c = ud;
    uint32_t h[6] = { 0x31434448u, CENSUS_VERSION, c->key, (uint32_t)c->b->nt, (uint32_t)c->b->ne, (uint32_t)c->b->ng };
    int ok = fwrite(h, 4, 6, f) == 6;
    for (int i = 0; ok && i < c->b->nt; i++) ok = fwrite(&c->b->t[i].k, 20, 1, f) == 1 && fwrite(&c->b->t[i].file, 2, 2, f) == 2;
    for (int i = 0; ok && i < c->b->ne; i++) ok = fwrite(&c->b->e[i].file, 2, 2, f) == 2 && fwrite(&c->b->e[i].ofs, 4, 1, f) == 1;
    for (int i = 0; ok && i < c->b->ng; i++) ok = fwrite(&c->b->g[i].k, 20, 1, f) == 1 && fwrite(&c->b->g[i].src, 2, 2, f) == 2 && fwrite(&c->b->g[i].ofs, 4, 1, f) == 1;
    return ok ? 0 : -1;
}
static int cache_load(int br, unsigned key, Build* b)
{
    char path[1100];
    size_t n;
    uint8_t* d;
    uint32_t h[6];
    const uint8_t* p;
    int ok = 0;
    cache_path(br, path, sizeof(path));
    if (!(d = SDL_LoadFile(path, &n))) return 0;
    if (n >= 24) memcpy(h, d, 24);
    if (n >= 24 && h[0] == 0x31434448u && h[1] == CENSUS_VERSION && h[2] == key && h[3] < (1u << 20) && h[4] < (1u << 20) && h[5] < (1u << 20) &&
        n == 24 + (size_t)h[3] * 24 + (size_t)h[4] * 8 + (size_t)h[5] * 28 &&
        (b->t = malloc((h[3] + 1) * sizeof(Tex))) && (b->e = malloc((h[4] + 1) * sizeof(Ent))) && (b->g = malloc((h[5] + 1) * sizeof(Glob)))) {
        p = d + 24;
        for (uint32_t i = 0; i < h[3]; i++, p += 24) { memset(&b->t[i], 0, sizeof(Tex)); memcpy(&b->t[i].k, p, 20); memcpy(&b->t[i].file, p + 20, 4); }
        for (uint32_t i = 0; i < h[4]; i++, p += 8) { memset(&b->e[i], 0, sizeof(Ent)); memcpy(&b->e[i].file, p, 4); memcpy(&b->e[i].ofs, p + 4, 4); }
        for (uint32_t i = 0; i < h[5]; i++, p += 28) { memset(&b->g[i], 0, sizeof(Glob)); memcpy(&b->g[i].k, p, 20); memcpy(&b->g[i].src, p + 20, 4); memcpy(&b->g[i].ofs, p + 24, 4); }
        b->nt = (int)h[3]; b->ne = (int)h[4]; b->ng = (int)h[5];
        ok = 1;
    }
    SDL_free(d);
    return ok;
}

static void census(int br)
{
    uint64_t t0 = SDL_GetTicksNS();
    char why[160];
    FILE* iso = pc_disc_open(g_config.iso_path, why, sizeof(why));
    Build b = { 0 };
    unsigned key = iso ? global_key(iso, br, room_set_key(br, 0x811C9DC5u ^ CENSUS_VERSION)) : 0;
    int cached = key && cache_load(br, key, &b), files = 0;
    Set* s;
    if (!key) { host_log("hd census: cannot read the disc image%s%s\n", iso ? "" : ": ", iso ? "" : why); pc_disc_close(iso); return; }
    if (!cached) {
        files = room_each_of(br, -1, census_room, &b, 0);
        census_global(iso, br, &b);
        if (files > 0) {
            char path[1100];
            SaveCtx c = { &b, key };
            cache_path(br, path, sizeof(path));
            if (pc_save_file(path, "wb", cache_fill, &c)) host_log("hd census: cannot write %s\n", path);
        }
    }
    pc_disc_close(iso);
    if (!(s = build(&b, br))) { host_log("hd census: out of memory\n"); return; }
    SDL_SetAtomicPointer(&set_, s);
    host_log("hd census: %d pictures (%d keys) in %d rooms, %d global pictures (%d keys)%s%s (%u ms, %u KB)\n", s->nt, s->nrk, s->nr, s->ng, s->ngk,
             cached ? ", from " : files > 0 ? "" : ", the room files unreadable", cached ? (br ? "hd_census_br.bin" : "hd_census.bin") : "",
             (unsigned)((SDL_GetTicksNS() - t0) / 1000000),
             (unsigned)(((size_t)s->nt * (sizeof(Tex) + 2 * sizeof(HdcKey) + sizeof(Room) + sizeof(int)) + (size_t)s->ne * sizeof(Ent) +
                         (size_t)s->ng * (sizeof(Glob) + sizeof(HdcKey) + sizeof(int))) >> 10));
}

/* ---- the originals (content checks) */
typedef struct Req { struct Req* next; int n; HdcKey* k; void (*done)(const HdcKey*, uint32_t*, uint32_t, uint32_t); } Req;
typedef struct { Req* r; uint8_t* sent; uint64_t bytes; const uint8_t* d; size_t n; } Serve;
static void serve_pic(Serve* v, size_t t)
{
    HdcKey k;
    uint32_t w, h, *px;
    const HdcKey* f;
    if (!hdc_tim2_key(v->d, v->n, t, &k, NULL, &w, &h) || !(f = bsearch(&k, v->r->k, (size_t)v->r->n, sizeof(HdcKey), key_cmp_v)) || v->sent[f - v->r->k] ||
        v->bytes + (uint64_t)w * h * 4 > ORIG_MAX || !(px = malloc((size_t)w * h * 4)))
        return;
    hdc_tim2_key(v->d, v->n, t, &k, px, &w, &h);
    v->sent[f - v->r->k] = 1;
    v->bytes += (uint64_t)w * h * 4;
    v->r->done(&k, px, w, h);
}
static void serve_walk(void* ud, int ent, uint32_t ofs, size_t t) { (void)ent; (void)ofs; serve_pic(ud, t); }
static void serve_room(int file, const unsigned char* d, int n, void* ud) { Serve* v = ud; (void)file; v->d = d; v->n = (size_t)n; hdc_room_walk(d, (size_t)n, serve_walk, v); }
static void serve(const Set* s, Req* r)
{
    Serve v = { r, calloc((size_t)r->n + 1, 1), 0, NULL, 0 };
    int* src = malloc((size_t)r->n * sizeof(int) + 1), ns = 0, i;
    FILE* iso = NULL;
    if (!v.sent || !src) { free(v.sent); free(src); return; }
    qsort(r->k, (size_t)r->n, sizeof(HdcKey), key_cmp_v);
    for (i = 0; i < r->n; i++) {   /* where each key is: its first picture's room file (number), or global file entry (-1 - src << 12 | entry) */
        int lo = 0, hi = s->nbyk - 1, at = -1, x, j;
        while (lo <= hi) {
            int mid = (lo + hi) / 2, y = s->byk[mid], c = hdc_key_cmp(y >= 0 ? &s->t[y].k : &s->g[-1 - y].k, &r->k[i]);
            if (!c) at = mid;
            if (c >= 0) hi = mid - 1; else lo = mid + 1;
        }
        if (at < 0) continue;
        x = s->byk[at];
        x = x >= 0 ? s->t[x].file : -1 - (s->g[-1 - x].src << 12 | s->g[-1 - x].entry);
        for (j = 0; j < ns && src[j] != x; j++) {}
        if (j == ns) src[ns++] = x;
    }
    for (i = 0; i < ns; i++)
        if (src[i] >= 0) room_each_of(s->br, src[i], serve_room, &v, 0);
        else {
            int f = (-1 - src[i]) >> 12, entry = (-1 - src[i]) & 0xFFF;
            Disc g;
            size_t n;
            uint8_t* d;
            char why[160];
            if (!iso && !(iso = pc_disc_open(g_config.iso_path, why, sizeof(why)))) continue;
            disc_open(iso, f, &g);
            if (!(d = global_read(iso, s->br, f, &g, (uint32_t)entry, &n))) continue;
            v.d = d; v.n = n;
            for (int k = 0; k < s->ng; k++) if (s->g[k].src == f && s->g[k].entry == entry) serve_pic(&v, s->g[k].ofs);
            SDL_free(d);
        }
    pc_disc_close(iso);
    free(v.sent); free(src);
}

/* ---- the threads: the census (low priority: the game's threads first; one at a time), the originals (a worker, started
   with the first census, normal priority: asked for as a room is entered) */
static SDL_AtomicInt wanted, busy;
static SDL_Mutex* wm;
static SDL_Condition* wc;
static Req* reqs;   /* (under wm) */
static int SDLCALL census_thread(void* br)
{
    crash_thread_init();
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    census((int)(intptr_t)br);
    SDL_SetAtomicInt(&busy, 0);
    return 0;
}
static int SDLCALL worker(void* unused)
{
    (void)unused;
    crash_thread_init();
    for (;;) {
        Req* r;
        Set* s;
        SDL_LockMutex(wm);
        while (!reqs) SDL_WaitCondition(wc, wm);
        r = reqs; reqs = r->next;
        SDL_UnlockMutex(wm);
        if ((s = cur())) serve(s, r);
        free(r->k); free(r);
    }
    return 0;
}

void hdcensus_start(void) { SDL_SetAtomicInt(&wanted, 1); }

void hdcensus_frame(void)
{
    static int last_br = -1;
    static unsigned last_id;
    int br;
    unsigned id;
    uint32_t lsn, size;
    SDL_Thread* th;
    if (!SDL_GetAtomicInt(&wanted) || SDL_GetAtomicInt(&busy)) return;
    br = biorand_next(); id = br ? biorand_id() : 0;
    if (br == last_br && id == last_id) return;
    if (!g_config.iso_path[0] || !adx_afs_locate(17, 204, &lsn, &size)) return;   /* (the disc's room archive not open yet) */
    if (!wm) {
        if (!(wm = SDL_CreateMutex()) || !(wc = SDL_CreateCondition()) || !(th = SDL_CreateThread(worker, "hdcensus_orig", NULL))) { SDL_SetAtomicInt(&wanted, 0); return; }
        SDL_DetachThread(th);
    }
    last_br = br; last_id = id;
    SDL_SetAtomicInt(&busy, 1);
    if ((th = SDL_CreateThread(census_thread, "hdcensus", (void*)(intptr_t)br))) SDL_DetachThread(th);
    else SDL_SetAtomicInt(&busy, 0);
}

int hdcensus_originals(const HdcKey* want, int n, void (*done)(const HdcKey* k, uint32_t* px, uint32_t w, uint32_t h))
{
    Req* r;
    if (!cur() || !wm || n <= 0 || !(r = malloc(sizeof(Req)))) return 0;
    if (!(r->k = malloc((size_t)n * sizeof(HdcKey)))) { free(r); return 0; }
    memcpy(r->k, want, (size_t)n * sizeof(HdcKey));
    r->n = n; r->done = done; r->next = NULL;
    SDL_LockMutex(wm);
    { Req** q = &reqs; while (*q) q = &(*q)->next; *q = r; }   /* (in order: a room's before a later one's) */
    SDL_SignalCondition(wc);
    SDL_UnlockMutex(wm);
    return 1;
}

const HdcKey* hdcensus_room(int room, int* n, int* nhold)
{
    const Set* s = cur();
    int lo = 0, hi = s ? s->nr - 1 : -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s->r[mid].room == room) { *n = s->r[mid].n; *nhold = s->r[mid].nhold; return s->rk + s->r[mid].first; }
        if (s->r[mid].room < room) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

const HdcKey* hdcensus_global(int* n)
{
    const Set* s = cur();
    if (!s) return NULL;
    *n = s->ngk;
    return s->gk;
}

/* what the game brings in: the game thread puts the texture table entries (>= 0) and global file entries (-1 - g's index of
   its first picture) in, the render thread takes them out */
#define SPAWN_RING 64
static const Set* sp_set[SPAWN_RING];
static int sp_ent[SPAWN_RING];
static SDL_AtomicInt sp_head, sp_tail;
static void sp_put(const Set* s, int i)
{
    int h = SDL_GetAtomicInt(&sp_head);
    if (h - SDL_GetAtomicInt(&sp_tail) >= SPAWN_RING) return;
    sp_set[h % SPAWN_RING] = s; sp_ent[h % SPAWN_RING] = i;
    SDL_SetAtomicInt(&sp_head, h + 1);
}
void hdcensus_spawn(int file, uint32_t ofs)
{
    const Set* s = cur();
    for (int i = 0; s && i < s->ne; i++)
        if (s->e[i].file == file && s->e[i].ofs == ofs) { sp_put(s, i); return; }
}
void hdcensus_afs(const char* afs, int entry)
{
    const Set* s = cur();
    if (!s || SDL_strcasecmp(afs, gfile[G_SYSTEM])) return;
    for (int i = 0; i < s->ng; i++)   /* (g: by file, entry, as read) */
        if (s->g[i].src == G_SYSTEM && s->g[i].entry == entry) { sp_put(s, -1 - i); return; }
}
const HdcKey* hdcensus_spawned(int* n)
{
    int t = SDL_GetAtomicInt(&sp_tail), i;
    const Set* s;
    if (t == SDL_GetAtomicInt(&sp_head)) return NULL;
    s = sp_set[t % SPAWN_RING]; i = sp_ent[t % SPAWN_RING];
    SDL_SetAtomicInt(&sp_tail, t + 1);
    if (i >= 0) { *n = (int)s->e[i].n; return s->fk + s->e[i].first; }
    i = -1 - i;
    for (*n = 0; i + *n < s->ng && s->g[i + *n].src == s->g[i].src && s->g[i + *n].entry == s->g[i].entry; ++*n) {}
    return s->gek + i;
}
#endif
