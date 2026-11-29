/*
 * The Android app's native side (docs/ANDROID.md). The game is libmain.so in the app's process; SDL's Java activity
 * (android/app/src/main/java/org/libsdl/app, ours: de/cvxenhanced/recvx/RecvxActivity.java) calls SDL_main on its thread.
 *
 * - Files: settings, saves, mods and the log live in the app's folder on the shared storage (getExternalFilesDir:
 *   Android/data/<app id>/files, reachable over USB), the current directory from android_home on.
 * - The disc image is the player's file, chosen through the system's file picker (ACTION_OPEN_DOCUMENT; SDL's file
 *   dialog); its content:// URI is kept in recvx.ini and the activity keeps the read permission across starts.
 *   pc_fopen opens such a URI here: one file descriptor per URI from the ContentResolver (through SDL), shared by every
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
#include <SDL3/SDL.h>
#include <android/log.h>
#include <errno.h>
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
static int c_close(void* p) { free(p); return 0; }

/* the disc image (or an import's) by its content:// URI, read-only; NULL as fopen */
FILE* android_fopen_uri(const char* uri, const char* mode)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static struct { char* uri; int fd; } open_uris[8];   /* ponytail: kept open for the run, 8 URIs (the disc + imports) */
    int fd = -1;
    CFile* c;
    FILE* f;
    if (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')) { errno = EROFS; return NULL; }
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 8 && fd < 0; i++)
        if (open_uris[i].uri && !strcmp(open_uris[i].uri, uri)) fd = open_uris[i].fd;
    for (int i = 0; i < 8 && fd < 0; i++)
        if (!open_uris[i].uri) {
            SDL_IOStream* io = SDL_IOFromFile(uri, "rb");   /* (ContentResolver.openFileDescriptor, through SDL's JNI) */
            int d = io ? (int)SDL_GetNumberProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1) : -1;
            if (d < 0) { if (io) SDL_CloseIO(io); host_log("disc image %s: %s\n", uri, SDL_GetError()); break; }
            open_uris[i].uri = strdup(uri);   /* (io stays open: it owns the descriptor) */
            open_uris[i].fd = fd = d;
        }
    pthread_mutex_unlock(&lock);
    if (fd < 0) { errno = ENOENT; return NULL; }
    if (!(c = malloc(sizeof(*c)))) return NULL;
    c->fd = fd; c->pos = 0;
    if (!(f = funopen64(c, c_read, NULL, c_seek, c_close))) free(c);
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
    case SDL_EVENT_KEY_DOWN: if (e->key.scancode == SDL_SCANCODE_AC_BACK && !e->key.repeat && !g_lobby_io.text_on) press_select(); break;   /* (a text field: lobby_io.c cancels it) */
    case SDL_EVENT_FINGER_DOWN:   /* the top right corner, with Touch Controls off (the on-screen pad has a Select of its own: touch.c) */
        if (e->tfinger.x >= 0.88f && e->tfinger.y <= 0.15f && !g_touch.mode) press_select();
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

/* game thread, at each vblank wait (kernel.c): held while the app is in the background */
void android_pause_gate(void)
{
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
    if (e->type != SDL_EVENT_RENDER_DEVICE_RESET) return;
    g_gl = SDL_GL_GetCurrentContext();
    host_log("android: the GL context was lost and made again\n");
    if (gs_context_reset) gs_context_reset();
}
