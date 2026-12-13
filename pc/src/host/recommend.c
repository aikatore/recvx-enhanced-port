/* Recommended graphics settings: which recvx.ini keys a first start may set (the marker rules, recommend.h), and the
   model that turns one GPU measurement into settings. Pure (no SDL, no game state): ctest "recommend" runs it alone;
   the measurement and the settings themselves are gs/gpu_probe.c's.

   The model (docs/DEV_TOOLS.md "Recommended settings"): the performance catalogue's controlled A/B on the AMD iGPU
   (/work perf catalogue milestone 5: Radeon 2-CU RDNA2, 17 fixed cameras of the heaviest rooms, ms per game frame)
   measured the GPU time as linear in the internal resolution's pixels: an executed frame 0.70 + 1.007 ms per million
   pixels, an in-between image 0.555 + 0.905; FXAA adds 0.71 / 0.49 ms per million pixels, SMAA 1.21 / 1.18, Deband
   1.00 / 0.95. Another GPU is that GPU times k, k from a synthetic pass both ran (gs_gpu_probe: REF_PROBE on the
   iGPU). A game frame shows 30 executed frames a second and, with Smoother Motion, the in-between images up to the
   image rate (60 FPS rate: refresh / round(refresh / 60); Display Rate: the refresh; capped by Frame Rate Limit).
   Content moves the GPU time about +-30 % around this (rooms, cameras, enemies), an HD texture pack +15 %: the
   budgets below keep that margin. */
#include "recommend.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

const char* const rec_keys[RK_N] = { "anti_aliasing", "dithering", "interpolate_rate", "interpolate_adaptive", "dyn_res", "hd_textures" };
/* keys only the game writes (every version writes window_w, keys[]'s first; the others since their features): a file with
   one of them is the game's own, never a launcher's partial one (test_launcher_manifest: the manifest sets none) */
static const char* const ours[] = { "window_w", "fixed_cam_version", "coop_player_id", "defaults_version" };

static int key_is(const char* line, const char* key)
{
    size_t n = strlen(key);
    while (*line == ' ') line++;
    if (strncmp(line, key, n)) return 0;
    line += n;
    while (*line == ' ') line++;
    return *line == '=';
}

void rec_ini_line(const char* line, unsigned* seen)
{
    for (int i = 0; i < RK_N; i++) if (key_is(line, rec_keys[i])) *seen |= 1u << i;
    for (size_t i = 0; i < sizeof(ours) / sizeof(ours[0]); i++) if (key_is(line, ours[i])) *seen |= REC_SEEN_OURS;
}

int rec_mask_of(int have_file, unsigned seen)
{
    if (!have_file) return RK_ALL;
    if (seen & REC_SEEN_OURS) return 0;
    return RK_ALL & ~(int)seen;
}

int g_rec_mask;

/* the iGPU's probe (ms per million pixels; gs_gpu_probe on "AMD Ryzen 7 9800X3D (radeonsi, raphael_mendocino)", Mesa 26.2):
   the GPU the model's milliseconds are from */
#define REF_PROBE 0.51

static double mpx(int scale) { return 0.437 * scale * scale; }   /* 854 x 512 (widescreen with its margins) at 1x */

double rec_load(double k, int scale, int aa, int dith, int interp, int rate, double hz, int fps_cap)
{
    double p = mpx(scale), f = 0.70 + 1.007 * p, img = 0.555 + 0.905 * p, ips;
    if (aa == 1) { f += 0.71 * p; img += 0.49 * p; }
    if (aa == 2) { f += 1.21 * p; img += 1.18 * p; }
    if (dith == 2) { f += 1.00 * p; img += 0.95 * p; }
    if (hz < 30) hz = 60;
    if (!interp) ips = 30;
    else {
        int step = rate ? 1 : (int)floor(hz / 60.0 + 0.5);
        ips = hz / (step < 1 ? 1 : step);
    }
    if (fps_cap > 0 && ips > fps_cap) ips = fps_cap;
    if (ips < 30) ips = 30;
    /* every executed frame shows its own image (counted in f), the rest are in-between images */
    return k * (30.0 * f + (ips - 30.0) * img) / 1000.0;
}

/* Budgets: below FIT the settings stay as they are (or gain); above WEAK the GPU needs help. FIT leaves the content's
   +-30 % and the display's own work; RICH is what a clearly strong GPU still has after everything (Deband). */
#define FIT 0.55
#define WEAK 0.85
#define RICH 0.35

void rec_decide(const RecInput* in, const RecVals* cur, RecVals* out, char* why, int n)
{
    double k = in->probe > 0 ? in->probe / REF_PROBE : 1.0, base, load;
    int s = in->scale < 1 ? 1 : in->scale;
    *out = *cur;
    if (in->probe <= 0) {   /* no measurement: as they are (a first start: the built-in defaults, as before) */
        if (why) snprintf(why, n, "no GPU measurement: unchanged");
        return;
    }
    /* the image-quality choices follow the GPU; the safety nets (Dynamic Resolution, Adaptive Smoother Motion) and the HD
       pack are only ever added, never taken away (Android's first-start Dynamic Resolution stays) */
    out->aa = 0; out->dith = 0; out->rate = 0;
    base = rec_load(k, s, 0, 0, in->interp, 0, in->hz, in->fps_cap);
    if (base > WEAK) {   /* weak: Auto lowers its resolution while the GPU cannot keep up, fewer in-between images */
        out->dyn_res = 1;
        out->adapt = 1;
        if (rec_load(k, 1, 0, 0, in->interp, 0, in->hz, in->fps_cap) > WEAK) out->hd = 0;   /* not even 1x: no HD pack's textures either */
        if (why) snprintf(why, n, "weak GPU (k %.2f): %dx needs %.0f %%", k, s, base * 100);
        return;
    }
    if (rec_load(k, s, 2, 0, in->interp, 0, in->hz, in->fps_cap) <= FIT) out->aa = 2;
    else if (rec_load(k, s, 1, 0, in->interp, 0, in->hz, in->fps_cap) <= FIT) out->aa = 1;
    if (in->interp && in->hz > 75 && (!in->fps_cap || in->fps_cap > 75) &&   /* (a 60 FPS limit: Display Rate would add nothing) */
        rec_load(k, s, out->aa, 0, 1, 1, in->hz, in->fps_cap) <= FIT) out->rate = 1;
    if (rec_load(k, s, out->aa, 2, in->interp, out->rate, in->hz, in->fps_cap) <= RICH) out->dith = 2;
    load = rec_load(k, s, out->aa, out->dith, in->interp, out->rate, in->hz, in->fps_cap);
    if (load > 0.45) out->adapt = 1;   /* a safety net where a heavy room could run out */
    if (why) snprintf(why, n, "GPU k %.2f: %dx at %.0f Hz needs %.0f %% (base %.0f %%)", k, s, in->hz, load * 100, base * 100);
}
