/* Recommended graphics settings (pc/src/host/recommend.c) and the in-game benchmark's host side (pc/glue/bench_glue.c):
   docs/USER_GUIDE.md "Benchmark and recommended settings", docs/DEV_TOOLS.md "In-game benchmark".

   Fresh installs only: config_load hands every recvx.ini line to rec_ini_line; rec_mask_of then says which of the
   touched keys (RK_*) the detection may set: all of them without a file, none in a file the game wrote (it carries
   window_w, fixed_cam_version, coop_player_id or defaults_version: an existing install keeps exactly what it had, every
   Auto included), and in a partial file someone else wrote first (RecompLauncher's settings page) only the keys it
   leaves out: a key it wrote is the player's choice. The game writes defaults_version = 1 with every save, so the
   detection never runs a second time on its own. */
#ifndef RECVX_RECOMMEND_H
#define RECVX_RECOMMEND_H
#ifdef __cplusplus
extern "C" {
#endif

/* (not Banding Reduction, `dithering`: off until the player turns it on) */
enum { RK_AA = 1, RK_RATE = 2, RK_ADAPT = 4, RK_DYNRES = 8, RK_HD = 16, RK_N = 5, RK_ALL = 31 };
extern const char* const rec_keys[RK_N];      /* the recvx.ini keys of RK_* bit i */
enum { REC_SEEN_OURS = 1 << 16 };              /* rec_ini_line: a key only the game writes */
void rec_ini_line(const char* line, unsigned* seen);   /* one recvx.ini line: its touched key or game-only key into *seen */
int  rec_mask_of(int have_file, unsigned seen);        /* the RK_* bits the detection may set */
extern int g_rec_mask;                                  /* config_load: rec_mask_of of this start's file (0 from then on) */

typedef struct RecVals { int aa, rate, adapt, dyn_res, hd; } RecVals;   /* the touched keys' values */
typedef struct RecInput {
    double probe;       /* gs_gpu_probe: GPU ms per million pixels of the test pass; <= 0 unknown */
    int scale;          /* Internal Resolution Auto's scale on the display (fullscreen) */
    double hz;          /* the display's refresh */
    int fps_cap;        /* Frame Rate Limit in images a second, 0 none */
    int interp;         /* Smoother Motion on */
    int deband;         /* Banding Reduction is Deband: the player's choice, its cost counted */
} RecInput;
/* the recommendation for this GPU and display (pure): *out from cur (the values as they are) */
void rec_decide(const RecInput* in, const RecVals* cur, RecVals* out, char* why, int n);
/* estimated share of the GPU at 30 game frames a second (1.0 = all of it): k = probe / the reference GPU's probe */
double rec_load(double k, int scale, int aa, int deband, int interp, int rate, double hz, int fps_cap);
void rec_get(RecVals* v);                   /* g_config's values */
int  rec_set(int mask, const RecVals* v);   /* the keys in mask set; how many changed */
int* rec_var(int i);                        /* RK_* bit i's variable (its settings row: settings_of) */

/* render thread (the main thread) */
void recommend_first_start(void);   /* host.c after gs_renderer_init: a fresh install's detection (g_rec_mask) */
void recommend_poll(void);          /* render.c each loop: a probe or the system lines the game thread asked for */
/* any thread: ask the render thread for a probe; rec_probe_ready: 1 done, *in the probe (-1: failed) with the display and
   settings as they were (rec_input_now, render thread) */
void rec_probe_request(void);
int  rec_probe_ready(RecInput* in);
void rec_input_now(RecInput* in, double probe);
double gs_gpu_probe(void);          /* render thread: GPU ms per million pixels of the test pass, -1 failed */
/* the system lines of a report (version, OS, CPU, GPU, display), filled by the render thread on request */
void rec_sysinfo_request(void);
const char* rec_sysinfo(void);      /* NULL until filled */
void rec_exit_request(void);        /* test aid RECVX_BENCH=2: the render thread exits (not the game thread: GL in use) */

/* the benchmark's files (gpu_probe.c; SDL, which the game-side glue cannot include): <data folder>/benchmark made, its
   path, the time as 20251213-104500 and 2025-12-13 10:45; the clipboard and the folder's window (main thread, later) */
void rec_report_folder(char* folder, int n, char* stamp, int sn, char* when, int wn);
void rec_clipboard(const char* text);   /* text: kept until it ran */
void rec_open_folder(const char* folder);

extern int g_bench_hold;            /* the benchmark runs (bench_glue.c): the pad's buttons are its cancel only (pad.c), and
                                       recvx.ini is not written (config.c: its third person and profiler are temporary) */
extern int g_bench_buttons;         /* pad.c: the buttons held in the last pad report while g_bench_hold */
extern int g_bench_save_skipped;    /* config.c: a save came while g_bench_hold (written once the settings are back) */

#ifdef __cplusplus
}
#endif
#endif
