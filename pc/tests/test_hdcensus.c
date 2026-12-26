/* HD texture census (pc/src/gs/hdcensus.c): the key it computes from a room file's TIM2 picture is the one hdpack.c make_key
   computes from GS memory and the CLUT after the game's upload, and its original texels are gs_decode_texture's. Synthetic
   room files (texture table, chunk list, TIM2 pictures of random texels and palettes: 4 / 8 bit, sizes from 2 x 2 to
   1024 x 1024, the palette's alpha conversions, fewer colours than the format has, another header size); the upload done
   as the game does it (Ps2CheckTextureAlpha on the file, Clut_Load_Func's 16-wide CT32 palette image, the texels at
   Set_GsTex's TBP / TBW) into the real GS memory (gs_mem.c), then the CLUT load (CSM1). */
#include "../src/gs/gs_mem.c"
#define HDC_PURE
#include "../src/gs/hdcensus.c"
#include "../src/gs/hdpack.c"
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

GsState gs;
void gs_flush(void) {}
void gs_notify_mem_write(uint32_t bp, uint32_t bw, int psm, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { (void)bp; (void)bw; (void)psm; (void)x; (void)y; (void)w; (void)h; }
void gs_notify_pages(const uint64_t* pages, int changed) { (void)pages; (void)changed; }
void gs_rt_to_mem(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { (void)bp; (void)bw; (void)psm; (void)x; (void)y; (void)w; (void)h; }
void ntex_before_access(uint32_t p0, uint32_t p1) { (void)p0; (void)p1; }
int ntex_pending(uint32_t p0, uint32_t p1) { (void)p0; (void)p1; return 0; }
uint32_t ntex_queue_ver(void) { return 0; }
int gs_ab_off(int bit) { (void)bit; return 0; }
void stream_note_upload(const uint64_t* pages) { (void)pages; }
/* hdpack.c's (make_key alone is run) */
HostConfig g_config;
int g_gles;
PFN_glGenTextures gl_GenTextures;
PFN_glBindTexture gl_BindTexture;
PFN_glPixelStorei gl_PixelStorei;
PFN_glTexImage2D gl_TexImage2D;
PFN_glTexParameteri gl_TexParameteri;
PFN_glFinish gl_Finish;
int gs_gl_has_ext(const char* name) { (void)name; return 0; }
void host_log(const char* fmt, ...) { (void)fmt; }
void crash_thread_init(void) {}
FILE* pc_fopen(const char* p, const char* m) { return fopen(p, m); }
void gs_tex_delete(unsigned int t) { (void)t; }
int gs_why;
void hdcensus_start(void) {}
const HdcKey* hdcensus_room(int room, int* n, int* nh) { (void)room; (void)n; (void)nh; return NULL; }
const HdcKey* hdcensus_global(int* n) { (void)n; return NULL; }
const HdcKey* hdcensus_spawned(int* n) { (void)n; return NULL; }
int hdcensus_originals(const HdcKey* want, int n, void (*done)(const HdcKey*, uint32_t*, uint32_t, uint32_t)) { (void)want; (void)n; (void)done; return 0; }

static uint32_t rng = 2024;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void w16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t* p, uint32_t v) { w16(p, v); w16(p + 2, v >> 16); }

/* ps2_dummy.c Ps2CheckTextureAlpha (VQ pictures) on the file in memory */
static void check_alpha(uint8_t* pp)
{
    uint8_t* cp = pp + rd32(pp + 0x88) + 256;
    uint32_t num = rd32(pp + 0x84) >> 2;
    if (rd16(pp + 0x0E)) return;
    for (uint32_t i = 0; i < num; i++, cp += 4) {
        if (pp[0x0C] == 2) cp[3] |= cp[3] >> 4;
        if (pp[0x0C] == 2 || pp[0x0C] == 6) cp[3] = (uint8_t)((cp[3] + 1) >> 1);
    }
    w16(pp + 0x0E, 0x8000);
}

typedef struct { int psm, w, h, org, change, ncol, hsz; } Case;

static int one(const Case* c, uint8_t* file, size_t cap)
{
    uint32_t isz = c->psm == PSMT8 ? (uint32_t)(c->w * c->h) : (uint32_t)(c->w * c->h / 2), csz = (uint32_t)c->ncol * 4, rows, tbw, tbp, cbp;
    size_t list = 0x40, t = list + 32, img = t + 0x80 + (size_t)c->hsz, n = img + isz + csz + 32 + 64;
    HdcKey ck;
    Key gk;
    uint32_t w, h, tw = 0, th = 0, *orig, *dec;
    uint64_t tex0;
    int found = 0;
    if (n > cap) return 1;
    memset(file, 0, cap);
    w32(file + 0x20, 0x30); w32(file + 0x30, 1); w32(file + 0x34, (uint32_t)list);   /* hed04: the texture table, one entry */
    memcpy(file + list, "TIM2", 4); w32(file + list + 4, (uint32_t)(0x80 + c->hsz + isz + csz));
    memcpy(file + t, "TIM2", 4); file[t + 4] = 4; file[t + 5] = 1; w16(file + t + 6, 1);
    file[t + 0x0C] = (uint8_t)c->org; w16(file + t + 0x0E, (uint32_t)c->change);
    w32(file + t + 0x84, csz); w32(file + t + 0x88, isz); w16(file + t + 0x8C, (uint32_t)c->hsz); w16(file + t + 0x8E, (uint32_t)c->ncol);
    file[t + 0x92] = 3; file[t + 0x93] = c->psm == PSMT8 ? 5 : 4; w16(file + t + 0x94, (uint32_t)c->w); w16(file + t + 0x96, (uint32_t)c->h);
    for (size_t i = img; i < img + isz + csz; i++) file[i] = (uint8_t)rnd();
    memset(file + img + isz + csz, 0xFF, 4);   /* the next chunk: -1 */
    for (size_t i = img + isz + csz + 32; i < n; i++) file[i] = (uint8_t)rnd();   /* (what a 16-colour palette image reads past) */

    /* the census */
    orig = malloc((size_t)c->w * c->h * 4);
    dec = malloc((size_t)c->w * c->h * 4);
    found = hdc_tim2_key(file, n, t, &ck, orig, &w, &h);
    if (!found || w != (uint32_t)c->w || h != (uint32_t)c->h) { printf("FAIL: case %d %dx%d not keyed\n", c->psm, c->w, c->h); return 1; }

    /* the game: the alpha on the file, the palette image, the texels, the CLUT load; then make_key and the decode */
    memset(gs_mem, 0, GS_MEM_SIZE);
    check_alpha(file + t);
    rows = c->ncol >= 256 ? 16 : (uint32_t)c->ncol / 8;
    cbp = 0x3000 + (rnd() & 0x3F) * 4;
    for (uint32_t y = 0; y < rows; y++)
        for (uint32_t x = 0; x < 16; x++) {
            size_t at = img + isz + (y * 16 + x) * 4;
            gs_write_pixel(PSMCT32, cbp, 1, x, y, at + 4 <= n ? rd32(file + at) : 0);
        }
    tbw = (uint32_t)(c->w + 63) / 64; if (tbw & 1) tbw++;
    tbp = (rnd() & 0x7F) * 32;
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++) {
            size_t px = (size_t)y * c->w + x;
            gs_write_pixel(c->psm, tbp, tbw, (uint32_t)x, (uint32_t)y, c->psm == PSMT8 ? file[img + px] : (file[img + px / 2] >> ((px & 1) * 4)) & 15);
        }
    while ((1 << tw) < c->w) tw++;
    while ((1 << th) < c->h) th++;
    tex0 = tbp | (uint64_t)tbw << 14 | (uint64_t)c->psm << 20 | (uint64_t)tw << 26 | (uint64_t)th << 30 | 1ull << 34 | (uint64_t)cbp << 37 | 1ull << 61;
    gs_clut_load(tex0);
    CHECK(make_key(tex0, 0, &gk));
    gs_decode_texture(tex0, 0, (uint32_t)c->w, (uint32_t)c->h, dec);
    if (hdc_key_cmp(&ck, &gk) || memcmp(orig, dec, (size_t)c->w * c->h * 4)) {
        printf("FAIL: psm %x %dx%d org %d change %x colours %d header %x: census %llx-%llx-%x, make_key %llx-%llx-%x, texels %s\n", c->psm, c->w, c->h, c->org,
               c->change, c->ncol, c->hsz, (unsigned long long)ck.tex, (unsigned long long)ck.clut, ck.bits, (unsigned long long)gk.tex, (unsigned long long)gk.clut,
               gk.bits, memcmp(orig, dec, (size_t)c->w * c->h * 4) ? "differ" : "same");
        return 1;
    }
    free(orig); free(dec);
    return 0;
}

static int walked;
static void count(void* ud, int ent, uint32_t ofs, size_t t) { (void)ud; (void)ofs; (void)t; walked += ent == 0; }

int main(void)
{
    static uint8_t file[(1 << 20) * 2 + 4096];
    static const int sizes[][2] = { { 2, 2 }, { 8, 8 }, { 16, 16 }, { 32, 8 }, { 32, 16 }, { 16, 64 }, { 64, 64 }, { 128, 32 }, { 256, 256 }, { 512, 128 }, { 1024, 1024 } };
    static const int orgs[] = { 0, 1, 2, 6 };
    int cases = 0;
    HdcKey k;
    uint32_t w, h;
    for (int p = 0; p < 2; p++)
        for (size_t s = 0; s < SDL_arraysize(sizes); s++)
            for (size_t o = 0; o < SDL_arraysize(orgs); o++) {
                int psm = p ? PSMT4 : PSMT8, full = psm == PSMT8 ? 256 : 16;
                Case c = { psm, sizes[s][0], sizes[s][1], orgs[o], (s & 3) == 3 ? 0x8000 : 0, (o == 3 && s & 1) ? full / 2 : full, s == 5 ? 0x30 : 0x80 };
                if (psm == PSMT8 && o == 1 && s > 2) c.ncol = 64;   /* (8 rows: the CLUT load reads the rest from what GS memory held) */
                if (one(&c, file, sizeof(file))) return 1;
                cases++;
            }
    /* not keyed: a palette of the shared banks (PictFormat 5..8), a side not a power of 2, another palette type */
    {
        Case c = { PSMT8, 64, 64, 0, 0, 256, 0x80 };
        size_t t = 0x40 + 32;
        CHECK(!one(&c, file, sizeof(file)));
        file[t + 0x90] = 5; CHECK(!hdc_tim2_key(file, sizeof(file), t, &k, NULL, &w, &h));
        file[t + 0x90] = 0; w16(file + t + 0x94, 48); CHECK(!hdc_tim2_key(file, sizeof(file), t, &k, NULL, &w, &h));
        w16(file + t + 0x94, 64); file[t + 0x92] = 2; CHECK(!hdc_tim2_key(file, sizeof(file), t, &k, NULL, &w, &h));
        file[t + 0x92] = 3; CHECK(hdc_tim2_key(file, sizeof(file), t, &k, NULL, &w, &h));
        CHECK(!hdc_tim2_key(file, t + 0x100, t, &k, NULL, &w, &h));   /* (cut short) */
        walked = 0;
        CHECK(hdc_room_walk(file, sizeof(file), count, NULL) && walked == 1);
        CHECK(!hdc_room_walk(file, 0x30, count, NULL));
    }
    printf("ok: %d pictures keyed as make_key keys them\n", cases);
    return 0;
}
