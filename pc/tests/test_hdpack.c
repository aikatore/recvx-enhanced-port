/* HD textures decoded on the CPU (pc/src/gs/hdpack.c dds_decode_all: OpenGL ES without S3TC / BPTC): larger than
   CPU_MAX_TEXELS, taken from the file's first level that fits or box-filtered down to it; the header written for
   upload_decoded and the byte counts the loader reserves (decoded_bytes) match what is made. Synthetic BC1 files. */
#include <unistd.h>   /* mkdtemp (macOS) */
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
PFN_glFinish gl_Finish;
int gs_gl_has_ext(const char* name) { (void)name; return 0; }
void host_log(const char* fmt, ...) { (void)fmt; }
void crash_thread_init(void) {}
FILE* pc_fopen(const char* p, const char* m) { return *p ? fopen(p, m) : NULL; }
void gs_tex_delete(unsigned int t) { (void)t; }
uint32_t gs_pixel_addr(int psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) { (void)psm; (void)bp; (void)bw; (void)x; (void)y; return 0; }
uint32_t gs_read_pixel(int psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) { (void)psm; (void)bp; (void)bw; (void)x; (void)y; return 0; }
void gs_decode_texture(uint64_t tex0, uint64_t texa, uint32_t w, uint32_t h, uint32_t* out) { (void)tex0; (void)texa; (void)w; (void)h; (void)out; }
void gs_get_palette(uint64_t tex0, uint64_t texa, uint32_t* out, int n) { (void)tex0; (void)texa; (void)out; (void)n; }
/* the census (hdcensus.c): a room 0x123 with keys cen_k[0..cen_n), cen_nh of them its model's; originals asked for kept in asked */
static HdcKey cen_k[8], asked[8];
static int cen_n, cen_nh, nasked;
static void (*asked_done)(const HdcKey*, uint32_t*, uint32_t, uint32_t);
void hdcensus_start(void) {}
const HdcKey* hdcensus_room(int room, int* n, int* nh) { if (room != 0x123 || !cen_n) return NULL; *n = cen_n; *nh = cen_nh; return cen_k; }
const HdcKey* hdcensus_global(int* n) { (void)n; return NULL; }
const HdcKey* hdcensus_spawned(int* n) { (void)n; return NULL; }
int hdcensus_originals(const HdcKey* want, int n, void (*done)(const HdcKey*, uint32_t*, uint32_t, uint32_t))
{
    for (int i = 0; i < n && nasked < 8; i++) asked[nasked++] = want[i];
    asked_done = done;
    return 1;
}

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

/* Under a screen fade (hdpack_bind -> fade_wait) the render thread waits for the loader threads, at most FADE_WAIT_NS
   a frame, never for a file the CPU decodes, and never reads a file itself (no GL context: the upload of a block format
   fails, st 4; the calls of an RGBA8 upload do nothing) */
static void GLAPIENTRY no_gen(GLsizei n, GLuint* t) { for (GLsizei i = 0; i < n; i++) t[i] = 1; }
static void GLAPIENTRY no_bind(GLenum a, GLuint t) { (void)a; (void)t; }
static void GLAPIENTRY no_store(GLenum a, GLint v) { (void)a; (void)v; }
static void GLAPIENTRY no_param(GLenum a, GLenum p, GLint v) { (void)a; (void)p; (void)v; }
static void GLAPIENTRY no_image(GLenum a, GLint l, GLint i, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void* p)
{ (void)a; (void)l; (void)i; (void)w; (void)h; (void)b; (void)f; (void)ty; (void)p; }
static int fade_check(void)
{
    char dir[] = "/tmp/test_hdpack.XXXXXX", path[2][64];
    size_t n;
    uint8_t* d = make_dds(64, 64, 1, white, &n);
    uint64_t t0;
    CHECK(mkdtemp(dir));
    for (int i = 0; i < 2; i++) {
        FILE* f;
        SDL_snprintf(path[i], sizeof(path[i]), "%s/%d.dds", dir, i);
        CHECK((f = fopen(path[i], "wb")) && fwrite(d, 1, n, f) == n && !fclose(f));
    }
    free(d);
    nents = cents = 2;
    ents = calloc(2, sizeof(Entry)); names = malloc(128); map = calloc(cmap = 8, sizeof(*map));
    for (int i = 0; i < 2; i++) { SDL_strlcpy(names + i * 64, path[i], 64); ents[i].name = (uint32_t)i * 64; ents[i].verdict = V_OK; map[1 + i] = (uint32_t)i + 1; }
    state = 1;
    queue_ = malloc(4 * sizeof(int)); qh = qn = 0; qm = SDL_CreateMutex(); qc = SDL_CreateCondition();   /* no loader thread yet (hold_check left
                                                                                                         entries in its queue) */
    gl_GenTextures = no_gen; gl_BindTexture = no_bind; gl_PixelStorei = no_store; gl_TexImage2D = no_image; gl_TexParameteri = no_param;

    /* a DXT1 file decoded on the CPU (OpenGL ES without S3TC): queued, waited for at most FADE_WAIT_NS, not read */
    SDL_SetAtomicInt(&cpu_bc13, 1);
    hdpack_frame(1, 0, 0);
    t0 = SDL_GetTicksNS();
    CHECK(hdpack_bind(1, &(float){ 0 }) == 1);
    t0 = SDL_GetTicksNS() - t0;
    CHECK(ents[0].st == 1 && ents[0].job == J_QUEUED);
    CHECK(t0 >= FADE_WAIT_NS - 2000000 && t0 < FADE_WAIT_NS + 30000000);
    t0 = SDL_GetTicksNS();
    CHECK(hdpack_bind(1, &(float){ 0 }) == 1);   /* this frame's wait is spent */
    CHECK(SDL_GetTicksNS() - t0 < 5000000);
    /* begun by a loader as a CPU decode: not waited for */
    ents[0].job = J_RUNNING; ents[0].cpu = 1;
    hdpack_frame(1, 0, 0);
    t0 = SDL_GetTicksNS();
    CHECK(hdpack_bind(1, &(float){ 0 }) == 1);
    CHECK(SDL_GetTicksNS() - t0 < 5000000 && ents[0].st == 1);
    ents[0].job = J_QUEUED;

    /* a file the GPU samples (S3TC): a loader thread reads it, the draw waits and finishes it */
    SDL_SetAtomicInt(&cpu_bc13, 0);
    hdpack_frame(1, 0, 0);
    SDL_DetachThread(SDL_CreateThread(loader, "hdpack", NULL));
    CHECK(hdpack_bind(2, &(float){ 0 }) == 2);
    CHECK(ents[1].st == 4);   /* (read, finished; no GL context to upload to) */
    /* the loader thread never ends, and it may still be reading entry 0 (queued after 1): parked before the next check
       replaces ents, the queue, qm and qc (else it takes that check's entries, or crashes in its queue). Its jobs all
       done, it waits on qc; qm stays locked, so it never returns from that wait */
    SDL_LockMutex(qm);
    while (qn || ents[0].job == J_QUEUED || ents[0].job == J_RUNNING) SDL_WaitCondition(qc, qm);
    remove(path[0]); remove(path[1]); remove(dir);
    return 0;
}

/* Loading ahead: the checked files a visit of ROOM_LEARN frames draws become the room's list in
   <save>/hd_textures_rooms.txt; read back, a change to that room starts its files that are not loaded (only checked ones) */
static int rooms_check(void)
{
    char dir[] = "/tmp/test_hdpack_rooms.XXXXXX", line[256];
    FILE* f;
    int n = 0;
    CHECK(mkdtemp(dir));
    SDL_strlcpy(g_config.save_dir, dir, sizeof(g_config.save_dir));
    nents = cents = 4;
    ents = calloc(4, sizeof(Entry)); names = malloc(4 * 32); map = calloc(cmap = 8, sizeof(*map));
    root_len = 5;
    for (int i = 0; i < 4; i++) {
        SDL_snprintf(names + i * 32, 32, "pack/%d.dds", i);
        ents[i].name = (uint32_t)i * 32; ents[i].verdict = i == 3 ? V_UNKNOWN : V_OK; ents[i].st = 2; ents[i].gl = 10u + (unsigned)i;
        map[1 + i] = (uint32_t)i + 1;
    }
    state = 1; qm = NULL;
    SDL_snprintf(rooms_path, sizeof(rooms_path), "%s/hd_textures_rooms.txt", dir);
    /* room 1/2: entries 2 and 0 looked up and drawn (3 too but not checked; 1 drawn but looked up in the room before, as the
       last room's textures in its fade-out); left after ROOM_LEARN frames */
    for (int i = 0; i <= ROOM_LEARN; i++) {
        hdpack_frame(0, 0, 0x102);
        if (!i) ents[0].noted = ents[2].noted = ents[3].noted = room_seq;
        CHECK(hdpack_bind(3, &(float){ 0 }) == 12 && hdpack_bind(1, &(float){ 0 }) == 10 && hdpack_bind(4, &(float){ 0 }) == 4 &&
              hdpack_bind(2, &(float){ 0 }) == 11);
    }
    CHECK((f = fopen(rooms_path, "r")) && !fclose(f));   /* (kept after ROOM_LEARN frames, before the room is left) */
    hdpack_frame(0, 0, 0x103);   /* room 1/3: entry 1 drawn, looked up elsewhere: no list */
    hdpack_bind(2, &(float){ 0 });
    hdpack_frame(0, 0, 0x104);
    CHECK((f = fopen(rooms_path, "r")));
    while (fgets(line, sizeof(line), f)) { CHECK(!strcmp(line, n ? "102 2.dds\n" : "102 0.dds\n")); n++; }
    fclose(f);
    CHECK(n == 2 && nrlist == 1);
    /* back in 1/2 for a moment: entry 1 looked up and drawn joins the list, 0 and 2 (cached, not drawn) stay */
    hdpack_frame(0, 0, 0x102);
    ents[1].noted = room_seq;
    hdpack_bind(2, &(float){ 0 });
    hdpack_frame(0, 0, 0x104);
    CHECK(nrlist == 1 && rlist[0].n == 3);
    /* a new session: the list read back; entering 1/2 starts 0 and 1 (not loaded), not 2 (loaded) or 3 (not checked) */
    free(rlist); rlist = NULL; nrlist = 0;
    byname = malloc(4 * sizeof(int));
    for (int i = 0; i < 4; i++) { byname[i] = i; ents[i].st = 0; ents[i].gl = 0; }
    qsort(byname, 4, sizeof(int), name_cmp);
    rooms_load();
    free(byname); byname = NULL;
    CHECK(nrlist == 1 && rlist[0].room == 0x102 && rlist[0].n == 3);
    ents[2].st = 2;   /* (still loaded) */
    prefetched = 0;
    hdpack_frame(0, 0, 0x102);
    CHECK(prefetched == 2 && ents[0].st == 4 && ents[1].st == 4 && ents[2].st == 2 && ents[3].st == 0);   /* (no file, no GL: st 4) */
    remove(rooms_path); remove(dir);
    free(rlist); rlist = NULL; nrlist = 0; room_age = 0;
    free(ents); free(names); free(map); cmap = 0;
    return 0;
}

/* The upload budget: files read are finished while their estimated time (ns_per_byte) fits UPLOAD_BUDGET_NS, the
   frame's first always; under a fade a draw waits for a read only while nothing was finished in the frame */
static int budget_check(void)
{
    uint64_t t0;
    nents = cents = 4;
    ents = calloc(4, sizeof(Entry)); names = calloc(4, 32); map = calloc(cmap = 8, sizeof(*map));
    for (int i = 0; i < 4; i++) {
        SDL_snprintf(names + i * 32, 32, "/nonexistent/%d.dds", i);
        ents[i].name = (uint32_t)i * 32; ents[i].verdict = V_OK; ents[i].st = 1; ents[i].job = J_DONE; ents[i].n = 16u << 20; ents[i].r = -1;
        map[1 + i] = (uint32_t)i + 1;
    }
    ents[3].job = J_QUEUED;
    nloading = 4; ready = 3ull * (16u << 20);
    state = 1;
    queue_ = malloc(8 * sizeof(int)); qm = SDL_CreateMutex(); qc = SDL_CreateCondition();   /* no loader thread */
    ns_per_byte = (double)UPLOAD_BUDGET_NS * 0.6 / (16u << 20);   /* 60 % of the budget each (the finishes themselves are fast) */
    CHECK(fits(&ents[0]));
    spent = UPLOAD_BUDGET_NS / 2;
    CHECK(!fits(&ents[0]));
    ns_per_byte = (double)UPLOAD_BUDGET_NS * 2 / (16u << 20);   /* twice the budget each: one a frame */
    hdpack_frame(1, 0, 0);
    CHECK(ents[0].st == 4 && ents[1].st == 1 && ents[1].job == J_DONE && ents[2].st == 1);   /* (no file, no GL: st 4) */
    t0 = SDL_GetTicksNS();
    CHECK(hdpack_bind(2, &(float){ 0 }) == 2 && hdpack_bind(4, &(float){ 0 }) == 4);   /* a file finished this frame: no more, no wait */
    CHECK(SDL_GetTicksNS() - t0 < 5000000 && ents[1].st == 1 && ents[3].st == 1 && ents[3].job == J_QUEUED);
    hdpack_frame(1, 0, 0);
    CHECK(ents[1].st == 4 && ents[2].st == 1);
    free(ents); free(names); free(map); cmap = 0;
    return 0;
}

/* After a frame under an opaque black fade (covered: its black image is still up while the next is executed, holding):
   the black frame finishes everything read, unbudgeted; the next first waits for every file being loaded, and its draws
   for theirs, together at most HOLD_NS a span; then the budget again */
static void GLAPIENTRY no_finish(void) {}
static int complete_in;   /* (finisher) */
static int SDLCALL finisher(void* e)   /* a loader thread reading the file, complete_in ms */
{
    SDL_Delay((Uint32)complete_in);
    SDL_LockMutex(qm);
    ((Entry*)e)->job = J_DONE; ready += ((Entry*)e)->n; jobs_done++;
    SDL_BroadcastCondition(qc);
    SDL_UnlockMutex(qm);
    return 0;
}
static int hold_check(void)
{
    uint64_t t0, dt;
    nents = cents = 6;
    ents = calloc(6, sizeof(Entry)); names = calloc(6, 32); map = calloc(cmap = 8, sizeof(*map));
    for (int i = 0; i < 6; i++) {
        SDL_snprintf(names + i * 32, 32, "/nonexistent/%d.dds", i);
        ents[i].name = (uint32_t)i * 32; ents[i].verdict = V_OK; ents[i].n = 16u << 20; ents[i].r = -1;
        map[1 + i] = (uint32_t)i + 1;
    }
    for (int i = 0; i < 4; i++) { ents[i].st = 1; ents[i].hold = 1; ents[i].job = i < 2 ? J_DONE : J_QUEUED; }   /* 0, 1 read; 2, 3 not yet (drawn: held for) */
    nloading = nhold = 4; ready = 2ull * (16u << 20); held = 0; covered = holding = 0;
    state = 1;
    queue_ = malloc(12 * sizeof(int)); qh = qn = 0; qm = SDL_CreateMutex(); qc = SDL_CreateCondition();   /* no loader thread */
    gl_Finish = no_finish;
    ns_per_byte = (double)UPLOAD_BUDGET_NS * 2 / (16u << 20);   /* each twice the budget: one a frame when budgeted */

    hdpack_frame(0, 1, 0);   /* covered: both read files finished (no file, no GL: st 4) */
    CHECK(ents[0].st == 4 && ents[1].st == 4 && ents[2].st == 1 && ents[3].st == 1);
    complete_in = 30;
    SDL_DetachThread(SDL_CreateThread(finisher, "finisher", &ents[2]));
    t0 = SDL_GetTicksNS();
    hdpack_frame(0, 0, 0);   /* holding: waits for 2 (read in 30 ms) and 3 (never): HOLD_NS */
    dt = SDL_GetTicksNS() - t0;
    CHECK(ents[2].st == 4 && ents[3].st == 1);
    CHECK(dt >= HOLD_NS - 2000000 && dt < 2ull * HOLD_NS);   /* (a busy CI machine wakes the thread late) */
    t0 = SDL_GetTicksNS();
    CHECK(hdpack_bind(5, &(float){ 0 }) == 5);   /* entry 4 asked for: the span's time is spent, no wait */
    CHECK(SDL_GetTicksNS() - t0 < 5000000 && ents[4].st == 1 && ents[4].job == J_QUEUED);
    ents[3].job = ents[4].job = J_DONE; ready = 2ull * (16u << 20);
    hdpack_frame(0, 0, 0);   /* visible: the budget again, one a frame */
    CHECK(held == 0 && ents[3].st + ents[4].st == 5);

    /* the next span: a draw in the frame after the black one waits for its file */
    ents[3].st = ents[4].st = 4; nloading = nhold = 0;
    hdpack_frame(0, 1, 0);
    hdpack_frame(0, 0, 0);
    CHECK(holding && held == 0);
    complete_in = 20;
    t0 = SDL_GetTicksNS();
    {
        int k = 6;   /* (the bind starts entry 5: queued, then the finisher reads it) */
        ents[5].st = 1; ents[5].hold = 1; ents[5].job = J_QUEUED; nloading++; nhold++;
        SDL_DetachThread(SDL_CreateThread(finisher, "finisher", &ents[5]));
        CHECK(hdpack_bind((unsigned)k, &(float){ 0 }) == (unsigned)k);
    }
    dt = SDL_GetTicksNS() - t0;
    CHECK(ents[5].st == 4 && dt >= 15000000 && dt < 200000000);
    hdpack_frame(0, 0, 0);
    CHECK(!holding && held == 0);
    free(ents); free(names); free(map); cmap = 0;
    return 0;
}

/* Loading ahead from the census: entering room 0x123 starts its checked files, the room model's at the queue's head and held
   for, the rest at its end and not held for; files not checked ask the census for their originals and start when they come
   (the check gets them). The frame after the black one waits only for held files. A file loaded ahead that is drawn moves to
   the queue's head and is held for. With OpenGL ES only the room model's. */
static int census_check(void)
{
    uint64_t t0;
    uint32_t* px[2];
    nents = cents = 4;
    ents = calloc(4, sizeof(Entry)); names = calloc(4, 32); map = calloc(cmap = 8, sizeof(*map));
    for (int i = 0; i < 4; i++) {   /* 0, 1 the room model's, 2, 3 an enemy's; 1 and 3 never checked */
        SDL_snprintf(names + i * 32, 32, "/nonexistent/%d.dds", i);
        ents[i].name = (uint32_t)i * 32; ents[i].k = (Key){ 100u + (unsigned)i, 7, 0x2653 }; ents[i].verdict = i & 1 ? V_UNKNOWN : V_OK; ents[i].r = -1;
        cen_k[i] = ents[i].k;
        map[1 + i] = (uint32_t)i + 1;
    }
    cen_n = 4; cen_nh = 2; nasked = 0;
    nloading = nhold = 0; held = 0; covered = holding = 0; room_now = -1; rlist = NULL; nrlist = 0;
    state = 1; g_gles = 0;
    queue_ = malloc(8 * sizeof(int)); qh = qn = 0; qm = SDL_CreateMutex(); qc = SDL_CreateCondition();   /* no loader thread */
    hdpack_frame(0, 0, 0x123);
    CHECK(ents[0].st == 1 && ents[0].hold && ents[2].st == 1 && !ents[2].hold && nhold == 1);
    CHECK(qn == 2 && queue_[qh] == 0 && queue_[(qh + 1) % 8] == 2);
    CHECK(ents[1].st == 0 && ents[3].st == 0 && nasked == 2 && !key_cmp(&asked[0], &cen_k[1]) && !key_cmp(&asked[1], &cen_k[3]));
    for (int i = 0; i < 2; i++) { px[i] = calloc(4, 4); asked_done(&asked[i], px[i], 2, 2); }   /* (the census thread) */
    hdpack_frame(0, 0, 0x123);
    CHECK(ents[1].st == 1 && ents[1].hold && ents[1].orig == px[0] && ents[1].ow == 2 && ents[3].st == 1 && !ents[3].hold && ents[3].orig == px[1]);
    CHECK(nhold == 2 && queue_[qh] == 1 && queue_[(qh + 3) % 8] == 3);
    /* the black frame, then the next: the held files read are finished, the others (never read) not waited for */
    ents[0].job = ents[1].job = J_DONE; ents[0].n = ents[1].n = 1024; ready = 2048;
    hdpack_frame(0, 1, 0x123);
    CHECK(ents[0].st == 4 && ents[1].st == 4 && nhold == 0);
    t0 = SDL_GetTicksNS();
    hdpack_frame(0, 0, 0x123);
    CHECK(SDL_GetTicksNS() - t0 < 20000000 && ents[2].st == 1 && ents[3].st == 1);
    /* 2 drawn: held for, to the queue's head (its old place -1) */
    CHECK(hdpack_bind(3, &(float){ 0 }) == 3 && ents[2].hold && nhold == 1 && queue_[qh] == 2);
    {
        int stale = 0;
        for (int k = 1; k < qn; k++) stale += queue_[(qh + k) % 8] == -1;
        CHECK(stale == 1);
    }
    /* OpenGL ES: entering the room again (after another) asks only for the room model's */
    for (int i = 0; i < 4; i++) { free(ents[i].orig); ents[i].st = 0; ents[i].hold = 0; ents[i].cen = 0; ents[i].orig = NULL; ents[i].job = J_NONE; ents[i].inq = 0; }
    (void)px;   /* (1 freed by its check, 3 above) */
    nloading = nhold = 0; qh = qn = 0; nasked = 0; g_gles = 1;
    hdpack_frame(0, 0, 0x124);
    hdpack_frame(0, 0, 0x123);
    CHECK(ents[0].st == 1 && ents[2].st == 0 && nasked == 1 && !key_cmp(&asked[0], &cen_k[1]));
    cen_n = 0;
    free(ents); free(names); free(map); cmap = 0;
    return 0;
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

    CHECK(!rooms_check());
    CHECK(!budget_check());
    CHECK(!hold_check());
    CHECK(!fade_check());
    CHECK(!census_check());
    printf("hdpack: ok\n");
    return 0;
}
