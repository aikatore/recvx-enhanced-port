/*
 * What the Android and iOS apps share (mobile.h).
 *
 * - Lifecycle: going to the background pauses the game thread at its next vblank, coming back lets it go on. Android: SDL
 *   stops the render thread and the audio. iOS: the render thread (the app's main thread) waits in mobile_event and
 *   the sound output is paused here; an app that draws with OpenGL ES in the background is ended by the system.
 * - The back button (Android) presses Select (in a game: the PAUSE menu; a text field: Esc, lobby_io.c); so does a tap in the
 *   screen's top right corner with Touch Controls off (the on-screen pad, touch.c, has a Select of its own).
 */
#ifdef RECVX_MOBILE
#include "ps2_platform.h"
#include "mobile.h"
#include "touch.h"
#include "lobby.h"
#include "settings.h"

void audio_hold(int on);   /* audio.c */
static SDL_AtomicInt in_background;
static SDL_AtomicInt select_presses;   /* back button and corner tap presses so far (mobile_pad_bits holds Select for each) */

static void press_select(void) { SDL_AddAtomicInt(&select_presses, 1); }

/* any thread SDL sends events from (SDL's own and the activity's, the lifecycle ones on the render thread just before
   it blocks): before the event queue, so the pause holds while the render thread waits */
static bool SDLCALL watch(void* ud, SDL_Event* e)
{
    (void)ud;
    switch (e->type) {
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
        if (SDL_SetAtomicInt(&in_background, 1)) break;   /* (iOS tells twice, for the app and for its scene) */
        host_log("app: background, the game pauses\n");
#ifdef RECVX_IOS
        audio_hold(1);
        ios_gl_finish();
#endif
        break;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        if (!SDL_SetAtomicInt(&in_background, 0)) break;
        host_log("app: foreground\n");
#ifdef RECVX_IOS
        audio_hold(0);
#endif
        break;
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

void mobile_init(void)
{
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown");   /* (touch.h: upright; the system's rotation lock holds) */
#ifdef RECVX_IOS
    SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "AVAudioSessionCategorySoloAmbient");   /* as games there: other apps' music stops, the silent switch silences */
    SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");   /* dimmed; leaving the app from a screen edge takes a second swipe */
#else
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");   /* back: a key event (Select), not the activity's end */
#endif
}
int mobile_in_background(void) { return SDL_GetAtomicInt(&in_background); }
void mobile_start(void) { SDL_AddEventWatch(watch, NULL); }

void mobile_pause_gate(void)
{
#ifdef __ANDROID__
    static unsigned n;
    if (++n % 120 == 0) android_big_cores_again();
#endif
    while (SDL_GetAtomicInt(&in_background)) SDL_Delay(20);   /* ponytail: polled; a condition variable if 20 ms of wake-up ever matter */
}

/* Select for two game frames from a press (by game frames, not time: a slow frame does not eat the press) */
uint64_t gs_frame_count(void);
uint32_t mobile_pad_bits(void)
{
    static int seen;
    static uint64_t until;
    int n = SDL_GetAtomicInt(&select_presses);
    uint64_t f = gs_frame_count();
    if (n != seen) { seen = n; until = f + 2; }
    return f < until ? 1u /* Select */ : 0;
}

void mobile_event(const SDL_Event* e)
{
    /* the app goes to the background: the system may end it there without a quit, so a settings change still due is written
       now (Android: SDL pumps these once more before it blocks) */
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND || e->type == SDL_EVENT_DID_ENTER_BACKGROUND) settings_flush();
#ifdef RECVX_IOS
    while (SDL_GetAtomicInt(&in_background)) { SDL_PumpEvents(); SDL_Delay(20); }   /* (the events wait in the queue) */
#else
    if (e->type == SDL_EVENT_RENDER_DEVICE_RESET) android_context_lost();
#endif
}
#endif
