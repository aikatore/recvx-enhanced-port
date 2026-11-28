/* pc/src/host/pc_math.c against the reference build's libm (Linux i686, glibc 2.44; docs/ARCHITECTURE.md
   "Determinism across architectures"): every function over a fixed set of inputs (edge values, a walk through all
   exponents, random bits, the game's own argument forms), hashed; the hashes below are the i686 libm's results
   (test_pc_math --gen, built as the i686 game is; the x87 fpatan for pm_atan2_x87). Runs anywhere (also under
   qemu-aarch64 as the arm64 build's CMAKE_CROSSCOMPILING_EMULATOR): pc_math.c must give the same bits everywhere.
   The full proofs (all 2^32 floats against the i686 libm and MPFR, 3.2e9 random pairs) are in the docs. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "pc_math.h"
/* the libm's own names (--gen) */
#undef sinf
#undef cosf
#undef sincosf
#undef tanf
#undef asinf
#undef acosf
#undef atanf
#undef atan2f
#undef powf
#if defined(__i386__) || defined(__x86_64__)
#define PC_MATH_GEN 1   /* (the reference: the i686 libm and the x87) */
void sincosf(float, float*, float*);
#endif

static uint64_t h;
static void put32(uint32_t v) { for (int i = 0; i < 4; i++) { h ^= (v >> (8 * i)) & 0xff; h *= 0x100000001b3ull; } }
static void putf(float f) { uint32_t u; memcpy(&u, &f, 4); put32(u); }
static void putd(double d) { uint64_t u; memcpy(&u, &d, 8); put32((uint32_t)u); put32((uint32_t)(u >> 32)); }
static float F(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint64_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }

/* the inputs of a one-argument function: edges, a walk through all bit patterns, random bits, angles k * 2pi/65536 */
static const uint32_t edge[] = { 0, 0x80000000, 1, 0x80000001, 0x007fffff, 0x00800000, 0x3f800000, 0xbf800000, 0x3f7fffff, 0x3f800001,
                                 0x3f490fdb, 0x3fc90fdb, 0x40490fdb, 0x40c90fdb, 0x42f00000, 0x7f7fffff, 0xff7fffff, 0x7f800000, 0xff800000,
                                 0x7fc00000, 0xffc00000, 0x7fc00001, 0x7f800001, 0xff800003, 0x39800000, 0x397fffff, 0x5d3c9b1e, 0x4a4a1e6c };
static void unary(int f, int gen)
{
    for (int i = 0; i < 1500000; i++) {
        float x, r;
        if (i < (int)(sizeof edge / 4)) x = F(edge[i]);
        else if (i < 500000) x = F((uint32_t)i * 8597u);              /* all exponents */
        else if (i < 1000000) x = F(rnd());
        else x = 0.0000958738f * (float)(i - 1250000);                  /* the game's angle * (2 pi / 65536) */
        if (gen) {
#ifdef PC_MATH_GEN
            float s, c;
            switch (f) {
            case 0: r = sinf(x); break;
            case 1: r = cosf(x); break;
            case 2: sincosf(x, &s, &c); r = s; break;
            case 3: sincosf(x, &s, &c); r = c; break;
            case 4: r = tanf(x); break;
            case 5: r = asinf(x); break;
            case 6: r = acosf(x); break;
            default: r = atanf(x); break;
            }
#else
            r = 0;
#endif
        } else {
            float s, c;
            switch (f) {
            case 0: r = pm_sinf(x); break;
            case 1: r = pm_cosf(x); break;
            case 2: pm_sincosf(x, &s, &c); r = s; break;
            case 3: pm_sincosf(x, &s, &c); r = c; break;
            case 4: r = pm_tanf(x); break;
            case 5: r = pm_asinf(x); break;
            case 6: r = pm_acosf(x); break;
            default: r = pm_atanf(x); break;
            }
        }
        putf(r);
    }
}

/* pairs (y, x): edges crossed, random bits, game magnitudes, small integers, nearly equal, mid exponents, powf's (frame, n) and (x, 2) */
static const float pedge[] = { 0.0f, -0.0f, 1.0f, -1.0f, 0x1p-149f, -0x1p-149f, 0x1p-126f, 0x1.fffffep127f, -0x1.fffffep127f, INFINITY, -INFINITY,
                               NAN, 0.5f, 2.0f, 3.0f, 0.1f, 1e-30f, 1e30f, 0x1.000002p0f, 0x1.fffffep-1f, 10.0f, 65536.0f, 1e-7f, 16777216.0f };
#define NPE (int)(sizeof pedge / sizeof pedge[0])
static void pair(int i, float* y, float* x)
{
    uint32_t u = rnd(), v = rnd();
    if (i < NPE * NPE) { *y = pedge[i / NPE]; *x = pedge[i % NPE]; return; }
    switch (i % 8) {
    case 0: case 1: *y = F(u); *x = F(v); break;
    case 2: *y = (float)(int32_t)u / 65536.0f; *x = (float)(int32_t)v / 65536.0f; break;
    case 3: *y = (float)((int32_t)u >> 20); *x = (float)((int32_t)v >> 20); break;
    case 4: *y = F(u); *x = F((u & 0x80000000) | ((u + (v & 0xff) - 0x80) & 0x7fffffff)); break;
    case 5: *y = F((u & 0x807fffff) | ((60 + (u >> 23) % 140) << 23)); *x = F((v & 0x807fffff) | ((60 + (v >> 23) % 140) << 23)); break;
    case 6: *y = (float)(u & 0xffff) / 65536.0f; *x = (float)(int)(v % 17); break;
    default: *y = F(u); *x = 2.0f; break;
    }
}
#ifdef PC_MATH_GEN
static float x87_atan2(float y, float x)
{
    long double r;
    __asm__("fpatan" : "=t"(r) : "0"((long double)x), "u"((long double)y) : "st(1)");
    return (float)(double)r;
}
#endif
static void binary(int f, int gen)
{
    for (int i = 0; i < 1000000; i++) {
        float y, x, r;
        pair(i, &y, &x);
        if (f == 2 && (i & 1)) y = fabsf(y);   /* powf: half of them in its finite domain */
#ifdef PC_MATH_GEN
        if (gen) r = f == 0 ? atan2f(y, x) : f == 1 ? x87_atan2(y, x) : powf(y, x);
        else
#endif
        r = f == 0 ? pm_atan2f(y, x) : f == 1 ? pm_atan2_x87(y, x) : pm_powf(y, x);
        (void)gen;
        putf(r);
    }
}

/* the sound and movie code's doubles: snd_synth.c's pow(2, semitones / 12) over all its note pitches (n / 128
   semitones) and over every 977th pitch bend (P / 2^20), audio.c's ADX filter coefficients from cos over all cutoffs
   at 12 rates, mpeg2.c's IDCT table. The bends are pm_exp2's own results (the i686 x87 differs from it in 2687 of all
   1.07e9 bends: f2xm1 is not correctly rounded; docs/ARCHITECTURE.md), the rest are the i686 libm's. */
static const double rates[] = { 8000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000, 37800, 18900, 44056 };
static void sound(int f, int gen)
{
    double (*p2)(double) = pm_exp2, (*c)(double) = pm_cos;
#ifdef PC_MATH_GEN
    double lib2(double y);
    if (gen && f != 1) { p2 = lib2; c = cos; }
#endif
    (void)gen;
    if (f == 0) for (int n = -66000; n < 50000; n++) putd(p2((n / 128.0) / 12.0));
    if (f == 1) for (int64_t P = -536862720; P < 536805439; P += 977) putd(p2((P / (8192.0 * 128.0)) / 12.0));
    if (f == 2)
        for (int r = 0; r < 12; r++)
            for (int cut = 0; cut < 65536; cut++) {
                double a = M_SQRT2 - c(2.0 * M_PI * cut / rates[r]), b = M_SQRT2 - 1.0, k = (a - sqrt((a + b) * (a - b))) / b;
                put32((uint16_t)(int16_t)(k * 8192.0) | (uint32_t)(uint16_t)(int16_t)(k * k * -4096.0) << 16);
            }
    if (f == 3)
        for (int x = 0; x < 8; x++)
            for (int u = 0; u < 8; u++) putf((float)((u ? 1.0 : sqrt(0.5)) * c((2 * x + 1) * u * M_PI / 16.0) / 2.0));
}
#ifdef PC_MATH_GEN
double lib2(double y) { return pow(2.0, y); }
#endif

static const struct { const char* name; void (*fn)(int, int); int f; uint64_t ref; } groups[] = {
    { "sinf", unary, 0, 0x5c282bb15533b4ffull },
    { "cosf", unary, 1, 0x112b5e2b1b067e35ull },
    { "sincosf.sin", unary, 2, 0x995a6ea8a5ba36c8ull },
    { "sincosf.cos", unary, 3, 0x29d5d5224ab48063ull },
    { "tanf", unary, 4, 0xdfad28b73332bc86ull },
    { "asinf", unary, 5, 0x03e897ffe965903dull },
    { "acosf", unary, 6, 0x10ee564b9b360f12ull },
    { "atanf", unary, 7, 0x33abb06bb223c0feull },
    { "atan2f", binary, 0, 0x5606fa747656397dull },
    { "atan2_x87", binary, 1, 0xad65160262feb6f4ull },
    { "powf", binary, 2, 0xce8215a221a715b8ull },
    { "pow2.notes", sound, 0, 0x61e0afaac037f3a1ull },
    { "pow2.bends", sound, 1, 0x90451710db25a146ull },
    { "adx.coefs", sound, 2, 0xafea6e34f2fa8ac7ull },
    { "idct", sound, 3, 0x6f2260ff0961b9e5ull },
};

static int cmp(const void* a, const void* b) { return (*(const int*)a >> 16) - (*(const int*)b >> 16); }

int main(int argc, char** argv)
{
    int gen = argc > 1 && !strcmp(argv[1], "--gen"), bad = 0;
    for (unsigned g = 0; g < sizeof groups / sizeof groups[0]; g++) {
        h = 0xcbf29ce484222325ull; rs = 88172645463325252ull + g;
        groups[g].fn(groups[g].f, gen);
        if (gen) printf("    { \"%s\", %s, %d, 0x%016llxull },\n", groups[g].name,
                        groups[g].fn == unary ? "unary" : groups[g].fn == binary ? "binary" : "sound", groups[g].f, (unsigned long long)h);
        else {
            printf("%-12s %016llx %s\n", groups[g].name, (unsigned long long)h, h == groups[g].ref ? "ok" : "DIFFERS from the i686 reference");
            bad += h != groups[g].ref;
        }
    }
    /* pm_ftoi: x86's cvttss2si */
    static const float fi[] = { 0.0f, -0.5f, 1.99f, -2.5f, 2147483520.0f, 2147483648.0f, -2147483648.0f, -2147483904.0f, 3e9f, -1e20f, INFINITY, -INFINITY, NAN };
    static const int32_t fo[] = { 0, 0, 1, -2, 2147483520, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN };
    for (unsigned i = 0; i < sizeof fi / sizeof fi[0]; i++)
        if (pm_ftoi(fi[i]) != fo[i]) { printf("pm_ftoi(%a) = %d, not %d\n", fi[i], pm_ftoi(fi[i]), fo[i]); bad++; }
    /* pm_ftou: the i686 build's (unsigned int) */
    static const float ui[] = { 3e9f, -3e9f, 2147483648.0f, -2147483648.0f, 2147483520.0f, 1e20f, -1e20f, INFINITY, -INFINITY, NAN, -NAN, 2.5f, -2.5f, -2.0f, 4294967040.0f, 4294967296.0f };
    static const uint32_t uo[] = { 3000000000u, 2147483648u, 2147483648u, 2147483648u, 2147483520u, 0, 2147483648u, 0, 2147483648u, 2147483648u, 2147483648u, 2, 4294967294u, 4294967294u, 4294967040u, 0 };
    for (unsigned i = 0; i < sizeof ui / sizeof ui[0]; i++)
        if (pm_ftou(ui[i]) != uo[i]) { printf("pm_ftou(%a) = %u, not %u\n", ui[i], pm_ftou(ui[i]), uo[i]); bad++; }
#if defined(__i386__) || defined(__x86_64__)
    for (unsigned i = 0; i < sizeof fi / sizeof fi[0]; i++) {   /* (x86: the hardware's own conversions) */
        volatile float f = fi[i];
        if ((int)f != fo[i]) { printf("x86 (int)%a = %d, not %d\n", fi[i], (int)f, fo[i]); bad++; }
    }
#endif
#if defined(__i386__) && defined(__SSE2__)
    for (unsigned i = 0; i < sizeof ui / sizeof ui[0]; i++) {
        volatile float f = ui[i];
        if ((unsigned int)f != uo[i]) { printf("i686 (unsigned)%a = %u, not %u\n", ui[i], (unsigned int)f, uo[i]); bad++; }
    }
#endif
    /* pc_stable_sort: sorted, equal elements in their order (glibc's qsort: the same) */
    {
        static int e[2][20000];   /* key * 65536 + index; sorted by key */
        for (int n = 0; n < 20000; n = n * 3 + 1) {
            for (int i = 0; i < n; i++) e[0][i] = e[1][i] = (int)(rnd() % 13) << 16 | i;
            pc_stable_sort(e[0], (size_t)n, sizeof(int), cmp);
            for (int i = 1; i < n; i++)
                if (cmp(&e[0][i - 1], &e[0][i]) > 0 || (cmp(&e[0][i - 1], &e[0][i]) == 0 && e[0][i - 1] > e[0][i])) { printf("pc_stable_sort: %d elements out of order\n", n); bad++; break; }
#ifdef __GLIBC__
            qsort(e[1], (size_t)n, sizeof(int), cmp);
            if (memcmp(e[0], e[1], sizeof(int) * (size_t)n)) { printf("pc_stable_sort: %d elements not as glibc's qsort\n", n); bad++; }
#endif
        }
    }
    if (!gen) printf("%s\n", bad ? "FAILED" : "all as the reference");
    return bad != 0;
}
