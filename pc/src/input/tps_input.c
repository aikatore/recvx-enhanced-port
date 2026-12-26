/* Third-person mode input: mouse (relative mode, main thread) and the keyboard layout
   (read on the game thread like pad.c). docs/THIRDPERSON.md */
#include "../host/tps.h"
#include "../host/menu_mouse.h"
#include "../host/bindings.h"
#include "../host/touch.h"
#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdlib.h>

int pad_game_input_enabled(void);
void host_log(const char* fmt, ...);
uint64_t gs_frame_count(void);

static int mouse_x, mouse_y;   /* 1/64 pixel, atomic */
static int buttons;            /* SDL button mask, atomic */
static int relative;
static int centring;           /* SDL has no relative mode here (X11 without XInput2): the pointer is put back to the middle */
static float mid_x, mid_y;     /* (where it is put, window coordinates) */
static int warped;             /* the motion of that warp is still to come */
static int fixed_play;         /* fixed cameras: the player has control, no menu or overlay, focused */
static Uint64 focus_ns;        /* when the window got focus: the click that focused it is no game press */

void tps_input_event(const void* e)
{
    const SDL_Event* ev = (const SDL_Event*)e;
    switch (ev->type) {
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focus_ns = ev->common.timestamp;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (!relative) break;
        if (warped && SDL_fabsf(ev->motion.x - mid_x) < 1.0f && SDL_fabsf(ev->motion.y - mid_y) < 1.0f) { warped = 0; break; }   /* (its xrel undoes the look) */
        __atomic_add_fetch(&mouse_x, (int)(ev->motion.xrel * 64.0f), __ATOMIC_RELAXED);
        __atomic_add_fetch(&mouse_y, (int)(ev->motion.yrel * 64.0f), __ATOMIC_RELAXED);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        /* a press made in a menu (or the one that closes it) stays the menu's until let go */
        if (relative || (fixed_play && ev->common.timestamp - focus_ns > 300000000)) __atomic_or_fetch(&buttons, SDL_BUTTON_MASK(ev->button.button), __ATOMIC_RELAXED);
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        __atomic_and_fetch(&buttons, ~SDL_BUTTON_MASK(ev->button.button), __ATOMIC_RELAXED);
        break;
    }
}

/* the cursor is captured while the window has focus, third person is on, the mouse plays (not
   "Gamepad only") and no overlay window or menu with mouse support (menu_mouse.c) is open.
   Fixed cameras: the buttons play the keyboard set's mouse bindings (pad.c) when pressed while the
   player has control; a menu screen, an overlay or focus loss lets go of them. */
void tps_update_mouse_mode(void* window, int overlay_open)
{
    int free = !overlay_open && g_input_source != INPUT_PAD && (SDL_GetWindowFlags((SDL_Window*)window) & SDL_WINDOW_INPUT_FOCUS);   /* alt-tab releases */
    int want = g_tps.on && free && !menu_mouse_cursor();
    int menu = g_menu_mouse.active && !g_menu_mouse.play;   /* also with "Mouse in menus" off */
    fixed_play = free && !menu && g_menu_mouse.play;
    if (!want && (!free || menu)) __atomic_store_n(&buttons, 0, __ATOMIC_RELAXED);
    if (want != relative) {
        static int logged;
        const char* driver = SDL_GetCurrentVideoDriver();
        /* relative mode: the motion goes on past the screen's edges (Wayland: zwp_relative_pointer_manager_v1 and
           zwp_pointer_constraints_v1, X11: XInput2). Without it the motion stops at the window's edge; X11 (without
           libXi) can still hold the pointer in the window and put it back to the middle as it moves away (Wayland
           cannot move the pointer without those protocols) */
        int ok = SDL_SetWindowRelativeMouseMode((SDL_Window*)window, want);
        relative = want;
        warped = 0;
        centring = want && !ok && driver && !SDL_strcmp(driver, "x11");
        SDL_SetWindowMouseGrab((SDL_Window*)window, centring);
        if (want && logged != 1 + !ok) {   /* which mode the look has: the first time, and when that changes */
            logged = 1 + !ok;
            host_log("mouse: look by %s (%s%s%s)\n", ok ? "relative mode" : centring ? "centring the pointer, no relative mode" :
                     "the pointer, no relative mode: it stops at the window's edges", driver, ok ? "" : ": ", ok ? "" : SDL_GetError());
        }
        if (!want) __atomic_store_n(&buttons, 0, __ATOMIC_RELAXED);
    }
    if (centring) {
        float x, y;
        int w, h;
        SDL_GetWindowSize((SDL_Window*)window, &w, &h);
        SDL_GetMouseState(&x, &y);
        mid_x = (float)(w / 2); mid_y = (float)(h / 2);
        if (SDL_fabsf(x - mid_x) > w / 4 || SDL_fabsf(y - mid_y) > h / 4) {   /* (not each frame: the first motion after a warp has no xrel) */
            SDL_WarpMouseInWindow((SDL_Window*)window, mid_x, mid_y);
            warped = 1;
        }
    }
}

int tps_mouse_captured(void) { return relative; }

/* Test automation: RECVX_TPS_MOUSE="<frame>:<dx>:<dy>,..." moves the mouse by dx/dy pixels
   per game frame from that presented frame until the next entry. */
static void scripted_mouse(float* dx, float* dy)
{
    static const char* script; static int checked;
    char* e;
    if (!checked++) script = SDL_getenv("RECVX_TPS_MOUSE");
    for (const char* p = script; p && *p; p = *e == ',' ? e + 1 : "") {
        unsigned long at = strtoul(p, &e, 10);
        float x = *e == ':' ? strtof(e + 1, &e) : 0, y = *e == ':' ? strtof(e + 1, &e) : 0;
        if (at > gs_frame_count()) break;
        *dx = x;
        *dy = y;
    }
}

void tps_take_mouse(float* dx, float* dy)
{
    *dx = __atomic_exchange_n(&mouse_x, 0, __ATOMIC_RELAXED) / 64.0f;
    *dy = __atomic_exchange_n(&mouse_y, 0, __ATOMIC_RELAXED) / 64.0f;
    { float tx, ty; if (touch_take_look(&tx, &ty)) { *dx += tx; *dy += ty; } }   /* the on-screen pad's look area (touch.c) */
    if (!pad_game_input_enabled()) *dx = *dy = 0;
    scripted_mouse(dx, dy);
    {   /* RECVX_MOUSE_TRACE=1: the look motion each game frame takes */
        static int trace = -1;
        if (trace < 0) trace = SDL_getenv("RECVX_MOUSE_TRACE") != NULL;
        if (trace && (*dx || *dy)) host_log("mouse: frame %llu look %.1f %.1f\n", (unsigned long long)gs_frame_count(), *dx, *dy);
    }
}

/* the bindings' third-person rows (bindings.c; by default W/S forward/back, A/D turn, Shift run,
   E/Space action, Q cancel, Tab status, M map, right mouse ready weapon, left mouse fire), and the
   gamepad's in third-person play with the modern scheme (they read nothing otherwise) */
unsigned tps_input_keys(int quickturn)
{
    static const struct { int row; unsigned bit; } map[] = {
        { B_TPS_FWD, TPS_K_FWD }, { B_TPS_BACK, TPS_K_BACK }, { B_TPS_LEFT, TPS_K_LEFT }, { B_TPS_RIGHT, TPS_K_RIGHT },
        { B_TPS_RUN, TPS_K_RUN }, { B_TPS_ACTION, TPS_K_ACTION }, { B_TPS_CANCEL, TPS_K_CANCEL },
        { B_TPS_STATUS, TPS_K_STATUS }, { B_TPS_MAP, TPS_K_MAP }, { B_TPS_AIM, TPS_K_AIM }, { B_TPS_FIRE, TPS_K_FIRE },
        { B_TPS_RECENTER, TPS_K_RECENTER }, { B_TPS_OPTIONS, TPS_K_OPTIONS },
    };
    const bool* k = bind_keys();
    int b = __atomic_load_n(&buttons, __ATOMIC_RELAXED), qt, pad = bind_gamepad() != NULL;
    unsigned r = 0;
    if (!pad_game_input_enabled()) return 0;
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (bind_held(map[i].row, BIND_KB, k, b) || (pad && bind_held(map[i].row, BIND_PAD, k, 0))) r |= map[i].bit;
    qt = bind_quickturn(1, quickturn || bind_held(B_TPS_QUICKTURN, BIND_KB, k, b) || (pad && bind_held(B_TPS_QUICKTURN, BIND_PAD, k, 0)));
    if (qt) r |= TPS_K_BACK | TPS_K_QUICKTURN | (qt > 1 ? TPS_K_RUN : 0);
    return r;
}

static float axis(SDL_GamepadAxis a) { return SDL_GetGamepadAxis((SDL_Gamepad*)bind_gamepad(), a) / 32767.0f; }

/* Test automation: RECVX_TPS_STICKS="<frame>:<lx>:<ly>:<rx>:<ry>,..." holds the gamepad's sticks (-1..1, y up) from that
   presented frame until the next entry, read here on the game thread (RECVX_VPAD's axes are set per pumped frame on the
   main thread, which the game frames do not follow exactly). Needs a gamepad: RECVX_VPAD="1:leftx=0" plugs a virtual
   one. Returns 1 with an entry in force */
int monkey_pad(int advance, uint32_t* buttons, float* stick);   /* cheat_glue.c: test aid RECVX_MONKEY */
static int scripted_sticks(float* v)
{
    static const char* script; static int checked;
    char* e;
    int on = 0;
    if (!checked++) script = SDL_getenv("RECVX_TPS_STICKS");
    for (const char* p = script; p && *p; p = *e == ',' ? e + 1 : "") {
        unsigned long at = strtoul(p, &e, 10);
        float s[4] = { 0, 0, 0, 0 };
        for (int i = 0; i < 4 && *e == ':'; i++) s[i] = strtof(e + 1, &e);
        if (at > gs_frame_count()) break;
        for (int i = 0; i < 4; i++) v[i] = s[i];
        on = 1;
    }
    return on;
}

int tps_pad_sticks(float* lx, float* ly, float* rx, float* ry)
{
    *lx = *ly = *rx = *ry = 0;
    if (!bind_gamepad() || !pad_game_input_enabled()) return 0;
    *lx = axis(SDL_GAMEPAD_AXIS_LEFTX); *ly = -axis(SDL_GAMEPAD_AXIS_LEFTY);
    *rx = axis(SDL_GAMEPAD_AXIS_RIGHTX); *ry = -axis(SDL_GAMEPAD_AXIS_RIGHTY);
    {
        float v[4];
        uint32_t b;
        if (scripted_sticks(v) || monkey_pad(0, &b, v)) *lx = v[0], *ly = v[1], *rx = v[2], *ry = v[3];
    }
    return 1;
}

void tps_pad_dpad(float* x, float* y)
{
    SDL_Gamepad* g = (SDL_Gamepad*)bind_gamepad();
    *x = *y = 0;
    if (!g || !pad_game_input_enabled()) return;
    *x = (float)(SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) - SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    *y = (float)(SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_UP) - SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_DPAD_DOWN));
}

/* the gamepad played this frame: a button, a trigger or a stick past a third */
int tps_pad_touched(void)
{
    SDL_Gamepad* g = (SDL_Gamepad*)bind_gamepad();
    if (!g || !pad_game_input_enabled()) return 0;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; b++) if (SDL_GetGamepadButton(g, (SDL_GamepadButton)b)) return 1;
    for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; a++) if (SDL_abs(SDL_GetGamepadAxis(g, (SDL_GamepadAxis)a)) > 11000) return 1;
    {
        float v[4];
        if (scripted_sticks(v)) for (int i = 0; i < 4; i++) if (SDL_fabsf(v[i]) > 11000 / 32767.0f) return 1;
    }
    return 0;
}

int tps_kbm_touched(void)
{
    const bool* k = bind_keys();
    if (!pad_game_input_enabled() || !input_accept(g_input_source, 0, BIND_KB, 0)) return 0;
    if (__atomic_load_n(&buttons, __ATOMIC_RELAXED)) return 1;
    for (int i = 1; i < SDL_SCANCODE_COUNT; i++) if (k[i]) return 1;
    return 0;
}

/* mouse buttons held while the mouse is captured, or pressed in fixed-camera play (bindings to mouse buttons) */
int tps_mouse_buttons(void) { return __atomic_load_n(&buttons, __ATOMIC_RELAXED); }
