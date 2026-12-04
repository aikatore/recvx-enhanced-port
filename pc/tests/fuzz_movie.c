/* The movie path (movie/pss.c + movie/mpeg2.c, fed as player.c feeds them) under AddressSanitizer + UBSan: hand-built
   regressions (review 8: skipped macroblocks past the picture, a huge SShd length, f_code 0, odd picture sizes), then
   random mutations of a synthetic PSS (I, P and B pictures with skipped, coded and intra macroblocks, PCM sound).
   usage: fuzz_movie <iterations> [disc]   ("disc": the seed is MV_004.PSS's start from RECVX_ISO; 77 without it;
   FUZZ_SEED=n: other mutations) */
#include "../src/movie/mpeg2.h"
#include "../src/movie/pss.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }

/* ---------------------------------------------------------------- the decoder, as player.c drives it */
static uint8_t* es; static size_t es_len, es_cap;
static unsigned frames, sum;
static size_t audio_frames;
static void on_frame(const Mpeg2Frame* f, void* u)
{
    size_t ys = (size_t)f->y_stride * f->height, cs = (size_t)f->c_stride * (f->height / 2);
    (void)u;
    if (f->width < 1 || f->height < 1 || f->y_stride < f->width) { printf("odd frame %dx%d stride %d\n", f->width, f->height, f->y_stride); abort(); }
    frames++;
    sum += f->y[0] + f->y[ys - 1] + f->cb[cs - 1] + f->cr[cs - 1];   /* (the planes' ends: what player.c copies) */
}
static void on_video(void* u, const uint8_t* d, size_t n)
{
    (void)u;
    if (es_len + n > es_cap) { es_cap = (es_len + n) * 2; if (!(es = realloc(es, es_cap))) abort(); }
    memcpy(es + es_len, d, n); es_len += n;
}
static void on_audio(void* u, const int16_t* s, size_t n, int rate)
{
    (void)u; (void)rate;
    for (size_t i = 0; i < n * 2; i++) sum += (unsigned short)s[i];
    audio_frames += n;
}
static unsigned run(const uint8_t* buf, size_t size)
{
    PssSink sink = { on_video, on_audio, NULL };
    Pss* pss = pss_create(&sink);
    Mpeg2* dec = mpeg2_create(on_frame, NULL);
    size_t used, n;
    unsigned errors;
    es_len = 0; frames = 0; audio_frames = 0;
    for (size_t off = 0; off < size; off += n) {
        n = 1 + rnd() % 8192;
        if (n > size - off) n = size - off;
        if (!pss_feed(pss, buf + off, n)) break;
        while ((used = mpeg2_decode_frame(dec, es, es_len, 0))) { memmove(es, es + used, es_len - used); es_len -= used; }
    }
    while (es_len && (used = mpeg2_decode_frame(dec, es, es_len, 1))) { memmove(es, es + used, es_len - used); es_len -= used; }
    errors = mpeg2_slice_errors(dec);
    mpeg2_destroy(dec);
    pss_destroy(pss);
    return errors;
}

/* ---------------------------------------------------------------- a synthetic PSS */
typedef struct { uint8_t b[16384]; size_t bit; } W;
static void put(W* w, uint32_t v, int n) { for (int i = n - 1; i >= 0; i--, w->bit++) if (v >> i & 1) w->b[w->bit >> 3] |= (uint8_t)(0x80 >> (w->bit & 7)); }
static void bits(W* w, const char* s) { for (; *s; s++) if (*s != ' ') put(w, (uint32_t)(*s - '0'), 1); }
static void start(W* w, int code) { w->bit = (w->bit + 7) & ~(size_t)7; put(w, 1, 24); put(w, (uint32_t)code, 8); }

static void seq(W* w, int width, int height)
{
    start(w, 0xB3); put(w, (uint32_t)width, 12); put(w, (uint32_t)height, 12);
    put(w, 1, 4); put(w, 3, 4); put(w, 0x3FFFF, 18); put(w, 1, 1); put(w, 112, 10); put(w, 0, 1); put(w, 0, 1); put(w, 0, 1);
    start(w, 0xB5); put(w, 1, 4); put(w, 0x48, 8); put(w, 0, 32); put(w, 0, 16);   /* sequence extension (MPEG-2) */
}
static void picture(W* w, int type, int fcode)
{
    start(w, 0x00); put(w, 0, 10); put(w, (uint32_t)type, 3); put(w, 0xFFFF, 16); put(w, 0, 8);
    start(w, 0xB5); put(w, 8, 4);   /* picture coding extension: f_codes, dc 8 bits, frame, frame_pred_frame_dct */
    for (int i = 0; i < 4; i++) put(w, (uint32_t)fcode, 4);
    put(w, 0, 2); put(w, 3, 2); put(w, 0, 1); put(w, 1, 1); put(w, 0, 1); put(w, 0, 1); put(w, 0, 1); put(w, 0, 1); put(w, 0, 8);
}
static void slice(W* w, int row, int q) { start(w, row + 1); put(w, (uint32_t)q, 5); put(w, 0, 1); }
static void intra_blocks(W* w)
{
    for (int c = 0; c < 6; c++) {
        if (c < 4) { bits(w, "101 110"); bits(w, "0100 1"); }   /* luma DC size 3 (+6), (0,2) negative */
        else bits(w, "01 1");                                   /* chroma DC size 1 (+1) */
        bits(w, "10");                                          /* EOB */
    }
}
static void mv(W* w, int code) { if (!code) bits(w, "1"); else { bits(w, "01"); put(w, code < 0, 1); put(w, 1, 1); } }   /* (f_code 2: one residual bit) */
static void coded(W* w, int nblocks) { for (int k = 0; k < nblocks; k++) bits(w, "1 0 011 1 10"); }   /* (0,1), then (1,1) negative, EOB */

static size_t synth_es(uint8_t* out, size_t cap)
{
    static W w;
    memset(&w, 0, sizeof w);
    seq(&w, 48, 32);   /* 3 x 2 macroblocks */
    picture(&w, 1, 15);
    for (int r = 0; r < 2; r++) {
        slice(&w, r, 8);
        bits(&w, "1 1"); intra_blocks(&w);
        bits(&w, "1 01 00110"); intra_blocks(&w);   /* intra + quant 6 */
        bits(&w, "1 1"); intra_blocks(&w);
    }
    picture(&w, 2, 2);
    slice(&w, 0, 4);
    bits(&w, "1 1"); mv(&w, 1); mv(&w, 0); bits(&w, "111"); coded(&w, 4);   /* fwd + pattern 60 */
    bits(&w, "011 001"); mv(&w, -1); mv(&w, 1);                               /* skip one, fwd not coded */
    slice(&w, 1, 4);
    bits(&w, "1 00011"); intra_blocks(&w);
    bits(&w, "011 01 1101"); coded(&w, 1);                                    /* skip one, pattern only (4: block 3) */
    for (int b = 0; b < 2; b++) {
        picture(&w, 3, 2);
        slice(&w, 0, 4);
        bits(&w, "1 10"); mv(&w, 0); mv(&w, 1); mv(&w, -1); mv(&w, 0);           /* both, not coded */
        bits(&w, "1 010"); mv(&w, 1); mv(&w, 1);                                  /* bwd */
        bits(&w, "1 11"); mv(&w, 0); mv(&w, 0); mv(&w, 0); mv(&w, 0); bits(&w, "1011"); coded(&w, 1);
        slice(&w, 1, 4);
        bits(&w, "1 0010"); mv(&w, -1); mv(&w, 0);                                /* fwd */
        bits(&w, "011 10"); mv(&w, 0); mv(&w, 0); mv(&w, 0); mv(&w, 1);           /* skip one (B: the last vectors) */
    }
    picture(&w, 2, 2);
    slice(&w, 0, 4);
    bits(&w, "1 001"); mv(&w, 1); mv(&w, 1);
    bits(&w, "010 001"); mv(&w, 0); mv(&w, 0);                                    /* skip two */
    start(&w, 0xB7);
    w.bit = (w.bit + 7) & ~(size_t)7;
    if (w.bit / 8 > cap) abort();
    memcpy(out, w.b, w.bit / 8);
    return w.bit / 8;
}

static size_t pes(uint8_t* o, int id, const uint8_t* d, size_t n, int sub)
{
    size_t len = 3 + (sub ? 4 : 0) + n;
    memcpy(o, "\0\0\1", 3); o[3] = (uint8_t)id; o[4] = (uint8_t)(len >> 8); o[5] = (uint8_t)len;
    o[6] = 0x80; o[7] = 0; o[8] = 0;
    if (sub) memset(o + 9, 0, 4);
    memcpy(o + 9 + (sub ? 4 : 0), d, n);
    return 6 + len;
}
static void le(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
/* packs of video (the elementary stream in PES packets of up to 1000 bytes) and sound (SShd: 16-bit PCM, 2 ch, interleave
   512; SSbd: 4 blocks); shd_len: SShd's length field (24) */
static size_t synth_pss(uint8_t* out, uint32_t shd_len, const uint8_t* v, size_t vn)
{
    static const uint8_t pack[14] = { 0, 0, 1, 0xBA, 0x44, 0, 4, 0, 4, 1, 1, 0x89, 0xC3, 0xF8 };
    uint8_t a[40 + 1024];
    size_t o = 0;
    memset(a, 0, sizeof a);
    memcpy(a, "SShd", 4); le(a + 4, shd_len); le(a + 8, 1); le(a + 12, 48000); le(a + 16, 2); le(a + 20, 512);
    memcpy(a + 32, "SSbd", 4); le(a + 36, 4 * 1024);
    for (int i = 0; i < 1024; i++) a[40 + i] = (uint8_t)(i * 7);
    memcpy(out + o, pack, 14); o += 14;
    o += pes(out + o, 0xBD, a, sizeof a, 1);
    for (size_t k = 0; k < vn; k += 1000) {
        memcpy(out + o, pack, 14); o += 14;
        o += pes(out + o, 0xE0, v + k, vn - k < 1000 ? vn - k : 1000, 0);
    }
    for (int k = 0; k < 3; k++) o += pes(out + o, 0xBD, a + 40, 1024, 1);
    memcpy(out + o, "\0\0\1\xB9", 4);
    return o + 4;
}

/* ---------------------------------------------------------------- the disc's seed */
static size_t disc_seed(uint8_t* out, size_t cap)
{
    const char* path = getenv("RECVX_ISO");
    FILE* f = path ? fopen(path, "rb") : NULL;
    static uint8_t d[8 * 2048];
    size_t n = 0;
    uint32_t lsn = 0, size = 0;
#define LE(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24)
    for (int step = 0; f && step < 2; step++) {   /* the root, then MOVIE/ */
        const char* want = step ? "MV_004.PSS;1" : "MOVIE";
        uint32_t at = 16, len = 2048;
        if (step == 0 && (fseeko(f, 16 * 2048, SEEK_SET) || fread(d, 1, 2048, f) != 2048)) break;
        if (step == 0) { at = LE(d + 158); len = LE(d + 166); } else { at = lsn; len = size; }
        if (len > sizeof d || fseeko(f, (off_t)at * 2048, SEEK_SET) || fread(d, 1, len, f) != len) break;
        lsn = 0;
        for (uint32_t p = 0; p + 33 < len;) {
            if (!d[p]) { p = (p / 2048 + 1) * 2048; continue; }
            if (d[p + 32] == strlen(want) && !memcmp(d + p + 33, want, d[p + 32])) { lsn = LE(d + p + 2); size = LE(d + p + 10); }
            p += d[p];
        }
        if (!lsn) break;
        if (step == 1 && !fseeko(f, (off_t)lsn * 2048, SEEK_SET)) n = fread(out, 1, size < cap ? size : cap, f);
    }
    if (f) fclose(f);
    return n;
}

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(int argc, char** argv)
{
    static uint8_t vs[16384], seed[400 * 1024], b[400 * 1024 + 4096], t[16384];
    long iters = argc > 1 ? atol(argv[1]) : 1000;
    size_t vn = synth_es(vs, sizeof vs), n;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (getenv("FUZZ_SEED")) rs ^= strtoull(getenv("FUZZ_SEED"), NULL, 0) * 0x2545F4914F6CDD1Dull;   /* (another run than ctest's) */
    if (argc > 2 && !strcmp(argv[2], "disc")) {
        if (!(n = disc_seed(seed, sizeof seed))) { printf("RECVX_ISO not set (or no MOVIE/MV_004.PSS): skipped\n"); return 77; }
    } else {
        /* the synthetic stream: every picture, every block of sound */
        n = synth_pss(seed, 24, vs, vn);
        CHECK(run(seed, n) == 0 && frames == 5 && audio_frames == 4 * 256);
        /* a slice whose macroblock_address_increment escapes past the picture (10 escapes: 330 + 1), the skipped
           macroblocks before it drawn: refused before any is */
        {
            W w;
            uint8_t* e = t;
            memset(&w, 0, sizeof w);
            memcpy(e, vs, vn - 4);   /* (the stream without its end) */
            picture(&w, 2, 2);
            slice(&w, 0, 4);
            bits(&w, "1 001"); mv(&w, 0); mv(&w, 0);
            for (int k = 0; k < 10; k++) bits(&w, "00000001000");
            bits(&w, "1 001"); mv(&w, 0); mv(&w, 0);
            start(&w, 0xB7);
            memcpy(e + vn - 4, w.b, (w.bit + 7) / 8);
            n = synth_pss(b, 24, e, vn - 4 + (w.bit + 7) / 8);
            CHECK(run(b, n) == 1);
        }
        /* SShd's length past the payload: "unknown audio header", no sound */
        n = synth_pss(b, 0x7FFFFFF0u, vs, vn);
        CHECK(run(b, n) == 0 && frames == 5 && audio_frames == 0);
        n = synth_pss(b, 0xFFFFFFF0u, vs, vn);
        CHECK(run(b, n) == 0 && audio_frames == 0);
        /* f_code 0 (and 15) on a P picture's vectors: the slice is refused (no shift by -1) */
        for (int fc = 0; fc < 16; fc += 15) {
            W w;
            memset(&w, 0, sizeof w);
            memcpy(t, vs, vn - 4);
            picture(&w, 2, fc);
            slice(&w, 0, 4);
            bits(&w, "1 001"); mv(&w, 1); mv(&w, 1);
            start(&w, 0xB7);
            memcpy(t + vn - 4, w.b, (w.bit + 7) / 8);
            n = synth_pss(b, 24, t, vn - 4 + (w.bit + 7) / 8);
            CHECK(run(b, n) == 1);
        }
        /* picture sizes 0 x 32, 48 x 0 and 4095 x 4095: not decoded (no frame, no allocation) */
        for (int k = 0; k < 3; k++) {
            W w;
            size_t h;   /* (the synthetic stream's sequence header + extension) */
            memset(&w, 0, sizeof w);
            seq(&w, 48, 32);
            h = (w.bit + 7) / 8;
            memset(&w, 0, sizeof w);
            seq(&w, k == 0 ? 0 : k == 1 ? 48 : 4095, k == 0 ? 32 : k == 1 ? 0 : 4095);
            memcpy(t, w.b, h);
            memcpy(t + h, vs + h, vn - h);   /* (its pictures) */
            n = synth_pss(b, 24, t, vn);
            run(b, n);
            CHECK(frames == 0);
        }
    }
    /* mutations */
    for (long it = 0; it < iters; it++) {
        size_t len = n, muts = 1 + rnd() % 16;
        memcpy(b, seed, len);
        for (size_t k = 0; k < muts; k++) {
            size_t at = rnd() % len;
            switch (rnd() % 6) {
            case 0: b[at] ^= (uint8_t)(1 << (rnd() % 8)); break;
            case 1: b[at] = (uint8_t)rnd(); break;
            case 2: b[at] = rnd() % 2 ? 0xFF : 0; break;
            case 3: { size_t src = rnd() % len, m = 1 + rnd() % 64; if (at + m < len && src + m < len) memmove(b + at, b + src, m); } break;
            case 4: if (at + 4 < len) { memcpy(b + at, "\0\0\1", 3); b[at + 3] = (uint8_t)rnd(); } break;
            default: if (rnd() % 4 == 0) len = at + 1; break;   /* (cut short) */
            }
        }
        {   /* an exact-size copy: a read past the end is seen */
            uint8_t* x = malloc(len);
            memcpy(x, b, len);
            run(x, len);
            free(x);
        }
    }
    printf("movie fuzz: %ld iterations, no sanitizer report (%u)\n", iters, sum);
    return 0;
}
