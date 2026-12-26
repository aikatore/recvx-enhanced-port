/*
 * The Android app's native side (docs/ANDROID.md). The game is libmain.so in the app's process; SDL's Java activity
 * (android/app/src/main/java/org/libsdl/app, ours: de/cvxenhanced/recvx/RecvxActivity.java) calls SDL_main on its thread.
 *
 * - Files: settings, saves, mods and the log live in the app's folder on the shared storage (getExternalFilesDir:
 *   Android/data/<app id>/files, reachable over USB), the current directory from android_home on.
 * - The disc image is the player's file, chosen through the system's file picker (ACTION_OPEN_DOCUMENT; SDL's file
 *   dialog); its content:// URI is kept in recvx.ini and the activity keeps the read permission across starts.
 *   Only the disc's grant is kept (RecvxActivity.keep: a ZIP's is for this run, so the system's cap on grants never drops
 *   the disc's). pc_fopen opens such a URI here: one file descriptor per URI from the ContentResolver (through SDL), shared by every
 *   FILE* opened on it, each with its own position (funopen64 over pread), so the game thread, the audio streams and the
 *   movie player read the disc at once as they do from a path.
 * - Lifecycle: going to the background pauses the game thread at its next vblank (SDL already stops the render thread
 *   and the audio), coming back lets it go on. A lost GL context (SDL made a new one) goes to gs_context_reset.
 * - The back button presses Select (in a game: the PAUSE menu; a text field: Esc, lobby_io.c); so does a tap in the screen's top right corner with Touch
 *   Controls off (the on-screen pad, touch.c, has a Select of its own).
 */
#define _BSD_SOURCE   /* funopen64 */
#include "ps2_platform.h"
#include "touch.h"
#include "lobby.h"
#include "settings.h"
#include "bigcores.h"
#include <SDL3/SDL.h>
#include <android/log.h>
#include <sys/syscall.h>
#include <errno.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---------------------------------------------------------------- files */

/* the app's folder (NULL: none). SDL's file functions (SDL_GetPathInfo, SDL_CreateDirectory, SDL_EnumerateDirectory,
   SDL_IOFromFile, ...) take a relative path from the app's internal folder (getFilesDir), not from the working
   directory: save/ (host.c home_dir) and mods/ (RECVX_MODS, read wherever the mods are) become absolute paths here */
const char* android_home(void)
{
    const char* d = (SDL_GetAndroidExternalStorageState() & SDL_ANDROID_EXTERNAL_STORAGE_WRITE) ? SDL_GetAndroidExternalStoragePath() : NULL;
    if (!d) d = SDL_GetAndroidInternalStoragePath();   /* (no shared storage mounted: the app's private folder) */
    if (!d || !pc_chdir(d)) { __android_log_print(ANDROID_LOG_ERROR, "recvx", "cannot use the app folder %s", d ? d : "(none)"); return NULL; }
    if (!SDL_getenv("RECVX_MODS")) {
        char m[1100];
        SDL_snprintf(m, sizeof(m), "%s/mods", d);
        SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "RECVX_MODS", m, false);   /* (SDL_getenv) */
        setenv("RECVX_MODS", m, 0);   /* (getenv: variants.c) */
    }
    return d;
}

typedef struct { int fd; off64_t pos; } CFile;
static int c_read(void* p, char* buf, int n)
{
    CFile* c = p;
    ssize_t k;
    do k = pread64(c->fd, buf, (size_t)n, c->pos); while (k < 0 && errno == EINTR);
    if (k > 0) c->pos += k;
    return (int)k;
}
static fpos64_t c_seek(void* p, fpos64_t off, int whence)
{
    CFile* c = p;
    struct stat st;
    off64_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? c->pos : fstat(c->fd, &st) ? -1 : st.st_size;
    if (base < 0 || base + off < 0) { errno = EINVAL; return -1; }
    return c->pos = base + off;
}
/* the URIs open now: one descriptor each, shared by its FILE*s (refs). One without FILE*s is closed when its slot is
   wanted for another URI, the least recently opened first. */
#define URIS 8
static pthread_mutex_t uri_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char* uri; SDL_IOStream* io; int fd, refs; unsigned used; } open_uris[URIS];

static int c_close(void* p)
{
    CFile* c = p;
    pthread_mutex_lock(&uri_lock);
    for (int i = 0; i < URIS; i++)
        if (open_uris[i].uri && open_uris[i].fd == c->fd) { open_uris[i].refs--; break; }
    pthread_mutex_unlock(&uri_lock);
    free(c);
    return 0;
}

/* a new descriptor for uri (*io owns it), -1 failed */
static int open_fd(const char* uri, SDL_IOStream** io)
{
    JNIEnv* env;
    int d;
    *io = SDL_IOFromFile(uri, "rb");   /* (ContentResolver.openFileDescriptor, through SDL's JNI) */
    if ((env = SDL_GetAndroidJNIEnv()) && (*env)->ExceptionCheck(env)) {   /* (an exception SDLActivity did not catch: SDL took 0 for a descriptor) */
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
        SDL_SetError("the system refused the file");
        *io = NULL;   /* ponytail: leaked, not closed: it holds stdin's descriptor */
        return -1;
    }
    d = *io ? (int)SDL_GetNumberProperty(SDL_GetIOProperties(*io), SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1) : -1;
    if (d < 0 && *io) SDL_CloseIO(*io);
    if (d >= 0 && d <= 2) SDL_SetError("descriptor %d", d);   /* (stdin..stderr: not the picker's file; leaked as above) */
    if (d <= 2) *io = NULL;
    return d > 2 ? d : -1;
}

/* the disc image (or an import's) by its content:// URI, read-only; NULL as fopen */
FILE* android_fopen_uri(const char* uri, const char* mode)
{
    static unsigned clock;
    int k = -1;
    CFile* c;
    FILE* f = NULL;
    if (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) { errno = EROFS; return NULL; }
    pthread_mutex_lock(&uri_lock);
    for (int i = 0; i < URIS && k < 0; i++)
        if (open_uris[i].uri && !strcmp(open_uris[i].uri, uri)) k = i;
    if (k < 0) {   /* a free slot, else the least recently used one without FILE*s */
        SDL_IOStream* io;
        int d;
        for (int i = 0; i < URIS && k < 0; i++)
            if (!open_uris[i].uri) k = i;
        if (k < 0)
            for (int i = 0; i < URIS; i++)
                if (!open_uris[i].refs && (k < 0 || open_uris[i].used < open_uris[k].used)) k = i;
        if (k < 0) host_log("disc image %s: all %d open files in use\n", uri, URIS);
        else if ((d = open_fd(uri, &io)) < 0) { host_log("disc image %s: %s\n", uri, SDL_GetError()); k = -1; }
        else {
            if (open_uris[k].uri) {
                host_log("android: %s closed for another file\n", open_uris[k].uri);
                SDL_CloseIO(open_uris[k].io);
                free(open_uris[k].uri);
            }
            open_uris[k].uri = strdup(uri);   /* (io stays open: it owns the descriptor) */
            open_uris[k].io = io, open_uris[k].fd = d, open_uris[k].refs = 0;
            if (!open_uris[k].uri) { SDL_CloseIO(io); k = -1; }
        }
    }
    if (k >= 0 && (c = malloc(sizeof(*c)))) {
        c->fd = open_uris[k].fd; c->pos = 0;
        if ((f = funopen64(c, c_read, NULL, c_seek, c_close))) open_uris[k].refs++, open_uris[k].used = ++clock;
        else free(c);
    }
    pthread_mutex_unlock(&uri_lock);
    if (k < 0) errno = ENOENT;
    return f;
}

/* ---------------------------------------------------------------- lifecycle and the controller-less presses */

static SDL_AtomicInt in_background;
static SDL_AtomicInt select_presses;   /* back button and corner tap presses so far (android_pad_bits holds Select for each) */

static void press_select(void) { SDL_AddAtomicInt(&select_presses, 1); }

/* any thread SDL sends events from (SDL's own and the activity's, the lifecycle ones on the render thread just before
   it blocks): before the event queue, so the pause holds while the render thread waits */
static bool SDLCALL watch(void* ud, SDL_Event* e)
{
    (void)ud;
    switch (e->type) {
    case SDL_EVENT_WILL_ENTER_BACKGROUND: SDL_SetAtomicInt(&in_background, 1); host_log("android: background, the game pauses\n"); break;
    case SDL_EVENT_DID_ENTER_FOREGROUND: SDL_SetAtomicInt(&in_background, 0); host_log("android: foreground\n"); break;
    case SDL_EVENT_KEY_DOWN:   /* Back: the top layer first (a text field: lobby_io.c cancels it; an F window: overlay.cpp closes it; the
                                  touch layout editor: overlay.cpp ends it), else Select */
        if (e->key.scancode == SDL_SCANCODE_AC_BACK && !e->key.repeat && !g_lobby_io.text_on && !overlay_windows_open() && !touch_editing()) press_select();
        break;
    case SDL_EVENT_FINGER_DOWN:   /* the top right corner, with Touch Controls off (the on-screen pad has a Select of its own: touch.c) */
        if (e->tfinger.x >= 0.88f && e->tfinger.y <= 0.15f && !g_touch.mode && !touch_editing() && !g_lobby_io.text_on) press_select();   /* (not the editor's own controls there, not a text field) */
        break;
    }
    return true;
}

/* main(), before SDL_Init: the hints SDL reads at start */
void android_init(void)
{
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");   /* back: a key event (Select), not the activity's end */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
}
/* main(), after SDL_Init */
void android_start(void) { SDL_AddEventWatch(watch, NULL); }

/* The game thread and the render thread, at their start: kept off the slowest cores (a mask of the others; not a priority,
   that stays normal). On the tablet (Snapdragon 7s Gen 2: 4 Cortex-A78 + 4 Cortex-A55) the scheduler, seeing the game
   thread busy ~9 ms of each 33 ms game frame, put it on a little core for 7-13 % of the frames, where a frame's work takes
   ~3 times as long: the slowest 1 % of the frames took 23-43 ms (the worst 42-63), over the game frame; kept on the big
   cores 11-16 ms (the worst 13-17), the mean a little lower. The render thread spent up to two thirds of its cycles on
   one and missed in-between images for it. Which cores: bigcores.h; the capacities are the kernel's (cpu_capacity, else
   the highest clock). Set again every 2 to 4 seconds (android_pause_gate): moving the app between the system's core sets, as
   on the way to the background and back, resets a thread's mask on older kernels, and the way back does it some time
   after the app is told that it is in front. Test aid RECVX_BIG_CORES=0: not done, 1: the game thread only. */
static unsigned long big_mask;   /* 0: none (not done) */
static long cpu_value(int cpu, const char* file)
{
    char p[96], b[32];
    long v = -1;
    FILE* f;
    SDL_snprintf(p, sizeof(p), "/sys/devices/system/cpu/cpu%d/%s", cpu, file);
    if ((f = fopen(p, "r"))) { if (fgets(b, sizeof(b), f)) v = atol(b); fclose(f); }
    return v;
}
static pid_t render_tid;
static void big_cores_set(pid_t tid, const char* who)   /* thread tid (0: this one); who: said in the log */
{
    unsigned long got = 0, any = ~0ul;
    if (!big_mask) return;
    if (syscall(__NR_sched_setaffinity, tid, sizeof(big_mask), &big_mask)) { if (who) host_log("android: %s thread: core mask %#lx refused (%d)\n", who, big_mask, errno); }
    else if (syscall(__NR_sched_getaffinity, tid, sizeof(got), &got) < 0 || !big_cores_enough(got)) {
        syscall(__NR_sched_setaffinity, tid, sizeof(any), &any);
        if (who) host_log("android: %s thread: only cores %#lx of mask %#lx are usable now: any core\n", who, got, big_mask);
    } else if (who) host_log("android: %s thread on the faster cores (mask %#lx)\n", who, big_mask);
}
void android_big_cores_game(void) { big_cores_set(0, "game"); }
/* main thread, before the game thread starts: works the mask out for both */
void android_big_cores(void)
{
    enum { MAXCPU = 64 };
    long cap[MAXCPU];
    const long n = sysconf(_SC_NPROCESSORS_CONF);
    const char* e = SDL_getenv("RECVX_BIG_CORES");
    const int want = e ? SDL_atoi(e) : 2;
    if (!want || n < 2 || n > MAXCPU || n > (long)sizeof(big_mask) * 8) return;
    for (int f = 0, i = 0; i < n; f++) {   /* one kind of value for all cores: the two do not compare */
        static const char* const file[] = { "cpu_capacity", "cpufreq/cpuinfo_max_freq" };
        if (f == 2) { host_log("android: the cores' speeds are unknown: the game and render threads may run on any core\n"); return; }
        for (i = 0; i < n && (cap[i] = cpu_value(i, file[f])) > 0; i++) {}
    }
    if (!(big_mask = big_cores_mask(cap, (int)n))) { host_log("android: fewer than four faster cores of %ld: the game and render threads may run on any core\n", n); return; }
    if (want != 1) { render_tid = gettid(); big_cores_set(0, "render"); }
}

/* game thread, at each vblank wait (kernel.c): held while the app is in the background */
void android_pause_gate(void)
{
    static unsigned n;
    if (++n % 120 == 0) { big_cores_set(0, NULL); if (render_tid) big_cores_set(render_tid, NULL); }   /* (android_big_cores) */
    while (SDL_GetAtomicInt(&in_background)) SDL_Delay(20);   /* ponytail: polled; a condition variable if 20 ms of wake-up ever matter */
}

/* game thread (pad.c): the DS2 bits the back button and the corner tap hold: Select for two game frames from a press (by
   game frames, not time: a slow frame does not eat the press) */
uint64_t gs_frame_count(void);
uint32_t android_pad_bits(void)
{
    static int seen;
    static uint64_t until;
    int n = SDL_GetAtomicInt(&select_presses);
    uint64_t f = gs_frame_count();
    if (n != seen) { seen = n; until = f + 2; }
    return f < until ? 1u /* Select */ : 0;
}

/* the renderer's re-upload after SDL replaced a lost GL context (gs_gl.c, OpenGL ES work) */
void gs_context_reset(void) __attribute__((weak));
extern SDL_GLContext g_gl;

/* main thread, every event host_pump_events takes */
void android_event(const SDL_Event* e)
{
    /* the app goes to the background: the system may end it there without a quit, so a settings change still due is written
       now (SDL pumps these once more before it blocks) */
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_DID_ENTER_BACKGROUND) settings_flush();
    if (e->type != SDL_EVENT_RENDER_DEVICE_RESET) return;
    g_gl = SDL_GL_GetCurrentContext();
    host_log("android: the GL context was lost and made again\n");
    if (gs_context_reset) gs_context_reset();
}
