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
static struct { uint64_t t0, games0, exec_ns, exec_max, pres_ns, swap_ns, swap_max, ev_ns, ev_max; unsigned execs, images, inb; } perf;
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
             "(%u in-between) | render: exec %.2f ms (worst %.1f), image %.2f ms + swap %.2f (worst %.1f), events %.2f ms (worst %.1f) | "
             "%s | smoother %d, vsync %d, %.0f Hz\n",
             (games - perf.games0) / s, (games - perf.games0) ? blocked / 1e6 / (double)(games - perf.games0) : 0.0, ndl, nlate, late_mean, late_max,
             perf.images / s, perf.inb, perf.exec_ns / 1e6 / n, perf.exec_max / 1e6, perf.images ? perf.pres_ns / 1e6 / perf.images : 0.0,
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
    unsigned skip_q = 0, skip_gpu = 0, skip_fb = 0, n_inb = 0, n_exe = 0;   /* RECVX_TRACE_PRESENT: why refreshes got no image */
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
            interp = g_config.interpolate && stream_match(cur, f);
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
               delivery jitters against vsync. Otherwise by time since arrival. */
            double n = period * 1e-9 * present_hz();
            uint64_t tick = (uint64_t)(1e9 / present_hz());
            float t;
            uint64_t swap;
            int stepped = g_config.vsync && n > 1.5 && fabs(n - floor(n + 0.5)) < 0.1;
            if (!interp) t = 1.0f;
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
                    shown++;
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
                    /* not ready on the last refresh before the next frame is due, by time: its
                       own image. By time t reaches 1 only when the next frame is late, so a GPU
                       that fell behind showed neither the in-between images nor the frame (a
                       third of the frames unshown, 8-30 images a second at 144 Hz); stepped by
                       refreshes the last one is t = 1 anyway. RECVX_PACE_FALLBACK=0: off. */
                    if (!ready && !(fallback && !stepped && (double)(SDL_GetTicksNS() - arrived) + 1.25 * tick > period)) {
                        skip_gpu++;
                        shown++;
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
            last_present = now;
            shown++;
            if (t >= 1.0f) done = 1;
            if (t < 1.0f) n_inb++; else n_exe++;
            if (trace && (n_inb + n_exe) % 300 == 0)
                fprintf(trace, "# in-between %u executed %u skipped: queued %u gpu %u, own image instead %u, gpu wait %.1f ms\n", n_inb, n_exe, skip_q, skip_gpu, skip_fb, gpu_wait / 1e6);
            if (trace) fprintf(trace, "%llu %.3f %llu %llu %llu\n", (unsigned long long)gs_frame_count(), t, (unsigned long long)(now / 1000),
                               (unsigned long long)(swap / 1000), (unsigned long long)executed);
            /* pace to the display refresh instead of spinning: without vsync, and with vsync when
               the swap does not wait (the offscreen driver, some compositors): presenting as fast
               as the GPU allows starved the frames themselves (RM_1310 headless: 197 -> 37 ms a
               game frame in vanilla mode). Whether the swap waits is its own duration: one that
               waits blocks for part of a refresh on average. Presents start one refresh apart
               (the wait is the stream_pop above), so every image, in-between or not, is shown
               for one refresh. */
            {   /* on a fixed grid (a late present does not shift the following ones) */
                swap_avg += ((double)swap - swap_avg) / 8;
                if (g_config.vsync && swap_avg >= tick / 8 && present_hz() == display_hz()) pace_until = 0;   /* limited: always paced */
                else pace_until = pace_until && pace_until + tick > now ? pace_until + tick : now + tick;
            }
        }
    }
}
