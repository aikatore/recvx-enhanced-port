/* Native 3D strips cut into triangles (pc/src/gs/native.h native_triangles, drawn by stream.c native_draw into
   gs_gl.c gs_draw_native): no strip gives more vertices than NATIVE_DRAW_MAX, the size of both their buffers.
   Widescreen margin triangles reaching across both 4:3 edges give two parts each, so a 64-vertex strip of them gives far
   more than the 9 vertices per triangle of near/far clipping alone (gs_draw_native's buffer had 64 * 9). */
#include "../src/gs/native.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static NativeVertex tri[NATIVE_DRAW_MAX];

/* a margin vertex (cull bit 2) at screen x sx (GS pixels), depth w */
static NativeVertex mk(float sx, float w)
{
    NativeVertex o = { 0 };
    o.w = w; o.x = sx * w; o.near_d = w - 1.0f; o.far_d = 1000.0f - w; o.cull = 4;
    return o;
}

int main(void)
{
    NativeVertex v[64];
    int m, best = 0;
    /* review 8's case: a triangle from the left margin to the right one with its third vertex behind the near plane,
       repeated over a strip: two parts of 4 triangles each, 744 vertices */
    for (int i = 0; i < 64; i++) v[i] = i % 3 == 0 ? mk(1136.0f, 4.72f) : i % 3 == 1 ? mk(3768.0f, 1.11f) : mk(909.0f, 0.77f);
    m = native_triangles(4, v, 64, tri);
    printf("margin strip: %d vertices (buffer %d)\n", m, NATIVE_DRAW_MAX);
    CHECK(m == 744);
    CHECK(m > 64 * 9);   /* (what gs_draw_native held up to review 8) */
    CHECK(m <= NATIVE_DRAW_MAX);
    /* random margin strips, and strips of one triangle repeated (left, right, behind the near plane) */
    srand(1);
    for (int r = 0; r < 20000; r++) {
        for (int i = 0; i < 64; i++) v[i] = mk((float)(rand() % 4096), 0.2f + (float)(rand() % 1000) / 200.0f);
        m = native_triangles(4, v, 64, tri);
        CHECK(m <= NATIVE_DRAW_MAX);
        if (m > best) best = m;
    }
    for (int r = 0; r < 20000; r++) {
        NativeVertex t[3];
        for (int j = 0; j < 3; j++)
            t[j] = mk(j == 0 ? (float)(rand() % 1700) : j == 1 ? 2400.0f + (float)(rand() % 1700) : (float)(rand() % 4096),
                      j == 2 ? 0.1f + (float)(rand() % 100) / 100.0f : 1.0f + (float)(rand() % 400) / 100.0f);
        for (int i = 0; i < 64; i++) v[i] = t[i % 3];
        m = native_triangles(4, v, 64, tri);
        CHECK(m <= NATIVE_DRAW_MAX);
        if (m > best) best = m;
    }
    /* longer strips are cut at NATIVE_STRIP_MAX vertices */
    {
        static NativeVertex big[200];
        for (int i = 0; i < 200; i++) big[i] = v[i % 64];
        CHECK(native_triangles(4, big, 200, tri) == native_triangles(4, big, NATIVE_STRIP_MAX, tri));
    }
    printf("random strips: at most %d vertices\nok\n", best);
    return 0;
}
