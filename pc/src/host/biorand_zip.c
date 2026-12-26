/* A BioRand pack from a ZIP (biorand.h "importing"; Android and iOS only: the app cannot run BioRand, docs/ANDROID.md "BioRand").
   The ZIP holds a pack as BioRand writes it into <mods>/biorand (docs/BIORAND_INGAME.md "Pack"): RM_*.RDX, SYSTEM.AFS/<n>,
   ADV.AFS/<n>, log_pl0.txt, graph_pl0.dgml - at its top, or in one folder (a zipped mods/biorand). Only those names are
   written, under names of our own spelling: a path is never taken from the ZIP. An entry with "..", an absolute path or a
   drive refuses the whole ZIP; other files (__MACOSX/, a readme) are skipped. Stored or deflated (import/chd.c gd_inflate), each
   CRC-32 checked; no ZIP64, encryption or split archives. The files go into <mods>/biorand.tmp-import, which then takes
   the place of <mods>/biorand (the old one renamed to biorand.bak-import first, back again if that fails, deleted after).
   pc/tests/test_biorand_zip.c checks it. */
#include "biorand.h"
#include "fileio.h"
#include "lang.h"
#include "../import/import.h"
#include "../net/biorand_dl.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);

#define ENTRY_MAX (64u << 20)            /* one file (a room file is at most ~10 MB) */
#define TOTAL_MAX (4ull << 30)           /* the whole pack (1.4 GB) */
#define ENTRIES_MAX 4096
#define CDIR_MAX (4u << 20)
#define DAMAGED "This ZIP is damaged or too large."
#define UNSUPPORTED "This ZIP is not supported: it is ZIP64, split, encrypted or uses another compression. Zip the folder again with your system's ZIP."

typedef struct { char name[24]; unsigned int crc, csize, usize, off; int method; } Entry;

static unsigned int rd16(const unsigned char* p) { return p[0] | p[1] << 8; }
static unsigned int rd32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24; }

/* ZIP's CRC-32 by table; the table filled once by whoever comes first (the game thread's check and the import thread's may
   meet: a thread that finds it being filled uses a table of its own meanwhile) */
static unsigned int crc32(const unsigned char* p, size_t n)
{
    static unsigned int t[256];
    static SDL_AtomicInt state;   /* 0 empty, 1 being filled, 2 filled */
    unsigned int c = 0xFFFFFFFFu, own[256];
    const unsigned int* tab = t;
    if (SDL_GetAtomicInt(&state) != 2) {
        int mine = SDL_CompareAndSwapAtomicInt(&state, 0, 1);
        unsigned int* f = mine ? t : own;
        for (unsigned int i = 0; i < 256; i++) {
            unsigned int v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            f[i] = v;
        }
        if (mine) SDL_SetAtomicInt(&state, 2);
        else tab = own;
    }
    while (n--) c = tab[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}

/* a path that leaves the folder: "..", absolute, a drive (separators already '/') */
static int unsafe(const char* s)
{
    if (s[0] == '/' || strchr(s, ':')) return 1;
    for (const char* p = s; *p; p = strchr(p, '/') ? strchr(p, '/') + 1 : p + strlen(p))
        if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2])) return 1;
    return 0;
}

/* a pack file's own name (out, our spelling) from the ZIP's name after the folder; 0 not one */
static int pack_name(const char* s, char* out)
{
    size_t n = strlen(s), i;
    if (n == 11 && !SDL_strncasecmp(s, "RM_", 3) && !SDL_strcasecmp(s + 7, ".RDX")) {
        for (i = 3; i < 7; i++) if (!SDL_isxdigit((unsigned char)s[i])) return 0;
        snprintf(out, 24, "RM_%c%c%c%c.RDX", SDL_toupper(s[3]), SDL_toupper(s[4]), SDL_toupper(s[5]), SDL_toupper(s[6]));
        return 1;
    }
    for (int a = 0; a < 2; a++) {
        const char* arc = a ? "ADV.AFS/" : "SYSTEM.AFS/";
        size_t k = strlen(arc);
        if (n > k && n <= k + 4 && !SDL_strncasecmp(s, arc, k)) {
            for (i = k; i < n; i++) if (s[i] < '0' || s[i] > '9') return 0;
            snprintf(out, 24, "%s%d", arc, atoi(s + k));
            return 1;
        }
    }
    if (!SDL_strcasecmp(s, "log_pl0.txt") || !SDL_strcasecmp(s, "graph_pl0.dgml")) {
        snprintf(out, 24, "%s", SDL_strcasecmp(s, "log_pl0.txt") ? "graph_pl0.dgml" : "log_pl0.txt");
        return 1;
    }
    return 0;
}

static int junk(const char* s) { return s[strlen(s) - 1] == '/' || !SDL_strncasecmp(s, "__MACOSX/", 9); }   /* a folder's own entry, macOS's extra files */

/* the central directory into e[] (pack files only); NULL or why not (English; the caller translates it) */
static const char* read_dir(FILE* f, Entry* e, int* ne, int* skipped)
{
    unsigned char tail[22 + 65535], *cd = NULL, *p;
    long long size, at;
    unsigned int n, cdsize, cdoff, i, k;
    char (*names)[256] = NULL;
    const char *why = NULL, *first = NULL;
    size_t pre = 0;   /* the one top folder's "name/" length, 0 none */
    *ne = *skipped = 0;
    if (fseeko(f, 0, SEEK_END) || (size = ftello(f)) < 22) return "This is not a ZIP file.";
    k = size < (long long)sizeof(tail) ? (unsigned int)size : (unsigned int)sizeof(tail);
    if (fseeko(f, size - k, SEEK_SET) || fread(tail, 1, k, f) != k) return "Cannot read the file.";
    for (i = k - 22 + 1; i-- > 0;)
        if (rd32(tail + i) == 0x06054b50u) break;
    if (i == (unsigned int)-1) return "This is not a ZIP file.";
    at = size - k + i;
    n = rd16(tail + i + 10), cdsize = rd32(tail + i + 12), cdoff = rd32(tail + i + 16);
    if (n == 0xFFFF || cdsize == 0xFFFFFFFFu || cdoff == 0xFFFFFFFFu) return UNSUPPORTED;
    if (rd16(tail + i + 4) || rd16(tail + i + 6) || rd16(tail + i + 8) != n) return UNSUPPORTED;
    if (n > ENTRIES_MAX || cdsize > CDIR_MAX) return DAMAGED;
    if ((long long)cdoff + cdsize > at || !(cd = malloc(cdsize ? cdsize : 1)) || !(names = malloc(sizeof(*names) * (n ? n : 1)))) { why = DAMAGED; goto out; }
    if (fseeko(f, cdoff, SEEK_SET) || fread(cd, 1, cdsize, f) != cdsize) { why = "Cannot read the file."; goto out; }
    /* the names (separators as '/'), checked; the folder they all share, if any */
    for (p = cd, i = 0; i < n; i++) {
        unsigned int nl, xl, cl;
        if (p + 46 > cd + cdsize || rd32(p) != 0x02014b50u) { why = DAMAGED; goto out; }
        nl = rd16(p + 28), xl = rd16(p + 30), cl = rd16(p + 32);
        if (p + 46 + nl + xl + cl > cd + cdsize || !nl || nl > 255 || memchr(p + 46, 0, nl)) { why = DAMAGED; goto out; }
        memcpy(names[i], p + 46, nl);
        names[i][nl] = 0;
        for (char* c = names[i]; *c; c++) if (*c == '\\') *c = '/';
        if (unsafe(names[i])) { host_log("biorand import: unsafe path in the ZIP: %s\n", names[i]); why = "This ZIP has a file path outside its folder and was not imported."; goto out; }
        p += 46 + nl + xl + cl;
    }
    for (i = 0; i < n; i++) {   /* the one folder they are all in, if any */
        const char *s = names[i], *sl = strchr(s, '/');
        if (junk(s)) continue;
        if (!first) first = s, pre = sl ? (size_t)(sl - s) + 1 : 0;
        if (!pre || strncmp(s, first, pre)) { pre = 0; break; }
    }
    if ((pre == 11 && !SDL_strncasecmp(first, "SYSTEM.AFS/", 11)) || (pre == 8 && !SDL_strncasecmp(first, "ADV.AFS/", 8))) pre = 0;   /* (the pack's own folders) */
    for (p = cd, i = 0; i < n; i++) {
        unsigned int flags = rd16(p + 8), method = rd16(p + 10);
        const char* s = names[i];
        Entry* x = &e[*ne];
        x->crc = rd32(p + 16), x->csize = rd32(p + 20), x->usize = rd32(p + 24), x->off = rd32(p + 42), x->method = (int)method;
        p += 46 + rd16(p + 28) + rd16(p + 30) + rd16(p + 32);
        if (s[strlen(s) - 1] == '/') continue;
        if (junk(s) || (pre && strncmp(s, first, pre)) || !pack_name(s + pre, x->name)) { ++*skipped; host_log("biorand import: skipped %s\n", s); continue; }
        if ((flags & 1) || (method != 0 && method != 8)) { why = UNSUPPORTED; goto out; }
        if (x->usize > ENTRY_MAX || x->csize > ENTRY_MAX + (ENTRY_MAX >> 4) || (method == 0 && x->csize != x->usize)
            || (long long)x->off + 30 + x->csize > cdoff) { why = DAMAGED; goto out; }
        for (k = 0; k < (unsigned int)*ne; k++)
            if (!strcmp(e[k].name, x->name)) { why = DAMAGED; goto out; }   /* (a file twice) */
        ++*ne;
    }
out:
    free(cd);
    free(names);
    return why;
}

/* one file's bytes (malloc'd, x->usize of them), checked; NULL and *why */
static unsigned char* read_entry(FILE* f, const Entry* x, const char** why)
{
    unsigned char h[30], *c = NULL, *u = NULL;
    *why = DAMAGED;
    if (fseeko(f, x->off, SEEK_SET) || fread(h, 1, 30, f) != 30 || rd32(h) != 0x04034b50u) return NULL;
    if (fseeko(f, (off_t)x->off + 30 + rd16(h + 26) + rd16(h + 28), SEEK_SET)) return NULL;
    if (!(u = malloc(x->usize ? x->usize : 1)) || (x->method == 8 && !(c = malloc(x->csize ? x->csize : 1)))) { *why = "Not enough memory."; goto bad; }
    if (fread(x->method == 8 ? c : u, 1, x->csize, f) != x->csize) { *why = "Cannot read the file."; goto bad; }
    if (x->method == 8 && !gd_inflate(c, x->csize, u, x->usize)) goto bad;
    if (crc32(u, x->usize) != x->crc) goto bad;
    free(c);
    *why = NULL;
    return u;
bad:
    free(c);
    free(u);
    return NULL;
}

const char* brzip_check(const char* zip, BrZipInfo* inf)
{
    Entry* e = malloc(ENTRIES_MAX * sizeof(Entry));   /* (the game thread's check and the import thread's at once) */
    FILE* f = pc_fopen(zip, "rb");
    const char* why;
    int ne = 0, skipped = 0, log = -1;
    memset(inf, 0, sizeof(*inf));
    inf->seed = -1;
    if (!f || !e) { if (f) fclose(f); free(e); return "Cannot read the file."; }
    why = read_dir(f, e, &ne, &skipped);
    for (int i = 0; !why && i < ne; i++) {
        inf->bytes += e[i].usize;
        inf->rooms += !strncmp(e[i].name, "RM_", 3);
        if (!strcmp(e[i].name, "log_pl0.txt")) log = i;
    }
    if (!why && inf->bytes > TOTAL_MAX) why = DAMAGED;
    if (!why && (log < 0 || !inf->rooms)) why = "This ZIP is not a BioRand pack: it needs log_pl0.txt and the RM_xxxx.RDX room files.";
    if (!why) {   /* the log's seed line (biorand.c biorand_scan) */
        unsigned char* t = e[log].usize <= (4u << 20) ? read_entry(f, &e[log], &why) : NULL;
        if (t) {
            for (unsigned int i = 0; i + 6 < e[log].usize; i++)
                if (!memcmp(t + i, "Seed: ", 6) && (!i || t[i - 1] == ' ' || t[i - 1] == '\t' || t[i - 1] == '\n')) {
                    char s[16];
                    unsigned int k = e[log].usize - (i + 6) < 15 ? e[log].usize - (i + 6) : 15;
                    memcpy(s, t + i + 6, k);
                    s[k] = 0;
                    inf->seed = pc_biorand_seed(s);
                    break;
                }
            free(t);
            if (inf->seed < 0) why = "This ZIP is not a BioRand pack: its log_pl0.txt has no seed.";
        } else if (!why) why = DAMAGED;
    }
    fclose(f);
    free(e);
    inf->entries = ne;
    inf->skipped = skipped;
    if (why) host_log("biorand import: %s: %s\n", zip, why);
    else host_log("biorand import: %s: a pack of seed %d, %d room files, %d files, %llu bytes (%d other files skipped)\n", zip, inf->seed,
                  inf->rooms, ne, (unsigned long long)inf->bytes, skipped);
    return why;
}

/* ---------------------------------------------------------------- the thread */
static struct {
    SDL_Thread* t;
    int state, cancel;               /* BZ_*; 1 stop */
    int64_t done, total;           /* bytes written, the pack's */
    char zip[1100], mods[1100], error[200];
} bz;

static int fail(const char* m) { snprintf(bz.error, sizeof(bz.error), "%s", m); return 0; }

static int write_file(const char* path, const unsigned char* d, size_t n)
{
    FILE* f = pc_fopen(path, "wb");
    int ok = f && fwrite(d, 1, n, f) == n;
    if (f && fclose(f)) ok = 0;
    return ok;
}

/* an import killed between its two renames left the old pack only as biorand.bak-import: back into its place (the start,
   each import) */
void brzip_recover(const char* mods)
{
    char bak[1200], dst[1200];
    snprintf(bak, sizeof(bak), "%s/biorand.bak-import", mods);
    snprintf(dst, sizeof(dst), "%s/biorand", mods);
    if (!SDL_GetPathInfo(dst, NULL) && SDL_GetPathInfo(bak, NULL) && SDL_RenamePath(bak, dst))
        host_log("biorand import: the pack of an interrupted import was put back (%s)\n", dst);
}

static int import(void)
{
    static Entry e[ENTRIES_MAX];
    char tmp[1200], bak[1200], dst[1200], p[1300];
    BrZipInfo inf;
    const char* why;
    FILE* f;
    int ne, skipped, ok = 1, free_mb;
    if ((why = brzip_check(bz.zip, &inf))) return fail(why);
    snprintf(tmp, sizeof(tmp), "%s/biorand.tmp-import", bz.mods);
    snprintf(bak, sizeof(bak), "%s/biorand.bak-import", bz.mods);
    snprintf(dst, sizeof(dst), "%s/biorand", bz.mods);
    SDL_CreateDirectory(bz.mods);
    brdl_rm_tree(tmp);   /* (a killed import's) */
    brzip_recover(bz.mods);
    brdl_rm_tree(bak);
    free_mb = biorand_free_mb(bz.mods);
    if (free_mb >= 0 && (long long)free_mb < (long long)(inf.bytes >> 20) + 64) {
        snprintf(bz.error, sizeof(bz.error), tr("Not enough free space: the pack needs %.1f GB, %.1f GB are free."), inf.bytes / 1073741824.0, free_mb / 1024.0);
        return 0;
    }
    __atomic_store_n(&bz.total, (int64_t)inf.bytes, __ATOMIC_RELEASE);
    if (!(f = pc_fopen(bz.zip, "rb"))) return fail("Cannot read the file.");
    if ((why = read_dir(f, e, &ne, &skipped))) ok = fail(why);
    if (ok && (!SDL_CreateDirectory(tmp) || !SDL_CreateDirectory((snprintf(p, sizeof(p), "%s/SYSTEM.AFS", tmp), p))
               || !SDL_CreateDirectory((snprintf(p, sizeof(p), "%s/ADV.AFS", tmp), p))))
        ok = fail("Cannot write to the mods folder. The BioRand pack there was kept.");
    for (int i = 0; ok && i < ne; i++) {
        unsigned char* d;
        if (__atomic_load_n(&bz.cancel, __ATOMIC_ACQUIRE)) { ok = 0; bz.error[0] = 0; break; }
        if (!(d = read_entry(f, &e[i], &why))) { host_log("biorand import: %s: %s\n", e[i].name, why); ok = fail(why); break; }
        snprintf(p, sizeof(p), "%s/%.23s", tmp, e[i].name);
        if (!write_file(p, d, e[i].usize)) ok = fail("Cannot write to the mods folder. The BioRand pack there was kept.");
        free(d);
        __atomic_add_fetch(&bz.done, (int64_t)e[i].usize, __ATOMIC_ACQ_REL);
    }
    fclose(f);
    if (ok) {   /* the swap: the old pack aside, the new one in its place (the old back if that fails) */
        int had = SDL_GetPathInfo(dst, NULL);
        if (had && !SDL_RenamePath(dst, bak)) ok = fail("Cannot write to the mods folder. The BioRand pack there was kept.");
        else if (!SDL_RenamePath(tmp, dst)) {
            if (had) SDL_RenamePath(bak, dst);
            ok = fail("Cannot write to the mods folder. The BioRand pack there was kept.");
        } else if (had) brdl_rm_tree(bak);
    }
    if (!ok) brdl_rm_tree(tmp);
    host_log("biorand import: %s into %s: %s\n", bz.zip, dst, ok ? "done" : bz.error[0] ? bz.error : "cancelled");
    return ok;
}

static int SDLCALL run(void* ud)
{
    int r;
    (void)ud;
    r = import();
    __atomic_store_n(&bz.state, r ? BZ_DONE : bz.error[0] ? BZ_ERROR : BZ_CANCELLED, __ATOMIC_RELEASE);
    return 0;
}

int brzip_import(const char* zip, const char* mods)
{
    int s = __atomic_load_n(&bz.state, __ATOMIC_ACQUIRE);
    if (s == BZ_BUSY) return 0;
    if (bz.t) SDL_WaitThread(bz.t, NULL);
    bz.t = NULL;
    snprintf(bz.zip, sizeof(bz.zip), "%s", zip);
    snprintf(bz.mods, sizeof(bz.mods), "%s", mods);
    bz.error[0] = 0;
    bz.done = bz.total = 0;
    bz.cancel = 0;
    __atomic_store_n(&bz.state, BZ_BUSY, __ATOMIC_RELEASE);
    if (!(bz.t = SDL_CreateThread(run, "biorand-import", NULL))) { fail("Cannot start the import."); bz.state = BZ_ERROR; }
    return 1;
}

int brzip_status(int64_t* done, int64_t* total, const char** error)
{
    int s = __atomic_load_n(&bz.state, __ATOMIC_ACQUIRE);
    if (done) *done = __atomic_load_n(&bz.done, __ATOMIC_ACQUIRE);
    if (total) *total = __atomic_load_n(&bz.total, __ATOMIC_ACQUIRE);
    if (error) *error = s == BZ_ERROR ? bz.error : "";
    return s;
}

void brzip_cancel(void) { __atomic_store_n(&bz.cancel, 1, __ATOMIC_RELEASE); }
