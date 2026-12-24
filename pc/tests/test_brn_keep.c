/* ctest "brn_keep": which generated BioRand runs a GENERATE deletes (src/host/brn.c, built in here; the module's real
   brn_prune_runs, a made-up generator that only writes the folder). A run that a save names stays, and the save plays it
   although another generator version made it; one that nothing needs goes; whatever cannot be known keeps it: a damaged
   save, a save folder that is not there, a run of another save folder. Argument: a writable scratch folder. */
#include "../src/host/brn.c"
#include "../src/host/savestore.h"
#include <stdarg.h>

HostConfig g_config;
static int native = 1;
int save_native(void) { return native; }
void host_log(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); }
void voices_cache_path(char* p, size_t n, const char* name) { snprintf(p, n, "%s/%s", g_config.save_dir, name); }
const char* cdvd_path(void) { return "disc"; }
FILE* pc_disc_open(const char* path, char* err, int en) { (void)path, (void)err, (void)en; return NULL; }
void pc_disc_close(FILE* f) { (void)f; }
int64_t pc_disc_file(FILE* f, const char* path, int64_t off, void* buf, int64_t n) { (void)f, (void)path, (void)off, (void)buf, (void)n; return -1; }
void biorand_scan(void) {}
const CatalogModel* catalog_by_num(int n) { (void)n; return NULL; }
int catalog_chr(const CatalogModel* m) { (void)m; return -1; }

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static char root[600];
static const char* version = "0.6.3";   /* the generator's: a later GENERATE's is another one */

static void write_file(const char* path, const void* p, size_t n)
{
    FILE* f = fopen(path, "wb");
    CHECK(f && fwrite(p, 1, n, f) == n);
    if (f) fclose(f);
}

static unsigned long long id_of(unsigned seed) { return 0xABCDEF0000000000ull + seed * 0x10001ull; }
static void run_dir(char* p, size_t n, unsigned seed) { snprintf(p, n, "%s/mods/biorand-runs/%016llx", root, id_of(seed)); }

static int fake_generate(uint32_t seed, const char* config, BrnRead rd, void* ctx, const char* runs, BrnProgress* p, const volatile int* cancel)
{
    char path[1200], ini[400];
    (void)config, (void)rd, (void)ctx, (void)cancel;
    snprintf(p->msg, sizeof(p->msg), "%s/%016llx", runs, id_of(seed));
    snprintf(path, sizeof(path), "%s/mod.ini", p->msg);
    if (SDL_GetPathInfo(path, NULL)) return BRN_EXISTS;
    SDL_CreateDirectory(p->msg);
    snprintf(path, sizeof(path), "%s/RM_0000.RDX", p->msg);
    write_file(path, "a room", 6);
    snprintf(path, sizeof(path), "%s/mod.ini", p->msg);
    snprintf(ini, sizeof(ini), "[mod]\nkind = biorand\n[run]\ngenerator = %s\nseed = %u\nid = %016llx\nrooms_size = 6\n", version, seed, id_of(seed));
    write_file(path, ini, strlen(ini));
    return BRN_OK;
}

/* the whole GENERATE as the BIORAND screen does it: the thread's function, then the run is played and noted */
static void generate(unsigned seed)
{
    char code[80];
    if (!job) job = SDL_calloc(1, sizeof(*job));
    g.generate = fake_generate;
    g.prune = brn_prune_runs;
    g.seed = seed;
    g.cancel = g.finished = 0;
    snprintf(g.runs, sizeof(g.runs), "%s/biorand-runs", mods_dir());
    run(NULL);
    CHECK(g.result == BRN_OK || g.result == BRN_EXISTS);
    snprintf(code, sizeof(code), "%u:%s:x", seed, version);
    brn_play(g.p.msg);
    brn_runs_note(code);
    brn_stop();
}

static int there(unsigned seed)
{
    char p[1200];
    run_dir(p, sizeof(p), seed);
    return SDL_GetPathInfo(p, NULL);
}

/* card bytes of a game that plays the run of seed (0: a game without BioRand), as a typewriter writes them */
static void save_bytes(unsigned char* d, unsigned seed)
{
    unsigned w[2] = { 0x4E000000u | (unsigned)(id_of(seed) & 0xFFFFFF), seed }, sum = 0;
    memset(d, 0, SAVE_DATA_BYTES);
    d[0] = 10, d[4] = 1;
    if (seed) memcpy(d + 0x1F4 + 4 * 288, w, sizeof(w));
    for (int i = 0; i < SAVE_DATA_BYTES - 4; i++) sum += d[i];
    memcpy(d + SAVE_DATA_BYTES - 4, &sum, 4);
}
static void saves_dir(char* p, size_t n) { snprintf(p, n, "%s/saves", g_config.save_dir); }
static void save(int number, unsigned seed)
{
    unsigned char d[SAVE_DATA_BYTES];
    char dir[1200];
    save_bytes(d, seed);
    saves_dir(dir, sizeof(dir));
    CHECK(savestore_write(dir, number, d, NULL) == number);
}
static void unsave(int number)
{
    char dir[1200], file[256], p[1500];
    saves_dir(dir, sizeof(dir));
    CHECK(savestore_find(dir, number, file, sizeof(file)));
    snprintf(p, sizeof(p), "%s/%s", dir, file);
    CHECK(SDL_RemovePath(p));
}
static void save_dir(const char* name)
{
    char dir[1200];
    snprintf(g_config.save_dir, sizeof(g_config.save_dir), "%s/%s", root, name);
    saves_dir(dir, sizeof(dir));
    SDL_CreateDirectory(dir);
}

/* a save names its run by its seed and 24 bits of its id (biorand_glue.c native_differs) */
static int plays(unsigned seed)
{
    int ok = brn_play_named(seed, (unsigned)(id_of(seed) & 0xFFFFFF)) && brn_playing() && pack_ini()->seed == seed;
    brn_stop();
    return ok;
}

int main(int argc, char** argv)
{
    unsigned char d[SAVE_DATA_BYTES], zero[SAVE_DATA_BYTES] = { 0 };
    char p[1200], q[1200], code[80];
    if (argc < 2) return 2;
    snprintf(root, sizeof(root), "%s/%llx", argv[1], (unsigned long long)SDL_GetPerformanceCounter() ^ (unsigned long long)SDL_GetCurrentThreadID());   /* (a fresh one: nothing of an earlier test) */
    SDL_CreateDirectory(root);
    snprintf(p, sizeof(p), "%s/mods", root);
    SDL_setenv_unsafe("RECVX_MODS", p, 1);
    save_dir("save");

    /* a run and its save, then another GENERATE by the same and by a later version: the save still plays its own run */
    generate(1);
    save(1, 1);
    save(2, 0);
    generate(2);
    CHECK(there(1) && there(2) && plays(1));
    version = "0.8.1";
    generate(3);
    CHECK(there(1) && there(3));
    CHECK(!there(2));   /* (no save named it) */
    CHECK(plays(1) && !strcmp(pack_ini()->generator, "0.6.3"));

    /* the kept run is checked as the current one: a lost room file and it is not played */
    run_dir(p, sizeof(p), 1);
    snprintf(q, sizeof(q), "%s/RM_0000.RDX", p);
    write_file(q, "", 0);
    CHECK(!plays(1) && !brn_playing());
    write_file(q, "a room", 6);
    CHECK(plays(1));

    /* its last save gone: it goes at the next GENERATE, and a save of it could not play (its run code is still known) */
    unsave(1);
    generate(4);
    CHECK(!there(1) && !there(3) && there(4));
    CHECK(!plays(1) && brn_runs_find(1, (unsigned)id_of(1), code, sizeof(code)) && !strcmp(code, "1:0.6.3:x"));

    /* a save that cannot be read may need any of them: nothing is deleted, until it is gone */
    saves_dir(p, sizeof(p));
    snprintf(q, sizeof(q), "%s/007_broken.sav", p);
    write_file(q, "RECVXSAV", 8);
    generate(5);
    CHECK(there(4) && there(5));
    SDL_RemovePath(q);
    generate(6);
    CHECK(!there(4) && !there(5) && there(6));

    /* the memory cards' saves count in either save system; an empty slot (all zero) is no damaged save */
    snprintf(p, sizeof(p), "%s/card1/BASLUS-20184", g_config.save_dir);
    SDL_CreateDirectory(p);
    snprintf(q, sizeof(q), "%s/SAVEDATA-03", p);
    write_file(q, zero, sizeof(zero));
    generate(7);
    CHECK(!there(6) && there(7));
    save_bytes(d, 7);
    write_file(q, d, sizeof(d));
    generate(8);
    CHECK(there(7) && there(8) && plays(7));
    d[100] ^= 1;   /* (its sum is wrong now) */
    write_file(q, d, sizeof(d));
    generate(9);
    CHECK(there(7) && there(8) && there(9));
    native = 0;   /* Memory Card mode and no card folder: the saves are elsewhere */
    SDL_RemovePath(q);
    generate(10);
    CHECK(there(8) && there(9) && there(10));
    native = 1;
    generate(11);
    CHECK(!there(7) && !there(8) && !there(9) && !there(10) && there(11));

    /* two save folders with one mods folder: neither deletes a run the other made, nor one both played */
    save_dir("other");
    generate(12);
    CHECK(there(11) && there(12));
    save(1, 11);
    CHECK(plays(11));
    save_dir("save");
    generate(12);   /* (there already: BRN_EXISTS) */
    generate(13);
    CHECK(there(11) && there(12) && there(13));

    printf("%s (%d failed)\n", bad ? "FAIL" : "ok", bad);
    return bad != 0;
}
