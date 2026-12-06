/* HD pack DDS files (pc/src/gs/hdpack.c, GL stubbed) under AddressSanitizer + UBSan (review 8, the render reviewer's harness):
   random headers (every block format, sizes around the powers of two, mip chains, files cut around the chain's ends)
   through pc_dds_parse, dds_decode_all, upload_dds / upload_decoded and the content check.
   usage: fuzz_dds <iterations> [seed] */
#include <SDL3/SDL.h>
static void* my_gpa(const char* n);
#define SDL_GL_GetProcAddress my_gpa
#include "../src/gs/hdpack.c"
HostConfig g_config;
int g_gles = 1;
uint8_t gs_mem[GS_MEM_SIZE];
PFN_glGenTextures gl_GenTextures;
PFN_glBindTexture gl_BindTexture;
PFN_glPixelStorei gl_PixelStorei;
PFN_glTexImage2D gl_TexImage2D;
PFN_glTexParameteri gl_TexParameteri;
PFN_glFinish gl_Finish;
int gs_gl_has_ext(const char* name) { (void)name; return 0; }
void host_log(const char* fmt, ...) { (void)fmt; }
void crash_thread_init(void) {}
FILE* pc_fopen(const char* p, const char* m) { (void)p; (void)m; return NULL; }
void gs_tex_delete(unsigned int t) { (void)t; }
uint32_t gs_pixel_addr(int psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) { return 0; }
uint32_t gs_read_pixel(int psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) { return 0; }
void gs_decode_texture(uint64_t tex0, uint64_t texa, uint32_t w, uint32_t h, uint32_t* out) {}
void gs_get_palette(uint64_t tex0, uint64_t texa, uint32_t* out, int n) {}
void hdcensus_start(void) {}
const HdcKey* hdcensus_room(int room, int* n, int* nhold) { return NULL; }
const HdcKey* hdcensus_global(int* n) { return NULL; }
const HdcKey* hdcensus_spawned(int* n) { return NULL; }
int hdcensus_originals(const HdcKey* want, int n, void (*done)(const HdcKey*, uint32_t*, uint32_t, uint32_t)) { return 0; }

static int rowlen; static volatile uint8_t sink;
static void GLAPIENTRY gen(GLsizei n, GLuint* t) { *t = 1; }
static void GLAPIENTRY bind_(GLenum a, GLuint b) {}
static void GLAPIENTRY ps(GLenum p, GLint v) { if (p == 0x0CF2) rowlen = v; }
static void GLAPIENTRY tp(GLenum a, GLenum b, GLint c) {}
static void GLAPIENTRY ti(GLenum t, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void* px)
{ size_t rl = rowlen ? rowlen : w; const uint8_t* p = px; sink ^= p[0]; sink ^= p[((size_t)h - 1) * rl * 4 + (size_t)w * 4 - 1]; }
static void GLAPIENTRY cti_(GLenum t, GLint l, GLenum f, GLsizei w, GLsizei h, GLint b, GLsizei sz, const void* px)
{ const uint8_t* p = px; sink ^= p[0]; sink ^= p[sz - 1]; }
static void* my_gpa(const char* n) { return (void*)cti_; }

static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }
static uint32_t dim(void)
{
    switch (rnd() % 8) {
    case 0: return rnd();
    case 1: return 8192 - rnd() % 4;
    case 2: return 1u << (rnd() % 14);
    case 3: return (1u << (rnd() % 14)) + 4 - rnd() % 9;
    default: return 1 + rnd() % 300;
    }
}
int main(int argc, char** argv)
{
    long iters = argc > 1 ? atol(argv[1]) : 100000, ok = 0, dec = 0;
    static char nm[] = "x/0-0.dds";
    if (argc > 2) rs = strtoull(argv[2], 0, 0);
    names = nm; root_len = 2;
    gl_GenTextures = gen; gl_BindTexture = bind_; gl_PixelStorei = ps; gl_TexImage2D = ti; gl_TexParameteri = tp;
    for (long it = 0; it < iters; it++) {
        uint8_t h[148] = { 0 };
        static const char* fcc[] = { "DXT1", "DXT3", "DXT5", "DX10", "ABCD" };
        static const uint32_t dx[] = { 71, 72, 74, 75, 77, 78, 98, 99, 28, 29, 87, 88, 91, 0, 1 };
        uint32_t w = dim(), hh = dim(), mips = rnd() % 4 ? rnd() % 16 : rnd(), flags, d10 = dx[rnd() % 15];
        PcDds x;
        uint64_t n;
        uint8_t* buf;
        memcpy(h, "DDS ", 4); memcpy(h + 12, &hh, 4); memcpy(h + 16, &w, 4); memcpy(h + 28, &mips, 4);
        flags = rnd() % 5 ? 4 : 0x40; memcpy(h + 80, &flags, 4); memcpy(h + 84, fcc[rnd() % 5], 4);
        { uint32_t bpp = 32, rm = rnd() & 1 ? 0xFF : 0xFF0000; memcpy(h + 88, &bpp, 4); memcpy(h + 92, &rm, 4); }
        memcpy(h + 128, &d10, 4);
        if (!pc_dds_parse(h, 148, (uint64_t)-1 >> 1, &x)) continue;   /* header plausible at all */
        {   /* a file size around the chain's boundaries */
            uint64_t full = x.off, l0 = x.off + pc_dds_level(&x, 0);
            for (uint32_t k = 0; k < x.mips; k++) full += pc_dds_level(&x, k);
            switch (rnd() % 4) { case 0: n = full; break; case 1: n = l0 + rnd() % (full - l0 + 1); break; case 2: n = full + rnd() % 64; break; default: n = l0 - (rnd() % 2); }
        }
        if (n > (96u << 20) || n < 148) continue;
        buf = malloc(n);
        for (uint64_t i = 0; i < n; i += 61) buf[i] = (uint8_t)rnd();
        memcpy(buf, h, 148);
        if (!pc_dds_parse(buf, n, n, &x)) { free(buf); continue; }
        ok++;
        SDL_SetAtomicInt(&cpu_bc13, rnd() & 1); SDL_SetAtomicInt(&cpu_bc7, rnd() & 1);
        if (cpu_decoded(&x)) {
            size_t dn; uint64_t want = decoded_bytes(&x); uint8_t* o; uint32_t b;
            if (want <= PC_HD_MAX_BYTES && (o = dds_decode_all(buf, n, &dn))) {
                dec++;
                if (dn > want) { printf("OVER dn %zu > %llu (%ux%u m%u)\n", dn, (unsigned long long)want, x.w, x.h, x.mips); return 1; }
                upload_decoded(o, &b); free(o);
            }
        } else { uint32_t b; upload_dds(buf, n, &b); }
        {   /* content check on a small original */
            Entry e = { 0 };
            int bl;
            e.ow = 1 << (rnd() % 6); e.oh = 1 << (rnd() % 6);
            e.orig = calloc((size_t)e.ow * e.oh, 4);
            if ((uint64_t)x.w * x.h <= (1u << 22)) check_grid(&e, buf, n, rnd() & 1 ? CHECK_GRID : 0, &bl);
            free(e.orig);
        }
        free(buf);
    }
    printf("iters %ld parsed %ld decoded %ld\n", iters, ok, dec);
    return 0;
}
