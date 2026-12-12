/* Import and pack file parsers under AddressSanitizer + UBSan (review 8 batch B; ctest -L fuzz): a target's hand-built
   regressions, then random mutations of synthetic seeds (no game data).
     chd      gdrom.c, chd.c: CHD v5 headers, the Huffman-coded hunk map, hunk copies, the track metadata, reads (chd_build.h)
     chddisc  chd.c pc_disc_open / pc_disc_read (a CHD as the game's disc): chdman's DVD and CD images of every codec
              (lzma, zlib, zstd, huff, flac, cdlz, cdzl, cdzs, cdfl; chd_samples.h)
     inflate  chd.c gd_inflate / gd_lzma (the CHD codecs) on test_import's streams
     brstm    uc_voice.c brstm_pcm (the Wii voice import's streams)
     cvxm     parse.c pc_cvxm_check, then what actor_glue reads of an accepted model (cvxm_build.h)
     zip      biorand_zip.c brzip_check (BioRand packs from a ZIP)
   usage: fuzz_parsers <target> <iterations> [scratch dir]   (FUZZ_SEED=n: other mutations) */
#include "../src/import/uc_voice.c"
#include "../include/pc_parse.h"
#include "../src/host/biorand.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

const unsigned char FontSz[126];                 /* (the decomp's, for import/lang.c) */
unsigned int fstbl[24], fsheader[24], wallpaper[24];
void* comevt_message_tab[8];
const char* tr(const char* en) { return en; }
int tr_snprintf(char* out, size_t n, const char* fmt, ...) { va_list a; va_start(a, fmt); int r = vsnprintf(out, n, fmt, a); va_end(a); return r; }
void host_log(const char* fmt, ...) { (void)fmt; }
void voice_import_load(int disc, const char* text) { (void)disc; (void)text; }
void voice_monster_load(int imp, const char* text) { (void)imp; (void)text; }
void crash_thread_init(void) {}
void settings_save_later(void) {}

static void put32(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }
static void put16(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }
#include "chd_build.h"
#include "chd_samples.h"
#include "../src/import/chd.h"
#include "cvxm_build.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }
static char tmp[700];

static void mutate(uint8_t* b, size_t* n, size_t cap)
{
    for (int k = 1 + (int)(rnd() % 8); k > 0 && *n; k--) {
        size_t at = rnd() % 3 ? rnd() % *n : rnd() % (*n < 512 ? *n : 512);   /* (the headers more often) */
        switch (rnd() % 8) {
        case 0: b[at] ^= (uint8_t)(1 << (rnd() % 8)); break;
        case 1: b[at] = (uint8_t)rnd(); break;
        case 2: { static const uint8_t v[] = { 0, 1, 0x7F, 0x80, 0xFF, 0xFE, 0x10, 0x40 }; b[at] = v[rnd() % 8]; } break;
        case 3: if (at + 4 <= *n) { uint32_t v = rnd() % 4 ? rnd() % 4096 : 0xFFFFFFFFu - rnd() % 4; if (rnd() % 2) v = v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24; memcpy(b + at, &v, 4); } break;
        case 4: if (rnd() % 8 == 0) *n = at + 1; break;   /* (cut short) */
        case 5: { size_t src = rnd() % *n, len = 1 + rnd() % 32; if (src + len <= *n && at + len <= *n) memmove(b + at, b + src, len); } break;
        case 6: if (*n < cap) { size_t add = 1 + rnd() % 32; if (*n + add > cap) add = cap - *n; for (size_t q = 0; q < add; q++) b[*n + q] = (uint8_t)rnd(); *n += add; } break;
        default: if (at + 2 <= *n) { b[at] = (uint8_t)(rnd() % 16); b[at + 1] = (uint8_t)rnd(); } break;
        }
    }
}
static int put_file(const char* p, const uint8_t* d, size_t n) { FILE* f = fopen(p, "wb"); int ok = f && fwrite(d, 1, n, f) == n; if (f) fclose(f); return ok; }

/* ---------------------------------------------------------------- targets */
static void run_chd(const uint8_t* b, size_t n)
{
    char err[160];
    unsigned char sec[2048];
    GdDisc* d;
    put_file(tmp, b, n);
    if (!(d = gd_open(tmp, err, sizeof err))) return;
    for (uint32_t lba = 0; lba < 48; lba += 1 + rnd() % 9) gd_read(d, lba, sec);
    gd_close(d);
}

static void run_chddisc(const uint8_t* b, size_t n)
{
    char err[160];
    static unsigned char sec[8 * 2048];
    FILE* f;
    put_file(tmp, b, n);
    if (!(f = pc_disc_open(tmp, err, sizeof err))) return;
    for (int s = 0; s < 20; s++) pc_disc_read(f, s * 2048, sec, 2048);
    pc_disc_read(f, (int64_t)(rnd() % 64) * 1000, sec, rnd() % sizeof sec);
    pc_disc_close(f);
}

static const unsigned char lz[] = { 0x00, 0x21, 0x9b, 0xc8, 0x86, 0x6d, 0x7d, 0xf4, 0xc8, 0xf2, 0xeb, 0xf9, 0xea, 0xc2, 0x56, 0x38, 0x35, 0xdd,
    0xf3, 0x78, 0x69, 0x27, 0xd3, 0x84, 0x46, 0x28, 0x3d, 0x26, 0x42, 0xbf, 0x90, 0xb5, 0xfb, 0x99, 0x5a, 0x6e, 0x2d, 0x0b, 0x27, 0x47, 0x97,
    0xff, 0xfe, 0x92, 0x4c, 0x00 };   /* (test_import's: Python's lzma and zlib on made-up text) */
static const unsigned char dy[] = { 0xdd, 0xce, 0x81, 0x01, 0x44, 0x11, 0x08, 0x00, 0xd0, 0xd9, 0x0a, 0x11, 0x11, 0xfd, 0x62, 0xff, 0x4d, 0x6e,
    0x8f, 0x7b, 0x13, 0x3c, 0x68, 0x64, 0xa1, 0xef, 0xce, 0x23, 0x11, 0x72, 0x26, 0xe0, 0x79, 0xde, 0x7a, 0x1a, 0x1c, 0x60, 0x09, 0xd5, 0x15,
    0x40, 0x7d, 0xa7, 0xe2, 0xe9, 0x8d, 0x49, 0x53, 0x20, 0x07, 0x15, 0xbb, 0x96, 0xb3, 0xbd, 0x8f, 0xea, 0xa3, 0xb4, 0x36, 0xef, 0x95, 0x2b,
    0x70, 0x0b, 0xf4, 0x5a, 0x23, 0x5d, 0xee, 0xc8, 0x74, 0x3e, 0xf9, 0x0e, 0xf5, 0x2c, 0x03, 0xca, 0xe3, 0x0e, 0x84, 0x32, 0xcb, 0x60, 0xbf,
    0x7a, 0x9d, 0xa5, 0xea, 0xca, 0x2d, 0x89, 0x64, 0x2e, 0xba, 0xdb, 0x1a, 0x0f, 0x0d, 0x9f, 0x28, 0xdb, 0xa9, 0x83, 0x54, 0x49, 0x9a, 0x7d,
    0xe3, 0x2c, 0x2c, 0x51, 0x92, 0x9a, 0xb8, 0xf7, 0xc5, 0x66, 0xbc, 0x46, 0xdc, 0xe5, 0xa7, 0x54, 0xf8, 0xd3, 0xf7, 0x0f };
static void run_inflate(const uint8_t* b, size_t n)
{
    static unsigned char out[1 << 14];
    size_t on = 1 + rnd() % sizeof out;
    gd_inflate(b, n, out, on);
    gd_lzma(b, n, out, on);
}

static size_t brstm(uint8_t* d, uint32_t nblk, uint32_t bs)
{
    memset(d, 0, 0x320);
    memcpy(d, "RSTM", 4); put32(d + 0x10, __builtin_bswap32(0x40)); put32(d + 0x20, __builtin_bswap32(0x200));
    memcpy(d + 0x40, "HEAD", 4);
    put32(d + 0x48 + 4, __builtin_bswap32(0x20)); put32(d + 0x48 + 0x14, __builtin_bswap32(0x60));   /* stream info 0x68, channels 0xA8 */
    d[0x68] = 2; d[0x6A] = 1; put16(d + 0x6C, __builtin_bswap16(22050));
    put32(d + 0x68 + 12, __builtin_bswap32(4 * 112)); put32(d + 0x68 + 20, __builtin_bswap32(nblk)); put32(d + 0x68 + 24, __builtin_bswap32(bs));
    put32(d + 0x68 + 28, __builtin_bswap32(112)); put32(d + 0x68 + 36, __builtin_bswap32(112)); put32(d + 0x68 + 40, __builtin_bswap32(bs));
    put32(d + 0xA8 + 8, __builtin_bswap32(0x80)); put32(d + 0xC8 + 4, __builtin_bswap32(0x90));   /* coefficients at 0xD8 */
    for (int i = 0; i < 16; i++) put16(d + 0xD8 + 2 * i, __builtin_bswap16((uint16_t)(i * 300 - 2000)));
    memcpy(d + 0x200, "DATA", 4); put32(d + 0x208, __builtin_bswap32(0x18));
    for (int i = 0; i < 0x100; i++) d[0x220 + i] = (uint8_t)(i % 8 ? i * 37 : (i / 8) % 8 << 4 | 3);   /* 4 blocks of 8 frames */
    return 0x320;
}
static void run_brstm(const uint8_t* b, size_t n)
{
    int rate, count;
    short* p = brstm_pcm(b, (uint32_t)n, &rate, &count);
    free(p);
}

static void run_cvxm(const uint8_t* b, size_t n)
{
    PcCvxm cv;
    char why[96];
    volatile float s = 0;
    if (!pc_cvxm_check(b, (uint32_t)n, &cv, why, sizeof why)) return;
    for (uint32_t i = 0; i < cv.nv; i++) { float f; memcpy(&f, b + cv.skin + 44 * i + 40, 4); s += f; }   /* (actor_glue: skin, vertices, morphs, hands) */
    if (cv.vtx) for (uint32_t i = 0; i < cv.nv; i++) { float f; memcpy(&f, b + cv.vtx + 32 * i + 28 - 64, 4); s += f; }
    for (uint32_t i = 0; i < cv.nmorph; i++) s += b[cv.morph + 16 * i + 15];
    if (cv.hand) s += b[cv.hand + cv.nv - 1];
    (void)s;
}

static uint32_t zcrc(const uint8_t* p, size_t n) { uint32_t c = 0xFFFFFFFFu; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; } return ~c; }
/* a ZIP of a BioRand log (stored) and a room (one stored deflate block) */
static size_t zip(uint8_t* z)
{
    static const char* const name[2] = { "pack/log_pl0.txt", "pack/RM_0000.RDX" };
    static const char* const data[2] = { "BioRand 3.3.2 log\n    Seed: R840-0KR3-T4HH4HZZZMEZ9H0007JZZZZZZZ5ZZZ\n", "room bytes" };
    uint8_t* p = z, *cd;
    uint32_t off[2];
    for (int pass = 0; pass < 2; pass++) {
        if (pass) cd = p;
        for (int i = 0; i < 2; i++) {
            uint32_t len = (uint32_t)strlen(data[i]), clen = len + (i ? 5 : 0), nl = (uint32_t)strlen(name[i]);
            if (!pass) off[i] = (uint32_t)(p - z);
            put32(p, pass ? 0x02014b50 : 0x04034b50); p += 4;
            if (pass) { put16(p, 20); p += 2; }
            put16(p, 20); put16(p + 2, 0); put16(p + 4, i ? 8 : 0); put32(p + 6, 0); put32(p + 10, zcrc((const uint8_t*)data[i], len));
            put32(p + 14, clen); put32(p + 18, len); put16(p + 22, (uint16_t)nl); put16(p + 24, 0); p += 26;
            if (pass) { memset(p, 0, 10); put32(p + 10, off[i]); p += 14; }   /* (comment, disk, attributes; the offset) */
            memcpy(p, name[i], nl); p += nl;
            if (!pass) {
                if (i) { *p++ = 1; put16(p, (uint16_t)len); put16(p + 2, (uint16_t)~len); p += 4; }
                memcpy(p, data[i], len); p += len;
            }
        }
    }
    put32(p, 0x06054b50); put16(p + 4, 0); put16(p + 6, 0); put16(p + 8, 2); put16(p + 10, 2);
    put32(p + 12, (uint32_t)(p - cd)); put32(p + 16, (uint32_t)(cd - z)); put16(p + 20, 0);
    return (size_t)(p + 22 - z);
}
static void run_zip(const uint8_t* b, size_t n)
{
    BrZipInfo inf;
    put_file(tmp, b, n);
    brzip_check(tmp, &inf);
}

int main(int argc, char** argv)
{
    static uint8_t seed[12][1 << 17], b[1 << 18];
    size_t sn[12] = { 0 };
    int ns = 0;
    const char* t = argc > 1 ? argv[1] : "";
    long iters = argc > 2 ? atol(argv[2]) : 1000;
    void (*run)(const uint8_t*, size_t) = NULL;
    if (getenv("FUZZ_SEED")) rs ^= strtoull(getenv("FUZZ_SEED"), NULL, 0) * 0x2545F4914F6CDD1Dull;
    snprintf(tmp, sizeof tmp, "%s/fuzz_parsers_%s.bin", argc > 3 ? argv[3] : ".", t);
    if (!strcmp(t, "chd")) {
        static const struct { int n, type[10]; uint32_t ref[10]; } c[] = {
            { 5, { 4, 7, 5, 9, 10 }, { 0, 0, 1, 0, 0 } },   /* uncompressed, repeated, copies */
            { 8, { 5, 5, 5, 5, 5, 5, 5, 5 }, { 1, 2, 3, 4, 5, 6, 7, 0x10000000 } },   /* the review's 8-hop chain out of the map */
        };
        for (int i = 0; i < 2; i++) sn[ns++] = chd_build(seed[i], sizeof seed[i], c[i].type, c[i].ref, c[i].n, i ? 32 : 8);
        CHECK(sn[0] && sn[1]);
        {   /* the seed reads: hunk 6 (type 10: the last self + 1) is a copy of hunk 2 */
            char err[160];
            unsigned char sec[2048];
            GdDisc* d;
            CHECK(put_file(tmp, seed[0], sn[0]) && (d = gd_open(tmp, err, sizeof err)));
            CHECK(gd_read(d, 6 * 8 + 1, sec) && sec[3] == 2 * 8 + 1);
            gd_close(d);
        }
        run_chd(seed[1], sn[1]);   /* (the regression: a SEGV before) */
        run = run_chd;
    } else if (!strcmp(t, "chddisc")) {
        for (size_t i = 0; i < sizeof chd_samples / sizeof chd_samples[0]; i++) { memcpy(seed[ns], chd_samples[i].d, chd_samples[i].n); sn[ns++] = chd_samples[i].n; }
        memcpy(seed[ns], chd_dvd_lzma, sizeof chd_dvd_lzma); memset(seed[ns] + 16, 0, 16); sn[ns++] = sizeof chd_dvd_lzma;   /* (no codec: the map of offsets) */
        {   /* the samples read */
            FILE* f;
            char err[160];
            unsigned char sec[2048];
            CHECK(put_file(tmp, seed[0], sn[0]) && (f = pc_disc_open(tmp, err, sizeof err)));
            CHECK(pc_disc_read(f, 14 * 2048, sec, 2048) && !memcmp(sec, "the quick", 9) && !pc_disc_read(f, 16 * 2048, sec, 1));
            pc_disc_close(f);
        }
        run = run_chddisc;
    } else if (!strcmp(t, "inflate")) {
        memcpy(seed[0], lz, sizeof lz); sn[0] = sizeof lz;
        memcpy(seed[1], dy, sizeof dy); sn[1] = sizeof dy;
        seed[2][0] = 1; put16(seed[2] + 1, 40); put16(seed[2] + 3, (uint16_t)~40); memset(seed[2] + 5, 'x', 40); sn[2] = 45;   /* a stored block */
        ns = 3;
        run = run_inflate;
    } else if (!strcmp(t, "brstm")) {
        int rate, count;
        short* p;
        clock_t t0 = clock();
        sn[ns++] = brstm(seed[0], 4, 0x40);
        CHECK((p = brstm_pcm(seed[0], (uint32_t)sn[0], &rate, &count)) && count == 4 * 112 && rate == 22050);
        free(p);
        brstm(seed[1], 0xFFFFFFFFu, 0);   /* 2^32 blocks of 0 bytes (review 8 imports P3-6): stops at the first */
        CHECK(!brstm_pcm(seed[1], 0x320, &rate, &count) && clock() - t0 < CLOCKS_PER_SEC);
        run = run_brstm;
    } else if (!strcmp(t, "cvxm")) {
        PcCvxm cv;
        char why[96];
        mk_cvxm(seed[0]); sn[ns++] = SIZE;
        CHECK(pc_cvxm_check(seed[0], SIZE, &cv, why, sizeof why));
        run = run_cvxm;
    } else if (!strcmp(t, "zip")) {
        BrZipInfo inf;
        sn[ns++] = zip(seed[0]);
        { const char* w = (put_file(tmp, seed[0], sn[0]), brzip_check(tmp, &inf)); if (w) printf("zip: %s\n", w); CHECK(!w && inf.entries == 2); }
        run = run_zip;
    }
    if (!run) { printf("usage: fuzz_parsers chd|chddisc|inflate|brstm|cvxm|zip <iterations> [scratch dir]\n"); return 2; }
    for (long it = 0; it < iters; it++) {
        int s = (int)(rnd() % (unsigned)ns);
        size_t n = sn[s];
        uint8_t* x;
        memcpy(b, seed[s], n);
        mutate(b, &n, sizeof b);
        x = malloc(n ? n : 1);   /* (an exact-size copy: a read past the end is seen) */
        memcpy(x, b, n);
        run(x, n);
        free(x);
    }
    remove(tmp);
    printf("%s fuzz: %ld iterations, no sanitizer report\n", t, iters);
    return 0;
}
