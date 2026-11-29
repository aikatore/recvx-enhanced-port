/* Checked reading of files (pc/include/pc_parse.h). Pure: no game state. */
#include "../../include/pc_parse.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- PRS */
static int32_t prs_decode(const uint8_t* s, uint32_t n, uint8_t* d, uint32_t cap, int lax)
{
    uint32_t i = 0, o = 0;
    unsigned field, left, b;
    if (n > INT32_MAX || cap > INT32_MAX) return PC_PRS_BROKEN;
#define NEED(k) do { if (n - i < (k)) return lax & 1 ? (int32_t)o : PC_PRS_BROKEN; } while (0)
    /* a descriptor bit; a new descriptor byte when they run out (Expand_GetDescriptorBit) */
#define BIT() (--left ? 0 : (field = s[i++], left = 8), b = field & 1, field >>= 1, b)
#define REFILL() do { if (left == 1) NEED(1); } while (0)
    NEED(1);
    field = s[i++];
    left = 9;   /* (Expand's extra count: the first byte's 8 bits) */
    for (;;) {
        uint32_t len, dist, w;
        REFILL();
        if (BIT()) {   /* a literal */
            NEED(1);
            if (o == cap) return lax & 2 ? (int32_t)o : PC_PRS_FULL;
            d[o++] = s[i++];
            continue;
        }
        REFILL();
        if (!BIT()) {   /* short copy: 2..5 bytes from up to 256 back */
            REFILL();
            len = BIT() ? 2 : 0;
            REFILL();
            len += BIT() + 1;
            NEED(1);
            dist = 0x100 - s[i++];
        } else {   /* long copy: 3..9 bytes, or 1..256 with a count byte, from up to 8192 back; 0: the end */
            NEED(2);
            w = s[i] | (uint32_t)s[i + 1] << 8;
            i += 2;
            if (!w) return (int32_t)o;
            dist = 0x2000 - (w >> 3);
            len = w & 7;
            if (len) len++;
            else { NEED(1); len = s[i++]; }
        }
        if (dist > o) return PC_PRS_BROKEN;   /* before the output's start */
        if (len + 1 > cap - o) return lax & 2 ? (int32_t)o : PC_PRS_FULL;
        for (uint32_t k = 0; k <= len; k++, o++) d[o] = d[o - dist];
    }
#undef NEED
#undef BIT
#undef REFILL
}
int32_t pc_prs_decode(const uint8_t* s, uint32_t n, uint8_t* d, uint32_t cap) { return prs_decode(s, n, d, cap, 0); }
int32_t pc_prs_decode_head(const uint8_t* s, uint32_t n, uint8_t* d, uint32_t cap) { return prs_decode(s, n, d, cap, 2); }

long pc_prs_expand_ex(const unsigned char* s, long n, unsigned char** out, long* cap, int lax)
{
    if (n < 0 || n > INT32_MAX || *cap <= 0) return -1;
    for (;;) {
        int32_t r = prs_decode(s, (uint32_t)n, *out, (uint32_t)*cap, lax);
        unsigned char* p;
        if (r != PC_PRS_FULL) return r < 0 ? -1 : r;
        if ((unsigned long)*cap >= PC_PRS_MAX || !(p = realloc(*out, (size_t)*cap * 2))) return -1;
        *out = p;
        *cap *= 2;
    }
}
long pc_prs_expand(const unsigned char* s, long n, unsigned char** out, long* cap) { return pc_prs_expand_ex(s, n, out, cap, 0); }

uint32_t pc_prs_pack_literals(const uint8_t* s, uint32_t n, uint8_t* out)
{
    uint32_t o = 1, slot = 0, bits = 0;
#define BIT(b) do { if (bits == 8) { slot = o++; out[slot] = 0; bits = 0; } out[slot] |= (uint8_t)((b) << bits++); } while (0)
    out[0] = 0;
    for (uint32_t i = 0; i < n; i++) { BIT(1); out[o++] = s[i]; }
    BIT(0); BIT(1);   /* the end: a long copy of distance 0 */
    out[o++] = 0; out[o++] = 0;
#undef BIT
    return o;
}


/* ---------------------------------------------------------------- AFS */
int pc_afs_count(const uint8_t* h, uint64_t size)
{
    uint32_t n;
    if (size < 8 || memcmp(h, "AFS", 3)) return -1;
    n = pc_rd32(h + 4);
    return n <= PC_AFS_MAX && pc_range_ok(8, (uint64_t)n * 8, size) ? (int)n : -1;
}

int pc_afs_entry(const uint8_t* t, uint32_t i, uint64_t size, uint32_t* off, uint32_t* len)
{
    *off = pc_rd32(t + 8 + 8 * (size_t)i);
    *len = pc_rd32(t + 12 + 8 * (size_t)i);
    return pc_range_ok(*off, *len, size);
}

/* ---------------------------------------------------------------- .cvxm */
#define CVXM_MAGIC 0x4D495852u   /* "RXIM" (impmodel.h) */
#define CVXM_SKIN 44             /* sizeof(CvxmSkin) */
#define OBJ 0x34                 /* NJS_CNK_OBJECT: evalflags, model, pos, ang, scl, child (44), sibling (48) */
#define NONE 0xFFFFFFFFu

static int no(char* why, int wn, const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    if (why && wn > 0) vsnprintf(why, (size_t)wn, fmt, a);
    va_end(a);
    return 0;
}

/* a model's polygon chunks (ps2_NinjaCnk.c pCnkFuncTbl: each handler's own length) up to the end
   chunk, in b[0, len): strips of the UV kinds (Uvn, Uvh: in batches of 60) with indices below nv,
   texture ids below ntex. Not used by the .cvxm writer and refused: vertex and polygon-list chunks,
   plain strips (a 200-vertex buffer), strips with user data, types past the table. */
static int plist_ok(const uint8_t* b, uint32_t len, uint32_t p, uint32_t nv, uint32_t ntex)
{
    static const uint8_t cm[7] = { 4, 4, 8, 4, 8, 8, 12 };   /* material chunks 17..23: D, A, DA, S, DS, AS, DAS */
    for (;;) {
        uint32_t t, sz, adv;
        if (!pc_range_ok(p, 2, len)) return 0;
        t = b[p];
        if (t == 255) return 1;
        if (t == 0) { p += 2; continue; }
        if (!pc_range_ok(p, 4, len)) return 0;
        sz = pc_rd16(b + p + 2);
        if (t <= 3 || t == 8) {
            if (t == 8 && (sz & 0xFFF) >= ntex) return 0;   /* njSetTextureNumSys: an entry of the texture list */
            adv = 4;
        } else if (t >= 17 && t <= 23) adv = 4 + cm[t - 17];
        else if (t <= 31 || (t >= 59 && t <= 63) || (t >= 67 && t <= 75)) adv = 4 + 2 * sz;
        else if (t == 65 || t == 66) {
            uint32_t q = p + 4, hd, ns;
            if (!pc_range_ok(q, 2, len)) return 0;
            hd = pc_rd16(b + q);
            ns = hd & 0x3FFF;
            if (hd >> 14) return 0;
            q += 2;
            while (ns--) {
                uint32_t n;
                if (!pc_range_ok(q, 2, len)) return 0;
                n = pc_rd16(b + q);
                if (n & 0x8000) n = 0x10000 - n;   /* (negative: the other winding) */
                q += 2;
                if (n < 3 || !pc_range_ok(q, 6 * n, len)) return 0;
                for (uint32_t k = 0; k < n; k++) if (pc_rd16(b + q + 6 * k) >= nv) return 0;
                q += 6 * n;
            }
            adv = q - p;
        } else return 0;
        if (!pc_range_ok(p, adv, len)) return 0;
        p += adv;
    }
}

int pc_cvxm_check(const uint8_t* f, uint32_t n, PcCvxm* out, char* why, int wn)
{
    uint32_t ver, toff, soff, nv, csz, hdr, on, len, oo, to, ntex = 0, ntim = 0, vtx = 0, q;
    const uint8_t *m, *b;
    memset(out, 0, sizeof(*out));
    if (n < 64 || pc_rd32(f) != CVXM_MAGIC) return no(why, wn, "not a .cvxm file");
    ver = pc_rd32(f + 4);
    if (ver < 1 || ver > 6 || pc_rd32(f + 8) != 60) return no(why, wn, "version %u is not known", ver);
    toff = pc_rd32(f + 12); soff = pc_rd32(f + 16); nv = pc_rd32(f + 20);
    /* the chunk list: one MLB, then the end */
    csz = pc_rd32(f + 60);
    if (csz < 16 || !pc_range_ok(64, (uint64_t)csz + 4, n) || pc_rd32(f + 64 + csz) != NONE) return no(why, wn, "bad chunk list");
    m = f + 64;
    hdr = pc_rd16(m + 4); on = pc_rd16(m + 6); to = pc_rd32(m + 8); oo = pc_rd32(m + 12);
    if (memcmp(m, "MDL", 3) || !(m[3] & 0x80) || hdr < 16 || hdr > csz || (64 + hdr) % 16) return no(why, wn, "not a chunk model");
    b = m + hdr;   /* what the MLB's offsets count from */
    len = csz - hdr;
    if (on < 2 || on > PC_CVXM_NODES || oo % 4 || !pc_range_ok(oo, (uint64_t)on * OBJ, len)) return no(why, wn, "bad object table (%u objects)", on);
    if (to != NONE) {   /* NJS_TEXLIST: textures, count; per texture its name's offset, attr, texaddr */
        uint32_t tt;
        if (to % 4 || !pc_range_ok(to, 8, len)) return no(why, wn, "bad texture list");
        tt = pc_rd32(b + to); ntex = pc_rd32(b + to + 4);
        if (ntex > PC_CVXM_TEX || tt % 4 || !pc_range_ok(tt, (uint64_t)ntex * 12, len)) return no(why, wn, "bad texture list");
        for (uint32_t k = 0; k < ntex; k++) {
            uint32_t fn = pc_rd32(b + tt + 12 * k);
            if (fn >= len || !memchr(b + fn, 0, len - fn)) return no(why, wn, "bad texture name");
        }
    }
    for (uint32_t i = 0; i < on; i++) {
        const uint8_t* o = b + oo + OBJ * i;
        uint32_t mo = pc_rd32(o + 4), link[2] = { pc_rd32(o + 44), pc_rd32(o + 48) };
        for (int k = 0; k < 2; k++)   /* child, sibling: a later object (no cycles) */
            if (link[k] != NONE && (link[k] < oo || (link[k] - oo) % OBJ || (link[k] - oo) / OBJ <= i || (link[k] - oo) / OBJ >= on))
                return no(why, wn, "object %u: bad link", i);
        if (mo == NONE) {
            if (i == 1) return no(why, wn, "no mesh on the pelvis");
            continue;
        }
        {   /* NJS_CNK_MODEL: vlist, plist, centre, r (negative: to be relocated) */
            uint32_t vl, pl, cnt = 0;
            float r;
            if (mo % 4 || !pc_range_ok(mo, 24, len)) return no(why, wn, "object %u: bad model", i);
            vl = pc_rd32(b + mo); pl = pc_rd32(b + mo + 4);
            memcpy(&r, b + mo + 20, 4);
            if (!(r < 0)) return no(why, wn, "object %u: bad model", i);
            if (vl != NONE) {   /* vertex chunk 51 (njCnkCvVnPs2): 64-byte header, then 32 bytes per vertex */
                const uint8_t* v;
                if ((hdr + vl) % 16 || !pc_range_ok(vl, 64, len)) return no(why, wn, "object %u: bad vertex chunk", i);
                v = b + vl;
                cnt = pc_rd16(v + 6);
                if (v[0] != 51 || pc_rd16(v + 4) || !cnt || cnt > PC_CVXM_VERTS || !pc_range_ok(vl, 64 + 32 * cnt, len) ||
                    4 + 4 * (uint32_t)pc_rd16(v + 2) != (64 + 32 * cnt > 0x40000 ? 0x40000u : 64 + 32 * cnt))   /* (above 8189 vertices the size word holds 0xFFFF) */
                    return no(why, wn, "object %u: bad vertex chunk", i);
                if (i == 1) vtx = 64 + hdr + vl + 64;
            }
            if (i == 1 && (vl == NONE || cnt != nv)) return no(why, wn, "the pelvis's mesh has not the %u vertices of the skin", nv);
            if (pl != NONE && !plist_ok(b, len, pl, cnt, ntex)) return no(why, wn, "object %u: bad polygon chunks", i);
        }
    }
    /* the texture block (ps2_texture.c bhSetMemPvpTexture): 32-byte chunk headers (code, size), TIM2
       pictures of 4/8 bits with a 32-bit CLUT (pixels at 0x100), one texture-list entry each, then -1 */
    if (toff < 64 + csz + 4) return no(why, wn, "bad texture block");
    for (q = toff;;) {
        uint32_t sz, a, it, w, h, img, clut, need;
        if (!pc_range_ok(q, 8, n)) return no(why, wn, "bad texture block");
        if (pc_rd32(f + q) == NONE) break;
        sz = pc_rd32(f + q + 4);
        if (pc_rd32(f + q) != 0x324D4954u || sz < 0x100 || !pc_range_ok((uint64_t)q + 32, sz, n)) return no(why, wn, "texture %u: bad chunk", ntim);
        a = q + 32;
        it = f[a + 0x93]; w = pc_rd16(f + a + 0x94); h = pc_rd16(f + a + 0x96);
        img = pc_rd32(f + a + 0x88); clut = pc_rd32(f + a + 0x84);
        need = (w * h * (it == 4 ? 4 : 8) + 7) / 8;
        if ((it != 4 && it != 5) || !w || !h || w > 1024 || h > 1024 || img < need || clut < (it == 4 ? 64u : 1024u) ||
            !pc_range_ok(0x100, (uint64_t)img + clut, sz))
            return no(why, wn, "texture %u: not a 4/8-bit picture of its size", ntim);
        if (++ntim > ntex) return no(why, wn, "%u textures for %u texture list entries", ntim, ntex);
        q = a + sz;
    }
    if (!nv || soff % 4 || !pc_range_ok(soff, (uint64_t)nv * CVXM_SKIN, n)) return no(why, wn, "bad skin array (%u vertices)", nv);
    if (ver >= 5 && pc_rd32(f + 48)) {   /* the blink's vertex offsets (16 bytes each), by vertex */
        uint32_t mo = pc_rd32(f + 44), mn = pc_rd32(f + 48);
        if (mo % 4 || mn > nv || !pc_range_ok(mo, (uint64_t)mn * 16, n)) return no(why, wn, "bad morph block");
        for (uint32_t i = 0; i < mn; i++)
            if (pc_rd32(f + mo + 16 * i) >= nv || (i && pc_rd32(f + mo + 16 * i) <= pc_rd32(f + mo + 16 * i - 16))) return no(why, wn, "bad morph block");
        out->morph = mo; out->nmorph = mn;
    }
    if (ver >= 6 && pc_rd32(f + 56)) {   /* the hand poses: a byte per vertex */
        uint32_t ho = pc_rd32(f + 56);
        if (!pc_range_ok(ho, nv, n)) return no(why, wn, "bad hand poses");
        for (uint32_t i = 0; i < nv; i++) if (f[ho + i] > 4) return no(why, wn, "bad hand poses");
        out->hand = ho;
    }
    out->vtx = vtx; out->skin = soff; out->nv = nv; out->end = q + 8;
    return 1;
}

/* ---------------------------------------------------------------- HD textures */
int pc_dds_parse(const uint8_t* d, size_t avail, uint64_t n, PcDds* x)
{
    uint32_t fourcc, flags, legal = 1;
    memset(x, 0, sizeof(*x));
    if (avail < 128 || n < 128 || memcmp(d, "DDS ", 4)) return 0;
    memcpy(&x->h, d + 12, 4); memcpy(&x->w, d + 16, 4); memcpy(&x->mips, d + 28, 4); memcpy(&flags, d + 80, 4); memcpy(&fourcc, d + 84, 4);
    if (!x->mips) x->mips = 1;
    x->off = 128;
    if ((flags & 4) && !memcmp(&fourcc, "DX10", 4)) { if (avail < 148 || n < 148) return 0; memcpy(&x->dxgi, d + 128, 4); x->off = 148; }
    else if (flags & 4) x->dxgi = !memcmp(&fourcc, "DXT1", 4) ? 71 : !memcmp(&fourcc, "DXT3", 4) ? 74 : !memcmp(&fourcc, "DXT5", 4) ? 77 : 0;
    else if (flags & 0x40) { uint32_t bpp, rmask; memcpy(&bpp, d + 88, 4); memcpy(&rmask, d + 92, 4); if (bpp == 32) x->dxgi = rmask == 0xFF ? 28 : 87; }
    switch (x->dxgi) {
    case 71: case 72: x->block = 8; break;
    case 74: case 75: case 77: case 78: case 98: case 99: x->block = 16; break;
    case 28: case 29: break;
    case 87: case 88: case 91: x->bgra = 1; break;
    default: return 0;
    }
    if (!x->w || !x->h || x->w > PC_HD_MAX_DIM || x->h > PC_HD_MAX_DIM) return 0;
    while ((x->w | x->h) >> legal) legal++;   /* the full chain: 1 + log2 of the larger side */
    return x->mips <= legal && pc_range_ok(x->off, pc_dds_level(x, 0), n);
}

uint64_t pc_dds_level(const PcDds* x, uint32_t k)
{
    uint64_t w = k < 32 && x->w >> k ? x->w >> k : 1, h = k < 32 && x->h >> k ? x->h >> k : 1;
    return x->block ? ((w + 3) / 4) * ((h + 3) / 4) * x->block : w * h * 4;
}

int pc_png_size(const uint8_t* d, size_t n, uint32_t* w, uint32_t* h)
{
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    if (n < 24 || memcmp(d, sig, 8) || memcmp(d + 12, "IHDR", 4)) return 0;
    *w = (uint32_t)d[16] << 24 | d[17] << 16 | d[18] << 8 | d[19];
    *h = (uint32_t)d[20] << 24 | d[21] << 16 | d[22] << 8 | d[23];
    return 1;
}

/* ---------------------------------------------------------------- BioRand start kit */
/* the instruction at p, `avail` bytes left: its length, 0 an unknown op, -1 operands past the end
   (raw: reads p[0], and p[1] of the controller ops 100..105) */
static int insn_len(int (*raw)(const uint8_t*), const uint8_t* p, uint32_t avail)
{
    int len;
    if (!avail || (avail < 2 && p[0] >= 100 && p[0] <= 105)) return -1;
    len = raw(p);
    return len <= 0 ? 0 : (uint32_t)len <= avail ? len : -1;
}

int pc_startkit_scan(const uint8_t* d, uint32_t n, uint32_t* at, int max, int (*insn)(const uint8_t*))
{
    static const uint8_t ck[6] = { 0x04, 0x01, 0x01, 0x00, 0x00, 0x01 };   /* Ck ev_flg bit 1 is clear */
    uint32_t hed03, scd0, scd1, o, end;
    int k = 0, len;
    if (n < 0x20) return -1;
    hed03 = pc_rd32(d + 0x1C);   /* RDT_WORK hed03: the room scripts' table (scd0: the entry script) */
    if (!pc_range_ok(hed03, 8, n)) return -1;
    scd0 = pc_rd32(d + hed03); scd1 = pc_rd32(d + hed03 + 4);
    if (scd0 > n - hed03) return -1;
    o = hed03 + scd0;
    end = scd1 > scd0 && scd1 <= n - hed03 ? hed03 + scd1 : n;
    while (end - o >= 8 && d[o]) {   /* to its End (as before: an op of unknown length ends the scan) */
        if ((len = insn_len(insn, d + o, end - o)) <= 0) return len ? -1 : k;
        if (d[o] == 0x01 && !memcmp(d + o + 2, ck, 6)) {   /* IfelCk n: the block to o + 2 + n */
            uint32_t p = o + 8, stop = o + 2 + d[o + 1];
            if (stop < p || stop > end) return -1;
            while (p < stop) {
                const uint8_t* a = d + p;
                if ((len = insn_len(insn, a, stop - p)) <= 0) return -1;
                if (a[0] == 0xC7 || a[0] == 0xC9) {   /* PlItemChangeM old new [count], PlItemTamaSet item u16 count (event.c) */
                    if (a[0] == 0xC7 ? (a[1] >= 156 && a[1] != 0xFF) || a[2] >= 156 : a[1] >= 156 || pc_rd16(a + 2) > 999) return -1;
                    if (k == max) return -1;
                    at[k++] = p;
                }
                p += (uint32_t)len;
            }
            len = (int)(stop - o);   /* past the block */
        }
        o += (uint32_t)len;
    }
    return k;
}

/* ---------------------------------------------------------------- message tables */
uint32_t pc_mes_len(const uint8_t* t, uint32_t max)
{
    int choices = 0;
    for (uint32_t k = 0; k < max; k++) {
        uint16_t c = pc_rd16(t + 2 * k);
        if (c == 0xFFFF) return k + 1;
        if (c == 0xFF04 && ++choices > 16) return 0;
        if (c == 0xFF02 || c == 0xFF03) k++;   /* (its operand) */
    }
    return 0;
}

uint32_t pc_mes_at(const uint8_t* t, uint32_t size, uint32_t i)
{
    uint32_t n, o, end = size;
    if (size < 4 || i >= (n = pc_rd32(t)) || !pc_range_ok(4, 4ull * n, size)) return 0;
    o = pc_rd32(t + 4 + 4 * i);
    if (i + 1 < n && pc_rd32(t + 8 + 4 * i) > o && pc_rd32(t + 8 + 4 * i) < size) end = pc_rd32(t + 8 + 4 * i);   /* (its place: up to the next message) */
    if ((o & 1) || o >= end) return 0;
    return pc_mes_len(t + o, (end - o) / 2);
}

/* ---------------------------------------------------------------- a language's pictures */
typedef struct { uint32_t off, len, ph; uint64_t banks[2]; int np; uint8_t pb[64]; } Tim;   /* ph: the picture header;
    banks: 0..127; pb: the bank of each palette of its CLUT (np of them, in order; 255 a free one) */

/* the banks the last PLI chunk before the TIM2 chunk at c names (bhSetMemPvpTexture: a PLI of size 0 keeps the one
   before; bank 255 is a free one each time, not shared) */
static void tim_banks(const uint8_t* d, uint32_t c, Tim* t)
{
    if (c < 44) return;
    for (uint32_t p = c - 44 + 1; p-- > 0 && c - p < (1u << 16);) {   /* (a PLI chunk: 32 + 4 + 8 n bytes) */
        uint32_t sz, n;
        if (d[p] != 'P' || memcmp(d + p, "PLI", 4)) continue;
        sz = pc_rd32(d + p + 4);
        if (sz == 0 || sz > c - p - 32 || (n = pc_rd32(d + p + 32)) == 0 || n > 64 || sz < 4 + 8 * n) continue;
        for (uint32_t k = 0; k < n; k++) {
            unsigned b = t->pb[k] = d[p + 32 + 4 + 8 * k + 5];
            if (b != 255) t->banks[(b >> 6) & 1] |= 1ull << (b & 63);
        }
        t->np = (int)n;
        return;
    }
}

/* 1: palette i of texture t (picture header ph, a CLUT of clut bytes) goes to a bank of hold; *step: its size in the CLUT */
static int palette_held(const Tim* t, const uint8_t* ph, uint32_t clut, int i, const uint64_t* hold, uint32_t* step)
{
    unsigned b = t->pb[i], nb = ph[19] == 5 ? 16 : 1;   /* (256 colours: 16 banks) */
    *step = nb == 16 ? 1024 : 128;                            /* (bhSetMemPvpTexture's CLUT steps) */
    if (b == 255 || (uint64_t)(i + 1) * *step > clut) return 0;
    for (unsigned k = b; k < b + nb; k++)   /* (as tim_banks: bit 6 the half) */
        if (hold[k >> 6 & 1] >> (k & 63) & 1) return 1;
    return 0;
}

/* the TIM2 files of d (one picture each), at most max */
static int tims(const uint8_t* d, uint32_t n, Tim* t, int max)
{
    int k = 0;
    for (uint32_t o = 0; o + 0x40 <= n && k < max; o++) {
        uint32_t ph, tot, clut, img, hsz;
        if (d[o] != 'T' || memcmp(d + o, "TIM2", 4) || d[o + 4] < 3 || d[o + 4] > 4 || d[o + 5] > 1 || pc_rd16(d + o + 6) != 1 ||
            !memcmp(d + o + 32, "TIM2", 4))   /* (a PVP chunk's header: its TIM2 follows) */
            continue;
        ph = o + (d[o + 5] ? 128 : 16);
        if (!pc_range_ok(ph, 24, n)) continue;
        tot = pc_rd32(d + ph); clut = pc_rd32(d + ph + 4); img = pc_rd32(d + ph + 8); hsz = pc_rd16(d + ph + 12);
        if (tot < 24 || !pc_range_ok(ph, tot, n) || hsz < 24 || (uint64_t)hsz + img + clut > tot) continue;
        t[k].off = o; t[k].len = ph - o + tot; t[k].ph = ph; t[k].banks[0] = t[k].banks[1] = 0; t[k].np = 0;
        if (o >= 32 && !memcmp(d + o - 32, "TIM2", 4)) tim_banks(d, o - 32, &t[k]);   /* (a PVP chunk) */
        o += t[k++].len - 1;
    }
    return k;
}

/* 1: the same picture (the geometry equal: TotalSize .. ImageHeight; the colours within 8, alpha 16) */
static int tim_same(const uint8_t* a, const uint8_t* b)
{
    uint32_t img = pc_rd32(a + 8), hsz = pc_rd16(a + 12), ncol = pc_rd16(a + 14), w = pc_rd16(a + 20), h = pc_rd16(a + 22);
    unsigned ctype = a[18], itype = a[19], bits = itype == 4 ? 4 : 8;
    const uint8_t *ia = a + hsz, *ib = b + hsz, *ca = ia + img, *cb = ib + img;
#define NEAR(x, y) (abs((x)[0] - (y)[0]) <= 8 && abs((x)[1] - (y)[1]) <= 8 && abs((x)[2] - (y)[2]) <= 8 && abs((x)[3] - (y)[3]) <= 16)
    if (memcmp(a, b, 24) || (itype != 4 && itype != 5) || (ctype & 0x3F) != 3 || ncol == 0 || (uint64_t)w * h * bits / 8 > img ||
        4ull * ncol > pc_rd32(a + 4))
        return 0;
    if (!memcmp(ia, ib, img)) {   /* the same pixels: every colour near */
        for (uint32_t i = 0; i < ncol; i++) if (!NEAR(ca + 4 * i, cb + 4 * i)) return 0;
        return 1;
    }
    if (ncol != (bits == 4 ? 16u : 256u)) return 0;   /* (several palettes: which one shows is the game's choice) */
    for (uint32_t p = 0; p < w * h; p++) {
        unsigned x = bits == 4 ? ia[p / 2] >> (p & 1) * 4 & 15 : ia[p], y = bits == 4 ? ib[p / 2] >> (p & 1) * 4 & 15 : ib[p];
        if (bits == 8 && !(ctype & 0x80)) {   /* CSM1: entries 8..15 and 16..23 of each 32 swapped */
            x = (x & ~0x18u) | (x & 8) << 1 | (x & 0x10) >> 1;
            y = (y & ~0x18u) | (y & 8) << 1 | (y & 0x10) >> 1;
        }
        if (!NEAR(ca + 4 * x, cb + 4 * y)) return 0;
    }
#undef NEAR
    return 1;
}

void pc_lang_banks(const uint8_t* l, uint32_t nl, uint64_t keep, uint64_t* banks)
{
    enum { N = 64 };
    Tim t[N];
    int n = tims(l, nl, t, N);
    banks[0] = banks[1] = 0;
    for (int k = 0; k < n; k++)
        if (keep >> k & 1) { banks[0] |= t[k].banks[0]; banks[1] |= t[k].banks[1]; }
}

int pc_lang_parts(const uint8_t* l, uint32_t nl, const uint8_t* d, uint32_t nd, uint64_t keep, int all, const uint64_t* hold, PcPart* out, int max)
{
    enum { N = 2 * PC_PARTS_MAX };
    Tim* t = malloc(2 * N * sizeof(Tim));
    Tim* u = t + N;
    unsigned char swap[N];   /* 1: the disc's texture; 2: the disc's but its palettes of hold's banks */
    int n, m, k, j, changed, np = 0;
    if (!t) return 0;
    n = tims(l, nl, t, N);
    m = tims(d, nd, u, N);
    for (k = 0; k < n; k++) {
        const uint8_t *a = l + t[k].ph, *b = n == m ? d + u[k].ph : NULL;
        swap[k] = 0;
        if (!b || t[k].len != u[k].len || t[k].ph - t[k].off != u[k].ph - u[k].off || memcmp(a, b, 24) ||
            !memcmp(l + t[k].off, d + u[k].off, t[k].len))
            continue;   /* (no twin, or the same bytes) */
        swap[k] = (all && (k >= 64 || !(keep >> k & 1))) || tim_same(a, b);
    }
    do {   /* a bank that a texture staying the language's draws with keeps the language's colours */
        changed = 0;
        for (k = 0; k < n; k++) {
            uint32_t hsz = pc_rd16(l + t[k].ph + 12), img = pc_rd32(l + t[k].ph + 8), clut = pc_rd32(l + t[k].ph + 4);
            const uint8_t *cl = l + t[k].ph + hsz + img, *cd = d + u[k].ph + hsz + img;
            uint32_t step;
            if (!swap[k] || !memcmp(cl, cd, clut)) continue;
            for (int i = 0; swap[k] == 1 && hold && i < t[k].np; i++)   /* (a palette of the font's banks that differs) */
                if (palette_held(&t[k], l + t[k].ph, clut, i, hold, &step) && memcmp(cl + i * step, cd + i * step, step)) {
                    swap[k] = all ? 2 : 0;
                    changed = 1;
                }
            for (j = 0; swap[k] && j < n; j++)
                if (j != k && !swap[j] && ((t[j].banks[0] & t[k].banks[0]) | (t[j].banks[1] & t[k].banks[1]))) { swap[k] = 0; changed = 1; break; }
        }
    } while (changed);
    for (k = 0; k < n && np < max; k++) {
        uint32_t at = t[k].off, c = t[k].ph + pc_rd16(l + t[k].ph + 12) + pc_rd32(l + t[k].ph + 8), step;
        if (!swap[k]) {   /* staying the language's: the disc's global index (bits 0..23; 24, 25 equal; 26.. the bank stays) */
            if (n == m && memcmp(l + at + 8, d + u[k].off + 8, 3) && !((l[at + 11] ^ d[u[k].off + 11]) & 3)) {
                out[np].off = at + 8; out[np].disc = u[k].off + 8; out[np].len = 3; np++;
            }
            continue;
        }
        for (int i = 0; swap[k] == 2 && i <= t[k].np && np < max; i++) {   /* (2: all but those palettes; then the rest) */
            uint32_t to = t[k].off + t[k].len;
            if (i < t[k].np) {
                if (!palette_held(&t[k], l + t[k].ph, pc_rd32(l + t[k].ph + 4), i, hold, &step)) continue;
                to = c + i * step;
            }
            if (to > at) { out[np].off = at; out[np].disc = u[k].off + (at - t[k].off); out[np].len = to - at; np++; }
            if (i < t[k].np) at = to + step;
        }
        if (swap[k] == 1) { out[np].off = t[k].off; out[np].disc = u[k].off; out[np].len = t[k].len; np++; }
    }
    free(t);
    return np;
}

/* ---------------------------------------------------------------- a room's item models */
static int mlb_at(const uint8_t* d, uint32_t n, uint32_t o) { return pc_range_ok(o, 16, n) && !memcmp(d + o, "MDL", 3); }
static uint32_t next_above(const uint8_t* t, uint32_t cnt, uint32_t o, uint32_t lim)   /* the smallest table entry in (o, lim) */
{
    for (uint32_t i = 0; i < cnt; i++) { uint32_t v = pc_rd32(t + 4 * i); if (v > o && v < lim) lim = v; }
    return lim;
}

int pc_room_items(const uint8_t* d, uint32_t n, PcRoomItem* out, int max)
{
    enum { KEYS = 1024 };
    uint32_t keys[KEYS], ids[256 + 64];
    uint32_t h1, h2, h4, rw, ene, obj, itm, nm = 1, i, m = 1, owners = 0, nk = 0, ni, cnt;
    int k = 0;
    if (n < 0x80) return -1;
    rw = pc_rd32(d + 0x10); h1 = pc_rd32(d + 0x14); h2 = pc_rd32(d + 0x18); h4 = pc_rd32(d + 0x20);
    if (!pc_range_ok(rw, 0x3EC, n)) return -1;
    ene = pc_rd32(d + rw + 0x88); obj = pc_rd32(d + rw + 0x8C); itm = pc_rd32(d + rw + 0x90);
    if (ene > 1024 || obj > 256 || itm > 256 || !pc_range_ok(pc_rd32(d + rw + 0x08), 0x24ull * ene, n) ||
        !pc_range_ok(pc_rd32(d + rw + 0x0C), 0x24ull * obj, n) || !pc_range_ok(pc_rd32(d + rw + 0x10), 0x24ull * itm, n) || !pc_range_ok(h4, 4, n))
        return -1;
    const uint8_t *en = d + pc_rd32(d + rw + 0x08), *ob = d + pc_rd32(d + rw + 0x0C), *it = d + pc_rd32(d + rw + 0x10);
    for (i = 0; i < ene; i++) nm += pc_rd32(en + 0x24 * i) & 1;
    nm += (obj > 4 ? obj - 4 : 0) + itm;
    cnt = pc_rd32(d + h4);
    if (!pc_range_ok(h1, 4ull * nm, n) || cnt > 4096 || !pc_range_ok(h4 + 4, 4ull * cnt, n)) return -1;
    const uint8_t *mt = d + h1, *tt = d + h4 + 4;
    for (i = 0; i < ene; i++) {   /* enemies: the first (type, model version, textured part) of each owns the next list */
        const uint8_t* r = en + 0x24 * i;
        uint32_t o, t = 0;
        int32_t dt;
        if (!(pc_rd32(r) & 1)) continue;
        for (o = pc_rd32(mt + 4 * m++); pc_range_ok(o, 4, n) && (dt = (int32_t)pc_rd32(d + o)) != -1; o += 4 + (uint32_t)dt) {
            if (dt < 0 || !pc_range_ok(o + 4, (uint32_t)dt, n)) break;
            if (dt >= 16 && memcmp(d + o + 4, "MASK", 4) && memcmp(d + o + 4, "SKIN", 4) && pc_rd32(d + o + 12) != 0xFFFFFFFFu) {
                uint32_t key = (uint32_t)pc_rd16(r + 4) << 16 | (uint32_t)r[9] << 8 | (t++ & 0xFF), j;
                for (j = 0; j < nk && keys[j] != key; j++) {}
                if (j == nk) { if (nk == KEYS) return -1; keys[nk++] = key; owners++; }
            }
        }
    }
    for (int pass = 0; pass < 2; pass++) {   /* objects 4.., then items: the first textured record of an id owns the next list */
        uint32_t first = pass ? 0 : 4, last = pass ? itm : obj, own[256 + 64];
        ni = 0;
        for (i = first; i < last; i++) {
            const uint8_t* r = (pass ? it : ob) + 0x24 * i;
            uint32_t o = pc_rd32(mt + 4 * m++), at = o, j, tex = 0, ti = 0;
            if (!pass && pc_range_ok(o, 4, n) && !mlb_at(d, n, o)) at = o + 8 + pc_rd32(d + o);   /* (skin size, u32, SKIN, MLB) */
            if (at >= o && mlb_at(d, n, at) && pc_rd32(d + at + 8) != 0xFFFFFFFFu) {
                for (j = 0; j < ni && ids[j] != pc_rd16(r + 4); j++) {}
                if (j == ni) { ids[ni] = pc_rd16(r + 4); own[ni++] = owners++; }
                tex = 1; ti = own[j];
            }
            if (!pass || k == max) continue;
            out[k].id = pc_rd16(r + 4);
            out[k].moff = mlb_at(d, n, o) ? o : 0;
            out[k].mlen = out[k].moff ? next_above(mt, nm, o, h2 > o && h2 <= n ? h2 : n) - o : 0;
            out[k].toff = out[k].tlen = 0;
            if (tex && ti + 1 < cnt && pc_rd32(tt + 4 * (ti + 1)) < n) {   /* (list 0 is the room model's) */
                out[k].toff = pc_rd32(tt + 4 * (ti + 1));
                out[k].tlen = next_above(tt, cnt, out[k].toff, n) - out[k].toff;
            }
            k++;
        }
    }
    return k;
}
