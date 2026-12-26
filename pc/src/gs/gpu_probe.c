/* Recommended settings' render-thread side (pc/src/host/recommend.h): the GPU measurement (gs_gpu_probe), a fresh
   install's detection at the first start (recommend_first_start), the measurement and the report's system lines on the
   game thread's request (recommend_poll: the benchmark and SETTINGS' "Recommended Settings", pc/glue/bench_glue.c).

   gs_gpu_probe: an off-screen 1920 x 1080 target, a full-screen pass of 8 texture reads and a little arithmetic per
   pixel (about what the game's scene, FXAA and the replays cost a pixel), drawn in batches until a batch takes 15 ms
   of wall time between two glFinish (the same on every GL and GLES driver: no timer queries needed), the fastest of
   five batches: GPU ms per million pixels. Under a second on a phone, a few ms on a desktop GPU. The GL state it
   touches is put back as it was (the game's renderer keeps no copies of bound state, but the on-demand probe runs
   between its frames). */
#include "../render/gl_loader.h"
#include "../host/recommend.h"
#include "../ps2_platform.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

unsigned int gs_gl_compile(const char* vs, const char* fs);   /* gs_gl.c */
extern SDL_Window* g_window;
extern int g_gles;
void config_save(void);

int g_bench_hold, g_bench_buttons, g_bench_save_skipped;

#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_ACTIVE_TEXTURE 0x84E0
#define GL_TEXTURE0 0x84C0
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_VIEWPORT 0x0BA2
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_FRAMEBUFFER_COMPLETE_ 0x8CD5
#ifndef GL_TRIANGLE_STRIP
#define GL_TRIANGLE_STRIP 0x0005
#endif
#ifndef GL_TEXTURE_MAG_FILTER
#define GL_TEXTURE_MAG_FILTER 0x2800
#endif
#ifndef GL_TEXTURE_WRAP_S
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#endif
#ifndef GL_REPEAT
#define GL_REPEAT 0x2901
#endif
#define PROBE_W 1920
#define PROBE_H 1080

static const char* probe_vs =
    "#version 330 core\n"
    "out vec2 v_uv;\n"
    "void main(){\n"
    "  vec2 c = vec2((gl_VertexID & 1) != 0 ? 1.0 : 0.0, (gl_VertexID & 2) != 0 ? 1.0 : 0.0);\n"
    "  v_uv = c;\n"
    "  gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";
static const char* probe_fs =
    "#version 330 core\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_k;\n"
    "in vec2 v_uv;\n"
    "out vec4 o;\n"
    "void main(){\n"
    "  vec4 c = vec4(0.0);\n"
    "  for (int i = 0; i < 8; i++) {\n"
    "    vec2 d = vec2(float(i) * 0.0031 + u_k, float(7 - i) * 0.0017);\n"
    "    vec4 t = texture(u_tex, v_uv * 3.7 + d);\n"
    "    c += t * (0.4 + 0.1 * float(i)) + vec4(dot(t.rgb, vec3(0.299, 0.587, 0.114)) * 0.05);\n"
    "  }\n"
    "  o = c * 0.08;\n"
#ifdef __APPLE__   /* Apple's GPUs shade only the last of several opaque passes over a pixel (1024 passes took as long as
                      one): not with a discard in the shader, though it never happens */
    "  if (c.a < 0.0) discard;\n"
#endif
    "}\n";

double gs_gpu_probe(void)
{
    static GLuint prog, vao;
    static GLint u_k;
    GLint fbo = 0, rfbo = 0, cur = 0, va = 0, vp[4] = { 0 }, tex = 0, act = 0, mask[4] = { 1, 1, 1, 1 }, blend = 0, sc = 0, dt = 0;
    GLuint t[2] = { 0, 0 }, fb = 0;
    unsigned char* px;
    double best = -1;
    int n = 4;
    if (!glGenFramebuffers || !glFinish || !glGetIntegerv) return -1;
    while (glGetError()) {}
    /* the state the game's renderer may have bound */
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &rfbo);
    glGetIntegerv(GL_CURRENT_PROGRAM, &cur); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &va); glGetIntegerv(GL_VIEWPORT, vp);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &act);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    glGetIntegerv(GL_COLOR_WRITEMASK, mask);
    glGetIntegerv(GL_BLEND, &blend); glGetIntegerv(GL_SCISSOR_TEST, &sc); glGetIntegerv(GL_DEPTH_TEST, &dt);
    if (!prog) {   /* (kept for a later probe; the game's own shaders need the same GLSL 3.30 / ES 3.00) */
        prog = gs_gl_compile(probe_vs, probe_fs);
        glGenVertexArrays(1, &vao);
        u_k = glGetUniformLocation(prog, "u_k");
    }

    px = malloc(512 * 512 * 4);
    if (px) for (int i = 0; i < 512 * 512 * 4; i++) px[i] = (unsigned char)((i * 2654435761u) >> 24);   /* (noise: no cache-friendly flat colour) */
    glGenTextures(2, t);
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 512, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    free(px);
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, PROBE_W, PROBE_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glGenFramebuffers(1, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, fb);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t[1], 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE_) {
        uint64_t start = SDL_GetTicksNS();
        glViewport(0, 0, PROBE_W, PROBE_H);
        glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glUseProgram(prog);
        glUniform1i(glGetUniformLocation(prog, "u_tex"), 0);
        glBindVertexArray(vao);
        glBindTexture(GL_TEXTURE_2D, t[0]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);   /* (warm-up: the driver's first-use work) */
        glFinish();
        for (int rep = 0; rep < 5 && SDL_GetTicksNS() - start < 1500000000ull; ) {
            uint64_t t0, dt_ns;
            glFinish();
            t0 = SDL_GetTicksNS();
            for (int i = 0; i < n; i++) { glUniform1f(u_k, (float)i * 0.001f); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
            glFinish();
            dt_ns = SDL_GetTicksNS() - t0;
            if (dt_ns < 15000000ull && n < 1024) { n *= 2; continue; }   /* too short to time: a bigger batch */
            {
                double ms = dt_ns / 1e6 / n / (PROBE_W * PROBE_H / 1e6);
                if (best < 0 || ms < best) best = ms;
            }
            rep++;
        }
        if (glGetError()) best = -1;
    }
    /* put back */
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)rfbo);
    glDeleteFramebuffers(1, &fb);
    glDeleteTextures(2, t);
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    glActiveTexture((GLenum)act);
    glUseProgram((GLuint)cur);
    glBindVertexArray((GLuint)va);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glColorMask((GLboolean)mask[0], (GLboolean)mask[1], (GLboolean)mask[2], (GLboolean)mask[3]);
    if (blend) glEnable(GL_BLEND);
    if (sc) glEnable(GL_SCISSOR_TEST);
    if (dt) glEnable(GL_DEPTH_TEST);
    host_log("recommend: GPU probe %.4f ms per million pixels (batches of %d passes at %dx%d)\n", best, n, PROBE_W, PROBE_H);
    return best;
}

/* ---------------------------------------------------------------- settings */
void rec_get(RecVals* v)
{
    v->aa = g_config.anti_aliasing; v->rate = g_config.interp_rate;
    v->adapt = g_config.interp_adaptive; v->dyn_res = g_config.dyn_res; v->hd = g_config.hd_textures;
}

int* rec_var(int i)
{
    int* const v[RK_N] = { &g_config.anti_aliasing, &g_config.interp_rate, &g_config.interp_adaptive,
                           &g_config.dyn_res, &g_config.hd_textures };
    return i >= 0 && i < RK_N ? v[i] : NULL;
}

int rec_set(int mask, const RecVals* v)
{
    int* dst[RK_N];
    const int src[RK_N] = { v->aa, v->rate, v->adapt, v->dyn_res, v->hd };
    int changed = 0;
    for (int i = 0; i < RK_N; i++) dst[i] = rec_var(i);
    for (int i = 0; i < RK_N; i++)
        if ((mask >> i & 1) && *dst[i] != src[i]) { host_log("recommend: %s %d -> %d\n", rec_keys[i], *dst[i], src[i]); *dst[i] = src[i]; changed++; }
    return changed;
}

/* the display the game will most likely fill (the window's display at its desktop mode: fullscreen), Auto's scale there
   (gs_gl.c auto_scale: Android at most 2x), the refresh, Frame Rate Limit */
void rec_input_now(RecInput* in, double probe)
{
    static const int caps[] = { 0, 30, 60, 90, 120, 144 };   /* (render.c fps_limits) */
    const SDL_DisplayMode* m = g_window ? SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(g_window)) : NULL;
    int h = m ? m->h : 1080, cap = 8, s;
    const char* e = SDL_getenv("RECVX_AUTO_SCALE_MAX");
#ifdef RECVX_MOBILE
    cap = 2;
#endif
    if (e && SDL_atoi(e) >= 1 && SDL_atoi(e) <= 8) cap = SDL_atoi(e);
#ifdef __APPLE__
    if (m) h = (int)(h * m->pixel_density);   /* (points; the window draws in pixels, host.c WINDOW_HIDPI) */
#endif
    if (m && m->w < m->h) h = m->w;   /* (a phone held upright reports its portrait size; the game plays landscape) */
    s = (int)(h / 448.0 + 0.5);
    in->probe = probe;
    in->scale = s < 1 ? 1 : s > cap ? cap : s;
    in->hz = m && m->refresh_rate > 1.0f ? m->refresh_rate : 60.0;
    if (SDL_getenv("RECVX_DISPLAY_HZ") && SDL_atof(SDL_getenv("RECVX_DISPLAY_HZ")) > 1) in->hz = SDL_atof(SDL_getenv("RECVX_DISPLAY_HZ"));   /* (test aid, render.c) */
    in->fps_cap = g_config.fps_limit > 0 && g_config.fps_limit < 6 ? caps[g_config.fps_limit] : 0;
    in->interp = g_config.interpolate;
    in->deband = g_config.dithering == 2;
}

/* a fresh install (g_rec_mask, config_load): measured and set before the game starts. Not in the headless test runs
   (the offscreen video driver or scripted input: their fresh save folders must keep the built-in defaults, identity_check
   and the menu checks compare against them); RECVX_DETECT=1 runs it there too, =0 never */
void recommend_first_start(void)
{
    const char* e = SDL_getenv("RECVX_DETECT");
    const char* drv = SDL_GetCurrentVideoDriver();
    RecInput in;
    RecVals cur, rec;
    char why[160];
    int mask = g_rec_mask;
    g_rec_mask = 0;
    if (!mask) return;
    if (e ? *e != '1' : (SDL_getenv("RECVX_INPUT") || (drv && (!strcmp(drv, "offscreen") || !strcmp(drv, "dummy"))))) {
        host_log("recommend: first start, detection skipped (%s)\n", e ? "RECVX_DETECT" : "a test run");
        return;
    }
    rec_input_now(&in, gs_gpu_probe());
    rec_get(&cur);
    rec_decide(&in, &cur, &rec, why, sizeof(why));
    host_log("recommend: first start (keys %#x): %s; display %dx auto, %.0f Hz\n", (unsigned)mask, why, in.scale, in.hz);
    rec_set(mask, &rec);
    config_save();   /* (main thread, before the game thread: as config_load's first save) */
}

/* ---------------------------------------------------------------- the game thread's requests */
static int probe_req, probe_done;
static RecInput probe_in;
static int info_req, info_done;
static char info[2048];

void rec_probe_request(void) { __atomic_store_n(&probe_done, 0, __ATOMIC_RELEASE); __atomic_store_n(&probe_req, 1, __ATOMIC_RELEASE); }
int rec_probe_ready(RecInput* in)
{
    if (!__atomic_load_n(&probe_done, __ATOMIC_ACQUIRE)) return 0;
    *in = probe_in;
    return 1;
}
void rec_sysinfo_request(void) { __atomic_store_n(&info_req, 1, __ATOMIC_RELEASE); }
const char* rec_sysinfo(void) { return __atomic_load_n(&info_done, __ATOMIC_ACQUIRE) ? info : NULL; }

extern const char* gs_gl_desc(void);   /* gs_gl.c: "renderer / version" */

static void cpu_name(char* out, int n)
{
    snprintf(out, (size_t)n, "unknown");
#ifdef _WIN32
    if (getenv("PROCESSOR_IDENTIFIER")) snprintf(out, (size_t)n, "%s", getenv("PROCESSOR_IDENTIFIER"));
#elif defined(__APPLE__)
    {
        size_t len = (size_t)n;
        if (sysctlbyname("machdep.cpu.brand_string", out, &len, NULL, 0)) snprintf(out, (size_t)n, "unknown");
    }
#else
    {
        FILE* f = fopen("/proc/cpuinfo", "r");
        char l[256];
        while (f && fgets(l, sizeof(l), f)) {
            char* c = strchr(l, ':');
            if (c && (!strncmp(l, "model name", 10) || !strncmp(l, "Hardware", 8))) {
                c += 1 + strspn(c + 1, " \t");
                c[strcspn(c, "\r\n")] = 0;
                snprintf(out, (size_t)n, "%s", c);
                if (!strncmp(l, "model name", 10)) break;
            }
        }
        if (f) fclose(f);
    }
#endif
}

static void os_name(char* out, int n)
{
#if defined(__ANDROID__)
    char model[PROP_VALUE_MAX] = "", maker[PROP_VALUE_MAX] = "", soc[PROP_VALUE_MAX] = "";
    __system_property_get("ro.product.model", model);
    __system_property_get("ro.product.manufacturer", maker);
    __system_property_get("ro.soc.model", soc);
    snprintf(out, (size_t)n, "Android (API %d), %s %s%s%s", SDL_GetAndroidSDKVersion(), maker, model, soc[0] ? ", SoC " : "", soc);
#elif defined(_WIN32)
    snprintf(out, (size_t)n, "Windows");
#elif defined(__APPLE__)
    char rel[64] = "";
    size_t len = sizeof(rel);
    if (sysctlbyname("kern.osproductversion", rel, &len, NULL, 0)) rel[0] = 0;
    snprintf(out, (size_t)n, "%s %s", SDL_GetPlatform(), rel);
#else
    char rel[128] = "";
    FILE* f = fopen("/proc/sys/kernel/osrelease", "r");
    if (f) { if (!fgets(rel, sizeof(rel), f)) rel[0] = 0; fclose(f); }
    rel[strcspn(rel, "\r\n")] = 0;
    snprintf(out, (size_t)n, "%s %s", SDL_GetPlatform(), rel);
#endif
}

static void fill_info(void)
{
    char cpu[160], os[200];
    const SDL_DisplayMode* d = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(g_window));
    int ww = 0, wh = 0;
    SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
    cpu_name(cpu, sizeof(cpu));
    os_name(os, sizeof(os));
    snprintf(info, sizeof(info),
             "- Version: recvx-enhanced-port %s (%d-bit, %s)\n- OS: %s\n- CPU: %s, %d logical cores, %d MB RAM\n- GPU: %s (%s)\n"
             "- Display: %dx%d at %.2f Hz; window %dx%d (%s)\n",
             RECVX_VERSION, (int)sizeof(void*) * 8,
#if defined(__aarch64__)
             "arm64",
#elif defined(__x86_64__)
             "x86_64",
#else
             "x86",
#endif
             os, cpu, SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM(), gs_gl_desc(), g_gles ? "OpenGL ES" : "OpenGL",
             d ? d->w : 0, d ? d->h : 0, d ? d->refresh_rate : 0.0, ww, wh, g_config.fullscreen ? "fullscreen" : "windowed");
}

static int exit_req;
void rec_exit_request(void) { __atomic_store_n(&exit_req, 1, __ATOMIC_RELEASE); }

void recommend_poll(void)
{
    if (__atomic_load_n(&exit_req, __ATOMIC_ACQUIRE)) exit(0);
    if (__atomic_exchange_n(&probe_req, 0, __ATOMIC_ACQ_REL)) {
        rec_input_now(&probe_in, gs_gpu_probe());
        __atomic_store_n(&probe_done, 1, __ATOMIC_RELEASE);
    }
    if (__atomic_exchange_n(&info_req, 0, __ATOMIC_ACQ_REL)) {
        fill_info();
        __atomic_store_n(&info_done, 1, __ATOMIC_RELEASE);
    }
}

/* ---------------------------------------------------------------- the benchmark's files */
void rec_report_folder(char* folder, int n, char* stamp, int sn, char* when, int wn)
{
    SDL_Time now = 0;
    SDL_DateTime dt;
    char* cwd = SDL_GetCurrentDirectory();   /* the data folder (host.c home_dir; Android: the app's folder), with its separator */
    memset(&dt, 0, sizeof(dt));
    SDL_GetCurrentTime(&now);
    SDL_TimeToDateTime(now, &dt, true);
    snprintf(stamp, (size_t)sn, "%04d%02d%02d-%02d%02d%02d", dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
    snprintf(when, (size_t)wn, "%04d-%02d-%02d %02d:%02d", dt.year, dt.month, dt.day, dt.hour, dt.minute);
    snprintf(folder, (size_t)n, "%sbenchmark", cwd ? cwd : "");
    SDL_free(cwd);
    SDL_CreateDirectory(folder);
}

static void clip_main(void* text) { SDL_SetClipboardText((const char*)text); }
void rec_clipboard(const char* text) { SDL_RunOnMainThread(clip_main, (void*)text, false); }   /* (the clipboard is the main thread's) */

static char open_url[1200];
static void open_main(void* ud)
{
    (void)ud;
    if (!SDL_OpenURL(open_url)) host_log("bench: cannot open %s (%s)\n", open_url, SDL_GetError());
}
void rec_open_folder(const char* folder)
{
    snprintf(open_url, sizeof(open_url), "file://%s%s", folder[0] == '/' ? "" : "/", folder);
    SDL_RunOnMainThread(open_main, NULL, false);
}
