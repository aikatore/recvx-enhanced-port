/* Native 3D path (pc/glue/native_glue.c): GPU-projected triangles in the GS stream. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct {
    float x, y, z, w;           /* homogeneous GS screen position (pixels before XYOFFSET) and GS depth, times w */
    float s, t;                 /* texture coordinates (0..1), interpolated perspective-correct */
    float fog;                  /* GS fog coefficient as computed (the GS takes its low 8 bits) */
    float near_d, far_d;        /* clip distances: >= 0 inside the near/far planes */
    uint8_t r, g, b, a;         /* GS colour (0x80 = 1.0) */
    uint8_t cull;               /* bit 0: normal faces away (a triangle of three such is skipped,
                                   SingleMain); bit 1: the triangle ending here is skipped;
                                   bit 2 (on the last vertex): the triangle is drawn only outside
                                   the 4:3 screen, in the hor+ margins (NATIVE_43_X0..X1) */
} NativeVertex;
#define NATIVE_43_X0 1728.0f   /* the 4:3 screen (the PS2's 640-wide display), GS x */
#define NATIVE_43_X1 2368.0f

/* a + (b - a) * k for every attribute (all linear in view space) */
static inline NativeVertex native_lerp(const NativeVertex* a, const NativeVertex* b, float k)
{
    NativeVertex o = *b;
    const float* fa = &a->x; const float* fb = &b->x; float* fo = &o.x;
    for (int i = 0; i < 9; i++) fo[i] = fa[i] + (fb[i] - fa[i]) * k;   /* x y z w s t fog near_d far_d */
    o.r = (uint8_t)(a->r + (b->r - a->r) * k + 0.5f); o.g = (uint8_t)(a->g + (b->g - a->g) * k + 0.5f);
    o.b = (uint8_t)(a->b + (b->b - a->b) * k + 0.5f); o.a = (uint8_t)(a->a + (b->a - a->a) * k + 0.5f);
    return o;
}

/* distance to plane 0 near (near_d >= 0), 1 far (far_d >= 0), 2 left of the 4:3 screen, 3 right of it */
static inline float native_plane_d(const NativeVertex* v, int plane)
{
    return plane == 0 ? v->near_d : plane == 1 ? v->far_d : plane == 2 ? NATIVE_43_X0 * v->w - v->x : v->x - NATIVE_43_X1 * v->w;
}

/* clip a polygon against native_plane_d >= 0; returns the count */
static inline int native_clip_plane(const NativeVertex* in, int n, NativeVertex* out, int plane)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const NativeVertex *a = &in[i], *b = &in[(i + 1) % n];
        float da = native_plane_d(a, plane), db = native_plane_d(b, plane);
        if (da >= 0) out[m++] = *a;
        if ((da >= 0) != (db >= 0)) out[m++] = native_lerp(a, b, da / (da - db));
    }
    return m;
}

/* A strip is drawn as triangles (stream.c native_draw -> gs_draw_native): at most NATIVE_STRIP_MAX of its vertices (the
   VU1 programs' batches; more are cut), each triangle clipped against the near and far planes (a pentagon at most) and a
   margin triangle cut into its parts left and right of the 4:3 screen (a hexagon each at most, 4 triangles), so at most
   24 vertices per triangle: the size of both functions' buffers */
#define NATIVE_STRIP_MAX 64
#define NATIVE_DRAW_MAX (NATIVE_STRIP_MAX * 24)

/* a convex polygon of n vertices as triangles at tri[m]; returns the new count */
static inline int native_fan(NativeVertex* tri, int m, const NativeVertex* p, int n)
{
    for (int j = 2; j < n; j++) { tri[m++] = p[0]; tri[m++] = p[j - 1]; tri[m++] = p[j]; }
    return m;
}

/* strip -> triangles (tri: NATIVE_DRAW_MAX); returns the vertex count. Triangles whose three normals face away are
   dropped (SingleMain) and the rest clipped against the near and far planes, as the VU1 SCISSOR routine does, so the GPU
   only ever gets vertices in front of the camera (w >= near > 0): how drivers clip primitives reaching behind the camera
   differs. Margin triangles (cull bit 2) are also cut to the parts left and right of the 4:3 screen, so the 4:3 picture
   stays exact. */
static inline int native_triangles(unsigned int prim, const NativeVertex* v, int n, NativeVertex* tri)
{
    int m = 0;
    int type = (int)(prim & 7);   /* 3 triangle list, 5 fan, otherwise strip */
    if (n > NATIVE_STRIP_MAX) n = NATIVE_STRIP_MAX;
    for (int i = 2; i < n; i += type == 3 ? 3 : 1) {
        const NativeVertex* t3[3] = { type == 5 ? &v[0] : &v[i - 2], &v[i - 1], &v[i] };
        int margin = t3[2]->cull & 4;
        if ((t3[2]->cull & 2) || (t3[0]->cull & t3[1]->cull & t3[2]->cull & 1)) continue;
        if (!margin && t3[0]->near_d >= 0 && t3[1]->near_d >= 0 && t3[2]->near_d >= 0 && t3[0]->far_d >= 0 && t3[1]->far_d >= 0 && t3[2]->far_d >= 0) {
            tri[m++] = *t3[0]; tri[m++] = *t3[1]; tri[m++] = *t3[2];
        } else {
            NativeVertex p0[3] = { *t3[0], *t3[1], *t3[2] }, p1[4], p2[5], p3[6];
            int k = native_clip_plane(p0, 3, p1, 0);
            k = k ? native_clip_plane(p1, k, p2, 1) : 0;
            if (!margin) m = native_fan(tri, m, p2, k);
            else for (int side = 2; side < 4; side++) m = native_fan(tri, m, p3, k ? native_clip_plane(p2, k, p3, side) : 0);   /* left, right */
        }
    }
    return m;
}

/* game thread: triangles with GS PRIM bits (type 3 list, 4 strip, 5 fan; TME/FGE/ABE/IIP/
   FST/CTXT); see NativeVertex.cull */
void native_strip(unsigned int prim, const NativeVertex* v, int n);
/* game thread: a strip drawn later (ordering-table entries, see ps2_dummy.c Ps2AddPrim3DEx):
   the record is stored, and ps2_dummy.c hands the returned number to native_emit exactly where
   the GS would have drawn its packet (at once, or from the ordering table in its order).
   mesh/strip: identity for interpolation (0: draw within the current mesh tag).
   NATIVE_MARKER_REG: the placeholder register of the packet ps2_dummy.c still builds (never sent). */
#define NATIVE_MARKER_REG 0x7F
/* GS register write that follows an ordering-table entry drawn by the GS path inside an effect
   (ps2_dummy.c Ps2AddOT): the primitive group just drawn is the effect's (low 32 bits: its
   tag, high: the polygon's number in it), for frame interpolation (stream_tag_last) */
#define STREAM_TAG_REG 0x7E
uint32_t native_defer(unsigned int prim, const NativeVertex* v, int n, uint32_t mesh, uint32_t strip);
void     native_emit(uint32_t h);
/* Points, lines and sprites (and anything else the GS would draw from its registers): the
   values the GS registers would receive, drawn by the same vertex kick logic (gs.c
   gs_draw_raw), so sprites keep the renderer's GS semantics (e.g. widescreen fills). */
typedef struct {
    uint16_t x, y;              /* XYZ in 12.4 fixed point, before XYOFFSET */
    uint32_t z;
    float s, t, q;              /* ST / RGBAQ.Q */
    uint16_t u, v;              /* UV, 10.4 fixed point */
    uint8_t r, g, b, a, f;
    uint8_t adc;                /* 1: the vertex does not draw (XYZ3 / ADC) */
} NativeRawVertex;
uint32_t native_defer_raw(unsigned int prim, const NativeRawVertex* v, int n, uint32_t mesh, uint32_t strip);   /* mesh: a menu or
   effect tag (view_glue.c pc_menu_tag, pc_effect_tag) or 0; strip: its number in an effect (NATIVE_NO_STRIP: none) */
#define NATIVE_NO_STRIP 0xFFFFFFFFu
#define NATIVE_MOVED 0xFFFFFFFEu   /* mesh: a 2D menu piece whose screen says how it moved (view_glue.c pc_menu_moves); strip: how
                                      far below (+) this frame's place it was in the previous frame, in 1/16 px */
#define NATIVE_RAW_3D 0x800     /* prim: drawn in 3D (particles), not 2D (stream.c aa_split; gs_draw_raw ignores it) */
void     gs_draw_raw(unsigned int prim, const NativeRawVertex* v, int n);
/* prim: a record of the original's GS packet primitives (Ps2AddPrim3D, its particles, lines, points
   and polygons, and the shadow's triangles): the stream gets it as the register writes that packet
   made (PRIM, then ST, RGBAQ and XYZF2, XYZF3 with ADC, per vertex), so the render thread draws,
   groups and blends it in the in-between images exactly as the GS path did. Points of the vertex
   record: s, t, q (ST, RGBAQ.Q), r g b a, x y z f, adc; u, v unused. */
#define NATIVE_RAW_GS 0x1000
void     gs_raw_regs(unsigned int prim, const NativeRawVertex* v, int n);   /* game thread: those writes */
void     native_tag_last(uint32_t h, uint64_t tag);   /* deferred record h is an effect's polygon (pc_effect_poly):
                                                         stream_tag_last after it, as the packet's STREAM_TAG_REG write */

/* render thread: draw n vertices (triangle list) with the current GS context; ev >= 0: the
   executed frame's strip of that stream event, kept for its replays (gs_draw_native_cached) */
void gs_draw_native(unsigned int prim, const NativeVertex* v, int n, long ev);
int  gs_native_offscreen(unsigned int prim, const NativeVertex* v, int n);
void gs_native_cache_begin(size_t nev);                 /* an executed frame starts */
int  gs_draw_native_cached(unsigned int prim, size_t ev);   /* replay: 0 if not kept */
