/*
 * GS rasterization on OpenGL 3.3.
 *
 * Render targets: one per framebuffer (FBP/FBW/PSM) the game draws to, rendered
 * at `scale` x native resolution. Colors are stored as RGBA16F with rgb = C/255
 * and a = A/128, so GS blend factors (A/128, FIX/128, up to ~2.0) map directly
 * to GL blend factors without clamping.
 *
 * Textures: decoded from emulated GS memory (gs_mem.c) and cached per TEX0/CLUT,
 * invalidated by page write generations. A texture whose base pointer is a render
 * target samples that render target directly (render-to-texture effects, the
 * frame-blend copy in PS2_swap, ...).
 */
#include "gs.h"
#include "native.h"
#include "textures.h"
#include "hdpack.h"
#include "../host/prof.h"
#include "../host/touch.h"
#include "stream.h"
#include "../ps2_platform.h"
#include "../render/gl_loader.h"
#include "../movie/movie.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

extern SDL_Window* g_window;

/* ---------------- configuration ---------------- */
static float g_scale = 2.0f;        /* internal resolution multiplier */
static int   g_margin_x = 0;        /* extra GS pixels on each side (widescreen) */

/* ---------------- render targets ---------------- */
static int psm_is16(uint32_t psm) { return psm == PSMCT16 || psm == PSMCT16S || psm == PSMZ16 || psm == PSMZ16S; }

#define MAX_RT 16
typedef struct {
    int used;
    uint32_t fbp, fbw, psm;
    int vw, vh;            /* virtual GS size covered */
    int pw, ph;            /* physical texture size */
    GLuint tex, fbo, depth;
    uint32_t zbp;
    uint64_t last_use;
    int stale;             /* GS memory under it was overwritten by a transfer */
    int pending_reload;    /* reload from GS memory before the next draw unless it is fully overwritten */
    int has_box, bx0, by0, bx1, by1;   /* area drawn since it last mirrored GS memory (GS pixels);
                                          outside it GS memory is the authoritative copy */
    GLuint lazy;           /* not 0: what this target holds is in that framebuffer, its own texture is junk (swap_copy) */
    int zrow;              /* GS rows zrow.. are 0 across the whole width in every channel (fast_clear) */
} RenderTarget;
static RenderTarget rts[MAX_RT];
/* what the executed frame did first to each target (replay targets, below) */
enum { FIRST_NONE, FIRST_COVER, FIRST_READ };
static struct { int how, x0, y0, x1, y1; } first[MAX_RT];   /* COVER: area overwritten (physical pixels, x0..x1-1) */
static uint64_t frame_no;
static int scene_smooth, scene_dith;   /* Dithering: the 3D scene being drawn keeps its fraction; the image is dithered (gs_scene_begin) */
static uint32_t stat_prims, stat_flushes, stat_reloads, stat_decodes, stat_decode_px;
/* RECVX_GPU_TIME=2: the kind of GPU work that follows (gp_mark, below) */
enum { GP_OTHER, GP_3D_OPAQUE, GP_3D_BLEND, GP_GS_RTREAD, GP_GS_TEX, GP_GS_FLAT, GP_FINAL_COPY, GP_REPLAY_START, GP_CAPTURE,
       GP_RELOAD, GP_AA, GP_PRESENT, GP_OVERLAY, GP_CLEAR, GP_N };
void gp_mark(int cat);
/* RECVX_AB=mask (test aid, with RECVX_GPU_TIME): the optimizations in mask (1 fast clear, 8 the
   whole-target clear, 16 the capture pool, 32 same-value rewrites kept in the batch, 64 FB_ONLY
   alpha-test batches in two draws, 128 two-pass groups apart on screen sharing their draws, 256 two-pass groups
   whose texels all pass the alpha test sharing their draws) are off in
   every other 2-second log interval ("gputime: ab 0" on, "ab 1" off), so one run compares both
   under the same load. RECVX_AB_OFF=mask: off for the whole run (separate runs, pictures). */
static int ab_mask = -1, ab_never, ab_phase;
static int ab_off(int bit)
{
    if (ab_mask < 0) {
        ab_mask = SDL_getenv("RECVX_AB") ? SDL_atoi(SDL_getenv("RECVX_AB")) : 0;
        ab_never = SDL_getenv("RECVX_AB_OFF") ? SDL_atoi(SDL_getenv("RECVX_AB_OFF")) : 0;
    }
    return (ab_never & bit) || ((ab_mask & bit) && ab_phase);
}
int gs_ab_off(int bit) { return ab_off(bit); }
uint64_t gs_frame_count(void) { extern uint64_t stream_game_frames(void); return stream_game_frames(); }

/* ---------------- texture cache ---------------- */
#define MAX_TEX 512
typedef struct {
    int used;
    uint64_t tex0_key, texa;
    uint32_t clut_hash;
    uint32_t page0, page1;
    uint64_t content;   /* hash of the GS pages the texture spans */
    int w, h, amax, amin;   /* the largest and smallest alpha byte */
    GLuint tex;
    uint64_t last_use;
} TexEntry;
static TexEntry texcache[MAX_TEX];
/* texture cache is content-addressed: games stream different textures through the same
   VRAM slots, so entries are keyed on a hash of the pages they cover */
static uint64_t page_hash[512];
static uint8_t page_dirty[512];
static int page_hash_init;

static uint64_t page_hash_get(uint32_t p)
{
    if (!page_hash_init) { memset(page_dirty, 1, sizeof(page_dirty)); page_hash_init = 1; }
    if (page_dirty[p]) {
        const uint64_t* w = (const uint64_t*)(gs_mem + (size_t)p * 8192);
        uint64_t h = 0x9E3779B97F4A7C15ull ^ p;
        for (int i = 0; i < 1024; i++) { h ^= w[i]; h *= 0x100000001B3ull; h ^= h >> 29; }
        page_hash[p] = h;
        page_dirty[p] = 0;
    }
    return page_hash[p];
}

/* ---------------- batching ---------------- */
#define GROW_TO(ptr, need, cap) do { if ((need) > (cap)) { (cap) = (need) * 2 + 1024; (ptr) = realloc((ptr), (cap) * sizeof(*(ptr))); \
                                       if (!(ptr)) host_fatal("Not enough graphics memory (%zu entries).", (size_t)(cap)); } } while (0)
typedef struct {
    float x, y, z, w;     /* GS pixel position and depth; homogeneous (times w) for native 3D, else w = 1 */
    float s, t, q;
    float r, g, b, a;
    float fog;
    float clip[2];        /* native 3D: near/far clip distances (others: always inside) */
} GlVertex;

#define MAX_VERTS 65536
static GlVertex vbuf[MAX_VERTS];
static int vcount;
/* vertex stream: batches are appended and the buffer orphaned when full, so a batch never
   overwrites data the GPU may still be drawing from (no implicit sync per batch) */
#define VBO_VERTS (MAX_VERTS * 8)
static int vbo_first;
/* parts of the batch drawn from the executed frame's vertices on the GPU (svbo, a replay's
   unblended native strips, gs_draw_native_cached) instead of vbuf: batch positions
   start..start+count-1 (vbuf has a gap there), static vertex first */
typedef struct { int start, count, first; } StaticRun;
static StaticRun* sruns; static int nsruns, csruns;
static int ring_direct(void);
/* a two-pass batch's groups (gs_batch_rewrite): batch positions where the next one starts */
static int* pgrp; static int npgrp, cpgrp;
static GLenum batch_mode = GL_TRIANGLES;
extern int g_gles;   /* (below: the context is OpenGL ES) */
#ifdef __APPLE__   /* (iOS: the driver of macOS, OpenGL over Metal: vbo_put as there) */
#define APPLE_GL 1
#else
#define APPLE_GL 0
#endif
/* n vertices into the stream at vertex `at`, a part no draw has used since the buffer was last orphaned (desktop GL;
   ES puts each batch in a fresh store, gs_flush) */
static void vbo_put(int at, const GlVertex* v, int n)
{
#ifdef __APPLE__   /* (Apple's OpenGL: a glBufferSubData into a buffer in use took ~75 us, 10 ms a frame) */
    typedef void* (GLAPIENTRY *PFN_MapRange)(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);
    typedef GLboolean (GLAPIENTRY *PFN_Unmap)(GLenum target);
    static PFN_MapRange map;
    static PFN_Unmap unmap;
    void* p;
    if (!map) { map = (PFN_MapRange)SDL_GL_GetProcAddress("glMapBufferRange"); unmap = (PFN_Unmap)SDL_GL_GetProcAddress("glUnmapBuffer"); }
    p = map(GL_ARRAY_BUFFER, (GLintptr)at * (GLintptr)sizeof(GlVertex), (GLsizeiptr)n * (GLsizeiptr)sizeof(GlVertex),
            0x0002 | 0x0004 | 0x0020);   /* GL_MAP_WRITE_BIT, _INVALIDATE_RANGE_BIT, _UNSYNCHRONIZED_BIT */
    if (p) {
        memcpy(p, v, (size_t)n * sizeof(GlVertex));
        if (unmap(GL_ARRAY_BUFFER)) return;
    }
#endif
    glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)at * (GLintptr)sizeof(GlVertex), (GLsizeiptr)n * (GLsizeiptr)sizeof(GlVertex), v);
}
/* OpenGL ES with GL_EXT_buffer_storage (Adreno, Mali, Mesa): the stream is mapped once for good (persistent, coherent) and
   each batch is a memcpy into it. A glBufferData per batch cost the Adreno 710 ~30-140 us each (200-430 a frame: 12-48 ms
   of the render thread, 85-95 % of its GL time; a buffer rename that waits for the GPU), a map per batch ~0.75 ms. The
   stream is a ring of ES_RING_SECTIONS sections; leaving a section puts a fence behind its draws, and writing into a
   section again first waits for that fence (the GPU is done with what it held): a wait only when the GPU is that many
   sections (several frames) behind. Without the extension: a fresh store per batch (gs_flush). */
#define ES_RING_SECTIONS 4
_Static_assert(VBO_VERTS / ES_RING_SECTIONS >= MAX_VERTS, "a batch fits in a ring section");
static GlVertex* es_ring;   /* the mapping (NULL: no ring) */
static GLsync es_ring_fence[ES_RING_SECTIONS];
static int es_ring_next;
static int es_ring_sec;   /* the section being written. Kept, not es_ring_next / sec: a batch that ends exactly on a section's end
                             leaves es_ring_next on the next one's start, which was then taken without its fence (the GPU's
                             vertices overwritten) and, after the last section, as section 4: past the mapping, and its
                             fence stored into es_ring behind the array (0.9.0 Android crashes in busy scenes) */
static int es_ring_take(int n)   /* the first vertex of n in the ring */
{
    const int sec = VBO_VERTS / ES_RING_SECTIONS;
    int s = es_ring_sec, at;
    if (es_ring_next + n > (s + 1) * sec) {   /* into the next section */
        es_ring_fence[s] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        s = es_ring_sec = (s + 1) % ES_RING_SECTIONS;
        es_ring_next = s * sec;
        if (es_ring_fence[s]) {
            while (glClientWaitSync(es_ring_fence[s], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000) == GL_TIMEOUT_EXPIRED) {}
            glDeleteSync(es_ring_fence[s]);
            es_ring_fence[s] = NULL;
        }
    }
    at = es_ring_next;
    es_ring_next += n;
    return at;
}
/* gl_objects, the stream bound: the ring where the driver has the extension (RECVX_GLES_NOEXT=GL_EXT_buffer_storage: the
   fallback); a store made but not mapped: a new buffer *b in its place, for the fallback */
static void es_ring_init(GLuint* b)
{
    typedef void (GLAPIENTRY *PFN_BufferStorage)(GLenum target, GLsizeiptr size, const void* data, GLbitfield flags);
    typedef void* (GLAPIENTRY *PFN_MapBufferRange)(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access);
    const GLbitfield f = 0x0002 /* GL_MAP_WRITE_BIT */ | 0x0040 /* GL_MAP_PERSISTENT_BIT_EXT */ | 0x0080 /* GL_MAP_COHERENT_BIT_EXT */;
    PFN_BufferStorage storage;
    PFN_MapBufferRange map;
    es_ring = NULL;
    es_ring_next = es_ring_sec = 0;
    memset(es_ring_fence, 0, sizeof(es_ring_fence));   /* (a lost context took them along) */
    if (!gs_gl_has_ext("GL_EXT_buffer_storage")) return;
    storage = (PFN_BufferStorage)SDL_GL_GetProcAddress("glBufferStorageEXT");
    map = (PFN_MapBufferRange)SDL_GL_GetProcAddress("glMapBufferRange");
    if (!storage || !map) return;
    storage(GL_ARRAY_BUFFER, VBO_VERTS * sizeof(GlVertex), NULL, f);
    es_ring = map(GL_ARRAY_BUFFER, 0, VBO_VERTS * sizeof(GlVertex), f);
    if (!es_ring) {   /* (an immutable store takes no glBufferData) */
        void (GLAPIENTRY *del)(GLsizei n, const GLuint* bufs) = (void (GLAPIENTRY *)(GLsizei, const GLuint*))SDL_GL_GetProcAddress("glDeleteBuffers");
        glBindBuffer(GL_ARRAY_BUFFER, 0);   /* (gl_loader's bind tracking: the new name may be the old one) */
        if (del) del(1, b);
        glGenBuffers(1, b);
        glBindBuffer(GL_ARRAY_BUFFER, *b);
    }
    host_log("gl: OpenGL ES: vertex stream %s\n", es_ring ? "mapped for good (GL_EXT_buffer_storage)" : "NOT mapped: a store per batch");
}
static int batch_full_cover; /* batch is a single opaque sprite covering x 0..fbw*64, y 0..>=448 */
static int batch_sprite_first; /* batch starts with a sprite, no alpha test, no FBMSK (rt_first_draw) */

typedef struct {
    uint64_t prim;      /* attribute bits of PRIM */
    GsContext ctx;
    uint64_t texa, fogcol, pabe, colclamp;
    uint32_t epoch;     /* gs_tex_epoch when set up: a batch never spans a change (replay resources) */
} DrawState;
static DrawState batch_state;
static int batch_valid;

static GLuint vao, vbo, present_vao, svao, svbo;
/* the GS program in variants, compiled at start: the shader with only the branches a draw takes
   (V_ATEST alpha test, V_TEX texture, V_REGION region clamp/repeat, V_FOG fog; Dithering's finer
   colour, gs_scene_begin: V_SMOOTH the 3D scene, V_RTMIX a render-target read while dithering;
   compiled at start with the setting on, else a family of 16 at once when first used). Without the alpha
   test the shader has no discard, so the GPU tests depth before shading (hidden pixels cost
   nothing); the others save the work and registers of the branches. The arithmetic of a taken
   branch is the same in every variant. */
enum { V_ATEST = 1, V_TEX = 2, V_REGION = 4, V_FOG = 8, V_SMOOTH = 16, V_RTMIX = 32, NPROG = 64 };
typedef struct { GLint rt_size, rt_margin, tme, tfx, tcc, fst, texsize, fge, fogcol, ate, atst, aref,
                 tex, tex_alpha_scale, texofs, premul, zscale, clamp_mode, clamp_vals, afail_pass, rt16; } ProgUni;
static GLuint progs[NPROG];
static ProgUni pu[NPROG], *pcur = &pu[0];
static GLuint present_progs[2];   /* without, with DITH */
static GLint up_tex[2], up_rect[2], up_pic[2], up_ss[2];

static const char* vs_src =
    "#version 330 core\n"
    "layout(location=0) in vec4 a_pos;\n"
    "layout(location=1) in vec3 a_stq;\n"
    "layout(location=2) in vec4 a_col;\n"
    "layout(location=3) in float a_fog;\n"
    "layout(location=4) in vec2 a_clip;\n"
    "uniform vec2 u_rt_size; uniform float u_rt_margin; uniform float u_zscale;\n"
    /* everything perspective-correct: for GS vertices w = 1, so that is the GS's screen-space
       interpolation; native 3D triangles stay whole where VU1 would have cut them at the guard
       band, and screen-linear colour/fog across a triangle reaching far off-screen near the
       camera is wrong (walls came out fully fogged in third-person view) */
    "out vec3 v_stq; out vec4 v_col; out float v_fog;\n"
    "void main(){\n"
    "  float w = a_pos.w;\n"
    "  vec2 p = (vec2(a_pos.x + u_rt_margin * w, a_pos.y) / u_rt_size) * 2.0 - w;\n"
    "  gl_Position = vec4(p, a_pos.z * u_zscale * 2.0 - w, w);\n"
    "  gl_ClipDistance[0] = a_clip.x; gl_ClipDistance[1] = a_clip.y;\n"
    "  v_stq = a_stq; v_col = a_col; v_fog = a_fog;\n"
    "}\n";

static const char* fs_src =   /* (after "#version" and the variant's #defines) */
    "in vec3 v_stq; in vec4 v_col; in float v_fog;\n"
    "uniform sampler2D u_tex;\n"
    "uniform int u_tme, u_tfx, u_tcc, u_fst, u_fge, u_ate, u_atst, u_premul, u_afail_pass;\n"
    "uniform float u_aref, u_tex_alpha_scale;\n"
    "uniform vec2 u_texsize; uniform vec4 u_texofs; uniform vec4 u_fogcol;\n"
    "uniform ivec4 u_clamp_mode; uniform vec4 u_clamp_vals; uniform vec4 u_rt16;\n"
    "layout(location=0) out vec4 o_col;\n"
    "vec2 wrap(vec2 tc){\n"
    "  vec2 t = tc;\n"
    "#if REGION\n"
    "  if (u_clamp_mode.x == 2) t.x = clamp(t.x, u_clamp_vals.x, u_clamp_vals.y + 0.999);\n"
    "  if (u_clamp_mode.y == 2) t.y = clamp(t.y, u_clamp_vals.z, u_clamp_vals.w + 0.999);\n"
    "  if (u_clamp_mode.x == 3) t.x = float((int(floor(t.x)) & int(u_clamp_vals.x)) | int(u_clamp_vals.y)) + fract(t.x);\n"
    "  if (u_clamp_mode.y == 3) t.y = float((int(floor(t.y)) & int(u_clamp_vals.z)) | int(u_clamp_vals.w)) + fract(t.y);\n"
    "#endif\n"
    "  return t;\n"
    "}\n"
    "void main(){\n"
    "  vec4 c = v_col * 255.0;\n"     /* GS 0..255 integer domain */
    "#if SMOOTH == 2\n"
    "  vec3 tfr = vec3(0.0), tsl = vec3(0.0);\n"
    "#endif\n"
    "#if TEX\n"
    "  {\n"
    "    vec2 tc = (u_fst != 0) ? v_stq.xy : (v_stq.xy / v_stq.z) * u_texsize;\n"
    "    tc = wrap(tc);\n"
    "    vec4 t = texture(u_tex, tc * u_texofs.xy + u_texofs.zw);\n"
    "    t.rgb *= 255.0; t.a *= u_tex_alpha_scale;\n"
    "    if (u_rt16.x != 0.0) {\n"                     /* render target read as 16-bit texels */
    "      t.rgb = floor(clamp(t.rgb, 0.0, 255.0) / 8.0) * 8.0;\n"
    "      t.a = (t.a >= 127.5) ? u_rt16.z : ((u_rt16.w != 0.0 && t.r + t.g + t.b == 0.0) ? 0.0 : u_rt16.y);\n"
    "    }\n"
    "#if SMOOTH == 2\n"
    "    tfr = t.rgb - floor(t.rgb + 0.07);\n"
    "    tsl = (u_tfx == 1) ? vec3(1.0) : c.rgb / 128.0;\n"
    "#endif\n"
    "    vec4 r;\n"
    "    if (u_tfx == 0) { r.rgb = t.rgb * c.rgb / 128.0; r.a = (u_tcc != 0) ? t.a * c.a / 128.0 : c.a; }\n"
    "    else if (u_tfx == 1) { r.rgb = t.rgb; r.a = (u_tcc != 0) ? t.a : c.a; }\n"
    "    else if (u_tfx == 2) { r.rgb = t.rgb * c.rgb / 128.0 + c.a; r.a = (u_tcc != 0) ? t.a + c.a : c.a; }\n"
    "    else { r.rgb = t.rgb * c.rgb / 128.0 + c.a; r.a = (u_tcc != 0) ? t.a : c.a; }\n"
    "    c = min(r, vec4(255.0));\n"
    "  }\n"
    "#endif\n"
    "#if FOG\n"
    "  { float f = clamp(v_fog, 0.0, 255.0); c.rgb = (f * c.rgb + (255.0 - f) * u_fogcol.rgb) / 256.0;\n"
    "#if SMOOTH == 2\n"
    "    tsl *= f / 256.0;\n"
    "#endif\n"
    "  }\n"
    "#endif\n"
    /* SMOOTH (Dithering, gs_scene_begin; a variant, so the GPU branches on nothing more): 0 the GS's
       truncation to whole levels (also the 2D over a dithered scene). 1 (the 3D scene):
       a value between two levels keeps its fraction, half a level lower, so a gradient runs through
       the middle of the steps the truncation makes (the same brightness on average); a whole value
       stays. 2 (a draw reading a render target, e.g. the display copy): the texel's fraction from 1
       blends the results of its two levels, each as the GS computes it (a whole texel: as 0, with
       the 16F target's rounding of k/255 below k snapped back to k). Alpha, which tests compare,
       stays whole. */
    "#if SMOOTH == 1\n"
    "  c.a = floor(c.a + 0.0001);\n"
    "  c.rgb = mix(max(c.rgb - 0.5, 0.0), floor(c.rgb + 0.0001), lessThan(abs(c.rgb - floor(c.rgb + 0.5)), vec3(0.001)));\n"
    "#elif SMOOTH == 2\n"
    "  c.a = floor(c.a + 0.0001);\n"
    "  c.rgb = mix(floor(c.rgb - tfr * tsl + 0.0001), floor(c.rgb + (1.0 - tfr) * tsl + 0.0001), tfr * step(0.07, tfr));\n"
    "#else\n"
    "  c = floor(c + 0.0001);\n"
    "#endif\n"
    "#if ATEST\n"
    "  if (u_ate != 0) {\n"
    "    bool pass = true;\n"
    "    if (u_atst == 0) pass = false;\n"
    "    else if (u_atst == 2) pass = c.a < u_aref;\n"
    "    else if (u_atst == 3) pass = c.a <= u_aref;\n"
    "    else if (u_atst == 4) pass = c.a == u_aref;\n"
    "    else if (u_atst == 5) pass = c.a >= u_aref;\n"
    "    else if (u_atst == 6) pass = c.a > u_aref;\n"
    "    else if (u_atst == 7) pass = c.a != u_aref;\n"
    "    if (u_afail_pass == 0 && !pass) discard;\n"
    "    if (u_afail_pass == 1 && pass) discard;\n"
    "  }\n"
    "#endif\n"
    "  float as = c.a / 128.0;\n"
    "  vec3 rgb = c.rgb / 255.0;\n"
    "  if (u_premul == 1) rgb *= (1.0 + as);\n"
    "  else if (u_premul == 2) rgb *= as;\n"
    "  o_col = vec4(rgb, as);\n"
    "}\n";

static const char* present_vs =
    "#version 330 core\n"
    "uniform vec4 u_rect;\n"
    "out vec2 v_uv;\n"
    "void main(){\n"
    "  vec2 c = vec2((gl_VertexID & 1) != 0 ? 1.0 : 0.0, (gl_VertexID & 2) != 0 ? 1.0 : 0.0);\n"
    "  v_uv = vec2(mix(u_rect.x, u_rect.z, c.x), mix(u_rect.y, u_rect.w, c.y));\n"
    "  gl_Position = vec4(c.x * 2.0 - 1.0, 1.0 - c.y * 2.0, 0.0, 1.0);\n"
    "}\n";
/* u_pic: picture calibration (brightness offset, contrast, 1 / gamma, on); off at the neutral
   values, so the image is the same as without it. gs_picture is the same on the CPU.
   u_ss: taps across and down, the step between them (draw_display): one bilinear tap per window
   pixel while the picture is enlarged or reduced by up to 1.5; above that (an Internal Resolution above the window), an even
   grid over the pixel's footprint, so every texel counts (supersampling) instead of a bilinear
   sample of every few.
   DITH (Dithering, a frame with a 3D scene: gs_scene_begin; the second program): a threshold per
   window pixel (interleaved gradient noise, Jimenez 2014: evenly spread, no visible grid), fixed on the screen (no crawl, the same in in-between images), rounds the fraction a 3D
   draw kept (SMOOTH) up or down, so the gradient between two 8-bit levels shows as a fine
   pattern instead of a step. A pixel already on an 8-bit level before the calibration (text, menus,
   2D, flat colours: integer GS output) is written as without it. */
static const char* present_fs =   /* (after "#version" and DITH) */
    "in vec2 v_uv; uniform sampler2D u_tex; uniform vec4 u_pic, u_ss; out vec4 o;\n"
    "void main(){\n"
    "  vec3 c = vec3(0.0);\n"
    "  int nx = int(u_ss.x), ny = int(u_ss.y);\n"
    "  for (int j = 0; j < ny; j++)\n"
    "    for (int i = 0; i < nx; i++)\n"
    "      c += clamp(texture(u_tex, v_uv + vec2(float(i) - 0.5 * float(nx - 1), float(j) - 0.5 * float(ny - 1)) * u_ss.zw).rgb, 0.0, 1.0);\n"
    "  c /= float(nx * ny);\n"
    "#if DITH\n"
    "  vec3 lv = abs(c * 255.0 - floor(c * 255.0 + 0.5));\n"   /* off an 8-bit level (16F keeps k/255 to 0.07) */
    "#endif\n"
    "  if (u_pic.w != 0.0) c = clamp((pow(c, vec3(u_pic.z)) - 0.5) * u_pic.y + 0.5 + u_pic.x, 0.0, 1.0);\n"
    "#if DITH\n"
    "  float t = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));\n"
    "  c = mix(c, floor(c * 255.0 + t) / 255.0, step(0.1, lv));\n"
    "#endif\n"
    "  o = vec4(c, 1.0);\n"
    "}\n";

static int picture(float* b, float* k, float* ig)
{
    *b = g_config.brightness / 200.0f; *k = g_config.contrast / 100.0f; *ig = 10.0f / (g_config.gamma > 0 ? g_config.gamma : 10);
    return g_config.brightness != 0 || g_config.contrast != 100 || g_config.gamma != 10;
}
float gs_picture(float c)
{
    float b, k, ig;
    if (!picture(&b, &k, &ig)) return c;
    c = (SDL_powf(c, ig) - 0.5f) * k + 0.5f + b;
    return c < 0 ? 0 : c > 1 ? 1 : c;
}

/* ---------------- OpenGL ES 3.0 (docs/ARCHITECTURE.md "OpenGL ES") ----------------
   One renderer for both: the shaders are written for GLSL 3.30 and rewritten for ES at compile
   time (es_source), the few calls ES lacks have an ES branch; on desktop GL nothing changes. */
#define GL_RGBA16F 0x881A
#define GL_HALF_FLOAT 0x140B
/* Render targets are RGBA8 while Dithering is off: half the bytes of RGBA16F for every draw, copy and filter. What 16F
   holds beyond them: colours between two 8-bit levels (only Dithering keeps those) and values above 1. A colour above 1
   the GS clamps after each draw, as RGBA8 does. A source alpha above 128 blends as 128; in the 541 cutscenes it occurs
   only in Cs*As + Cd (exact: the shader multiplies, apply_blend) and in (Cs - Cd)*As + Cd (untextured fades, which are
   at Cs there, and one texture family at up to 135). No blend uses the destination's alpha or a FIX above 128. */
static int rt8;   /* set at a frame's start (gs_set_scale) */
#define RT_FORMAT (rt8 ? GL_RGBA8 : GL_RGBA16F)
#define RT_TYPE (rt8 ? GL_UNSIGNED_BYTE : GL_HALF_FLOAT)
#ifdef RECVX_GLES   /* (CMake RECVX_GLES, on for Android) */
#define RECVX_GLES_DEFAULT 1
#else
#define RECVX_GLES_DEFAULT 0
#endif
int g_gles;
static unsigned gl_gen;   /* +1 at each lost context (gs_gl_context_lost): GL names kept in functions are forgotten */
static int es_clipd;   /* ES: gl_ClipDistance (GL_EXT_clip_cull_distance). Without it the shaders write none: stream.c
                          native_draw clips native triangles to near/far on the CPU already (the GPU's only trim rounding) */
typedef void (GLAPIENTRY *PFN_ClearDepthf)(GLfloat d);
typedef void (GLAPIENTRY *PFN_InvalidateFramebuffer)(GLenum target, GLsizei n, const GLenum* attachments);
static PFN_ClearDepthf es_clear_depthf;
static PFN_InvalidateFramebuffer es_invalidate;   /* (ES 3.0 core: a tiled GPU need not load or store that attachment) */
static GLint es_max_tex = 2048;   /* GL_MAX_TEXTURE_SIZE */
static void GLAPIENTRY es_clear_depth(GLdouble d) { es_clear_depthf((GLfloat)d); }
int gs_gl_es_wanted(void)
{
    const char* e = SDL_getenv("RECVX_GLES");
    return e && *e ? SDL_atoi(e) != 0 : RECVX_GLES_DEFAULT;
}
int gs_gl_has_ext(const char* name)
{
    const char* off = SDL_getenv("RECVX_GLES_NOEXT");   /* test aid: extensions taken as missing (a list), to try the fallbacks */
    return !(off && SDL_strstr(off, name)) && SDL_GL_ExtensionSupported(name);
}
/* a GLSL 3.30 source for GLSL ES 3.00: its "#version 330 core" line becomes the ES header (highp everywhere: the GS
   arithmetic works on 0..255 with fractions of 0.0001, mediump floats have 11 bits), points get size 1 (ES leaves an
   unwritten gl_PointSize undefined, desktop GL draws 1 pixel), gl_ClipDistance goes without its extension */
static char* es_source(const char* src)
{
    static const char v330[] = "#version 330 core\n";
    const char* body = strncmp(src, v330, sizeof(v330) - 1) ? src : src + sizeof(v330) - 1;
    const char* pos = strstr(body, "gl_Position");
    size_t n = strlen(body) + 256;
    char* o = malloc(n), *q;
    if (!o) host_fatal("Not enough memory for the graphics effects.");
    SDL_snprintf(o, n, "#version 300 es\n%sprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n%.*s%s%s",
                 es_clipd ? "#extension GL_EXT_clip_cull_distance : enable\n" : "", pos ? (int)(pos - body) : (int)strlen(body), body,
                 pos ? "gl_PointSize = 1.0; " : "", pos ? pos : "");
    for (q = o; !es_clipd && (q = strstr(q, "gl_ClipDistance"));) {   /* the statement blanked, its ';' too */
        while (*q && *q != ';') *q++ = ' ';
        if (*q) *q++ = ' ';
    }
    return o;
}
/* gs_renderer_init on an ES context: what ES 3.0 lacks, and what the renderer cannot do without */
static void es_init(void)
{
    const char* v = (const char*)glGetString(GL_VERSION);
    GLuint t, f;
    GLenum st;
    GLint rtype = 0, rfmt = 0;
    if (!v || strlen(v) < 11 || v[10] < '3') host_fatal("OpenGL ES 3.0 is required (this device has %s).", v ? v : "none");
    es_clear_depthf = (PFN_ClearDepthf)SDL_GL_GetProcAddress("glClearDepthf");
    es_invalidate = (PFN_InvalidateFramebuffer)SDL_GL_GetProcAddress("glInvalidateFramebuffer");
    if (!es_clear_depthf) host_fatal("OpenGL ES 3.0 is required. Update your graphics driver.");
    gl_ClearDepth = es_clear_depth;
    es_clipd = gs_gl_has_ext("GL_EXT_clip_cull_distance");
    if (glGetIntegerv) glGetIntegerv(0x0D33 /* GL_MAX_TEXTURE_SIZE */, &es_max_tex);   /* ES 3.0 promises 2048, older Android GPUs
                                                                                        have 4096 (gs_wanted_scale caps the scale) */
    if (es_max_tex < 2048) es_max_tex = 2048;
    /* render targets are RGBA16F (blend factors up to 2.0): ES 3.2, or ES 3.0/3.1 with GL_EXT_color_buffer_half_float or
       GL_EXT_color_buffer_float. Asked of the driver itself: a small target, complete or not */
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 4, 4, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st == GL_FRAMEBUFFER_COMPLETE && glGetIntegerv) {   /* the second read type it allows (RGBA/FLOAT, read_rgba8, needs ES 3.2 or
                                                               color_buffer_float: with only half_float this may be HALF_FLOAT) */
        glGetIntegerv(0x8B9A /* GL_IMPLEMENTATION_COLOR_READ_TYPE */, &rtype);
        glGetIntegerv(0x8B9B /* GL_IMPLEMENTATION_COLOR_READ_FORMAT */, &rfmt);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &f);
    glDeleteTextures(1, &t);
    host_log("gl: OpenGL ES: 16F targets %s (ext half_float %d, float %d; read type %#x format %#x), clip distances %d, s3tc %d, bptc %d, timer queries %d\n",
             st == GL_FRAMEBUFFER_COMPLETE ? "yes" : "NO", gs_gl_has_ext("GL_EXT_color_buffer_half_float"), gs_gl_has_ext("GL_EXT_color_buffer_float"),
             (unsigned)rtype, (unsigned)rfmt,
             es_clipd, gs_gl_has_ext("GL_EXT_texture_compression_s3tc"), gs_gl_has_ext("GL_EXT_texture_compression_bptc"),
             gs_gl_has_ext("GL_EXT_disjoint_timer_query"));
    if (st != GL_FRAMEBUFFER_COMPLETE)
        host_fatal("This graphics driver cannot draw into 16-bit float textures (OpenGL ES 3.2, or GL_EXT_color_buffer_half_float), which the game needs.");
}
/* ES: the bound draw framebuffer's colour is about to be overwritten entirely: a tiled GPU need not load it first */
static void es_discard_color(void)
{
    static const GLenum a = GL_COLOR_ATTACHMENT0;
    if (g_gles && es_invalidate) es_invalidate(GL_DRAW_FRAMEBUFFER, 1, &a);
}
void gs_gl_discard_color(void) { es_discard_color(); }   /* aa.c */
/* glReadPixels as RGBA8 from a render target: ES reads 16F targets only as floats, RGBA8 ones only as bytes */
static void read_rgba8(int x, int y, int w, int h, void* out)
{
    float* f;
    uint8_t* o = out;
    if (!g_gles || rt8) { glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, out); return; }
    if (!(f = malloc((size_t)w * h * 16))) return;
    glReadPixels(x, y, w, h, GL_RGBA, GL_FLOAT, f);
    for (size_t i = 0; i < (size_t)w * h * 4; i++) o[i] = (uint8_t)(f[i] <= 0.0f ? 0 : f[i] >= 1.0f ? 255 : f[i] * 255.0f + 0.5f);
    free(f);
}

static GLuint compile(const char* vs, const char* fs)
{
    GLuint p = glCreateProgram(), s[2];
    const char* src[2] = { vs, fs };
    char* es[2] = { NULL, NULL };
    GLenum type[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    if (g_gles) for (int i = 0; i < 2; i++) src[i] = es[i] = es_source(src[i]);
    for (int i = 0; i < 2; i++) {
        GLint ok;
        s[i] = glCreateShader(type[i]);
        glShaderSource(s[i], 1, &src[i], NULL);
        glCompileShader(s[i]);
        glGetShaderiv(s[i], GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[2048]; glGetShaderInfoLog(s[i], sizeof(log), NULL, log); host_fatal("Cannot load graphics effects: %s", log); }
        glAttachShader(p, s[i]);
    }
    glLinkProgram(p);
    {
        GLint ok; glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { char log[2048]; glGetProgramInfoLog(p, sizeof(log), NULL, log); host_fatal("Cannot prepare graphics effects: %s", log); }
    }
    glDeleteShader(s[0]); glDeleteShader(s[1]);
    free(es[0]); free(es[1]);
    return p;
}

unsigned int gs_gl_compile(const char* vs, const char* fs) { return compile(vs, fs); }   /* aa.c */

static void* gl_getproc(const char* name) { return (void*)SDL_GL_GetProcAddress(name); }

static void prog_build(int v)
{
    static char fs[8192];
    if ((v & V_REGION) && !(v & V_TEX)) return;
    SDL_snprintf(fs, sizeof(fs), "#version 330 core\n#define ATEST %d\n#define TEX %d\n#define REGION %d\n#define FOG %d\n#define SMOOTH %d\n%s",
                 !!(v & V_ATEST), !!(v & V_TEX), !!(v & V_REGION), !!(v & V_FOG), v & V_RTMIX ? 2 : !!(v & V_SMOOTH), fs_src);
    progs[v] = compile(vs_src, fs);
#define U(n) pu[v].n = glGetUniformLocation(progs[v], "u_" #n)
    U(rt_size); U(rt_margin); U(tme); U(tfx); U(tcc); U(fst); U(texsize); U(fge); U(fogcol); U(ate); U(atst); U(aref);
    U(tex); U(tex_alpha_scale); U(texofs); U(premul); U(zscale); U(clamp_mode); U(clamp_vals); U(afail_pass); U(rt16);
#undef U
}

/* The driver's own messages (KHR_debug) in the log, for reports of stalls on one driver: recvx.ini gl_debug = 1 or
   RECVX_GL_DEBUG=1 (a diagnosis aid, off by default; it asks for a debug context, host.c, which may be slower). Logged
   with the time and game frame: errors, performance warnings (e.g. a shader recompiled for a new GL state), portability
   and other remarks; 2: also the notifications (some drivers send many). At most 2000 lines. */
int gs_gl_debug_wanted(void)
{
    const char* e = SDL_getenv("RECVX_GL_DEBUG");
    return e && *e ? SDL_atoi(e) : g_config.gl_debug;
}
static void GLAPIENTRY gl_debug_message(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei len, const char* msg, const void* user)
{
    static const char* const types[] = { "error", "deprecated", "undefined behaviour", "portability", "performance", "other" };
    static unsigned n;
    (void)len; (void)user;
    if (severity == 0x826B /* GL_DEBUG_SEVERITY_NOTIFICATION */ && gs_gl_debug_wanted() < 2) return;
    if (++n > 2000) { if (n == 2001) host_log("gl debug: no more messages logged\n"); return; }
    host_log("gl debug: %.3f s, game frame %llu: %s, %s (source %#x, id %u): %s\n", SDL_GetTicksNS() / 1e9, (unsigned long long)gs_frame_count(),
             type >= 0x824C && type <= 0x8251 ? types[type - 0x824C] : "other",
             severity == 0x9146 ? "high" : severity == 0x9147 ? "medium" : severity == 0x9148 ? "low" : "notification", (unsigned)source, (unsigned)id, msg);
}
static void gl_debug_setup(void)
{
    typedef void (GLAPIENTRY* DebugProc)(GLenum, GLenum, GLuint, GLenum, GLsizei, const char*, const void*);
    typedef void (GLAPIENTRY* PFN_DebugMessageCallback)(DebugProc, const void*);
    PFN_DebugMessageCallback cb = NULL;
    GLint flags = 0;
    if (!gs_gl_debug_wanted()) return;
    if (gs_gl_has_ext("GL_KHR_debug") || gs_gl_has_ext("GL_ARB_debug_output")) {
        const char* const names[] = { "glDebugMessageCallback", "glDebugMessageCallbackKHR", "glDebugMessageCallbackARB" };   /* (GL 4.3 / ES 3.2, ES ext) */
        for (int i = 0; i < 3 && !cb; i++) cb = (PFN_DebugMessageCallback)SDL_GL_GetProcAddress(names[i]);
    }
    if (!cb) { host_log("gl debug: this driver has no KHR_debug\n"); return; }
    glEnable(0x92E0 /* GL_DEBUG_OUTPUT */);
    glEnable(0x8242 /* GL_DEBUG_OUTPUT_SYNCHRONOUS: on the render thread, in the call that caused it */);
    cb(gl_debug_message, NULL);
    while (glGetError()) {}   /* (ARB_debug_output has no GL_DEBUG_OUTPUT) */
    if (glGetIntegerv) glGetIntegerv(0x821E /* GL_CONTEXT_FLAGS */, &flags);
    host_log("gl debug: the driver's messages are logged (debug context: %s)\n", flags & 2 /* GL_CONTEXT_FLAG_DEBUG_BIT */ ? "yes" : "no");
}

/* the GL functions, and whether the context is ES (gs_renderer_init, gs_gl_context_restored) */
static void gl_functions(void)
{
    const char* v;
    if (!gl_load(gl_getproc)) host_fatal("OpenGL 3.3 is required. Update your graphics driver.");
    v = (const char*)glGetString(GL_VERSION);
    g_gles = v && !strncmp(v, "OpenGL ES", 9);
    if (g_gles) es_init();
    else if (!gl_ClearDepth) host_fatal("OpenGL 3.3 is required. Update your graphics driver.");
    gl_debug_setup();
}

static void gl_objects(void);
static char gl_desc[256];
const char* gs_gl_desc(void) { return gl_desc; }   /* the log's gl: line (the benchmark report, gpu_probe.c) */
void gs_renderer_init(void)
{
    gl_functions();
    host_log("gl: %s / %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    SDL_snprintf(gl_desc, sizeof(gl_desc), "%s / %s", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));
    if (!gs_mem_selftest()) host_fatal("Graphics setup failed. Restart the game.");
    gs_reset();
    gl_objects();
    g_scale = gs_wanted_scale();
}
/* the programs and vertex arrays (gs_renderer_init, gs_gl_context_restored) */
static void gl_objects(void)
{
    for (int v = 0; v < (g_config.dithering ? NPROG : V_SMOOTH); v++) if (!(v & V_SMOOTH) || !(v & V_RTMIX)) prog_build(v);   /* (Dithering's too when on: no pause in play) */
    for (int d = 0; d < 2; d++) {
        static char fs[4096];
        SDL_snprintf(fs, sizeof(fs), "#version 330 core\n#define DITH %d\n%s", d, present_fs);
        present_progs[d] = compile(present_vs, fs);
        up_tex[d] = glGetUniformLocation(present_progs[d], "u_tex");
        up_rect[d] = glGetUniformLocation(present_progs[d], "u_rect");
        up_pic[d] = glGetUniformLocation(present_progs[d], "u_pic");
        up_ss[d] = glGetUniformLocation(present_progs[d], "u_ss");
    }

    glGenVertexArrays(1, &vao);
    glGenVertexArrays(1, &svao);
    glGenVertexArrays(1, &present_vao);
    glGenBuffers(1, &vbo);
    glGenBuffers(1, &svbo);
    for (int i = 0; i < 2; i++) {   /* the vertex stream, the executed frame's native strips */
        glBindVertexArray(i ? svao : vao);
        glBindBuffer(GL_ARRAY_BUFFER, i ? svbo : vbo);
        if (!i && g_gles) es_ring_init(&vbo);
        if (!i && !es_ring) glBufferData(GL_ARRAY_BUFFER, VBO_VERTS * sizeof(GlVertex), NULL, GL_STREAM_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (void*)offsetof(GlVertex, x));
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (void*)offsetof(GlVertex, s));
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (void*)offsetof(GlVertex, r));
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (void*)offsetof(GlVertex, fog));
        glEnableVertexAttribArray(4); glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(GlVertex), (void*)offsetof(GlVertex, clip));
    }
    glBindVertexArray(vao);
}
/* native 3D: near/far clipping by clip distances (the clip volume of the VU1 programs).
   Not GL_DEPTH_CLAMP: it disables near-plane clipping, and some drivers then drop
   triangles reaching behind the camera instead of clipping them. On for game draws only:
   the present quad and the overlay (ImGui) write no gl_ClipDistance, and enabled distances
   a shader does not write are undefined. */
static int clip_on;
static void clip_distances(int on)
{
    if (clip_on == on) return;
    if (g_gles && !es_clipd) { clip_on = on; return; }
    if (on) { glEnable(GL_CLIP_DISTANCE0); glEnable(GL_CLIP_DISTANCE1); }
    else { glDisable(GL_CLIP_DISTANCE0); glDisable(GL_CLIP_DISTANCE1); }
    clip_on = on;
}

/* ---------------- render target management ---------------- */

static struct { uint32_t zbp; int pw, ph; GLuint tex; uint64_t last; int zrow; } dz[8];   /* zrow: GS rows zrow.. hold depth 0 */
static int dz_cur;   /* dz[] of the last depth_for */
static uint64_t dz_clock;
/* the depth texture attached to each FBO: attaching it again on every flush made the driver
   revalidate the framebuffer per draw. Forgotten whenever an FBO or depth texture is deleted
   (GL reuses names). */
static struct { GLuint fbo, dt; } att[32];
static int natt;
static void fb_forget(void) { natt = 0; }
static void attach_depth(GLuint fbo, GLuint dt)
{
    int i;
    for (i = 0; i < natt && att[i].fbo != fbo; i++) {}
    if (i < natt && att[i].dt == dt) return;
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, dt, 0);
    if (i == natt) { if (natt == 32) { natt = 0; i = 0; } natt++; }
    att[i].fbo = fbo; att[i].dt = dt;
}
/* the depth texture for ZBP at this size, attached to fbo (bound, its colour target of the same size) */
static void depth_for(uint32_t zbp, GLuint fbo, int pw, int ph)
{
    int e = 0;
    dz_clock++;
    for (int i = 0; i < 8; i++) if (dz[i].tex && dz[i].zbp == zbp && dz[i].pw == pw && dz[i].ph == ph) { dz[i].last = dz_clock; dz_cur = i; attach_depth(fbo, dz[i].tex); return; }
    for (int i = 0; i < 8; i++)   /* a free one, else the least recently used */
        if (!dz[i].tex) { e = i; break; }
        else if (dz[i].last < dz[e].last) e = i;
    if (dz[e].tex) { glDeleteTextures(1, &dz[e].tex); fb_forget(); }   /* (a depth of another size would cut the draws) */
    glGenTextures(1, &dz[e].tex);
    glBindTexture(GL_TEXTURE_2D, dz[e].tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, pw, ph, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    attach_depth(fbo, dz[e].tex);
    /* cleared to depth 0 on the GPU (was undefined), so fast_clear may clear all of it. The scissor
       and depth mask are left as gs_flush, the one caller, sets both for its draw right after;
       the clear depth is fast_clear's too */
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glClearDepth(0.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    dz[e].zbp = zbp; dz[e].pw = pw; dz[e].ph = ph; dz[e].last = dz_clock; dz[e].zrow = 0; dz_cur = e;
}

static void blit_color(GLuint src_fbo, GLuint dst_fbo, int w, int h);
static GLuint rt_src(const RenderTarget* rt) { return rt->lazy ? rt->lazy : rt->fbo; }   /* to read its picture from */
static void rt_settle(RenderTarget* rt)   /* its picture into its own texture (binds framebuffers, scissor off) */
{
    GLuint f = rt->lazy;
    if (!f) return;
    rt->lazy = 0;
    blit_color(f, rt->fbo, rt->pw, rt->ph);
}
static void rt_settle_from(GLuint fbo)   /* fbo is about to change: the targets whose picture is in it */
{
    for (int i = 0; i < MAX_RT; i++) if (rts[i].used && rts[i].lazy && (rts[i].lazy == fbo || !fbo)) rt_settle(&rts[i]);
}

static RenderTarget* rt_find(uint32_t fbp, uint32_t fbw)
{
    for (int i = 0; i < MAX_RT; i++) if (rts[i].used && rts[i].fbp == fbp && rts[i].fbw == fbw) return &rts[i];
    return NULL;
}

/* initial contents from emulated GS memory (e.g. data uploaded before the first draw) */
static const float* u8_unit(void);
static void rt_load_from_mem(RenderTarget* rt)
{
    rt->has_box = 0;   /* mirrors GS memory again */
    gp_mark(GP_RELOAD);
    ntex_before_access(0, 511);
    int w = rt->vw - 2 * g_margin_x, h = rt->vh;
    float* fx = malloc((size_t)w * h * 16);
    uint32_t* px = malloc((size_t)w * h * 4);
    const float* u = u8_unit();   /* i / 255.0f, the division the pixels had */
    GLuint tmp;
    int is16 = psm_is16(rt->psm);
    gs_read_rect(is16 ? (int)rt->psm : rt->psm == PSMCT24 ? PSMCT24 : PSMCT32, rt->fbp * 32, rt->fbw, (uint32_t)w, (uint32_t)h, px);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        float* o = &fx[i * 4];
        uint32_t c = px[i];
        if (is16) {
            o[0] = u[(c & 0x1F) << 3]; o[1] = u[((c >> 5) & 0x1F) << 3]; o[2] = u[((c >> 10) & 0x1F) << 3];
            o[3] = (c & 0x8000) ? 1.0f : 0.0f;
        } else {
            o[0] = u[c & 0xFF]; o[1] = u[(c >> 8) & 0xFF]; o[2] = u[(c >> 16) & 0xFF]; o[3] = (c >> 24) / 128.0f;
        }
    }
    free(px);
    {   /* the rows loaded as 0 from the bottom up; the margins keep what they held (rt_get: 0) */
        int z = h;
        while (z > 0) {
            const float* r = &fx[(size_t)(z - 1) * w * 4];
            int k = 0;
            while (k < w * 4 && r[k] == 0.0f) k++;
            if (k < w * 4) break;
            z--;
        }
        if (z > rt->zrow) rt->zrow = z;
    }
    glGenTextures(1, &tmp);
    glBindTexture(GL_TEXTURE_2D, tmp);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, fx);
    {
        GLuint fb;
        glGenFramebuffers(1, &fb);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tmp, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rt->fbo);
        glDisable(GL_SCISSOR_TEST);   /* (the last draw's scissor would cut the blit; gs_flush sets its own) */
        glBlitFramebuffer(0, 0, w, h, (GLint)(g_margin_x * g_scale), 0, (GLint)((g_margin_x + w) * g_scale), (GLint)(h * g_scale),
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glDeleteFramebuffers(1, &fb); fb_forget();
    }
    glDeleteTextures(1, &tmp);
    free(fx);
}

static RenderTarget* rt_get(uint32_t fbp, uint32_t fbw, uint32_t psm)
{
    RenderTarget* rt = rt_find(fbp, fbw);
    if (rt) {
        rt->last_use = frame_no;
        if (rt->stale) { rt->stale = 0; rt->psm = psm; rt->pending_reload = 1; }
        return rt;
    }
    for (int i = 0; i < MAX_RT; i++) if (!rts[i].used) { rt = &rts[i]; break; }
    if (!rt) { /* evict LRU */
        rt_settle_from(0);
        rt = &rts[0];
        for (int i = 1; i < MAX_RT; i++) if (rts[i].last_use < rt->last_use) rt = &rts[i];
        glDeleteTextures(1, &rt->tex); glDeleteFramebuffers(1, &rt->fbo); fb_forget();
    }
    memset(rt, 0, sizeof(*rt));
    first[rt - rts].how = FIRST_NONE;
    rt->used = 1; rt->fbp = fbp; rt->fbw = fbw ? fbw : 1; rt->psm = psm;
    rt->vw = (int)rt->fbw * 64 + 2 * g_margin_x;
    rt->vh = 512;
    rt->pw = (int)(rt->vw * g_scale); rt->ph = (int)(rt->vh * g_scale);
    rt->last_use = frame_no;
    glGenTextures(1, &rt->tex);
    glBindTexture(GL_TEXTURE_2D, rt->tex);
    glTexImage2D(GL_TEXTURE_2D, 0, RT_FORMAT, rt->pw, rt->ph, 0, GL_RGBA, RT_TYPE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &rt->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt->tex, 0);
    glDisable(GL_SCISSOR_TEST);   /* all of it 0 (zrow): not the last draw's scissor and FBMSK (gs_flush sets its own) */
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    rt_load_from_mem(rt);
    host_log("gs: new render target FBP=%u FBW=%u PSM=%u (%dx%d)\n", fbp, rt->fbw, psm, rt->pw, rt->ph);
    return rt;
}

/* internal resolution: the configured multiplier, or (auto) enough to cover the window, with
   dyn_res at most the dynamic resolution's cap (drs_update) */
static float auto_scale(void)
{
    /* Android: at most 2x (1280x1024 and its margins, about 1080p): a phone's or tablet's window asks 3x-4x (2560x1600:
       4x, 2560x2048 targets of 8 bytes a pixel), more than its GPU's bandwidth gives at 30 frames and the display's rate.
       RECVX_AUTO_SCALE_MAX (test aid): another cap */
    static float cap;
    int ww, wh;
    float s, x, y, k;
    if (!cap) {
        const char* e = SDL_getenv("RECVX_AUTO_SCALE_MAX");
#ifdef RECVX_MOBILE
        cap = 2;
#else
        cap = 8;
#endif
        if (e && SDL_atof(e) >= 1 && SDL_atof(e) <= 8) cap = (float)SDL_atof(e);
    }
    SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
    if (wh > ww * 3 / 4 && (g_config.aspect != ASPECT_STRETCH || touch_upright(ww, wh, &x, &y, &k))) wh = ww * 3 / 4;   /* the picture's
        lines, not the bars' or the touch deck's */
    s = floorf((float)wh / 448.0f + 0.5f);
    return s < 1.0f ? 1.0f : s > cap ? cap : s;
}
static float drs_cap(void);
static int wanted_margin(void);
static float scale_wanted(void)
{
    float s;
    if (g_config.scale > 0) return (float)g_config.scale;
    s = auto_scale();
    return g_config.dyn_res && s > drs_cap() ? drs_cap() : s;
}
float gs_wanted_scale(void)
{
    float s = scale_wanted();
    if (!g_gles) return s;
    while (s > 1.0f && (640 + 2 * wanted_margin()) * s > es_max_tex) s = ceilf(s) - 1.0f;   /* (ES: the widest target must fit, es_init) */
    return s;
}

static void cpool_trim(uint64_t age);
static void rt_format_set(int eight);
/* change the internal resolution (or the targets' format); existing render targets are resampled, not lost */
void gs_set_scale(float scale)
{
    int eight = !g_config.dithering && !ab_off(8192);
    if (scale == g_scale && eight == rt8) return;
    gs_flush();
    if (eight != rt8) rt_format_set(eight);
    cpool_trim(0);
    rt_settle_from(0);
    for (int i = 0; i < MAX_RT; i++) {
        RenderTarget* rt = &rts[i];
        GLuint tex, fbo;
        int pw = (int)(rt->vw * scale), ph = (int)(rt->vh * scale);
        if (!rt->used) continue;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, RT_FORMAT, pw, ph, 0, GL_RGBA, RT_TYPE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, rt->fbo);
        glDisable(GL_SCISSOR_TEST);
        glBlitFramebuffer(0, 0, rt->pw, rt->ph, 0, 0, pw, ph, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        glDeleteFramebuffers(1, &rt->fbo); fb_forget();
        glDeleteTextures(1, &rt->tex);
        rt->tex = tex; rt->fbo = fbo; rt->pw = pw; rt->ph = ph;
        if (rt->zrow < rt->vh) rt->zrow++;   /* (the linear resample reaches a row further) */
    }
    for (int i = 0; i < 8; i++) if (dz[i].tex) { glDeleteTextures(1, &dz[i].tex); dz[i].tex = 0; }
    fb_forget();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_scale = scale;
}

/* ---------------- hor+ widescreen ---------------- */
/* The view is widened by GS margins on both sides of every render target; the game's
   clip volume and culling cone are widened to match (pc_hor_scale), the projection is
   unchanged, so 2D drawn at 0..639 stays 4:3 in the middle. The render thread changes the
   margin and the guard band (below) between frames and publishes them; the game thread takes
   them at its frame hand-off (gs_take_view_change), so a game frame sees one value. */
static SDL_AtomicInt view_change, view_margin, view_guard;
static int game_margin, game_guard;   /* game thread */
int gs_take_view_change(void)
{
    int c = SDL_SetAtomicInt(&view_change, 0);
    if (c) { game_margin = SDL_GetAtomicInt(&view_margin); game_guard = SDL_GetAtomicInt(&view_guard); }
    return c;
}
float pc_hor_scale(void) { return (640.0f + 2.0f * game_margin) / 640.0f; }   /* game thread */
float gs_hor_scale(void) { return (640.0f + 2.0f * g_margin_x) / 640.0f; }    /* render thread */

static int wanted_margin(void)
{
    int ww, wh;
    float k;
    if (g_config.aspect != ASPECT_WIDE) return 0;
    SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
    k = (ww * 3.0f) / (wh * 4.0f);
    if (k <= 1.0f) return 0;
    if (k > 3.0f) k = 3.0f;
    return (int)(320.0f * (k - 1.0f) + 0.5f);
}

/* Enhanced mode: the game's clip volume reaches into the GS guard band (the whole drawing
   area is +-2048 pixels around the screen centre), so geometry crossing a screen edge is
   no longer cut into differently shaped strips every frame, which keeps it matchable for
   interpolation; OpenGL clips it instead. Stays inside +-1900 pixels in any aspect. */
static int guard_on;
float pc_clip_guard(void)   /* game thread */
{
    float g = 1900.0f / (320.0f * pc_hor_scale());
    return game_guard ? (g > 2.5f ? 2.5f : g) : 1.0f;
}

void gs_update_widescreen(void)
{
    int m = wanted_margin();
    static int no_guard = -1;
    if (no_guard < 0) no_guard = SDL_getenv("RECVX_NO_GUARD") != NULL;   /* diagnosis: enhanced without the widened clip volume */
    if (guard_on != (g_config.interpolate != 0 && !no_guard)) {
        guard_on = g_config.interpolate != 0 && !no_guard;
        SDL_SetAtomicInt(&view_guard, guard_on);
        SDL_SetAtomicInt(&view_change, 1);
    }
    if (m == g_margin_x) return;
    gs_flush();
    cpool_trim(0);
    for (int i = 0; i < MAX_RT; i++)   /* recreated (and reloaded from GS memory) at the new width */
        if (rts[i].used) { glDeleteTextures(1, &rts[i].tex); glDeleteFramebuffers(1, &rts[i].fbo); fb_forget(); rts[i].used = 0; }
    for (int i = 0; i < 8; i++) if (dz[i].tex) { glDeleteTextures(1, &dz[i].tex); dz[i].tex = 0; }
    fb_forget();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_margin_x = m;
    SDL_SetAtomicInt(&view_margin, m);
    SDL_SetAtomicInt(&view_change, 1);   /* the game thread re-derives its culling volumes */
}

/* render target containing block address tbp (for render-to-texture) */
static uint64_t dbg_tex0;


/* GS pages covered by a render target: [fbp, fbp + count) */
static uint32_t rt_page_count(const RenderTarget* rt)
{
    uint32_t ph = psm_is16(rt->psm) ? 64 : 32;
    return rt->fbw * (uint32_t)((rt->vh + (int)ph - 1) / (int)ph);
}

/* Does a page range touch what was drawn into the render target? A write elsewhere (e.g. a
   CLUT stored beside a small render-to-texture image in the same pages) leaves it valid. */
static int rt_pages_drawn(const RenderTarget* rt, uint32_t p0, uint32_t p1)
{
    uint32_t ph = psm_is16(rt->psm) ? 64 : 32, end = rt->fbp + rt_page_count(rt);
    if (!rt->has_box) return 1;   /* mirrors GS memory: any write makes it out of date */
    if (p0 < rt->fbp) p0 = rt->fbp;
    for (uint32_t p = p0; p <= p1 && p < end; p++) {
        int x = (int)((p - rt->fbp) % rt->fbw) * 64, y = (int)((p - rt->fbp) / rt->fbw * ph);
        if (x <= rt->bx1 && x + 63 >= rt->bx0 && y <= rt->by1 && y + (int)ph - 1 >= rt->by0) return 1;
    }
    return 0;
}

/* Render target that a texture at block address tbp reads from (render-to-texture). */
static RenderTarget* rt_for_texture(uint32_t tbp, uint32_t psm, float* ox, float* oy, int* is16)
{
    for (int i = 0; i < MAX_RT; i++) {
        RenderTarget* rt = &rts[i];
        uint32_t base = rt->fbp * 32, page, ph;
        if (!rt->used || rt->stale || tbp < base || tbp >= base + rt_page_count(rt) * 32) continue;
        if (!rt_pages_drawn(rt, tbp / 32, tbp / 32)) continue;   /* not drawn there: GS memory holds it */
        /* same pixel family only; indexed formats read the GS memory image */
        if (psm_is16(psm) != psm_is16(rt->psm) || psm == PSMT8 || psm == PSMT4 || psm == PSMT8H || psm == PSMT4HL || psm == PSMT4HH) return NULL;
        if ((tbp - base) % 32) { static int n; if (n++ < 10) host_log("gs: texture TBP=%u inside RT FBP=%u at non-page offset (tex0=%016llx)\n", tbp, rt->fbp, (unsigned long long)dbg_tex0); return NULL; }
        ph = psm_is16(rt->psm) ? 64 : 32;
        page = (tbp - base) / 32;
        *ox = (float)((page % rt->fbw) * 64);
        *oy = (float)((page / rt->fbw) * ph);
        *is16 = psm_is16(psm);
        return rt;
    }
    return NULL;
}

/* A transfer overwrote GS memory: render targets over that memory no longer hold it. */
static void rt_invalidate_pages(uint32_t p0, uint32_t p1)
{
    for (int i = 0; i < MAX_RT; i++) {
        RenderTarget* rt = &rts[i];
        if (rt->used && !rt->stale && p0 < rt->fbp + rt_page_count(rt) && p1 >= rt->fbp && rt_pages_drawn(rt, p0, p1)) {
            rt->stale = 1;
        }
    }
}

/* ---------------- texture cache ---------------- */

void gs_notify_mem_write(uint32_t bp, uint32_t bw, int psm, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    /* conservative: mark the pages spanned by the rectangle's rows */
    uint32_t a0 = gs_pixel_addr(psm, bp, bw, x, y), a1 = gs_pixel_addr(psm, bp, bw, x + w - 1, y + h - 1);
    uint32_t div = (psm == PSMT4) ? 2 : 1;
    uint32_t p0 = (a0 / div) / 8192, p1 = (a1 / div) / 8192;
    uint32_t pb = bp / 32;
    if (p0 > pb) p0 = pb;
    if (p1 < p0) p1 = p0;
    p1 = p1 + (bw ? bw : 1) + 1; /* swizzled rows can reach further */
    for (uint32_t p = p0; p <= p1 && p < 512; p++) page_dirty[p] = 1;
    rt_invalidate_pages(p0, p1);
}

void gs_notify_pages(const uint64_t* pages, int changed)
{
    for (uint32_t wi = 0; wi < 8; wi++)   /* the set bits only, in order */
        for (uint64_t m = pages[wi]; m; m &= m - 1) {
            uint32_t p = wi * 64 + (uint32_t)__builtin_ctzll(m);
            if (changed) page_dirty[p] = 1;
            rt_invalidate_pages(p, p);   /* render targets do not mirror GS memory: always reload */
        }
}

static uint32_t clut_hash(uint64_t tex0)
{
    uint32_t psm = (tex0 >> 20) & 0x3F, n, h = 2166136261u;
    uint32_t tmp[256];
    if (psm == PSMT8 || psm == PSMT8H) n = 256;
    else if (psm == PSMT4 || psm == PSMT4HL || psm == PSMT4HH) n = 16;
    else return 0;
    /* hash the decoded palette by decoding a 1-pixel-wide strip is overkill; decode via a fake 16x16 index ramp */
    extern void gs_get_palette(uint64_t tex0, uint64_t texa, uint32_t* out, int n);
    gs_get_palette(tex0, gs.texa, tmp, (int)n);
    for (uint32_t i = 0; i < n; i++) { h ^= tmp[i]; h *= 16777619u; }
    return h;
}

/* The smallest alpha byte of each 8x8 texel block of a decoded texture, by its GL name: a two-pass batch's group whose
   texture coordinates reach only blocks that pass the alpha test has no fail pass (gs_flush, group_passes). Noted where
   textures are decoded (tex_get, textures.c decode), forgotten when the name is deleted (gs_frame_begin) or the
   context is lost; a texture without one (render targets, captures, movies, HD replacements) is not known. */
typedef struct AlphaMap { struct AlphaMap* next; GLuint tex; int w, h, bw; uint8_t m[]; } AlphaMap;
static AlphaMap* amap_tab[1024];
static void amap_forget(GLuint tex)
{
    for (AlphaMap** p = &amap_tab[tex & 1023]; *p; p = &(*p)->next)
        if ((*p)->tex == tex) { AlphaMap* d = *p; *p = d->next; free(d); return; }
}
static const AlphaMap* amap_find(GLuint tex)
{
    for (const AlphaMap* a = amap_tab[tex & 1023]; a; a = a->next) if (a->tex == tex) return a;
    return NULL;
}
static void amap_clear(void)
{
    for (int i = 0; i < 1024; i++) while (amap_tab[i]) { AlphaMap* d = amap_tab[i]; amap_tab[i] = d->next; free(d); }
}
void gs_alpha_note(unsigned int gl_tex, const uint32_t* px, int w, int h)
{
    int bw = (w + 7) / 8, bh = (h + 7) / 8;
    AlphaMap* a;
    amap_forget(gl_tex);
    if (w <= 0 || h <= 0 || !(a = malloc(sizeof(AlphaMap) + (size_t)bw * bh))) return;   /* (none: not known) */
    a->tex = gl_tex; a->w = w; a->h = h; a->bw = bw;
    memset(a->m, 255, (size_t)bw * bh);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t v = (uint8_t)(px[(size_t)y * w + x] >> 24), *b = &a->m[(y / 8) * bw + x / 8];
            if (v < *b) *b = v;
        }
    a->next = amap_tab[gl_tex & 1023]; amap_tab[gl_tex & 1023] = a;
}

static uint32_t mv_tbp = UINT32_MAX;   /* gs_movie_bind */
static GLuint mv_rgb;

/* the GL texture for TEX0 (its size, alpha scale and largest and smallest alpha byte; 255 and 0: not known) */
static GLuint tex_get(uint64_t tex0, uint64_t texa, int* out_w, int* out_h, float* ascale, int* amax, int* amin)
{
    *ascale = 255.0f;
    *amax = 255; *amin = 0;
    if ((tex0 & 0x3FFF) == mv_tbp && mv_rgb) { *out_w = *out_h = 512; return mv_rgb; }   /* the movie frame */
    {   /* native texture bound to this slot (textures.c) */
        unsigned int nt;
        int r = ntex_lookup(tex0, texa, &nt, out_w, out_h, amax, amin);
        if (r == 2) *ascale = 128.0f;   /* a capture: render-target alpha (A/128) */
        if (r) return nt;
    }
    uint32_t tw = (tex0 >> 26) & 0xF, th = (tex0 >> 30) & 0xF;
    uint32_t w = 1u << (tw > 10 ? 10 : tw), h = 1u << (th > 10 ? 10 : th);
    uint32_t tbp = tex0 & 0x3FFF, psm = (tex0 >> 20) & 0x3F;
    uint64_t key = tex0 & 0x1FFFFFFFFFFFFFull; /* TBP0..CSA; CLD excluded */
    uint32_t ch = clut_hash(tex0);
    uint32_t page0 = tbp / 32, page1 = gs_pixel_addr(psm, tbp, (tex0 >> 14) & 0x3F, w - 1, h - 1) / ((psm == PSMT4) ? 2 : 1) / 8192 + 1;
    TexEntry* e = NULL;
    uint64_t content = 0;
    if (page1 < page0) page1 = page0;
    if (page1 >= 512) page1 = 511;
    ntex_before_access(page0, page1);   /* a texture overlapping a bound native slot */
    ntex_before_access(((tex0 >> 37) & 0x3FFF) / 32, ((tex0 >> 37) & 0x3FFF) / 32 + 1);
    for (uint32_t p = page0; p <= page1; p++) content = (content ^ page_hash_get(p)) * 0x9E3779B97F4A7C15ull + p;

    for (int i = 0; i < MAX_TEX; i++) {
        TexEntry* t = &texcache[i];
        if (t->used && t->tex0_key == key && t->content == content && t->clut_hash == ch && (psm != PSMCT16 && psm != PSMCT24 ? 1 : t->texa == texa)) {
            t->last_use = frame_no; *out_w = t->w; *out_h = t->h; *amax = t->amax; *amin = t->amin; return t->tex;
        }
    }
    {
        for (int i = 0; i < MAX_TEX; i++) if (!texcache[i].used) { e = &texcache[i]; break; }
        if (!e) {
            e = &texcache[0];
            for (int i = 1; i < MAX_TEX; i++) if (texcache[i].last_use < e->last_use) e = &texcache[i];
        }
        if (e->tex) gs_tex_delete(e->tex);
        memset(e, 0, sizeof(*e));
        glGenTextures(1, &e->tex);
    }
    {
        uint32_t* px = malloc(w * h * 4);
        stat_decodes++; stat_decode_px += w * h;
        gs_decode_texture(tex0, texa, w, h, px);
        {
            static const char* dd; static int chk, ndump;
            if (!chk++) dd = SDL_getenv("RECVX_DUMP_TEX");
            if (dd && ndump < 40) {
                char path[1024];
                SDL_Surface* sf = SDL_CreateSurfaceFrom((int)w, (int)h, SDL_PIXELFORMAT_ABGR8888, px, (int)w * 4);
                SDL_snprintf(path, sizeof(path), "%s/tex%03d_%llx.bmp", dd, ndump++, (unsigned long long)tex0);
                SDL_SaveBMP(sf, path);
                SDL_DestroySurface(sf);
            }
        }
        glBindTexture(GL_TEXTURE_2D, e->tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, (GLsizei)w, (GLsizei)h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        gs_alpha_note(e->tex, px, (int)w, (int)h);
        e->amax = 0; e->amin = 255;
        for (size_t i = 0; i < (size_t)w * h; i++) {
            int a = (int)(px[i] >> 24);
            if (a > e->amax) e->amax = a;
            if (a < e->amin) e->amin = a;
        }
        free(px);
        hdpack_note(e->tex, tex0, texa, 0);   /* (only native textures carry tags) */
    }
    e->used = 1; e->tex0_key = key; e->texa = texa; e->clut_hash = ch; e->page0 = page0; e->page1 = page1;
    e->content = content; e->w = (int)w; e->h = (int)h; e->last_use = frame_no;
    *out_w = e->w; *out_h = e->h; *amax = e->amax; *amin = e->amin;
    return e->tex;
}

/* ---------------- state application ---------------- */

static RenderTarget* cur_rt;

/* once per ALPHA value (it was a line per flush) */
static void blend_log(const char* what, uint64_t al)
{
    static uint8_t seen[256];
    if (!seen[al & 0xFF]) { seen[al & 0xFF] = 1; host_log("gs: %s blend %02x\n", what, (unsigned)(al & 0xFF)); }
}

static void apply_blend(const DrawState* st, int* premul)
{
    uint64_t al = st->ctx.alpha;
    int a = al & 3, b = (al >> 2) & 3, c = (al >> 4) & 3, d = (al >> 6) & 3;
    float fix = (float)((al >> 32) & 0xFF) / 128.0f;
    GLenum cf = c == 0 ? GL_SRC_ALPHA : c == 1 ? GL_DST_ALPHA : GL_CONSTANT_COLOR;
    GLenum cf1 = c == 0 ? GL_ONE_MINUS_SRC_ALPHA : c == 1 ? GL_ONE_MINUS_DST_ALPHA : GL_ONE_MINUS_CONSTANT_COLOR;
    GLenum sf = GL_ONE, df = GL_ZERO, eq = GL_FUNC_ADD;
    *premul = 0;
    if (!((st->prim >> 6) & 1)) { glDisable(GL_BLEND); return; }
    glEnable(GL_BLEND);
    glBlendColor(fix, fix, fix, fix);
    if (a == b) {
        if (d == 0) { sf = GL_ONE; df = GL_ZERO; }
        else if (d == 1) { sf = GL_ZERO; df = GL_ONE; }
        else { sf = GL_ZERO; df = GL_ZERO; }
    } else if (a == 0 && b == 1) {           /* (Cs-Cd)*C + D */
        if (d == 1) { sf = cf; df = cf1; }
        else if (d == 0) { sf = GL_ONE; df = cf; eq = GL_FUNC_SUBTRACT; *premul = c == 0 ? 1 : 0; if (c != 0) blend_log("unhandled", al); }
        else { sf = cf; df = cf; eq = GL_FUNC_SUBTRACT; }
    } else if (a == 0 && b == 2) {           /* Cs*C + D */
        if (d == 1 && c == 0 && rt8) { sf = df = GL_ONE; *premul = 2; }   /* (the shader's product: As above 128 too) */
        else if (d == 1) { sf = cf; df = GL_ONE; }
        else if (d == 0) { sf = GL_ONE; df = GL_ZERO; *premul = c == 0 ? 1 : 0; }
        else { sf = cf; df = GL_ZERO; }
    } else if (a == 1 && b == 0) {           /* (Cd-Cs)*C + D */
        if (d == 0) { sf = cf1; df = cf; }
        else if (d == 2) { sf = cf; df = cf; eq = GL_FUNC_REVERSE_SUBTRACT; }
        else { sf = cf; df = GL_ONE; eq = GL_FUNC_REVERSE_SUBTRACT; blend_log("approximated", al); }
    } else if (a == 1 && b == 2) {           /* Cd*C + D */
        if (d == 0) { sf = GL_ONE; df = cf; }
        else if (d == 2) { sf = GL_ZERO; df = cf; }
        else { sf = GL_ZERO; df = GL_ONE; blend_log("approximated", al); }
    } else if (a == 2 && b == 0) {           /* D - Cs*C */
        if (d == 1) { sf = cf; df = GL_ONE; eq = GL_FUNC_REVERSE_SUBTRACT; }
        else if (d == 0) { sf = cf1; df = GL_ZERO; }
        else { sf = GL_ZERO; df = GL_ZERO; }
    } else if (a == 2 && b == 1) {           /* D - Cd*C */
        if (d == 0) { sf = GL_ONE; df = cf; eq = GL_FUNC_SUBTRACT; }
        else if (d == 1) { sf = GL_ZERO; df = cf1; }
        else { sf = GL_ZERO; df = GL_ZERO; }
    }
    glBlendEquationSeparate(eq, GL_FUNC_ADD);
    glBlendFuncSeparate(sf, df, GL_ONE, GL_ZERO);
}

/* the GS programs' uniforms are set only when their value changes (program object state: kept
   across program switches, and only gs_flush sets theirs), per variant */
static uint32_t ucache[NPROG][64][4];
static uint8_t uknown[NPROG][64];
static int uni_changed(GLint loc, const void* v, int n)
{
    int p = (int)(pcur - pu);
    if (loc < 0) return 0;
    if (loc >= 64) return 1;
    if (uknown[p][loc] && !memcmp(ucache[p][loc], v, (size_t)n * 4)) return 0;
    memcpy(ucache[p][loc], v, (size_t)n * 4);
    uknown[p][loc] = 1;
    return 1;
}
static void uni1i(GLint l, int a) { if (uni_changed(l, &a, 1)) glUniform1i(l, a); }
static void uni1f(GLint l, float a) { if (uni_changed(l, &a, 1)) glUniform1f(l, a); }
static void uni2f(GLint l, float a, float b) { float v[2] = { a, b }; if (uni_changed(l, v, 2)) glUniform2f(l, a, b); }
static void uni4f(GLint l, float a, float b, float c, float d) { float v[4] = { a, b, c, d }; if (uni_changed(l, v, 4)) glUniform4f(l, a, b, c, d); }
static void uni4i(GLint l, int a, int b, int c, int d) { int v[4] = { a, b, c, d }; if (uni_changed(l, v, 4)) glUniform4i(l, a, b, c, d); }

/* the pending batch is drawn in two passes (alpha test with a fail mode that still writes) */
static int two_pass(uint64_t test) { return (test & 1) && ((test >> 12) & 3) != 0 && ((test >> 1) & 7) != 1; }

/* RECVX_BATCH_CENSUS=n (test aid): why the executed frames' batches ended (gs_why), logged per scene (stage, room,
   camera cut) every n executed frames and when the scene changes ("batches:" lines): batches, GL draws, triangles and
   the distinct draw states (texture epoch left out: the fewest batches any reordering could reach) per frame, then
   each reason's batches per frame (in brackets those of native 3D batches). Off: one test per flush and draw. */
int gs_why = GS_WHY_OTHER;
uint64_t gs_census_scene;
static int census_on = -1;
static struct { uint64_t scene; uint32_t frames, batches, nbatches, draws, verts, distinct, why[2][GS_WHY_N], tp_batches, tp_draws, same, texonly;
                DrawState prev; GLenum prev_mode;
                uint64_t seen[4096]; uint16_t gen[4096], cur; } cs;
static void census_log(void);
static void census_batch(int why, int native)
{
    DrawState k = batch_state;
    uint64_t h = 1469598103934665603ull;
    const uint8_t* p = (const uint8_t*)&k;
    if (gs_replaying) return;
    if (cs.frames && cs.scene != gs_census_scene) census_log();   /* (the frame's batches belong to its scene) */
    k.epoch = 0;
    if (batch_mode == cs.prev_mode) {   /* the batch before: the same state (a split by bookkeeping), or all but the texture */
        DrawState a = k, b = cs.prev;
        if (!memcmp(&a, &b, sizeof(a))) cs.same++;
        else { a.ctx.tex0 = b.ctx.tex0 = 0; if (!memcmp(&a, &b, sizeof(a))) cs.texonly++; }
    }
    cs.prev = k; cs.prev_mode = batch_mode;
    for (size_t i = 0; i < sizeof(k); i++) h = (h ^ p[i]) * 1099511628211ull;
    h = h * 2 + (uint64_t)native;   /* (batch_mode is not in DrawState: a point/line batch of the same state counts once) */
    for (uint32_t i = (uint32_t)h & 4095, n = 0; n < 4096; i = (i + 1) & 4095, n++) {
        if (cs.gen[i] != cs.cur) { cs.gen[i] = cs.cur; cs.seen[i] = h; cs.distinct++; break; }
        if (cs.seen[i] == h) break;
    }
    cs.batches++; cs.nbatches += (uint32_t)native; cs.verts += (uint32_t)vcount;
    cs.why[native][why < GS_WHY_N ? why : GS_WHY_OTHER]++;
}
static const char* why_name(int w, char* buf)
{
    static const char* named[] = { "other", "frame-end", "texbind", "texbind-same", "clut-change", "clut-slot", "upload", "readback", "scene", "movie",
                                   "group", "full", "prim-type", "tex", "tex-func", "tex0-clut", "epoch", "prim-bits", "xyoffset",
                                   "ctx-other", "texa/fog/pabe" };
    static const struct { int reg, pair; const char* n; } regs[] = { { 0x06, 1, "TEX0" }, { 0x08, 1, "CLAMP" }, { 0x14, 1, "TEX1" },
        { 0x16, 1, "TEX2" }, { 0x3b, 0, "TEXA" }, { 0x3d, 0, "FOGCOL" }, { 0x40, 1, "SCISSOR" }, { 0x42, 1, "ALPHA" },
        { 0x46, 0, "COLCLAMP" }, { 0x47, 1, "TEST" }, { 0x49, 0, "PABE" }, { 0x4a, 1, "FBA" }, { 0x4c, 1, "FRAME" },
        { 0x4e, 1, "ZBUF" } };
    if (w >= GS_WHY_OTHER) return named[w - GS_WHY_OTHER];
    for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++)
        if (w == regs[i].reg || (regs[i].pair && w == regs[i].reg + 1)) {
            SDL_snprintf(buf, 16, regs[i].pair ? "%s_%d" : "%s", regs[i].n, w - regs[i].reg + 1);
            return buf;
        }
    SDL_snprintf(buf, 16, "reg%02x", w);
    return buf;
}
static void census_log(void)
{
    char line[2048], nb[16];
    int at, done[GS_WHY_N] = { 0 };
    double f = cs.frames;
    if (!cs.frames) return;
    at = SDL_snprintf(line, sizeof(line), "batches: game frame %llu scene %04x cut %d: %u frames: %.1f batches (%.1f native 3D), %.1f GL draws (%.1f batches in two passes: %.1f draws), %.0f triangles, %.1f distinct states, %.1f the same as the batch before, %.1f all but the texture; ended by",
                      (unsigned long long)stream_game_frames(), (unsigned)(cs.scene >> 32), (int)(cs.scene & 0xFF), cs.frames, cs.batches / f, cs.nbatches / f,
                      cs.draws / f, cs.tp_batches / f, cs.tp_draws / f, cs.verts / 3 / f, cs.distinct / f, cs.same / f, cs.texonly / f);
    for (;;) {   /* the reasons, most batches first */
        int best = -1;
        for (int w = 0; w < GS_WHY_N; w++)
            if (!done[w] && cs.why[0][w] + cs.why[1][w] && (best < 0 || cs.why[0][w] + cs.why[1][w] > cs.why[0][best] + cs.why[1][best])) best = w;
        if (best < 0 || at >= (int)sizeof(line) - 64) break;
        done[best] = 1;
        at += SDL_snprintf(line + at, sizeof(line) - (size_t)at, " %s %.1f (%.1f)", why_name(best, nb), (cs.why[0][best] + cs.why[1][best]) / f, cs.why[1][best] / f);
    }
    host_log("%s\n", line);
    cs.frames = cs.batches = cs.nbatches = cs.draws = cs.verts = cs.distinct = cs.tp_batches = cs.tp_draws = cs.same = cs.texonly = 0;
    memset(cs.why, 0, sizeof(cs.why));
}
/* an executed frame ended (gs_frame_executed) */
static void census_frame(void)
{
    static int every;
    if (census_on < 0) {
        const char* e = SDL_getenv("RECVX_BATCH_CENSUS");
        census_on = e && SDL_atoi(e) > 0;
        every = census_on ? SDL_atoi(e) : 0;
    }
    if (!census_on) return;
    if (cs.frames && cs.scene != gs_census_scene) census_log();
    cs.scene = gs_census_scene;
    cs.prev_mode = (GLenum)-1;   /* (no batch before the frame's first) */
    cs.frames++;
    cs.cur++;
    if (!cs.cur) { memset(cs.gen, 0, sizeof(cs.gen)); cs.cur = 1; }
    if (cs.frames >= (uint32_t)every) census_log();
}

/* the batch: vbuf's vertices from vbo_first on, with the static runs in their places (one draw
   call each part, in order: the same primitives in the same order as one call) */
static uint32_t gt_cnt[4];  /* RECVX_GPU_TIME: GL draws (at most), GS-path sprites, other GS-path primitives, native triangles */
/* batch positions v0..v1-1 (whole primitives): the uploaded parts and the static runs among them */
static void draw_batch(int afail_pass, int v0, int v1)
{
    int at = v0;
    uni1i(pcur->afail_pass, afail_pass);
    gt_cnt[0] += 1 + 2 * (uint32_t)nsruns;
    if (census_on > 0 && !gs_replaying) cs.draws++;
    if (!nsruns || ring_direct()) { glBindVertexArray(vao); glDrawArrays(batch_mode, vbo_first + v0, v1 - v0); return; }
    for (int r = 0; r <= nsruns && at < v1; r++) {
        int end = r < nsruns && sruns[r].start < v1 ? sruns[r].start : v1, s0, s1;
        if (end > at) { glBindVertexArray(vao); glDrawArrays(batch_mode, vbo_first + at, end - at); }
        if (r == nsruns) break;
        s0 = sruns[r].start > at ? sruns[r].start : at;
        s1 = sruns[r].start + sruns[r].count < v1 ? sruns[r].start + sruns[r].count : v1;
        if (s1 > s0) { glBindVertexArray(svao); glDrawArrays(batch_mode, sruns[r].first + (s0 - sruns[r].start), s1 - s0); }
        if (s1 > at) at = s1;
    }
}

/* gs.c: a draw-state register written with the value it has. The batch goes on (the game rewrites
   TEX0, CLAMP, ALPHA, TEST before most strips: over the exhibition hall's water hundreds of
   blended strips a frame, each its own batch before); a two-pass alpha-test batch starts a group
   there instead, and draws each group's two passes before the next group's: the order of the
   separate batches it had, the same picture. RECVX_AB bit 32: a batch each. */
void gs_batch_rewrite(void)
{
    if (!batch_valid || !vcount || !two_pass(batch_state.ctx.test)) return;
    if (ab_off(32)) { gs_why = GS_WHY_GROUP; gs_flush(); return; }
    if (npgrp && pgrp[npgrp - 1] == vcount) return;
    GROW_TO(pgrp, (size_t)npgrp + 1, cpgrp);
    pgrp[npgrp++] = vcount;
}

/* ---------------- RECVX_GPU_TIME (test aid) ----------------
   GPU timestamps (glQueryCounter) around each executed frame and each presented image, read
   back a few images later (no stall); every 2 s one log line with the CPU (render thread,
   wall time without the swap) and GPU milliseconds per executed frame, per in-between image
   and per plain present, and the images per second. */
enum { GT_EXEC0, GT_EXEC1, GT_PRES0, GT_RB, GT_RD, GT_DD, GT_PRES1, GT_N };   /* RB/RD/DD: in-between only */
#define GT_RING 16
typedef void (GLAPIENTRY *PFN_QueryCounter)(GLuint, GLenum);
typedef void (GLAPIENTRY *PFN_GetQueryObjectui64v)(GLuint, GLenum, uint64_t*);
typedef void (GLAPIENTRY *PFN_GetQueryObjectiv)(GLuint, GLenum, GLint*);
typedef void (GLAPIENTRY *PFN_GenQueries)(GLsizei, GLuint*);
static struct {
    int on;                     /* timing this slot: RECVX_GPU_TIME (log) or the dynamic resolution (drs) */
    int log, ok;                /* RECVX_GPU_TIME's level; the query functions exist */
    int elapsed;                /* no timestamps, only GL_TIME_ELAPSED (Apple's OpenGL): gt_mark */
    void (GLAPIENTRY *begin)(GLenum, GLuint); void (GLAPIENTRY *end)(GLenum);
    PFN_QueryCounter counter; PFN_GetQueryObjectui64v get64; PFN_GetQueryObjectiv geti; PFN_GenQueries gen;
    GLuint q[GT_RING][GT_N];
    int kind[GT_RING];          /* 0 free, 1 present (in-between), 2 present (frame), +4 with exec */
    int slot;
    uint64_t cpu_exec0, cpu_exec, cpu_pres0;
    double sum_cpu[3], sum_gpu[3];   /* exec, in-between, frame image */
    double part[4];                  /* in-between: start copy, replay draws, display + overlay, restore */
    double cnt[2][4];                /* gt_cnt summed: executed frames, in-between images */
    int n_cpu[3], n_gpu[3];
    uint64_t last_log;
    GlCensus texup0;            /* the texture uploads before this executed frame (gs_prof_stat) */
} gt;
int gs_perf_timing;   /* the perf log's GPU times (render.c): the timestamps on */
static double perf_gpu[2]; static int perf_gpu_n[2];   /* executed frames, presented images: GPU ms since gs_perf_info */
static double smo_gpu[3]; static int smo_gpu_n[3];     /* executed frames, in-between images, other images: GPU ms since gs_gpu_times */
static int drs_wanted(void);
static void drs_reset(void);
static void drs_sample(int exec, double ms);
static void drs_exec(void);
static void drs_update(uint64_t now);
/* the slot's timing on: for the log, or for the dynamic resolution (each slot keeps its choice) */
/* RECVX_GPU_TIME with RECVX_GPU_TIME_FROM=n: at the end one line with the mean GPU time of every executed frame, in-between
   image and own image from executed frame n on (scripted runs: the same frames in two runs, compared exactly) */
static struct { int64_t from; double ms[3]; int n[3]; } gtot = { -1 };
static void gtot_log(void)
{
    fprintf(stderr, "gputime: from frame %d: executed %d %.4f ms, in-between %d %.4f ms, own image %d %.4f ms\n", (int)gtot.from,
            gtot.n[0], gtot.ms[0] / (gtot.n[0] ? gtot.n[0] : 1), gtot.n[1], gtot.ms[1] / (gtot.n[1] ? gtot.n[1] : 1), gtot.n[2], gtot.ms[2] / (gtot.n[2] ? gtot.n[2] : 1));
}
static void gt_init(void)
{
    static int done;
    if (!done++) {
        gt.log = SDL_getenv("RECVX_GPU_TIME") ? SDL_atoi(SDL_getenv("RECVX_GPU_TIME")) : 0;
        if (gt.log && SDL_getenv("RECVX_GPU_TIME_FROM")) { gtot.from = SDL_atoi(SDL_getenv("RECVX_GPU_TIME_FROM")); atexit(gtot_log); }
        if (!g_gles) {
            gt.counter = (PFN_QueryCounter)SDL_GL_GetProcAddress("glQueryCounter");
            gt.get64 = (PFN_GetQueryObjectui64v)SDL_GL_GetProcAddress("glGetQueryObjectui64v");
            gt.geti = (PFN_GetQueryObjectiv)SDL_GL_GetProcAddress("glGetQueryObjectiv");
        } else if (gs_gl_has_ext("GL_EXT_disjoint_timer_query")) {   /* (ES: no timestamps without it; no samples-passed counts, gp_init) */
            gt.counter = (PFN_QueryCounter)SDL_GL_GetProcAddress("glQueryCounterEXT");
            gt.get64 = (PFN_GetQueryObjectui64v)SDL_GL_GetProcAddress("glGetQueryObjectui64vEXT");
            gt.geti = (PFN_GetQueryObjectiv)SDL_GL_GetProcAddress("glGetQueryObjectuiv");   /* (only RESULT_AVAILABLE is asked: 0 or 1) */
        }
        gt.gen = (PFN_GenQueries)SDL_GL_GetProcAddress("glGenQueries");
#ifdef __APPLE__   /* glQueryCounter exists, but its timestamps have 0 bits: always 0 */
        gt.begin = (void (GLAPIENTRY *)(GLenum, GLuint))SDL_GL_GetProcAddress("glBeginQuery");
        gt.end = (void (GLAPIENTRY *)(GLenum))SDL_GL_GetProcAddress("glEndQuery");
        gt.elapsed = gt.begin && gt.end;
        if (!gt.elapsed) gt.counter = NULL;
#endif
        gt.ok = gt.counter && gt.get64 && gt.geti && gt.gen;
        if (gt.ok) for (int i = 0; i < GT_RING; i++) gt.gen(GT_N, gt.q[i]);
    }
    gt.on = gt.ok && (gt.log || drs_wanted() || gs_perf_timing || (g_config.interpolate && g_config.interp_adaptive));   /* (Adaptive Smoother Motion: gs_gpu_times) */
    if (!drs_wanted()) drs_reset();   /* (drs_update does not run while gt.on is off) */
}
#define GL_TIMESTAMP 0x8E28
#define GL_QUERY_RESULT 0x8866
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#define GL_TIME_ELAPSED 0x88BF
static void gt_mark(int which)
{
    if (!gt.on) return;
    if (!gt.elapsed) { gt.counter(gt.q[gt.slot][which], GL_TIMESTAMP); return; }
    if (which == GT_EXEC0) gt.begin(GL_TIME_ELAPSED, gt.q[gt.slot][GT_EXEC1]);   /* the end's query holds the span, its start counts as 0 */
    else if (which == GT_PRES0) gt.begin(GL_TIME_ELAPSED, gt.q[gt.slot][GT_PRES1]);
    else if (which == GT_EXEC1 || which == GT_PRES1) gt.end(GL_TIME_ELAPSED);
}

/* RECVX_GPU_TIME=2 (test aid): also a timestamp and a samples-passed count at every pass
   boundary (gp_mark: each GS draw, copy, filter, present), summed per kind of pass, so the log
   says where the GPU time goes and how many pixels each kind writes (overdraw). Costs a query
   pair per draw; the totals above stay comparable only roughly. */
#define GP_MAX 4096
static const char* const gp_name[GP_N] = { "other", "3d-opaque", "3d-blend", "gs-rtread", "gs-tex", "gs-flat", "final-copy",
                                           "replay-start", "capture", "reload", "aa", "present", "overlay", "clear" };
static struct {
    int on, active;
    void (GLAPIENTRY *begin)(GLenum, GLuint); void (GLAPIENTRY *end)(GLenum);
    GLuint (*ts)[GP_MAX], (*sp)[GP_MAX];
    uint8_t (*cat)[GP_MAX], (*ph)[GP_MAX];
    int n[GT_RING];
    int phase;                  /* 0 executed frame, 1 in-between image, 2 frame image */
    double ms[3][GP_N], px[3][GP_N];
} gp;
#define GL_SAMPLES_PASSED 0x8914
static void gp_init(void)
{
    if (!gt.on || gp.ts || gt.log < 2 || g_gles || gt.elapsed) return;
    gp.begin = (void (GLAPIENTRY *)(GLenum, GLuint))SDL_GL_GetProcAddress("glBeginQuery");
    gp.end = (void (GLAPIENTRY *)(GLenum))SDL_GL_GetProcAddress("glEndQuery");
    if (!gp.begin || !gp.end) return;
    gp.ts = calloc(GT_RING, sizeof(*gp.ts)); gp.sp = calloc(GT_RING, sizeof(*gp.sp));
    gp.cat = calloc(GT_RING, sizeof(*gp.cat)); gp.ph = calloc(GT_RING, sizeof(*gp.ph));
    for (int i = 0; i < GT_RING; i++) { gt.gen(GP_MAX, gp.ts[i]); gt.gen(GP_MAX, gp.sp[i]); }
    gp.on = 1;
}
static void gp_close(void) { if (gp.active) { gp.end(GL_SAMPLES_PASSED); gp.active = 0; } }
void gp_mark(int cat)
{
    int s = gt.slot, i;
    if (!gp.on || (i = gp.n[s]) >= GP_MAX - 1) return;
    gp_close();
    gt.counter(gp.ts[s][i], GL_TIMESTAMP);
    gp.begin(GL_SAMPLES_PASSED, gp.sp[s][i]); gp.active = 1;
    gp.cat[s][i] = (uint8_t)cat; gp.ph[s][i] = (uint8_t)gp.phase;
    gp.n[s] = i + 1;
}
static void gp_finish(void)   /* the slot's last mark: the end time of the pass before it */
{
    int s = gt.slot, i = gp.n[s];
    if (!gp.on || !i) return;
    gp_close();
    gt.counter(gp.ts[s][i], GL_TIMESTAMP);
}
static void gp_collect(int s)
{
    uint64_t t0, t1, px;
    if (!gp.on || !gp.n[s]) return;
    gt.get64(gp.ts[s][0], GL_QUERY_RESULT, &t0);
    for (int i = 0; i < gp.n[s]; i++, t0 = t1) {
        gt.get64(gp.ts[s][i + 1], GL_QUERY_RESULT, &t1);
        gt.get64(gp.sp[s][i], GL_QUERY_RESULT, &px);
        gp.ms[gp.ph[s][i]][gp.cat[s][i]] += (t1 - t0) / 1e6;
        gp.px[gp.ph[s][i]][gp.cat[s][i]] += px / 1e6;
    }
    gp.n[s] = 0;
}
static void gp_log(const int* n)
{
    static const char* const what[3] = { "per frame", "per in-between", "per frame image" };
    char line[1024];
    if (!gp.on) return;
    for (int p = 0; p < 3; p++) {
        int at = 0;
        if (!n[p]) continue;
        for (int c = 0; c < GP_N; c++)
            if (gp.ms[p][c] / n[p] >= 0.005)
                at += SDL_snprintf(line + at, sizeof(line) - (size_t)at, " %s %.2f/%.1f", gp_name[c], gp.ms[p][c] / n[p], gp.px[p][c] / n[p]);
        host_log("gpupass: %s (ms/Mpx):%s\n", what[p], line);
    }
    memset(gp.ms, 0, sizeof(gp.ms)); memset(gp.px, 0, sizeof(gp.px));
}

static void gt_collect(int s, int wait)
{
    GLint avail = 1;
    uint64_t t[GT_N] = { 0 };
    int k = gt.kind[s];
    if (!k) return;
    if (!wait) gt.geti(gt.q[s][GT_PRES1], GL_QUERY_RESULT_AVAILABLE, &avail);
    if (!avail) return;
    if (g_gles && glGetIntegerv) {   /* EXT_disjoint_timer_query: after a disjoint event (a clock or power state change, common
                                        on phones) the pending timestamps are undefined: all dropped */
        GLint dis = 0;
        glGetIntegerv(0x8FBB /* GL_GPU_DISJOINT_EXT */, &dis);
        if (dis) { memset(gt.kind, 0, sizeof(gt.kind)); return; }
    }
    gp_collect(s);
    for (int i = (k & 4) ? GT_EXEC0 : GT_PRES0; i < GT_N; i++)
        if (gt.elapsed ? i == GT_EXEC1 || i == GT_PRES1 : (k & 3) == 1 || i < GT_RB || i == GT_PRES1) gt.get64(gt.q[s][i], GL_QUERY_RESULT, &t[i]);
    if (t[GT_PRES1] < t[GT_PRES0] || t[GT_PRES1] - t[GT_PRES0] > 1000000000u ||   /* backwards or over 1 s: not a GPU time */
        ((k & 4) && (t[GT_EXEC1] < t[GT_EXEC0] || t[GT_EXEC1] - t[GT_EXEC0] > 1000000000u))) { gt.kind[s] = 0; return; }
    if ((k & 3) == 1 && !gt.elapsed) for (int i = 0; i < 4; i++) gt.part[i] += (t[GT_RB + i] - t[GT_PRES0 + i]) / 1e6;
    if (k & 4) { gt.sum_gpu[0] += (t[GT_EXEC1] - t[GT_EXEC0]) / 1e6; gt.n_gpu[0]++; drs_sample(1, (t[GT_EXEC1] - t[GT_EXEC0]) / 1e6);
                 perf_gpu[0] += (t[GT_EXEC1] - t[GT_EXEC0]) / 1e6; perf_gpu_n[0]++; gs_prof_stat[GSP_GPU_MS] = (float)((t[GT_EXEC1] - t[GT_EXEC0]) / 1e6); }
    perf_gpu[1] += (t[GT_PRES1] - t[GT_PRES0]) / 1e6; perf_gpu_n[1]++; gs_prof_stat[GSP_GPU_IMG_MS] = (float)((t[GT_PRES1] - t[GT_PRES0]) / 1e6);
    gt.sum_gpu[k & 3] += (t[GT_PRES1] - t[GT_PRES0]) / 1e6; gt.n_gpu[k & 3]++;
    if (gtot.from >= 0 && frame_no >= (uint64_t)gtot.from) {
        if (k & 4) { gtot.ms[0] += (t[GT_EXEC1] - t[GT_EXEC0]) / 1e6; gtot.n[0]++; }
        gtot.ms[k & 3] += (t[GT_PRES1] - t[GT_PRES0]) / 1e6; gtot.n[k & 3]++;
    }
    if (k & 4) { smo_gpu[0] += (t[GT_EXEC1] - t[GT_EXEC0]) / 1e6; smo_gpu_n[0]++; }
    smo_gpu[k & 3] += (t[GT_PRES1] - t[GT_PRES0]) / 1e6; smo_gpu_n[k & 3]++;
    drs_sample(0, (t[GT_PRES1] - t[GT_PRES0]) / 1e6);
    gt.kind[s] = 0;
}
static void gt_exec_begin(void)
{
    if (gt.kind[gt.slot] == 4) gt.kind[gt.slot] = 0;   /* executed, never presented (skipped): no GPU time */
    gt_collect(gt.slot, 1);
    gt_init();
    if (!gt.on) return;
    gp_init(); gp.n[gt.slot] = 0; gp.phase = 0;
    gt_mark(GT_EXEC0);
    memset(gt_cnt, 0, sizeof(gt_cnt));
    gt.cpu_exec0 = SDL_GetTicksNS();
    gt.texup0 = gl_census[GLC_TEXUP];
}
static void gt_exec_end(void)
{
    if (!gt.on) return;
    gt_mark(GT_EXEC1);
    for (int i = 0; i < 4; i++) gt.cnt[0][i] += gt_cnt[i];
    gt.kind[gt.slot] = 4;
    drs_exec();
    gt.sum_cpu[0] += (SDL_GetTicksNS() - gt.cpu_exec0) / 1e6; gt.n_cpu[0]++;
    for (int i = 0; i < 4; i++) gs_prof_stat[GSP_DRAWS + i] = (float)gt_cnt[i];   /* (the --profile CSV, prof.h) */
    gs_prof_stat[GSP_CPU_MS] = (float)((SDL_GetTicksNS() - gt.cpu_exec0) / 1e6);
    gs_prof_stat[GSP_TEXUP] = (float)(gl_census[GLC_TEXUP].n - gt.texup0.n);
    gs_prof_stat[GSP_TEXUP_MB] = (float)((gl_census[GLC_TEXUP].bytes - gt.texup0.bytes) / 1048576.0);
}
static void gt_present_begin(void)
{
    if (!(gt.kind[gt.slot] & 4)) { gt_collect(gt.slot, 1); gp.n[gt.slot] = 0; gt_init(); }
    if (!gt.on) return;
    gt_mark(GT_PRES0);
    memset(gt_cnt, 0, sizeof(gt_cnt));
    gt.cpu_pres0 = SDL_GetTicksNS();
}
static void gt_present_end(int inbetween)
{
    uint64_t now;
    if (!gt.on) return;
    now = SDL_GetTicksNS();
    gp_finish();
    gt_mark(GT_PRES1);
    gt.kind[gt.slot] = (gt.kind[gt.slot] & 4) | (inbetween ? 1 : 2);
    gs_prof_stat[GSP_IMAGES]++;
    gt.sum_cpu[inbetween ? 1 : 2] += (now - gt.cpu_pres0) / 1e6; gt.n_cpu[inbetween ? 1 : 2]++;
    if (inbetween) for (int i = 0; i < 4; i++) gt.cnt[1][i] += gt_cnt[i];
    gt.slot = (gt.slot + 1) % GT_RING;
    for (int i = 1; i < GT_RING / 2; i++) gt_collect((gt.slot + i) % GT_RING, 0);
    drs_update(now);
    if (!gt.log) return;
    if (!gt.last_log) gt.last_log = now;
    if (now - gt.last_log >= 2000000000ull) {
        double s = (now - gt.last_log) / 1e9;
#define A(x, n) ((n) ? (x) / (n) : 0.0)
        if (ab_mask > 0) host_log("gputime: ab %d\n", ab_phase);
        host_log("gputime: exec %.1f/s cpu %.2f gpu %.2f ms | in-between %.1f/s cpu %.2f gpu %.2f ms (start %.2f draw %.2f display %.2f restore %.2f) | frame image %.1f/s cpu %.2f gpu %.2f ms\n",
                 gt.n_cpu[0] / s, A(gt.sum_cpu[0], gt.n_cpu[0]), A(gt.sum_gpu[0], gt.n_gpu[0]),
                 gt.n_cpu[1] / s, A(gt.sum_cpu[1], gt.n_cpu[1]), A(gt.sum_gpu[1], gt.n_gpu[1]),
                 A(gt.part[0], gt.n_gpu[1]), A(gt.part[1], gt.n_gpu[1]), A(gt.part[2], gt.n_gpu[1]), A(gt.part[3], gt.n_gpu[1]),
                 gt.n_cpu[2] / s, A(gt.sum_cpu[2], gt.n_cpu[2]), A(gt.sum_gpu[2], gt.n_gpu[2]));
        for (int k = 0; k < 2; k++)
            host_log("gputime: %s draws %.0f, GS-path sprites %.0f, other GS-path primitives %.0f, native triangles %.0f\n", k ? "per in-between" : "per frame",
                     A(gt.cnt[k][0], gt.n_cpu[k]), A(gt.cnt[k][1], gt.n_cpu[k]), A(gt.cnt[k][2], gt.n_cpu[k]), A(gt.cnt[k][3], gt.n_cpu[k]));
        gp_log(gt.n_gpu);
        ab_phase ^= 1;
#undef A
        memset(gt.sum_cpu, 0, sizeof(gt.sum_cpu)); memset(gt.sum_gpu, 0, sizeof(gt.sum_gpu));
        memset(gt.n_cpu, 0, sizeof(gt.n_cpu)); memset(gt.n_gpu, 0, sizeof(gt.n_gpu)); memset(gt.part, 0, sizeof(gt.part));
        memset(gt.cnt, 0, sizeof(gt.cnt));
        gt.last_log = now;
    }
}

/* ---------------- dynamic resolution (dyn_res, with Internal Resolution Auto) ----------------
   Auto's scale (enough to cover the window) is lowered while the GPU cannot keep up and raised
   again when the next step up fits, measured with the timestamps above: the GPU milliseconds of
   an executed frame and of a presented image, averaged over a second, give the share of the GPU
   that 30 executed frames and the display's images (render.c present rate) need. Down after 2
   seconds above 90 % in which images were also missing (below 95 % of the present rate, or the
   game below 28.5 frames a second: on a GPU shared with other programs the timestamps also
   count their work), up after 5 seconds in which the next scale would need below 70 % (its cost
   taken as growing with the pixel count): no back and forth. In half steps: 1.5x is 56 % of 2x's pixels, 1x only 25 %. A change resamples the render
   targets (gs_set_scale) at a frame boundary. */
static struct { float cap; double ms[2]; int n[2], over, under, skip, presents, execs; uint64_t t0; } drs = { 8 };
static int drs_wanted(void) { return g_config.dyn_res && g_config.scale == 0; }
static float drs_cap(void) { return drs.cap; }
/* off: back to the top, and on again the first interval starts fresh (no counts from before) */
static void drs_reset(void) { memset(&drs, 0, sizeof(drs)); drs.cap = 8; }
static void drs_sample(int exec, double ms) { drs.ms[exec] += ms; drs.n[exec]++; }
static void drs_exec(void) { drs.execs++; }
static float auto_scale(void);
static void drs_update(uint64_t now)
{
    extern double render_present_hz(void);
    double u, f;
    float s, top;
    int missing;
    if (!drs_wanted()) { drs_reset(); return; }
    drs.presents++;
    if (!drs.t0) { drs.t0 = now; drs.ms[0] = drs.ms[1] = 0; drs.n[0] = drs.n[1] = 0; drs.presents = drs.execs = 0; return; }
    if (now - drs.t0 < 1000000000ull) return;
    missing = drs.presents < 0.95 * render_present_hz() * (now - drs.t0) / 1e9 || drs.execs < 28.5 * (now - drs.t0) / 1e9;
    top = auto_scale();
    s = drs.cap < top ? drs.cap : top;
    u = (30.0 * (drs.n[1] ? drs.ms[1] / drs.n[1] : 0.0) + render_present_hz() * (drs.n[0] ? drs.ms[0] / drs.n[0] : 0.0)) / 1000.0;
    f = (double)(s + 0.5f) * (s + 0.5f) / ((double)s * s);
    drs.t0 = now; drs.ms[0] = drs.ms[1] = 0; drs.n[0] = drs.n[1] = 0; drs.presents = drs.execs = 0;
    if (drs.skip) { drs.skip--; return; }   /* the second after a change: resampled targets, new shaders' warm-up */
    if (u > 0.9 && missing && s > 1) { drs.under = 0; if (++drs.over < 2) return; }
    else if (s < top && u * f < 0.7) { drs.over = 0; if (++drs.under < 5) return; }
    else { drs.over = drs.under = 0; return; }
    drs.cap = drs.over ? s - 0.5f : s + 0.5f;
    while (drs.over && drs.cap > 1 && u * drs.cap * drs.cap / ((double)s * s) > 0.9) drs.cap -= 0.5f;   /* (at once as far as it takes) */
    host_log("gs: dynamic resolution %gx -> %gx (GPU %.0f %% at %gx)\n", s, drs.cap, u * 100.0, s);
    drs.over = drs.under = 0; drs.skip = 1;
}

int gs_flush_blocked;
   /* native texture decode/materialize, which runs inside a flush (tex_get) */

/* ---------------- replay resources ----------------
   GS memory, the CLUT and native texture slots change during a frame (a page can hold several
   textures and a render target in turn), and an in-between frame replays the events after the
   frame has run. So the executed frame resolves what each draw reads, and its replays reuse
   that instead of resolving again:
   - textures: kept under (epoch, TEX0, TEXA): the GL texture, or the render target (by slot)
     that was sampled; a replay binds the same texture, or that render target as it is now (the
     replay redraws it);
   - render-target reloads from GS memory: the reloaded image is kept and put back when the
     replay reaches the same draw; replays never reload from GS memory nor write it. */
#define MEMO_SIZE 16384
typedef struct { uint64_t tex0, texa; uint32_t epoch, gen; int rt; uint32_t fbp, fbw; GLuint tex; int w, h, amax, amin; float ox, oy, ascale; int is16; } TexMemo;
static TexMemo memo[MEMO_SIZE];
static uint32_t memo_gen = 1;
#define MAX_RELOADS 8
typedef struct { uint32_t epoch, fbp; int pw, ph, applied, zrow; GLuint tex, fbo; int tw, th; } Reload;   /* zrow: the target's after the reload */
static Reload reloads[MAX_RELOADS];
static int nreloads;
static void blit_color(GLuint src_fbo, GLuint dst_fbo, int w, int h);
static void ensure_target(GLuint* tex, GLuint* fbo, int* cw, int* ch, int w, int h);

/* textures deleted while a frame executes stay alive until the next one: its replays still
   bind them (a definition used early in a frame can be forgotten later in it) */
static GLuint* doomed; static size_t ndoomed, cdoomed;
void gs_tex_delete(unsigned int gl_tex)
{
    if (ndoomed == cdoomed) { GROW_TO(doomed, ndoomed + 1, cdoomed); }
    doomed[ndoomed++] = gl_tex;
}
static TexMemo* memo_slot(uint64_t tex0, uint64_t texa, uint32_t epoch, int create)
{
    uint64_t h = (tex0 ^ (texa * 0x94D049BB133111EBull) ^ ((uint64_t)epoch * 0x9E3779B97F4A7C15ull)) * 0xBF58476D1CE4E5B9ull;
    for (int k = 0; k < 32; k++) {
        TexMemo* m = &memo[((uint32_t)(h >> 40) + (uint32_t)k) & (MEMO_SIZE - 1)];
        if (m->gen != memo_gen) {
            if (!create) return NULL;
            m->gen = memo_gen; m->tex0 = tex0; m->texa = texa; m->epoch = epoch; m->rt = -1; m->tex = 0;
            return m;
        }
        if (m->tex0 == tex0 && m->texa == texa && m->epoch == epoch) return m;
    }
    return NULL;
}
/* the memo's render target is still in its slot (not evicted and reused for another one) */
static int memo_rt_ok(const TexMemo* m) { return rts[m->rt].used && rts[m->rt].fbp == m->fbp && rts[m->rt].fbw == m->fbw; }
/* RECVX_ZROW_CHECK=1 (test aid): before each whole-target clear, and after a replay puts back a
   reload, the rows that the target's (and before a clear its depth's) zrow say are 0 are read back;
   a row holding anything else is logged ("zrow: ... not 0"). =2: also the draw target reloaded
   from GS memory at the draw after each executed frame's whole-target clear (the pictures change),
   so replays put back reloads (clear, reload, clear) */
static int zrow_check(void)
{
    static int on = -1;
    if (on < 0) on = SDL_getenv("RECVX_ZROW_CHECK") ? SDL_atoi(SDL_getenv("RECVX_ZROW_CHECK")) : 0;
    return on;
}
static void zrow_verify(int depth)
{
    if (!zrow_check()) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, cur_rt->fbo);
    for (int d = 0; d <= depth && !(d && g_gles); d++) {   /* (ES reads no depth) */
        int z = d ? dz[dz_cur].zrow : cur_rt->zrow, y0 = (int)ceilf(z * g_scale), n = cur_rt->ph - y0, c = d ? 1 : 4;
        size_t cnt = (size_t)cur_rt->pw * (n > 0 ? n : 0) * c, i = 0;
        float* px;
        if (!cnt || !(px = malloc(cnt * sizeof(float)))) continue;
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, y0, cur_rt->pw, n, d ? GL_DEPTH_COMPONENT : GL_RGBA, GL_FLOAT, px);
        while (i < cnt && px[i] == 0.0f) i++;
        if (i < cnt)
            host_log("zrow: FBP %u %s row %d not 0 (zrow %d, %s frame %llu)\n", cur_rt->fbp, d ? "depth" : "colour",
                     y0 + (int)(i / c / (size_t)cur_rt->pw), z, gs_replaying ? "replay" : "executed", (unsigned long long)frame_no);
        free(px);
    }
}
/* executed frame: a render target was reloaded from GS memory for a draw in this epoch */
static void reload_record(const RenderTarget* rt, uint32_t epoch)
{
    Reload* r;
    if (nreloads == MAX_RELOADS) return;
    r = &reloads[nreloads++];
    ensure_target(&r->tex, &r->fbo, &r->tw, &r->th, rt->pw, rt->ph);
    blit_color(rt_src(rt), r->fbo, rt->pw, rt->ph);
    r->epoch = epoch; r->fbp = rt->fbp; r->pw = rt->pw; r->ph = rt->ph; r->applied = 0; r->zrow = rt->zrow;
}
/* replay: put back what the executed frame reloaded up to this point */
static void reload_replay(RenderTarget* rt, uint32_t epoch)
{
    for (int i = 0; i < nreloads; i++) {
        Reload* r = &reloads[i];
        if (r->applied || r->fbp != rt->fbp || r->epoch > epoch || r->pw != rt->pw || r->ph != rt->ph) continue;
        blit_color(r->fbo, rt->fbo, rt->pw, rt->ph);
        if (r->zrow > rt->zrow) rt->zrow = r->zrow;   /* (the image's rows above it are not known to be 0) */
        r->applied = 1;
        zrow_verify(0);   /* (rt is cur_rt: gs_flush) */
    }
}
/* the display target as the frame found it: PS2_swap blends the new image over it, so a
   replay starts from it, not from the executed frame's result (that would add a pre-echo of
   the executed frame). RECVX_REPLAY_RTSTART=0: the old behaviour. */
/* Two images: the executed frame's final image (presented) and the start image. The display
   target as the next frame finds it is the previous frame's final image (nothing draws into
   it in between: replays draw into their own targets), so that image becomes the start image
   and the next final image goes into the other one. A copy only when that does not hold (a
   partial frame drew into it, the scale, the margins or the display buffer changed). */
static struct { GLuint tex, fbo; int pw, ph, dith; } img[2];   /* dith: Dithering at present (scene_dith) */
static int fin, sti, fin_fresh;    /* final and start image; fin_fresh: img[fin] is the display target */
static uint32_t fin_fbp, fin_fbw;
static int start_valid;
static uint32_t start_fbp, start_fbw;
static int rtstart_enabled(void)
{
    static int v = -1;
    if (v < 0) v = !SDL_getenv("RECVX_REPLAY_RTSTART") || SDL_atoi(SDL_getenv("RECVX_REPLAY_RTSTART")) != 0;
    return v;
}
/* ---------------- replay targets ----------------
   A replay draws into a second set of targets, swapped in for its duration (shadow[]), so the
   executed frame's targets are never drawn over and need no copy back. What a replay finds in
   a target must still be what the frame found there: the display target's start image (above),
   for every other target the executed frame's result (what replays drawing over the targets
   and undoing it saw), but only where the frame reads it before overwriting it. The executed
   frame notes per target whether its first access was an opaque write over a whole area (the
   clear after the swap, Ps2ShadowStart's) and which area (first[]); only the rest is copied (a
   few rows and columns), otherwise the whole target. Saves the copy back of every target per
   replay and the copy of every target per executed frame. */
typedef struct { GLuint tex, fbo; int pw, ph; } Shadow;
static Shadow shadow[MAX_RT];
static RenderTarget rts_snap[MAX_RT];
static int disp_end = -1;   /* the target presented after the executed frame */

static void blit_area(GLuint src_fbo, GLuint dst_fbo, int x0, int y0, int x1, int y1)
{
    if (x1 <= x0 || y1 <= y0) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, src_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst_fbo);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(x0, y0, x1, y1, x0, y0, x1, y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

/* executed frame: the first draw into rt; COVER if it overwrites an area whatever was there:
   a sprite first in the batch, no alpha test, no FBMSK, the depth test passes, all channels
   written, and no blending or one whose result is the source (A = B, D = Cs; or the frame copy
   of PS2_swap with frame blend off, (Cs - Cd) * 128/128 + Cd: GL's Cs * 1 + Cd * 0); the area
   shrunk by a pixel against rounding */
static void rt_first_draw(const RenderTarget* rt, const DrawState* st, uint32_t fbw, uint32_t fpsm)
{
    int i = (int)(rt - rts), zte = (st->ctx.test >> 16) & 1, ztst = (st->ctx.test >> 17) & 3;
    uint64_t sc = st->ctx.scissor;
    int x0 = sc & 0x7FF, x1 = (sc >> 16) & 0x7FF, y0 = (sc >> 32) & 0x7FF, y1 = (sc >> 48) & 0x7FF;
    float sx0 = vbuf[0].x, sx1 = vbuf[0].x, sy0 = vbuf[0].y, sy1 = vbuf[0].y, ax, ay, bx, by;
    uint64_t al = st->ctx.alpha;
    int a = al & 3, b = (al >> 2) & 3, c = (al >> 4) & 3, d = (al >> 6) & 3;
    int opaque = !((st->prim >> 6) & 1) || (a == b && d == 0) || (a == 0 && b == 1 && c == 2 && d == 1 && ((al >> 32) & 0xFF) == 128);
    first[i].how = FIRST_READ;
    if (!batch_sprite_first || !opaque || vcount < 6 || (zte && ztst != 1) || fpsm == PSMCT24) return;
    for (int k = 1; k < 6; k++) {
        sx0 = gs_minf(sx0, vbuf[k].x); sx1 = gs_maxf(sx1, vbuf[k].x);
        sy0 = gs_minf(sy0, vbuf[k].y); sy1 = gs_maxf(sy1, vbuf[k].y);
    }
    if (g_margin_x && x0 == 0 && x1 >= (int)fbw * 64 - 1) { x0 = -g_margin_x; x1 += g_margin_x; }   /* as gs_flush */
    ax = gs_maxf((sx0 + g_margin_x) * g_scale, (float)(int)((x0 + g_margin_x) * g_scale));
    bx = gs_minf((sx1 + g_margin_x) * g_scale, (float)((int)((x0 + g_margin_x) * g_scale) + (int)((x1 - x0 + 1) * g_scale)));
    ay = gs_maxf(sy0 * g_scale, (float)(int)(y0 * g_scale));
    by = gs_minf(sy1 * g_scale, (float)((int)(y0 * g_scale) + (int)((y1 - y0 + 1) * g_scale)));
    first[i].x0 = (int)ceilf(ax) + 1; first[i].x1 = (int)floorf(bx) - 1;
    first[i].y0 = (int)ceilf(ay) + 1; first[i].y1 = (int)floorf(by) - 1;
    if (first[i].x0 < 0) first[i].x0 = 0;
    if (first[i].y0 < 0) first[i].y0 = 0;
    if (first[i].x1 > rt->pw) first[i].x1 = rt->pw;
    if (first[i].y1 > rt->ph) first[i].y1 = rt->ph;
    if (first[i].x1 > first[i].x0 && first[i].y1 > first[i].y0) first[i].how = FIRST_COVER;
}
/* the image presented last (gs_present_again): the texture it was drawn from, and whether that was an in-between
   image's (then a replay target, after the replay a shadow[] one: kept until the next replay) or the frame's own
   (img[]: kept until the next executed frame) */
static struct { GLuint tex; int vw, vh, dith, inb; uint64_t frame; unsigned gen; } shown_img;
/* a replay target for rts[i], cleared (a blend that ignores the destination still multiplies
   it by 0: no NaN from uninitialized memory) */
static void shadow_ensure(int i)
{
    Shadow* sh = &shadow[i];
    if (shown_img.tex == sh->tex) shown_img.tex = 0;   /* (the image shown last goes: held once more at a new scale it was black) */
    ensure_target(&sh->tex, &sh->fbo, &sh->pw, &sh->ph, rts[i].pw, rts[i].ph);
    glBindFramebuffer(GL_FRAMEBUFFER, sh->fbo);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
}
/* executed frame: rt is read (sampled, reloaded, captured) */
static void rt_touch(const RenderTarget* rt)
{
    if (!gs_replaying && rt && first[rt - rts].how == FIRST_NONE) first[rt - rts].how = FIRST_READ;
}

/* An in-between image captures its own target where the executed frame did (the full-screen
   distortion of the under-water views, effect 110, draws the whole picture back from it), and
   its draws bind that capture in place of the executed frame's: bound to the executed frame's
   capture, every in-between image showed the executed frame (30 FPS motion). Kept textures,
   valid for the current replay only (gs_replay_begin). */
static struct { GLuint exec, tex, fbo; int pw, ph, live; } rcap[2];   /* ponytail: 2 captures per frame; more fall back to the executed frame's */
static GLuint replay_capture_for(GLuint t)
{
    for (int k = 0; k < 2; k++) if (rcap[k].live && rcap[k].exec == t) return rcap[k].tex;
    return t;
}

void gs_replay_begin(void)
{
    rcap[0].live = rcap[1].live = 0;
    RenderTarget* disp = start_valid ? rt_find(start_fbp, start_fbw) : NULL;
    if (disp && (disp->pw != img[sti].pw || disp->ph != img[sti].ph)) disp = NULL;
    for (int i = 0; i < nreloads; i++) reloads[i].applied = 0;
    gp_mark(GP_REPLAY_START);
    for (int i = 0; i < MAX_RT; i++) {
        RenderTarget* rt = &rts[i];
        Shadow* sh = &shadow[i];
        GLuint tex, fbo, src;
        int how = first[i].how;
        if (!rt->used) continue;
        if (sh->pw != rt->pw || sh->ph != rt->ph || !sh->tex) shadow_ensure(i);
        tex = rt->tex; fbo = rt->fbo;   /* swap: the executed frame's target waits in shadow[] */
        rt->tex = sh->tex; rt->fbo = sh->fbo;
        sh->tex = tex; sh->fbo = fbo;
        src = rt == disp ? img[sti].fbo : rt->lazy ? rt->lazy : fbo;
        rt->lazy = 0;   /* (the executed frame's again after the replay, rt_restore) */
        if (rt == disp) rt->zrow = rt->vh;   /* (the start image's zero rows are not known; restored after the replay) */
        if (how == FIRST_NONE && (rt == disp || i == disp_end)) how = FIRST_READ;   /* presented */
        if (how == FIRST_READ) blit_color(src, rt->fbo, rt->pw, rt->ph);
        else if (how == FIRST_COVER) {
            int x0 = first[i].x0, y0 = first[i].y0, x1 = first[i].x1, y1 = first[i].y1;
            blit_area(src, rt->fbo, 0, 0, rt->pw, y0);
            blit_area(src, rt->fbo, 0, y1, rt->pw, rt->ph);
            blit_area(src, rt->fbo, 0, y0, x0, y1);
            blit_area(src, rt->fbo, x1, y0, rt->pw, y1);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    gt_mark(GT_RB);
}

/* the draw's program (variant v) and the uniforms set before its texture */
static void prog_use(int v, const DrawState* st, int premul, int tme)
{
    uint32_t zpsm = (st->ctx.zbuf >> 24) & 0xF;
    if (!progs[v]) for (int k = 0; k < V_SMOOTH; k++) if (!progs[(v & ~(V_SMOOTH - 1)) | k]) prog_build((v & ~(V_SMOOTH - 1)) | k);   /* (its family at once: one pause) */
    pcur = &pu[v];
    glUseProgram(progs[v]);
    uni2f(pcur->rt_size, (float)cur_rt->vw, (float)cur_rt->vh);
    uni1f(pcur->rt_margin, (float)g_margin_x);
    uni1f(pcur->zscale, 1.0f / (zpsm == 0 ? 4294967296.0f : zpsm == 1 ? 16777216.0f : 65536.0f));
    uni1i(pcur->premul, premul);
    uni1i(pcur->tme, tme);
}

/* A batch that is one opaque sprite of one colour over the whole scissor area (the clear of the draw
   buffer after the swap: black or the room's background; Ps2ShadowStart's of the shadow target), depth unwritten or written 0:
   glClear in the scissor, with the colour mask the draw would have. The same values (0 is exact
   in every format; depth 0 is what the sprite's z 0 gives), but the GPU clears the target's
   compression metadata instead of writing every pixel. RECVX_FAST_CLEAR=0: drawn. */
static int fast_clear(const DrawState* st, int tme)
{
    static int on = -1;
    int zte = (st->ctx.test >> 16) & 1, ztst = (st->ctx.test >> 17) & 3, zmsk = (st->ctx.zbuf >> 32) & 1;
    uint64_t sc = st->ctx.scissor;
    int sx0 = sc & 0x7FF, sx1 = (sc >> 16) & 0x7FF, sy0 = (sc >> 32) & 0x7FF, sy1 = (sc >> 48) & 0x7FF;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    uint32_t fpsm = (st->ctx.frame >> 24) & 0x3F;
    int full = 0, keep0 = 0, keep1 = 0, colour = vbuf[0].r != 0.0f || vbuf[0].g != 0.0f || vbuf[0].b != 0.0f || vbuf[0].a != 0.0f;
    static struct { GLuint tex, fbo, depth; int pw, ph; unsigned gen; int rt8; } keep;
    if (keep.gen != gl_gen) { memset(&keep, 0, sizeof(keep)); keep.gen = gl_gen; }   /* (a lost context) */
    if (on < 0) on = !SDL_getenv("RECVX_FAST_CLEAR") || SDL_atoi(SDL_getenv("RECVX_FAST_CLEAR")) != 0;
    if (!on || ab_off(1) || !batch_full_cover || vcount != 6 || nsruns || tme || ((st->prim >> 5) & 1) || (zte && ztst != 1)) return 0;
    for (int k = 0; k < 6; k++) {
        const GlVertex* v = &vbuf[k];
        if (v->r != vbuf[0].r || v->g != vbuf[0].g || v->b != vbuf[0].b || v->a != vbuf[0].a || v->w != 1.0f || (!zmsk && v->z != 0.0f)) return 0;
        x0 = gs_minf(x0, v->x); x1 = gs_maxf(x1, v->x); y0 = gs_minf(y0, v->y); y1 = gs_maxf(y1, v->y);
    }
    if (g_margin_x && sx0 == 0 && sx1 >= (int)((st->ctx.frame >> 16) & 0x3F) * 64 - 1) { sx0 = -g_margin_x; sx1 += g_margin_x; }   /* as gs_flush */
    {   /* the sprite's pixels (as the vertex shader places them) cover gs_flush's scissor box within the target */
        float px0 = (x0 + g_margin_x) * g_scale, px1 = (x1 + g_margin_x) * g_scale, py0 = y0 * g_scale, py1 = y1 * g_scale;
        int bx0 = (int)((sx0 + g_margin_x) * g_scale), by0 = (int)(sy0 * g_scale);
        int bx1 = bx0 + (int)((sx1 - sx0 + 1) * g_scale), by1 = by0 + (int)((sy1 - sy0 + 1) * g_scale);
        if (bx0 < 0) bx0 = 0;
        if (by0 < 0) by0 = 0;
        if (bx1 > cur_rt->pw) bx1 = cur_rt->pw;
        if (by1 > cur_rt->ph) by1 = cur_rt->ph;
        if (px0 > (float)bx0 || py0 > (float)by0 || px1 < (float)bx1 || py1 < (float)by1) return 0;
        /* The whole target where the rest of it already holds what the clear writes (0 below the
           box, the box the full width from the top): a GPU clears a whole target by resetting its
           compression metadata (fast clear), a part of it by drawing (radeonsi: no faster than the
           sprite). RECVX_AB bit 8: always the box. */
        /* a few rows below the box that hold something (a fade sprite once drew row 480 of FBP 0) are
           copied aside and put back */
        keep0 = by1; keep1 = (int)ceilf(cur_rt->zrow * g_scale);
        if (!zmsk && (int)ceilf(dz[dz_cur].zrow * g_scale) > keep1) keep1 = (int)ceilf(dz[dz_cur].zrow * g_scale);
        if (keep1 > cur_rt->ph) keep1 = cur_rt->ph;
        full = bx0 == 0 && by0 == 0 && bx1 >= cur_rt->pw && keep1 - keep0 <= (int)(32 * g_scale) && !ab_off(8);
    }
    if (colour && (!full || ab_off(1024))) return 0;   /* (a room's background colour: only as a whole-target clear) */
    if (cur_rt->lazy && (!full || keep1 > keep0 || fpsm == PSMCT24)) return 0;   /* (something of its picture stays: drawn, after that is settled) */
    if (full && !cur_rt->lazy) zrow_verify(!zmsk);
    cur_rt->lazy = 0;
    if (full && keep1 > keep0) {
        if (keep.rt8 != rt8) { keep.rt8 = rt8; keep.pw = 0; }   /* (its colour and with it its depth made anew) */
        int kw = keep.pw, kh = keep.ph;
        ensure_target(&keep.tex, &keep.fbo, &keep.pw, &keep.ph, cur_rt->pw, (int)(32 * g_scale) + 1);
        if (!keep.depth || kw != keep.pw || kh != keep.ph) {   /* (and a depth of the same size: the blit takes both) */
            if (!keep.depth) glGenTextures(1, &keep.depth);
            glBindTexture(GL_TEXTURE_2D, keep.depth);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, keep.pw, keep.ph, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, keep.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, keep.depth, 0);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, cur_rt->fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, keep.fbo);
        glDisable(GL_SCISSOR_TEST);
        glBlitFramebuffer(0, keep0, cur_rt->pw, keep1, 0, 0, cur_rt->pw, keep1 - keep0, GL_COLOR_BUFFER_BIT | (zmsk ? 0 : GL_DEPTH_BUFFER_BIT), GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, cur_rt->fbo);
    }
    gp_mark(GP_CLEAR);
    glClearColor(vbuf[0].r, vbuf[0].g, vbuf[0].b, (float)(int)(vbuf[0].a * 255.0f + 0.5f) / 128.0f);   /* (alpha exact, as the shader: a driver may cut to 16F, not round) */
    if (!zmsk) glClearDepth(0.0);
    if (full) glDisable(GL_SCISSOR_TEST);
    glClear(GL_COLOR_BUFFER_BIT | (zmsk ? 0 : GL_DEPTH_BUFFER_BIT));
    if (full) {
        if (colour) {   /* the rows below the box are 0 again */
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, keep0, cur_rt->pw, cur_rt->ph - keep0);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
        }
        if (keep1 > keep0) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, keep.fbo);
            glBlitFramebuffer(0, 0, cur_rt->pw, keep1 - keep0, 0, keep0, cur_rt->pw, keep1, GL_COLOR_BUFFER_BIT | (zmsk ? 0 : GL_DEPTH_BUFFER_BIT), GL_NEAREST);
            glBindFramebuffer(GL_FRAMEBUFFER, cur_rt->fbo);
        }
        glEnable(GL_SCISSOR_TEST);
        if (fpsm != PSMCT24 && keep1 <= keep0) cur_rt->zrow = 0;   /* (alpha masked: only the rows that were 0 are known) */
        if (colour && cur_rt->zrow < sy1 + 1) cur_rt->zrow = sy1 + 1;
        if (!zmsk && keep1 <= keep0) dz[dz_cur].zrow = 0;
        if (zrow_check() == 2 && !gs_replaying) cur_rt->stale = 1;
    }
    gt_cnt[0]++;
    return 1;
}

/* the screen box (GS pixels) of batch positions v0..v1-1 (triangles; a static run's from the executed frame's
   vertices); 0: not known (a vertex at or behind the eye, not finite) */
static GlVertex* ncache;
typedef struct { float x0, y0, x1, y1; } GroupBox;
#define GROUP_MERGE 32   /* ponytail: groups checked pairwise, at most this many share draws */
/* the batch's vertex at position k (a static run's from the executed frame's vertices); r: the run index, from 0 for
   increasing k */
static const GlVertex* batch_vertex(int k, int* r)
{
    while (*r < nsruns && sruns[*r].start + sruns[*r].count <= k) ++*r;
    return *r < nsruns && sruns[*r].start <= k ? &ncache[sruns[*r].first + (k - sruns[*r].start)] : &vbuf[k];
}
static int group_box(int v0, int v1, GroupBox* b)
{
    int r = 0;
    b->x0 = b->y0 = INFINITY; b->x1 = b->y1 = -INFINITY;
    for (int k = v0; k < v1; k++) {
        const GlVertex* v = batch_vertex(k, &r);
        float x = v->x / v->w, y = v->y / v->w;
        if (!(v->w > 0) || !isfinite(x) || !isfinite(y)) return 0;
        b->x0 = gs_minf(b->x0, x); b->x1 = gs_maxf(b->x1, x); b->y0 = gs_minf(b->y0, y); b->y1 = gs_maxf(b->y1, y);
    }
    return 1;
}
/* no pixel (sample) in both: a pixel's margin between them */
static int boxes_apart(const GroupBox* a, const GroupBox* b)
{
    return a->x1 + 1 < b->x0 || b->x1 + 1 < a->x0 || a->y1 + 1 < b->y0 || b->y1 + 1 < a->y0;
}

/* No fragment of the batch can pass its alpha test (GEQUAL, GREATER, NEVER): the largest alpha the shader can compute,
   from the vertices' and the texture's largest (amax, 255 if not known), is a whole level below the reference */
static int all_fail(const DrawState* st, int tme, int amax)
{
    uint64_t test = st->ctx.test;
    int atst = (test >> 1) & 7, aref = (test >> 4) & 0xFF, tfx = (st->ctx.tex0 >> 35) & 3, tcc = (st->ctx.tex0 >> 34) & 1, va = 0, hi128;
    float m = 0.0f;
    if (atst == 0) return 1;
    if (atst != 5 && atst != 6) return 0;
    for (int k = 0, r = 0; k < vcount; k++) m = gs_maxf(m, batch_vertex(k, &r)->a);
    va = (int)(m * 255.0f + 0.5f);
    /* (the shader's alpha times 128: modulate t*v/128, decal t, highlight t+v, highlight2 t; without TCC or a texture v) */
    hi128 = !tme || !tcc ? va * 128 : tfx == 0 ? amax * va : tfx == 2 ? (amax + va) * 128 : amax * 128;
    return atst == 5 ? hi128 <= (aref - 1) * 128 : hi128 <= aref * 128;
}

/* Every fragment of the two-pass group at batch positions v0..v1-1 passes its alpha test (GEQUAL, GREATER): the
   smallest alpha the shader can compute, from the vertices' and the texels' smallest, reaches the reference. In whole
   levels as the shader floors them (its +0.0001 takes up the float error of an exact level): modulate t*v/128, decal t,
   highlight t+v, highlight2 t; without TCC or a texture v. The texels: the smallest in the 8x8 blocks of the texture's
   alpha map (am; NULL: the whole texture's amin, 0 if not known) its texture coordinates reach - their box (within
   the vertices' as interpolation keeps them, Q > 0) a texel wider on each side for filtering and float error. A region
   clamp or repeat, a box across a repeating edge or a texture of another size than TEX0's (over 1024) takes amin. */
static int group_passes(const DrawState* st, int tme, int amin, const AlphaMap* am, int v0, int v1)
{
    uint64_t test = st->ctx.test, tex0 = st->ctx.tex0;
    int atst = (test >> 1) & 7, aref = (test >> 4) & 0xFF, tfx = (tex0 >> 35) & 3, tcc = (tex0 >> 34) & 1, va = 255, lo, ta = amin;
    int fst = (st->prim >> 8) & 1, cl = (int)(st->ctx.clamp & 15), tw = 1 << ((tex0 >> 26) & 0xF), th = 1 << ((tex0 >> 30) & 0xF);
    float s0 = INFINITY, s1 = -INFINITY, t0 = INFINITY, t1 = -INFINITY;
    if (atst != 5 && atst != 6) return 0;
    if (!tme || !tcc || (cl & 3) >= 2 || (cl >> 2) >= 2 || (am && (am->w != tw || am->h != th))) am = NULL;
    for (int k = v0, r = 0; k < v1; k++) {
        const GlVertex* v = batch_vertex(k, &r);
        int a = (int)(v->a * 255.0f + 0.5f);
        if (a < va) va = a;
        if (am) {
            float s = fst ? v->s : v->s / v->q * (float)tw, t = fst ? v->t : v->t / v->q * (float)th;
            if ((!fst && !(v->q > 0)) || !isfinite(s) || !isfinite(t)) am = NULL;
            else { s0 = gs_minf(s0, s); s1 = gs_maxf(s1, s); t0 = gs_minf(t0, t); t1 = gs_maxf(t1, t); }
        }
    }
    if (am && s1 < 1e6f && t1 < 1e6f && s0 > -1e6f && t0 > -1e6f) {
        int x0 = (int)floorf(s0) - 1, x1 = (int)floorf(s1) + 1, y0 = (int)floorf(t0) - 1, y1 = (int)floorf(t1) + 1;
        if (((cl & 3) == 0 && (x0 < 0 || x1 >= tw)) || (((cl >> 2) & 3) == 0 && (y0 < 0 || y1 >= th))) x1 = -1;   /* (wraps) */
        else {   /* clamped */
            x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0; x1 = x1 >= tw ? tw - 1 : x1; y1 = y1 >= th ? th - 1 : y1;
        }
        if (x1 >= x0) {
            ta = 255;
            for (int by = y0 / 8; by <= y1 / 8; by++)
                for (int bx = x0 / 8; bx <= x1 / 8; bx++) if (am->m[by * am->bw + bx] < ta) ta = am->m[by * am->bw + bx];
        }
    }
    lo = !tme || !tcc ? va : tfx == 0 ? ta * va / 128 : tfx == 2 ? ta + va : ta;
    if (lo > 255) lo = 255;
    return atst == 5 ? lo >= aref : lo > aref;
}

/* Every fragment of the textured batch passes its alpha test (GEQUAL, GREATER) whatever texel it reads: group_passes'
   sum with the texture's smallest alpha only */
static int all_pass(const DrawState* st, int amin)
{
    int atst = (st->ctx.test >> 1) & 7, aref = (st->ctx.test >> 4) & 0xFF, tfx = (st->ctx.tex0 >> 35) & 3, tcc = (st->ctx.tex0 >> 34) & 1, va, lo;
    float m = 1.0f;
    if (atst != 5 && atst != 6) return 0;
    if (!nsruns) for (int k = 0; k < vcount; k++) m = vbuf[k].a < m ? vbuf[k].a : m;
    else for (int k = 0, r = 0; k < vcount; k++) { float a = batch_vertex(k, &r)->a; m = a < m ? a : m; }
    va = (int)(m * 255.0f + 0.5f);
    lo = !tcc ? va : tfx == 0 ? amin * va / 128 : tfx == 2 ? amin + va : amin;
    return atst == 5 ? lo >= aref : lo > aref;
}

/* PS2_swap's copy of the finished picture from the draw buffer (src) into the display buffer (cur_rt) with the frame blend
   off: one opaque sprite, texel for pixel. The two targets swap their textures instead of 1.6 million pixels (at 2x) read and
   written; the draw buffer's picture is then the display buffer's (lazy), and is copied back only if something
   wants it before the next frame's clear. The frame's final image is taken from the display buffer the same way
   (gs_frame_executed). Not the same to the bit: the copy sampled half a GS pixel to the right and below, so the picture moves
   by that (one pixel at 2x), and where 16F targets keep k/255 a little below k (radeonsi, NVIDIA) it lost a level with Dithering off (RGBA8, rt8,
   keeps k). RECVX_AB_OFF=2048: copied. */
static int swap_copy(const DrawState* st, RenderTarget* src)
{
    uint64_t al = st->ctx.alpha, sc = st->ctx.scissor;
    int abe = (st->prim >> 6) & 1, zte = (st->ctx.test >> 16) & 1, ztst = (st->ctx.test >> 17) & 3, z;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, w = (float)(((st->ctx.frame >> 16) & 0x3F) * 64);
    GLuint t;
    if (vcount != 6 || nsruns || npgrp || ab_off(2048) || src->pw != cur_rt->pw || src->ph != cur_rt->ph || (st->ctx.frame >> 32) ||
        ((st->ctx.frame >> 24) & 0x3F) != PSMCT32 || (st->ctx.test & 1) || (zte && ztst != 1) || ((st->prim >> 5) & 1) || !((st->prim >> 8) & 1) ||
        ((st->ctx.tex0 >> 35) & 3) || !((st->ctx.tex0 >> 34) & 1) || (st->ctx.clamp & 15) || ((st->ctx.tex1 >> 5) & 1)) return 0;
    if (abe && !((al & 0xFF) == 0x64 && ((al >> 32) & 0xFF) == 128)) return 0;   /* (Cs - Cd) * 128/128 + Cd */
    if ((sc & 0x7FF) != 0 || ((sc >> 16) & 0x7FF) < (uint64_t)w - 1 || ((sc >> 32) & 0x7FF) != 0 || ((sc >> 48) & 0x7FF) < 479) return 0;
    for (int k = 0; k < 6; k++) {
        const GlVertex* v = &vbuf[k];
        if (v->s - v->x != 0.5f || v->t - v->y != 0.5f || v->w != 1.0f || fabsf(v->r * 255.0f - 128.0f) > 0.01f || v->g != v->r || v->b != v->r || v->a != v->r) return 0;
        x0 = gs_minf(x0, v->x); x1 = gs_maxf(x1, v->x); y0 = gs_minf(y0, v->y); y1 = gs_maxf(y1, v->y);
    }
    if (x0 > (float)-g_margin_x || x1 < w + (float)g_margin_x || y0 > 0 || y1 < 480) return 0;
    rt_settle(src);
    rt_settle_from(cur_rt->fbo);
    t = src->tex; src->tex = cur_rt->tex; cur_rt->tex = t;
    t = src->fbo; src->fbo = cur_rt->fbo; cur_rt->fbo = t;
    z = src->zrow;
    src->lazy = cur_rt->fbo;
    cur_rt->lazy = 0;
    cur_rt->zrow = z;
    return 1;
}

void gs_flush(void)
{
    const DrawState* st = &batch_state;
    TexMemo *replay_memo = NULL, *record_memo = NULL;
    uint32_t fbp, fbw, fpsm, fbmsk;
    int premul = 0, tme, afail, from_rt = 0, pv, draw_y1, had_runs, tex_amax = 255, tex_amin = 0;
    const AlphaMap* amap = NULL;   /* (the bound texture's, group_passes) */
    GLboolean dmask, cmask[4];
    int why = gs_why;
    gs_why = GS_WHY_OTHER;
    if (gs_flush_blocked) return;
    uint64_t test;
    if (!batch_valid || vcount == 0) { vcount = 0; nsruns = 0; npgrp = 0; return; }
    stat_flushes++;
    if (census_on > 0) census_batch(why, vbuf[0].w != 1.0f || nsruns);

    fbp = st->ctx.frame & 0x1FF; fbw = (st->ctx.frame >> 16) & 0x3F; fpsm = (st->ctx.frame >> 24) & 0x3F;
    fbmsk = (uint32_t)(st->ctx.frame >> 32);
    cur_rt = rt_get(fbp, fbw, fpsm);

    if (gs_replaying) {   /* never from GS memory: what the executed frame loaded here */
        cur_rt->pending_reload = 0;
        reload_replay(cur_rt, st->epoch);
    } else if (cur_rt->pending_reload) {
        cur_rt->pending_reload = 0;
        if (!batch_full_cover) { rt_settle(cur_rt); rt_load_from_mem(cur_rt); stat_reloads++; reload_record(cur_rt, st->epoch); rt_touch(cur_rt); }
    }
    if (!gs_replaying && first[cur_rt - rts].how == FIRST_NONE) rt_first_draw(cur_rt, st, fbw, fpsm);
    glBindFramebuffer(GL_FRAMEBUFFER, cur_rt->fbo);   /* (not passed on when bound: gl_loader; a tiled GPU's driver may end its render pass at a bind) */
    depth_for(st->ctx.zbuf & 0x1FF, cur_rt->fbo, cur_rt->pw, cur_rt->ph);
    glViewport(0, 0, cur_rt->pw, cur_rt->ph);
    {
        uint64_t sc = st->ctx.scissor;
        int x0 = sc & 0x7FF, x1 = (sc >> 16) & 0x7FF, y0 = (sc >> 32) & 0x7FF, y1 = (sc >> 48) & 0x7FF;
        if (!cur_rt->has_box || x0 < cur_rt->bx0 || y0 < cur_rt->by0 || x1 > cur_rt->bx1 || y1 > cur_rt->by1) {
            /* the drawn area: the scissor, cut to the vertices of a 2D batch. A copy into a small
               target under a full-screen scissor (PS2_Render_Tex_Sub: 320x240 into FBP 476) must
               not claim the pages below it, where a CLUT upload would mark it stale. Native 3D
               (homogeneous positions) and static runs keep the scissor. */
            int b0 = x0, b1 = x1, c0 = y0, c1 = y1;
            if (!nsruns || (!gs_replaying && ring_direct())) {
                float mx0 = 1e9f, mx1 = -1e9f, my0 = 1e9f, my1 = -1e9f;
                int k, r = 0;
                const GlVertex* v;
                for (k = 0; k < vcount && (v = batch_vertex(k, &r))->w == 1.0f; k++) {
                    mx0 = gs_minf(mx0, v->x); mx1 = gs_maxf(mx1, v->x);
                    my0 = gs_minf(my0, v->y); my1 = gs_maxf(my1, v->y);
                }
                if (k == vcount) {
                    if (mx0 > b0) b0 = (int)floorf(mx0);
                    if (mx1 < b1) b1 = (int)ceilf(mx1);
                    if (my0 > c0) c0 = (int)floorf(my0);
                    if (my1 < c1) c1 = (int)ceilf(my1);
                }
            }
            if (!cur_rt->has_box) { cur_rt->has_box = 1; cur_rt->bx0 = b0; cur_rt->by0 = c0; cur_rt->bx1 = b1; cur_rt->by1 = c1; }
            else {
                if (b0 < cur_rt->bx0) cur_rt->bx0 = b0;
                if (c0 < cur_rt->by0) cur_rt->by0 = c0;
                if (b1 > cur_rt->bx1) cur_rt->bx1 = b1;
                if (c1 > cur_rt->by1) cur_rt->by1 = c1;
            }
        }
        if (g_margin_x && x0 == 0 && x1 >= (int)fbw * 64 - 1) { x0 = -g_margin_x; x1 += g_margin_x; }   /* full width -> widened view */
        glEnable(GL_SCISSOR_TEST);
        draw_y1 = y1 + 1 < cur_rt->vh ? y1 + 1 : cur_rt->vh;
        glScissor((GLint)((x0 + g_margin_x) * g_scale), (GLint)(y0 * g_scale),
                  (GLsizei)((x1 - x0 + 1) * g_scale), (GLsizei)((y1 - y0 + 1) * g_scale));
    }
    {   /* the branches the draw takes; the alpha test where it can discard: not off, not ALWAYS */
        static int notex = -1;   /* RECVX_DBG_NOTEX, below */
        int t, cl = (int)(st->ctx.clamp & 15);
        if (notex < 0) notex = SDL_getenv("RECVX_DBG_NOTEX") != NULL;
        t = (st->prim >> 4) & 1 && !notex;
        pv = ((st->ctx.test & 1) && ((st->ctx.test >> 1) & 7) != 1 ? V_ATEST : 0) | (t ? V_TEX : 0) |
             (t && ((cl & 3) >= 2 || (cl >> 2) >= 2) ? V_REGION : 0) | ((st->prim >> 5) & 1 ? V_FOG : 0);
    }
    clip_distances(1);

    /* depth */
    test = st->ctx.test;
    {
        int zte = (test >> 16) & 1, ztst = (test >> 17) & 3, zmsk = (st->ctx.zbuf >> 32) & 1;
        static const GLenum zf[4] = { GL_NEVER, GL_ALWAYS, GL_GEQUAL, GL_GREATER };
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(zte ? zf[ztst] : GL_ALWAYS);
        dmask = zmsk ? GL_FALSE : GL_TRUE;
        glDepthMask(dmask);
    }
    /* color mask from FBMSK (whole channels only) */
    cmask[0] = (fbmsk & 0xFF) != 0xFF; cmask[1] = (fbmsk & 0xFF00) != 0xFF00; cmask[2] = (fbmsk & 0xFF0000) != 0xFF0000;
    cmask[3] = ((fbmsk >> 24) != 0xFF) && fpsm != PSMCT24;
    glColorMask(cmask[0], cmask[1], cmask[2], cmask[3]);

    apply_blend(st, &premul);

    /* texture */
    tme = (st->prim >> 4) & 1;
    {
        static int notex = -1;   /* read once: an environment lookup per draw */
        if (notex < 0) notex = SDL_getenv("RECVX_DBG_NOTEX") != NULL;
        if (notex) { tme = 0; glDisable(GL_BLEND); }
    }
    if (!tme) prog_use(pv | (scene_smooth ? V_SMOOTH : 0), st, premul, tme);
    if (tme) {   /* (the program below, once the texture is known) */
        uint64_t tex0 = st->ctx.tex0;
        uint32_t tbp = tex0 & 0x3FFF, tpsm = (tex0 >> 20) & 0x3F;
        uint32_t tw = 1u << ((tex0 >> 26) & 0xF), th = 1u << ((tex0 >> 30) & 0xF);
        float ox = 0, oy = 0;
        RenderTarget* srt;
        int is16 = 0;
        dbg_tex0 = tex0;
        {   /* replay resources: the executed frame resolves, its replays reuse */
            TexMemo* m = memo_slot(tex0, st->texa, st->epoch, !gs_replaying);
            if (gs_replaying && (!m || (m->rt >= 0 ? !memo_rt_ok(m) : !m->tex))) { vcount = 0; nsruns = 0; npgrp = 0; return; }
                /* the executed frame did not draw this (or what it sampled is gone): neither does its
                   replay (it would resolve against the state the frame left; replays load no CLUT) */
            if (gs_replaying && m) {
                srt = m->rt >= 0 ? &rts[m->rt] : NULL;
                ox = m->ox; oy = m->oy; is16 = m->is16;
                replay_memo = m;
            } else {
                srt = tbp == mv_tbp ? NULL : rt_for_texture(tbp, tpsm, &ox, &oy, &is16);
                if (m && !gs_replaying) { m->rt = srt && srt != cur_rt ? (int)(srt - rts) : -1; m->fbp = srt ? srt->fbp : 0; m->fbw = srt ? srt->fbw : 0; m->ox = ox; m->oy = oy; m->is16 = is16; record_memo = m; }
            }
        }
        rt_touch(srt);
        from_rt = srt && srt != cur_rt;
        if (from_rt && !is16 && ox == 0 && oy == 0 && swap_copy(st, srt)) { vcount = 0; return; }
        if (srt && srt->lazy) { rt_settle(srt); glBindFramebuffer(GL_FRAMEBUFFER, cur_rt->fbo); glEnable(GL_SCISSOR_TEST); }
        GLint filt = ((st->ctx.tex1 >> 5) & 1) ? GL_LINEAR : GL_NEAREST;
        int wms = st->ctx.clamp & 3, wmt = (st->ctx.clamp >> 2) & 3;
        glActiveTexture(GL_TEXTURE0);
        if (srt && srt != cur_rt) {
            prog_use(pv | (scene_smooth || scene_dith ? V_RTMIX : 0), st, premul, tme);   /* (Dithering: its blend of two levels) */
            glBindTexture(GL_TEXTURE_2D, srt->tex);
            /* texel (GS units) -> RT normalized */
            uni4f(pcur->texofs, 1.0f / srt->vw, 1.0f / srt->vh, (ox + g_margin_x) / srt->vw, oy / srt->vh);
            uni1f(pcur->tex_alpha_scale, 128.0f);
            uni4f(pcur->rt16, (float)is16, (float)(st->texa & 0xFF), (float)((st->texa >> 32) & 0xFF), (float)((st->texa >> 15) & 1));
        } else {
            int w, h;
            float ascale;
            if (srt == cur_rt) host_log("gs: feedback texture (RT samples itself) at TBP=%u\n", tbp);
            GLuint t;
            if (replay_memo && replay_memo->rt < 0 && replay_memo->tex) { t = replay_capture_for(replay_memo->tex); w = replay_memo->w; h = replay_memo->h; ascale = replay_memo->ascale; tex_amax = replay_memo->amax; tex_amin = replay_memo->amin; }
            else {
                t = tex_get(tex0, st->texa, &w, &h, &ascale, &tex_amax, &tex_amin);
                if (record_memo && record_memo->rt < 0) { record_memo->tex = t; record_memo->w = w; record_memo->h = h; record_memo->ascale = ascale; record_memo->amax = tex_amax; record_memo->amin = tex_amin; }
            }
            {
                GLuint b = hdpack_bind(t, &ascale);   /* a replacement keeps the texture's UV space */
                if (b == t && ascale == 255.0f) amap = amap_find(t);
                if (b != t || ascale != 255.0f) { tex_amax = (int)ceilf(ascale); tex_amin = 0; }   /* (the shader's texel alpha is at most ascale; the
                                                                                          replacement's smallest is not known) */
                glBindTexture(GL_TEXTURE_2D, b);
            }
            /* The game's opaque 3D is drawn with "alpha > 0", which no texel of most of its textures fails: the program
               without the alpha test, so without discard, then - the same pixels, but the GPU can test and write depth
               before shading (hidden pixels cost nothing; a tiled GPU's hidden surface removal stays on) */
            if ((pv & V_ATEST) && tex_amin > 0 && !two_pass(test) && !ab_off(512) && all_pass(st, tex_amin)) pv &= ~V_ATEST;
            prog_use(pv | (scene_smooth ? V_SMOOTH : 0), st, premul, tme);
            uni4f(pcur->texofs, 1.0f / (float)w, 1.0f / (float)h, 0.0f, 0.0f);
            uni1f(pcur->tex_alpha_scale, ascale);
            uni4f(pcur->rt16, 0, 0, 0, 0);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (wms == 0 && !srt) ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (wmt == 0 && !srt) ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        uni1i(pcur->tex, 0);
        uni2f(pcur->texsize, (float)tw, (float)th);
        uni1i(pcur->tfx, (int)((tex0 >> 35) & 3));
        uni1i(pcur->tcc, (int)((tex0 >> 34) & 1));
        uni1i(pcur->fst, (int)((st->prim >> 8) & 1));
        uni4i(pcur->clamp_mode, wms, wmt, 0, 0);
        uni4f(pcur->clamp_vals, (float)((st->ctx.clamp >> 4) & 0x3FF), (float)((st->ctx.clamp >> 14) & 0x3FF),
                    (float)((st->ctx.clamp >> 24) & 0x3FF), (float)((st->ctx.clamp >> 34) & 0x3FF));
    }
    uni1i(pcur->fge, (int)((st->prim >> 5) & 1));
    {
        float fr = (float)(st->fogcol & 0xFF), fg = (float)((st->fogcol >> 8) & 0xFF), fb = (float)((st->fogcol >> 16) & 0xFF);
        uni4f(pcur->fogcol, fr, fg, fb, 0.0f);
    }
    uni1i(pcur->ate, (int)(test & 1));
    uni1i(pcur->atst, (int)((test >> 1) & 7));
    uni1f(pcur->aref, (float)((test >> 4) & 0xFF));

    if (fast_clear(st, tme)) { vcount = 0; nsruns = 0; npgrp = 0; return; }   /* (it keeps the zero rows' count itself) */
    rt_settle(cur_rt);
    rt_settle_from(cur_rt->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, cur_rt->fbo);   /* (as set above, after those copies; not passed on otherwise: gl_loader) */
    glEnable(GL_SCISSOR_TEST);
    if (draw_y1 > cur_rt->zrow) cur_rt->zrow = draw_y1;   /* rows the draw may write are no longer known to be 0 */
    if ((!((st->ctx.zbuf >> 32) & 1) || (two_pass(test) && ((test >> 12) & 3) == 2)) && draw_y1 > dz[dz_cur].zrow)
        dz[dz_cur].zrow = draw_y1;   /* (with ZMSK only an alpha-fail pass ZB_ONLY writes depth) */
    had_runs = nsruns != 0;
    if (nsruns && !ring_direct()) {   /* a replay's batch of static and uploaded parts: the static vertices copied in, so it is one draw instead
                       of a draw and two vertex array switches per part; a batch of static parts only stays drawn from svbo
                       (third person in the spider room, an in-between image: vertex array switches ~380 -> ~6, GL draws
                       while the camera moves ~647 -> ~598) */
        int n = 0;
        for (int r = 0; r < nsruns; r++) n += sruns[r].count;
        if (n < vcount) {
            for (int r = 0; r < nsruns; r++) memcpy(&vbuf[sruns[r].start], &ncache[sruns[r].first], (size_t)sruns[r].count * sizeof(GlVertex));
            nsruns = 0;
        }
    }
    glBindBuffer(GL_ARRAY_BUFFER, vbo);   /* (the vertex array: draw_batch, per part; consecutive static batches keep svao) */
    {
        static int vbo_next;
        if (es_ring) {   /* OpenGL ES, the mapped ring (es_ring_take): the whole batch, the native strips straight from
                            ncache (ring_direct) */
            GlVertex* o = es_ring + (vbo_first = es_ring_take(vcount));
            if (!nsruns || !ring_direct()) memcpy(o, vbuf, (size_t)vcount * sizeof(GlVertex));
            else for (int r = 0, at = 0; r <= nsruns; r++) {
                int end = r < nsruns ? sruns[r].start : vcount;
                if (end > at) memcpy(o + at, vbuf + at, (size_t)(end - at) * sizeof(GlVertex));
                if (r < nsruns) { memcpy(o + end, &ncache[sruns[r].first], (size_t)sruns[r].count * sizeof(GlVertex)); at = end + sruns[r].count; }
            }
        } else if (g_gles && !APPLE_GL) {   /* OpenGL ES without GL_EXT_buffer_storage: the batch in a fresh store (glBufferData with the data: the driver renames the buffer
                           instead of waiting; mapping or glBufferSubData cost ~0.75 ms a batch on an Adreno 710). The gaps of
                           the static runs are uploaded too: their vertices are drawn from svbo, the bytes are unused */
            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vcount * (GLsizeiptr)sizeof(GlVertex), vbuf, GL_STREAM_DRAW);
            vbo_first = 0;
        } else {
        if (vbo_next + vcount > VBO_VERTS) {
            glBufferData(GL_ARRAY_BUFFER, VBO_VERTS * sizeof(GlVertex), NULL, GL_STREAM_DRAW);   /* orphan */
            vbo_next = 0;
        }
        vbo_first = vbo_next;
        if (!nsruns) vbo_put(vbo_first, vbuf, vcount);
        else for (int r = 0, at = 0; r <= nsruns; r++) {   /* the parts between the static runs */
            int end = r < nsruns ? sruns[r].start : vcount;
            if (end > at) vbo_put(vbo_first + at, vbuf + at, end - at);
            if (r < nsruns) at = sruns[r].start + sruns[r].count;
        }
        vbo_next += vcount;
        }
    }
    afail = (test >> 12) & 3;
    gp_mark(vbuf[0].w != 1.0f || had_runs ? (((st->prim >> 6) & 1) ? GP_3D_BLEND : GP_3D_OPAQUE) :
            from_rt ? GP_GS_RTREAD : tme ? GP_GS_TEX : GP_GS_FLAT);
    int one = 0;
    if (two_pass(test) && afail == 1 && (!had_runs || (!gs_replaying && ring_direct())) && !ab_off(64)) {
        /* FB_ONLY: a failing pixel writes the colour a passing one does, only not its depth. Where the depth test cannot
           depend on the batch's own depth writes (none: ZMSK; or one depth for all its vertices under GEQUAL or ALWAYS:
           each pixel passes as against the depth before the batch), the colour is one pass without the alpha test
           and the depth a second, alpha-tested, colour off: the same pixels in two draws instead of two a group (the
           game's font: a group a letter) */
        int zte = (test >> 16) & 1, ztst = (test >> 17) & 3;
        one = !dmask || !zte || ztst == 1 || ztst == 2;
        for (int k = 0, r = 0, r0 = 0; one && dmask && k < vcount; k++) one = batch_vertex(k, &r)->w == 1.0f && batch_vertex(k, &r)->z == batch_vertex(0, &r0)->z;
    }
    if (one) {
        uni1i(pcur->ate, 0);
        glDepthMask(GL_FALSE);
        draw_batch(0, 0, vcount);
        if (dmask) {
            uni1i(pcur->ate, 1);
            glDepthMask(GL_TRUE);
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            draw_batch(0, 0, vcount);
        }
    } else if (two_pass(test) && all_fail(st, tme, from_rt ? 255 : tex_amax)) {
        /* no fragment passes the alpha test: the first pass draws nothing, so the groups' second passes are one draw (the same
           primitives in the same order; third person in the spider room, its translucent strips: ~70 -> ~27 GL draws an image) */
        glDepthMask(GL_FALSE);
        if (afail == 2) glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        if (afail == 3) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        if (afail == 2) glDepthMask(GL_TRUE);
        draw_batch(1, 0, vcount);
    } else if (two_pass(test)) {
        uint32_t d0 = cs.draws;
        /* alpha-test fail still writes some buffers: second pass for failing pixels, group by group. Consecutive groups
           share their two draws where no group's fail pass comes after a later group's pass on the same pixel: the earlier
           group has no failing fragment (group_passes: the texels it reaches pass) or the two cannot meet (screen boxes
           apart). Each pixel still sees the groups' passes in their order, the same picture (an imported model's
           see-through strips: a group each, ~1000 a frame; the pipe corridor's pipes, ~330 groups of an atlas whose
           few clear texels four of them reach: ~500 -> ~10 draws). A run whose groups all pass has no fail pass. */
        int pass_on = !ab_off(256), merge = batch_mode == GL_TRIANGLES && !ab_off(128);
        int amin = from_rt ? 0 : tex_amin;
        for (int g = 0, v0 = 0, v1; g <= npgrp; v0 = v1) {
            GroupBox box[GROUP_MERGE], b;   /* the run's groups that may fail */
            int nb = 0, fails, more = 1;
            v1 = g < npgrp ? pgrp[g] : vcount;
            g++;
            if (v1 <= v0) continue;
            fails = !(pass_on && group_passes(st, tme, amin, from_rt ? NULL : amap, v0, v1));
            if (fails) more = merge && group_box(v0, v1, &box[nb++]);
            for (; more && g <= npgrp; g++) {
                int e = g < npgrp ? pgrp[g] : vcount, k, f, have = 0;
                if (e <= v1) continue;
                if (nb) {
                    if (!merge || !group_box(v1, e, &b)) break;
                    have = 1;
                    for (k = 0; k < nb && boxes_apart(&box[k], &b); k++) {}
                    if (k < nb) break;
                }
                f = !(pass_on && group_passes(st, tme, amin, from_rt ? NULL : amap, v1, e));
                if (f) {
                    if (nb == GROUP_MERGE || !merge || (!have && !group_box(v1, e, &b))) break;
                    box[nb++] = b;
                }
                fails += f;
                v1 = e;
            }
            if (v0) { glDepthMask(dmask); glColorMask(cmask[0], cmask[1], cmask[2], cmask[3]); }
            draw_batch(0, v0, v1);
            if (!fails) continue;
            glDepthMask(GL_FALSE);
            if (afail == 2) glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            if (afail == 3) glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
            if (afail == 2) glDepthMask(GL_TRUE);
            draw_batch(1, v0, v1);
        }
        if (census_on > 0 && !gs_replaying) { cs.tp_batches++; cs.tp_draws += cs.draws - d0; }
    } else {
        draw_batch(0, 0, vcount);
    }
    vcount = 0;
    nsruns = 0;
    npgrp = 0;
}

/* ---------------- primitive intake ---------------- */
/* 0..255 -> 0..1 (the same division as before, looked up) */
static float u8f[256];
static const float* u8_unit(void)
{
    if (u8f[255] == 0.0f) for (int i = 0; i < 256; i++) u8f[i] = i / 255.0f;
    return u8f;
}


static void push(const GsVertex* v, const GsVertex* attr, float s, float t)
{
    GlVertex* o = &vbuf[vcount++];
    o->x = v->x; o->y = v->y; o->z = attr->z; o->w = 1.0f;
    o->clip[0] = o->clip[1] = 1.0f;
    o->s = s; o->t = t; o->q = attr->q;
    const float* u = u8_unit();
    o->r = u[attr->r]; o->g = u[attr->g]; o->b = u[attr->b]; o->a = u[attr->a];
    o->fog = attr->f;
}

static void push_vertex(const GsVertex* v, int fst)
{
    if (fst) push(v, v, v->u, v->v);
    else push(v, v, v->s, v->t);
}

/* gl_triangles: the batch is set up for native triangles of these PRIM bits, and no
   register, texture epoch or other batch changed since (a later batch_for would compare equal) */
static struct { int valid; uint32_t serial, epoch; unsigned int prim; } batch_native;

/* the batch for a primitive: flushed and started anew when the state differs */
static void batch_for(int type, const GsVertex* v, int count, const GsContext* c, uint64_t prim)
{
    DrawState st;
    batch_native.valid = 0;
    stat_prims++;
    GLenum mode = (type == 0) ? GL_POINTS : (type == 1) ? GL_LINES : GL_TRIANGLES;
    memset(&st, 0, sizeof(st));
    st.prim = prim & 0x7F8; st.ctx = *c; st.texa = gs.texa; st.fogcol = gs.fogcol; st.pabe = gs.pabe; st.colclamp = gs.colclamp;
    if (!(st.prim & (1 << 4))) { st.ctx.tex0 = 0; st.ctx.tex1 = 0; st.ctx.clamp = 0; }
    st.epoch = gs_tex_epoch;
    if (!batch_valid || memcmp(&st, &batch_state, sizeof(st)) != 0 || mode != batch_mode || vcount + 6 > MAX_VERTS) {
        if (census_on > 0 && batch_valid) {   /* RECVX_BATCH_CENSUS: the first difference */
            const DrawState* b = &batch_state;
            uint64_t dt = st.ctx.tex0 ^ b->ctx.tex0;
            GsContext x = st.ctx, y = b->ctx;
            x.tex0 = y.tex0 = 0; x.xyoffset = y.xyoffset = 0;
            gs_why = vcount + 6 > MAX_VERTS ? GS_WHY_FULL : mode != batch_mode ? GS_WHY_PTYPE : dt & 0x3FFFFFFFFull ? GS_WHY_TEX :
                     dt & (7ull << 34) ? GS_WHY_TFX : dt ? GS_WHY_TCLUT : st.prim != b->prim ? GS_WHY_PRIM :
                     memcmp(&x, &y, sizeof(x)) ? GS_WHY_CTX : st.ctx.xyoffset != b->ctx.xyoffset ? GS_WHY_XYOFS :
                     st.epoch != b->epoch ? GS_WHY_EPOCH : GS_WHY_GLOBAL;
        }
        gs_flush();
        batch_state = st; batch_valid = 1; batch_mode = mode;
        batch_sprite_first = type == 6 && !(st.ctx.test & 1) && !(st.ctx.frame >> 32);
        batch_full_cover = type == 6 && !((prim >> 6) & 1) && !(st.ctx.test & 1) && !(st.ctx.frame >> 32) &&
                           gs_minf(v[0].x, v[1].x) <= 0.0f && gs_minf(v[0].y, v[1].y) <= 0.0f &&
                           gs_maxf(v[0].x, v[1].x) >= (float)(((st.ctx.frame >> 16) & 0x3F) * 64) && gs_maxf(v[0].y, v[1].y) >= 448.0f;
    } else {
        batch_full_cover = 0;
    }
}

void gs_draw_primitive(int type, const GsVertex* v, int count, const GsContext* c, uint64_t prim)
{
    int fst = (prim >> 8) & 1;
    gt_cnt[type == 6 ? 1 : 2]++;
    batch_for(type, v, count, c, prim);
    if (type == 6) { /* sprite: two corners, attributes from the 2nd vertex */
        const GsVertex *a = &v[0], *b = &v[1];
        GsVertex q[4] = { *a, *b, *a, *b };
        if (g_margin_x) {
            /* full-width fills (clear, fade) and full-width copies of a render target (frame
               blend, screen effects) cover the widened view; other 2D stays 4:3 */
            float w = (float)(((c->frame >> 16) & 0x3F) * 64), ox, oy;
            int is16, lo_i = a->x <= b->x ? 0 : 1;
            GsVertex* lo = &q[lo_i];
            GsVertex* hi = &q[1 - lo_i];
            int tex = (prim >> 4) & 1;
            if (lo->x <= 0.0f && hi->x >= w &&
                (!tex || (fst && rt_for_texture(c->tex0 & 0x3FFF, (c->tex0 >> 20) & 0x3F, &ox, &oy, &is16)))) {
                if (tex) {
                    float du = (hi->u - lo->u) / (hi->x - lo->x) * g_margin_x;
                    lo->u -= du; hi->u += du;
                }
                lo->x -= g_margin_x; hi->x += g_margin_x;
                q[2].x = q[0].x; q[3].x = q[1].x; q[2].u = q[0].u; q[3].u = q[1].u;
            }
        }
        float sa = fst ? q[0].u : a->s, ta = fst ? a->v : a->t, sb = fst ? q[1].u : b->s, tb = fst ? b->v : b->t;
        q[1].y = a->y; q[2].y = b->y; q[2].x = q[0].x; q[1].x = q[3].x;
        push(&q[0], b, sa, ta); push(&q[1], b, sb, ta); push(&q[2], b, sa, tb);
        push(&q[1], b, sb, ta); push(&q[3], b, sb, tb); push(&q[2], b, sa, tb);
        if (!fst) for (int i = 6; i > 0; i--) vbuf[vcount - i].q = b->q;
        return;
    }
    if (type == 3) {
        int iip = (prim >> 3) & 1;
        for (int i = 0; i < 3; i++) {
            push_vertex(&v[i], fst);
            if (!iip) { /* flat: color of the last vertex */
                GlVertex* o = &vbuf[vcount - 1];
                const float* u = u8_unit();
                o->r = u[v[2].r]; o->g = u[v[2].g]; o->b = u[v[2].b]; o->a = u[v[2].a];
            }
        }
        return;
    }
    for (int i = 0; i < (type == 0 ? 1 : 2); i++) push_vertex(&v[i], fst);
}

/* native 3D triangles (gs/native.h) -> GL vertices, with the current GS context of PRIM.CTXT */
static void native_to_gl(unsigned int prim, const NativeVertex* v, int n, GlVertex* o)
{
    const GsContext* c = &gs.ctx[(prim >> 9) & 1];
    const float* u = u8_unit();
    float ofx = (float)(c->xyoffset & 0xFFFF) / 16.0f, ofy = (float)((c->xyoffset >> 32) & 0xFFFF) / 16.0f;
    int flat = !((prim >> 3) & 1);
    for (int i = 0; i < n; i += 3)
        for (int k = 0; k < 3; k++, o++) {
            const NativeVertex* p = &v[i + (flat ? 2 : k)];   /* flat shading: colour of the last vertex */
            const NativeVertex* q = &v[i + k];
            o->x = q->x - ofx * q->w; o->y = q->y - ofy * q->w; o->z = q->z; o->w = q->w;
            o->s = q->s; o->t = q->t; o->q = 1.0f;
            o->r = u[p->r]; o->g = u[p->g]; o->b = u[p->b]; o->a = u[p->a];
            o->fog = (float)((int32_t)q->fog & 0xFF);   /* XYZF2 F: FTOI4, low 8 bits */
            o->clip[0] = q->near_d; o->clip[1] = q->far_d;
        }
}

/* The whole strip lies on one side of the drawn area (the scissor, the hor+ margins and two pixels around it): nothing of
   it can show. The bounds are planes through the camera, so this holds with vertices behind it too. */
int gs_native_offscreen(unsigned int prim, const NativeVertex* v, int n)
{
    const GsContext* c = &gs.ctx[(prim >> 9) & 1];
    float ofx = (float)(c->xyoffset & 0xFFFF) / 16.0f, ofy = (float)((c->xyoffset >> 32) & 0xFFFF) / 16.0f, m = (float)(g_margin_x > 0 ? g_margin_x : 0) + 2.0f;
    float x0 = ofx + (float)(c->scissor & 0x7FF) - m, x1 = ofx + (float)((c->scissor >> 16) & 0x7FF) + 1.0f + m;
    float y0 = ofy + (float)((c->scissor >> 32) & 0x7FF) - 2.0f, y1 = ofy + (float)((c->scissor >> 48) & 0x7FF) + 3.0f;
    int out = 15;
    if (ab_off(4096)) return 0;
    for (int k = 0; k < n && out; k++)
        out &= (v[k].x < x0 * v[k].w) | (v[k].x > x1 * v[k].w) << 1 | (v[k].y < y0 * v[k].w) << 2 | (v[k].y > y1 * v[k].w) << 3;
    return out != 0;
}

/* GL triangles into the batch: the state is set up once (as for a GS triangle; a flush when
   the batch is full), then the vertices go straight in */
static void gl_triangles(unsigned int prim, const GlVertex* g, int n, int sfirst)
{
    const GsContext* c = &gs.ctx[(prim >> 9) & 1];
    static const GsVertex none[3];   /* (batch_for reads vertices of sprites only) */
    for (int i = 0; i < n;) {
        int k;
        if (i == 0 && batch_native.valid && batch_native.serial == gs_reg_serial && batch_native.epoch == gs_tex_epoch &&
            batch_native.prim == (prim & 0x7F8) && vcount + 6 <= MAX_VERTS) {
            stat_prims++; batch_full_cover = 0;   /* what batch_for does for a primitive of the same state */
        } else {
            batch_for(3, none, 3, c, (uint64_t)(prim & 0x7F8) | 3);
            batch_native.valid = 1; batch_native.serial = gs_reg_serial; batch_native.epoch = gs_tex_epoch; batch_native.prim = prim & 0x7F8;
        }
        k = (MAX_VERTS - vcount) / 3 * 3;
        if (k > n - i) k = n - i;
        if (sfirst < 0) memcpy(&vbuf[vcount], &g[i], (size_t)k * sizeof(GlVertex));
        else if (nsruns && sruns[nsruns - 1].start + sruns[nsruns - 1].count == vcount &&
                 sruns[nsruns - 1].first + sruns[nsruns - 1].count == sfirst + i) sruns[nsruns - 1].count += k;   /* continues the run */
        else {
            GROW_TO(sruns, (size_t)nsruns + 1, csruns);
            sruns[nsruns++] = (StaticRun){ vcount, k, sfirst + i };
        }
        vcount += k;
        i += k;
    }
    gt_cnt[3] += (uint32_t)n / 3;
}

/* The GL vertices of each native strip as the executed frame drew them, by event: a replay
   draws a strip it does not blend from here instead of clipping and converting it again. */
static GlVertex* ncache; static size_t nncache, cncache;
static int ncache_on_gpu;   /* uploaded to svbo (gs_native_cache_upload) */
/* OpenGL ES with the mapped ring: the native strips of the executed frame and a replay's unblended ones are static runs of
   the batch that gs_flush copies from ncache into the ring: not through vbuf first, and no second buffer (a
   glBufferData a frame, and its driver work) for the replays. RECVX_AB_OFF=131072: through vbuf, and svbo */
static int ring_direct(void) { return es_ring && !ab_off(131072); }
static uint32_t (*ncache_at)[2]; static size_t cncache_at;   /* per event: first vertex, count (UINT32_MAX: none) */
void gs_native_cache_begin(size_t nev)
{
    nncache = 0;
    ncache_on_gpu = 0;
    GROW_TO(ncache_at, nev, cncache_at);
    memset(ncache_at, 0xFF, nev * sizeof(*ncache_at));
}

/* draw n triangle vertices; ev >= 0: the executed frame's strip of that event (kept) */
void gs_draw_native(unsigned int prim, const NativeVertex* v, int n, long ev)
{
    static GlVertex tmp[NATIVE_DRAW_MAX];
    GlVertex* o = tmp;
    _Static_assert(sizeof(tmp) / sizeof(tmp[0]) >= NATIVE_DRAW_MAX, "stream.c native_draw hands over up to NATIVE_DRAW_MAX vertices");
    if (ev >= 0) {
        GROW_TO(ncache, nncache + (size_t)n, cncache);
        o = ncache + nncache;
        ncache_at[ev][0] = (uint32_t)nncache; ncache_at[ev][1] = (uint32_t)n;
        nncache += (size_t)n;
    }
    native_to_gl(prim, v, n, o);
    gl_triangles(prim, o, n, ev >= 0 && ring_direct() ? (int)(o - ncache) : -1);
}

/* replay: draw the executed frame's strip of event ev again; 0 if it was not kept */
int gs_draw_native_cached(unsigned int prim, size_t ev)
{
    if (ev >= cncache_at || ncache_at[ev][0] == UINT32_MAX) return 0;
    if (ncache_at[ev][1]) gl_triangles(prim, ncache + ncache_at[ev][0], (int)ncache_at[ev][1], ncache_on_gpu || ring_direct() ? (int)ncache_at[ev][0] : -1);
    return 1;
}

/* executed frame done, replays follow: its native strips to the GPU once */
static void gs_native_cache_upload(void)
{
    if (!nncache || ncache_on_gpu || ring_direct()) return;
    glBindBuffer(GL_ARRAY_BUFFER, svbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(nncache * sizeof(GlVertex)), ncache, GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    ncache_on_gpu = 1;
}

/* ---------------- presentation ---------------- */

/* where the 640x480 display area goes in a ww x wh window: 4:3 pillarboxed, stretched, or
   the whole widened target (dw = 640 + margins wide) for hor+ */
static void display_rect(int ww, int wh, int* vx, int* vy, int* vw, int* vh, float* dw)
{
    float ux, uy, uk;
    *dw = 640.0f;
    *vw = (int)(wh * 4.0f / 3.0f); *vh = wh;
    if (*vw > ww) { *vw = ww; *vh = (int)(ww * 3.0f / 4.0f); }
    if (g_config.aspect == ASPECT_STRETCH) { *vw = ww; *vh = wh; }
    if (g_margin_x) {   /* hor+: the whole widened render target, same pixel aspect as 4:3 */
        float a = (4.0f / 3.0f) * gs_hor_scale();
        *dw = 640.0f + 2.0f * g_margin_x;
        *vw = (int)(wh * a + 0.5f); *vh = wh;
        if (*vw > ww) { *vw = ww; *vh = (int)(ww / a + 0.5f); }
    }
    *vx = (ww - *vw) / 2; *vy = wh - *vh - (wh - *vh) / 2;   /* (from the top; an odd line is above) */
    if (touch_upright(ww, wh, &ux, &uy, &uk)) {   /* 4:3 at the top, the touch deck below it (touch.h) */
        *dw = 640.0f;
        *vx = (int)ux; *vy = (int)uy; *vw = (int)(640 * uk); *vh = (int)(480 * uk);
    }
}

/* window pixel (from the top left) -> the game's 2D screen space (0..640 x 0..480, hor+
   margins outside 0..640); main thread */
void gs_window_to_screen(float px, float py, float* x, float* y)
{
    int ww, wh, vx, vy, vw, vh;
    float dw;
    SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
    display_rect(ww, wh, &vx, &vy, &vw, &vh, &dw);
    *x = vw > 0 ? (px - vx) * dw / vw - (dw - 640.0f) / 2 : 0;
    *y = vh > 0 ? (py - vy) * 480.0f / vh : 0;
}

/* the 640x480 display area of a render-target texture to the window */
static void draw_display(GLuint tex, int rt_vw, int rt_vh, int dith)
{
    int ww, wh;
    SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
    gp_mark(GP_PRESENT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    clip_distances(0);   /* also for the overlay drawn after it */
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, ww, wh);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (tex) {
        float dw, dh = 480.0f;
        int vx, vy, vw, vh;
        display_rect(ww, wh, &vx, &vy, &vw, &vh, &dw);
        glViewport(vx, wh - vy - vh, vw, vh);   /* (GL counts from the bottom) */
        dith = !!dith;
        glUseProgram(present_progs[dith]);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        /* a replay target may have been sampled by a draw with TEX1's NEAREST filter */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glUniform1i(up_tex[dith], 0);
        {
            float b, k, ig;
            int on = picture(&b, &k, &ig);
            glUniform4f(up_pic[dith], b, k, ig, on ? 1.0f : 0.0f);
        }
        {
            float x0 = g_margin_x && dw > 640.0f ? 0.0f : (float)g_margin_x;
            float rx = dw * g_scale / vw, ry = dh * g_scale / vh;   /* texels per window pixel */
            /* up to 1.5 texels (2x on 720 lines: 1.33) one bilinear tap, which reads two texels across and down: 2 x 2 taps cost
               three times as much, and the pictures differ by 0.05 levels on average. RECVX_AB_OFF=16384: taps above 1.0 */
            float one = ab_off(16384) ? 1.0f : 1.5f;
            int nx = rx > one ? (int)ceilf(rx) : 1, ny = ry > one ? (int)ceilf(ry) : 1;
            nx = nx > 8 ? 8 : nx; ny = ny > 8 ? 8 : ny;
            glUniform4f(up_rect[dith], x0 / rt_vw, 0.0f, (x0 + dw) / rt_vw, dh / rt_vh);
            glUniform4f(up_ss[dith], (float)nx, (float)ny, dw / rt_vw / vw / nx, dh / rt_vh / vh / ny);
        }
        glBindVertexArray(present_vao);
        glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
    }
}

static void save_window(const char* dir, const char* kind)
{
    int ww, wh;
    SDL_Surface* sf;
    char path[1024];
    SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
    sf = SDL_CreateSurface(ww, wh, SDL_PIXELFORMAT_ABGR8888);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, ww, wh, GL_RGBA, GL_UNSIGNED_BYTE, sf->pixels);
    SDL_FlipSurface(sf, SDL_FLIP_VERTICAL);
    SDL_snprintf(path, sizeof(path), "%s/%s_%05llu.bmp", dir, kind, (unsigned long long)frame_no);
    SDL_SaveBMP(sf, path);
    SDL_DestroySurface(sf);
}

static int every = 30, from;   /* RECVX_DUMP_EVERY, RECVX_DUMP_FROM (dump_frame) */
static const char* dump_dir;
/* debugging aid: RECVX_DUMP_FRAMES=<dir> saves every 30th presented frame
   (RECVX_DUMP_EVERY=n: every n-th, the in-between and window images too; render targets and
   statistics stay at every 30th; RECVX_DUMP_FROM=n: none before frame n - each dump stalls the GPU) */
static int dump_on(void)
{
    static int checked;
    if (!checked++) {
        const char* e = SDL_getenv("RECVX_DUMP_EVERY");
        dump_dir = SDL_getenv("RECVX_DUMP_FRAMES");
        if (e && SDL_atoi(e) > 0) every = SDL_atoi(e);
        if (SDL_getenv("RECVX_DUMP_FROM")) from = SDL_atoi(SDL_getenv("RECVX_DUMP_FROM"));
    }
    return dump_dir != NULL;
}
static void dump_frame(int interp)
{
    if (!dump_on() || frame_no < (uint64_t)from) return;
    if (frame_no % every == 0 && interp) {   /* the in-between image of a dumped frame */
        save_window(dump_dir, "interp");
    } else if (frame_no % 30 == 0) {
        static uint64_t last_ns;
        uint64_t now = SDL_GetTicksNS();
        unsigned live = 0;
        for (int i = 0; i < MAX_TEX; i++) live += texcache[i].used != 0;   /* (the decoded textures held: a leak shows as growth) */
        host_log("frame %llu: %u prims, %u flushes, %u rt reloads, %u decodes (%u kpx/30f), %.2f ms/frame avg, %u + %d cached GL textures\n", (unsigned long long)frame_no,
                 stat_prims, stat_flushes, stat_reloads, stat_decodes, stat_decode_px / 1000, last_ns ? (now - last_ns) / 30.0 / 1e6 : 0.0, live, ntex_count());
        last_ns = now; stat_reloads = 0; stat_decodes = 0; stat_decode_px = 0;
        for (int r = 0; r < MAX_RT; r++) if (rts[r].used) {
            SDL_Surface* rs = SDL_CreateSurface(rts[r].pw, rts[r].ph, SDL_PIXELFORMAT_ABGR8888);
            char rp[1024];
            glBindFramebuffer(GL_READ_FRAMEBUFFER, rt_src(&rts[r]));
            read_rgba8(0, 0, rts[r].pw, rts[r].ph, rs->pixels);
            SDL_snprintf(rp, sizeof(rp), "%s/rt%u_%05llu.bmp", dump_dir, rts[r].fbp, (unsigned long long)frame_no);
            SDL_SaveBMP(rs, rp);
            SDL_DestroySurface(rs);
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        save_window(dump_dir, "frame");
    } else if (frame_no % every == 0 && !interp) {
        save_window(dump_dir, "frame");
    }
}

/* ---------------- frame interpolation: render-target snapshot ---------------- */

static int final_vw, final_vh;

static void blit_color(GLuint src_fbo, GLuint dst_fbo, int w, int h)
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, src_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst_fbo);
    es_discard_color();   /* (w x h: the whole target, every caller) */
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
}

static void ensure_target(GLuint* tex, GLuint* fbo, int* cw, int* ch, int w, int h)
{
    if (*tex && *cw == w && *ch == h) return;
    if (!*tex) { glGenTextures(1, tex); glGenFramebuffers(1, fbo); }
    glBindTexture(GL_TEXTURE_2D, *tex);
    glTexImage2D(GL_TEXTURE_2D, 0, RT_FORMAT, w, h, 0, GL_RGBA, RT_TYPE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);   /* (it may have been a render target: a depth of the old size would cut the draws) */
    fb_forget();
    *cw = w; *ch = h;
}

/* the targets' state after the executed frame (replays draw into shadow[], gs_replay_begin) */
static int rt_snapshot(void)
{
    gs_why = GS_WHY_END;
    gs_flush();
    for (int i = 0; i < MAX_RT; i++) {
        rts_snap[i] = rts[i];
        if (rts[i].used && (shadow[i].pw != rts[i].pw || shadow[i].ph != rts[i].ph || !shadow[i].tex)) shadow_ensure(i);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return 1;
}

/* after a replay: the executed frame's targets back; the replay's become the shadows again */
static void rt_restore(void)
{
    for (int i = 0; i < MAX_RT; i++) {
        RenderTarget* r = &rts[i];
        const RenderTarget* sn = &rts_snap[i];
        if (!sn->used) {   /* created during the replay: lost (recreated from GS memory when next used) */
            if (r->used) { glDeleteTextures(1, &r->tex); glDeleteFramebuffers(1, &r->fbo); fb_forget(); memset(r, 0, sizeof(*r)); }
            continue;
        }
        /* the slot's textures now (the replay's, or another target's if the replay evicted it) */
        if (r->used && r->pw == sn->pw && r->ph == sn->ph) { shadow[i] = (Shadow){ r->tex, r->fbo, r->pw, r->ph }; }
        else {
            if (r->used) { glDeleteTextures(1, &r->tex); glDeleteFramebuffers(1, &r->fbo); fb_forget(); }
            memset(&shadow[i], 0, sizeof(shadow[i]));
        }
        *r = *sn;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* StoreImage: rendered pixels exist only in OpenGL; copy the region of the render target
   covering GS address bp back into GS memory (sampled at native resolution) */
void gs_rt_to_mem(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    RenderTarget* rt = NULL;
    float* px;
    int sx, sy, sw, sh;
    if (w == 0 || h == 0 || (psm != PSMCT32 && psm != PSMCT24 && !psm_is16(psm))) return;
    for (int i = 0; i < MAX_RT; i++)
        if (rts[i].used && rts[i].fbp * 32 == bp && rts[i].fbw == (bw ? bw : 1)) { rt = &rts[i]; break; }   /* bp: 256-byte blocks */
    if (!rt) return;
    gs_why = GS_WHY_READ;
    gs_flush();
    rt_touch(rt);
    sx = (int)((x + g_margin_x) * g_scale); sy = (int)(y * g_scale);
    sw = (int)(w * g_scale); sh = (int)(h * g_scale);
    if (sx + sw > rt->pw) sw = rt->pw - sx;
    if (sy + sh > rt->ph) sh = rt->ph - sy;
    if (sw <= 0 || sh <= 0) return;
    rt_settle(rt);
    px = malloc((size_t)sw * sh * 16);   /* up to 335 MB at scale 8 */
    if (!px) { host_log("gs: no memory to read back %dx%d pixels (StoreImage)\n", sw, sh); return; }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, rt->fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    if (rt8) {   /* (ES: an RGBA8 target only as bytes) into the buffer's end, widened from the front */
        const uint8_t* b = (const uint8_t*)px + (size_t)sw * sh * 12;
        glReadPixels(sx, sy, sw, sh, GL_RGBA, GL_UNSIGNED_BYTE, (void*)b);
        for (size_t i = 0; i < (size_t)sw * sh * 4; i++) px[i] = b[i] / 255.0f;
    } else
        glReadPixels(sx, sy, sw, sh, GL_RGBA, GL_FLOAT, px);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    for (uint32_t j = 0; j < h; j++)
        for (uint32_t i = 0; i < w; i++) {
            int qx = (int)((i + 0.5f) * g_scale), qy = (int)((j + 0.5f) * g_scale);
            const float* c;
            uint32_t r, g, b, a;
            if (qx >= sw || qy >= sh) continue;
            c = &px[((size_t)qy * sw + qx) * 4];
#define CL(v, m) (uint32_t)((v) <= 0 ? 0 : (v) * (m) >= 255.0f ? 255 : (v) * (m) + 0.5f)
            r = CL(c[0], 255.0f); g = CL(c[1], 255.0f); b = CL(c[2], 255.0f); a = CL(c[3], 128.0f);
#undef CL
            if (psm_is16(psm)) gs_write_pixel((int)psm, bp, bw, x + i, y + j, (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10) | (a >= 128 ? 0x8000 : 0));
            else gs_write_pixel((int)psm, bp, bw, x + i, y + j, r | (g << 8) | (b << 16) | (a << 24));
        }
    free(px);
    for (uint32_t p = rt->fbp; p < rt->fbp + rt_page_count(rt) && p < 512; p++) page_dirty[p] = 1;
}

/* StoreRenderTex on the GPU (RECVX_NATIVE_RTEX): GS pixels (0,0)-(w,h) of a render target
   copied at render resolution (margin and scale as in gs_rt_to_mem) into a new texture, 0 if
   there is no such target (transparent black). wide (hor+): GS x w/2 -+ w/2 * gs_hor_scale(),
   the view the game drew with its widened clip volume, into a texture as many times wider
   (the full-screen render texture, drawn back over the widened view) */
static void capture_rt(GLuint* tex, GLuint* fbo, int* cw, int* ch, uint32_t fbp, uint32_t fbw, uint32_t w, uint32_t h, int wide)
{
    RenderTarget* rt = rt_find(fbp, fbw ? fbw : 1);
    float gw = wide && g_margin_x ? w * gs_hor_scale() : (float)w;   /* GS pixels captured across */
    int pw = (int)(gw * g_scale), ph = (int)(h * g_scale);
    gs_why = GS_WHY_READ;
    gs_flush();
    rt_touch(rt);
    gp_mark(GP_CAPTURE);
    ensure_target(tex, fbo, cw, ch, pw, ph);
    glBindFramebuffer(GL_FRAMEBUFFER, *fbo);   /* (ensure_target binds it only when it makes it) */
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    if (rt) {
        int sx = (int)((g_margin_x + (w - gw) / 2) * g_scale), sw = pw < rt->pw - sx ? pw : rt->pw - sx, sh = ph < rt->ph ? ph : rt->ph;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, rt_src(rt));
        glBlitFramebuffer(sx, 0, sx + sw, sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
/* StoreRenderTex's textures are kept for the next ones (a room with a render texture made and
   deleted one of the target's size every frame: at 4x a 16F texture of up to 56 MB, which the
   driver allocated and cleared each time, and a framebuffer). Free again when deleted
   (gs_tex_delete: at the next frame, gs_frame_begin). RECVX_AB bit 16: made and deleted. */
static struct { GLuint tex, fbo; int w, h, state; uint64_t freed; } cpool[8];   /* state: 0 none, 1 handed out, 2 free (since frame_no freed) */
static int cpool_release(GLuint tex)
{
    for (int i = 0; i < 8; i++) if (cpool[i].state == 1 && cpool[i].tex == tex) { cpool[i].state = 2; cpool[i].freed = frame_no; return 1; }
    return 0;
}
/* free textures not taken again for 120 frames (the room left), or all of them (age 0: a new scale
   or margin, none of their sizes comes again) deleted: no peak VRAM kept for the session */
static void cpool_trim(uint64_t age)
{
    for (int i = 0; i < 8; i++)
        if (cpool[i].state == 2 && frame_no - cpool[i].freed >= age) {
            glDeleteTextures(1, &cpool[i].tex); glDeleteFramebuffers(1, &cpool[i].fbo); fb_forget();
            memset(&cpool[i], 0, sizeof(cpool[i]));
        }
}
unsigned int gs_capture_rt(uint32_t fbp, uint32_t fbw, uint32_t w, uint32_t h, int wide)
{
    GLuint tex = 0, fbo = 0;
    int cw = 0, ch = 0, k = -1;
    float gw = wide && g_margin_x ? w * gs_hor_scale() : (float)w;
    int pw = (int)(gw * g_scale), ph = (int)(h * g_scale);   /* (as capture_rt) */
    if (!ab_off(16))
        for (int i = 0; i < 8; i++)   /* a free one of this size, else any free or unused slot */
            if (cpool[i].state != 1 && (k < 0 || (cpool[i].state == 2 && cpool[i].w == pw && cpool[i].h == ph))) k = i;
    if (k >= 0) { tex = cpool[k].tex; fbo = cpool[k].fbo; cw = cpool[k].w; ch = cpool[k].h; }
    capture_rt(&tex, &fbo, &cw, &ch, fbp, fbw, w, h, wide);
    if (k >= 0) { cpool[k] = (typeof(cpool[k])){ tex, fbo, cw, ch, 1, 0 }; return tex; }
    glDeleteFramebuffers(1, &fbo); fb_forget();
    return tex;
}

static int aa_pw;   /* gs_scene_aa's spare texture: its width */
/* the targets' format (rt8): every other texture that is copied to or exchanged with them is made anew at its next use */
static void rt_format_set(int eight)
{
    rt8 = eight;
    aa_pw = img[0].pw = img[1].pw = rcap[0].pw = rcap[1].pw = 0;
    for (int i = 0; i < MAX_RT; i++) shadow[i].pw = 0;
    for (int i = 0; i < MAX_RELOADS; i++) reloads[i].tw = 0;
    for (int i = 0; i < 8; i++) cpool[i].w = 0;   /* (those handed out too: they come back to the pool) */
}

/* an in-between image's StoreRenderTex (rcap) */
void gs_replay_capture(unsigned int exec_tex, uint32_t fbp, uint32_t fbw, uint32_t w, uint32_t h, int wide)
{
    int k = 0;
    while (k < 2 && rcap[k].live && rcap[k].exec != exec_tex) k++;
    if (!exec_tex || k == 2) return;
    capture_rt(&rcap[k].tex, &rcap[k].fbo, &rcap[k].pw, &rcap[k].ph, fbp, fbw, w, h, wide);
    rcap[k].exec = exec_tex; rcap[k].live = 1;
}

/* Dithering (g_config.dithering), at the start of an executed frame or in-between image: a frame
   with a 3D scene (aa_split found one) draws it without the GS's truncation to whole 8-bit levels
   (V_SMOOTH: rgb only; alpha, which tests compare, stays whole) until gs_scene_aa, and the present
   pass dithers that image (DITH). */
void gs_scene_begin(int scene)
{
    gs_why = GS_WHY_SCENE;
    gs_flush();
    scene_smooth = scene && g_config.dithering;
    scene_dith = 0;
}

/* Anti-aliasing (aa.c), where the stream says the frame's 3D is complete (stream.c aa_split):
   the target FBP/FBW filtered into a spare texture, which then becomes the target (the two swap,
   as the replay targets do), so nothing is copied. Executed frames and their replays alike. Then
   Dithering's Deband (aa.c deband_fs) the same way.
   With an Internal Resolution well above the window both run at the window's resolution instead,
   in place (aa.c lo_fs), from AA_WIN_MIN target pixels per window pixel on (1.73 across and down;
   e.g. 3x and 4x on a 720p window, 4x on 1080p): below that the reduction to the window, the filter
   and the write-back cost about as much as the filter at the target's resolution or more
   (Ryzen 9800X3D iGPU, GPU ms per executed frame / in-between image, old -> at window resolution:
   720p 4x (7.1 target pixels per window pixel) SMAA 6.8 / 6.3 -> 2.5 / 2.9, FXAA 3.6 / 4.6 -> 2.2 /
   2.5, Deband 5.2 / 6.2 -> 3.0 / 3.9; 720p 3x (4.0) SMAA 4.0 / 4.9 -> 2.1 / 2.6, Deband 2.9 / 3.6 ->
   2.5 / 3.1; 720p 2x (1.8) SMAA 1.9 / 2.5 -> 1.8 / 1.8, FXAA 1.3 / 1.3 -> 1.4 / 1.5, Deband 1.4 /
   1.4 -> 1.8 / 1.9; 3440x1440 4x (1.8) SMAA 8.6 / 5.6 -> 8.2 / 7.8-9.8). */
#define AA_WIN_MIN 3.0f
void gs_scene_aa(uint32_t fbp, uint32_t fbw)
{
    static GLuint tex, fbo;
    static int ph;
    static unsigned gen;
    if (gen != gl_gen) { tex = fbo = 0; aa_pw = ph = 0; gen = gl_gen; }   /* (a lost context) */
    extern void aa_apply(int mode, unsigned int src, unsigned int dst_fbo, int w, int h, float scale, const float* win);
    RenderTarget* rt;
    float win[8], wscale = 0;
    gs_why = GS_WHY_SCENE;
    gs_flush();
    scene_dith = scene_smooth;   /* the 2D on top: whole 8-bit levels again, as the GS writes them */
    scene_smooth = 0;
    if (!(rt = rt_find(fbp, fbw))) return;
    rt_settle(rt);
    if (g_config.anti_aliasing || scene_dith) {   /* the picture as draw_display will show it */
        static int force = -1;
        int ww, wh, vx, vy, vw, vh;
        float dw, rx, ry;
        if (force < 0) force = SDL_getenv("RECVX_AA_WIN") ? SDL_atoi(SDL_getenv("RECVX_AA_WIN")) : 2;   /* test aid: 0 never, 1 whenever reduced */
        SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
        display_rect(ww, wh, &vx, &vy, &vw, &vh, &dw);
        rx = dw * g_scale / vw; ry = 480.0f * g_scale / vh;
        if (vw > 0 && vh > 0 && rx > 1.0f && ry > 1.0f && (force == 1 || (force == 2 && rx * ry >= AA_WIN_MIN))) {
            float x0 = g_margin_x && dw > 640.0f ? 0.0f : (float)g_margin_x;
            win[0] = x0 / rt->vw; win[1] = 0; win[2] = (x0 + dw) / rt->vw; win[3] = 480.0f / rt->vh;
            win[4] = (float)vw; win[5] = (float)vh;
            win[6] = (float)(rx > 8.0f ? 8 : (int)ceilf(rx)); win[7] = (float)(ry > 8.0f ? 8 : (int)ceilf(ry));
            wscale = vw / dw;
        }
    }
    for (int pass = 0; pass < 2; pass++) {
        int mode = pass ? (scene_dith && g_config.dithering == 2 ? 3 : 0) : g_config.anti_aliasing;
        GLuint t, f;
        if (!mode) continue;
        if (!wscale) ensure_target(&tex, &fbo, &aa_pw, &ph, rt->pw, rt->ph);
        gp_mark(GP_AA);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        clip_distances(0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, rt->tex);   /* (a draw may have sampled it with TEX1's NEAREST) */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        if (wscale) {   /* at window resolution: in place, only the display area (aa.c lo_fs) */
            aa_apply(mode, rt->tex, rt->fbo, rt->pw, rt->ph, wscale, win);
            fb_forget();
            glBindVertexArray(vao);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            continue;
        }
        aa_apply(mode, rt->tex, fbo, rt->pw, rt->ph, g_scale, NULL);
        rt->zrow = rt->zrow + 16 < rt->vh ? rt->zrow + 16 : rt->vh;   /* (the filters reach a few rows into the zeros, Deband 12) */
        t = rt->tex; f = rt->fbo;
        rt->tex = tex; rt->fbo = fbo;
        tex = t; fbo = f;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);   /* the spare keeps no depth (one of another size would cut the filter's output) */
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, 0, 0);
        fb_forget();
        glBindVertexArray(vao);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
}

/* ---------------- movies (pc/src/movie) ---------------- */

static const char* movie_vs =
    "#version 330 core\n"
    "void main(){\n"
    "  vec2 c = vec2((gl_VertexID & 1) != 0 ? 1.0 : 0.0, (gl_VertexID & 2) != 0 ? 1.0 : 0.0);\n"
    "  gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";
/* YCbCr (ITU-R BT.601, video range) -> RGB, one fragment per image pixel (row 0 = the top
   row, as uploaded). 4:2:0 chroma as MPEG-2 places it: on the even luma columns, between
   two luma rows; interpolated. Alpha 0x80, as the IPU's output. */
static const char* movie_fs =
    "#version 330 core\n"
    "uniform sampler2D u_y, u_cb, u_cr; out vec4 o;\n"
    "void main(){\n"
    "  vec2 p = gl_FragCoord.xy;\n"
    "  vec2 c = vec2(p.x * 0.5 + 0.25, p.y * 0.5) / vec2(textureSize(u_cb, 0));\n"
    "  float y = (texelFetch(u_y, ivec2(p), 0).r - 16.0 / 255.0) * (255.0 / 219.0);\n"
    "  float cb = (texture(u_cb, c).r - 128.0 / 255.0) * (255.0 / 224.0), cr = (texture(u_cr, c).r - 128.0 / 255.0) * (255.0 / 224.0);\n"
    "  o = vec4(clamp(vec3(y + 1.402 * cr, y - 0.344136 * cb - 0.714136 * cr, y + 1.772 * cb), 0.0, 1.0), 128.0 / 255.0);\n"
    "}\n";

/* Textures at TBP tbp are movie frame index from now until the next executed frame: the
   frame's planes are uploaded once and converted into mv_rgb (512 x 512, the TEX0 size the
   game's sprite uses, image at the top left). Replays bind the same frame again. */
void gs_movie_bind(uint32_t tbp, int index)
{
    static GLuint prog_yuv, planes[3], fbo;
    static int pw, ph;
    static uint32_t shown, gen;
    if (gen != gl_gen) { prog_yuv = fbo = 0; memset(planes, 0, sizeof(planes)); pw = ph = 0; shown = 0; gen = gl_gen; }   /* (a lost context) */
    uint32_t serial;
    int w, h, stride;
    const uint8_t* yuv;
    gs_why = GS_WHY_MOVIE;
    gs_flush();   /* draws before this sample what was bound before */
    mv_tbp = tbp;
    if (!prog_yuv) {
        prog_yuv = compile(movie_vs, movie_fs);
        glUseProgram(prog_yuv);
        glUniform1i(glGetUniformLocation(prog_yuv, "u_y"), 1);
        glUniform1i(glGetUniformLocation(prog_yuv, "u_cb"), 2);
        glUniform1i(glGetUniformLocation(prog_yuv, "u_cr"), 3);
        glGenTextures(3, planes);
        glGenTextures(1, &mv_rgb);
        glBindTexture(GL_TEXTURE_2D, mv_rgb);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 512, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mv_rgb, 0);
    }
    yuv = movie_lock_frame(index, &serial, &w, &h, &stride);
    if (yuv && serial == shown) { movie_unlock_frame(); return; }
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    fb_forget();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    clip_distances(0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (!yuv || w > 512 || h > 512) {   /* nothing decoded: black */
        if (yuv) movie_unlock_frame();
        glClearColor(0, 0, 0, 128.0f / 255.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        shown = 0;
        return;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int i = 0; i < 3; i++) {
        int cw = i ? w / 2 : w, ch = i ? h / 2 : h;
        const uint8_t* src = yuv + (i ? (size_t)stride * h + (size_t)(i - 1) * (stride / 2) * (h / 2) : 0);
        glActiveTexture(GL_TEXTURE0 + 1 + i);
        glBindTexture(GL_TEXTURE_2D, planes[i]);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, i ? stride / 2 : stride);
        if (w != pw || h != ph) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, cw, ch, 0, GL_RED, GL_UNSIGNED_BYTE, src);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        } else {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cw, ch, GL_RED, GL_UNSIGNED_BYTE, src);
        }
    }
    movie_unlock_frame();
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    pw = w; ph = h; shown = serial;
    glViewport(0, 0, w, h);
    glUseProgram(prog_yuv);
    glBindVertexArray(present_vao);
    glDrawArrays(0x0005 /* GL_TRIANGLE_STRIP */, 0, 4);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(vao);
}

/* ---------------- presentation (render thread) ---------------- */

static int snapshot_valid, final_dumped, interp_dumped;

/* frame boundary: resolution / widescreen changes are applied between frames */
int gs_frame_interp;
void gs_frame_begin(void)
{
    gs_frame_interp = g_config.interpolate;   /* (the settings may change it meanwhile: one read per frame) */
    gt_exec_begin();
    if (++memo_gen == 0) memo_gen = 1;   /* resources of the frame about to execute */
    if (ndoomed) {
        size_t n = 0;
        for (size_t i = 0; i < ndoomed; i++) { hdpack_forget(doomed[i]); amap_forget(doomed[i]); if (!cpool_release(doomed[i])) doomed[n++] = doomed[i]; }
        if (n) glDeleteTextures((GLsizei)n, doomed);
        ndoomed = 0;
    }
    cpool_trim(120);
    nreloads = 0;
    mv_tbp = UINT32_MAX;   /* a movie frame binds it again (EV_MOVIE) */
    snapshot_valid = 0;   /* no replays of the previous frame while this one is half executed (download) */
    memset(first, 0, sizeof(first));
    gs_set_scale(gs_wanted_scale());
    gs_update_widescreen();
    /* ponytail: only the display target gets a start copy. Every other target is cleared or
       fully redrawn each frame before it is read (FBP 0 and depth by the libgraph clear after
       the swap, 380 by Ps2ShadowStart, 476 by PS2_Render_Tex_Sub). A target that kept pixels
       across frames would need its own start copy (or a full rt_snapshot here). */
    start_valid = 0;
    if (gs_frame_interp && rtstart_enabled()) {
        RenderTarget* rt = rt_find(gs.disp_fbp, gs.disp_fbw ? gs.disp_fbw : 10);
        if (rt && fin_fresh && fin_fbp == rt->fbp && fin_fbw == rt->fbw && img[fin].pw == rt->pw && img[fin].ph == rt->ph) sti = fin;
        else if (rt) {
            sti = fin ^ 1;   /* img[fin] may still be presented (a partial frame) */
            gp_mark(GP_REPLAY_START);
            rt_settle_from(img[sti].fbo);   /* (before ensure_target, which may make its texture anew) */
            ensure_target(&img[sti].tex, &img[sti].fbo, &img[sti].pw, &img[sti].ph, rt->pw, rt->ph);
            blit_color(rt_src(rt), img[sti].fbo, rt->pw, rt->ph);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        if (rt) { start_fbp = rt->fbp; start_fbw = rt->fbw; start_valid = 1; }
    }
    fin_fresh = 0;
}

/* fences after the GPU work last handed over (executed frames, presented images), newest last */
static GLsync gpu_fence[2];
/* RECVX_TEST_GPU="exec_ms:replay_ms" (test aid): a model of a slow GPU for the pacing; each executed frame and each
   in-between image takes that long on a virtual GPU that works through them in order, and gs_gpu_ready asks it
   instead of the real fences (which are kept as they are) */
static double vgpu_exec = -1, vgpu_replay;
static uint64_t vgpu_done[2], vgpu_tail;
static void vgpu_push(double ms)
{
    uint64_t now = SDL_GetTicksNS();
    vgpu_tail = (vgpu_tail > now ? vgpu_tail : now) + (uint64_t)(ms * 1e6);
    vgpu_done[0] = vgpu_done[1];
    vgpu_done[1] = vgpu_tail;
}
static void gpu_fence_set_kind(int kind)   /* 0 executed frame, 1 in-between image, 2 executed image presented */
{
    if (vgpu_exec < 0) {
        const char* e = SDL_getenv("RECVX_TEST_GPU");
        vgpu_exec = 0;
        if (e) { vgpu_exec = SDL_atof(e); vgpu_replay = SDL_strchr(e, ':') ? SDL_atof(SDL_strchr(e, ':') + 1) : vgpu_exec; }
    }
    if (vgpu_exec > 0) vgpu_push(kind == 0 ? vgpu_exec : kind == 1 ? vgpu_replay : 0.3);
    if (gpu_fence[0]) glDeleteSync(gpu_fence[0]);
    gpu_fence[0] = gpu_fence[1];
    gpu_fence[1] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}
#define gpu_fence_set() gpu_fence_set_kind(0)

/* the GPU has at most the last executed frame or image left to do (waiting up to wait_ns): one
   more in-between image keeps it busy without queueing replays behind each other */
int gs_gpu_ready(uint64_t wait_ns)
{
    if (vgpu_exec > 0) {   /* RECVX_TEST_GPU */
        uint64_t now = SDL_GetTicksNS();
        if (vgpu_done[0] > now + wait_ns) { SDL_DelayPrecise(wait_ns); return 0; }
        if (vgpu_done[0] > now) SDL_DelayPrecise(vgpu_done[0] - now);
        vgpu_done[0] = 0;
        return 1;
    }
    if (gpu_fence[0] && glClientWaitSync(gpu_fence[0], GL_SYNC_FLUSH_COMMANDS_BIT, wait_ns) == GL_TIMEOUT_EXPIRED) return 0;
    if (gpu_fence[0]) glDeleteSync(gpu_fence[0]);
    gpu_fence[0] = NULL;
    return 1;
}

/* Adaptive Smoother Motion (render.c smo_update): the mean GPU ms of an executed frame, an in-between image and any
   other image (the frame's own, a held one) since the last call, -1 where none was measured (no timer queries, or
   none of that kind) */
void gs_gpu_times(double ms[3])
{
    for (int i = 0; i < 3; i++) { ms[i] = smo_gpu_n[i] ? smo_gpu[i] / smo_gpu_n[i] : -1.0; smo_gpu[i] = 0; smo_gpu_n[i] = 0; }
}

/* a game frame was executed: keep its image; with interpolation, snapshot the render
   targets so in-between replays can be undone */
void gs_frame_executed(int interpolate)
{
    RenderTarget* rt;
    gs_why = GS_WHY_END;
    gs_flush();
    census_frame();
    if (!(frame_no & 63)) {   /* every 64th frame: glGetError waits for the driver thread (Mesa glthread),
                                 which cost ~0.2 ms per flush (250 ms a frame at 1,200 flushes); errors stay set until read */
        GLenum e = glGetError();
        static int nerr;
        if (e && nerr++ < 10) host_log("gl error 0x%x in frames %llu..%llu\n", e, (unsigned long long)(frame_no > 63 ? frame_no - 63 : 1), (unsigned long long)frame_no + 1);
    }
    frame_no++;
    rt = rt_find(gs.disp_fbp, gs.disp_fbw ? gs.disp_fbw : 10);
    disp_end = rt ? (int)(rt - rts) : -1;
    snapshot_valid = 0;
    final_dumped = interp_dumped = 0;
    if (rt) {
        if (start_valid && sti == fin) fin ^= 1;   /* the start image stays for the replays */
        gp_mark(GP_FINAL_COPY);
        rt_settle(rt);
        rt_settle_from(img[fin].fbo);   /* (before ensure_target, which may make its texture anew) */
        ensure_target(&img[fin].tex, &img[fin].fbo, &img[fin].pw, &img[fin].ph, rt->pw, rt->ph);
        if (ab_off(2048)) blit_color(rt->fbo, img[fin].fbo, rt->pw, rt->ph);
        else {   /* the target's texture becomes the final image; the target's picture is there (lazy) should the next frame draw over it
                    (the frame blend) rather than replace it (swap_copy) */
            GLuint t = img[fin].tex;
            img[fin].tex = rt->tex; rt->tex = t;
            t = img[fin].fbo; img[fin].fbo = rt->fbo; rt->fbo = t;
            rt->lazy = img[fin].fbo;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        fin_fresh = 1; fin_fbp = rt->fbp; fin_fbw = rt->fbw;
        final_vw = rt->vw; final_vh = rt->vh;
        img[fin].dith = scene_dith;
        if (dump_on()) { draw_display(img[fin].tex, final_vw, final_vh, img[fin].dith); dump_frame(0); }   /* RECVX_DUMP_FRAMES: the real image */
        final_dumped = 1;
        if (interpolate) { gp_mark(GP_OTHER); snapshot_valid = rt_snapshot(); gs_native_cache_upload(); }
    } else {
        final_vw = 0;
    }
    stat_prims = stat_flushes = 0;
    gpu_fence_set();
    gt_exec_end();
}

/* debugging aid: RECVX_DUMP_FRAMES with RECVX_DUMP_OVERLAY=1 also saves every 30th (RECVX_DUMP_EVERY) presented
   frame as shown, with the overlay (name tags, windows): win_<frame>.bmp */
static void dump_window(void)
{
    static const char* dir; static int checked; static uint64_t last;
    if (!checked++) dir = SDL_getenv("RECVX_DUMP_OVERLAY") ? SDL_getenv("RECVX_DUMP_FRAMES") : NULL;
    if (!dir || frame_no % every || frame_no < (uint64_t)from || frame_no == last) return;
    last = frame_no;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    save_window(dir, "win");
}

/* RECVX_REPLAY_CHECK=1: replay the executed frame at t = 1, which must reproduce it, and
   compare (replay_check.c); everything is restored, the shown image is unaffected */
void gs_replay_check(const struct Frame* cur)
{
    extern void replay_check_compare(uint64_t frame, uint8_t* exec, uint8_t* replay, int w, int h);
    RenderTarget* rt;
    uint8_t *a, *b;
    int w = img[fin].pw, h = final_vh ? img[fin].ph * 480 / final_vh : 0;   /* the displayed 480 lines */
    if (!snapshot_valid || !final_vw) return;
    a = malloc((size_t)w * h * 4); b = calloc((size_t)w * h, 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, img[fin].fbo);
    read_rgba8(0, 0, w, h, a);
    stream_replay(cur, 1.0f);
    rt = rt_find(gs.disp_fbp, gs.disp_fbw ? gs.disp_fbw : 10);
    if (rt) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, rt->fbo);
        read_rgba8(0, 0, rt->pw < w ? rt->pw : w, rt->ph < h ? rt->ph : h, b);   /* ponytail: assumes same size (scale fixed within a frame) */
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    rt_restore();
    replay_check_compare(frame_no, a, b, w, h);
    free(a); free(b);
}

/* the perf log (render.c): the internal resolution, the display target, the GPU's times since the last call */
int gs_perf_info(char* out, int cap)
{
    RenderTarget* rt = rt_find(gs.disp_fbp, gs.disp_fbw ? gs.disp_fbw : 10);
    int n = SDL_snprintf(out, (size_t)cap, "%gx (%s%s) %dx%d", g_scale, g_config.scale ? "set" : "auto", !g_config.scale && g_config.dyn_res ? ", dynamic" : "",
                         rt ? rt->pw : 0, rt ? rt->ph : 0);
    if (gt.on && n < cap)
        n += SDL_snprintf(out + n, (size_t)(cap - n), ", gpu %.2f ms a frame, %.2f an image", perf_gpu_n[0] ? perf_gpu[0] / perf_gpu_n[0] : 0.0,
                          perf_gpu_n[1] ? perf_gpu[1] / perf_gpu_n[1] : 0.0);
    else if (n < cap) n += SDL_snprintf(out + n, (size_t)(cap - n), ", gpu %s", gt.ok ? "-" : "no timer queries");
    perf_gpu[0] = perf_gpu[1] = 0; perf_gpu_n[0] = perf_gpu_n[1] = 0;
    return n;
}

/* the fence and the swap after an image and its overlay (gs_present, gs_present_again); returns how long the swap
   blocked (ns) */
static uint64_t present_swap(int kind)   /* gpu_fence_set_kind's; 3 a held image: no fence */
{
    uint64_t swap;
    gt_present_end(kind == 1);
    /* before the swap: the image's own work, not the presentation queue. A held image's pass is not counted: with
       it in the pair gs_gpu_ready waited for the executed frame before it, not for the image before that (120 Hz at
       a 60 FPS rate, 2x on the iGPU: a quarter of the in-between images refused) */
    if (kind != 3) gpu_fence_set_kind(kind);
#ifndef RECVX_IOS   /* (there the window has none: host.c) */
    if (g_gles && es_invalidate) {   /* the window's depth and stencil (never used) are not stored: bandwidth on a tiled GPU */
        static const GLenum ds[2] = { 0x1801 /* GL_DEPTH */, 0x1802 /* GL_STENCIL */ };
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        es_invalidate(GL_DRAW_FRAMEBUFFER, 2, ds);
    }
#endif
    swap = SDL_GetTicksNS();
    SDL_GL_SwapWindow(g_window);
    swap = SDL_GetTicksNS() - swap;
    prof_pop();
    return swap;
}

/* show the frame at position t between the previous and the executed frame (t >= 1 or no
   replay: the frame itself); returns how long the buffer swap blocked (ns) */
uint64_t gs_present(const struct Frame* cur, float t)
{
    int inbetween = cur && snapshot_valid && t < 1.0f;
    prof_push(PROF_PRESENT);
    gt_present_begin();
    gp.phase = inbetween ? 1 : 2;
    if (inbetween) {
        RenderTarget* rt;
        stream_replay(cur, t);
        gt_mark(GT_RD);
        rt = rt_find(gs.disp_fbp, gs.disp_fbw ? gs.disp_fbw : 10);
        draw_display(rt ? rt->tex : 0, rt ? rt->vw : 640, rt ? rt->vh : 512, scene_dith);
        shown_img.tex = rt ? rt->tex : 0; shown_img.vw = rt ? rt->vw : 640; shown_img.vh = rt ? rt->vh : 512; shown_img.dith = scene_dith; shown_img.inb = 1;
        gp_mark(GP_OVERLAY);
        overlay_render();
        if (!interp_dumped) { dump_frame(1); interp_dumped = 1; }
        gt_mark(GT_DD);
        rt_restore();
    } else {
        draw_display(final_vw ? img[fin].tex : 0, final_vw ? final_vw : 640, final_vw ? final_vh : 512, final_vw && img[fin].dith);
        shown_img.tex = final_vw ? img[fin].tex : 0; shown_img.vw = final_vw; shown_img.vh = final_vh; shown_img.dith = final_vw && img[fin].dith; shown_img.inb = 0;
        gp_mark(GP_OVERLAY);
        overlay_render();
        if (!final_dumped) { dump_frame(0); final_dumped = 1; }
        dump_window();
    }
    shown_img.frame = frame_no; shown_img.gen = gl_gen;
    return present_swap(inbetween ? 1 : 2);
}

/* Smoother Motion Rate / Adaptive Smoother Motion (render.c): the image presented last, once more, for a refresh
   that gets no new one. Swapped every refresh, so the images stay on the display's own beat (a refresh skipped by
   time instead could land a vblank early or late). Only the present shader's pass and the overlay as it was drawn
   (no new overlay frame): far less GPU than an in-between image. 0 and nothing done when that image is gone: an
   in-between image's target taken by a later replay or resized, the frame's own image replaced by the next
   executed frame (img[] are reused), a lost context. */
int gs_present_again(uint64_t* swap)
{
    int ok = shown_img.tex && shown_img.gen == gl_gen;
    if (ok && shown_img.inb) {
        ok = 0;
        for (int i = 0; i < MAX_RT; i++) if (shadow[i].tex == shown_img.tex) ok = 1;
    } else if (ok)   /* (the frame before's own image: kept as the start image of this frame's replays, gs_frame_begin) */
        ok = shown_img.frame == frame_no || (shown_img.frame + 1 == frame_no && start_valid && sti != fin && img[sti].tex == shown_img.tex);
    if (!ok) return 0;
    prof_push(PROF_PRESENT);
    gt_present_begin();
    gp.phase = 2;
    draw_display(shown_img.tex, shown_img.vw, shown_img.vh, shown_img.dith);
    gp_mark(GP_OVERLAY);
    overlay_render_again();
    *swap = present_swap(3);
    return 1;
}

/* ---------------- a lost GL context (Android: the app in the background) ----------------
   lost: every GL name is forgotten, without a GL call (the objects went with the context, and a new
   context may already be current); the CPU side stays (GS memory, texture definitions, the frame stream).
   restored: functions, programs and vertex arrays again; render targets, depth, textures and captures
   are made again when next used, as at the start. */
void ntex_gl_lost(void), ntex_gl_restored(void), hdpack_gl_lost(void), hdpack_gl_restored(void), aa_gl_lost(void);
void gs_gl_context_lost(void)
{
    overlay_gl_lost();   /* (its deletes with no context current) */
    gl_gen++;
    memset(rts, 0, sizeof(rts)); memset(rts_snap, 0, sizeof(rts_snap)); memset(shadow, 0, sizeof(shadow)); memset(first, 0, sizeof(first));
    cur_rt = NULL; disp_end = -1;
    memset(dz, 0, sizeof(dz)); fb_forget();
    memset(texcache, 0, sizeof(texcache));
    memset(img, 0, sizeof(img)); fin_fresh = start_valid = snapshot_valid = 0; final_vw = 0;
    memset(rcap, 0, sizeof(rcap)); memset(cpool, 0, sizeof(cpool)); memset(reloads, 0, sizeof(reloads)); nreloads = 0;
    ndoomed = 0;
    if (++memo_gen == 0) memo_gen = 1;
    mv_rgb = 0; mv_tbp = UINT32_MAX;
    memset(progs, 0, sizeof(progs)); memset(present_progs, 0, sizeof(present_progs)); memset(uknown, 0, sizeof(uknown));
    vao = vbo = present_vao = svao = svbo = 0; vbo_first = 0; ncache_on_gpu = 0; es_ring = NULL;
    vcount = 0; nsruns = 0; npgrp = 0; batch_valid = 0; batch_native.valid = 0;
    clip_on = 0;
    gpu_fence[0] = gpu_fence[1] = NULL;
    memset(gt.kind, 0, sizeof(gt.kind)); memset(gp.n, 0, sizeof(gp.n)); gp.active = 0;
    ntex_gl_lost();
    hdpack_gl_lost();
    aa_gl_lost();
    amap_clear();
}
/* Android (host/android.c android_event): SDL replaced a lost context, the new one is current */
void gs_context_reset(void)
{
    gs_gl_context_lost();
    gs_gl_context_restored();
}
void gs_gl_context_restored(void)
{
    gl_functions();
    host_log("gl: context restored: %s / %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    gl_objects();
    if (gt.ok) for (int i = 0; i < GT_RING; i++) gt.gen(GT_N, gt.q[i]);
    if (gp.on) for (int i = 0; i < GT_RING; i++) { gt.gen(GP_MAX, gp.ts[i]); gt.gen(GP_MAX, gp.sp[i]); }
    ntex_gl_restored();
    hdpack_gl_restored();
    overlay_gl_restored();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
