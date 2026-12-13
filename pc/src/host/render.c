/*
 * Render thread (the main thread: it owns the window, OpenGL and the event pump).
 *
 * Game frames arrive from the game thread as recorded GS streams (gs/stream.c). Each is
 * executed once (the real image) and then presented in step with the display: with
 * interpolation, every display refresh during the following game-frame period shows the
 * frame replayed at t = elapsed / period between the previous and the new frame, so any
 * refresh rate gets evenly spaced in-between images; game logic stays at its original rate.
 */
#include "../ps2_platform.h"
#include "../gs/gs.h"
#include "../gs/stream.h"
#include "prof.h"
#include "../render/gl_loader.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

uint64_t gs_frame_count(void);
extern int gs_perf_timing;
int gs_perf_info(char* out, int cap);
uint64_t stream_take_blocked(unsigned* ndl);
unsigned ps2_take_wake_late(double* mean_ms, double* max_ms);

extern SDL_Window* g_window;

static double display_hz(void)
{
    static double test_hz = -1;   /* RECVX_DISPLAY_HZ (test aid): the refresh rate to assume, e.g. 1000 with vsync off */
    if (test_hz < 0) test_hz = SDL_getenv("RECVX_DISPLAY_HZ") ? SDL_atof(SDL_getenv("RECVX_DISPLAY_HZ")) : 0;
    if (test_hz > 1) return test_hz;
    const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_window));
    return m && m->refresh_rate > 1.0f ? m->refresh_rate : 60.0;
}

/* images per second: the display's refresh, or the "Frame rate limit" below it */
static double present_hz(void)
{
    static const int fps_limits[] = { 0, 30, 60, 90, 120, 144 };   /* settings.c names */
    double hz = display_hz();
    int lim = g_config.fps_limit > 0 && g_config.fps_limit < 6 ? fps_limits[g_config.fps_limit] : 0;
    return lim && lim < hz ? lim : hz;
}

double render_present_hz(void) { return present_hz(); }   /* (gs_gl.c drs_update) */

/* Smoother Motion Rate and Adaptive Smoother Motion: the image step k, refreshes per new image; the refreshes between
   show the image before again (gs_present_again: swapped every refresh, so every image stays on the display's beat
   and is shown for the same k refreshes: even pacing, where a refresh skipped by time could land a vblank early or
   late).
   - 60 FPS (interpolate_rate 0, the default): k = round(refresh / 60): 60 Hz 1 (as before), 75 Hz 1, 90 Hz 2 (45 a
     second), 120 Hz 2 (60), 144 Hz 2 (72: nearer the cap than 48 and smoother; a steady 60 on a 144 Hz display would
     show each image for 2 or 3 refreshes in turn), 165 Hz 3 (55), 240 Hz 4 (60). Display Rate: k = 1.
   - Adaptive (interpolate_adaptive): k grows by one while the GPU cannot make the in-between images in time and
     shrinks again when it can, never below the rate's k. Every k keeps the images evenly spaced; at hz / k below 31 a
     second (at most one image a game frame) no in-between images are made at all (smo_none: each frame's own image,
     as with Smoother Motion off). Down: two seconds in a row in which gs_gpu_ready refused at least 10 % of the
     in-between images (and 3; at 2 % a shared iGPU at 2x went from 57 even images a second to 30). Up: after `wait` calm seconds (5 at first) when the GPU times (timestamps, gs_gpu_times;
     without them this test passes) say one more image a step fits in 80 % of the GPU: an executed frame 30 times a
     second, the in-between images hz / k - 30 times, the other images the rest. A step up that is followed by a step
     down within 10 s doubles `wait` (up to 80 s, kept until the setting is turned off and on), so a GPU at the edge
     is not flipped back and forth every few seconds (reset to 5 on reaching the rate's k, a slow-GPU model,
     RECVX_TEST_GPU=18.6:9.4 at 120 Hz Display Rate, flipped 9 times in 40 s). RECVX_INTERP_T runs (identity_check) keep k = 1. */
static struct {
    int k;                    /* adaptive: the step now (0: off) */
    int over, calm, wait;     /* seconds in a row with images missing / without; calm seconds needed before a step up */
    unsigned tries, misses;   /* in-between images tried this second, of them refused by the GPU check */
    uint64_t t0, up_at;       /* this second's start; the last step up */
    double ms[3];             /* GPU ms of an executed frame, an in-between image, another image (last measured; 0 unknown) */
} smo;
static int smo_cap(double hz)
{
    int k = g_config.interp_rate ? 1 : (int)floor(hz / 60.0 + 0.5);
    return k < 1 ? 1 : k;
}
static int smo_none(double hz, int k) { return k > 1 && hz / k < 31.0; }
static int smo_step(double hz)
{
    int cap = smo_cap(hz);
    return g_config.interp_adaptive && smo.k > cap ? smo.k : cap;
}
/* the share of the GPU that step k needs, by the times measured (0: not known) */
static double smo_load(double hz, int k)
{
    double inb = smo_none(hz, k) ? 0.0 : hz / k - 30.0;
    if (inb < 0.0) inb = 0.0;
    if (smo.ms[0] <= 0.0 || smo.ms[1] <= 0.0) return 0.0;
    return (30.0 * smo.ms[0] + inb * smo.ms[1] + (hz - inb) * smo.ms[2]) / 1000.0;
}
/* once a second (render_loop, after each refresh) */
static void smo_update(uint64_t now, double hz)
{
    int cap = smo_cap(hz), missing, k0 = smo.k;
    double ms[3];
    if (!g_config.interpolate || !g_config.interp_adaptive) { smo.k = 0; smo.t0 = 0; return; }
    if (smo.k < cap || !smo.t0) {   /* (on, or the rate's k went up past it) */
        if (smo.k < cap) { smo.k = cap; smo.wait = 5; }
        smo.t0 = now; smo.tries = smo.misses = 0; smo.over = smo.calm = 0;
        gs_gpu_times(ms);   /* (from now on) */
        return;
    }
    if (now - smo.t0 < 1000000000ull) return;
    gs_gpu_times(ms);
    for (int i = 0; i < 3; i++) if (ms[i] > 0.0) smo.ms[i] = ms[i];
    missing = smo.misses >= 3 && smo.misses * 10 >= smo.tries;
    smo.t0 = now; smo.tries = smo.misses = 0;
    if (missing) {
        smo.calm = 0;
        if (++smo.over >= 2 && !smo_none(hz, smo.k)) {
            smo.k++; smo.over = 0;
            if (smo.up_at && now - smo.up_at < 10000000000ull && (smo.wait *= 2) > 80) smo.wait = 80;
        }
    } else {
        smo.over = 0;
        if (smo.k > cap && ++smo.calm >= smo.wait && smo_load(hz, smo.k - 1) < 0.8) {
            smo.k--; smo.calm = 0; smo.up_at = now;
        }
    }
    if (smo.k != k0)
        host_log("render: adaptive smoother motion: a new image every %d refreshes (%.0f a second%s), GPU %.0f %% of the step before "
                 "(frame %.2f ms, in-between %.2f, other %.2f)\n", smo.k, hz / smo.k, smo_none(hz, smo.k) ? ", no in-between images" : "",
                 smo_load(hz, k0) * 100.0, smo.ms[0], smo.ms[1], smo.ms[2]);
}

/* RECVX_TEST_CONTEXT_LOSS=n (test aid): every n executed frames the GL context is destroyed and a new one made
   current before the renderer hears of it, as SDL does on Android when the context was lost in the background
   (SDL_EVENT_RENDER_DEVICE_RESET); then gs_context_reset, as android.c does */
static void test_context_loss(uint64_t executed)
{
    static int every = -1;
    static uint64_t last;
    extern SDL_GLContext g_gl;
    if (every < 0) every = SDL_getenv("RECVX_TEST_CONTEXT_LOSS") ? SDL_atoi(SDL_getenv("RECVX_TEST_CONTEXT_LOSS")) : 0;
    if (every <= 0 || !executed || executed % (uint64_t)every || executed == last) return;
    last = executed;
    SDL_GL_DestroyContext(g_gl);
    if (!(g_gl = SDL_GL_CreateContext(g_window))) host_fatal("Cannot start graphics: %s", SDL_GetError());
    SDL_GL_SetSwapInterval(g_config.vsync ? 1 : 0);
    gs_context_reset();   /* (as android.c android_event) */
    host_log("render: GL context lost and restored after executed frame %llu (test)\n", (unsigned long long)executed);
}

/* The perf log: every few seconds (recvx.ini perf_log = <seconds>, or RECVX_PERF_LOG=<seconds>; off by default) two lines in the log
   with where the time went: the game's and the shown frame rates, the game thread's wait for the render thread, the
   render thread's milliseconds per executed frame and per image (the swap apart), its event handling, the GPU's
   (timestamps), and the GL calls that can wait for the GPU or copy much, per executed frame (gl_loader.h census). */
static double perf_every;   /* seconds; 0 off */
static struct { uint64_t t0, games0, exec_ns, exec_max, pres_ns, swap_ns, swap_max, ev_ns, ev_max; unsigned execs, images, inb, held; } perf;
static void perf_init(void)
{
    const char* e = SDL_getenv("RECVX_PERF_LOG");
    perf_every = g_config.perf_log;
    if (e) perf_every = SDL_atof(e);
    if (perf_every <= 0) return;
    gl_census_start();
    gs_perf_timing = 1;
    host_log("perf: a report every %g s (game: game frames a second; blocked: the game thread waiting for the render thread; "
             "render: ms per executed frame and per shown image; gl: per executed frame)\n", perf_every);
}
static uint64_t perf_ns(uint64_t t0) { return perf_every > 0 ? SDL_GetTicksNS() - t0 : 0; }
static void perf_report(uint64_t now)
{
    static GlCensus last[GLC_N];
    char gs[160], gl[700];
    double s, late_mean, late_max, n;
    uint64_t games = stream_game_frames(), blocked;
    unsigned ndl, nlate, at = 0;
    static const char* const name[GLC_N] = { "draws", "vertex uploads", "texture uploads", "fbo binds", "fbo rebinds", "blits", "clears",
                                             "readbacks", "fence waits", "finishes", "geterror", "compiles" };
    if (!perf.t0) { perf.t0 = now; perf.games0 = games; memcpy(last, gl_census, sizeof(last)); return; }
    if ((s = (now - perf.t0) / 1e9) < perf_every) return;
    blocked = stream_take_blocked(&ndl);
    nlate = ps2_take_wake_late(&late_mean, &late_max);
    gs_perf_info(gs, sizeof(gs));
    n = perf.execs ? perf.execs : 1;
    host_log("perf: game %.1f fps (blocked %.1f ms a frame, %u downloads; vblank sleeps %u, late %.2f ms, worst %.1f), shown %.1f fps "
             "(%u in-between, %u held) | render: exec %.2f ms (worst %.1f), image %.2f ms + swap %.2f (worst %.1f), events %.2f ms (worst %.1f) | "
             "%s | smoother %d, vsync %d, %.0f Hz\n",
             (games - perf.games0) / s, (games - perf.games0) ? blocked / 1e6 / (double)(games - perf.games0) : 0.0, ndl, nlate, late_mean, late_max,
             perf.images / s, perf.inb, perf.held, perf.exec_ns / 1e6 / n, perf.exec_max / 1e6, perf.images ? perf.pres_ns / 1e6 / perf.images : 0.0,
             perf.images ? perf.swap_ns / 1e6 / perf.images : 0.0, perf.swap_max / 1e6, perf.images ? perf.ev_ns / 1e6 / perf.images : 0.0,
             perf.ev_max / 1e6, gs, g_config.interpolate, g_config.vsync, present_hz());
    for (int c = 0; c < GLC_N; c++) {
        GlCensus d = { gl_census[c].n - last[c].n, gl_census[c].ns - last[c].ns, gl_census[c].max_ns, gl_census[c].bytes - last[c].bytes };
        if (!d.n || at >= sizeof(gl) - 1) continue;
        at += (unsigned)SDL_snprintf(gl + at, sizeof(gl) - at, "%s%s %.0f %.2f ms", at ? ", " : "", name[c], d.n / n, d.ns / 1e6 / n);
        if (d.bytes && at < sizeof(gl) - 1) at += (unsigned)SDL_snprintf(gl + at, sizeof(gl) - at, " %.2f MB", d.bytes / 1048576.0 / n);
        if (d.max_ns >= 1000000 && at < sizeof(gl) - 1) at += (unsigned)SDL_snprintf(gl + at, sizeof(gl) - at, " (worst %.1f)", d.max_ns / 1e6);
        gl_census[c].max_ns = 0;
    }
    memcpy(last, gl_census, sizeof(last));
    host_log("perf: gl per executed frame: %s\n", at ? gl : "none");
    memset(&perf, 0, sizeof(perf));
    perf.t0 = now; perf.games0 = games;
}

void render_loop(void)
{
    Frame *prev = NULL, *cur = NULL;
    uint64_t arrived = 0, pace_until = 0, last_present = 0;
    double pace_gap = SDL_getenv("RECVX_PACE_GAP") ? SDL_atof(SDL_getenv("RECVX_PACE_GAP")) : 1.5;   /* game-frame periods without an image before a waiting frame's own is shown (below) */
    double swap_avg = 0.0;   /* how long the buffer swap blocks, smoothed */
    double period = 1001.0 / 30000.0 * 1e9;   /* game frame period, measured below */
    int interp = 0, shown = 0;   /* refreshes presented since the frame arrived */
    int done = 0;   /* cur's own image (t = 1) is up */
    int fallback = !SDL_getenv("RECVX_PACE_FALLBACK") || SDL_atoi(SDL_getenv("RECVX_PACE_FALLBACK"));   /* A/B: 0 off */
    unsigned skip_q = 0, skip_gpu = 0, skip_fb = 0, n_inb = 0, n_exe = 0, n_hold = 0;   /* RECVX_TRACE_PRESENT: why refreshes got no image */
    unsigned phase = 0;   /* refreshes so far (image step k: a new image when phase % k == 0) */
    uint64_t gpu_wait = 0, executed = 0;   /* (and the trace's last column: executed frames, cur's number) */
    int check_replay = SDL_getenv("RECVX_REPLAY_CHECK") && SDL_atoi(SDL_getenv("RECVX_REPLAY_CHECK"));
    float fixed_t = SDL_getenv("RECVX_INTERP_T") ? (float)SDL_atof(SDL_getenv("RECVX_INTERP_T")) : 0.0f;   /* test aid: first refresh shows t */
    FILE* trace = SDL_getenv("RECVX_TRACE_PRESENT") ? fopen(SDL_getenv("RECVX_TRACE_PRESENT"), "w") : NULL;   /* test aid */
    prof_thread(PROF_RIDLE);
    perf_init();
    for (;;) {
        Frame* f;
        uint64_t now, t0 = perf_every > 0 ? SDL_GetTicksNS() : 0;
        host_pump_events();
        { extern void recommend_poll(void); recommend_poll(); }   /* a GPU probe or the report's system lines asked for (recommend.h) */
        if (perf_every > 0) {
            uint64_t d = perf_ns(t0);
            perf.ev_ns += d;
            if (d > perf.ev_max) perf.ev_max = d;
            perf_report(t0);
        }
        test_context_loss(executed);
        /* nothing to show yet: wait for the game; otherwise take what has arrived, waiting for
           it until the next refresh is due (a frame arriving meanwhile is executed at once) */
        now = SDL_GetTicksNS();
        f = stream_pop(!cur ? 20 : pace_until > now ? (int)((pace_until - now) / 1000000) : 0);   /* the rest: SDL_DelayPrecise */
        if (f) {
            t0 = perf_every > 0 ? SDL_GetTicksNS() : 0;
            prof_push(PROF_EXEC);
            gs_frame_begin();
            stream_exec(f);
            prof_pop();
            if (stream_is_partial(f)) { perf.exec_ns += perf_ns(t0); stream_release(f); continue; }   /* download sync point */
            now = SDL_GetTicksNS();
            if (arrived) {
                double d = (double)(now - arrived);
                if (d > 10e6 && d < 100e6) period += 0.1 * (d - period);
            }
            arrived = now;
            shown = 0;
            done = 0;
            executed++;
            prof_push(PROF_INTERP);
            interp = gs_frame_interp && stream_match(cur, f);
            prof_pop();
            gs_frame_executed(interp);
            if (perf_every > 0) {
                uint64_t d = perf_ns(t0);
                perf.exec_ns += d; perf.execs++;
                if (d > perf.exec_max) perf.exec_max = d;
            }
            if (interp && check_replay) gs_replay_check(f);
            stream_release(prev);
            prev = cur;
            cur = f;
        }
        if (!cur) continue;
        now = SDL_GetTicksNS();
        if (pace_until > now) {   /* the refresh is not due yet: a frame that arrived is executed, its
                                     image waits for the refresh like any other (shown at once, it cut
                                     the previous image short); woken early (ms timeout): the rest */
            SDL_DelayPrecise(pace_until - now);
            if (!f) continue;
            now = SDL_GetTicksNS();
        }
        {
            /* With a display rate that is a whole multiple of the game's (60/120/240 Hz), step by
               refreshes: t = 1/n, 2/n, ... 1, evenly spaced however the game thread's frame
               delivery jitters against vsync. Otherwise by time since arrival. With an image
               step k > 1 (Smoother Motion Rate, Adaptive Smoother Motion: smo_step) a new image
               comes every k-th refresh (phase), the refreshes between show the one before again
               (gs_present_again), and n counts the new images: hz / k a second. */
            double hz = present_hz();
            int k = interp && fixed_t <= 0.0f ? smo_step(hz) : 1;
            int use = interp && !smo_none(hz, k);   /* in-between images (none: each frame's own image, as Smoother Motion off) */
            double n = period * 1e-9 * hz / k;
            uint64_t tick = (uint64_t)(1e9 / hz);
            float t = 1.0f;
            uint64_t swap;
            int stepped = g_config.vsync && n > 1.5 && fabs(n - floor(n + 0.5)) < 0.1;
            int hold = use && k > 1 && phase % (unsigned)k && gs_present_again(&swap);
            if (!hold) {
                if (!use) t = 1.0f;
                else if (fixed_t > 0.0f) t = shown ? 1.0f : fixed_t;
                else if (stepped) t = (float)((shown + 1) / floor(n + 0.5));
                else t = (float)((double)(now - arrived) / period);
                /* When an in-between image cannot be made, the frame's own image (t = 1: a copy, no
                   replay, hardly any GPU work) is the fallback, once per frame; after it nothing older
                   of the frame is shown. (RECVX_INTERP_T runs never come here.) */
                if (t < 1.0f && fixed_t <= 0.0f) {
                    int ready = 0;
                    if (stream_queued()) {
                        /* the next game frame is already waiting (the game or the GPU runs below its
                           rate): an in-between image would only delay it (a whole replay). Its own
                           image is shown when nothing was for 1.5 game frames: a GPU that cannot
                           execute 30 frames a second showed none for seconds otherwise (llvmpipe, 2x:
                           1 thread 3.9 images a second, gaps up to 10.5 s; 2 threads 6.1 and 0.87 s).
                           Shown every time (RECVX_PACE_GAP=0) the game slows down more. */
                        if (done || now - last_present < (uint64_t)(period * pace_gap)) { skip_q++; continue; }
                    } else if (done) {   /* its own image is up: nothing older of it any more */
                        shown++; phase++;
                        pace_until = pace_until && pace_until + tick > now ? pace_until + tick : now + tick;
                        continue;
                    } else {
                        /* the GPU is still two frames or images behind most of a refresh later (a heavy
                           scene at a high resolution and rate): no in-between image. Replays queued up
                           behind each other would hold up the next game frame's execution, and with it
                           the game thread (one frame in flight): the game would slow down. */
                        uint64_t w0 = trace ? SDL_GetTicksNS() : 0;
                        ready = gs_gpu_ready(tick / 8 * 7);
                        if (trace) gpu_wait += SDL_GetTicksNS() - w0;
                        smo.tries++; smo.misses += !ready;
                        /* not ready on the last refresh before the next frame is due, by time: its
                           own image. By time t reaches 1 only when the next frame is late, so a GPU
                           that fell behind showed neither the in-between images nor the frame (a
                           third of the frames unshown, 8-30 images a second at 144 Hz); stepped by
                           refreshes the last one is t = 1 anyway. RECVX_PACE_FALLBACK=0: off. */
                        if (!ready && !(fallback && !stepped && (double)(SDL_GetTicksNS() - arrived) + 1.25 * tick * k > period)) {
                            skip_gpu++;
                            shown++; phase++;
                            pace_until = pace_until && pace_until + tick > now ? pace_until + tick : now + tick;
                            continue;
                        }
                    }
                    if (!ready) { skip_fb++; t = 1.0f; }
                }
                {   /* the name tag moves with the 3D */
                    float x, y;
                    int fl = stream_point_at(interp ? prev : NULL, cur, t, &x, &y);
                    overlay_point(fl, x, y);
                    overlay_hud(stream_hud(cur), t);   /* the HUD too: the frame's, at its t */
                }
                t0 = perf_every > 0 ? SDL_GetTicksNS() : 0;
                swap = gs_present(cur, t);
                if (perf_every > 0) {
                    perf.pres_ns += perf_ns(t0) - swap; perf.swap_ns += swap; perf.images++; perf.inb += t < 1.0f;
                    if (swap > perf.swap_max) perf.swap_max = swap;
                }
                shown++;
                if (t >= 1.0f) done = 1;
                if (t < 1.0f) n_inb++; else n_exe++;
            } else {
                n_hold++; perf.held++;
            }
            phase++;
            last_present = now;
            smo_update(now, hz);
            if (trace && (n_inb + n_exe + n_hold) % 300 == 0)
                fprintf(trace, "# in-between %u executed %u held %u skipped: queued %u gpu %u, own image instead %u, gpu wait %.1f ms, image step %d\n",
                        n_inb, n_exe, n_hold, skip_q, skip_gpu, skip_fb, gpu_wait / 1e6, k);
            if (trace) fprintf(trace, "%llu %.3f %llu %llu %llu\n", (unsigned long long)gs_frame_count(), hold ? -1.0f : t, (unsigned long long)(now / 1000),
                               (unsigned long long)(swap / 1000), (unsigned long long)executed);
            /* pace to the display refresh instead of spinning: without vsync, and with vsync when
               the swap does not wait (the offscreen driver, some compositors): presenting as fast
               as the GPU allows starved the frames themselves (RM_1310 headless: 197 -> 37 ms a
               game frame in vanilla mode). Whether the swap waits is its own duration: one that
               waits blocks for part of a refresh on average. Presents start one refresh apart
               (the wait is the stream_pop above), so every image, in-between, held or not, is shown
               for one refresh. */
            {   /* on a fixed grid (a late present does not shift the following ones) */
                swap_avg += ((double)swap - swap_avg) / 8;
                if (g_config.vsync && swap_avg >= tick / 8 && hz == display_hz()) pace_until = 0;   /* limited: always paced */
                else pace_until = pace_until && pace_until + tick > now ? pace_until + tick : now + tick;
            }
        }
    }
}
