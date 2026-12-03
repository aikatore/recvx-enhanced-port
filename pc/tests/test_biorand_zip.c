/* ctest "biorand_zip": a BioRand pack imported from a ZIP (pc/src/host/biorand_zip.c, the Android app's Import BioRand
   Pack). Made-up ZIPs (stored and deflated entries): a pack in one folder and at the top, Windows separators; refused: not a
   ZIP, no log or no rooms, a log without a seed, "..", an absolute path, a bad CRC, encryption, a truncated file. The import
   replaces an old pack (gone afterwards, no temporary folders left); a refused one leaves it as it was.
   test_biorand_zip <scratch dir> */
#include "../src/host/biorand.h"
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char* tr(const char* en) { return en; }
void host_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }
void crash_thread_init(void) {}
void settings_save_later(void) {}
int brdl_rm_tree(const char* path);

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* ---------------------------------------------------------------- a small ZIP writer */
typedef struct { const char* name; const char* data; int deflate, bad_crc, encrypt; } F;
static unsigned char zbuf[1 << 20];

static void w16(unsigned char** p, unsigned v) { *(*p)++ = v & 255; *(*p)++ = v >> 8 & 255; }
static void w32(unsigned char** p, unsigned v) { w16(p, v & 0xFFFF); w16(p, v >> 16); }
static unsigned crc(const char* s, size_t n)
{
    unsigned c = 0xFFFFFFFFu;
    while (n--) { c ^= (unsigned char)*s++; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; }
    return ~c;
}
/* the ZIP of files f[0..n) into path; cut: bytes left off its end */
static void zip(const char* path, const F* f, int n, int cut)
{
    unsigned char *p = zbuf, *cd, *c;
    unsigned off[16];
    FILE* o;
    for (int i = 0; i < n; i++) {
        size_t len = strlen(f[i].data), clen = len + (f[i].deflate ? 5 : 0);
        off[i] = (unsigned)(p - zbuf);
        w32(&p, 0x04034b50); w16(&p, 20); w16(&p, f[i].encrypt); w16(&p, f[i].deflate ? 8 : 0); w32(&p, 0);
        w32(&p, crc(f[i].data, len) ^ f[i].bad_crc); w32(&p, (unsigned)clen); w32(&p, (unsigned)len);
        w16(&p, (unsigned)strlen(f[i].name)); w16(&p, 0);
        memcpy(p, f[i].name, strlen(f[i].name)); p += strlen(f[i].name);
        if (f[i].deflate) { *p++ = 1; w16(&p, (unsigned)len); w16(&p, (unsigned)len ^ 0xFFFF); }   /* one stored deflate block */
        memcpy(p, f[i].data, len); p += len;
    }
    cd = p;
    for (int i = 0; i < n; i++) {
        size_t len = strlen(f[i].data), clen = len + (f[i].deflate ? 5 : 0);
        w32(&p, 0x02014b50); w16(&p, 20); w16(&p, 20); w16(&p, f[i].encrypt); w16(&p, f[i].deflate ? 8 : 0); w32(&p, 0);
        w32(&p, crc(f[i].data, len) ^ f[i].bad_crc); w32(&p, (unsigned)clen); w32(&p, (unsigned)len);
        w16(&p, (unsigned)strlen(f[i].name)); w16(&p, 0); w16(&p, 0); w16(&p, 0); w16(&p, 0); w32(&p, 0); w32(&p, off[i]);
        memcpy(p, f[i].name, strlen(f[i].name)); p += strlen(f[i].name);
    }
    c = p;
    w32(&p, 0x06054b50); w16(&p, 0); w16(&p, 0); w16(&p, (unsigned)n); w16(&p, (unsigned)n);
    w32(&p, (unsigned)(c - cd)); w32(&p, (unsigned)(cd - zbuf)); w16(&p, 0);
    o = fopen(path, "wb");
    fwrite(zbuf, 1, (size_t)(p - zbuf) - (size_t)cut, o);
    fclose(o);
}

static const char* LOG = "BioRand 3.3.2 log\n    Seed: R840-0KR3-T4HH4HZZZMEZ9H0007JZZZZZZZ5ZZZ\n";
static char dir[600], mods[700], zp[800];

static int has(const char* rel)
{
    char p[900];
    snprintf(p, sizeof(p), "%s/%s", mods, rel);
    return SDL_GetPathInfo(p, NULL);
}
static int import(void)
{
    int64_t d, t;
    const char* e;
    int s;
    if (!brzip_import(zp, mods)) return -1;
    while ((s = brzip_status(&d, &t, &e)) == BZ_BUSY) SDL_Delay(5);
    return s;
}

int main(int argc, char** argv)
{
    BrZipInfo z;
    const char* why;
    snprintf(dir, sizeof(dir), "%s", argc > 1 ? argv[1] : "biorand_zip_test");
    brdl_rm_tree(dir);
    SDL_CreateDirectory(dir);
    snprintf(mods, sizeof(mods), "%s/mods", dir);
    snprintf(zp, sizeof(zp), "%s/pack.zip", dir);
    if (argc > 2) {   /* test_biorand_zip <scratch dir> <a real pack's ZIP>: imported into <scratch dir>/mods, timed, kept */
        Uint64 t0 = SDL_GetTicks();
        int s;
        snprintf(zp, sizeof(zp), "%s", argv[2]);
        s = import();
        printf("biorand_zip: %s in %u ms\n", s == BZ_DONE ? "imported" : "failed", (unsigned)(SDL_GetTicks() - t0));
        return s != BZ_DONE;
    }

    {   /* a pack in one folder (a zipped mods/biorand), deflated and stored, junk beside it */
        F f[] = { { "biorand/", "" }, { "biorand/RM_0000.RDX", "room 0000", 1 }, { "biorand/rm_10a0.rdx", "room 10a0" },
                  { "biorand/SYSTEM.AFS/10", "model 10", 1 }, { "biorand/ADV.AFS/2", "title" }, { "biorand/log_pl0.txt", LOG, 1 },
                  { "biorand/graph_pl0.dgml", "<graph/>" }, { "biorand/readme.txt", "x" }, { "__MACOSX/biorand/._RM_0000.RDX", "junk" } };
        zip(zp, f, 9, 0);
        why = brzip_check(zp, &z);
        CHECK(!why);
        CHECK(z.seed == pc_biorand_seed("R840-0KR3-T4HH") && z.rooms == 2 && z.entries == 6 && z.skipped == 2);
        CHECK(import() == BZ_DONE);
        CHECK(has("biorand/RM_0000.RDX") && has("biorand/RM_10A0.RDX") && has("biorand/SYSTEM.AFS/10") && has("biorand/ADV.AFS/2")
              && has("biorand/log_pl0.txt") && has("biorand/graph_pl0.dgml") && !has("biorand/readme.txt"));
    }
    {   /* the pack's files at the top, Windows separators: it replaces the pack */
        F f[] = { { "RM_0010.RDX", "room 0010" }, { "SYSTEM.AFS\\11", "model 11", 1 }, { "LOG_PL0.TXT", LOG } };
        zip(zp, f, 3, 0);
        CHECK(!brzip_check(zp, &z) && z.rooms == 1 && z.entries == 3);
        CHECK(import() == BZ_DONE);
        CHECK(has("biorand/RM_0010.RDX") && has("biorand/SYSTEM.AFS/11") && has("biorand/log_pl0.txt") && !has("biorand/RM_0000.RDX"));
        CHECK(!has("biorand.tmp-import") && !has("biorand.bak-import"));
    }
    {   /* killed between the swap's renames: the old pack, only as biorand.bak-import, goes back */
        char a[900], b[900];
        snprintf(a, sizeof(a), "%s/biorand", mods);
        snprintf(b, sizeof(b), "%s/biorand.bak-import", mods);
        CHECK(SDL_RenamePath(a, b));
        brzip_recover(mods);
        CHECK(has("biorand/RM_0010.RDX") && !has("biorand.bak-import"));
    }
    {   /* refused: each leaves the pack there as it was */
        static const struct { F f[3]; int n, cut; const char* why; } bad[] = {
            { { { "RM_0000.RDX", "room" } }, 1, 0, "not a BioRand pack" },                                     /* no log */
            { { { "log_pl0.txt", "x" } }, 1, 0, "not a BioRand pack" },                                         /* no rooms */
            { { { "RM_0000.RDX", "room" }, { "log_pl0.txt", "no seed here\n" } }, 2, 0, "no seed" },
            { { { "biorand/RM_0000.RDX", "room" }, { "biorand/../../log_pl0.txt", "x" } }, 2, 0, "outside its folder" },   /* zip slip */
            { { { "RM_0000.RDX", "room" }, { "..\\log_pl0.txt", "x" } }, 2, 0, "outside its folder" },
            { { { "/etc/RM_0000.RDX", "room" } }, 1, 0, "outside its folder" },
            { { { "C:/RM_0000.RDX", "room" } }, 1, 0, "outside its folder" },
            { { { "RM_0000.RDX", "room" }, { "log_pl0.txt", "Seed: R840-0KR3-T4HH", 0, 1 } }, 2, 0, "damaged" },   /* bad CRC */
            { { { "RM_0000.RDX", "room", 0, 0, 1 }, { "log_pl0.txt", "Seed: R840-0KR3-T4HH" } }, 2, 0, "not supported" },
            { { { "RM_0000.RDX", "room" }, { "log_pl0.txt", "Seed: R840-0KR3-T4HH" } }, 2, 30, "not a ZIP" },     /* cut short */
            { { { "RM_0000.RDX", "room" }, { "RM_0000.rdx", "room" }, { "log_pl0.txt", "Seed: R840-0KR3-T4HH" } }, 3, 0, "damaged" },   /* twice */
        };
        for (int i = 0; i < (int)(sizeof(bad) / sizeof(bad[0])); i++) {
            zip(zp, bad[i].f, bad[i].n, bad[i].cut);
            why = brzip_check(zp, &z);
            if (!why || !strstr(why, bad[i].why)) { printf("FAIL bad ZIP %d: %s\n", i, why ? why : "accepted"); fails++; }
            CHECK(import() == BZ_ERROR);
            CHECK(has("biorand/RM_0010.RDX") && !has("biorand.tmp-import"));
        }
        FILE* o = fopen(zp, "wb");
        fputs("not a zip at all", o);
        fclose(o);
        CHECK((why = brzip_check(zp, &z)) && strstr(why, "not a ZIP"));
    }
    brdl_rm_tree(dir);
    printf(fails ? "biorand_zip: %d failures\n" : "biorand_zip: ok\n", fails);
    return fails != 0;
}
