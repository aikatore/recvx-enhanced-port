/* The room file check (parse.c pc_room_check) under AddressSanitizer + UBSan (ctest -L fuzz): a room built here (no
   game data) is accepted, each of its hand-made faults refused, then random mutations: what the check accepts is read
   the way the game's loader reads it (walk(): room.c bhSetRoom and bhFinishRoom, binfunc.c, njplus.c npSkinConvert,
   ps2_texture.c bhSetMemPvpTexture, the chunk draw's handlers), without checks, in a copy of the file's exact size and
   with the game's arrays at their sizes: a read or an index the check let through is a sanitizer report.
     fuzz_room <iterations>            the built room
     fuzz_room <iterations> disc       every room file of RECVX_ISO (RDX_LNK.AFS) is accepted (pc_room_fit) and walked, then mutations
                                       of them (77 without RECVX_ISO)
     fuzz_room file <RM_xxxx.RDX>...   room files (packed, as in the mods folder): accepted or the reason
   (FUZZ_SEED=n: other mutations) */
#include "../include/pc_parse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }
static void put32(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }
static void put16(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }
#define NONE 0xFFFFFFFFu

/* ---------------------------------------------------------------- the loader's reads, unchecked */
static volatile uint32_t sink;
static void touch(const uint8_t* p, size_t k) { for (size_t i = 0; i < k; i++) sink += p[i]; }
static uint32_t g32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t g16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return v; }

static uint8_t vbuf[PC_ROOM_VERTS], strbuf[200], handler[76], palbuf[4096], pxl[1 << 20];   /* the vertex work buffer, NaCnkStrBufTop,
                                                                                               pCnkFuncTbl, palbuf, Ps2_PXLCONV */
typedef struct { uint8_t* b; uint32_t oo, on; uint8_t* tl; uint32_t ntex; uint8_t* names; } Mlb;   /* names: one byte per texture list entry */

static void w_plist(const uint8_t* p, const uint8_t* names)
{
    static const uint8_t cm[7] = { 4, 4, 8, 4, 8, 8, 12 };
    while (p[0] != 255) {
        uint32_t t = p[0], sz;
        sink += handler[t];
        if (t == 0) { p += 2; continue; }
        sz = g16(p + 2);
        if (t <= 3) p += 4;
        else if (t == 8) { sink += names[sz & 0xFFF]; p += 4; }
        else if (t >= 17 && t <= 23) p += 4 + cm[t - 17];
        else if (t == 56) {   /* njCnkCoP3 */
            uint32_t hd = g16(p + 4), ns = hd & 0x3FFF, user = 2 * (hd >> 14);
            if (!ns) abort();
            for (p += 6; ns; ns--, p += 6 + user) sink += vbuf[g16(p)] + vbuf[g16(p + 2)] + vbuf[g16(p + 4)];
        } else if (t >= 64 && t <= 66) {
            uint32_t hd = g16(p + 4), ns = hd & 0x3FFF, user = 2 * (hd >> 14);
            p += 6;
            for (; ns; ns--) {
                uint32_t k = g16(p);
                if (k & 0x8000) k = 0x10000 - k;
                p += 2;
                for (uint32_t v = 0; v < k; v++) {
                    strbuf[v] = vbuf[g16(p)];
                    p += t == 64 ? 2 : 6;
                    if (t == 64 && v >= 2) p += user;
                }
            }
        } else if (t >= 32 && t <= 55) p += 4 + 4 * sz;
        else p += 4 + 2 * sz;
    }
}

static void w_tree(const Mlb* m, uint32_t i, int lv)   /* the draw's walk: a matrix per level */
{
    static uint8_t mtx[128];
    const uint8_t* o = m->b + m->oo + 0x34 * i;
    sink += mtx[lv];
    touch(o, 0x34);
    if (g32(o + 4) != NONE) {
        const uint8_t* md = m->b + g32(o + 4);
        if (g32(md) != NONE) {
            const uint8_t* v = m->b + g32(md);
            uint32_t cnt = g16(v + 6);
            sink += handler[v[0]];
            for (uint32_t k = 0; k < cnt; k++) vbuf[g16(v + 4) + k] = 1;
            touch(v, v[0] == 51 ? 64 + 32 * cnt : 8 + (v[0] == 41 ? 24 : 12) * cnt);
        }
        if (g32(md + 4) != NONE) w_plist(m->b + g32(md + 4), m->names);
    }
    if (g32(o + 44) != NONE) w_tree(m, (g32(o + 44) - m->oo) / 0x34, lv + 1);
    if (g32(o + 48) != NONE) w_tree(m, (g32(o + 48) - m->oo) / 0x34, lv);
}

/* what walk() allocates, freed at its end */
static void* held[4096];
static int nheld;
static void* hold(size_t k) { void* p = calloc(k, 1); if (nheld == 4096) abort(); held[nheld++] = p; return p; }

/* binfunc.c bhMlbBinRealize, then its draw. names: the texture list it draws with (an enemy's part: the list of the
   first model of its kind); NULL: its own, if it has one */
static void w_mlb(uint8_t* o, Mlb* m, uint8_t* names)
{
    uint32_t to = g32(o + 8);
    memset(m, 0, sizeof(*m));
    m->b = o + g16(o + 4);
    m->on = g16(o + 6); m->oo = g32(o + 12);
    m->names = names;
    if (to != NONE) {
        m->tl = m->b + to;
        m->ntex = g32(m->tl + 4);
        touch(m->b + g32(m->tl), 12 * m->ntex);
        if (!names) m->names = hold(m->ntex);
    }
    if (m->oo == NONE) { m->on = 0; return; }
    for (uint32_t i = 0; i < m->on; i++) {
        const uint8_t* ob = m->b + m->oo + 0x34 * i;
        float rad;
        if (g32(ob + 4) == NONE) continue;
        memcpy(&rad, m->b + g32(ob + 4) + 20, 4);
        if (!(rad < 0)) abort();   /* (its offsets would be addresses) */
    }
    w_tree(m, 0, 0);
}

/* njplus.c npSkinConvert */
static const uint8_t* sknp;
static struct { const uint8_t* obj; const uint8_t* tbl; } bone[128];
static int obj_now;
static void w_skin(const Mlb* m, uint32_t i, int pass)
{
    const uint8_t* o = m->b + m->oo + 0x34 * i;
    if (!(g32(o) & 0x20000000)) {
        uint32_t flg = g32(sknp), mno = 0;
        sknp += 4;
        if (flg) {
            mno = g32(sknp); sknp += 4;
            if (flg & 2) {
                uint32_t nb = g32(sknp);
                sknp += 4;
                if (!pass) { bone[mno].obj = o; bone[mno].tbl = sknp; }
                sknp += 4 * nb;
            } else sink += bone[mno].obj != NULL;
        }
        if (pass && (flg & 1)) {
            const uint8_t* v = m->b + g32(m->b + g32(bone[mno].obj + 4));
            for (uint32_t k = 0; k < g16(v + 6); k++) { touch(bone[mno].tbl + 4 * k, 4); touch(v + 64 + 32 * k, 16); }
        }
        if (pass) obj_now++;
    }
    if (g32(o + 44) != NONE) w_skin(m, (g32(o + 44) - m->oo) / 0x34, pass);
    if (g32(o + 48) != NONE) w_skin(m, (g32(o + 48) - m->oo) / 0x34, pass);
}
static void w_skinned(const Mlb* m, const uint8_t* skin)
{
    memset(bone, 0, sizeof(bone));
    for (int pass = 0; pass < 2; pass++) { sknp = skin; obj_now = 0; if (m->on) w_skin(m, 0, pass); }
}

/* ps2_texture.c bhSetMemPvpTexture: the textures it gives go to names[from..] (cap entries). end: the file's (where the
   game finds the end code the PC writes behind the file) */
static uint32_t w_texlist(uint8_t* p, const uint8_t* end, uint8_t* names, uint32_t from)
{
    uint32_t pal[64], pn = 0, nb = 0;
    while (end - p >= 8) {
        uint32_t code = g32(p), sz = g32(p + 4);
        uint8_t* a = p + 32;
        if (code == 0x00494C50u) {
            if (sz) {
                pn = g32(a);
                for (uint32_t i = 0; i < pn; i++) pal[i] = g32(a + 4 + 8 * i + 4);
            }
        } else if (code == 0x324D4954u) {
            uint32_t total = g32(a + 0x80), clut = g32(a + 0x84), img = g32(a + 0x88), it = a[0x93], w = g16(a + 0x94), h = g16(a + 0x96);
            uint32_t ct = it == 4 ? 16 : 256;
            uint8_t* heap = malloc(total + 128);
            if (it != 4 && it != 5) abort();
            touch(a + 256 + img, clut);   /* Ps2CheckTextureAlpha */
            memcpy(heap, a, total + 128);   /* Ps2TextureMalloc */
            touch(heap + 0x80 + g16(heap + 0x8C) + img, 4 * g16(heap + 0x8E));   /* Clut_Load_Func */
            memset(pxl, 0, it == 4 ? w * h / 2 : w * h);   /* Tim2_Format_Check */
            memcpy(pxl, heap + 0x100, img);
            touch(heap + 0x80 + g16(heap + 0x8C), w * h * (it == 4 ? 4 : 8) / 8);   /* Tim2_Image_Load */
            free(heap);
            if (a[0x90] >= 5 && a[0x90] <= 8) {
                const uint8_t* cl = a + img + 256;
                for (uint32_t i = 0; i < pn; i++) {
                    uint32_t bk = pal[i] >> 8 & 0xFF, of = pal[i] >> 16;
                    put32(a + 0x14 + 4 * i, pal[i]);   /* PalData */
                    if (bk == 255) bk = 63;
                    memset(palbuf + (bk / 64) * 1024 + (bk & 63) * 16 + of, 1, ct);
                    touch(cl, it == 4 ? 96 : 1024);
                    cl += it == 4 ? 128 : 1024;
                    if (!(pal[i] & 0xFF)) names[from + nb++] = 1;
                }
            } else names[from + nb++] = 1;
        } else break;
        p = a + sz;
    }
    return nb;
}

/* room.c bhSetEneMtn / bhSetRoomMtn, binfunc.c bhMnbBinRealize, Motion.c's key reads */
static void w_motions(const uint8_t* p)
{
    static uint8_t mn[512];
    for (int k = 0;; k++) {
        uint32_t sz = g32(p), fr, on;
        const uint8_t *top, *mt, *md;
        p += 4;
        if (sz == NONE) return;
        sink += mn[k];
        if (!sz) continue;
        top = p + g16(p + 4); on = g16(p + 6);
        mt = top + g32(p + 8);
        md = top + g32(mt); fr = g32(mt + 4);
        if (g32(p + 12) != NONE) touch(top + g32(p + 12), 2 * fr);
        for (uint32_t i = 0; i < 2 * on; i++) if (g32(md + 4 * i) != NONE) touch(top + g32(md + 4 * i), (i & 1 ? 6 : 12) * fr);
        p += sz;
    }
}

static int walk(uint8_t* x, uint32_t n, const PcRoom* info)
{
    static uint8_t jump[100], emtp[128], ot_lp[1300], it_lp[200], efm[450], ef_tex[450], txlp[256], obw[32], itw[32], efid[256], ene_w[255];
    static uint8_t* et[100][64][16];   /* sys->et_lp with room.c pc_et_lp's rows: the texture list of a (type, version, part) */
    static struct { uint8_t* names; int own; } part[128][16];
    uint8_t *obn[32], *itn[32];
    static const uint16_t size[16] = { 0x2A8, 0xE0, 0x24, 0x24, 0x24, 0x44, 0x24, 0x24, 0x24, 0x10, 0x24, 0, 0, 0x808, 0, 0xE0 };
    static const uint8_t cnt_of[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 255, 255, 11, 255, 13 };
    const uint8_t* rw = x + g32(x + 0x10);
    const uint8_t* mt = x + g32(x + 0x14);
    const uint8_t *tex, *end = x + n, *mh;
    uint32_t ptr[16], cnt[14], m = 1, txr = 0, ef_ct = 0, slot = 0, mdl_n[128];
    Mlb room, ml;
    if (info->old) return 0;
    memset(et, 0, sizeof(et)); memset(part, 0, sizeof(part)); memset(mdl_n, 0, sizeof(mdl_n)); memset(ot_lp, 0, sizeof(ot_lp)); memset(it_lp, 0, sizeof(it_lp));
    memset(efm, 0, sizeof(efm));
    touch(rw, 1004);
    for (int i = 0; i < 16; i++) ptr[i] = g32(rw + 4 * i);
    for (int i = 0; i < 14; i++) cnt[i] = g32(rw + 0x80 + 4 * i);
    for (int i = 0; i < 16; i++) if (size[i]) touch(x + ptr[i], (size_t)size[i] * cnt[cnt_of[i]]);
    for (uint32_t i = 0; i < cnt[0]; i++) touch(x + g32(x + ptr[0] + 0x2A8 * i + 4), 0x20 * x[ptr[0] + 0x2A8 * i + 3]);
    touch(x + ptr[11], cnt[10] * cnt[10]);
    for (uint32_t i = 0; i < cnt[11]; i++) touch(x + ptr[13] + 0x808 * i + 8, 0x80 * g16(x + ptr[13] + 0x808 * i + 6));
    if (cnt[12])
        for (uint32_t i = 0; i < g32(x + ptr[14]); i++) {
            const uint8_t* t = x + ptr[14] + g32(x + ptr[14] + 4 + 4 * i);
            for (;; t += 2) { uint16_t c = g16(t); if (c == 0xFFFF) break; if (c == 0xFF02 || c == 0xFF03) t += 2; }
        }
    for (int k = 0; k < 2; k++)   /* light.c: the links */
        for (uint32_t i = 0; i < cnt[k ? 13 : 1]; i++) {
            const uint8_t* e = x + ptr[k ? 15 : 1] + 0xE0 * i;
            switch (g32(e + 12)) { case 2: sink += ene_w[g32(e + 16)]; break; case 3: sink += obw[g32(e + 16)]; break;
                                   case 4: sink += itw[g32(e + 16)]; break; case 5: sink += efid[g32(e + 16)]; break; }
        }
    w_mlb(x + g32(mt), &room, NULL);
    for (uint32_t i = 0; i < cnt[2]; i++) {   /* bhSetEneMdl */
        const uint8_t* e = x + ptr[2] + 0x24 * i;
        uint8_t* p;
        const uint8_t* skp[16] = { 0 };
        uint32_t id = g16(e + 4), ver = e[9], dt, s = slot;
        int mv = -1;
        ene_w[e[10]] = 1;
        sink += jump[id] + emtp[id];
        if (!(g32(e) & 1)) continue;
        slot++;
        for (p = x + g32(mt + 4 * m++); (dt = g32(p)) != NONE;) {
            p += 4;
            if (!dt) continue;
            if (g32(p) == 0x4B53414Du) {}
            else if (g32(p) == 0x4E494B53u) skp[mdl_n[s]] = p + 4;
            else {
                uint8_t** row = ver < 64 ? et[id][ver] : NULL;   /* (a version past the tables: a row empty each time) */
                int tex = g32(p + 8) != NONE;
                if (tex) mv++;
                w_mlb(p, &ml, mv >= 0 && row ? row[mv] : NULL);
                if (skp[mdl_n[s]]) w_skinned(&ml, skp[mdl_n[s]]);
                if (tex && !(row && row[mv])) {
                    part[s][mdl_n[s]].own = 1; part[s][mdl_n[s]].names = ml.names;
                    if (row) row[mv] = ml.names;
                }
                mdl_n[s]++;
            }
            p += dt;
        }
    }
    for (uint32_t i = 4; i < cnt[3]; i++) {   /* bhSetObjMdl */
        uint8_t* p = x + g32(mt + 4 * m++);
        obw[i] = 1;
        if (!memcmp(p, "MDL", 3)) w_mlb(p, &ml, NULL);
        else { w_mlb(p + 8 + g32(p), &ml, NULL); w_skinned(&ml, p + 8); }
        obn[i] = ml.tl ? ml.names : NULL;
    }
    for (uint32_t i = 0; i < cnt[4]; i++) { itw[i] = 1; w_mlb(x + g32(mt + 4 * m++), &ml, NULL); itn[i] = ml.tl ? ml.names : NULL; }
    /* the texture table (bhSetRoom's second half): the room model's, the enemies' owners, the objects', the items' */
    tex = x + g32(x + 0x20) + 8;
    if (room.tl) { sink += txlp[txr++]; w_texlist(x + g32(tex - 4), end, room.names, 0); }
    for (uint32_t s = 0; s < slot; s++)
        for (uint32_t j = 0; j < mdl_n[s]; j++)
            if (part[s][j].own) { sink += txlp[txr++]; w_texlist(x + g32(tex), end, part[s][j].names, 0); tex += 4; }
    for (uint32_t i = 4; i < cnt[3]; i++) {
        uint32_t id = g16(x + ptr[3] + 0x24 * i + 4);
        if (!obn[i] || ot_lp[id]) continue;
        ot_lp[id] = 1;
        sink += txlp[txr++];
        w_texlist(x + g32(tex), end, obn[i], 0);
        tex += 4;
    }
    for (uint32_t i = 0; i < cnt[4]; i++) {
        uint32_t id = g16(x + ptr[4] + 0x24 * i + 4);
        if (!itn[i] || it_lp[id]) continue;
        it_lp[id] = 1;
        sink += txlp[txr++];
        w_texlist(x + g32(tex), end, itn[i], 0);
        tex += 4;
    }
    for (uint32_t i = 0; i < cnt[5]; i++) {   /* the effects' lists and links */
        const uint8_t* e = x + ptr[5] + 0x44 * i;
        uint32_t id = g16(e + 4);
        efid[i] = 1;
        if (g32(e + 40) > 5 || (int32_t)g32(e + 44) < 0 || (int32_t)g32(e + 48) < 0) abort();   /* bhSetEffectLink: a kind without a work, an index below its array */
        if (((id >= 30 && id < 100) || id >= 400) && !efm[id]) {
            efm[id] = 1;
            ef_ct += w_texlist(x + g32(tex), end, ef_tex, ef_ct);
            tex += 4;
        } else sink += efm[id];
    }
    if (ef_ct != info->eftex) abort();
    /* bhFinishRoom: the motion sets, the mouth and lip data's start */
    mh = x + g32(x + 0x18);
    for (uint32_t i = 0; i <= cnt[2]; i++) if (g32(mh + 4 * i)) w_motions(x + g32(mh + 4 * i));
    for (uint32_t i = cnt[2] + 1; i < cnt[2] + 3; i++) if (g32(mh + 4 * i)) touch(x + g32(mh + 4 * i), 1);
    touch(x + g32(x + 0x1C) + g32(x + g32(x + 0x1C)), 1);   /* scd0, scd1: their first byte */
    touch(x + g32(x + 0x1C) + g32(x + g32(x + 0x1C) + 4), 1);
    while (nheld) free(held[--nheld]);
    return 0;
}

/* b (n bytes) checked; what is accepted walked in a copy of its size */
static int run(const uint8_t* b, size_t n)
{
    PcRoom info;
    char why[160];
    uint8_t* x = malloc(n ? n : 1);
    int ok;
    memcpy(x, b, n);
    ok = pc_room_check(x, (uint32_t)n, &info, why, sizeof why);
    if (ok) walk(x, (uint32_t)n, &info);
    free(x);
    return ok;
}

/* ---------------------------------------------------------------- a room built here */
enum { R_ROM = 0x80, R_N = 0x4000 };
static uint32_t at;   /* the next free byte */
static uint32_t take(uint32_t k) { uint32_t o = at; at += (k + 3) & ~3u; return o; }

/* an MLB of two objects, the second with a mesh of 3 vertices (chunk 51 or 41) and one strip (UV with a texture, plain
   without); its offset */
static uint32_t mk_mlb(uint8_t* d, int tex, int vtype)
{
    enum { TL = 0, NAMES = 8, OBJS = 0x20, MODEL = 0x88, VL = 0xA0, PL = 0x140, LEN = 0x170 };
    uint32_t o = take(16 + LEN);
    uint8_t* b = d + o + 16;
    float r = -1.0f;
    memcpy(d + o, "MDL\x80", 4); put16(d + o + 4, 16); put16(d + o + 6, 2); put32(d + o + 8, tex ? TL : NONE); put32(d + o + 12, OBJS);
    put32(b + TL, NAMES); put32(b + TL + 4, (uint32_t)tex);
    put32(b + OBJS + 4, NONE); put32(b + OBJS + 44, OBJS + 0x34); put32(b + OBJS + 48, NONE);
    put32(b + OBJS + 0x34 + 4, MODEL); put32(b + OBJS + 0x34 + 44, NONE); put32(b + OBJS + 0x34 + 48, NONE);
    put32(b + MODEL, VL); put32(b + MODEL + 4, PL); memcpy(b + MODEL + 20, &r, 4);
    b[VL] = (uint8_t)vtype; put16(b + VL + 6, 3);
    if (tex) {
        static const uint8_t pl[] = { 0x08, 0, 0, 0, 0x42, 0, 11, 0, 1, 0, 3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0xFF, 0 };
        memcpy(b + PL, pl, sizeof(pl));
    } else {
        static const uint8_t pl[] = { 0x40, 0, 5, 0, 1, 0x40, 3, 0, 0, 0, 1, 0, 2, 0, 9, 9, 0xFF, 0 };   /* (a user word after the third vertex) */
        memcpy(b + PL, pl, sizeof(pl));
    }
    return o;
}
/* a texture list: a palette chunk and a 4-bit 4x4 picture on its bank (shared, format 5), or an 8-bit 2x2 of its own
   CLUT; with its end code or without (as the disc's last list ends with the file) */
static uint32_t mk_texlist(uint8_t* d, int shared, int ended)
{
    uint32_t img = shared ? 8 : 4, clut = shared ? 128 : 1024, o = take((shared ? 32 + 12 : 0) + 32 + 0x100 + img + clut + (ended ? 8 : 0));
    uint8_t* p = d + o;
    if (shared) { memcpy(p, "PLI", 4); put32(p + 4, 12); put32(p + 32, 1); p[32 + 4 + 4 + 1] = 2; p += 32 + 12; }
    memcpy(p, "TIM2", 4); put32(p + 4, 0x100 + img + clut);
    p += 32;
    p[5] = 1; put32(p + 0x80, 0x80 + img + clut); put32(p + 0x84, clut); put32(p + 0x88, img); put16(p + 0x8C, 0x80);
    put16(p + 0x8E, shared ? 16 : 256); p[0x90] = shared ? 5 : 0; p[0x93] = shared ? 4 : 5; put16(p + 0x94, shared ? 4 : 2); put16(p + 0x96, shared ? 4 : 2);
    if (ended) put32(p + 0x100 + img + clut, NONE);
    return o;
}
/* a motion set of one motion over 2 objects and 2 frames */
static uint32_t mk_motions(uint8_t* d)
{
    uint32_t o = take(4 + 16 + 0x60 + 4);
    uint8_t* p = d + o + 4;
    put32(d + o, 16 + 0x60);
    memcpy(p, "MTN", 3); put16(p + 4, 16); put16(p + 6, 2); put32(p + 8, 0); put32(p + 12, 0x5C);
    put32(p + 16, 12); put32(p + 20, 2);   /* the motion: its key table at 12, 2 frames */
    put32(p + 16 + 12, 0x1C); put32(p + 16 + 16, 0x34); put32(p + 16 + 20, NONE); put32(p + 16 + 24, 0x40);
    put32(d + o + 4 + 16 + 0x60, NONE);
    return o;
}
static uint32_t ROOM_MDL, ENE_LIST, OBJ_MDL, TEXTAB, MODTAB, MOTTAB, SCRIPTS, REC[16];
static uint32_t mk_room(uint8_t* d)
{
    static const uint16_t size[16] = { 0x2A8, 0xE0, 0x24, 0x24, 0x24, 0x44, 0x24, 0x24, 0x24, 0x10, 0x24, 4, 0, 0x808, 0x20, 0xE0 };
    static const uint8_t count[16] = { 1, 2, 2, 5, 2, 2, 3, 2, 1, 2, 2, 1, 0, 1, 1, 1 }, cnt_at[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 255, 255, 11, 12, 13 };
    float ver = 10.0f;
    uint32_t area, list[8], nl = 0, sk, o;
    memset(d, 0, R_N);
    at = R_ROM + 0x3EC;
    memcpy(d, &ver, 4); put32(d + 0x10, R_ROM);
    for (int i = 0; i < 16; i++) {
        REC[i] = take((uint32_t)size[i] * count[i]);
        put32(d + R_ROM + 4 * i, REC[i]);
        if (cnt_at[i] != 255) put32(d + R_ROM + 0x80 + 4 * cnt_at[i], count[i]);
    }
    area = take(0x20); d[REC[0] + 3] = 1; put32(d + REC[0] + 4, area);
    put32(d + REC[1] + 12, 2); put32(d + REC[1] + 16, 1);   /* a light on enemy 1 */
    put32(d + REC[2], 1); put16(d + REC[2] + 4, 4); put16(d + REC[2] + 0x24 + 4, 4); d[REC[2] + 0x24 + 10] = 1;   /* two enemies of type 4, the first with models */
    put16(d + REC[3] + 4 * 0x24 + 4, 7);
    put16(d + REC[4] + 4, 12); put16(d + REC[4] + 0x24 + 4, 12);   /* two items of one id: one list */
    put16(d + REC[5] + 4, 30); put16(d + REC[5] + 0x44 + 4, 5); put32(d + REC[5] + 0x44 + 40, 2);   /* an effect with textures, one linked to enemy 0 */
    put16(d + REC[13] + 6, 2);
    put32(d + REC[14], 1); put32(d + REC[14] + 4, 8); put16(d + REC[14] + 8, 0x41); put16(d + REC[14] + 10, 0xFF03); put16(d + REC[14] + 12, 0xFFFF);
    put16(d + REC[14] + 14, 0xFFFF);   /* a message: a glyph, an item's name (the operand is not the end), the end */
    MODTAB = take(4 * (1 + 1 + 1 + 2)); put32(d + 0x14, MODTAB);
    ROOM_MDL = mk_mlb(d, 1, 41); put32(d + MODTAB, ROOM_MDL);
    ENE_LIST = at; put32(d + MODTAB + 4, ENE_LIST);
    o = take(4); sk = take(4 + 4 * 7); put32(d + o, 4 + 4 * 7); memcpy(d + sk, "SKIN", 4);   /* object 0: no flag; object 1: bone 0 with its table of 3, moved */
    put32(d + sk + 8, 3); put32(d + sk + 12, 0); put32(d + sk + 16, 3);
    o = take(4); put32(d + o, 16 + 0x170); mk_mlb(d, 1, 51);
    o = take(4); put32(d + o, 16 + 0x170); mk_mlb(d, 0, 51);   /* a second part without textures: the first's */
    o = take(4); put32(d + o, NONE);
    OBJ_MDL = take(8 + 4 * 7); put32(d + MODTAB + 8, OBJ_MDL);   /* the object: the skin form */
    put32(d + OBJ_MDL, 4 * 7); put32(d + OBJ_MDL + 8 + 4, 3); put32(d + OBJ_MDL + 8 + 8, 0); put32(d + OBJ_MDL + 8 + 12, 3);
    mk_mlb(d, 1, 51);
    put32(d + MODTAB + 12, mk_mlb(d, 1, 51)); put32(d + MODTAB + 16, mk_mlb(d, 0, 51));
    MOTTAB = take(4 * (2 + 3)); put32(d + 0x18, MOTTAB);
    put32(d + MOTTAB, mk_motions(d)); put32(d + MOTTAB + 8, mk_motions(d)); put32(d + MOTTAB + 12, at); take(4);
    SCRIPTS = take(16); put32(d + 0x1C, SCRIPTS); put32(d + SCRIPTS, 8); put32(d + SCRIPTS + 4, 10);
    TEXTAB = take(4 + 4 * 5); put32(d + 0x20, TEXTAB); put32(d + TEXTAB, 5);
    for (int i = 0; i < 5; i++) list[nl++] = mk_texlist(d, i & 1, i < 4);   /* room, enemy, object 7, item 12, effect 30 */
    for (int i = 0; i < 5; i++) put32(d + TEXTAB + 4 + 4 * i, list[i]);
    return at;
}

static void mutate(uint8_t* b, size_t* n, size_t cap)
{
    for (int k = 1 + (int)(rnd() % 4); k > 0 && *n; k--) {
        size_t at_ = rnd() % 3 ? rnd() % *n : rnd() % (*n < 0x1000 ? *n : 0x1000);   /* (the header, the room block and its records more often) */
        switch (rnd() % 8) {
        case 0: b[at_] ^= (uint8_t)(1 << (rnd() % 8)); break;
        case 1: b[at_] = (uint8_t)rnd(); break;
        case 2: { static const uint8_t v[] = { 0, 1, 0x7F, 0x80, 0xFF, 0xFE, 0x10, 0x40 }; b[at_] = v[rnd() % 8]; } break;
        case 3: at_ &= ~(size_t)3; if (at_ + 4 <= *n) { uint32_t v = rnd() % 4 ? rnd() % (uint32_t)(*n + 64) : 0xFFFFFFFFu - rnd() % 4; put32(b + at_, v); } break;
        case 4: if (rnd() % 8 == 0) *n = at_ + 1; break;   /* (cut short) */
        case 5: at_ &= ~(size_t)3; if (at_ + 4 <= *n) put32(b + at_, g32(b + at_) + (rnd() % 2 ? 1 + rnd() % 64 : 0u - (1 + rnd() % 64))); break;
        case 6: if (*n < cap) { size_t add = 1 + rnd() % 32; if (*n + add > cap) add = cap - *n; for (size_t q = 0; q < add; q++) b[*n + q] = (uint8_t)rnd(); *n += add; } break;
        default: at_ &= ~(size_t)1; if (at_ + 2 <= *n) put16(b + at_, (uint16_t)(rnd() % 4 ? rnd() % 512 : rnd())); break;
        }
    }
}

/* ---------------------------------------------------------------- the disc's rooms */
static FILE* iso;
static uint32_t afs_lsn, afs_n;
static int afs_open(void)
{
    const char* path = getenv("RECVX_ISO");
    static uint8_t d[16 * 2048];
    uint32_t at_, len;
    if (!path || !(iso = fopen(path, "rb"))) return 0;
    if (fseeko(iso, 16 * 2048, SEEK_SET) || fread(d, 1, 2048, iso) != 2048) return 0;
    at_ = g32(d + 158); len = g32(d + 166);
    if (len > sizeof d || fseeko(iso, (off_t)at_ * 2048, SEEK_SET) || fread(d, 1, len, iso) != len) return 0;
    for (uint32_t p = 0; p + 33 < len;) {
        if (!d[p]) { p = (p / 2048 + 1) * 2048; continue; }
        if (d[p + 32] == 13 && !memcmp(d + p + 33, "RDX_LNK.AFS;1", 13)) afs_lsn = g32(d + p + 2);
        p += d[p];
    }
    if (!afs_lsn || fseeko(iso, (off_t)afs_lsn * 2048, SEEK_SET) || fread(d, 1, 8, iso) != 8 || memcmp(d, "AFS", 3)) return 0;
    afs_n = g32(d + 4);
    return afs_n > 0 && afs_n < 4096;
}
/* room i expanded: malloc'd, *n bytes; NULL if it does not expand */
static uint8_t* afs_room(uint32_t i, uint32_t* n)
{
    uint8_t e[8], *pk, *out;
    long cap = 1 << 20, r;
    if (fseeko(iso, (off_t)afs_lsn * 2048 + 8 + 8 * i, SEEK_SET) || fread(e, 1, 8, iso) != 8) return NULL;
    if (g32(e + 4) > 64u << 20 || !(pk = malloc(g32(e + 4) + 1))) return NULL;
    if (fseeko(iso, (off_t)afs_lsn * 2048 + g32(e), SEEK_SET) || fread(pk, 1, g32(e + 4), iso) != g32(e + 4)) { free(pk); return NULL; }
    out = malloc((size_t)cap);
    r = pc_prs_expand(pk, (long)g32(e + 4), &out, &cap);
    free(pk);
    if (r < 0) { free(out); return NULL; }
    *n = (uint32_t)r;
    return out;
}

int main(int argc, char** argv)
{
    static uint8_t seed[R_N], b[R_N + 4096];
    long iters = argc > 1 ? atol(argv[1]) : 1000, took = 0;
    PcRoom info;
    char why[160];
    uint32_t sn;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (getenv("FUZZ_SEED")) rs ^= strtoull(getenv("FUZZ_SEED"), NULL, 0) * 0x2545F4914F6CDD1Dull;   /* (another run than ctest's) */
    if (argc > 2 && !strcmp(argv[1], "file")) {
        int bad = 0;
        for (int i = 2; i < argc; i++) {
            FILE* f = fopen(argv[i], "rb");
            static uint8_t pk[64 << 20];
            long cap = 1 << 20, r = -1, k = f ? (long)fread(pk, 1, sizeof pk, f) : -1;
            uint8_t* out = malloc((size_t)cap);
            if (f) fclose(f);
            if (k >= 0) r = pc_prs_expand_ex(pk, k, &out, &cap, 1);
            if (r < 0) { printf("%s: does not expand\n", argv[i]); bad++; }
            else if (!pc_room_check(out, (uint32_t)r, &info, why, sizeof why)) { printf("%s: refused: %s\n", argv[i], why); bad++; }
            else { run(out, (size_t)r); printf("%s: ok (%ld bytes%s)\n", argv[i], r, info.old ? ", an old version" : ""); }
            free(out);
        }
        return bad != 0;
    }
    if (argc > 2 && !strcmp(argv[2], "disc")) {
        uint32_t n, ok = 0;
        if (!afs_open()) { printf("RECVX_ISO not set (or no RDX_LNK.AFS): skipped\n"); return 77; }
        for (uint32_t i = 0; i < afs_n; i++) {   /* every room of the disc is accepted, and read without a report */
            uint8_t* x = afs_room(i, &n);
            if (!x) { printf("FAIL room file %u does not expand\n", i); return 1; }
            if (!pc_room_fit(x, n, &info, why, sizeof why)) printf("FAIL room file %u refused: %s\n", i, why);
            else ok += (uint32_t)run(x, n);
            free(x);
        }
        printf("room fuzz: %u of the disc's %u room files accepted\n", ok, afs_n);
        if (ok != afs_n) return 1;
        for (long it = 0; it < iters; it++) {   /* mutations of them (the size kept) */
            uint8_t* x = afs_room(rnd() % afs_n, &n);
            size_t m = n;
            for (int k = 0; k < 4; k++) { mutate(x, &m, n); took += run(x, m); }
            free(x);
        }
        printf("room fuzz: %ld disc rooms mutated (%ld of the %ld mutations accepted and read as the game does), no sanitizer report\n", iters, took, 4 * iters);
        return 0;
    }
    sn = mk_room(seed);
    CHECK(sn <= R_N);
    if (!pc_room_check(seed, sn, &info, why, sizeof why)) { printf("FAIL the built room is refused: %s\n", why); return 1; }
    CHECK(info.eftex == 1 && !info.old && run(seed, sn));
    /* each fault alone is refused (the review's file: the room block's offset far outside; then one per kind of check) */
#define BAD(change) do { mk_room(b); change; if (pc_room_check(b, sn, &info, why, sizeof why)) { printf("FAIL accepted: %s\n", #change); return 1; } } while (0)
    BAD(put32(b + 0x10, 0x7FFFF000));
    BAD(put32(b + 0x14, sn - 4)); BAD(put32(b + 0x18, sn)); BAD(put32(b + 0x1C, NONE)); BAD(put32(b + 0x20, sn - 4));
    BAD(put32(b + R_ROM, sn));                              /* the cameras past the end */
    BAD(put32(b + R_ROM + 0x80 + 4 * 2, 129));              /* 129 enemy records */
    BAD(put32(b + R_ROM + 0x80 + 4 * 3, 33)); BAD(put32(b + R_ROM + 0x80 + 4 * 5, 0x80000000u));
    BAD(put32(b + REC[0] + 4, sn - 0x10));                  /* a camera's areas */
    BAD(put16(b + REC[2] + 4, 100)); BAD(b[REC[2] + 10] = 255);   /* an enemy's type, its work */
    BAD(put16(b + REC[3] + 4 * 0x24 + 4, 1300)); BAD(put16(b + REC[4] + 4, 200)); BAD(put16(b + REC[5] + 4, 450));
    BAD(put32(b + REC[5] + 0x44 + 40, 6)); BAD(put32(b + REC[5] + 0x44 + 44, NONE));   /* an effect's link */
    BAD(put32(b + REC[1] + 16, 255)); BAD(put16(b + REC[13] + 6, 17)); BAD(put32(b + REC[14] + 4, sn));
    BAD(put16(b + ROOM_MDL + 6, 0xFFFF));                   /* the model's objects */
    BAD(put32(b + ROOM_MDL + 16 + 0x20 + 44, 0x20));        /* an object linked to itself */
    BAD(put32(b + ROOM_MDL + 16 + 0x88, 0x7FFFFFF0));       /* a vertex chunk */
    BAD(b[ROOM_MDL + 16 + 0xA0] = 255); BAD(put16(b + ROOM_MDL + 16 + 0xA0 + 4, PC_ROOM_VERTS - 2));
    BAD(put32(b + ROOM_MDL + 16 + 0x88 + 20, 0));           /* r 0: the offsets taken as addresses */
    BAD(b[ROOM_MDL + 16 + 0x140] = 76); BAD(b[ROOM_MDL + 16 + 0x140 + 4] = 51);   /* a chunk type past the table, a vertex chunk among the polygons */
    BAD(put16(b + ROOM_MDL + 16 + 0x140 + 2, 1));           /* texture 1 of 1 */
    BAD(put16(b + ROOM_MDL + 16 + 0x140 + 12, PC_ROOM_VERTS)); BAD(put16(b + ROOM_MDL + 16 + 0x140 + 10, 195));   /* a strip's index, its length */
    BAD(put32(b + ROOM_MDL + 16 + 4, 0));                   /* no texture list entry for its picture */
    BAD(put32(b + ENE_LIST + 16, 128)); BAD(put32(b + ENE_LIST + 20, 2)); BAD(put32(b + ENE_LIST + 20, 0x7FFFFFFF));   /* the skin: bone, table */
    BAD(put32(b + ENE_LIST, 0x7FFFFFF0)); BAD(put32(b + OBJ_MDL, 0xFFFFFFF0u));
    BAD(put32(b + pc_rd32(b + MOTTAB) + 4 + 16 + 4, 0x10000)); BAD(put32(b + pc_rd32(b + MOTTAB) + 4 + 16 + 12, sn)); BAD(put32(b + pc_rd32(b + MOTTAB), 8));
    BAD(put32(b + SCRIPTS + 4, sn));
    BAD(put32(b + TEXTAB + 4, sn + 1)); BAD(put32(b + pc_rd32(b + TEXTAB + 8) + 32, 28)); BAD((b[pc_rd32(b + TEXTAB + 8) + 32 + 4 + 4 + 1] = 254, put16(b + pc_rd32(b + TEXTAB + 8) + 32 + 4 + 4 + 2, 100)));   /* palettes, a bank's end */
    BAD(put16(b + pc_rd32(b + TEXTAB + 4) + 32 + 0x94, 2048)); BAD(put32(b + pc_rd32(b + TEXTAB + 4) + 32 + 0x80, 0x7FFFFFFF));
    BAD(put32(b + pc_rd32(b + TEXTAB + 4) + 32 + 0x88, 0x200000)); BAD(b[pc_rd32(b + TEXTAB + 4) + 32 + 0x93] = 3);
    { float nan = 0.0f / 0.0f; BAD(memcpy(b, &nan, 4)); }
    /* one picture more than the model's list has entries: refused, and with the list ended before it accepted */
    mk_room(b); put32(b + ROOM_MDL + 16 + 4, 0); put16(b + ROOM_MDL + 6, 0); put32(b + ROOM_MDL + 12, NONE);
    CHECK(!pc_room_check(b, sn, &info, why, sizeof why) && info.cut == pc_rd32(b + TEXTAB + 4));
    CHECK(pc_room_fit(b, sn, &info, why, sizeof why) && pc_rd32(b + pc_rd32(b + TEXTAB + 4)) == NONE && run(b, sn));
    mk_room(b); put32(b, 0); CHECK(pc_room_check(b, sn, &info, why, sizeof why) && info.old);   /* an old version: the game's screen */
    for (uint32_t n = 0; n <= sn; n++) { mk_room(b); run(b, n); }   /* every cut */
    for (long it = 0; it < iters; it++) {
        size_t n = sn;
        memcpy(b, seed, sn);
        mutate(b, &n, sizeof b);
        took += run(b, n);
    }
    printf("room fuzz: %ld iterations (%ld accepted and read as the game does), no sanitizer report\n", iters, took);
    return 0;
}
