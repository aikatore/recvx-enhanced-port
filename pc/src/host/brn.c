/* Native BioRand: the module, the generating thread, the run a game plays (brn.h). */
#include "../ps2_platform.h"
#include "brn.h"
#include "modpack.h"
#include "../import/chd.h"
#include "../../biorand/capi.h"
#include "../../biorand/core/brn_config.h"
#include <SDL3/SDL.h>
#ifdef __ANDROID__
#include <malloc.h>
#endif
#include <stdio.h>
#include <string.h>

void host_log(const char* fmt, ...);

#if defined(_WIN32)
#define MODULE "recvx_biorand.dll"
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
    char path[1200];
    BrnApiVersionFn ver;
#ifdef __ANDROID__
    snprintf(path, sizeof(path), "%s", MODULE);
#else
    snprintf(path, sizeof(path), "%s%s", SDL_GetBasePath() ? SDL_GetBasePath() : "", MODULE);
#endif
    if (!(g.so = SDL_LoadObject(path))) {   /* (the player sees the file's name; the log has the why) */
        host_log("biorand: %s: %s\n", path, SDL_GetError());
        snprintf(g.msg, sizeof(g.msg), "%s", MODULE);
        return 0;
    }
    ver = (BrnApiVersionFn)SDL_LoadFunction(g.so, "brn_api_version");
    g.generate = (BrnGenerateFn)SDL_LoadFunction(g.so, "brn_generate");
    g.prune = (BrnPruneFn)SDL_LoadFunction(g.so, "brn_prune_runs");
    if (!ver || !g.generate || !g.prune || ver() != BRN_API_VERSION) {
        snprintf(g.msg, sizeof(g.msg), "%s: version %d, this game needs %d", MODULE, ver ? ver() : -1, BRN_API_VERSION);
        SDL_UnloadObject(g.so);
        g.so = NULL;
        return 0;
    }
    return 1;
}

/* capi.h BrnRead over the disc image the game plays (its own handle on this thread: an ISO or a CHD) */
static int64_t SDLCALL disc_read(void* ctx, const char* name, int64_t off, void* buf, int64_t n)
{
    return pc_disc_file((FILE*)ctx, name, off, buf, n);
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
    if (g.result == BRN_OK || g.result == BRN_EXISTS) {
        const char* s = strrchr(g.p.msg, '/');
        snprintf(id, sizeof(id), "%s", s ? s + 1 : "");
        int n = g.prune(g.runs, BRN_KEEP_RUNS, id);
        if (n) host_log("biorand: %d older run%s deleted\n", n, n == 1 ? "" : "s");
    }
    __atomic_store_n(&g.finished, 1, __ATOMIC_RELEASE);
    return 0;
}

int brn_gen_start(unsigned seed, const char* config)
{
    if (!job && !(job = SDL_calloc(1, sizeof(*job)))) return 0;
    if (g.state == BRN_BUSY) brn_gen_poll(NULL, NULL, 0);   /* (one left running when its screen closed) */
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
