/* CHD images as the game's disc (src/import/chd.c): chdman's DVD and CD codecs on synthetic discs (chd_samples.h), read
   through pc_disc_open / pc_disc_read as the game (cdvd.c) and the importers do; every sector, parts of sectors, reads
   past the end; each written out as an ISO (chd_iso.c chd_to_iso: the same bytes; cancelled: no file left).
   usage: test_chd <scratch dir>          the samples
          test_chd <scratch dir> disc     RECVX_CHD (a CHD of the game's disc) against RECVX_ISO (the disc as an ISO):
                                          every sector equal, and the read speed of both (77 without them)
          test_chd <scratch dir> iso      RECVX_CHD converted (chd_to_iso) into a new folder in the scratch dir: the file is
                                          RECVX_ISO byte for byte; the time it took; the folder deleted after (77 without them) */
#include "../src/import/chd.h"
#include "chd_samples.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

/* sector s of sample image img (as the generator wrote it): text, sound (16-bit stereo; image 1 big-endian, all of
   it), zeros; image 0 repeats every 8 sectors */
static void sample_sector(int img, int s, uint8_t* b)
{
    static const char fox[] = "the quick brown fox jumps over the lazy dog, ";
    int t = s % 8;
    memset(b, 0, 2048);
    if (img == 1 || t == 2 || t == 3)
        for (int i = 0; i < 2048; i += 4) {
            int k = ((img ? s : t) * 2048 + i) / 4, l = (k % 64) * 16 - 512, r = 512 - (k % 32) * 32;
            b[i + img] = (uint8_t)l; b[i + 1 - img] = (uint8_t)(l >> 8);
            b[i + 2 + img] = (uint8_t)r; b[i + 3 - img] = (uint8_t)(r >> 8);
        }
    else if (t <= 1 || t >= 6)
        for (int i = 0; i < 2048; i++) b[i] = (uint8_t)fox[(i + 3 * (t >= 6 ? t - 6 : t)) % 45];
}

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static int disc(void)
{
    const char *cp = getenv("RECVX_CHD"), *ip = getenv("RECVX_ISO");
    char err[160];
    FILE *c, *i;
    static uint8_t a[64 << 10], b[64 << 10];
    double tc = 0, ti = 0, t;
    uint64_t off = 0, bad = 0;
    if (!cp || !ip) { printf("RECVX_CHD and RECVX_ISO not set: skipped\n"); return 77; }
    CHECK((c = pc_disc_open(cp, err, sizeof err)) || (printf("%s: %s\n", cp, err), 0));
    CHECK((i = pc_disc_open(ip, err, sizeof err)));
    for (;;) {   /* 32 sectors at a time, as the game's room loads read (sequential) */
        int ri, rc;
        t = now(); ri = pc_disc_read(i, (int64_t)off, a, sizeof a); ti += now() - t;
        t = now(); rc = pc_disc_read(c, (int64_t)off, b, sizeof b); tc += now() - t;
        if (!ri) break;
        CHECK(rc || (printf("CHD unreadable at sector %llu\n", (unsigned long long)(off / 2048)), 0));
        if (memcmp(a, b, sizeof a)) { if (!bad++) printf("first difference in sectors %llu..\n", (unsigned long long)(off / 2048)); }
        off += sizeof a;
    }
    for (;; off += 2048) {   /* the tail */
        int ri = pc_disc_read(i, (int64_t)off, a, 2048);
        if (!ri) break;
        CHECK(pc_disc_read(c, (int64_t)off, b, 2048) && !memcmp(a, b, 2048));
    }
    CHECK(!pc_disc_read(c, (int64_t)off, b, 2048));   /* (past the end: also the CHD's) */
    printf("%llu sectors, %llu blocks of 32 differ; ISO %.1f s (%.0f MB/s), CHD %.1f s (%.0f MB/s)\n", (unsigned long long)(off / 2048),
           (unsigned long long)bad, ti, off / 1e6 / ti, tc, off / 1e6 / tc);
    {   /* random single sectors (a seek each: the worst case for the hunk cache) */
        uint32_t x = 12345, n = 20000, ns = (uint32_t)(off / 2048);
        t = now();
        for (uint32_t k = 0; k < n; k++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; CHECK(pc_disc_read(c, (int64_t)(x % ns) * 2048, b, 2048)); }
        printf("CHD: %u random sectors, %.1f us each\n", n, (now() - t) * 1e6 / n);
    }
    pc_disc_close(c);
    pc_disc_close(i);
    CHECK(!bad);
    return 0;
}

/* the file at path is n bytes, those of want */
static int file_is(const char* path, const uint8_t* want, size_t n)
{
    static uint8_t b[64 << 10];
    FILE* f = fopen(path, "rb");
    size_t k = f ? fread(b, 1, sizeof b, f) : 0;
    if (f) fclose(f);
    return f && k == n && !memcmp(b, want, n);
}

static int gone(const char* path) { FILE* f = fopen(path, "rb"); if (f) fclose(f); return !f; }

static int iso(const char* dir)
{
    const char *cp = getenv("RECVX_CHD"), *ip = getenv("RECVX_ISO");
    char tmpl[700], out[800], err[300];
    static uint8_t a[1 << 20], b[1 << 20];
    ChdIsoJob j = { 0 };
    FILE *f, *g;
    double t;
    int rc, same = 1;
    size_t n;
    if (!cp || !ip) { printf("RECVX_CHD and RECVX_ISO not set: skipped\n"); return 77; }
    snprintf(tmpl, sizeof tmpl, "%s/chd_iso.XXXXXX", dir);
    CHECK(mkdtemp(tmpl));
    snprintf(out, sizeof out, "%s/disc.iso", tmpl);
    t = now();
    rc = chd_to_iso(cp, out, &j, err, sizeof err);
    t = now() - t;
    printf("chd_to_iso: %d (%s), %.1f s, %.0f MB/s\n", rc, err, t, j.total / 2 / 1e6 / t);
    if (rc == CHD_ISO_OK) {
        CHECK((f = fopen(out, "rb")) && (g = fopen(ip, "rb")));
        while ((n = fread(a, 1, sizeof a, g)) > 0) same &= fread(b, 1, n, f) == n && !memcmp(a, b, n);
        same &= fread(b, 1, 1, f) == 0;   /* (no longer) */
        fclose(f); fclose(g);
        printf("the ISO written is %s RECVX_ISO\n", same ? "byte-identical to" : "NOT");
    }
    remove(out);
    rmdir(tmpl);
    CHECK(rc == CHD_ISO_OK && same && gone(tmpl));
    return 0;
}

int main(int argc, char** argv)
{
    char path[700], err[160];
    uint8_t want[16 * 2048], got[16 * 2048];
    if (argc > 2 && !strcmp(argv[2], "disc")) return disc();
    if (argc > 2 && !strcmp(argv[2], "iso")) return iso(argc > 1 ? argv[1] : ".");
    snprintf(path, sizeof path, "%s/test_chd.chd", argc > 1 ? argv[1] : ".");
    for (size_t k = 0; k < sizeof chd_samples / sizeof chd_samples[0]; k++) {
        FILE* f = fopen(path, "wb");
        CHECK(f && fwrite(chd_samples[k].d, 1, chd_samples[k].n, f) == chd_samples[k].n);
        fclose(f);
        for (int s = 0; s < 16; s++) sample_sector(chd_samples[k].img, s, want + s * 2048);
        CHECK((f = pc_disc_open(path, err, sizeof err)) || (printf("%s: %s\n", chd_samples[k].name, err), 0));
        CHECK(pc_disc_read(f, 0, got, sizeof got) || (printf("%s: unreadable\n", chd_samples[k].name), 0));
        for (int s = 0; s < 16; s++) CHECK(!memcmp(want + s * 2048, got + s * 2048, 2048) || (printf("%s: sector %d differs\n", chd_samples[k].name, s), 0));
        for (int s = 15; s >= 0; s--) { memset(got, 0, 2048); CHECK(pc_disc_read(f, s * 2048, got, 2048) && !memcmp(want + s * 2048, got, 2048)); }
        CHECK(pc_disc_read(f, 2048 * 3 - 100, got, 300) && !memcmp(want + 2048 * 3 - 100, got, 300));   /* (across sectors) */
        CHECK(!pc_disc_read(f, 16 * 2048 - 100, got, 200) && !pc_disc_read(f, 16 * 2048, got, 1) && !pc_disc_read(f, -2048, got, 1));
        pc_disc_close(f);
        {   /* written out as an ISO: its sectors; cancelled: nothing there, not even the .part */
            char iso[800], part[810];
            ChdIsoJob j = { 0 };
            snprintf(iso, sizeof iso, "%s/test_chd.iso", argc > 1 ? argv[1] : ".");
            snprintf(part, sizeof part, "%s.part", iso);
            CHECK(chd_to_iso(path, iso, &j, err, sizeof err) == CHD_ISO_OK || (printf("%s: %s\n", chd_samples[k].name, err), 0));
            CHECK(file_is(iso, want, sizeof want) && gone(part) && j.done == 2 * (int64_t)sizeof want && j.total == j.done);
            remove(iso);
            j.cancel = 1;
            CHECK(chd_to_iso(path, iso, &j, err, sizeof err) == CHD_ISO_CANCELLED && gone(iso) && gone(part));
        }
        printf("%s: ok\n", chd_samples[k].name);
    }
    {   /* an ISO: read as it is */
        FILE* f = fopen(path, "wb");
        for (int s = 0; s < 16; s++) sample_sector(0, s, want + s * 2048);
        CHECK(f && fwrite(want, 1, sizeof want, f) == sizeof want);
        fclose(f);
        CHECK((f = pc_disc_open(path, err, sizeof err)) && pc_disc_read(f, 2048, got, 4096) && !memcmp(want + 2048, got, 4096));
        CHECK(!pc_disc_read(f, sizeof want - 10, got, 20));
        pc_disc_close(f);
        {   /* not a CHD: refused */
            ChdIsoJob j = { 0 };
            char iso[800];
            snprintf(iso, sizeof iso, "%s/test_chd.iso", argc > 1 ? argv[1] : ".");
            CHECK(chd_to_iso(path, iso, &j, err, sizeof err) == CHD_ISO_FAIL && gone(iso));
        }
    }
    {   /* refused: a damaged header, another codec, a CD image without a data track */
        static const struct { size_t at; uint8_t v; const char* why; } bad[] = {
            { 12, 4, "version 5" }, { 16, 'X', "codec" }, { 59, 0x13, "header" }, { 63, 0x11, "header" },
            { 35, 0x01, "header" } };   /* (4 GB more: more hunks than the file has bytes, refused before any map is allocated) */
        for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            uint8_t b[sizeof chd_dvd_lzma];
            FILE* f = fopen(path, "wb");
            memcpy(b, chd_dvd_lzma, sizeof b);
            b[bad[k].at] = bad[k].v;
            CHECK(f && fwrite(b, 1, sizeof b, f) == sizeof b);
            fclose(f);
            CHECK(!pc_disc_open(path, err, sizeof err) && strstr(err, bad[k].why));
        }
    }
    remove(path);
    printf("ok\n");
    return 0;
}
