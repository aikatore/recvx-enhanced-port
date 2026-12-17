/* The in-game benchmark and SETTINGS' "Recommended Settings" (docs/USER_GUIDE.md "Benchmark and recommended settings",
 * docs/DEV_TOOLS.md "In-game benchmark"). Both are rows of the settings table (settings.c bench_run, rec_open) that ask for
 * a screen at the title menu (lobby_glue.c pc_title_mouse, Adv_BioCvTitle mode 30 as the CHD question, chd_menu.c).
 *
 * The benchmark: B_ASK explains it (START, CANCEL); START begins a new game as the co-op hub's does (pc_lobby returns 2,
 * pc_quick_start -> bench_new_game puts it in the tour's first room: no opening movie, no BioRand, no co-op rules). Then
 * bench_frame (cheat_frame, each game frame) visits the tour: the performance catalogue's quick suite (pc/tools/perf_bench.py
 * SUITES['quick']): 10 rooms with their 3 largest fixed cameras (perf_bench's standing point of each, from the room's own
 * camera areas: 20 frames to settle, 55 measured), then 3 rooms over the shoulder (one point, 8 facings: 12 + 24). The
 * player is Claire at full health (kept so), cutscenes are skipped, the pad's buttons go to the benchmark only (pad.c:
 * any press cancels, g_bench_hold). Each measured frame comes from the profiler (prof.h prof_tap): the game frame's time,
 * the game and render threads' milliseconds, the GPU's (timestamps, gs_perf_timing), draws and triangles.
 *
 * Nothing of it stays: the game is thrown away at the end (bhReturnTitle; the next new game or load replaces all of
 * SYS_WORK, as after the hub's), nothing is saved (no typewriter, no save prompt), the temporary third person, the
 * profiler and the GPU timestamps are put back, and recvx.ini is not written meanwhile (config_save waits, g_bench_hold).
 * The report goes to <data folder>/benchmark/ (the current directory: the program's folder, RecompLauncher's data
 * folder, Android's app folder; never save/): recvx-benchmark-<date>-<time>.md (system, settings, per room, summary,
 * suggestions) and .csv (per room; perf_bench.py report reads it). Back at the title, B_RESULT shows the summary and
 * where the file is (OK, COPY REPORT: the Markdown to the clipboard, OPEN FOLDER on the desktop).
 *
 * "Recommended Settings": R_WAIT asks the render thread for a GPU probe (gpu_probe.c), R_ASK lists what rec_decide would
 * change (APPLY, CANCEL), or says nothing would.
 *
 * "Make Room Pictures" (the spoiler log's door map, spoiler_menu.c): the same tour's way through every room on the disc
 * without a picture yet (bm.pics: the teleport list's rooms, the largest fixed camera's standing point, 20 frames to
 * settle), each room's picture taken from the image shown (gs.h gs_pic_capture) into the save folder; P_ASK explains it,
 * the result says how many were made. Nothing of the game stays, as with the benchmark.
 *
 * Test aids: RECVX_BENCH=1 starts the benchmark at the first title menu without asking (=2 also exits after the result:
 * headless runs, docs/DEV_TOOLS.md), =3 opens Recommended Settings there, =4 the benchmark's question, =5 the picture tour
 * without asking (and exits after it); RECVX_BENCH_ROOMS=n only the first n rooms of the tour. Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/room.h"
#include "../../decomp/include/ps2/veronica/prog/player.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../../decomp/include/ps2/veronica/prog/system.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaDraw.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/lang.h"
#include "../src/host/settings.h"
#include "../src/host/bindings.h"
#include "../src/host/cheat.h"
#include "../src/host/coop.h"
#include "../src/host/tps.h"
#include "../src/host/prof.h"
#include "../src/host/recommend.h"
#include "../src/host/enemies.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
extern ADV_WORK AdvWork;
extern int gs_perf_timing;                      /* gs_gl.c: the GPU timestamps on */
int pc_in_play(const BH_PWORK* p, int scope);   /* reload_glue.c */
int room_ready(void);                           /* coop_glue.c */
int pc_in_game(void);
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
int pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);   /* options_glue.c */
void pc_ui_dialog_btns(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                       const char* const* b, int n, int sel);
int pc_ui_dialog_btns_hit(float y1, const char* const* b, int n, float x, float y);

enum { BTN_START = 0x800, BTN_UP = 0x1000, BTN_RIGHT = 0x2000, BTN_DOWN = 0x4000, BTN_LEFT = 0x8000 };
#define Z_DIM 0.012f
#define Z_BOX 0.303f

/* ---------------------------------------------------------------- the tour */
typedef struct { unsigned char stg, rom, ots; } TourRoom;
static const TourRoom tour[] = {
    { 6, 9, 0 }, { 0, 3, 0 }, { 1, 2, 0 }, { 1, 13, 0 }, { 9, 5, 0 }, { 9, 10, 0 }, { 6, 4, 0 }, { 0, 14, 0 }, { 1, 11, 0 }, { 7, 3, 0 },
    { 6, 9, 1 }, { 1, 0, 1 }, { 0, 14, 1 },
};
static TourRoom* pics;          /* the picture tour's rooms (heap) */
#define T(i) (bm.pics ? pics[i] : tour[i])
void spoiler_pic_path(char* b, int n, int stg, int rom);   /* spoiler_menu.c */
void gs_pic_capture(const char* path);
int gs_pic_captured(void);
FILE* pc_fopen(const char* utf8_path, const char* mode);
enum { NROOMS = sizeof(tour) / sizeof(tour[0]), CAMS = 3, FACINGS = 8, ENTER = 45, GO_MAX = 900,
       F_SETTLE = 20, F_MEASURE = 55, O_SETTLE = 12, O_MEASURE = 24, MAX_SAMPLES = 4096 };
enum { P_GO, P_ENTER, P_SETTLE, P_MEASURE };

typedef struct { short room, pt; float total, game, render, gpu, gpu_img, images, draws, tris; } Sample;
static Sample samples[MAX_SAMPLES];
static int nsamples;

static struct {
    int armed;                  /* START chosen: the next new game is the benchmark's (bench_new_game) */
    int pics, npics, made;      /* the picture tour's (Make Room Pictures): its rooms, the pictures made */
    int on;                     /* in its game (bench_frame) */
    int room, nrooms, phase, f, measured, asked, cine;
    int npt, pt;
    float x[FACINGS], z[FACINGS], y[FACINGS];
    int ay[FACINGS], flr[FACINGS];
    int prev_buttons, cancelled;
    int keep_tps, keep_fp, keep_prof, keep_gpu;
    void (*keep_tap)(const ProfFrame*);
    int result;                 /* a result for the title (1 done, 2 cancelled) */
    char report[1200], csv[1200], folder[1100];
    char summary[TR_TEXT_MAX * 2];
    char md[24576];             /* the report's text (COPY REPORT) */
} bm;

static int measuring;           /* the tap keeps this frame (set by bench_frame for the next one) */

static void tap(const ProfFrame* f)
{
    Sample* s;
    if (!measuring || nsamples >= MAX_SAMPLES) { gs_prof_stat[GSP_IMAGES] = 0; return; }
    s = &samples[nsamples++];
    s->room = (short)bm.room; s->pt = (short)bm.pt;
    s->total = f->total;
    s->game = f->ms[PROF_LOGIC] + f->ms[PROF_VU0] + f->ms[PROF_VU1] + f->ms[PROF_GIF];   /* (busy: not the queue and vblank waits) */
    s->render = f->ms[PROF_EXEC] + f->ms[PROF_INTERP];   /* (the render thread's work in this game frame: not its swap) */
    s->gpu = gs_prof_stat[GSP_GPU_MS]; s->gpu_img = gs_prof_stat[GSP_GPU_IMG_MS]; s->images = gs_prof_stat[GSP_IMAGES];
    s->draws = gs_prof_stat[GSP_DRAWS]; s->tris = gs_prof_stat[GSP_TRIS];
    gs_prof_stat[GSP_IMAGES] = 0;   /* (the CSV line resets it too; one of the two runs) */
}

/* hitchk.c's door wait, as the test aids' teleports (cheat_glue.c teleport_refused) */
static int refused(void) { return (sys->gm_flg & 0x9) || (sys->cb_flg & 0x1); }

/* the room's standing points: fixed, the CAMS cameras with the largest area (perf_bench.py room_plan: each camera's largest
   area, a triangle's halfway towards its corner, at its floor's height); over the shoulder, the largest one in 8 facings */
static void plan(void)
{
    struct { float x, z, y, area; int flr; } best[CAMS + 1];
    int n = 0;
    CUT_WORK* cp = rom->cutp;
    for (int i = 0; i < rom->cut_n; i++, cp++) {
        CUT_WRK* ct = cp->cuttp, *a = NULL;
        float area = -1;
        if (!(cp->flg & 1)) continue;
        for (int j = 0; j < cp->ctab_n; j++, ct++) {
            float ar = (ct->maxx - ct->minx) * (ct->maxz - ct->minz) * (ct->atr_tp ? 0.5f : 1.0f);
            if (ar > area) { area = ar; a = ct; }
        }
        if (!a) continue;
        {
            float x = (a->minx + a->maxx) / 2, z = (a->minz + a->maxz) / 2;
            int k;
            if (a->atr_tp) {
                float cx = a->atr_tp == 1 || a->atr_tp == 3 ? a->minx : a->maxx, cz = a->atr_tp <= 2 ? a->minz : a->maxz;
                x += (cx - x) * 0.5f; z += (cz - z) * 0.5f;
            }
            for (k = n; k > 0 && best[k - 1].area < area; k--) best[k] = best[k - 1];   /* (sorted, largest first) */
            best[k].x = x; best[k].z = z; best[k].area = area; best[k].flr = a->flr_no;
            best[k].y = a->flr_no + 2 >= 0 && a->flr_no + 2 < 32 ? rom->grand[a->flr_no + 2] : plp->py;
            if (n < CAMS) n++;
        }
    }
    if (!n) { best[0].x = plp->px; best[0].z = plp->pz; best[0].y = plp->py; best[0].flr = plp->flr_no; n = 1; }
    if (T(bm.room).ots) {
        for (int i = 0; i < FACINGS; i++) { bm.x[i] = best[0].x; bm.z[i] = best[0].z; bm.y[i] = best[0].y; bm.flr[i] = best[0].flr; bm.ay[i] = i * 8192; }
        bm.npt = FACINGS;
    } else {
        for (int i = 0; i < n; i++) { bm.x[i] = best[i].x; bm.z[i] = best[i].z; bm.y[i] = best[i].y; bm.flr[i] = best[i].flr; bm.ay[i] = 32768; }
        bm.npt = n;
    }
}

/* to point pt as RECVX_WARP puts the player (cheat_glue.c scripted: on that floor, at that height) */
static void warp(int pt)
{
    EXP_WORK* e = (EXP_WORK*)plp->exp0;
    float dy;
    cheat_put_player(bm.x[pt], bm.z[pt], bm.ay[pt]);
    dy = bm.y[pt] - plp->py;
    plp->py += dy; plp->pyb += dy; plp->flr_no = (char)bm.flr[pt]; plp->flr_nob = (char)bm.flr[pt];
    if (e) { e->fpy += dy; e->bpy += dy; e->bpyb += dy; e->spy += dy; e->ply += dy; }
    bm.pt = pt;
    bm.phase = P_SETTLE;
    bm.f = bm.measured = 0;
}

static void finish(int cancelled);

static void next_room(void)
{
    if (++bm.room >= bm.nrooms) { finish(0); return; }
    bm.phase = P_GO;
    bm.f = bm.asked = 0;
}

/* the picture tour's rooms: those on the disc without a picture (pics); their count */
static int pics_list(void)
{
    char b[1100];
    FILE* f;
    int n = 0;
    tp_wait();
    free(pics);
    pics = calloc((size_t)tp_count() + 1, sizeof(TourRoom));
    for (int i = 0; pics && i < tp_count(); i++) {
        const TpRoom* t = tp_room(i);
        spoiler_pic_path(b, sizeof(b), t->stg, t->rom);
        if (t->custom || (f = pc_fopen(b, "rb"))) { if (!t->custom) fclose(f); continue; }
        pics[n].stg = t->stg; pics[n++].rom = t->rom;
    }
    return bm.npics = n;
}

/* pc_quick_start (coop_glue.c), a new game's items set: 1 when it is the benchmark's (its first room) */
int bench_new_game(void)
{
    const char* r = getenv("RECVX_BENCH_ROOMS");
    int n = NROOMS;
    if (!bm.armed) return 0;
    bm.armed = 0;
    if (bm.pics) n = bm.npics;
    bm.on = 1;
    bm.nrooms = r && atoi(r) > 0 && atoi(r) < n ? atoi(r) : n;
    bm.room = 0; bm.phase = P_GO; bm.f = bm.asked = bm.cancelled = bm.made = 0; bm.cine = 0;
    nsamples = 0;
    sys->stg_no = T(0).stg; sys->rom_no = T(0).rom; sys->rcase = 0; sys->pos_no = 0;
    sys->ply_id = 0; sys->costume = 0;
    /* temporary: third person by the tour, the profiler and the GPU timestamps; recvx.ini waits (config.c) */
    bm.keep_tps = g_tps.on; bm.keep_fp = g_tps.fp; bm.keep_prof = prof_enabled; bm.keep_gpu = gs_perf_timing; bm.keep_tap = prof_tap;
    g_bench_save_skipped = 0;
    g_bench_hold = 1;
    g_tps.on = 0; g_tps.fp = 0;
    prof_enabled = 1; gs_perf_timing = 1; prof_tap = tap;
    bm.prev_buttons = -1;
    if (!bm.pics) {
        rec_sysinfo_request();
        rec_probe_request();   /* (the recommendation for the report: at the start, while the title is still cheap to draw) */
    }
    host_log("bench: started (%d rooms%s)\n", bm.nrooms, bm.pics ? ", pictures" : "");
    return 1;
}

/* cheat_frame, each game frame */
void bench_frame(void)
{
    int max_hp, b;
    if (!bm.on || !sys || !plp) return;
    max_hp = sys->gm_mode == 2 ? 320 : 160;
    if (plp->hp < max_hp && plp->hp > 0) plp->hp = max_hp;   /* (no game over: the enemies of the rooms are awake) */
    b = g_bench_buttons;
    if (bm.prev_buttons >= 0 && (b & ~bm.prev_buttons)) { host_log("bench: cancelled (a button)\n"); finish(1); return; }
    bm.prev_buttons = b;
    if ((sys->cb_flg & 0x4) && !(sys->st_flg & 0x1C040008)) {   /* a cutscene: skipped as its skip button (RECVX_SKIP_CINE) */
        if (++bm.cine == 2) sys->cb_flg |= 0x10000000;
    } else bm.cine = 0;
    measuring = 0;
    bm.f++;
    switch (bm.phase) {
    case P_GO:
        if (sys->stg_no == T(bm.room).stg && sys->rom_no == T(bm.room).rom && room_ready() && pc_in_play(plp, 0)) {
            bm.phase = P_ENTER; bm.f = 0;
            host_log("bench: room %d/%d %d/%02d\n", bm.room + 1, bm.nrooms, sys->stg_no, sys->rom_no);
        } else if (!bm.asked && !refused()) {
            g_tps.on = T(bm.room).ots; g_tps.fp = 0;
            if (sys->stg_no != T(bm.room).stg || sys->rom_no != T(bm.room).rom) cheat_room_warp(T(bm.room).stg, T(bm.room).rom, 0, 0);
            bm.asked = 1;
        } else if (bm.f > (bm.pics ? GO_MAX / 3 : GO_MAX)) { host_log("bench: room %d/%02d not reached: skipped\n", T(bm.room).stg, T(bm.room).rom); next_room(); }
        break;
    case P_ENTER:
        if (bm.f >= (bm.pics ? 20 : ENTER)) { plan(); warp(0); }
        break;
    case P_SETTLE:
        if (bm.f < (T(bm.room).ots ? O_SETTLE : F_SETTLE)) break;
        bm.phase = P_MEASURE; bm.f = 0;
        if (bm.pics) {   /* the picture: of the next image shown */
            char b[1100];
            spoiler_pic_path(b, sizeof(b), T(bm.room).stg, T(bm.room).rom);
            bm.measured = gs_pic_captured();
            gs_pic_capture(b);
        }
        break;
    case P_MEASURE: {
        int want = T(bm.room).ots ? O_MEASURE : F_MEASURE;
        if (bm.pics) {
            if (gs_pic_captured() != bm.measured) { bm.made++; next_room(); }
            else if (bm.f > 60) next_room();
            break;
        }
        measuring = pc_in_play(plp, 0) && !(sys->cb_flg & 0x4);   /* (in play: no menu, cutscene or door) */
        bm.measured += measuring;
        if (bm.measured >= want || bm.f >= 3 * want) {
            measuring = 0;
            if (bm.pt + 1 < bm.npt) warp(bm.pt + 1);
            else next_room();
        }
        break;
    }
    }
}

/* ---------------------------------------------------------------- the report */
static int cmpf(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }
static float pct(float* v, int n, float p)
{
    float k;
    int i;
    if (n <= 0) return 0;
    qsort(v, (size_t)n, sizeof(float), cmpf);
    k = (n - 1) * p / 100.0f; i = (int)k;
    return i + 1 < n ? v[i] + (v[i + 1] - v[i]) * (k - i) : v[i];
}

typedef struct {
    int frames;
    float p50, p95, p99, game, game_p95, render, gpu, gpu_img, images, fps, draws, tris, busy;
} Stat;

/* the samples of room r (-1 all); busy: the GPU's share of the frame time (an executed frame plus its other images) */
static void stat_of(int r, Stat* o)
{
    static float v[MAX_SAMPLES], g[MAX_SAMPLES];
    double tot = 0, sum[8] = { 0 };
    int n = 0;
    memset(o, 0, sizeof(*o));
    for (int i = 0; i < nsamples; i++) {
        const Sample* s = &samples[i];
        if (r >= 0 && s->room != r) continue;
        v[n] = s->total; g[n] = s->game; n++;
        tot += s->total;
        sum[0] += s->game; sum[1] += s->render; sum[2] += s->gpu; sum[3] += s->gpu_img; sum[4] += s->images;
        sum[5] += s->draws; sum[6] += s->tris; sum[7] += s->gpu + (s->images > 1 ? s->images - 1 : 0) * s->gpu_img;
    }
    if (!(o->frames = n)) return;
    o->game = (float)(sum[0] / n); o->render = (float)(sum[1] / n); o->gpu = (float)(sum[2] / n); o->gpu_img = (float)(sum[3] / n);
    o->images = (float)(sum[4] / n); o->draws = (float)(sum[5] / n); o->tris = (float)(sum[6] / n);
    o->fps = tot > 0 ? (float)(sum[4] / tot * 1000.0) : 0;
    o->busy = tot > 0 ? (float)(sum[7] / tot * 100.0) : 0;
    o->game_p95 = pct(g, n, 95);
    o->p50 = pct(v, n, 50); o->p95 = pct(v, n, 95); o->p99 = pct(v, n, 99);
}

static const char* room_name(int r)
{
    const char* nm = tp_place_name(tour[r].stg, tour[r].rom);
    return nm ? nm : "?";
}

/* a settings row's value in English (the report is for bug reports) */
static void value_en(const Setting* s, char* b, int n)
{
    int v = settings_get(s);
    if (s->names) snprintf(b, (size_t)n, "%s", s->names[(v < s->lo ? s->lo : v > settings_hi(s) ? settings_hi(s) : v) - s->lo]);
    else if (s->name) s->name(v, b, n);
    else if (s->fmt) snprintf(b, (size_t)n, s->fmt, v);
    else snprintf(b, (size_t)n, "%s", v ? "On" : "Off");
}

static int rec_changes(const RecVals* cur, const RecVals* rec, char* out, int n, int translated);
static RecInput rec_in;
static int rec_have, rec_display;   /* the probe's recommendation; the display's numbers (rec_in.hz, fps_cap) */
static RecVals rec_cur, rec_val;

/* the images a second the settings ask for: Smoother Motion's rate on this display, Frame Rate Limit (render.c); 0 unknown */
static float wanted_fps(void)
{
    double hz = rec_in.hz, ips;
    int k;
    RecVals v;
    if (!rec_display) return 0;
    rec_get(&v);
    k = v.rate ? 1 : (int)(hz / 60.0 + 0.5);
    ips = rec_in.interp ? hz / (k < 1 ? 1 : k) : 30.0;
    if (rec_in.fps_cap > 0 && ips > rec_in.fps_cap) ips = rec_in.fps_cap;
    return (float)(ips < 30.0 ? 30.0 : ips);
}

/* the verdict and the suggestions from what was measured (in English for the report; the result screen's by number) */
static int verdict(const Stat* a, const Stat* worst)
{
    float want = wanted_fps();
    RecVals v;
    rec_get(&v);
    if (a->p95 > 40.0f || a->fps < 27.0f) return a->game_p95 > 25.0f || a->render > 25.0f ? 3 : 2;   /* missed game frames */
    if (want > 0 && a->fps < 0.9f * want)   /* missed images: the render thread's CPU, else the GPU (Adaptive or Dynamic Resolution: by design) */
        return a->render > 26.0f ? 3 : v.adapt || v.dyn_res ? 1 : 2;
    if (worst->busy > 90.0f || a->busy > 75.0f) return 1;   /* runs, close to the limit (busy: at the clock the GPU chose) */
    return 0;
}
static const char* const verdicts[] = {
    "Your settings run smoothly with room to spare.",
    "Your settings run, close to the limit of the graphics card in the heaviest rooms.",
    "The graphics card is the limit: lower Internal Resolution, Anti-Aliasing or Banding Reduction, or turn on Dynamic Resolution and Adaptive Smoother Motion.",
    "The processor is the limit: turn off Smoother Motion or set a Frame Rate Limit.",
};

static void write_report(void)
{
    char ts[32], when[32], v[96], ch[512], line[512];
    Stat all, worst = { 0 }, slow = { 0 }, st;
    int at = 0, wr = -1, sr = -1, k;
    FILE* f;
    const char* info = rec_sysinfo();
    rec_report_folder(bm.folder, sizeof(bm.folder), ts, sizeof(ts), when, sizeof(when));
    snprintf(bm.report, sizeof(bm.report), "%s/recvx-benchmark-%s.md", bm.folder, ts);
    snprintf(bm.csv, sizeof(bm.csv), "%s/recvx-benchmark-%s.csv", bm.folder, ts);
    stat_of(-1, &all);
    for (int r = 0; r < bm.nrooms; r++) {   /* the GPU's heaviest room, and the slowest one on screen */
        stat_of(r, &st);
        if (st.frames && (wr < 0 || st.busy > worst.busy)) { worst = st; wr = r; }
        if (st.frames && (sr < 0 || st.fps < slow.fps)) { slow = st; sr = r; }
    }
#define MD(...) (at += snprintf(bm.md + at, at < (int)sizeof(bm.md) ? sizeof(bm.md) - (size_t)at : 0, __VA_ARGS__))
    MD("# RECVX Enhanced Port benchmark\n\n%s. %d rooms, %d measured game frames%s.\n\n## System\n\n%s\n## Settings\n\n",
       when, bm.nrooms, nsamples, bm.cancelled ? " (cancelled)" : "", info ? info : "- (not available)\n");
    for (int i = 0; i < g_settings_n; i++) {
        const Setting* s = &g_settings[i];
        if (s->page != SP_DISPLAY || (s->flags & (SET_ACTION | SET_CALIB)) || (s->shown && !s->shown())) continue;
        value_en(s, v, sizeof(v));
        MD("- %s: %s\n", s->label, v);
    }
    MD("- Camera Mode (yours, the tour sets its own): %s\n", bm.keep_tps ? (bm.keep_fp ? "First Person" : "Over Shoulder") : "Fixed");
    MD("- Extra Enemies: %d\n\n## Summary\n\n", g_enemy_opts.extra);
    MD("- Shown frame rate: %.1f FPS (images a second; the settings ask for %.0f), game frames: p50 %.1f ms, p95 %.1f ms, p99 %.1f ms (33.4 ms is full speed)\n",
       all.fps, wanted_fps(), all.p50, all.p95, all.p99);
    MD("- Game thread %.2f ms (p95 %.2f), render thread %.2f ms, GPU %.2f ms per frame and %.2f ms per image (%s), %.0f draws, %.0f triangles\n",
       all.game, all.game_p95, all.render, all.gpu, all.gpu_img, all.gpu > 0 ? "timer queries" : "no timer queries: GPU not measured",
       all.draws, all.tris);
    MD("- GPU busy %.0f %% on average, %.0f %% in the heaviest room (%s); slowest room %s (%.1f FPS). Busy: the GPU's time per game frame at the "
       "clock it chose (a GPU that has time to spare runs slower; an executed frame's timestamps also hold the gaps in which the GPU waits "
       "for the render thread)\n", all.busy, worst.busy, wr >= 0 ? room_name(wr) : "-", sr >= 0 ? room_name(sr) : "-", slow.fps);
    MD("- Verdict: %s\n", verdicts[verdict(&all, &worst)]);
    if (rec_have && rec_changes(&rec_cur, &rec_val, ch, sizeof(ch), 0)) MD("- Recommended Settings would change: %s\n", ch);
    else if (rec_have) MD("- Recommended Settings: your settings match them\n");
    if (rec_have) MD("- GPU probe: %.4f ms per million pixels (display: %dx Auto, %.0f Hz)\n", rec_in.probe, rec_in.scale, rec_in.hz);
    MD("\n## Rooms\n\n| room | camera | frames | frame p50 | p95 | p99 | game ms | render ms | GPU ms/frame | GPU ms/image | images/frame | FPS shown | draws | triangles | GPU busy |\n"
       "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|\n");
    f = fopen(bm.csv, "w");
    if (f) fprintf(f, "room,name,mode,frames,frame_p50,frame_p95,frame_p99,game,game_p95,render,gpu,gpu_img,images,shown_fps,draws,tris,gpu_busy\n");
    for (int r = 0; r < bm.nrooms; r++) {
        stat_of(r, &st);
        if (!st.frames) continue;
        snprintf(line, sizeof(line), "%.1f,%.1f,%.1f,%.3f,%.3f,%.3f,%.3f,%.3f,%.2f,%.1f,%.0f,%.0f,%.1f", st.p50, st.p95, st.p99, st.game, st.game_p95,
                 st.render, st.gpu, st.gpu_img, st.images, st.fps, st.draws, st.tris, st.busy);
        if (f) fprintf(f, "RM_%d%02d0,\"%s\",%s,%d,%s\n", tour[r].stg, tour[r].rom, room_name(r), tour[r].ots ? "ots" : "fixed", st.frames, line);
        MD("| %s (RM_%d%02d0) | %s | %d | %.1f | %.1f | %.1f | %.2f | %.2f | %.2f | %.2f | %.2f | %.1f | %.0f | %.0f | %.0f %% |\n", room_name(r), tour[r].stg,
           tour[r].rom, tour[r].ots ? "over shoulder" : "fixed", st.frames, st.p50, st.p95, st.p99, st.game, st.render, st.gpu, st.gpu_img, st.images,
           st.fps, st.draws, st.tris, st.busy);
    }
    MD("\nAttach this file (and recvx.log) to a bug report about performance: https://github.com/aikatore/recvx-enhanced-port/issues\n");
#undef MD
    if (f) fclose(f);
    if ((f = fopen(bm.report, "w"))) { fputs(bm.md, f); fclose(f); }
    else snprintf(bm.report, sizeof(bm.report), "(cannot write %s/)", bm.folder);
    host_log("bench: report %s (%.1f FPS, busy %.0f %%, verdict %d)\n", bm.report, all.fps, all.busy, verdict(&all, &worst));
    /* the result screen's summary, translated */
    k = tr_snprintf(bm.summary, sizeof(bm.summary), tr("Average %.0f FPS shown. Slowest room: %s (%.0f FPS)."), all.fps, sr >= 0 ? room_name(sr) : "-", slow.fps);
    k += snprintf(bm.summary + k, sizeof(bm.summary) - (size_t)k, " %s", tr(verdicts[verdict(&all, &worst)]));
    if (rec_have && rec_changes(&rec_cur, &rec_val, ch, sizeof(ch), 1)) {
        k += snprintf(bm.summary + k, sizeof(bm.summary) - (size_t)k, " ");
        tr_snprintf(bm.summary + k, sizeof(bm.summary) - (size_t)k, tr("Recommended Settings would change: %s."), ch);
    }
}

static void finish(int cancelled)
{
    RecInput in;
    bm.on = 0;
    measuring = 0;
    bm.cancelled = cancelled;
    g_tps.on = bm.keep_tps; g_tps.fp = bm.keep_fp;
    prof_tap = bm.keep_tap; prof_enabled = bm.keep_prof; gs_perf_timing = bm.keep_gpu;
    g_bench_hold = 0;
    if (g_bench_save_skipped) settings_save_later();   /* (the settings back as they were: a change from F1 meanwhile is written) */
    rec_display = rec_probe_ready(&in);
    if (rec_display) rec_in = in;
    rec_have = rec_display && in.probe > 0;
    if (rec_have) { rec_get(&rec_cur); rec_decide(&in, &rec_cur, &rec_val, NULL, 0); }
    if (bm.pics) tr_snprintf(bm.summary, sizeof(bm.summary), tr("%d room pictures made (in the save folder)."), bm.made);
    else if (!cancelled) write_report();
    bm.result = bm.pics ? 3 : cancelled ? 2 : 1;
    host_log("bench: %s, back to the title\n", cancelled ? "cancelled" : "done");
    if (!(sys->tk_flg & 0x8)) {   /* (as PAUSE > RETURN TO TITLE: system.c bhSysCallOption; hub_glue.c hub_leave_for) */
        RequestAllStopSoundEx(1, 1, 0);
        bhReturnTitle();
    }
}

/* ---------------------------------------------------------------- the changes Recommended Settings would make */
static int rec_changes(const RecVals* cur, const RecVals* rec, char* out, int n, int translated)
{
    const int a[RK_N] = { cur->aa, cur->dith, cur->rate, cur->adapt, cur->dyn_res, cur->hd }, b[RK_N] = { rec->aa, rec->dith, rec->rate, rec->adapt, rec->dyn_res, rec->hd };
    int at = 0, c = 0;
    out[0] = 0;
    for (int i = 0; i < RK_N; i++) {
        const Setting* s = settings_of(rec_var(i));
        char x[96], y[96];
        if (!s || a[i] == b[i]) continue;
        if (translated) { settings_value_of(s, a[i], x, sizeof(x)); settings_value_of(s, b[i], y, sizeof(y)); }
        else {   /* (English: the row's own names) */
            snprintf(x, sizeof(x), "%s", s->names ? s->names[a[i] - s->lo] : a[i] ? "On" : "Off");
            snprintf(y, sizeof(y), "%s", s->names ? s->names[b[i] - s->lo] : b[i] ? "On" : "Off");
        }
        at += snprintf(out + at, at < n ? (size_t)(n - at) : 0, "%s%s %s -> %s", c ? ", " : "", translated ? tr(s->label) : s->label, x, y);
        c++;
    }
    return c;
}

/* ---------------------------------------------------------------- the screens at the title */
enum { D_NONE, D_ASK, D_RESULT, D_CANCELLED, D_REC_WAIT, D_REC_ASK, D_REC_SAME, D_REC_FAIL, D_PICS_ASK, D_PICS_DONE };
static struct { int req, open, state, sel, esc, go, copied; MouseTake mt; char msg[TR_TEXT_MAX * 2]; } dl;

/* settings.c: "Run Benchmark" (1), "Recommended Settings" (2) and "Make Room Pictures" (3), from any thread; opened at
   the title menu */
void bench_request(int what) { __atomic_store_n(&dl.req, what, __ATOMIC_RELEASE); }

/* host.c pc_skip_intro_press_start: the title's PRESS START passed at once (the benchmark's result waits, RECVX_BENCH) */
int bench_title_waiting(void)
{
    int env = getenv("RECVX_BENCH") && (atoi(getenv("RECVX_BENCH")) < 3 || atoi(getenv("RECVX_BENCH")) == 5);
    return bm.result || dl.go || bm.armed || (env && !dl.open && dl.state == D_NONE && !bm.on);
}

/* lobby_glue.c pc_title_mouse, at the title menu: 1 to open the screen */
int pc_bench_offer(void)
{
    static int env_done;
    int r;
    if (bm.result) { dl.state = bm.result == 1 ? D_RESULT : bm.result == 3 ? D_PICS_DONE : D_CANCELLED; bm.result = 0; return 1; }
    if (!env_done && getenv("RECVX_BENCH")) {   /* (test aid: 1, 2 the benchmark without its question; 3 Recommended Settings, 4 the question) */
        int e = atoi(getenv("RECVX_BENCH"));
        env_done = 1;
        dl.state = e == 3 ? D_REC_WAIT : e == 5 ? D_PICS_ASK : D_ASK;
        dl.go = e < 3 || e == 5;
        if (e == 3) rec_probe_request();
        return 1;
    }
    if (!(r = __atomic_exchange_n(&dl.req, 0, __ATOMIC_ACQ_REL)) || g_coop.state != COOP_OFF) return 0;
    if (r == 1) dl.state = D_ASK;
    else if (r == 3) dl.state = D_PICS_ASK;
    else { dl.state = D_REC_WAIT; rec_probe_request(); }
    return 1;
}

static const char* head(void)
{
    switch (dl.state) {
    case D_RESULT: return "BENCHMARK RESULT";
    case D_ASK: case D_CANCELLED: return "BENCHMARK";
    case D_PICS_ASK: case D_PICS_DONE: return "ROOM PICTURES";
    default: return "RECOMMENDED SETTINGS";
    }
}

static const char* text(void)
{
    switch (dl.state) {
    case D_ASK: return "The benchmark starts a temporary game and visits demanding rooms with fixed cameras and the over-the-shoulder "
                       "camera, with your current settings. It takes about 3 minutes; press any button to cancel. Your saves and settings "
                       "are not changed.";
    case D_PICS_ASK: return "For the spoiler log's door map: a temporary game visits every room that has no picture yet and saves a "
                            "small picture of each to the save folder. It takes about 10 minutes; press any button to cancel. Your saves and "
                            "settings are not changed.";
    case D_RESULT: case D_PICS_DONE: return bm.summary;
    case D_CANCELLED: return "The benchmark was cancelled. No report was saved.";
    case D_REC_WAIT: return "Measuring the graphics card...";
    case D_REC_SAME: return "Your settings already match the recommendation for this graphics card and display.";
    case D_REC_FAIL: return "The graphics card could not be measured. Nothing was changed.";
    default: return dl.msg;
    }
}

static const char* const* btns(int* n)
{
    static const char* b[3];
    switch (dl.state) {
    case D_ASK: case D_PICS_ASK: *n = 2; b[0] = tr("START"); b[1] = tr("CANCEL"); break;
    case D_REC_ASK: *n = 2; b[0] = tr("APPLY"); b[1] = tr("CANCEL"); break;
    case D_REC_WAIT: *n = 1; b[0] = tr("CANCEL"); break;
    case D_RESULT:
        *n = 2; b[0] = "OK"; b[1] = tr(dl.copied ? "COPIED" : "COPY REPORT");
#ifndef __ANDROID__
        *n = 3; b[2] = tr("OPEN FOLDER");
#endif
        break;
    default: *n = 1; b[0] = "OK"; break;
    }
    return b;
}

/* answer i (-1: cancel, a right click): 1 back to the title menu, 2 the benchmark's game */
static int choose(int i)
{
    CallSystemSe(0, i == 0 && (dl.state == D_ASK || dl.state == D_REC_ASK || dl.state == D_PICS_ASK) ? 3 : 0);
    switch (dl.state) {
    case D_ASK: case D_PICS_ASK:
        if (i != 0) return 1;
        if ((bm.pics = dl.state == D_PICS_ASK) && !pics_list()) {
            snprintf(bm.summary, sizeof(bm.summary), "%s", tr("Every room already has its picture."));
            dl.state = D_PICS_DONE; dl.sel = 0;
            return 0;
        }
        bm.armed = 1;
        return 2;
    case D_REC_ASK:
        if (i == 0) {
            int c = rec_set(RK_ALL, &rec_val);
            host_log("bench: recommended settings applied (%d changed)\n", c);
            settings_save_later();
        }
        return 1;
    case D_RESULT:
        if (i == 1) { rec_clipboard(bm.md); dl.copied = 1; return 0; }
        if (i == 2) { rec_open_folder(bm.folder); return 0; }
        return 1;
    default:
        return 1;
    }
}

static int input(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    unsigned int ok = AdvGetOkButton() | BTN_START, cancel = AdvGetCancelButton();
    MouseTake* m = &dl.mt;
    int n, hit;
    const char* const* b = btns(&n);
    const bool* k = bind_keys();
    int esc = k && k[41] && !dl.esc && pad_game_input_enabled();   /* (41: SDL's Escape) */
    float y0, y1;
    dl.esc = k && k[41];
    menu_mouse_take(m);
    if (press || rept || m->left || m->right || m->moved || dl.state == D_REC_WAIT) StopAdvScreenSaver(0);
    pc_ui_dialog_place(head(), text(), 0.5f, 9, dl.state == D_RESULT ? 54 : 0, &y0, &y1);
    hit = pc_ui_dialog_btns_hit(y1, b, n, m->x, m->y);
    if (hit >= 0 && (m->moved || m->left) && hit != dl.sel) { dl.sel = hit; CallSystemSe(0, 2); }
    if (n > 1 && (rept & (BTN_LEFT | BTN_UP))) { dl.sel = (dl.sel + n - 1) % n; CallSystemSe(0, 2); }
    else if (n > 1 && (rept & (BTN_RIGHT | BTN_DOWN))) { dl.sel = (dl.sel + 1) % n; CallSystemSe(0, 2); }
    else if ((m->left && hit >= 0) || (press & ok)) return choose(dl.sel);
    else if (m->right || (press & cancel) || esc) return choose(-1);
    return 0;
}

void pc_bench_menu_close(void)
{
    if (!dl.open) return;
    dl.open = 0;
    dl.state = D_NONE;
    host_log("bench: screen closed\n");
}

/* Adv_BioCvTitle mode 30 while the screen is up (lobby_glue.c pc_lobby): 1 back to the title menu, 2 start the benchmark's game */
int pc_bench_menu(void)
{
    float y0, y1;
    int r = 0, n;
    const char* const* b;
    if (!dl.open) {
        dl.open = 1;
        dl.sel = dl.state == D_ASK || dl.state == D_PICS_ASK ? 1 : 0;   /* (CANCEL first: a Start pressed through the title does not start it) */
        dl.esc = 1;
        dl.copied = 0;
        host_log("bench: screen %d\n", dl.state);
        if ((dl.state == D_RESULT || dl.state == D_PICS_DONE) && getenv("RECVX_BENCH") && (atoi(getenv("RECVX_BENCH")) == 2 || atoi(getenv("RECVX_BENCH")) == 5)) {
            host_log("bench: exit (RECVX_BENCH)\n");
            rec_exit_request();
        }
    }
    if (dl.go) { dl.go = 0; bm.armed = 1; bm.pics = dl.state == D_PICS_ASK; r = 2; if (bm.pics && !pics_list()) bm.armed = r = 0; }   /* (RECVX_BENCH) */
    else if (dl.state == D_REC_WAIT) {
        RecInput in;
        if (rec_probe_ready(&in)) {
            char ch[512];
            rec_get(&rec_cur);
            rec_decide(&in, &rec_cur, &rec_val, NULL, 0);
            if (in.probe <= 0) dl.state = D_REC_FAIL;
            else if (!rec_changes(&rec_cur, &rec_val, ch, sizeof(ch), 1)) dl.state = D_REC_SAME;
            else { tr_snprintf(dl.msg, sizeof(dl.msg), tr("These settings would change: %s."), ch); dl.state = D_REC_ASK; }
            dl.sel = 0;
        }
    }
    if (!r) r = input();
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, as the lobby */
    pc_ui_rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    pc_ui_dialog_place(head(), text(), 0.5f, 9, dl.state == D_RESULT ? 54 : 0, &y0, &y1);
    b = btns(&n);
    pc_ui_dialog_btns(y0, y1, Z_BOX, head(), text(), 0.5f, dl.state == D_REC_FAIL ? 0xFFFFC060 : 0xFFFFFFFF, 9, b, n, dl.sel);
    if (dl.state == D_RESULT) pc_ui_text_wrap(132, y1 - 106, 376, bm.report, 0.4f, 0xFFC0C0C0, 3);   /* (the path as it is: not translated) */
    AdvEasySetTextureList(0);   /* the title's texture list again (the font set its own) */
    if (r) pc_bench_menu_close();
    return r;
}
