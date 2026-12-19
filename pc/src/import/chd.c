/* MAME CHD images, version 5 (chd.h), read in place: the game's disc (cdvd.c), the importers' discs (ob2.c, lang.c
   through imp_read_at), the Dreamcast's GD-ROM (gdrom.c). Our own reading of the formats MAME documents in its sources
   (chd.cpp, chdcodec.cpp, huffman.cpp, cdrom.cpp); the LZMA and deflate decoders are written from the published formats
   (the LZMA SDK's specification, RFC 1951), the FLAC one from the FLAC format specification (RFC 9639), zstd is zstd's
   own decompressor (zstd_dec).
   The header (124 bytes): the four codecs, the logical size, the hunk map's and the metadata's offsets, the hunk and unit
   sizes, a parent's SHA-1 (an image with a parent is refused). The hunk map: per hunk its type (codec 0-3, uncompressed, a
   copy of an earlier hunk), compressed length and offset; Huffman-coded types (run-length), then bit fields. A hunk of
   codec c is that codec's whole output; the CD codecs (cdlz, cdzl, cdzs, cdfl) code the frames' sectors and their subcode
   apart, behind a bitmap of the frames whose sync and ECC were stripped and the sectors' compressed length. */
#include "chd.h"
#include "import.h"
#include "../host/fileio.h"
#include <stdlib.h>
#include <string.h>
#include <zstd.h>

#define CD_SECTOR 2352u
#define CD_FRAME 2448u        /* a CD frame in a CHD: the sector and 96 bytes of subcode */
#define CHD_SLOTS 8           /* decoded hunks kept (8 x 4 KB for a DVD image, 8 x 19 KB for a CD one) */
#define FLAC_BLOCK 4608       /* the largest FLAC block read (chdman's: 2048 samples, 2352 for CD audio) */

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t be48(const uint8_t* p) { return (uint64_t)be32(p) << 16 | (uint32_t)(p[4] << 8 | p[5]); }
static uint64_t be64(const uint8_t* p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
#define FOURCC(s) ((uint32_t)(s)[0] << 24 | (uint32_t)(s)[1] << 16 | (uint32_t)(s)[2] << 8 | (uint32_t)(s)[3])

/* ---------------------------------------------------------------- LZMA (raw stream, known output size) */
typedef struct { const uint8_t *in, *end; uint32_t range, code; int bad; } Rc;
static inline __attribute__((always_inline)) uint8_t rc_in(Rc* r) { if (r->in < r->end) return *r->in++; r->bad = 1; return 0; }
static inline __attribute__((always_inline)) void rc_norm(Rc* r) { if (r->range < (1u << 24)) { r->range <<= 8; r->code = r->code << 8 | rc_in(r); } }
static inline __attribute__((always_inline)) int rc_bit(Rc* r, uint16_t* p)
{
    uint32_t bound = (r->range >> 11) * *p;
    int b;
    if (r->code < bound) { *p += (2048 - *p) >> 5; r->range = bound; b = 0; }
    else { *p -= *p >> 5; r->code -= bound; r->range -= bound; b = 1; }
    rc_norm(r);
    return b;
}
static inline __attribute__((always_inline)) uint32_t rc_tree(Rc* r, uint16_t* p, int bits)
{
    uint32_t m = 1;
    for (int i = 0; i < bits; i++) m = m << 1 | (uint32_t)rc_bit(r, &p[m]);
    return m - (1u << bits);
}
static inline __attribute__((always_inline)) uint32_t rc_rtree(Rc* r, uint16_t* p, int bits)
{
    uint32_t m = 1, s = 0;
    for (int i = 0; i < bits; i++) { int b = rc_bit(r, &p[m]); m = m << 1 | (uint32_t)b; s |= (uint32_t)b << i; }
    return s;
}
typedef struct { uint16_t choice, choice2, low[16][8], mid[16][8], high[256]; } LzLen;
static inline __attribute__((always_inline)) uint32_t lz_len(Rc* r, LzLen* l, int ps)
{
    if (!rc_bit(r, &l->choice)) return rc_tree(r, l->low[ps], 3);
    if (!rc_bit(r, &l->choice2)) return 8 + rc_tree(r, l->mid[ps], 3);
    return 16 + rc_tree(r, l->high, 8);
}
typedef struct {
    uint16_t match[12 << 4], rep[12], g0[12], g1[12], g2[12], rep0long[12 << 4], slot[4][64], pos[115], align[16];
    LzLen len, replen;
    uint16_t lit[0x300 << 3];    /* lc 3, lp 0 */
} LzProbs;

/* lc 3, lp 0, pb 2 (chdman's level 9 settings); 1 if exactly outn bytes were decoded */
int gd_lzma(const uint8_t* in, size_t inn, uint8_t* out, size_t outn)
{
    LzProbs pr;                  /* (14 KB on the import thread's stack) */
    uint16_t* all = (uint16_t*)&pr;
    Rc r = { in, in + inn, 0xFFFFFFFFu, 0, 0 };
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0, state = 0;
    size_t o = 0;
    for (size_t i = 0; i < sizeof(pr) / 2; i++) all[i] = 1024;
    if (rc_in(&r) != 0) return 0;
    for (int i = 0; i < 4; i++) r.code = r.code << 8 | rc_in(&r);
    while (o < outn && !r.bad) {
        int ps = (int)(o & 3);
        if (!rc_bit(&r, &pr.match[state << 4 | ps])) {   /* a literal */
            uint8_t prev = o ? out[o - 1] : 0;
            uint16_t* p = &pr.lit[0x300 * (prev >> 5)];
            uint32_t s = 1;
            if (state >= 7) {
                if (rep0 >= o) return 0;
                uint32_t mb = out[o - rep0 - 1];
                do {
                    uint32_t bit = (mb >> 7) & 1, b;
                    mb <<= 1;
                    b = (uint32_t)rc_bit(&r, &p[((1 + bit) << 8) + s]);
                    s = s << 1 | b;
                    if (b != bit) break;
                } while (s < 0x100);
            }
            while (s < 0x100) s = s << 1 | (uint32_t)rc_bit(&r, &p[s]);
            out[o++] = (uint8_t)s;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        uint32_t len;
        if (rc_bit(&r, &pr.rep[state])) {
            if (!o) return 0;
            if (!rc_bit(&r, &pr.g0[state])) {
                if (!rc_bit(&r, &pr.rep0long[state << 4 | ps])) {   /* a short rep: one byte */
                    state = state < 7 ? 9 : 11;
                    if (rep0 >= o) return 0;
                    out[o] = out[o - rep0 - 1];
                    o++;
                    continue;
                }
            } else {
                uint32_t d;
                if (!rc_bit(&r, &pr.g1[state])) d = rep1;
                else {
                    if (!rc_bit(&r, &pr.g2[state])) d = rep2;
                    else { d = rep3; rep3 = rep2; }
                    rep2 = rep1;
                }
                rep1 = rep0; rep0 = d;
            }
            len = lz_len(&r, &pr.replen, ps);
            state = state < 7 ? 8 : 11;
        } else {
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            len = lz_len(&r, &pr.len, ps);
            state = state < 7 ? 7 : 10;
            uint32_t slot = rc_tree(&r, pr.slot[len < 3 ? len : 3], 6);
            if (slot < 4) rep0 = slot;
            else {
                int nd = (int)(slot >> 1) - 1;
                rep0 = (2 | (slot & 1)) << nd;
                if (slot < 14) rep0 += rc_rtree(&r, pr.pos + rep0 - slot, nd);
                else {
                    uint32_t v = 0;
                    for (int i = 0; i < nd - 4; i++) {
                        r.range >>= 1;
                        r.code -= r.range;
                        uint32_t t = 0 - (r.code >> 31);
                        r.code += r.range & t;
                        rc_norm(&r);
                        v = v << 1 | (t + 1);
                    }
                    rep0 += v << 4;
                    rep0 += rc_rtree(&r, pr.align, 4);
                }
                if (rep0 == 0xFFFFFFFFu) break;   /* the end mark */
            }
            if (rep0 >= o) return 0;
        }
        len += 2;
        for (; len && o < outn; len--, o++) out[o] = out[o - rep0 - 1];
    }
    return o == outn && !r.bad;
}

/* ---------------------------------------------------------------- deflate (raw, known output size) */
typedef struct { const uint8_t* in; size_t n, p; uint32_t buf; int cnt, bad; } Inf;
typedef struct { short count[16], sym[288]; } Huff;
static inline __attribute__((always_inline)) int inf_bits(Inf* s, int need)
{
    uint32_t v = s->buf;
    while (s->cnt < need) {
        if (s->p >= s->n) { s->bad = 1; return 0; }
        v |= (uint32_t)s->in[s->p++] << s->cnt;
        s->cnt += 8;
    }
    s->buf = v >> need;
    s->cnt -= need;
    return (int)(v & ((1u << need) - 1));
}
static inline __attribute__((always_inline)) int inf_decode(Inf* s, const Huff* h)
{
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= inf_bits(s, 1);
        int count = h->count[len];
        if (code - count < first) return h->sym[index + code - first];
        index += count; first += count; first <<= 1; code <<= 1;
        if (s->bad) break;
    }
    s->bad = 1;
    return 0;
}
static int inf_build(Huff* h, const short* len, int n)
{
    short offs[16];
    int left = 1;
    memset(h->count, 0, sizeof(h->count));
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    if (h->count[0] == n) return 0;
    for (int l = 1; l < 16; l++) { left <<= 1; left -= h->count[l]; if (left < 0) return -1; }
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (short)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (short)i;
    return left;
}
int gd_inflate(const uint8_t* in, size_t inn, uint8_t* out, size_t outn)
{
    static const short lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const short lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const short dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const short dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    Inf s = { in, inn, 0, 0, 0, 0 };
    Huff lh, dh;
    size_t o = 0;
    int last;
    do {
        last = inf_bits(&s, 1);
        int type = inf_bits(&s, 2);
        if (type == 0) {   /* stored */
            s.buf = 0; s.cnt = 0;
            if (s.p + 4 > s.n) return 0;
            unsigned len = s.in[s.p] | s.in[s.p + 1] << 8;
            if ((len ^ 0xFFFF) != (unsigned)(s.in[s.p + 2] | s.in[s.p + 3] << 8)) return 0;
            s.p += 4;
            if (s.p + len > s.n || o + len > outn) return 0;
            memcpy(out + o, s.in + s.p, len);
            s.p += len; o += len;
            continue;
        }
        short ln[320];
        if (type == 1) {
            int i = 0;
            for (; i < 144; i++) ln[i] = 8;
            for (; i < 256; i++) ln[i] = 9;
            for (; i < 280; i++) ln[i] = 7;
            for (; i < 288; i++) ln[i] = 8;
            inf_build(&lh, ln, 288);
            for (i = 0; i < 30; i++) ln[i] = 5;
            inf_build(&dh, ln, 30);
        } else if (type == 2) {
            int nlen = inf_bits(&s, 5) + 257, ndist = inf_bits(&s, 5) + 1, ncode = inf_bits(&s, 4) + 4, i;
            if (nlen > 286 || ndist > 30) return 0;
            for (i = 0; i < 19; i++) ln[order[i]] = (short)(i < ncode ? inf_bits(&s, 3) : 0);
            if (inf_build(&lh, ln, 19) != 0) return 0;
            for (i = 0; i < nlen + ndist && !s.bad;) {
                int sym = inf_decode(&s, &lh), rep = 0;
                short v = 0;
                if (sym < 16) { ln[i++] = (short)sym; continue; }
                if (sym == 16) { if (!i) return 0; v = ln[i - 1]; rep = 3 + inf_bits(&s, 2); }
                else if (sym == 17) rep = 3 + inf_bits(&s, 3);
                else rep = 11 + inf_bits(&s, 7);
                if (i + rep > nlen + ndist) return 0;
                while (rep--) ln[i++] = v;
            }
            if (s.bad || ln[256] == 0) return 0;
            if (inf_build(&lh, ln, nlen) < 0 || (inf_build(&lh, ln, nlen) > 0 && nlen - lh.count[0] != 1)) return 0;
            if (inf_build(&dh, ln + nlen, ndist) < 0) return 0;
        } else return 0;
        for (;;) {   /* the codes */
            int sym = inf_decode(&s, &lh);
            if (s.bad) return 0;
            if (sym < 256) { if (o >= outn) return 0; out[o++] = (uint8_t)sym; continue; }
            if (sym == 256) break;
            sym -= 257;
            if (sym >= 29) return 0;
            int len = lbase[sym] + inf_bits(&s, lext[sym]);
            int ds = inf_decode(&s, &dh);
            if (ds >= 30 || s.bad) return 0;
            size_t dist = (size_t)(dbase[ds] + inf_bits(&s, dext[ds]));
            if (dist > o || o + (size_t)len > outn) return 0;
            for (; len; len--, o++) out[o] = out[o - dist];
        }
    } while (!last && !s.bad);
    return o == outn && !s.bad;
}

/* ---------------------------------------------------------------- bits, most significant first (zeros past the end) */
typedef struct { const uint8_t* b; size_t n, p; } Bits;   /* (p: the bit position) */
static inline __attribute__((always_inline)) uint32_t bits_rd(Bits* s, int n)
{
    uint32_t v = 0;
    while (n > 0) {
        size_t i = s->p >> 3;
        int o = (int)(s->p & 7), k = 8 - o < n ? 8 - o : n;
        uint32_t b = i < s->n ? s->b[i] : 0;
        v = v << k | ((b >> (8 - o - k)) & ((1u << k) - 1));
        s->p += (size_t)k;
        n -= k;
    }
    return v;
}
static int32_t bits_sig(Bits* s, int n)
{
    uint32_t v = bits_rd(s, n);
    return n <= 0 ? 0 : n >= 32 ? (int32_t)v : (int32_t)(v << (32 - n)) >> (32 - n);
}
static int bits_over(const Bits* s) { return s->p > s->n * 8; }

/* ---------------------------------------------------------------- Huffman (MAME's canonical codes) */
/* the codes by their lengths: the longest codes first, by symbol within a length; decoded one bit at a time */
typedef struct { int n, max; uint8_t len[256]; uint32_t start[33]; uint16_t cnt[33], first[33], sym[256]; } Huf;
static int huf_build(Huf* h)
{
    uint32_t hist[33] = { 0 }, cur = 0;
    int k = 0;
    for (int i = 0; i < h->n; i++) { if (h->len[i] > h->max) return 0; hist[h->len[i]]++; }
    for (int l = 32; l > 0; l--) {
        uint32_t next = (cur + hist[l]) >> 1;
        if (l != 1 && next * 2 != cur + hist[l]) return 0;
        h->start[l] = cur;
        cur = next;
    }
    for (int l = 1; l <= h->max; l++) {
        h->first[l] = (uint16_t)k;
        h->cnt[l] = (uint16_t)hist[l];
        for (int i = 0; i < h->n; i++) if (h->len[i] == l) h->sym[k++] = (uint16_t)i;
    }
    return 1;
}
static inline __attribute__((always_inline)) int huf_get(const Huf* h, Bits* s)
{
    uint32_t v = 0;
    for (int l = 1; l <= h->max; l++) {
        v = v << 1 | bits_rd(s, 1);
        if (v - h->start[l] < h->cnt[l]) return h->sym[h->first[l] + v - h->start[l]];
    }
    return -1;
}
/* the hunk map's 16 codes: their lengths in 4 bits each, 1 escaping a run (MAME's import_tree_rle) */
static int huf_rle(Huf* h, Bits* s)
{
    int n = 0;
    while (n < h->n) {
        uint32_t v = bits_rd(s, 4);
        if (v != 1) h->len[n++] = (uint8_t)v;
        else if ((v = bits_rd(s, 4)) == 1) h->len[n++] = 1;
        else {
            uint32_t rep = bits_rd(s, 4) + 3;
            if (n + rep > (uint32_t)h->n) return 0;
            while (rep--) h->len[n++] = (uint8_t)v;
        }
    }
    return huf_build(h);
}
/* the codec "huff": the 256 byte codes' lengths, themselves Huffman-coded (24 codes of at most 6 bits; MAME's
   import_tree_huffman), then the bytes */
static int huff_codec(const uint8_t* in, size_t inn, uint8_t* out, size_t outn)
{
    Bits s = { in, inn, 0 };
    Huf sm = { 24, 6 }, h = { 256, 16 };
    int start, count = 0, last = 0;
    sm.len[0] = (uint8_t)bits_rd(&s, 3);
    start = (int)bits_rd(&s, 3) + 1;
    for (int i = 1; i < 24; i++) {
        if (i < start || count == 7) sm.len[i] = 0;
        else { count = (int)bits_rd(&s, 3); sm.len[i] = (uint8_t)(count == 7 ? 0 : count); }
    }
    if (!huf_build(&sm)) return 0;
    for (int i = 0; i < 256;) {
        int v = huf_get(&sm, &s);
        if (v < 0 || bits_over(&s)) return 0;
        if (v) h.len[i++] = (uint8_t)(last = v - 1);
        else {
            int n = (int)bits_rd(&s, 3) + 2;
            if (n == 9) n += (int)bits_rd(&s, 8);   /* (a long run: bits for 256 - 9) */
            for (; n && i < 256; n--) h.len[i++] = (uint8_t)last;
        }
    }
    if (!huf_build(&h)) return 0;
    for (size_t o = 0; o < outn; o++) {
        int v = huf_get(&h, &s);
        if (v < 0) return 0;
        out[o] = (uint8_t)v;
    }
    return !bits_over(&s);
}

/* ---------------------------------------------------------------- FLAC frames (RFC 9639), as chdman writes them */
static int fl_residual(Bits* s, int32_t* o, uint32_t bs, uint32_t order)
{
    uint32_t method = bits_rd(s, 2), po, i = order;
    if (method > 1) return 0;
    po = bits_rd(s, 4);
    if (bs % (1u << po) || (bs >> po) < order) return 0;
    for (uint32_t p = 0; p < 1u << po; p++) {
        uint32_t k = bits_rd(s, method ? 5 : 4), cnt = (bs >> po) - (p ? 0 : order);
        if (k == (method ? 31u : 15u)) {   /* (an escape: the partition's residuals stored, of nb bits) */
            int nb = (int)bits_rd(s, 5);
            for (; cnt; cnt--) o[i++] = bits_sig(s, nb);
        } else
            for (; cnt; cnt--) {
                uint32_t q = 0, v;
                while (!bits_rd(s, 1)) { if (bits_over(s)) return 0; q++; }
                v = q << k | bits_rd(s, (int)k);
                o[i++] = (int32_t)(v >> 1) ^ -(int32_t)(v & 1);
            }
        if (bits_over(s)) return 0;
    }
    return 1;
}
/* a subframe: bs samples of bps bits into o */
static int fl_sub(Bits* s, int32_t* o, uint32_t bs, int bps)
{
    uint32_t t, w = 0, order = 0, i;
    if (bits_rd(s, 1)) return 0;
    t = bits_rd(s, 6);
    if (bits_rd(s, 1)) { w = 1; while (!bits_rd(s, 1)) if (++w >= (uint32_t)bps || bits_over(s)) return 0; }   /* wasted bits */
    bps -= (int)w;
    if (t == 0) { int32_t v = bits_sig(s, bps); for (i = 0; i < bs; i++) o[i] = v; }   /* constant */
    else if (t == 1) for (i = 0; i < bs; i++) o[i] = bits_sig(s, bps);                /* verbatim */
    else if (t >= 8 && t <= 12) {                                                       /* fixed predictor */
        order = t - 8;
        if (order > bs) return 0;
        for (i = 0; i < order; i++) o[i] = bits_sig(s, bps);
        if (!fl_residual(s, o, bs, order)) return 0;
        for (i = order; i < bs; i++) {
            int64_t a = order > 0 ? o[i - 1] : 0, b = order > 1 ? o[i - 2] : 0, c = order > 2 ? o[i - 3] : 0, d = order > 3 ? o[i - 4] : 0;
            int64_t p = order == 1 ? a : order == 2 ? 2 * a - b : order == 3 ? 3 * a - 3 * b + c : order == 4 ? 4 * a - 6 * b + 4 * c - d : 0;
            o[i] = (int32_t)(o[i] + p);
        }
    } else if (t >= 32) {                                                               /* linear prediction */
        int32_t c[32];
        uint32_t prec;
        int shift;
        order = t - 31;
        if (order > bs) return 0;
        for (i = 0; i < order; i++) o[i] = bits_sig(s, bps);
        if ((prec = bits_rd(s, 4) + 1) == 16 || (shift = bits_sig(s, 5)) < 0) return 0;
        for (i = 0; i < order; i++) c[i] = bits_sig(s, (int)prec);
        if (!fl_residual(s, o, bs, order)) return 0;
        for (i = order; i < bs; i++) {
            int64_t sum = 0;
            for (uint32_t j = 0; j < order; j++) sum += (int64_t)c[j] * o[i - 1 - j];
            o[i] = (int32_t)(o[i] + (sum >> shift));
        }
    } else return 0;
    if (w) for (i = 0; i < bs; i++) o[i] = (int32_t)((uint32_t)o[i] << w);
    return !bits_over(s);
}
/* frames of 16-bit stereo (no stream header: chdman leaves it out) into outn bytes of interleaved samples, big- or
   little-endian; ch: two channels of FLAC_BLOCK samples */
static int flac_frames(int32_t* ch, const uint8_t* in, size_t inn, uint8_t* out, size_t outn, int big)
{
    Bits s = { in, inn, 0 };
    int32_t *l = ch, *r = ch + FLAC_BLOCK;
    size_t ns = outn / 4, done = 0;
    while (done < ns) {
        uint32_t bs, rate, ca, ss, u, more;
        if (bits_rd(&s, 15) != 0x7FFC) return 0;   /* the sync code */
        bits_rd(&s, 1);
        bs = bits_rd(&s, 4); rate = bits_rd(&s, 4); ca = bits_rd(&s, 4); ss = bits_rd(&s, 3);
        bits_rd(&s, 1);
        u = bits_rd(&s, 8);   /* the frame number, UTF-8 coded */
        more = u < 0x80 ? 0 : u < 0xC0 ? 9 : u < 0xE0 ? 1 : u < 0xF0 ? 2 : u < 0xF8 ? 3 : u < 0xFC ? 4 : u < 0xFE ? 5 : u == 0xFE ? 6 : 9;
        if (more == 9) return 0;
        bits_rd(&s, 8 * (int)more);
        bs = bs == 1 ? 192 : bs >= 2 && bs <= 5 ? 576u << (bs - 2) : bs == 6 ? bits_rd(&s, 8) + 1 : bs == 7 ? bits_rd(&s, 16) + 1 : bs >= 8 ? 256u << (bs - 8) : 0;
        if (rate == 12) bits_rd(&s, 8);
        else if (rate == 13 || rate == 14) bits_rd(&s, 16);
        bits_rd(&s, 8);   /* (CRC-8) */
        if (!bs || bs > FLAC_BLOCK || rate == 15 || (ss != 0 && ss != 4) || (ca != 1 && (ca < 8 || ca > 10))) return 0;   /* (16 bits, 2 channels) */
        if (!fl_sub(&s, l, bs, 16 + (ca == 9)) || !fl_sub(&s, r, bs, 16 + (ca == 8 || ca == 10))) return 0;
        for (uint32_t i = 0; i < bs && done < ns; i++, done++) {
            int64_t a = l[i], b = r[i];
            if (ca == 8) b = a - b;                                                          /* left, side */
            else if (ca == 9) a += b;                                                        /* side, right */
            else if (ca == 10) { int64_t m = a * 2 | (b & 1); a = (m + b) >> 1; b = (m - b) >> 1; }   /* mid, side */
            uint8_t* p = out + done * 4;
            p[big ? 0 : 1] = (uint8_t)(a >> 8); p[big ? 1 : 0] = (uint8_t)a;
            p[big ? 2 : 3] = (uint8_t)(b >> 8); p[big ? 3 : 2] = (uint8_t)b;
        }
        s.p = (s.p + 7) & ~(size_t)7;
        bits_rd(&s, 16);   /* (CRC-16) */
        if (bits_over(&s)) return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- CHD */
struct Chd {
    FILE* f;
    uint32_t hunkbytes, unitbytes, nhunk, nslot, comp[4];
    uint64_t logical, meta;
    uint8_t* map;                 /* per hunk: type, length (24 bits), offset (48 bits) */
    int* refs;                    /* the map's users (chd_clone: another reader of the same image shares it) */
    uint8_t *src, *tmp, *cache;   /* a hunk's compressed bytes; a CD hunk's sectors; nslot decoded hunks */
    uint32_t tag[CHD_SLOTS];      /* the hunk in each slot (+1; 0 none) */
    ZSTD_DCtx* z;
    int32_t fl[2 * FLAC_BLOCK];   /* (FLAC's channels) */
};

static int cd_codec(uint32_t c) { return c == FOURCC("cdlz") || c == FOURCC("cdzl") || c == FOURCC("cdzs") || c == FOURCC("cdfl"); }
static int known_codec(uint32_t c)
{
    return !c || cd_codec(c) || c == FOURCC("zlib") || c == FOURCC("lzma") || c == FOURCC("zstd") || c == FOURCC("huff") || c == FOURCC("flac");
}

static void chd_free(Chd* c)
{
    if (c->z) ZSTD_freeDCtx(c->z);
    if (!c->refs || __atomic_sub_fetch(c->refs, 1, __ATOMIC_ACQ_REL) <= 0) { free(c->map); free(c->refs); }   /* (0: an open that failed) */
    free(c->src); free(c->tmp); free(c->cache);
    free(c);
}
void chd_close(Chd* c)
{
    if (!c) return;
    if (c->f) fclose(c->f);
    chd_free(c);
}
uint32_t chd_unit(const Chd* c) { return c->unitbytes; }

/* the hunk map (MAME's chd_file::decompress_v5_map); fsize: the file's size (-1 unknown) */
static int read_map(Chd* c, uint64_t mapoff, int64_t fsize, char* err, int en)
{
    FILE* f = c->f;
    if (!c->comp[0]) {   /* uncompressed: a u32 per hunk, its offset / hunkbytes (0: never written, zeros) */
        uint8_t* raw = malloc((size_t)c->nhunk * 4);
        int ok = raw && !fseeko(f, (off_t)mapoff, SEEK_SET) && fread(raw, 4, c->nhunk, f) == c->nhunk;
        for (uint32_t i = 0; ok && i < c->nhunk; i++) {
            uint8_t* m = c->map + 12 * i;
            uint64_t o = (uint64_t)be32(raw + 4 * i) * c->hunkbytes;
            m[0] = o ? 4 : 15;   /* (15: zeros) */
            m[1] = (uint8_t)(c->hunkbytes >> 16); m[2] = (uint8_t)(c->hunkbytes >> 8); m[3] = (uint8_t)c->hunkbytes;
            for (int k = 0; k < 6; k++) m[4 + k] = (uint8_t)(o >> (40 - 8 * k));
        }
        free(raw);
        if (!ok) snprintf(err, en, "the CHD's hunk map cannot be read");
        return ok;
    }
    uint8_t mh[16];
    if (fseeko(f, (off_t)mapoff, SEEK_SET) || fread(mh, 1, 16, f) != 16) { snprintf(err, en, "the CHD's hunk map cannot be read"); return 0; }
    uint32_t mapbytes = be32(mh);
    uint64_t cur = be48(mh + 4);
    int lb = mh[12], sb = mh[13];
    uint8_t* cm = mapbytes <= c->nhunk * 16u + 256 && (fsize < 0 || mapbytes <= (uint64_t)fsize - mapoff - 16) ? malloc(mapbytes ? mapbytes : 1) : NULL;   /* (no more than the file holds) */
    if (!cm || fread(cm, 1, mapbytes, f) != mapbytes) { free(cm); snprintf(err, en, "the CHD's hunk map cannot be read"); return 0; }
    Bits s = { cm, mapbytes, 0 };
    Huf hf = { 16, 8 };
    int ok = huf_rle(&hf, &s), last = 0;
    uint32_t rep = 0;
    for (uint32_t i = 0; i < c->nhunk && ok; i++) {   /* the types: run-length coded */
        int v, a = 0, b = 0;
        if (rep) { c->map[12 * i] = (uint8_t)last; rep--; continue; }
        if ((v = huf_get(&hf, &s)) < 0 || bits_over(&s)) ok = 0;   /* (past the map's end: damaged) */
        else if (v == 7) { c->map[12 * i] = (uint8_t)last; ok = (a = huf_get(&hf, &s)) >= 0; rep = 2 + (uint32_t)a; }
        else if (v == 8) { c->map[12 * i] = (uint8_t)last; ok = (a = huf_get(&hf, &s)) >= 0 && (b = huf_get(&hf, &s)) >= 0; rep = 2 + 16 + ((uint32_t)a << 4) + (uint32_t)b; }
        else c->map[12 * i] = (uint8_t)(last = v);
    }
    uint64_t lastself = 0;
    for (uint32_t i = 0; i < c->nhunk && ok; i++) {   /* lengths and offsets */
        uint8_t* m = c->map + 12 * i;
        uint64_t o = cur;
        uint32_t len = 0;
        switch (m[0]) {
        case 0: case 1: case 2: case 3: len = bits_rd(&s, lb); cur += len; bits_rd(&s, 16); break;   /* (the CRC-16 not checked) */
        case 4: len = c->hunkbytes; cur += len; bits_rd(&s, 16); break;
        case 5: o = lastself = bits_rd(&s, sb); break;
        case 10: lastself++; /* fall through */
        case 9: m[0] = 5; o = lastself; break;
        default: ok = 0; snprintf(err, en, "a CHD with a parent image is not read"); break;   /* (6, 11..13: the parent's) */
        }
        m[1] = (uint8_t)(len >> 16); m[2] = (uint8_t)(len >> 8); m[3] = (uint8_t)len;
        for (int k = 0; k < 6; k++) m[4 + k] = (uint8_t)(o >> (40 - 8 * k));
        if (bits_over(&s)) ok = 0;
    }
    free(cm);
    if (!ok && !err[0]) snprintf(err, en, "the CHD's hunk map is damaged");
    return ok;
}

Chd* chd_open(FILE* f, char* err, int en)
{
    uint8_t h[124];
    Chd* c;
    uint64_t mapoff;
    int64_t fsize;
    err[0] = 0;
    fsize = !fseeko(f, 0, SEEK_END) ? (int64_t)ftello(f) : -1;
    if (fseeko(f, 0, SEEK_SET) || fread(h, 1, sizeof(h), f) != sizeof(h) || memcmp(h, "MComprHD", 8) || be32(h + 12) != 5) {
        snprintf(err, en, "only CHD version 5 images are read");
        return NULL;
    }
    for (int i = 0; i < 20; i++) if (h[104 + i]) { snprintf(err, en, "a CHD with a parent image is not read"); return NULL; }
    if (!(c = calloc(1, sizeof(*c)))) { snprintf(err, en, "out of memory"); return NULL; }
    c->f = f;
    for (int i = 0; i < 4; i++) c->comp[i] = be32(h + 16 + 4 * i);
    c->logical = be64(h + 32); mapoff = be64(h + 40); c->meta = be64(h + 48);
    c->hunkbytes = be32(h + 56); c->unitbytes = be32(h + 60);
    if (!c->hunkbytes || c->hunkbytes > (1u << 20) || !c->unitbytes || c->hunkbytes % c->unitbytes || !c->logical ||
        c->logical > (32ull << 30) || (c->logical + c->hunkbytes - 1) / c->hunkbytes > (1u << 23) ||   /* (the map below: at most 96 MB) */
        (fsize >= 0 && ((c->logical + c->hunkbytes - 1) / c->hunkbytes > (uint64_t)fsize || mapoff >= (uint64_t)fsize))) {   /* (and at
                                                    least a byte of the file per hunk: a few hundred crafted bytes allocate nothing big) */
        snprintf(err, en, "the CHD's header is damaged");
        goto bad;
    }
    for (int i = 0; i < 4; i++) {
        if (!known_codec(c->comp[i])) {
            snprintf(err, en, "the CHD's codec %.4s is not read", (const char*)h + 16 + 4 * i);
            goto bad;
        }
        if (cd_codec(c->comp[i]) && c->hunkbytes % CD_FRAME) { snprintf(err, en, "not a CD image (CHD)"); goto bad; }
    }
    c->nhunk = (uint32_t)((c->logical + c->hunkbytes - 1) / c->hunkbytes);
    c->nslot = c->hunkbytes <= 65536 ? CHD_SLOTS : 1;
    if (!(c->refs = calloc(1, sizeof(int))) || !(c->map = malloc((size_t)c->nhunk * 12)) || !(c->src = malloc(c->hunkbytes)) || !(c->tmp = malloc(c->hunkbytes)) ||
        !(c->cache = malloc((size_t)c->nslot * c->hunkbytes))) {
        snprintf(err, en, "out of memory");
        goto bad;
    }
    *c->refs = 1;
    if (read_map(c, mapoff, fsize, err, en)) return c;
bad:
    c->f = NULL;   /* (the caller's still) */
    chd_free(c);
    return NULL;
}

/* another reader of c's image (its own FILE f and hunk cache; the map shared) */
static Chd* chd_clone(const Chd* o, FILE* f)
{
    Chd* c = malloc(sizeof(*c));
    if (!c) return NULL;
    *c = *o;
    c->f = f; c->z = NULL;
    memset(c->tag, 0, sizeof(c->tag));
    __atomic_add_fetch(c->refs, 1, __ATOMIC_ACQ_REL);
    c->src = malloc(c->hunkbytes); c->tmp = malloc(c->hunkbytes); c->cache = malloc((size_t)c->nslot * c->hunkbytes);
    if (c->src && c->tmp && c->cache) return c;
    c->f = NULL;
    chd_free(c);
    return NULL;
}

static int zstd(Chd* c, const uint8_t* in, size_t n, uint8_t* out, size_t outn)
{
    ZSTD_inBuffer ib = { in, n, 0 };
    ZSTD_outBuffer ob = { out, outn, 0 };
    if (!c->z && (!(c->z = ZSTD_createDCtx()) || ZSTD_isError(ZSTD_DCtx_setParameter(c->z, ZSTD_d_windowLogMax, 21)))) return 0;
    ZSTD_DCtx_reset(c->z, ZSTD_reset_session_only);
    while (ib.pos < ib.size && ob.pos < ob.size) {
        size_t i = ib.pos, o = ob.pos;
        if (ZSTD_isError(ZSTD_decompressStream(c->z, &ob, &ib)) || (ib.pos == i && ob.pos == o)) return 0;
    }
    return ob.pos == outn;
}

/* a hunk of codec `codec` (n bytes) into out (hunkbytes) */
static int decode(Chd* c, uint32_t codec, const uint8_t* in, uint32_t n, uint8_t* out)
{
    uint32_t hb = c->hunkbytes, frames = hb / CD_FRAME, sec = frames * CD_SECTOR;
    int ok;
    if (codec == FOURCC("zlib")) return gd_inflate(in, n, out, hb);
    if (codec == FOURCC("lzma")) return gd_lzma(in, n, out, hb);
    if (codec == FOURCC("zstd")) return zstd(c, in, n, out, hb);
    if (codec == FOURCC("huff")) return huff_codec(in, n, out, hb);
    if (codec == FOURCC("flac")) return n > 1 && (in[0] == 'L' || in[0] == 'B') && flac_frames(c->fl, in + 1, n - 1, out, hb, in[0] == 'B');
    if (!cd_codec(codec)) return 0;
    /* CD: the sectors (cdfl: FLAC, big-endian samples; the others behind the ECC bitmap and the sectors' compressed length), then the subcode (left out) */
    if (codec == FOURCC("cdfl")) ok = flac_frames(c->fl, in, n, c->tmp, sec, 1);
    else {
        uint32_t eb = (frames + 7) / 8, cb = hb < 65536 ? 2 : 3, base;
        if (n < eb + cb) return 0;
        base = (uint32_t)in[eb] << 8 | in[eb + 1];
        if (cb == 3) base = base << 8 | in[eb + 2];
        if (base > n - eb - cb) return 0;
        in += eb + cb;
        ok = codec == FOURCC("cdlz") ? gd_lzma(in, base, c->tmp, sec) : codec == FOURCC("cdzl") ? gd_inflate(in, base, c->tmp, sec) : zstd(c, in, base, c->tmp, sec);
    }
    if (!ok) return 0;
    for (uint32_t k = 0; k < frames; k++) {
        memcpy(out + k * CD_FRAME, c->tmp + k * CD_SECTOR, CD_SECTOR);
        memset(out + k * CD_FRAME + CD_SECTOR, 0, CD_FRAME - CD_SECTOR);
    }
    return 1;
}

/* hunk h decoded (in the cache), or NULL */
static const uint8_t* chd_hunk(Chd* c, uint32_t h)
{
    for (int guard = 0; guard < 8; guard++) {
        if (h >= c->nhunk) return NULL;
        const uint8_t* m = c->map + 12 * h;
        if (m[0] != 5) break;
        h = (uint32_t)be48(m + 4);   /* a copy of an earlier hunk */
    }
    if (h >= c->nhunk || c->map[12 * h] == 5) return NULL;   /* (the last hop's target; copies of copies 8 deep) */
    uint32_t slot = h % c->nslot;
    uint8_t* out = c->cache + (size_t)slot * c->hunkbytes;
    if (c->tag[slot] == h + 1) return out;
    c->tag[slot] = 0;
    const uint8_t* m = c->map + 12 * h;
    uint32_t len = (uint32_t)m[1] << 16 | m[2] << 8 | m[3];
    uint64_t off = be48(m + 4);
    if (m[0] == 15) memset(out, 0, c->hunkbytes);
    else if (len > c->hunkbytes || fseeko(c->f, (off_t)off, SEEK_SET)) return NULL;
    else if (m[0] == 4) { if (len != c->hunkbytes || fread(out, 1, len, c->f) != len) return NULL; }
    else if (fread(c->src, 1, len, c->f) != len || !decode(c, c->comp[m[0] & 3], c->src, len, out)) return NULL;
    c->tag[slot] = h + 1;
    return out;
}

int chd_read(Chd* c, uint64_t off, void* dst, size_t n)
{
    uint8_t* d = dst;
    if (off > c->logical || n > c->logical - off) return 0;
    while (n) {
        uint32_t o = (uint32_t)(off % c->hunkbytes);
        size_t k = c->hunkbytes - o < n ? c->hunkbytes - o : n;
        const uint8_t* b = chd_hunk(c, (uint32_t)(off / c->hunkbytes));
        if (!b) return 0;
        memcpy(d, b + o, k);
        d += k; off += k; n -= k;
    }
    return 1;
}

int chd_meta(Chd* c, int i, char tag[4], char* txt, size_t n)
{
    uint64_t m = c->meta;
    for (int k = 0; m && k < 1024; k++) {   /* (k: a damaged chain may loop) */
        uint8_t h[16];
        if (fseeko(c->f, (off_t)m, SEEK_SET) || fread(h, 1, 16, c->f) != 16) return -1;
        uint32_t len = (uint32_t)h[5] << 16 | h[6] << 8 | h[7];
        if (k == i) {
            memcpy(tag, h, 4);
            txt[0] = 0;
            if (len < n) { if (fread(txt, 1, len, c->f) != len) return -1; txt[len] = 0; }
            return (int)len;
        }
        m = be64(h + 8);
    }
    return -1;
}

/* ---------------------------------------------------------------- PS2 disc images */
typedef struct { Chd* c; uint64_t base, nsec; uint32_t stride, user; char* path; } DiscChd;   /* sector s: logical byte base + s * stride + user */
#define DISCS 32
static FILE* disc_key[DISCS];     /* the open CHDs by their FILE* (read without the lock: a FILE* is one thread's at a time) */
static DiscChd* disc_val[DISCS];
static char disc_lock;            /* (opening and closing: any thread, e.g. the audio's streams) */
static void lock(void) { while (__atomic_test_and_set(&disc_lock, __ATOMIC_ACQUIRE)) {} }
static void unlock(void) { __atomic_clear(&disc_lock, __ATOMIC_RELEASE); }

static DiscChd* disc_find(FILE* f, int* slot)
{
    for (int i = 0; f && i < DISCS; i++)
        if (__atomic_load_n(&disc_key[i], __ATOMIC_ACQUIRE) == f) { if (slot) *slot = i; return disc_val[i]; }
    return NULL;
}

/* where the PS2's sectors are: a DVD image's units; a CD image's first track (MODE1 / MODE2 form 1 or raw), its stored pregap skipped */
static int disc_layout(DiscChd* d, char* err, int en)
{
    char tag[4], txt[256];
    if (chd_unit(d->c) == 2048) { d->stride = 2048; d->nsec = d->c->logical / 2048; return 1; }
    if (chd_unit(d->c) != CD_FRAME) { snprintf(err, en, "not a disc image (CHD)"); return 0; }
    for (int i = 0; chd_meta(d->c, i, tag, txt, sizeof(txt)) >= 0; i++) {
        char type[32] = "", pgtype[32] = "";
        int frames = 0, pregap = 0, skip;
        if (!memcmp(tag, "CHT2", 4)) sscanf(txt, "TRACK:%*d TYPE:%31s SUBTYPE:%*s FRAMES:%d PREGAP:%d PGTYPE:%31s", type, &frames, &pregap, pgtype);
        else if (!memcmp(tag, "CHTR", 4)) sscanf(txt, "TRACK:%*d TYPE:%31s SUBTYPE:%*s FRAMES:%d", type, &frames);
        else continue;
        skip = pgtype[0] == 'V' && pregap > 0 && pregap < frames ? pregap : 0;
        d->user = !strcmp(type, "MODE1") || !strcmp(type, "MODE2_FORM1") ? 0 : !strcmp(type, "MODE1_RAW") ? 16 : !strcmp(type, "MODE2_RAW") ? 24
                : !strcmp(type, "MODE2") || !strcmp(type, "MODE2_FORM_MIX") ? 8 : 1;
        d->stride = CD_FRAME; d->base = (uint64_t)skip * CD_FRAME; d->nsec = frames > 0 ? (uint64_t)(frames - skip) : 0;
        if (d->user != 1 && d->nsec) return 1;
        break;   /* (the first track: a PS2 disc's data) */
    }
    snprintf(err, en, "the CHD has no data track of a PS2 disc");
    return 0;
}

int chd_magic(FILE* f)
{
    char m[8];
    int ok = !fseeko(f, 0, SEEK_SET) && fread(m, 1, 8, f) == 8 && !memcmp(m, "MComprHD", 8);
    rewind(f);
    return ok;
}

FILE* pc_disc_open(const char* path, char* err, int en)
{
    FILE* f = pc_fopen(path, "rb");
    DiscChd* d;
    err[0] = 0;
    if (!f) { snprintf(err, en, "cannot open the file"); return NULL; }
    if (!chd_magic(f)) return f;
    if (!(d = calloc(1, sizeof(*d))) || !(d->path = strdup(path))) { snprintf(err, en, "out of memory"); free(d); fclose(f); return NULL; }
    lock();   /* the image open already (the game's disc, an audio stream of it): its map shared (decoding it: milliseconds) */
    for (int i = 0; i < DISCS && !d->c; i++)
        if (disc_key[i] && !strcmp(disc_val[i]->path, path) && (d->c = chd_clone(disc_val[i]->c, f))) {
            d->base = disc_val[i]->base; d->nsec = disc_val[i]->nsec; d->stride = disc_val[i]->stride; d->user = disc_val[i]->user;
        }
    unlock();
    if (!d->c && !(d->c = chd_open(f, err, en))) { free(d->path); free(d); fclose(f); return NULL; }
    if (d->nsec || disc_layout(d, err, en)) {
        lock();
        for (int i = 0; i < DISCS; i++)
            if (!disc_key[i]) { disc_val[i] = d; __atomic_store_n(&disc_key[i], f, __ATOMIC_RELEASE); unlock(); return f; }
        unlock();
    }
    if (!err[0]) snprintf(err, en, "too many disc images open");
    chd_close(d->c);
    free(d->path); free(d);
    return NULL;
}

int pc_disc_read(FILE* f, int64_t off, void* dst, size_t n)
{
    DiscChd* d = disc_find(f, NULL);
    uint8_t* p = dst;
    if (!f || off < 0) return 0;
    if (!d) return !fseeko(f, (off_t)off, SEEK_SET) && fread(dst, 1, n, f) == n;
    if ((uint64_t)off > d->nsec * 2048 || n > d->nsec * 2048 - (uint64_t)off) return 0;
    if (d->stride == 2048) return chd_read(d->c, (uint64_t)off, dst, n);   /* (a DVD image: the sectors in a row) */
    while (n) {
        uint64_t s = (uint64_t)off / 2048;
        uint32_t o = (uint32_t)(off % 2048);
        size_t k = 2048 - o < n ? 2048 - o : n;
        if (!chd_read(d->c, d->base + s * d->stride + d->user + o, p, k)) return 0;
        p += k; off += (int64_t)k; n -= k;
    }
    return 1;
}

int pc_disc_is_chd(FILE* f) { return disc_find(f, NULL) != NULL; }

int64_t pc_disc_size(FILE* f)
{
    DiscChd* d = disc_find(f, NULL);
    int64_t n;
    if (d) return (int64_t)d->nsec * 2048;
    if (!f || fseeko(f, 0, SEEK_END)) return -1;
    n = (int64_t)ftello(f);
    rewind(f);
    return n;
}

/* ---------------------------------------------------------------- ISO 9660 (the importers, native BioRand)
   imp_read_at: an ISO, or a CHD that pc_disc_open opened. imp_iso_find: `path` a file of the root, or folders and the
   file with '/' between them (ENG/SYSMES1.ALD); any case */
int64_t imp_read_at(FILE* f, int64_t off, void* buf, size_t n) { return pc_disc_read(f, off, buf, n); }
static uint32_t iso32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int ascii_ncaseeq(const char* a, const char* b, size_t n)
{
    for (; n; n--, a++, b++)
        if ((*a >= 'a' && *a <= 'z' ? *a - 32 : *a) != (*b >= 'a' && *b <= 'z' ? *b - 32 : *b)) return 0;
    return 1;
}

int imp_iso_find(FILE* f, const char* path, int64_t* off, uint32_t* size)
{
    unsigned char pvd[2048], *dir;
    if (!imp_read_at(f, 16 * 2048, pvd, 2048) || pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5)) return 0;
    uint32_t lba = iso32(pvd + 156 + 2), len = iso32(pvd + 156 + 10);
    for (;;) {
        const char* slash = strchr(path, '/');
        size_t want = slash ? (size_t)(slash - path) : strlen(path);
        int found = 0;
        if (len > (1 << 20) || !(dir = malloc(len))) return 0;
        if (imp_read_at(f, (int64_t)lba * 2048, dir, len))
            for (uint32_t i = 0; i < len && !found;) {
                int l = dir[i];
                if (!l) { i = (i / 2048 + 1) * 2048; continue; }
                if (i + l > len || l < 34) break;
                int nl = dir[i + 32];
                if (nl && 33 + nl <= l) {
                    char n[64] = { 0 };
                    memcpy(n, dir + i + 33, nl < 63 ? nl : 63);
                    char* sc = strchr(n, ';');
                    if (sc) *sc = 0;
                    if (strlen(n) == want && ascii_ncaseeq(n, path, want) && !(dir[i + 25] & 2) == !slash) {
                        lba = iso32(dir + i + 2);
                        len = iso32(dir + i + 10);
                        found = 1;
                    }
                }
                i += l;
            }
        free(dir);
        if (!found) return 0;
        if (!slash) { *off = (int64_t)lba * 2048; *size = len; return 1; }
        path = slash + 1;
    }
}

int64_t pc_disc_file(FILE* f, const char* path, int64_t off, void* buf, int64_t n)
{
    int64_t at;
    uint32_t size;
    if (!f || !imp_iso_find(f, path, &at, &size)) return -1;
    if (!buf) return size;
    if (off < 0 || n < 0 || off > (int64_t)size || n > (int64_t)size - off) return -1;
    return pc_disc_read(f, at + off, buf, (size_t)n) ? n : -1;
}

void pc_disc_close(FILE* f)
{
    int i;
    DiscChd* d = disc_find(f, &i);
    if (!f) return;
    if (!d) { fclose(f); return; }
    lock();
    __atomic_store_n(&disc_key[i], NULL, __ATOMIC_RELEASE);
    unlock();
    chd_close(d->c);   /* (closes f) */
    free(d->path); free(d);
}
