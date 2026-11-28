/* pc_math_consts.c: the double-double constants of pc/src/host/pc_math.c, from MPFR at 400 bits (hi the value rounded
   to nearest, lo the rest rounded to nearest). A development tool, not built: cc pc_math_consts.c -lmpfr -lgmp */
#include <mpfr.h>
#include <stdio.h>
#include <stdint.h>
static void dd(mpfr_t v, double* hi, double* lo)
{
    mpfr_t t; mpfr_init2(t, 400);
    *hi = mpfr_get_d(v, MPFR_RNDN);
    mpfr_sub_d(t, v, *hi, MPFR_RNDN);
    *lo = mpfr_get_d(t, MPFR_RNDN);
    mpfr_clear(t);
}
static void pr(const char* name, mpfr_t v)
{
    double h, l; dd(v, &h, &l);
    printf("static const DD %s = { %a, %a };\n", name, h, l);
}
int main(void)
{
    mpfr_t v, w; mpfr_init2(v, 400); mpfr_init2(w, 400);
    double h, l;
    printf("/* atan(k / 64), k = 0..64 */\nstatic const DD atan_k64[65] = {\n");
    for (int k = 0; k <= 64; k++) { mpfr_set_ui(v, k, MPFR_RNDN); mpfr_div_ui(v, v, 64, MPFR_RNDN); mpfr_atan(v, v, MPFR_RNDN); dd(v, &h, &l); printf("    { %a, %a },\n", h, l); }
    printf("};\n/* tan(j / 64), j = 0..52 */\nstatic const DD tan_j64[53] = {\n");
    for (int j = 0; j <= 52; j++) { mpfr_set_ui(v, j, MPFR_RNDN); mpfr_div_ui(v, v, 64, MPFR_RNDN); mpfr_tan(v, v, MPFR_RNDN); dd(v, &h, &l); printf("    { %a, %a },\n", h, l); }
    printf("};\n");
    printf("/* 2^(j / 64), j = -32..32 */\nstatic const DD exp2_j64[65] = {\n");
    for (int j = -32; j <= 32; j++) { mpfr_set_si(v, j, MPFR_RNDN); mpfr_div_ui(v, v, 64, MPFR_RNDN); mpfr_exp2(v, v, MPFR_RNDN); dd(v, &h, &l); printf("    { %a, %a },\n", h, l); }
    printf("};\n");
    mpfr_const_log2(v, MPFR_RNDN); pr("LN2", v);
    mpfr_const_pi(v, MPFR_RNDN); pr("PI", v);
    mpfr_const_pi(v, MPFR_RNDN); mpfr_div_ui(v, v, 2, MPFR_RNDN); pr("PI_2", v);
    mpfr_set_ui(v, 1, MPFR_RNDN); mpfr_div_ui(v, v, 3, MPFR_RNDN); pr("THIRD", v);
    mpfr_set_ui(v, 1, MPFR_RNDN); mpfr_div_ui(v, v, 5, MPFR_RNDN); pr("FIFTH", v);
    mpfr_set_ui(v, 1, MPFR_RNDN); mpfr_div_ui(v, v, 7, MPFR_RNDN); pr("SEVENTH", v);
    mpfr_set_ui(v, 2, MPFR_RNDN); mpfr_div_ui(v, v, 15, MPFR_RNDN); pr("T5", v);
    mpfr_set_ui(v, 17, MPFR_RNDN); mpfr_div_ui(v, v, 315, MPFR_RNDN); pr("T7", v);
    /* 2/pi: 64 32-bit words after the binary point (2048 bits) */
    mpfr_set_prec(w, 2200); mpfr_const_pi(w, MPFR_RNDN); mpfr_ui_div(w, 2, w, MPFR_RNDN);
    printf("/* the bits of 2/pi after the binary point, 32 per word, most significant first */\nstatic const uint32_t two_over_pi[64] = {");
    for (int i = 0; i < 64; i++) {
        mpfr_mul_2ui(w, w, 32, MPFR_RNDN);
        uint32_t u = (uint32_t)mpfr_get_ui(w, MPFR_RNDZ);
        mpfr_sub_ui(w, w, u, MPFR_RNDN);
        printf("%s0x%08x,", i % 8 ? " " : "\n    ", u);
    }
    printf("\n};\n");
    return 0;
}
