/* Native BioRand: the module, the generating thread, the run a game plays (brn.h). */
#include "../ps2_platform.h"
#include "brn.h"
#include "modpack.h"
#include "biorand.h"
#include "actors.h"
#include "catalog.h"
#include "fileio.h"
#include "savestore.h"
#include "../import/chd.h"
#include "../../biorand/capi.h"
#include "../../biorand/core/brn_config.h"
#include <SDL3/SDL.h>
#ifdef __ANDROID__
#include <malloc.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
int save_native(void);   /* lobby.h */
void voices_cache_path(char* p, size_t n, const char* name);   /* teleport.c: <save_dir>/name */

#if defined(_WIN32)
#define MODULE "recvx_biorand.dll"
#elif defined(__APPLE__)
#define MODULE "librecvx_biorand.dylib"
#else
#define MODULE "librecvx_biorand.so"
#endif

static struct Job {   /* on the heap (made at the first GENERATE): no room taken in the i686 image's window */
    SDL_SharedObject* so;
    BrnGenerateFn generate;
    BrnPruneFn prune;
    SDL_Thread* thread;
    int state;                 /* BRN_* */
    int finished;              /* the thread is done (atomic) */
    int cancel;                /* (atomic; the module polls it) */
    int result;
    unsigned seed;
    char config[BRN_CFG_MAX];
    char runs[1100];
    char msg[1400];
    BrnProgress p;
} *job;
#define g (*job)
static int playing;

static const char* mods_dir(void) { return SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods"; }

/* the module next to the program (Android: in the APK's library folder, found by its name) */
static int load(void)
{
#ifdef RECVX_IOS   /* linked in: an app there has no loose library beside it, and each more is one more thing to sign */
    g.generate = brn_generate;
    g.prune = brn_prune_runs;
    return 1;
#else
    char path[1200];
    BrnApiVersionFn ver;
    BrnGeneratorVersionFn gen;
#ifdef __ANDROID__
    snprintf(path, sizeof(path), "%s", MODULE);
#elif defined(__APPLE__)   /* (SDL_GetBasePath is an app bundle's Resources folder) */
    snprintf(path, sizeof(path), "@executable_path/%s", MODULE);
#else
    snprintf(path, sizeof(path), "%s%s", SDL_GetBasePath() ? SDL_GetBasePath() : "", MODULE);
#endif
    if (!(g.so = SDL_LoadObject(path))) {   /* (the player sees the file's name; the log has the why) */
        host_log("biorand: %s: %s\n", path, SDL_GetError());
        snprintf(g.msg, sizeof(g.msg), "%s", MODULE);
        return 0;
    }
    ver = (BrnApiVersionFn)SDL_LoadFunction(g.so, "brn_api_version");
    gen = (BrnGeneratorVersionFn)SDL_LoadFunction(g.so, "brn_generator_version");
    g.generate = (BrnGenerateFn)SDL_LoadFunction(g.so, "brn_generate");
    g.prune = (BrnPruneFn)SDL_LoadFunction(g.so, "brn_prune_runs");
    if (!ver || !g.generate || !g.prune || ver() != BRN_API_VERSION) {
        snprintf(g.msg, sizeof(g.msg), "%s: version %d, this game needs %d", MODULE, ver ? ver() : -1, BRN_API_VERSION);
    } else if (!gen || strcmp(gen(), BRN_GENERATOR_VERSION)) {   /* (its runs are not the ones our run codes and saves name) */
        snprintf(g.msg, sizeof(g.msg), "%s: generator %s, this game needs %s", MODULE, gen ? gen() : "?", BRN_GENERATOR_VERSION);
    } else return 1;
    SDL_UnloadObject(g.so);
    g.so = NULL;
    return 0;
#endif
}

/* capi.h BrnRead over the disc image the game plays (its own handle on this thread: an ISO or a CHD) */
static int64_t SDLCALL disc_read(void* ctx, const char* name, int64_t off, void* buf, int64_t n)
{
    return pc_disc_file((FILE*)ctx, name, off, buf, n);
}

/* ---------------------------------------------------------------- which runs stay (the generating thread)
   The runs a GENERATE must not delete, for brn_prune_runs: the new one (id) and every one a save may need. Whether this
   version could make a run again is not asked: it can today and cannot after the next update, and by then the run would be
   gone. So a run goes only when no save in this save folder names it, every save there could be read, this folder's runs.ini
   lists it (else another save folder or a copied mods folder brought it: its saves are not ours to see) and no other save
   folder played it too (KEEP_MARK). NULL: delete nothing. */
#define KEEP_MARK "keep.txt"
static char* runs_read(char* path, size_t n);
static int runs_listed(const char* t, const char* id)   /* runs.ini's text has a line of the run id (16 digits) */
{
    for (const char* p = t; (p = strstr(p, id)); p++)
        if ((p == t || p[-1] == '\n') && !strncmp(p + 16, " = ", 3)) return 1;
    return 0;
}
typedef struct Keep { char** l; int n; unsigned char* on; } Keep;   /* the run folders, those a save names */
static void keep_save(void* ud, const unsigned char* save)
{
    Keep* k = ud;
    uint32_t w;
    memcpy(&w, save + BRN_SAVE_OFS, 4);
    if ((w & 0xFF000000u) != BRN_SAVE_TAG) return;
    for (int i = 0; i < k->n; i++)
        if (BRN_SHORT(strtoull(k->l[i], NULL, 16)) == BRN_SHORT(w)) k->on[i] = 1;
}
static char* keep_list(const char* id)
{
    Keep k = { 0 };
    char path[1200], *t = runs_read(path, sizeof(path)), *out = NULL;
    int sure, kept = 0;
    size_t len;
    k.l = SDL_GlobDirectory(g.runs, "????????????????", 0, &k.n);
    k.on = k.l ? calloc(1, k.n + 1) : NULL;
    if (t && k.on && (out = malloc(17 * (k.n + 2)))) {
        voices_cache_path(path, sizeof(path), save_native() ? "saves" : "card0");   /* (the game makes it at its start: missing now, the saves are elsewhere) */
        sure = SDL_GetPathInfo(path, NULL);
        if (!savestore_each(g_config.save_dir, keep_save, &k)) sure = 0;
        len = (size_t)sprintf(out, "%.16s", id);
        for (int i = 0; i < k.n; i++) {
            if (strlen(k.l[i]) != 16 || !strcmp(k.l[i], id)) continue;
            snprintf(path, sizeof(path), "%s/%s/" KEEP_MARK, g.runs, k.l[i]);
            if (sure && !k.on[i] && runs_listed(t, k.l[i]) && !SDL_GetPathInfo(path, NULL)) continue;
            len += (size_t)sprintf(out + len, " %s", k.l[i]);
            kept++;
        }
        if (kept) host_log("biorand: %d older run%s kept: %s\n", kept, kept == 1 ? "" : "s", sure ? "a save here or another save folder may need it" : "not every save could be read");
    }
    SDL_free(k.l);
    free(k.on);
    free(t);
    return out;
}

static int SDLCALL run(void* ud)
{
    char err[160] = "", id[24];
    const char* iso = cdvd_path() && cdvd_path()[0] ? cdvd_path() : g_config.iso_path;
    FILE* f = pc_disc_open(iso, err, sizeof(err));
    (void)ud;
    if (!f) host_log("biorand: generator: the disc image %s: %s\n", iso, err);
    g.result = g.generate(g.seed, g.config, disc_read, f, g.runs, &g.p, &g.cancel);
    pc_disc_close(f);
    if ((g.result == BRN_OK || g.result == BRN_EXISTS) && !__atomic_load_n(&g.cancel, __ATOMIC_ACQUIRE)) {   /* (cancelled too late: the run played now stays) */
        const char* s = strrchr(g.p.msg, '/');
        snprintf(id, sizeof(id), "%s", s ? s + 1 : "");
        char* keep = keep_list(id);
        int n = keep ? g.prune(g.runs, BRN_KEEP_RUNS, keep) : 0;
        free(keep);
        if (n) host_log("biorand: %d older run%s deleted\n", n, n == 1 ? "" : "s");
    }
    __atomic_store_n(&g.finished, 1, __ATOMIC_RELEASE);
    return 0;
}

int brn_gen_start(unsigned seed, const char* config)
{
    if (!job && !(job = SDL_calloc(1, sizeof(*job)))) return 0;
    /* one left running when its screen closed: cancelled, it ends within a room file (about 0.1 s) */
    while (brn_gen_poll(NULL, NULL, 0) == BRN_BUSY && __atomic_load_n(&g.cancel, __ATOMIC_ACQUIRE)) SDL_Delay(5);
    if (g.state == BRN_BUSY) { snprintf(g.msg, sizeof(g.msg), "still busy"); return 0; }
    memset(&g.p, 0, sizeof(g.p));
    g.msg[0] = 0;
    g.state = BRN_IDLE;
    if (!g.so && !load()) {
        host_log("biorand: generator not loaded: %s\n", g.msg);
        g.state = BRN_FAILED;
        return 0;
    }
    g.seed = seed;
    snprintf(g.config, sizeof(g.config), "%s", config);
    snprintf(g.runs, sizeof(g.runs), "%s/biorand-runs", mods_dir());
    g.finished = g.cancel = 0;
    g.result = BRN_ERR_GEN;
    if (!(g.thread = SDL_CreateThread(run, "biorand", NULL))) {
        snprintf(g.msg, sizeof(g.msg), "no thread: %s", SDL_GetError());
        SDL_UnloadObject(g.so);
        g.so = NULL;
        g.state = BRN_FAILED;
        return 0;
    }
    g.state = BRN_BUSY;
    host_log("biorand: generating seed %u into %s\n", seed, g.runs);
    return 1;
}

int brn_gen_poll(int* stage, char* msg, int n)
{
    if (!job) { if (msg && n > 0) msg[0] = 0; if (stage) *stage = 0; return BRN_IDLE; }
    if (g.state == BRN_BUSY && __atomic_load_n(&g.finished, __ATOMIC_ACQUIRE)) {
        SDL_WaitThread(g.thread, NULL);   /* (it has returned or is about to: then the module can go) */
        g.thread = NULL;
        SDL_UnloadObject(g.so);
        g.so = NULL;
#ifdef M_PURGE_ALL   /* Android's allocator keeps what the generator freed (~370 MB on the tablet): give it back */
        mallopt(M_PURGE_ALL, 0);
#elif defined(M_PURGE)
        mallopt(M_PURGE, 0);
#endif
        g.state = g.result == BRN_OK || g.result == BRN_EXISTS ? BRN_DONE : g.result == BRN_CANCELLED ? BRN_STOPPED : BRN_FAILED;
        snprintf(g.msg, sizeof(g.msg), "%s", g.p.msg);
        if (g.state == BRN_FAILED) {   /* (the module keeps the newest failure's log) */
            char** l;
            int n = 0;
            if ((l = SDL_GlobDirectory(g.runs, "failed-*", 0, &n)) && n > 0)
                snprintf(g.msg + strlen(g.msg), sizeof(g.msg) - strlen(g.msg), " (%s/%s/generation.log)", g.runs, l[0]);
            SDL_free(l);
        }
        host_log("biorand: generation %s: %s\n", g.state == BRN_DONE ? (g.result == BRN_EXISTS ? "already there" : "done") : g.state == BRN_STOPPED ? "cancelled" : "failed", g.msg);
    }
    if (stage) *stage = g.state == BRN_BUSY ? __atomic_load_n(&g.p.stage, __ATOMIC_ACQUIRE) : 0;
    if (msg) snprintf(msg, n, "%s", g.msg);
    return g.state;
}

void brn_gen_cancel(void) { if (job) __atomic_store_n(&g.cancel, 1, __ATOMIC_RELEASE); }
int brn_quit(void) { brn_gen_cancel(); return job && g.state == BRN_BUSY && !__atomic_load_n(&g.finished, __ATOMIC_ACQUIRE); }

void brn_game(int on)
{
    if (playing != !!on) host_log("biorand: this game %s a native BioRand run\n", on ? "plays" : "does not play");
    __atomic_store_n(&playing, !!on, __ATOMIC_RELEASE);
}
int brn_playing(void) { return __atomic_load_n(&playing, __ATOMIC_ACQUIRE); }

void brn_play(const char* dir)
{
    pack_select(dir, NULL, brn_playing);
    brn_game(1);
}

unsigned brn_seed(int what, unsigned fallback)
{
    return brn_playing() && pack_ini()->have_seed >> what & 1 ? pack_ini()->seed_of[what] : fallback;
}
int brn_opt(int what, int fallback) { return brn_playing() && pack_ini()->opt[what] >= 0 ? pack_ini()->opt[what] : fallback; }

unsigned brn_looks_key(void)
{
    const ModIni* m = pack_ini();
    const unsigned char* b = (const unsigned char*)&m->looks;
    unsigned h = 2166136261u ^ (unsigned)m->looks_each;
    if (!brn_playing() || !brn_looks_any(&m->looks)) return 0;
    for (size_t i = 0; i < sizeof(m->looks); i++) h = (h ^ b[i]) * 16777619u;
    return h ? h : 1;
}
int brn_look_own(int c) { return brn_playing() && (c == 0 || c == 1) && pack_ini()->look[BRN_ROLE_CLAIRE + c]; }
static int look_chr(int n, int r)   /* role r's model number n as brn_look says it */
{
    static unsigned char said[BRN_LOOK_MODELS / 8];
    const CatalogModel* md;
    int chr;
    if (n == BRN_DRAW_DEFAULT) return -1;
    if (n == BRN_DRAW_ORIGINAL || !(md = catalog_by_num(n))) return 0;
    if ((chr = catalog_chr(md)) >= 0) return chr;
    if (!(said[n / 8] >> n % 8 & 1)) {
        said[n / 8] |= (unsigned char)(1u << n % 8);
        host_log("biorand: %s's look %s is not imported here: the original\n", brn_role_name[r], md->id);
    }
    return 0;
}
int brn_look(int c, int room)
{
    static short num[BRN_ROLES];   /* the last room's draw ("New Each Scene"), and of what */
    static unsigned key;
    static int at = -1;
    const ModIni* m = pack_ini();
    int r = BRN_ROLE_CLAIRE + c, n;
    if (!brn_playing() || c < 0 || r >= BRN_PERSONS) return -1;
    if (r <= BRN_ROLE_CHRIS) n = m->look[r] ? m->look[r] : m->look[BRN_ROLE_PLAYER];
    else if (!m->looks_each || room < 0 || m->looks.role[r].num != BRN_DRAW_POOL) n = m->look[r];
    else {
        unsigned k = brn_looks_key();
        if (k != key || room != at) { brn_looks_draw(&m->looks, (unsigned)room + 1, num); key = k; at = room; }
        n = num[r];
    }
    return look_chr(n, r);
}
int brn_enemy_looks(int c)
{
    if (brn_opt(RUN_MONSTERS, -1) < 0 || c < 0 || c >= BRN_ROLES - BRN_ROLE_ENEMY) return -1;
    return pack_ini()->looks.role[BRN_ROLE_ENEMY + c].num != BRN_DRAW_DEFAULT;
}
int brn_enemy_look(int c, unsigned room, unsigned slot)
{
    return brn_enemy_looks(c) > 0 ? look_chr(brn_looks_enemy(&pack_ini()->looks, BRN_ROLE_ENEMY + c, room, slot), BRN_ROLE_ENEMY + c) : -1;
}

void brn_stop(void) { if (brn_playing()) { brn_game(0); biorand_scan(); } }

/* the run's room files are all there and whole (mod.ini's rooms_size; 0: a run made before it). One that lost some would
   play the disc's rooms in their place: doors and keys of the original game, no way through */
static int rooms_whole(const char* dir)
{
    uint64_t sum = 0;
    char path[1300];
    int n = 0;
    char** l = SDL_GlobDirectory(dir, "*.RDX", 0, &n);
    SDL_PathInfo pi;
    for (int i = 0; l && i < n; i++) {
        snprintf(path, sizeof(path), "%s/%s", dir, l[i]);
        if (SDL_GetPathInfo(path, &pi)) sum += pi.size;
    }
    SDL_free(l);
    if (!pack_ini()->rooms_size || sum == pack_ini()->rooms_size) return 1;
    host_log("biorand: %s: room files missing or damaged (%llu of %llu bytes): the run has to be made again\n", dir, (unsigned long long)sum, (unsigned long long)pack_ini()->rooms_size);
    return 0;
}

/* the run in dir, played here now, is another save folder's: neither one's GENERATE sees all the saves that need it (keep_list) */
static int runs_fill(FILE* f, void* ud) { return fputs((const char*)ud, f) < 0 ? -1 : 0; }
static void keep_mark(const char* dir)
{
    static char why[] = "Played from more than one save folder: the game never deletes this run. Delete its folder when no save needs it.\n";
    char path[1300];
    snprintf(path, sizeof(path), "%s/" KEEP_MARK, dir);
    if (!SDL_GetPathInfo(path, NULL) && pc_save_file(path, "wb", runs_fill, why)) host_log("biorand: cannot write %s\n", path);
}

int brn_play_named(unsigned seed, unsigned id)
{
    char dir[1100], path[1200];
    int n = 0, ok = 0;
    char** l;
    snprintf(dir, sizeof(dir), "%s/biorand-runs", mods_dir());
    l = SDL_GlobDirectory(dir, "????????????????", 0, &n);   /* (the folder's name is the id) */
    for (int i = 0; l && i < n && !ok; i++) {
        if (strlen(l[i]) != 16 || BRN_SHORT(strtoull(l[i], NULL, 16)) != BRN_SHORT(id)) continue;
        snprintf(path, sizeof(path), "%s/%s", dir, l[i]);
        brn_play(path);
        ok = pack_ini()->run && pack_ini()->seed == seed && BRN_SHORT(pack_ini()->id) == BRN_SHORT(id) && rooms_whole(path);
        if (ok) {
            char ini[1100], *t = runs_read(ini, sizeof(ini));
            if (t && !runs_listed(t, l[i])) keep_mark(path);
            free(t);
        }
    }
    SDL_free(l);
    if (!ok) brn_stop();   /* (a folder of that name, not that run) */
    return ok;
}

/* ---------------------------------------------------------------- runs.ini */
#define RUNS_MAX (256 * 1024)   /* (thousands of runs, or 64 with the longest codes; past it the oldest lines go) */
static char* runs_read(char* path, size_t n)   /* its text (""), to free; path: the file's */
{
    char* t = calloc(1, RUNS_MAX + 1);
    FILE* f;
    voices_cache_path(path, n, "biorand/runs.ini");
    if (t && (f = pc_fopen(path, "rb"))) {
        size_t k = fread(t, 1, RUNS_MAX, f);
        t[k] = 0;
        fclose(f);
    }
    return t;
}

void brn_runs_note(const char* code)
{
    char path[1100], dir[1100], line[BRN_CODE_MAX + 32], *t, *out;
    size_t len = 0, n;
    if (!brn_playing() || !pack_ini()->run || !code[0] || !(t = runs_read(path, sizeof(path)))) return;
    n = (size_t)snprintf(line, sizeof(line), "%016llx = %s\n", (unsigned long long)pack_ini()->id, code);
    snprintf(dir, sizeof(dir), "%.16s", line);
    if (job && g.result == BRN_EXISTS && !runs_listed(t, dir)) {   /* (it was there, and not from here) */
        char made[1200];
        snprintf(made, sizeof(made), "%s/%s", g.runs, dir);
        keep_mark(made);
    }
    if ((out = malloc(RUNS_MAX + sizeof(line) + 1))) {
        for (char *p = t, *e; *p; p = e) {   /* the other runs' lines, then this one's */
            if (!(e = strchr(p, '\n'))) break;   /* (cut short) */
            if (strncmp(p, line, 16)) { memcpy(out + len, p, (size_t)(++e - p)); len += (size_t)(e - p); }
            else e++;
        }
        memcpy(out + len, line, n + 1);
        char* at = out;
        while (strlen(at) > RUNS_MAX) at = strchr(at, '\n') + 1;
        voices_cache_path(dir, sizeof(dir), "biorand");
        SDL_CreateDirectory(dir);
        if (pc_save_file(path, "wb", runs_fill, at)) host_log("biorand: cannot write %s\n", path);
        free(out);
    }
    free(t);
}

int brn_runs_find(unsigned seed, unsigned id, char* code, size_t n)
{
    char path[1100], *t = runs_read(path, sizeof(path)), *p, *e;
    int ok = 0;
    for (p = t; p && *p && !ok; p = e) {
        unsigned long long i = strtoull(p, &e, 16);
        char* eol = p + strcspn(p, "\r\n");
        if (e == p + 16 && !strncmp(e, " = ", 3) && BRN_SHORT(i) == BRN_SHORT(id) && strtoull(e + 3, NULL, 10) == seed && (size_t)(eol - e - 3) < n) {
            memcpy(code, e + 3, (size_t)(eol - e - 3));
            code[eol - e - 3] = 0;
            ok = 1;
        }
        e = eol + strspn(eol, "\r\n");
    }
    free(t);
    return ok;
}

int brn_export_hints(const char* code, char* path, size_t n)
{
    char from[1200], name[80], *t = runs_read(from, sizeof(from)), *cwd = SDL_GetCurrentDirectory();
    int ok = 0;
    for (char* p = t; p && *p && !ok; p += strcspn(p, "\n"), p += *p == '\n') {
        size_t k = strlen(code);
        if (strcspn(p, "\r\n") != 19 + k || strncmp(p + 16, " = ", 3) || strncmp(p + 19, code, k) || strspn(p, "0123456789abcdef") != 16) continue;
        snprintf(from, sizeof(from), "%s/biorand-runs/%.16s/hints.html", mods_dir(), p);
        snprintf(name, sizeof(name), "biorand-hints-%u.html", (unsigned)strtoul(code, NULL, 10));
        voices_cache_path(path, n, name);
        ok = SDL_CopyFile(from, path);
        if (!ok) host_log("biorand: %s not copied to %s (%s)\n", from, path, SDL_GetError());
    }
    if (ok && cwd && path[0] != '/' && path[0] != '\\' && !(path[0] && path[1] == ':')) {   /* (from the data folder, host.c home_dir) */
        snprintf(from, sizeof(from), "%s", path);
        snprintf(path, n, "%s%s", cwd, from);
    }
    if (ok) host_log("biorand: the hint sheet: %s\n", path);
    SDL_free(cwd);
    free(t);
    return ok;
}
