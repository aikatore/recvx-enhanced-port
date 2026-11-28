/*
 * pc_math.h: the float functions the game computes with, bit for bit as the reference build (Linux i686, glibc 2.44)
 * computes them, in plain C on any IEEE-754 architecture (docs/ARCHITECTURE.md "Determinism across architectures").
 *
 * Only IEEE double operations, each rounded once (built with -ffp-contract=off: no fused multiply-add; FLT_EVAL_METHOD 0),
 * integer arithmetic and table lookups: no libm call, no x87, no SSE. So every architecture computes the same bits.
 *
 *   sinf, cosf, sincosf, powf: glibc's own algorithms (from ARM's optimized-routines, MIT licence; THIRD_PARTY_NOTICES.md),
 *     operation for operation with their tables (as glibc 2.44 ships them), in the variant glibc's x86 builds compile
 *     (no TOINT_INTRINSICS, no FMA). Their results are not correctly rounded, so only the same operations give them.
 *   tanf, asinf, acosf, atanf, atan2f: glibc's are correctly rounded (CORE-MATH), so these compute the exact value in
 *     double-double (relative error below 2^-100) and round it once: the same bits by definition. (glibc i686 compiles
 *     CORE-MATH's atan2f with x87 intermediates: it misses a rare hard case, about 1 in 1.6e9 random pairs, where
 *     x86-64's glibc and this agree on the correctly rounded value.)
 *   pm_atan2_x87: the x87 fpatan (njAtan2b, glibc i386's atan2): the double-double value rounded as fpatan rounds
 *     (to 64 bits), then to double, then to float.
 *   NaN results carry the bits the reference returns (x86's negative default NaN, the input's quieted).
 *
 * Proofs (pc/tests/test_pc_math.c and docs/ARCHITECTURE.md): exhaustive over all 2^32 floats for the one-argument
 * functions against the i686 libm; extensive random and edge sets for the two-argument ones.
 * The double-double constants (atan(k/64), tan(j/64), 2^(j/64), pi, ln 2, 2/pi's bits) were computed with MPFR at 400 bits
 * (pc/tools/pc_math_consts.c).
 */
#include "../../include/pc_math.h"
#include <string.h>

#if defined(__FP_FAST_FMA) && defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

static inline uint32_t asu(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float asf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline uint64_t asu64(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }
static inline double asd(uint64_t u) { double d; memcpy(&d, &u, 8); return d; }
static inline double fabs_(double x) { return asd(asu64(x) & 0x7fffffffffffffffull); }

/* NaN results as x86 gives them: a NaN argument quieted, otherwise the default NaN (negative on x86) */
static inline int isnanf_(float x) { return (asu(x) & 0x7fffffff) > 0x7f800000; }
static inline float quietf(float x) { return asf(asu(x) | 0x400000); }
static inline float invalidf(float x) { return isnanf_(x) ? quietf(x) : asf(0xffc00000); }

/* ---------------------------------------------------------------- sinf, cosf, sincosf (glibc / optimized-routines) */

typedef struct { double sign[4], hpi_inv, hpi, c0, c1, s1, c2, s2, c3, s3, c4; } SinCos;
static const SinCos sc_tab[2] = {
    { { 0x1.0000000000000p+0, -0x1.0000000000000p+0, -0x1.0000000000000p+0, 0x1.0000000000000p+0 }, 0x1.45f306dc9c883p+23, 0x1.921fb54442d18p+0, 0x1.0000000000000p+0, -0x1.ffffffd0c621cp-2, -0x1.555545995a603p-3, 0x1.55553e1068f19p-5, 0x1.1107605230bc4p-7, -0x1.6c087e89a359dp-10, -0x1.994eb3774cf24p-13, 0x1.99343027bf8c3p-16 },
    { { 0x1.0000000000000p+0, -0x1.0000000000000p+0, -0x1.0000000000000p+0, 0x1.0000000000000p+0 }, 0x1.45f306dc9c883p+23, 0x1.921fb54442d18p+0, -0x1.0000000000000p+0, 0x1.ffffffd0c621cp-2, -0x1.555545995a603p-3, -0x1.55553e1068f19p-5, 0x1.1107605230bc4p-7, 0x1.6c087e89a359dp-10, -0x1.994eb3774cf24p-13, -0x1.99343027bf8c3p-16 },
};
static const uint32_t inv_pio4[24] = { 0xa2, 0xa2f9, 0xa2f983, 0xa2f9836e, 0xf9836e4e, 0x836e4e44, 0x6e4e4415, 0x4e441529, 0x441529fc, 0x1529fc27, 0x29fc2757, 0xfc2757d1, 0x2757d1f5, 0x57d1f534, 0xd1f534dd, 0xf534ddc0, 0x34ddc0db, 0xddc0db62, 0xc0db6295, 0xdb629599, 0x6295993c, 0x95993c43, 0x993c4390, 0x3c439041 };
static const double pi63 = 0x1.921FB54442D18p-62;   /* 2 pi * 2^-64 */
static const float pio4f = 0x1.921FB6p-1f;

static inline uint32_t abstop12(float x) { return (asu(x) >> 20) & 0x7ff; }

static inline void sincosf_poly(double x, double x2, const SinCos* p, int n, float* sinp, float* cosp)
{
    double x3, x4, x5, x6, s, c, c1, c2, s1;
    float* tmp;
    x4 = x2 * x2;
    x3 = x2 * x;
    c2 = p->c3 + x2 * p->c4;
    s1 = p->s2 + x2 * p->s3;
    tmp = n & 1 ? cosp : sinp;   /* the quadrant swaps sine and cosine */
    cosp = n & 1 ? sinp : cosp;
    sinp = tmp;
    c1 = p->c0 + x2 * p->c1;
    x5 = x3 * x2;
    x6 = x4 * x2;
    s = x + x3 * p->s1;
    c = c1 + x4 * p->c2;
    *sinp = (float)(s + x5 * s1);
    *cosp = (float)(c + x6 * c2);
}

static inline float sinf_poly(double x, double x2, const SinCos* p, int n)
{
    double x3, x4, x6, x7, s, c, c1, c2, s1;
    if ((n & 1) == 0) {
        x3 = x * x2;
        s1 = p->s2 + x2 * p->s3;
        x7 = x3 * x2;
        s = x + x3 * p->s1;
        return (float)(s + x7 * s1);
    }
    x4 = x2 * x2;
    c2 = p->c3 + x2 * p->c4;
    c1 = p->c0 + x2 * p->c1;
    x6 = x4 * x2;
    c = c1 + x4 * p->c2;
    return (float)(c + x6 * c2);
}

/* |x| < 120: one multiply-subtract by pi/2 (hpi_inv is 2/pi * 2^24: the quadrant lands in bits 24..31) */
static inline double reduce_fast(double x, const SinCos* p, int* np)
{
    double r = x * p->hpi_inv;
    int n = ((int32_t)r + 0x800000) >> 24;
    *np = n;
    return x - n * p->hpi;
}

/* larger: xi (a float's bits, >= 2) times 4/pi in 2.62-bit fixed point */
static inline double reduce_large(uint32_t xi, int* np)
{
    const uint32_t* arr = &inv_pio4[(xi >> 26) & 15];
    int shift = (xi >> 23) & 7;
    uint64_t n, res0, res1, res2;
    xi = (xi & 0xffffff) | 0x800000;
    xi <<= shift;
    res0 = (uint32_t)(xi * arr[0]);
    res1 = (uint64_t)xi * arr[4];
    res2 = (uint64_t)xi * arr[8];
    res0 = (res2 >> 32) | (res0 << 32);
    res0 += res1;
    n = (res0 + (1ULL << 61)) >> 62;
    res0 -= n << 62;
    *np = (int)n;
    return (double)(int64_t)res0 * pi63;
}

float pm_sinf(float y)
{
    double x = y, s;
    int n;
    const SinCos* p = &sc_tab[0];
    if (abstop12(y) < abstop12(pio4f)) {
        s = x * x;
        if (abstop12(y) < abstop12(0x1p-12f)) return y;
        return sinf_poly(x, s, p, 0);
    } else if (abstop12(y) < abstop12(120.0f)) {
        x = reduce_fast(x, p, &n);
        s = p->sign[n & 3];
        if (n & 2) p = &sc_tab[1];
        return sinf_poly(x * s, x * x, p, n);
    } else if (abstop12(y) < abstop12(__builtin_inff())) {
        uint32_t xi = asu(y);
        int sign = xi >> 31;
        x = reduce_large(xi, &n);
        s = p->sign[(n + sign) & 3];
        if ((n + sign) & 2) p = &sc_tab[1];
        return sinf_poly(x * s, x * x, p, n);
    }
    return invalidf(y);
}

float pm_cosf(float y)
{
    double x = y, s;
    int n;
    const SinCos* p = &sc_tab[0];
    if (abstop12(y) < abstop12(pio4f)) {
        double x2 = x * x;
        if (abstop12(y) < abstop12(0x1p-12f)) return 1.0f;
        return sinf_poly(x, x2, p, 1);
    } else if (abstop12(y) < abstop12(120.0f)) {
        x = reduce_fast(x, p, &n);
        s = p->sign[n & 3];
        if (n & 2) p = &sc_tab[1];
        return sinf_poly(x * s, x * x, p, n ^ 1);
    } else if (abstop12(y) < abstop12(__builtin_inff())) {
        uint32_t xi = asu(y);
        int sign = xi >> 31;
        x = reduce_large(xi, &n);
        s = p->sign[(n + sign) & 3];
        if ((n + sign) & 2) p = &sc_tab[1];
        return sinf_poly(x * s, x * x, p, n ^ 1);
    }
    return invalidf(y);
}

void pm_sincosf(float y, float* sinp, float* cosp)
{
    double x = y, s;
    int n;
    const SinCos* p = &sc_tab[0];
    if (abstop12(y) < abstop12(pio4f)) {
        double x2 = x * x;
        if (abstop12(y) < abstop12(0x1p-12f)) { *sinp = y; *cosp = 1.0f; return; }
        sincosf_poly(x, x2, p, 0, sinp, cosp);
    } else if (abstop12(y) < abstop12(120.0f)) {
        x = reduce_fast(x, p, &n);
        s = p->sign[n & 3];
        if (n & 2) p = &sc_tab[1];
        sincosf_poly(x * s, x * x, p, n, sinp, cosp);
    } else if (abstop12(y) < abstop12(__builtin_inff())) {
        uint32_t xi = asu(y);
        int sign = xi >> 31;
        x = reduce_large(xi, &n);
        s = p->sign[(n + sign) & 3];
        if ((n + sign) & 2) p = &sc_tab[1];
        sincosf_poly(x * s, x * x, p, n, sinp, cosp);
    } else
        *sinp = *cosp = invalidf(y);
}

/* ---------------------------------------------------------------- powf (glibc / optimized-routines) */

static const uint64_t e2_tab[32] = {
    0x3ff0000000000000ull, 0x3fefd9b0d3158574ull, 0x3fefb5586cf9890full, 0x3fef9301d0125b51ull,
    0x3fef72b83c7d517bull, 0x3fef54873168b9aaull, 0x3fef387a6e756238ull, 0x3fef1e9df51fdee1ull,
    0x3fef06fe0a31b715ull, 0x3feef1a7373aa9cbull, 0x3feedea64c123422ull, 0x3feece086061892dull,
    0x3feebfdad5362a27ull, 0x3feeb42b569d4f82ull, 0x3feeab07dd485429ull, 0x3feea47eb03a5585ull,
    0x3feea09e667f3bcdull, 0x3fee9f75e8ec5f74ull, 0x3feea11473eb0187ull, 0x3feea589994cce13ull,
    0x3feeace5422aa0dbull, 0x3feeb737b0cdc5e5ull, 0x3feec49182a3f090ull, 0x3feed503b23e255dull,
    0x3feee89f995ad3adull, 0x3feeff76f2fb5e47ull, 0x3fef199bdd85529cull, 0x3fef3720dcef9069ull,
    0x3fef5818dcfba487ull, 0x3fef7c97337b9b5full, 0x3fefa4afa2a490daull, 0x3fefd0765b6e4540ull,
};
static const double e2_shift_scaled = 0x1.8000000000000p+47, e2_poly[3] = { 0x1.c6af84b912394p-5, 0x1.ebfce50fac4f3p-3, 0x1.62e42ff0c52d6p-1 };
static const double pl_tab[16][2] = {
    { 0x1.661ec79f8f3bep+0, -0x1.efec65b963019p-2 }, { 0x1.571ed4aaf883dp+0, -0x1.b0b6832d4fca4p-2 },
    { 0x1.49539f0f010b0p+0, -0x1.7418b0a1fb77bp-2 }, { 0x1.3c995b0b80385p+0, -0x1.39de91a6dcf7bp-2 },
    { 0x1.30d190c8864a5p+0, -0x1.01d9bf3f2b631p-2 }, { 0x1.25e227b0b8ea0p+0, -0x1.97c1d1b3b7af0p-3 },
    { 0x1.1bb4a4a1a343fp+0, -0x1.2f9e393af3c9fp-3 }, { 0x1.12358f08ae5bap+0, -0x1.960cbbf788d5cp-4 },
    { 0x1.0953f419900a7p+0, -0x1.a6f9db6475fcep-5 }, { 0x1.0000000000000p+0, 0x0.0p+0 },
    { 0x1.e608cfd9a47acp-1, 0x1.338ca9f24f53dp-4 }, { 0x1.ca4b31f026aa0p-1, 0x1.476a9543891bap-3 },
    { 0x1.b2036576afce6p-1, 0x1.e840b4ac4e4d2p-3 }, { 0x1.9c2d163a1aa2dp-1, 0x1.40645f0c6651cp-2 },
    { 0x1.886e6037841edp-1, 0x1.88e9c2c1b9ff8p-2 }, { 0x1.767dcf5534862p-1, 0x1.ce0a44eb17bccp-2 },
};
static const double pl_poly[5] = { 0x1.27616c9496e0bp-2, -0x1.71969a075c67ap-2, 0x1.ec70a6ca7baddp-2, -0x1.7154748bef6c8p-1, 0x1.71547652ab82bp+0 };
#define SIGN_BIAS (1u << (5 + 11))

static inline double log2_inline(uint32_t ix)
{
    double z, r, r2, r4, p, q, y, y0, invc, logc;
    uint32_t iz, top, tmp;
    int k, i;
    tmp = ix - 0x3f330000;
    i = (tmp >> (23 - 4)) % 16;
    top = tmp & 0xff800000;
    iz = ix - top;
    k = (int32_t)top >> 23;
    invc = pl_tab[i][0];
    logc = pl_tab[i][1];
    z = (double)asf(iz);
    r = z * invc - 1;
    y0 = logc + (double)k;
    r2 = r * r;
    y = pl_poly[0] * r + pl_poly[1];
    p = pl_poly[2] * r + pl_poly[3];
    r4 = r2 * r2;
    q = pl_poly[4] * r + y0;
    q = p * r2 + q;
    y = y * r4 + q;
    return y;
}

static inline float exp2_inline(double xd, uint32_t sign_bias)
{
    uint64_t ki, ski, t;
    double kd, z, r, r2, y, s;
    kd = xd + e2_shift_scaled;
    ki = asu64(kd);
    kd -= e2_shift_scaled;
    r = xd - kd;
    t = e2_tab[ki % 32];
    ski = ki + sign_bias;
    t += ski << (52 - 5);
    s = asd(t);
    z = e2_poly[0] * r + e2_poly[1];
    r2 = r * r;
    y = e2_poly[2] * r + 1;
    y = z * r2 + y;
    y = y * s;
    return (float)y;
}

static inline int checkint(uint32_t iy)   /* 0 not an integer, 1 odd, 2 even */
{
    int e = iy >> 23 & 0xff;
    if (e < 0x7f) return 0;
    if (e > 0x7f + 23) return 2;
    if (iy & ((1u << (0x7f + 23 - e)) - 1)) return 0;
    if (iy & (1u << (0x7f + 23 - e))) return 1;
    return 2;
}
static inline int zeroinfnan(uint32_t ix) { return 2 * ix - 1 >= 2u * 0x7f800000 - 1; }
static inline int issignalingf_(uint32_t ix) { return 2 * (ix ^ 0x00400000) > 2u * 0x7fc00000; }
/* x87 addition of two floats, one a NaN (the reference's x + y): the NaN quieted, of two the larger significand */
static float nan2f(float x, float y)   /* x87 rule (atan2f, atan2: compiled for the x87) */
{
    uint32_t a = asu(x) | 0x400000, b = asu(y) | 0x400000;
    if (!isnanf_(x)) return asf(b);
    if (!isnanf_(y)) return asf(a);
    return (a & 0x7fffff) >= (b & 0x7fffff) ? asf(a) : asf(b);
}
static float nan2f_sse(float x, float y)   /* SSE rule (powf: glibc's SSE2 variant): the first NaN, quieted */
{
    return isnanf_(x) ? quietf(x) : quietf(y);
}

float pm_powf(float x, float y)
{
    uint32_t sign_bias = 0, ix = asu(x), iy = asu(y);
    if (ix - 0x00800000 >= 0x7f800000 - 0x00800000 || zeroinfnan(iy)) {
        if (zeroinfnan(iy)) {
            if (2 * iy == 0) return issignalingf_(ix) ? nan2f_sse(x, y) : 1.0f;
            if (ix == 0x3f800000) return issignalingf_(iy) ? nan2f_sse(x, y) : 1.0f;
            if (2 * ix > 2u * 0x7f800000 || 2 * iy > 2u * 0x7f800000) return nan2f_sse(x, y);
            if (2 * ix == 2 * 0x3f800000) return 1.0f;
            if ((2 * ix < 2 * 0x3f800000) == !(iy & 0x80000000)) return 0.0f;
            return y * y;
        }
        if (zeroinfnan(ix)) {
            float x2 = x * x;
            if (ix & 0x80000000 && checkint(iy) == 1) { x2 = -x2; sign_bias = 1; }
            if (2 * ix == 0 && iy & 0x80000000) return asf(sign_bias ? 0xff800000 : 0x7f800000);
            return iy & 0x80000000 ? 1 / x2 : x2;
        }
        if (ix & 0x80000000) {
            int yint = checkint(iy);
            if (yint == 0) return asf(0xffc00000);
            if (yint == 1) sign_bias = SIGN_BIAS;
            ix &= 0x7fffffff;
        }
        if (ix < 0x00800000) {   /* subnormal x: normalized */
            ix = asu(x * 0x1p23f);
            ix &= 0x7fffffff;
            ix -= 23 << 23;
        }
    }
    double logx = log2_inline(ix);
    double ylogx = y * logx;
    if ((asu64(ylogx) >> 47 & 0xffff) >= asu64(126.0) >> 47) {
        if (ylogx > 0x1.fffffffd1d571p+6) return asf(sign_bias ? 0xff800000 : 0x7f800000);
        if (ylogx <= -150.0) return asf(sign_bias ? 0x80000000 : 0);
        if (ylogx < -149.0) return asf(sign_bias ? 0x80000001 : 1);
    }
    return exp2_inline(ylogx, sign_bias);
}

/* ---------------------------------------------------------------- double-double */

typedef struct { double hi, lo; } DD;
/* atan(k / 64), k = 0..64 */
static const DD atan_k64[65] = {
    { 0x0p+0, 0x0p+0 },
    { 0x1.fff555bbb729bp-7, -0x1.220c39d4dff5p-61 },
    { 0x1.ffd55bba97625p-6, -0x1.5ec431444912cp-60 },
    { 0x1.7fb818430da2ap-5, -0x1.86ef8f794f105p-63 },
    { 0x1.ff55bb72cfdeap-5, -0x1.c934d86d23f1dp-60 },
    { 0x1.3f59f0e7c559dp-4, 0x1.ac4ce285df847p-58 },
    { 0x1.7ee182602f10fp-4, -0x1.cfb654c0c3d98p-58 },
    { 0x1.be39ebe6f07c3p-4, 0x1.f7b8f29a05987p-58 },
    { 0x1.fd5ba9aac2f6ep-4, -0x1.cd37686760c17p-59 },
    { 0x1.1e1fafb043727p-3, -0x1.b485914dacf8cp-59 },
    { 0x1.3d6eee8c6626cp-3, 0x1.61a3b0ce9281bp-57 },
    { 0x1.5c9811e3ec26ap-3, -0x1.054ab2c010f3dp-58 },
    { 0x1.7b97b4bce5b02p-3, 0x1.347b0b4f881cap-58 },
    { 0x1.9a6a8e96c8626p-3, 0x1.cf601e7b4348ep-59 },
    { 0x1.b90d7529260a2p-3, 0x1.17b10d2e0e5abp-61 },
    { 0x1.d77d5df205736p-3, 0x1.c648d1534597ep-57 },
    { 0x1.f5b75f92c80ddp-3, 0x1.8ab6e3cf7afbdp-57 },
    { 0x1.09dc597d86362p-2, 0x1.62e47390cb865p-56 },
    { 0x1.18bf5a30bf178p-2, 0x1.30ca4748b1bf9p-57 },
    { 0x1.278372057ef46p-2, -0x1.077cdd36dfc81p-56 },
    { 0x1.362773707ebccp-2, -0x1.963a544b672d8p-57 },
    { 0x1.44aa436c2af0ap-2, -0x1.5d5e43c55b3bap-56 },
    { 0x1.530ad9951cd4ap-2, -0x1.2566480884082p-57 },
    { 0x1.614840309cfe2p-2, -0x1.a725715711fp-56 },
    { 0x1.6f61941e4def1p-2, -0x1.c63aae6f6e918p-56 },
    { 0x1.7d5604b63b3f7p-2, 0x1.69c885c2b249ap-56 },
    { 0x1.8b24d394a1b25p-2, 0x1.b6d0ba3748fa8p-56 },
    { 0x1.98cd5454d6b18p-2, 0x1.9e6c988fd0a77p-56 },
    { 0x1.a64eec3cc23fdp-2, -0x1.24dec1b50b7ffp-56 },
    { 0x1.b3a911da65c6cp-2, 0x1.ae187b1ca504p-56 },
    { 0x1.c0db4c94ec9fp-2, -0x1.cc1ce70934c34p-56 },
    { 0x1.cde53432c1351p-2, -0x1.a2cfa4418f1adp-56 },
    { 0x1.dac670561bb4fp-2, 0x1.a2b7f222f65e2p-56 },
    { 0x1.e77eb7f175a34p-2, 0x1.0e53dc1bf3435p-56 },
    { 0x1.f40dd0b541418p-2, -0x1.a3992dc382a23p-57 },
    { 0x1.0039c73c1a40cp-1, -0x1.b32c949c9d593p-55 },
    { 0x1.0657e94db30dp-1, -0x1.d5b495f6349e6p-56 },
    { 0x1.0c6145b5b43dap-1, 0x1.974fa13b5404fp-58 },
    { 0x1.1255d9bfbd2a9p-1, -0x1.2bdaee1c0ee35p-58 },
    { 0x1.1835a88be7c13p-1, 0x1.c621cec00c301p-55 },
    { 0x1.1e00babdefeb4p-1, -0x1.928df287a668fp-58 },
    { 0x1.23b71e2cc9e6ap-1, 0x1.c421c9f38224ep-57 },
    { 0x1.2958e59308e31p-1, -0x1.09e73b0c6c087p-56 },
    { 0x1.2ee628406cbcap-1, 0x1.c5d5e9ff0cf8dp-55 },
    { 0x1.345f01cce37bbp-1, 0x1.1021137c71102p-55 },
    { 0x1.39c391cd4171ap-1, -0x1.2304331d8bf46p-55 },
    { 0x1.3f13fb89e96f4p-1, 0x1.ecf8b492644fp-56 },
    { 0x1.445065b795b56p-1, -0x1.f76d0163f79c8p-56 },
    { 0x1.4978fa3269ee1p-1, 0x1.2419a87f2a458p-56 },
    { 0x1.4e8de5bb6ec04p-1, 0x1.4a33dbeb3796cp-55 },
    { 0x1.538f57b89061fp-1, -0x1.1bb74abda520cp-55 },
    { 0x1.587d81f732fbbp-1, -0x1.5e5c9d8c5a95p-56 },
    { 0x1.5d58987169b18p-1, 0x1.0028e4bc5e7cap-57 },
    { 0x1.6220d115d7b8ep-1, -0x1.2b785350ee8c1p-57 },
    { 0x1.66d663923e087p-1, -0x1.6ea6febe8bbbap-56 },
    { 0x1.6b798920b3d99p-1, -0x1.a80386188c50ep-55 },
    { 0x1.700a7c5784634p-1, -0x1.8c34d25aadef6p-56 },
    { 0x1.748978fba8e0fp-1, 0x1.7b2a6165884a1p-59 },
    { 0x1.78f6bbd5d315ep-1, 0x1.406a08980374p-55 },
    { 0x1.7d528289fa093p-1, 0x1.560821e2f3aa9p-55 },
    { 0x1.819d0b7158a4dp-1, -0x1.bf76229d3b917p-56 },
    { 0x1.85d69576cc2c5p-1, 0x1.6b66e7fc8b8c3p-57 },
    { 0x1.89ff5ff57f1f8p-1, -0x1.55b9a5e177a1bp-55 },
    { 0x1.8e17aa99cc05ep-1, -0x1.ec182ab042f61p-56 },
    { 0x1.921fb54442d18p-1, 0x1.1a62633145c07p-55 },
};
/* tan(j / 64), j = 0..52 */
static const DD tan_j64[53] = {
    { 0x0p+0, 0x0p+0 },
    { 0x1.0005557778549p-6, -0x1.4792827ea2e3ep-60 },
    { 0x1.00155777aec08p-5, 0x1.5f48b25fa0262p-59 },
    { 0x1.80481036e4452p-5, 0x1.3d85e10c65fcep-60 },
    { 0x1.005577854df01p-4, -0x1.f35b10671bea1p-58 },
    { 0x1.40a71317603a9p-4, 0x1.e341cf23dfe5cp-58 },
    { 0x1.8121042019d39p-4, 0x1.e53de54163d36p-58 },
    { 0x1.c1cb884ae7ce3p-4, -0x1.91f3cfab70c67p-60 },
    { 0x1.01577af1511a5p-3, -0x1.fba60a478d2bp-59 },
    { 0x1.21e9e01751d9cp-3, -0x1.8f2e9b85cdb48p-60 },
    { 0x1.42a13df7bb968p-3, -0x1.981948de81acp-57 },
    { 0x1.6381f20021d08p-3, -0x1.9360ee39e7d86p-58 },
    { 0x1.84906f1132568p-3, 0x1.20efcd2f809c3p-60 },
    { 0x1.a5d13ffc776f5p-3, 0x1.b89182a3a38d7p-57 },
    { 0x1.c7490a1d1e12dp-3, 0x1.d2fc0e48d3694p-58 },
    { 0x1.e8fc900f0376bp-3, -0x1.b971a98dc7fbp-57 },
    { 0x1.05785a43c4c56p-2, -0x1.9c6bfe7769a3dp-58 },
    { 0x1.16953ea9fb257p-2, 0x1.06b03f377d8fp-59 },
    { 0x1.27d78b40b7704p-2, 0x1.f391de0df335dp-56 },
    { 0x1.3941ead97b329p-2, -0x1.736dee67c7385p-57 },
    { 0x1.4ad71ed51ce39p-2, -0x1.b8c42b22fff4bp-56 },
    { 0x1.5c9a01043014bp-2, -0x1.8a3aeeb99c243p-57 },
    { 0x1.6e8d85a6493e1p-2, -0x1.80e8ea578b238p-56 },
    { 0x1.80b4bd8b3bdd9p-2, 0x1.5a80279094351p-59 },
    { 0x1.9312d859bf8bp-2, -0x1.de9ddeb7d418p-57 },
    { 0x1.a5ab26ff403edp-2, -0x1.522f5c7d91fa7p-59 },
    { 0x1.b8811e4d009c3p-2, -0x1.2f8192327ea6bp-58 },
    { 0x1.cb9859c724099p-2, -0x1.923f8a8057bf7p-57 },
    { 0x1.def49eaab37a1p-2, 0x1.1e48c7a265428p-56 },
    { 0x1.f299df303cebbp-2, -0x1.925b4a577d0aap-58 },
    { 0x1.03461f08a685dp-1, -0x1.71d22a449a2eap-55 },
    { 0x1.0d68092bdb64ep-1, -0x1.9115b88532a0ap-55 },
    { 0x1.17b4f5bf3474ap-1, 0x1.0c5e59201e209p-55 },
    { 0x1.222f4af63cacdp-1, 0x1.5ffe451c2abd6p-56 },
    { 0x1.2cd98fea0ab88p-1, 0x1.bf004c33955cbp-57 },
    { 0x1.37b66f4018e8ep-1, -0x1.1899339e50c0ep-56 },
    { 0x1.42c8ba0e9537ap-1, -0x1.1817d3747956ap-56 },
    { 0x1.4e136b0504b5fp-1, -0x1.cfa9c233bbb31p-56 },
    { 0x1.5999a9e0f5129p-1, -0x1.ebf504ca1c5d4p-56 },
    { 0x1.655ecf3776ef1p-1, -0x1.a80657cbfeeb6p-55 },
    { 0x1.7166689d41efp-1, -0x1.f44ffce65ed2bp-55 },
    { 0x1.7db43d38b62cap-1, 0x1.489d3c731da14p-55 },
    { 0x1.8a4c52ca75a77p-1, 0x1.4d66e6bea4d61p-55 },
    { 0x1.9732f33b14612p-1, 0x1.c2d4507fd437ap-57 },
    { 0x1.a46cb2be6a0b2p-1, -0x1.29a64ecb1df2ep-56 },
    { 0x1.b1fe769f7154ep-1, 0x1.32aa55fd9947dp-56 },
    { 0x1.bfed7cca66b49p-1, 0x1.8d237cd4d9245p-55 },
    { 0x1.ce3f642e15af6p-1, -0x1.98cfacf28c6b2p-55 },
    { 0x1.dcfa36110eeecp-1, -0x1.f3cf665127fd2p-57 },
    { 0x1.ec24707bf6687p-1, 0x1.8cb6d1fadd1dap-55 },
    { 0x1.fbc511df5917fp-1, 0x1.4e6ef3dde2f07p-55 },
    { 0x1.05f1d310d7282p+0, -0x1.a71bbb015eecdp-54 },
    { 0x1.0e442aa4c1eap+0, -0x1.1f90dd92d21f9p-55 },
};
/* 2^(j / 64), j = -32..32 */
static const DD exp2_j64[65] = {
    { 0x1.6a09e667f3bcdp-1, -0x1.bdd3413b26456p-55 },
    { 0x1.6dfb23c651a2fp-1, -0x1.bbe3a683c88abp-58 },
    { 0x1.71f75e8ec5f74p-1, -0x1.16e4786887a99p-56 },
    { 0x1.75feb564267c9p-1, -0x1.0245957316dd3p-55 },
    { 0x1.7a11473eb0187p-1, -0x1.41577ee04992fp-56 },
    { 0x1.7e2f336cf4e62p-1, 0x1.05d02ba15797ep-57 },
    { 0x1.82589994cce13p-1, -0x1.d4c1dd41532d8p-55 },
    { 0x1.868d99b4492edp-1, -0x1.fc6f89bd4f6bap-55 },
    { 0x1.8ace5422aa0dbp-1, 0x1.6e9f156864b27p-55 },
    { 0x1.8f1ae99157736p-1, 0x1.5cc13a2e3976cp-56 },
    { 0x1.93737b0cdc5e5p-1, -0x1.75fc781b57ebcp-58 },
    { 0x1.97d829fde4e5p-1, -0x1.d185b7c1b85d1p-55 },
    { 0x1.9c49182a3f09p-1, 0x1.c7c46b071f2bep-57 },
    { 0x1.a0c667b5de565p-1, -0x1.359495d1cd533p-55 },
    { 0x1.a5503b23e255dp-1, -0x1.d2f6edb8d41e1p-55 },
    { 0x1.a9e6b5579fdbfp-1, 0x1.0fac90ef7fd31p-55 },
    { 0x1.ae89f995ad3adp-1, 0x1.7a1cd345dcc81p-55 },
    { 0x1.b33a2b84f15fbp-1, -0x1.2805e3084d708p-58 },
    { 0x1.b7f76f2fb5e47p-1, -0x1.5584f7e54ac3bp-57 },
    { 0x1.bcc1e904bc1d2p-1, 0x1.23dd07a2d9e84p-56 },
    { 0x1.c199bdd85529cp-1, 0x1.11065895048ddp-56 },
    { 0x1.c67f12e57d14bp-1, 0x1.2884dff483cadp-55 },
    { 0x1.cb720dcef9069p-1, 0x1.503cbd1e949dbp-57 },
    { 0x1.d072d4a07897cp-1, -0x1.cbc3743797a9cp-55 },
    { 0x1.d5818dcfba487p-1, 0x1.2ed02d75b3707p-56 },
    { 0x1.da9e603db3285p-1, 0x1.c2300696db532p-55 },
    { 0x1.dfc97337b9b5fp-1, -0x1.1a5cd4f184b5cp-55 },
    { 0x1.e502ee78b3ff6p-1, 0x1.39e8980a9cc8fp-56 },
    { 0x1.ea4afa2a490dap-1, -0x1.e9c23179c2893p-55 },
    { 0x1.efa1bee615a27p-1, 0x1.dc7f486a4b6bp-55 },
    { 0x1.f50765b6e454p-1, 0x1.9d3e12dd8a18bp-55 },
    { 0x1.fa7c1819e90d8p-1, 0x1.74853f3a5931ep-56 },
    { 0x1p+0, 0x0p+0 },
    { 0x1.02c9a3e778061p+0, -0x1.19083535b085dp-56 },
    { 0x1.059b0d3158574p+0, 0x1.d73e2a475b465p-55 },
    { 0x1.0874518759bc8p+0, 0x1.186be4bb284ffp-57 },
    { 0x1.0b5586cf9890fp+0, 0x1.8a62e4adc610bp-54 },
    { 0x1.0e3ec32d3d1a2p+0, 0x1.03a1727c57b53p-59 },
    { 0x1.11301d0125b51p+0, -0x1.6c51039449b3ap-54 },
    { 0x1.1429aaea92dep+0, -0x1.32fbf9af1369ep-54 },
    { 0x1.172b83c7d517bp+0, -0x1.19041b9d78a76p-55 },
    { 0x1.1a35beb6fcb75p+0, 0x1.e5b4c7b4968e4p-55 },
    { 0x1.1d4873168b9aap+0, 0x1.e016e00a2643cp-54 },
    { 0x1.2063b88628cd6p+0, 0x1.dc775814a8495p-55 },
    { 0x1.2387a6e756238p+0, 0x1.9b07eb6c70573p-54 },
    { 0x1.26b4565e27cddp+0, 0x1.2bd339940e9d9p-55 },
    { 0x1.29e9df51fdee1p+0, 0x1.612e8afad1255p-55 },
    { 0x1.2d285a6e4030bp+0, 0x1.0024754db41d5p-54 },
    { 0x1.306fe0a31b715p+0, 0x1.6f46ad23182e4p-55 },
    { 0x1.33c08b26416ffp+0, 0x1.32721843659a6p-54 },
    { 0x1.371a7373aa9cbp+0, -0x1.63aeabf42eae2p-54 },
    { 0x1.3a7db34e59ff7p+0, -0x1.5e436d661f5e3p-56 },
    { 0x1.3dea64c123422p+0, 0x1.ada0911f09ebcp-55 },
    { 0x1.4160a21f72e2ap+0, -0x1.ef3691c309278p-58 },
    { 0x1.44e086061892dp+0, 0x1.89b7a04ef80dp-59 },
    { 0x1.486a2b5c13cdp+0, 0x1.3c1a3b69062fp-56 },
    { 0x1.4bfdad5362a27p+0, 0x1.d4397afec42e2p-56 },
    { 0x1.4f9b2769d2ca7p+0, -0x1.4b309d25957e3p-54 },
    { 0x1.5342b569d4f82p+0, -0x1.07abe1db13cadp-55 },
    { 0x1.56f4736b527dap+0, 0x1.9bb2c011d93adp-54 },
    { 0x1.5ab07dd485429p+0, 0x1.6324c054647adp-54 },
    { 0x1.5e76f15ad2148p+0, 0x1.ba6f93080e65ep-54 },
    { 0x1.6247eb03a5585p+0, -0x1.383c17e40b497p-54 },
    { 0x1.6623882552225p+0, -0x1.bb60987591c34p-54 },
    { 0x1.6a09e667f3bcdp+0, -0x1.bdd3413b26456p-54 },
};
static const DD LN2 = { 0x1.62e42fefa39efp-1, 0x1.abc9e3b39803fp-56 };
static const DD PI = { 0x1.921fb54442d18p+1, 0x1.1a62633145c07p-53 };
static const DD PI_2 = { 0x1.921fb54442d18p+0, 0x1.1a62633145c07p-54 };
static const DD THIRD = { 0x1.5555555555555p-2, 0x1.5555555555555p-56 };
static const DD FIFTH = { 0x1.999999999999ap-3, -0x1.999999999999ap-57 };
static const DD SEVENTH = { 0x1.2492492492492p-3, 0x1.2492492492492p-57 };
static const DD T5 = { 0x1.1111111111111p-3, 0x1.1111111111111p-59 };
static const DD T7 = { 0x1.ba1ba1ba1ba1cp-5, -0x1.7917917917918p-59 };
/* the bits of 2/pi after the binary point, 32 per word, most significant first */
static const uint32_t two_over_pi[64] = {
    0xa2f9836e, 0x4e441529, 0xfc2757d1, 0xf534ddc0, 0xdb629599, 0x3c439041, 0xfe5163ab, 0xdebbc561,
    0xb7246e3a, 0x424dd2e0, 0x06492eea, 0x09d1921c, 0xfe1deb1c, 0xb129a73e, 0xe88235f5, 0x2ebb4484,
    0xe99c7026, 0xb45f7e41, 0x3991d639, 0x835339f4, 0x9c845f8b, 0xbdf9283b, 0x1ff897ff, 0xde05980f,
    0xef2f118b, 0x5a0a6d1f, 0x6d367ecf, 0x27cb09b7, 0x4f463f66, 0x9e5fea2d, 0x7527bac7, 0xebe5f17b,
    0x3d0739f7, 0x8a5292ea, 0x6bfb5fb1, 0x1f8d5d08, 0x56033046, 0xfc7b6bab, 0xf0cfbc20, 0x9af4361d,
    0xa9e39161, 0x5ee61b08, 0x6599855f, 0x14a06840, 0x8dffd880, 0x4d732731, 0x06061556, 0xca73a8c9,
    0x60e27bc0, 0x8c6b47c4, 0x19c367cd, 0xdce8092a, 0x8359c476, 0x8b961ca6, 0xddaf44d1, 0x5719053e,
    0xa5ff0705, 0x3f7e33e8, 0x32c2de4f, 0x98327dbb, 0xc33d26ef, 0x6b1e5ef8, 0x9f3a1f35, 0xcaf27f1d,
};

static inline DD two_sum(double a, double b)
{
    double s = a + b, bb = s - a;
    DD r = { s, (a - (s - bb)) + (b - bb) };
    return r;
}
static inline DD fast_two_sum(double a, double b)   /* |a| >= |b| (or a = 0) */
{
    double s = a + b;
    DD r = { s, b - (s - a) };
    return r;
}
static inline void split(double a, double* h, double* l)
{
    double t = 134217729.0 * a;   /* 2^27 + 1 */
    *h = t - (t - a);
    *l = a - *h;
}
static inline DD two_prod(double a, double b)   /* exact (no fused multiply-add: Dekker) */
{
    double p = a * b, ah, al, bh, bl;
    split(a, &ah, &al);
    split(b, &bh, &bl);
    DD r = { p, ((ah * bh - p) + ah * bl + al * bh) + al * bl };
    return r;
}
static inline DD dd_neg(DD a) { DD r = { -a.hi, -a.lo }; return r; }
static inline DD dd_add(DD a, DD b)
{
    DD s = two_sum(a.hi, b.hi), t = two_sum(a.lo, b.lo);
    s.lo += t.hi;
    s = fast_two_sum(s.hi, s.lo);
    s.lo += t.lo;
    return fast_two_sum(s.hi, s.lo);
}
static inline DD dd_sub(DD a, DD b) { return dd_add(a, dd_neg(b)); }
static inline DD dd_add_d(DD a, double b)
{
    DD s = two_sum(a.hi, b);
    s.lo += a.lo;
    return fast_two_sum(s.hi, s.lo);
}
static inline DD dd_mul(DD a, DD b)
{
    DD p = two_prod(a.hi, b.hi);
    p.lo += a.hi * b.lo + a.lo * b.hi;
    return fast_two_sum(p.hi, p.lo);
}
static inline DD dd_mul_d(DD a, double b)
{
    DD p = two_prod(a.hi, b);
    p.lo += a.lo * b;
    return fast_two_sum(p.hi, p.lo);
}
static inline DD dd_div(DD a, DD b)
{
    double q1 = a.hi / b.hi, q2, q3;
    DD r = dd_sub(a, dd_mul_d(b, q1));
    q2 = r.hi / b.hi;
    r = dd_sub(r, dd_mul_d(b, q2));
    q3 = r.hi / b.hi;
    return dd_add_d(fast_two_sum(q1, q2), q3);
}
static inline DD dd_sqrt(DD a)   /* a > 0 */
{
    double s = __builtin_sqrt(a.hi);   /* IEEE square root: correctly rounded everywhere */
    DD e = two_prod(s, s);
    return fast_two_sum(s, (((a.hi - e.hi) - e.lo) + a.lo) / (2 * s));
}
static inline DD dd_d(double a) { DD r = { a, 0 }; return r; }

/* the float nearest to a.hi + a.lo (ties to even): (float)a.hi, unless a.hi lies exactly between two floats and a.lo
   decides */
static float dd_to_float(DD a)
{
    float r = (float)a.hi;
    double d = a.hi - (double)r;
    if (d != 0 && a.lo != 0 && !__builtin_isinf(r)) {
        /* the other neighbour of a.hi: one step from r towards it */
        uint32_t ur = asu(r);
        float o = (ur & 0x7fffffff) == 0 ? asf(d > 0 ? 1u : 0x80000001u) : asf(ur + (((d > 0) == !(ur >> 31)) ? 1u : -1u));
        if (a.hi - (double)o == -d && (d > 0) == (a.lo > 0)) r = o;
    }
    return r;
}

/* atan(q) for q in [0, 1] (slightly more allowed): atan(k/64) + atan((q - c) / (1 + q c)), the series to t^17 */
static DD atan_unit(DD q)
{
    if (q.hi < 0x1p-30) return dd_add_d(q, q.hi * q.hi * q.hi * (-1.0 / 3));
    int k = (int)(q.hi * 64.0 + 0.5);
    DD t = q;
    if (k) {
        double c = k / 64.0;
        t = dd_div(dd_add_d(q, -c), dd_add_d(dd_mul_d(q, c), 1.0));
    }
    DD t2 = dd_mul(t, t);
    double x2 = t2.hi;
    double s = 1.0 / 9 + x2 * (-1.0 / 11 + x2 * (1.0 / 13 + x2 * (-1.0 / 15 + x2 * (1.0 / 17))));
    DD p = dd_sub(dd_mul_d(t2, s), SEVENTH);
    p = dd_add(dd_mul(t2, p), FIFTH);
    p = dd_sub(dd_mul(t2, p), THIRD);
    DD r = dd_add(t, dd_mul(dd_mul(t, t2), p));
    return k ? dd_add(atan_k64[k], r) : r;
}

/* atan2(y, x) for y, x >= 0, not both 0: in [0, pi/2] */
static DD atan2_pos(DD y, DD x)
{
    if (y.hi <= x.hi) return atan_unit(dd_div(y, x));
    return dd_sub(PI_2, atan_unit(dd_div(x, y)));
}

/* atan2 of two floats, the quadrants and special values of C99 Annex F; *exact the result when it is a constant */
static int atan2_special(float y, float x, DD* r)
{
    uint32_t uy = asu(y) & 0x7fffffff, ux = asu(x) & 0x7fffffff;
    int xneg = asu(x) >> 31;
    if (uy == 0) { *r = xneg ? PI : dd_d(0); return 1; }
    if (ux == 0) { *r = PI_2; return 1; }
    if (uy == 0x7f800000) {
        if (ux == 0x7f800000) *r = xneg ? dd_sub(PI, dd_mul_d(PI_2, 0.5)) : dd_mul_d(PI_2, 0.5);
        else *r = PI_2;
        return 1;
    }
    if (ux == 0x7f800000) { *r = xneg ? PI : dd_d(0); return 1; }
    return 0;
}
static DD atan2_dd(float y, float x)   /* |atan2(y, x)|; the sign is y's */
{
    DD r;
    if (atan2_special(y, x, &r)) return r;
    r = atan2_pos(dd_d(fabs_((double)y)), dd_d(fabs_((double)x)));
    return asu(x) >> 31 ? dd_sub(PI, r) : r;
}
static inline float with_sign(float r, uint32_t sign) { return asf(asu(r) | (sign & 0x80000000)); }

float pm_atan2f(float y, float x)
{
    if (isnanf_(x) || isnanf_(y)) return nan2f(y, x);
    return with_sign(dd_to_float(atan2_dd(y, x)), asu(y));
}

/* the x87 rounding: to a 64-bit significand (ties to even), then to double, then to float */
static DD dd_to_x87(DD a)   /* a (normalized, |a| > 2^-900) rounded to a 64-bit significand, ties to even */
{
    if (a.hi == 0) return a;
    uint64_t b = asu64(a.hi);
    int e = (int)(b >> 52 & 0x7ff) - 1023;
    if ((b & 0xfffffffffffffull) == 0 && (a.lo < 0) != (a.hi < 0)) e--;   /* just below a power of two */
    double ulp = asd((uint64_t)(e - 63 + 1023) << 52);   /* 2^(e-63): a.hi is a multiple of it */
    double k = (a.lo / ulp + 0x1.8p52) - 0x1.8p52;       /* a.lo / ulp (exact, |.| < 2^11) to the nearest integer, ties to even */
    return fast_two_sum(a.hi, k * ulp);
}
static float dd_to_x87_double_float(DD a)
{
    DD r = dd_to_x87(a);
    return (float)(r.hi + r.lo);   /* (r.hi already is r rounded to double) */
}

float pm_atan2_x87(float y, float x)
{
    if (isnanf_(x) || isnanf_(y)) return nan2f(y, x);
    return with_sign(dd_to_x87_double_float(atan2_dd(y, x)), asu(y));
}

float pm_atanf(float x)
{
    uint32_t u = asu(x) & 0x7fffffff;
    if (u > 0x7f800000) return quietf(x);
    if (u == 0x7f800000) return with_sign(dd_to_float(PI_2), asu(x));
    DD a = dd_d(fabs_((double)x)), r = u <= 0x3f800000 ? atan_unit(a) : dd_sub(PI_2, atan_unit(dd_div(dd_d(1.0), a)));
    return with_sign(dd_to_float(r), asu(x));
}

static DD one_minus_sq(float x)   /* 1 - x^2: x^2 is exact in double */
{
    double x2 = (double)x * x;
    return two_sum(1.0, -x2);
}

float pm_asinf(float x)
{
    uint32_t u = asu(x) & 0x7fffffff;
    if (u > 0x3f800000) return invalidf(x);
    if (u == 0) return x;
    DD a = dd_d(fabs_((double)x)), r = u == 0x3f800000 ? PI_2 : atan2_pos(a, dd_sqrt(one_minus_sq(x)));
    return with_sign(dd_to_float(r), asu(x));
}

float pm_acosf(float x)
{
    uint32_t u = asu(x) & 0x7fffffff;
    if (u > 0x3f800000) return invalidf(x);
    if (u == 0x3f800000) return asu(x) >> 31 ? dd_to_float(PI) : 0.0f;
    DD a = dd_d(fabs_((double)x)), r = u == 0 ? PI_2 : atan2_pos(dd_sqrt(one_minus_sq(x)), a);
    return dd_to_float(asu(x) >> 31 ? dd_sub(PI, r) : r);
}

/* x - k pi/2 (|.| <= pi/4 + a little) and k mod 4, for |x| >= pi/4: x * 2/pi in fixed point from 2/pi's bits */
static DD reduce_pio2(float xf, int* kq)
{
    uint32_t u = asu(xf) & 0x7fffffff, m = (u & 0x7fffff) | 0x800000;
    int s = (int)(u >> 23) - 127 - 23;          /* |x| = m 2^s */
    int i0 = s - 1 > 1 ? s - 1 : 1;             /* bits of 2/pi before i0 add multiples of 4 */
    uint32_t w[7], p[9] = { 0 };
    /* w: 2/pi's bits i0 .. i0+223 (bit i is 2^-i), most significant word first */
    for (int j = 0; j < 7; j++) {
        int b = i0 - 1 + 32 * j, wi = b >> 5, off = b & 31;
        w[j] = off ? (two_over_pi[wi] << off) | (two_over_pi[wi + 1] >> (32 - off)) : two_over_pi[wi];
    }
    /* p = m * w (little-endian words): |x| 2/pi = p 2^(s - i0 - 223) */
    uint64_t c = 0;
    for (int j = 6; j >= 0; j--) {
        c += (uint64_t)m * w[j];
        p[6 - j] = (uint32_t)c;
        c >>= 32;
    }
    p[7] = (uint32_t)c;
    int F = i0 + 223 - s;                        /* fraction bits: 224 - 1 .. 248 */
    /* integer part mod 4: bits F, F+1 */
    int k = (int)((p[F >> 5] >> (F & 31) | (uint64_t)p[(F >> 5) + 1] << (32 - (F & 31))) & 3);
    if (!(F & 31)) k = p[F >> 5] & 3;
    /* the fraction's top 192 bits (bits F-1 .. F-192), most significant word first */
    uint32_t f[6];
    for (int j = 0; j < 6; j++) {
        int lo = F - 32 * (j + 1);                 /* the lowest bit of word j */
        int wi = lo >> 5, off = lo & 31;
        f[j] = off ? (p[wi] >> off) | (p[wi + 1] << (32 - off)) : p[wi];
    }
    int neg = f[0] >> 31;                         /* fraction >= 1/2: take it - 1, the next k */
    if (neg) {
        k = (k + 1) & 3;
        uint64_t b = 1;                            /* f = 2^192 - f */
        for (int j = 5; j >= 0; j--) { b += (uint32_t)~f[j]; f[j] = (uint32_t)b; b >>= 32; }
    }
    DD fr = two_sum((double)f[0] * 0x1p-32, (double)f[1] * 0x1p-64);
    for (int j = 2; j < 6; j++) fr = dd_add_d(fr, (double)f[j] * ((j == 2) ? 0x1p-96 : (j == 3) ? 0x1p-128 : (j == 4) ? 0x1p-160 : 0x1p-192));
    DD r = dd_mul(fr, PI_2);
    if (neg) r = dd_neg(r);
    if (asu(xf) >> 31) { r = dd_neg(r); k = (4 - k) & 3; }
    *kq = k;
    return r;
}

/* tan(r) for |r| <= 0.82 (the reduced argument): tan(j/64) combined with the series of tan(r - j/64) */
static DD tan_dd(DD r)
{
    int neg = r.hi < 0;
    if (neg) r = dd_neg(r);
    int j = (int)(r.hi * 64.0 + 0.5);
    DD u = dd_add_d(r, -j / 64.0), u2 = dd_mul(u, u);
    double x2 = u2.hi;
    double s = 62.0 / 2835 + x2 * (1382.0 / 155925 + x2 * (21844.0 / 6081075 + x2 * (929569.0 / 638512875 + x2 * (6404582.0 / 10854718875))));
    DD p = dd_add(dd_mul_d(u2, s), T7);
    p = dd_add(dd_mul(u2, p), T5);
    p = dd_add(dd_mul(u2, p), THIRD);
    DD tu = dd_add(u, dd_mul(dd_mul(u, u2), p));
    DD t = j ? dd_div(dd_add(tan_j64[j], tu), dd_sub(dd_d(1.0), dd_mul(tan_j64[j], tu))) : tu;
    return neg ? dd_neg(t) : t;
}

float pm_tanf(float x)
{
    uint32_t u = asu(x) & 0x7fffffff;
    if (u >= 0x7f800000) return invalidf(x);
    if (u == 0) return x;
    if (u < 0x3f490fdb) return dd_to_float(tan_dd(dd_d((double)x)));   /* |x| < pi/4 */
    int k;
    DD r = reduce_pio2(x, &k), t = tan_dd(r);
    if (k & 1) t = dd_neg(dd_div(dd_d(1.0), t));   /* tan(r + pi/2) = -1 / tan(r) */
    return dd_to_float(t);
}

/* ---------------------------------------------------------------- doubles of the platform layer (sound) */

/* pow(2, y) as glibc i386 computes it (the x87): n = round(y), f = y - n, f2xm1(f) = 2^f - 1 (to 64 bits), + 1 (to
   64 bits), fscale by n, stored as a double; 2^f - 1 in double-double. For |y| < 1000 (the sound driver's pitches:
   |y| < 64). Equal to the i686 libm for all of the driver's note pitches; of its 1.07e9 pitch bends 2687 differ in the
   last bit, where the x87's f2xm1 itself is not correctly rounded (docs/ARCHITECTURE.md). */
double pm_exp2(double y)
{
    if (!(y > -1000.0 && y < 1000.0)) return y != y ? y + y : y > 0 ? __builtin_inf() : 0.0;
    double n = (y + 0x1.8p52) - 0x1.8p52;                 /* the nearest integer (ties to even: frndint) */
    double f = y - n;                                     /* exact, |f| <= 1/2 */
    int j = (int)((f * 64.0 + 0x1.8p52) - 0x1.8p52);      /* |j| <= 32 */
    double g = f - j / 64.0;                              /* exact, |g| <= 1/128 */
    DD u = dd_mul_d(LN2, g);                              /* 2^g = e^u, |u| < 0.0055 */
    double x = u.hi;
    double s = 1.0 / 120 + x * (1.0 / 720 + x * (1.0 / 5040 + x * (1.0 / 40320 + x * (1.0 / 362880 + x * (1.0 / 3628800 + x / 39916800)))));
    DD p = dd_add(dd_mul_d(u, s), dd_div(dd_d(1.0), dd_d(24.0)));
    p = dd_add(dd_mul(u, p), dd_div(dd_d(1.0), dd_d(6.0)));
    p = dd_add_d(dd_mul(u, p), 0.5);
    p = dd_add_d(dd_mul(u, p), 1.0);
    DD em1 = dd_mul(u, p);                                /* e^u - 1 */
    /* 2^f - 1 = (T - 1) + T (e^u - 1), T = 2^(j/64) */
    DD t = exp2_j64[j + 32], v = j ? dd_add(dd_add_d(t, -1.0), dd_mul(t, em1)) : em1;
    if (f == 0) v = dd_d(0);
    v = dd_to_x87(dd_add_d(dd_to_x87(v), 1.0));          /* f2xm1, then + 1 */
    int e = (int)n;                                       /* fscale: times 2^e in two steps (no overflow of the factor) */
    double h = (v.hi + v.lo) * asd((uint64_t)(1023 + e / 2) << 52);
    return h * asd((uint64_t)(1023 + e - e / 2) << 52);
}

/* cos(x) in double-double, rounded once, for |x| < 2^20 (the ADX filter's argument: < 52): r = x - k pi/2, then the
   half-angle tangent t: cos r = (1 - t^2) / (1 + t^2), sin r = 2t / (1 + t^2) */
double pm_cos(double x)
{
    if (!(fabs_(x) < 0x1p20)) return x != x ? x + x : asd(0xfff8000000000000ull);
    double k = (x * 0x1.45f306dc9c883p-1 + 0x1.8p52) - 0x1.8p52;   /* round(x 2/pi) */
    DD pk = two_prod(k, PI_2.hi);
    DD r = dd_sub(dd_sub(dd_d(x), pk), dd_d(k * PI_2.lo));
    DD t = tan_dd(dd_mul_d(r, 0.5)), t2 = dd_mul(t, t), d = dd_add_d(t2, 1.0), v;
    int q = (int)((int64_t)k & 3);
    if (q & 1) v = dd_div(dd_mul_d(t, 2.0), d);              /* sin r */
    else v = dd_div(dd_sub(dd_d(1.0), t2), d);              /* cos r */
    if (q == 1 || q == 2) v = dd_neg(v);
    return v.hi + v.lo;
}

/* ---------------------------------------------------------------- pc_stable_sort: merge sort, equal elements in their order */

static void merge_sort(char* a, char* t, size_t n, size_t size, int (*cmp)(const void*, const void*))
{
    if (n < 2) return;
    size_t h = n / 2, i = 0, j = h, k = 0;
    merge_sort(a, t, h, size, cmp);
    merge_sort(a + h * size, t, n - h, size, cmp);
    while (i < h && j < n) {
        size_t s = cmp(a + j * size, a + i * size) < 0 ? j++ : i++;   /* the left one on a tie */
        memcpy(t + k++ * size, a + s * size, size);
    }
    memcpy(t + k * size, a + i * size, (h - i) * size);
    k += h - i;
    memcpy(t + k * size, a + j * size, (n - j) * size);
    memcpy(a, t, n * size);
}

void pc_stable_sort(void* base, size_t n, size_t size, int (*cmp)(const void*, const void*))
{
    char* t = n > 1 ? malloc(n * size) : NULL;
    if (!t) { if (n > 1) qsort(base, n, size, cmp); return; }   /* (no memory: unstable, as glibc's then) */
    merge_sort(base, t, n, size, cmp);
    free(t);
}
