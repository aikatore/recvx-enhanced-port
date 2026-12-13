/*
 * Lightweight frame profiler: categories form a stack, the innermost one is charged
 * (VU1 kicks GS work, GS work inside VU1 counts as GS). Whatever is not inside a pushed
 * category is game logic (the EE code of the decomp plus its platform layer).
 */
#include "prof.h"
#include "fileio.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <time.h>

const char* const prof_names[PROF_ALL] = { "logic", "vu0", "vu1", "gif", "queue", "wait",
                                           "r_exec", "r_interp", "r_present", "r_idle",
                                           "scene", "enemy", "player", "effect", "objitm", "camera", "cutchk", "light",
                                           "event", "d_enemy", "d_eneobj", "d_effect", "d_objitm", "d_water" };
float gs_prof_stat[GSP_N];

#define DEPTH 16
#define HISTORY 512
static __thread int stack[DEPTH], sp, base;
static __thread uint64_t last_ns;
static uint64_t acc[PROF_ALL], frame_start;   /* categories belong to one thread each; the game thread
                                                   takes the render thread's too (atomic) */
static ProfFrame hist[HISTORY];
static unsigned hist_n;
static FILE* csv;
static uint64_t frame_no;

/* RECVX_CPUTIME=1 (test aid, POSIX): each thread's own CPU time charged to the categories like the
   wall time, one more CSV column per category (<name>_cpu_ms): not inflated by other processes
   taking the core, nor by waits in the GL driver */
static int cpu_on = -1;
static __thread uint64_t last_cpu;
static uint64_t acc_cpu[PROF_ALL];
static uint64_t thread_cpu_ns(void)
{
#ifdef CLOCK_THREAD_CPUTIME_ID
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
#else
    return 0;
#endif
}

static void charge(void)
{
    uint64_t now = SDL_GetTicksNS();
    int c = sp ? stack[sp - 1] : base;
    if (last_ns) __atomic_fetch_add(&acc[c], now - last_ns, __ATOMIC_RELAXED);
    if (cpu_on > 0) {
        uint64_t t = thread_cpu_ns();
        if (last_ns) __atomic_fetch_add(&acc_cpu[c], t - last_cpu, __ATOMIC_RELAXED);
        last_cpu = t;
    }
    last_ns = now;
}

int prof_enabled;
int g_perf_graph;
void (*prof_tap)(const ProfFrame* f);

void prof_thread(int base_cat) { base = base_cat; last_ns = 0; }

/* the stack is kept while measuring is off too: switching it on between a push and its pop
   left the stack skewed */
void prof_push(int cat)
{
    if (prof_enabled) charge(); else last_ns = 0;
    if (sp < DEPTH) stack[sp++] = cat;
}

void prof_pop(void)
{
    if (prof_enabled) charge(); else last_ns = 0;
    if (sp) sp--;
}

void prof_open_csv(const char* path)
{
    csv = pc_fopen(path, "w");
    prof_enabled = 1;
    if (!csv) { fprintf(stderr, "profile: cannot write %s\n", path); return; }
    char g[512];
    fprintf(csv, "frame,total_ms");
    for (int i = 0; i < PROF_COUNT; i++) fprintf(csv, ",%s_ms", prof_names[i]);
    cpu_on = SDL_getenv("RECVX_CPUTIME") && SDL_atoi(SDL_getenv("RECVX_CPUTIME"));
    if (cpu_on) for (int i = 0; i < PROF_COUNT; i++) fprintf(csv, ",%s_cpu_ms", prof_names[i]);
    /* (appended: older readers keep their columns) */
    for (int i = PROF_COUNT; i < PROF_ALL; i++) fprintf(csv, ",%s_ms", prof_names[i]);
    prof_game_columns(g, sizeof(g), 1);
    fprintf(csv, ",r_draws,r_sprites,r_prims,r_tris,r_cpu_ms,gpu_ms,texup,texup_mb,gpu_img_ms,images%s\n", g);
}

void prof_frame_end(void)
{
    ProfFrame f;
    uint64_t now;
    if (!prof_enabled) { frame_start = 0; return; }
    charge();
    now = last_ns;
    if (!frame_start) frame_start = now;
    f.total = (float)((now - frame_start) / 1e6);
    float sub[PROF_ALL - PROF_COUNT];
    for (int i = 0; i < PROF_COUNT; i++) f.ms[i] = (float)(__atomic_exchange_n(&acc[i], 0, __ATOMIC_RELAXED) / 1e6);
    float sub_sum = 0;   /* the game's steps count as logic in the overlay; the CSV's logic column is what they leave */
    for (int i = PROF_COUNT; i < PROF_ALL; i++) sub_sum += sub[i - PROF_COUNT] = (float)(__atomic_exchange_n(&acc[i], 0, __ATOMIC_RELAXED) / 1e6);
    f.ms[PROF_LOGIC] += sub_sum;
    frame_start = now;
    hist[hist_n++ % HISTORY] = f;
    if (prof_tap) prof_tap(&f);   /* (before the CSV line resets the image count) */
    if (csv) {
        fprintf(csv, "%llu,%.3f", (unsigned long long)frame_no, f.total);
        for (int i = 0; i < PROF_COUNT; i++) fprintf(csv, ",%.3f", f.ms[i] - (i == PROF_LOGIC ? sub_sum : 0));
        char g[512];
        if (cpu_on > 0) for (int i = 0; i < PROF_COUNT; i++) fprintf(csv, ",%.3f", __atomic_exchange_n(&acc_cpu[i], 0, __ATOMIC_RELAXED) / 1e6);
        for (int i = PROF_COUNT; i < PROF_ALL; i++) fprintf(csv, ",%.3f", sub[i - PROF_COUNT]);
        for (int i = 0; i < GSP_N; i++) fprintf(csv, i < GSP_CPU_MS || i == GSP_TEXUP || i == GSP_IMAGES ? ",%.0f" : ",%.3f", gs_prof_stat[i]);
        gs_prof_stat[GSP_IMAGES] = 0;
        prof_game_columns(g, sizeof(g), 0);
        fprintf(csv, "%s\n", g);
        if (frame_no % 60 == 0) fflush(csv);
    }
    frame_no++;
}

int prof_history(ProfFrame* out, int n)
{
    int have = hist_n < HISTORY ? (int)hist_n : HISTORY;
    if (n > have) n = have;
    for (int i = 0; i < n; i++) out[i] = hist[(hist_n - n + i) % HISTORY];
    return n;
}
