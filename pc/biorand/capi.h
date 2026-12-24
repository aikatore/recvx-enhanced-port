/* Native BioRand's generator (docs/BIORAND_INGAME.md "Native BioRand"): the module recvx_biorand's C interface
   (librecvx_biorand.so; recvx_biorand.dll on Windows). The game loads the module at runtime (SDL_LoadObject, host/brn.c)
   only while it generates, so its code and data are never in the i686 image's address window; the standalone tool
   recvx-biorand (tool/main.cpp) links the same code. Plain C, fixed-size types; no C++ exception ever leaves it.
   A run is seed + canonical configuration + generator version; its id (brn_run_id) names its folder. */
#ifndef BRN_CAPI_H
#define BRN_CAPI_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(BRN_BUILDING_MODULE)
#define BRN_EXPORT __declspec(dllexport)
#elif defined(BRN_BUILDING_MODULE)
#define BRN_EXPORT __attribute__((visibility("default")))
#else
#define BRN_EXPORT
#endif

#define BRN_API_VERSION 2   /* the game refuses a module of another version (a stale file next to a new game) */
/* the generator's version (brn_generator_version): bumped by hand whenever any decision or file of a run can change (it
   is part of the run id). Here, so the game knows it without loading the module (a run code, brn_menu.c) */
#define BRN_GENERATOR_VERSION "0.8.1"

/* the stages, in order (BrnProgress.stage) */
enum { BRN_ST_START, BRN_ST_DISC, BRN_ST_INVENTORY, BRN_ST_DOORS, BRN_ST_LOCKS, BRN_ST_KEYS, BRN_ST_ITEMS, BRN_ST_SEEDS,
       BRN_ST_WRITE, BRN_ST_COUNT };
/* brn_generate's results */
enum { BRN_OK = 0, BRN_EXISTS = 1, BRN_ERR_CONFIG = -1, BRN_ERR_DISC = -2, BRN_ERR_GEN = -3, BRN_ERR_WRITE = -4,
       BRN_CANCELLED = -5 };

/* written by the generating thread, read by any other (__atomic loads); msg once done is set */
typedef struct BrnProgress {
    int stage;          /* BRN_ST_* now running */
    int done;           /* 1: finished; result and msg are final */
    int result;         /* BRN_OK, ... */
    char msg[1280];     /* the reason of a failure (English, one line), or the run's folder (a long mods path too) */
} BrnProgress;

/* a file of the game's disc (ISO 9660 path, e.g. "SLUS_201.84"): buf NULL gives its size, -1 when it is missing;
   else n bytes at off into buf: n, or -1 on a read error. Called from the generating thread or one
   of its workers, one call at a time. */
typedef int64_t (*BrnRead)(void* ctx, const char* name, int64_t off, void* buf, int64_t n);

typedef int (*BrnApiVersionFn)(void);
typedef const char* (*BrnGeneratorVersionFn)(void);
typedef int (*BrnConfigNormalizeFn)(const char* json, char* out, int cap);
typedef uint64_t (*BrnRunIdFn)(uint32_t seed, const char* canonical);
typedef int (*BrnDecisionsFn)(uint32_t seed, const char* config, char* out, int cap);
typedef int (*BrnGenerateFn)(uint32_t seed, const char* config, BrnRead rd, void* ctx, const char* runs_dir, BrnProgress* p,
                             const volatile int* cancel);
typedef int (*BrnPruneFn)(const char* runs_dir, int keep, const char* keep_ids);

BRN_EXPORT int brn_api_version(void);
BRN_EXPORT const char* brn_generator_version(void);   /* BRN_GENERATOR_VERSION */
/* a configuration object (JSON, a user's file may have comments) as its canonical text: every option, keys sorted,
   defaults filled in, values clamped and snapped (brn_config.h). Its length, or -1 (not JSON, or cap too small) */
BRN_EXPORT int brn_config_normalize(const char* json, char* out, int cap);
/* the run's identity: a 64-bit hash of "cvx-native", the generator version, the seed and the canonical config */
BRN_EXPORT uint64_t brn_run_id(uint32_t seed, const char* canonical);
/* run.json of seed + config without a disc (the golden test; what brn_generate writes as run.json): its length, or -1 */
BRN_EXPORT int brn_decisions(uint32_t seed, const char* config, char* out, int cap);
/* Generates the run into runs_dir/<id>/ (mod.ini, run.json, generation.log, spoiler.txt, hints.html, the changed room files) through
   runs_dir/.tmp-<id>/, renamed into place when complete. Blocking: run it on a thread of its own. BRN_EXISTS: the folder
   is there with this run's mod.ini already (nothing done). A failure keeps generation.log in runs_dir/failed-<id>/ (the
   newest failure only); a cancel leaves nothing. p (may be NULL) is filled as it goes; msg: the folder on success. */
BRN_EXPORT int brn_generate(uint32_t seed, const char* config, BrnRead rd, void* ctx, const char* runs_dir, BrnProgress* p,
                            const volatile int* cancel);
/* deletes generated runs beyond the newest `keep` (by mod.ini's time), each file of a run on its own, and leftover
   .tmp-* folders. keep_ids: runs never deleted, their 16-digit folder names with a space between; the first counts as one
   of the `keep`, the others come on top. The number deleted. */
BRN_EXPORT int brn_prune_runs(const char* runs_dir, int keep, const char* keep_ids);

#ifdef __cplusplus
}
#endif
#endif
