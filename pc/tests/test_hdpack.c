/* HD textures decoded on the CPU (pc/src/gs/hdpack.c dds_decode_all: OpenGL ES without S3TC / BPTC): larger than
   CPU_MAX_TEXELS, taken from the file's first level that fits or box-filtered down to it; the header written for
   upload_decoded and the byte counts the loader reserves (decoded_bytes) match what is made. Synthetic BC1 files. */
#include "../src/gs/hdpack.c"
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

/* the stubs hdpack.c needs (no GL, no GS memory: only the DDS path is run) */
HostConfig g_config;
int g_gles = 1;
uint8_t gs_mem[GS_MEM_SIZE];
PFN_glGenTextures gl_GenTextures;
PFN_glBindTexture gl_BindTexture;
PFN_glPixelStorei gl_PixelStorei;
PFN_glTexImage2D gl_TexImage2D;
PFN_glTexParameteri gl_TexParameteri;
int gs_gl_has_ext(const char* name) { (void)name; return 0; }
void host_log(const char* fmt, ...) { (void)fmt; }
void crash_thread_init(void) {}
FILE* pc_fopen(const char* p, const char* m) { (void)p; (void)m; return NULL; }
void gs_tex_delete(unsigned int t) { (void)t; }
uint32_t gs_pixel_addr(int psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) { (void)psm; (void)bp; (void)bw; (void)x; (void)y; return 0; }
uint32_t gs_read_pixel(int psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) { (void)psm; (void)bp; (void)bw; (void)x; (void)y; return 0; }
void gs_decode_texture(uint64_t tex0, uint64_t texa, uint32_t w, uint32_t h, uint32_t* out) { (void)tex0; (void)texa; (void)w; (void)h; (void)out; }
void gs_get_palette(uint64_t tex0, uint64_t texa, uint32_t* out, int n) { (void)tex0; (void)texa; (void)out; (void)n; }

/* a DXT1 DDS of w x h with `mips` levels; block (bx, by) of level k: colour 0 and 1 (RGB565), indices `ix` per row */
typedef uint32_t (*BlockFn)(uint32_t k, uint32_t bx, uint32_t by, uint8_t* ix);
static uint8_t* make_dds(uint32_t w, uint32_t h, uint32_t mips, BlockFn fn, size_t* n)
{
    size_t sz = 128;
    uint8_t* d, *p;
    for (uint32_t k = 0; k < mips; k++) sz += (size_t)((SDL_max(w >> k, 1u) + 3) / 4) * ((SDL_max(h >> k, 1u) + 3) / 4) * 8;
    d = calloc(1, sz);
    memcpy(d, "DDS ", 4);
    memcpy(d + 12, &h, 4); memcpy(d + 16, &w, 4); memcpy(d + 28, &mips, 4);
    d[80] = 4; memcpy(d + 84, "DXT1", 4);
    p = d + 128;
    for (uint32_t k = 0; k < mips; k++)
        for (uint32_t by = 0; by < (SDL_max(h >> k, 1u) + 3) / 4; by++)
            for (uint32_t bx = 0; bx < (SDL_max(w >> k, 1u) + 3) / 4; bx++, p += 8) {
                uint8_t ix = 0;
                uint32_t c = fn(k, bx, by, &ix);
                memcpy(p, &c, 4);
                memset(p + 4, ix, 4);
            }
    *n = sz;
    return d;
}
static uint32_t stripes(uint32_t k, uint32_t bx, uint32_t by, uint8_t* ix) { (void)k; (void)bx; (void)by; *ix = 0x44; return 0x0000FFFF; }   /* white, black, white, black */
static uint32_t white(uint32_t k, uint32_t bx, uint32_t by, uint8_t* ix) { (void)k; (void)bx; (void)by; return 0xFFFFFFFF; }
static uint32_t by_block(uint32_t k, uint32_t bx, uint32_t by, uint8_t* ix) { uint32_t c = (bx & 31) | (by & 63) << 5 | k << 11; (void)ix; return c | c << 16; }

/* decode it; check the header and the size against decoded_bytes */
static uint8_t* decode(const uint8_t* d, size_t n, uint32_t w, uint32_t h, uint32_t mips, PcDds* hx)
{
    PcDds x;
    size_t on;
    uint8_t* o = dds_decode_all(d, n, &on);
    if (!o || !pc_dds_parse(d, n, n, &x) || on != decoded_bytes(&x)) { printf("FAIL: decoded %zu bytes\n", o ? on : 0); return NULL; }
    memcpy(hx, o, sizeof(*hx));
    if (hx->w != w || hx->h != h || hx->mips != mips) { printf("FAIL: %ux%u %u levels, wanted %ux%u %u\n", hx->w, hx->h, hx->mips, w, h, mips); return NULL; }
    return o;
}
static int all_px(const uint8_t* o, uint32_t w, uint32_t h, uint8_t v)
{
    for (size_t i = 0; i < (size_t)w * h * 4; i++) if (o[64 + i] != ((i & 3) == 3 ? 255 : v)) return 0;
    return 1;
}

int main(void)
{
    PcDds hx;
    size_t n;
    uint8_t* d, *o;
    SDL_SetAtomicInt(&cpu_bc13, 1);

    /* 1024 x 1024: as it is */
    d = make_dds(1024, 1024, 1, stripes, &n);
    CHECK((o = decode(d, n, 1024, 1024, 1, &hx)));
    CHECK(o[64] == 255 && o[64 + 4] == 0);
    free(o); free(d);

    /* 2048 x 2048, one level: 2 x 2 boxes of white and black (rounded up) */
    d = make_dds(2048, 2048, 1, stripes, &n);
    CHECK((o = decode(d, n, 1024, 1024, 1, &hx)));
    CHECK(all_px(o, 1024, 1024, 128));
    free(o); free(d);

    /* 4096 x 2048: 4 x 4 boxes, each a block: pixel (bx, by) is block (bx, by)'s colour */
    d = make_dds(4096, 2048, 1, by_block, &n);
    CHECK((o = decode(d, n, 1024, 512, 1, &hx)));
    for (uint32_t y = 0; y < 512; y++)
        for (uint32_t x = 0; x < 1024; x++) {
            uint8_t blk[64];
            uint32_t c = by_block(0, x, y, &(uint8_t){ 0 });
            uint8_t src[8] = { 0 };
            memcpy(src, &c, 4);
            bcdec_bc1(src, blk, 16);
            CHECK(!memcmp(o + 64 + ((size_t)y * 1024 + x) * 4, blk, 4));
        }
    free(o); free(d);

    /* 8192 x 8192 white: 8 x 8 boxes, the sums at their largest */
    d = make_dds(8192, 8192, 1, white, &n);
    CHECK((o = decode(d, n, 1024, 1024, 1, &hx)));
    CHECK(all_px(o, 1024, 1024, 255));
    free(o); free(d);

    /* 2048 x 2048 with its chain: from level 1 (no filter), the rest of the chain after it */
    d = make_dds(2048, 2048, 12, by_block, &n);
    CHECK((o = decode(d, n, 1024, 1024, 11, &hx)));
    {
        uint8_t blk[64], src[8] = { 0 };
        uint32_t c = by_block(1, 3, 5, &(uint8_t){ 0 });
        memcpy(src, &c, 4);
        bcdec_bc1(src, blk, 16);
        CHECK(!memcmp(o + 64 + ((size_t)5 * 4 * 1024 + 3 * 4) * 4, blk, 4));   /* level 1's block (3, 5) at (12, 20) */
    }
    free(o); free(d);

    /* sides not whole blocks after halving: as it is */
    d = make_dds(2052, 2048, 1, white, &n);
    CHECK((o = decode(d, n, 2052, 2048, 1, &hx)));
    free(o); free(d);

    printf("hdpack: ok\n");
    return 0;
}
