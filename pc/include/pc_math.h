/*
 * The float functions the game computes with, with the results of the reference build (Linux i686, glibc 2.44) on
 * any architecture (pc/src/host/pc_math.c, docs/ARCHITECTURE.md "Determinism across architectures").
 *
 * RECVX_PORTABLE_MATH (on wherever the target is not x86; CMake -DRECVX_PORTABLE_MATH=ON forces it, as a test):
 * after <math.h>, this header then sends the libm names below to pc_math.c. pc_prelude.h includes it for the decomp
 * and the glue; the platform layer's game-side files include it themselves. The x86 builds keep calling their libm
 * (and njAtan2b the x87 fpatan), whose results these equal.
 */
#pragma once
#include <stdint.h>
#include <stdlib.h>   /* (qsort, __GLIBC__) */

#if !defined(__i386__) && !defined(__x86_64__) && !defined(RECVX_PORTABLE_MATH)
#define RECVX_PORTABLE_MATH 1
#endif

/* glibc's (ARM optimized-routines') algorithms, operation for operation: not correctly rounded, so the algorithm itself */
float pm_sinf(float x);
float pm_cosf(float x);
void  pm_sincosf(float x, float* s, float* c);
float pm_powf(float x, float y);
/* correctly rounded (glibc's are, from CORE-MATH; i686's atan2f misses rare hard cases: pc_math.c) */
float pm_tanf(float x);
float pm_asinf(float x);
float pm_acosf(float x);
float pm_atanf(float x);
float pm_atan2f(float y, float x);
/* atan2 of floats as the x87 fpatan computes it, rounded to double, then to float (njAtan2b; glibc i386's atan2) */
float pm_atan2_x87(float y, float x);
/* doubles of the sound code, correctly rounded but for values within 2^-100 of a rounding boundary (pc_math.c) */
double pm_exp2(double y);
double pm_cos(double x);

/* float -> int32 as x86's cvttss2si: truncated; INT32_MIN for NaN and for everything outside the int32 range (C leaves
   that undefined; ARM's fcvtzs saturates instead) */
static inline int32_t pm_ftoi(float f)
{
    return f >= -2147483648.0f && f < 2147483648.0f ? (int32_t)f : INT32_MIN;
}
/* float -> uint32 as the i686 build converts (GCC's sequence around cvttss2si): below 2^31 (a negative value too: x86
   wraps it, ARM's fcvtzu gives 0) and NaN the int32 conversion's bits, from 2^31 on those of f - 2^31 with the top bit */
static inline uint32_t pm_ftou(float f)
{
    return !(f >= 2147483648.0f) ? (uint32_t)pm_ftoi(f) : (uint32_t)pm_ftoi(f - 2147483648.0f) ^ 0x80000000u;
}

/* (not math, the other C library dependence of results) qsort with a stable order of equal elements, as glibc's
   (a merge sort); the C libraries of Windows, Android and Apple sort equal elements in an order of their own.
   pc_sort: glibc's qsort where that is the C library, else pc_stable_sort. For comparators with ties. */
void pc_stable_sort(void* base, size_t n, size_t size, int (*cmp)(const void*, const void*));
#ifdef __GLIBC__
#define pc_sort qsort
#else
#define pc_sort pc_stable_sort
#endif

#ifdef RECVX_PORTABLE_MATH
#define sinf pm_sinf
#define cosf pm_cosf
#define sincosf pm_sincosf
#define tanf pm_tanf
#define asinf pm_asinf
#define acosf pm_acosf
#define atanf pm_atanf
#define atan2f pm_atan2f
#define powf pm_powf
#define PM_POW2(y) pm_exp2(y)   /* pow(2.0, y) */
#define PM_COS(x) pm_cos(x)
#define PM_FTOI(f) pm_ftoi(f)   /* (int)f where f may be out of range */
#define PM_FTOU(f) pm_ftou(f)   /* (unsigned int)f where f may be negative */
#define PM_FTON(f) pm_ftoi(f)   /* f assigned to a narrower integer (unsigned char, ...): the int32 conversion's low bits */
#else
#define PM_POW2(y) pow(2.0, (y))
#define PM_COS(x) cos(x)
#define PM_FTOI(f) ((int)(f))
#define PM_FTOU(f) ((unsigned int)(f))
#define PM_FTON(f) (f)          /* (x86: the implicit conversion, as compiled before) */
#endif
