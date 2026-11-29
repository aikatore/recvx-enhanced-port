/*
 * Touch controls (touch.h, docs/ANDROID.md "Controls"), main thread unless noted. Each finger owns the control it landed
 * on until it is lifted: the left stick (floating: centred where the thumb lands, in play; fixed: its ring), a button, the
 * F key (a list of the F1/F2/F3 windows) or, with the third-person camera, the look area (the right half). The buttons and
 * the stick are a virtual SDL gamepad, so the game sees a controller: the gamepad bindings, both control schemes and the
 * menus' button icons apply as they are (the dead zones too: Movement Dead Zone, the game's own for the classic scheme).
 * SDL turns the first finger into mouse events (which = SDL_TOUCH_MOUSEID) before the finger event: such a twin of a
 * finger on the pad, and in play every one, is swallowed here, so the pad never clicks a menu or fires; a tap elsewhere in
 * a menu stays a click. In a cutscene, a movie or another screen without the pad a tap presses the key type's confirm
 * (and, in a cutscene or movie, skip) buttons. Auto hides the pad while a real gamepad plays, a touch shows it again.
 * Test aid (desktop): RECVX_TOUCH_SIM=1 makes it available; RECVX_TOUCH_SCRIPT="<frame>:down:<id>:<x>:<y>,
 * <frame>:move:<id>:<x>:<y>,<frame>:up:<id>,..." sends finger events (x, y: 0..1 of the window) at those presented
 * frames, with SDL's mouse twin for the first finger; the log says what the pad did ("touch:" lines).
 */
#include "../ps2_platform.h"
#include "../host/touch.h"
#include "../host/bindings.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

TouchConfig g_touch = { .mode = 1, .size = 100, .opacity = 60, .stick = 0, .look = 100, .vibrate = 1 };

extern SDL_Window* g_window;
void gs_window_to_screen(float px, float py, float* x, float* y);
float gs_hor_scale(void);
void pad_devices_changed(void);
int pad_game_input_enabled(void);
int pc_movie_on(void);
uint64_t gs_frame_count(void);

static int avail = -1, sim;
static SDL_Joystick* vjoy;
static SDL_JoystickID vid;
static SDL_Gamepad* real[8];          /* the real gamepads, open so their presses are seen (Auto) */
static SDL_Haptic* haptic;            /* the phone's vibrator */
static volatile int pad_hidden;       /* Auto: a real gamepad played since the last touch */
static volatile int gmode;            /* TM_*, from the game thread */
static volatile unsigned confirm_bits, skip_bits;   /* the key type's confirm and skip buttons, from the game thread */
static unsigned tap_bits;             /* a tap's: confirm, in a cutscene or movie also skip */
static SDL_AtomicU32 bits_until;      /* a tap's DS2 bits are held until then (SDL_GetTicks, low 32 bits) */
static int look_x, look_y;            /* the look area's drag, 1/64 mouse pixel (atomic) */

typedef struct { SDL_FingerID id; int ctl; float x, y; } Finger;   /* ctl: TC_*, -1 none (a click), -2 a tap */
static Finger fingers[10];
static int held[TC_N];
static Uint64 hold_until[TC_N];       /* a quick tap stays down this long (ms), so a game frame sees it */
static float stick_bx, stick_by, stick_dx, stick_dy;   /* the stick's base (2D) and its knob (-1..1) */
static int stick_floating, fmenu;
static int twin_pad, twin_seen, twin_held;   /* the mouse twin: of a finger on the pad; the last touch's pointer */
static float twin_x, twin_y;

int touch_available(void)
{
    if (avail < 0) {
#ifdef __ANDROID__
        avail = 1;
#else
        sim = SDL_getenv("RECVX_TOUCH_SIM") && SDL_atoi(SDL_getenv("RECVX_TOUCH_SIM"));
        avail = sim;
#endif
    }
    return avail;
}

static int shown(void) { return touch_available() && g_touch.mode && !(g_touch.mode == 1 && pad_hidden); }

static void vibrate(float k, Uint32 ms)
{
    if (haptic) SDL_PlayHapticRumble(haptic, k, ms);
    if (sim) host_log("touch: vibrate %.2f %u ms\n", k, ms);
}

/* the game's rumble (pad.c scePadSetActDirect, game thread, each pad read) on the vibrator */
static bool SDLCALL rumble(void* ud, Uint16 lo, Uint16 hi)
{
    static float last;
    float k = (lo > hi ? lo : hi) / 65535.0f;
    (void)ud;
    if (k == last) return true;
    last = k;
    if (sim) host_log("touch: game rumble %.2f\n", k);
    if (haptic) { if (k > 0) SDL_PlayHapticRumble(haptic, k, 1000); else SDL_StopHapticRumble(haptic); }   /* (pad.c sends 0 when it ends) */
    return true;
}

void touch_init(void)
{
    SDL_VirtualJoystickDesc d;
    if (!touch_available()) return;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_MISC1;
    d.button_mask = (1u << SDL_GAMEPAD_BUTTON_MISC1) - 1;
    d.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    d.vendor_id = 0x054c; d.product_id = 0x0ce6;   /* a DualSense: the menus show its buttons, as the pad draws them */
    d.name = "Touch Controls";
    d.Rumble = rumble;
    vid = SDL_AttachVirtualJoystick(&d);
    vjoy = vid ? SDL_OpenJoystick(vid) : NULL;
    if (vjoy) SDL_SetJoystickVirtualAxis(vjoy, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768), SDL_SetJoystickVirtualAxis(vjoy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
#ifdef __ANDROID__
    if (SDL_InitSubSystem(SDL_INIT_HAPTIC)) {   /* SDL lists the phone's own vibrator ("VIBRATOR_SERVICE") with the controllers' */
        int n = 0;
        SDL_HapticID* ids = SDL_GetHaptics(&n);
        for (int i = 0; ids && i < n && !haptic; i++)
            if (SDL_GetHapticNameForID(ids[i]) && strstr(SDL_GetHapticNameForID(ids[i]), "VIBRATOR")) haptic = SDL_OpenHaptic(ids[i]);
        SDL_free(ids);
        if (haptic && !SDL_InitHapticRumble(haptic)) { SDL_CloseHaptic(haptic); haptic = NULL; }
    }
#endif
    host_log("touch: on-screen pad %s, vibrator %s\n", vjoy ? "ready" : SDL_GetError(), haptic ? "found" : "none");
}

/* ---------------------------------------------------------------- layout and state */
void touch_layout(TouchCtl* c, float l, float r)
{
    float s = g_touch.size / 100.0f, fx = r - 100 * s, fy = 480 - 112 * s, o = 52 * s, b = 24 * s;
    float y2 = 480 - 280 * s > 96 * s ? 480 - 280 * s : 96 * s;   /* L2 / R2, below the top row at any size */
#define CIRC(i, X, Y, R) c[i] = (TouchCtl){ X, Y, R, 0 }
#define PILL(i, X, Y, W, H) c[i] = (TouchCtl){ X, Y, W, H }
    CIRC(TC_STICK, l + 112 * s, 480 - 112 * s, 64 * s);
    CIRC(TC_CROSS, fx, fy + o, b); CIRC(TC_CIRCLE, fx + o, fy, b); CIRC(TC_SQUARE, fx - o, fy, b); CIRC(TC_TRIANGLE, fx, fy - o, b);
    PILL(TC_L1, l + 72 * s, y2 + 44 * s, 80 * s, 34 * s); PILL(TC_L2, l + 72 * s, y2, 80 * s, 34 * s);
    PILL(TC_R1, r - 72 * s, y2 + 44 * s, 80 * s, 34 * s); PILL(TC_R2, r - 72 * s, y2, 80 * s, 34 * s);
    CIRC(TC_R3, r - 200 * s, 480 - 42 * s, 20 * s);
    PILL(TC_START, r - 62 * s, 30 * s, 76 * s, 30 * s);
    PILL(TC_SELECT, l + 124 * s, 30 * s, 76 * s, 30 * s);
    CIRC(TC_FKEY, r - 140 * s, 30 * s, 20 * s);   /* (beside Start: the F windows open at the left) */
    for (int i = 0; i < 3; i++) PILL(TC_F1 + i, r - 140 * s, (76 + 40 * i) * s, 220 * s, 34 * s);
    c[TC_LOOK] = (TouchCtl){ (l + 3 * r) / 4, 240, (r - l) / 2, 480 };   /* the right half */
#undef CIRC
#undef PILL
}

/* which controls take a touch now (the game's mode, an overlay window open: only the F key) */
static int cur_mode(void) { return pc_movie_on() ? TM_CUT : gmode; }   /* (a movie stops the game's frames) */

static int live(int i, int m)
{
    if (!pad_game_input_enabled()) return i == TC_FKEY || (fmenu && i >= TC_F1 && i <= TC_F3);
    if (m != TM_MENU && m != TM_PLAY && m != TM_LOOK) return 0;
    if (i >= TC_F1 && i <= TC_F3) return fmenu;
    return i != TC_LOOK || m == TM_LOOK;
}

static float edge_l(void) { return 320.0f - 320.0f * gs_hor_scale(); }
static float edge_r(void) { return 320.0f + 320.0f * gs_hor_scale(); }

static int hit(float x, float y)
{
    TouchCtl c[TC_N];
    int m = cur_mode();
    touch_layout(c, edge_l(), edge_r());
    for (int i = TC_N - 1; i >= 0; i--) {   /* (the F list, the F key and the buttons before the stick and the look area) */
        float dx = x - c[i].x, dy = y - c[i].y, pad = 6 * g_touch.size / 100.0f;
        if (!live(i, m) || i == TC_STICK || i == TC_LOOK) continue;
        if (c[i].h ? fabsf(dx) <= c[i].w / 2 + pad && fabsf(dy) <= c[i].h / 2 + pad : dx * dx + dy * dy <= (c[i].w + pad) * (c[i].w + pad)) return i;
    }
    if (live(TC_STICK, m)) {
        float dx = x - c[TC_STICK].x, dy = y - c[TC_STICK].y, r = c[TC_STICK].w * 1.4f;
        if (dx * dx + dy * dy <= r * r) return TC_STICK;
        /* floating, in play: anywhere on the left, below the top row */
        if (!g_touch.stick && m != TM_MENU && x < edge_l() + (edge_r() - edge_l()) * 0.45f && y > 60 * g_touch.size / 100.0f) return TC_STICK;
    }
    if (live(TC_LOOK, m) && x > (edge_l() + edge_r()) / 2) return TC_LOOK;
    return -1;
}

static void stick_to(float x, float y)
{
    TouchCtl c[TC_N];
    float travel, dx, dy, len;
    touch_layout(c, edge_l(), edge_r());
    travel = c[TC_STICK].w * 0.8f;
    dx = (x - stick_bx) / travel; dy = (y - stick_by) / travel;
    len = sqrtf(dx * dx + dy * dy);
    if (len > 1) dx /= len, dy /= len;
    stick_dx = dx; stick_dy = dy;
}

/* the gamepad's state from the controls held (a quick tap held a little longer) */
static void apply(void)
{
    static const int btn[TC_N] = { [TC_CROSS] = 1 + SDL_GAMEPAD_BUTTON_SOUTH, [TC_CIRCLE] = 1 + SDL_GAMEPAD_BUTTON_EAST, [TC_SQUARE] = 1 + SDL_GAMEPAD_BUTTON_WEST,
                                   [TC_TRIANGLE] = 1 + SDL_GAMEPAD_BUTTON_NORTH, [TC_L1] = 1 + SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
                                   [TC_R1] = 1 + SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, [TC_R3] = 1 + SDL_GAMEPAD_BUTTON_RIGHT_STICK,
                                   [TC_START] = 1 + SDL_GAMEPAD_BUTTON_START, [TC_SELECT] = 1 + SDL_GAMEPAD_BUTTON_BACK };
    static int was[TC_N];
    static Sint16 was_x, was_y;
    Uint64 now = SDL_GetTicks();
    Sint16 sx = (Sint16)(stick_dx * 32767), sy = (Sint16)(stick_dy * 32767);
    if (!vjoy) return;
    for (int i = TC_CROSS; i <= TC_SELECT; i++) {
        int down = held[i] > 0 || now < hold_until[i];
        if (down == was[i]) continue;
        was[i] = down;
        if (btn[i]) SDL_SetJoystickVirtualButton(vjoy, btn[i] - 1, down);
        else SDL_SetJoystickVirtualAxis(vjoy, i == TC_L2 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, down ? 32767 : -32768);
        if (sim) host_log("touch: frame %llu control %d %s\n", (unsigned long long)gs_frame_count(), i, down ? "down" : "up");
    }
    if (sx != was_x || sy != was_y) {
        was_x = sx; was_y = sy;
        SDL_SetJoystickVirtualAxis(vjoy, SDL_GAMEPAD_AXIS_LEFTX, sx);
        SDL_SetJoystickVirtualAxis(vjoy, SDL_GAMEPAD_AXIS_LEFTY, sy);
        if (sim) host_log("touch: frame %llu stick %.2f %.2f\n", (unsigned long long)gs_frame_count(), stick_dx, stick_dy);
    }
}

static void push_hotkey(int row)   /* the F1/F2/F3 window: its hotkey, as a key press */
{
    int sc = bind_get(row, BIND_KB, 0);
    SDL_Event e;
    if (sc <= 0 || sc >= BIND_MOUSE) return;
    for (int down = 1; down >= 0; down--) {
        SDL_zero(e);
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.timestamp = SDL_GetTicksNS();
        e.key.scancode = (SDL_Scancode)sc;
        e.key.key = SDL_GetKeyFromScancode((SDL_Scancode)sc, SDL_KMOD_NONE, false);
        e.key.down = down;
        e.key.windowID = SDL_GetWindowID(g_window);
        SDL_PushEvent(&e);
    }
}

static void finger_down(SDL_FingerID id, float x, float y)
{
    Finger* f = NULL;
    int c, m = cur_mode();
    for (int i = 0; i < 10 && !f; i++) if (!fingers[i].id) f = &fingers[i];
    if (!f) return;
    f->id = id; f->x = x; f->y = y;
    c = f->ctl = hit(x, y);
    if (c < 0 && m != TM_MENU && m != TM_PLAY && m != TM_LOOK && pad_game_input_enabled()) {   /* no pad: a tap confirms or skips */
        f->ctl = -2;
        tap_bits = confirm_bits | (m == TM_CUT ? skip_bits : 0);
        SDL_SetAtomicU32(&bits_until, (Uint32)SDL_GetTicks() + 100);
        if (sim) host_log("touch: frame %llu tap, buttons %04x\n", (unsigned long long)gs_frame_count(), tap_bits);
        return;
    }
    if (c < 0) return;
    held[c]++;
    hold_until[c] = SDL_GetTicks() + 70;
    if (c == TC_STICK) {
        TouchCtl l[TC_N];
        touch_layout(l, edge_l(), edge_r());
        stick_floating = !g_touch.stick && m != TM_MENU;
        stick_bx = stick_floating ? x : l[TC_STICK].x;
        stick_by = stick_floating ? y : l[TC_STICK].y;
        stick_to(x, y);
    } else if (c != TC_LOOK && g_touch.vibrate) vibrate(0.5f, 18);
    if (c == TC_FKEY) fmenu = !fmenu;
    if (c >= TC_F1 && c <= TC_F3) { push_hotkey(B_SETTINGS + c - TC_F1); fmenu = 0; }
    apply();
}

static Finger* finger_of(SDL_FingerID id)
{
    for (int i = 0; i < 10; i++) if (fingers[i].id == id) return &fingers[i];
    return NULL;
}

static void finger_move(SDL_FingerID id, float x, float y)
{
    Finger* f = finger_of(id);
    if (!f) return;
    if (f->ctl == TC_STICK) { stick_to(x, y); apply(); }
    if (f->ctl == TC_LOOK) {   /* as mouse pixels: half the 4:3 width is 800 at 100% (96 degrees at the mouse's 100%) */
        float k = 2.5f * g_touch.look / 100.0f;
        __atomic_add_fetch(&look_x, (int)((x - f->x) * k * 64), __ATOMIC_RELAXED);
        __atomic_add_fetch(&look_y, (int)((y - f->y) * k * 64), __ATOMIC_RELAXED);
    }
    f->x = x; f->y = y;
}

static void finger_up(SDL_FingerID id)
{
    Finger* f = finger_of(id);
    if (!f) return;
    if (f->ctl >= 0 && held[f->ctl]) held[f->ctl]--;
    if (f->ctl == TC_STICK && !held[TC_STICK]) stick_dx = stick_dy = 0;
    f->id = 0;
    apply();
}

static void to_screen(float wx, float wy, float* x, float* y)   /* window pixels -> 2D */
{
    gs_window_to_screen(wx, wy, x, y);
}

/* ---------------------------------------------------------------- events */
int touch_event(const void* ev)
{
    const SDL_Event* e = (const SDL_Event*)ev;
    int ww = 1, wh = 1;
    float x, y;
    if (avail <= 0) return 0;
    switch (e->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (e->gdevice.which == vid) break;
        for (int i = 0; i < 8; i++) if (!real[i]) { real[i] = SDL_OpenGamepad(e->gdevice.which); break; }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED: {
        int left = 0;
        for (int i = 0; i < 8; i++)
            if (real[i] && SDL_GetGamepadID(real[i]) == e->gdevice.which) { SDL_CloseGamepad(real[i]); real[i] = NULL; }
            else if (real[i]) left++;
        if (!left && pad_hidden) { pad_hidden = 0; pad_devices_changed(); }   /* (Auto: the last one gone, the pad is back) */
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e->gbutton.which == vid || g_touch.mode != 1 || pad_hidden) break;
        if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && abs(e->gaxis.value) < 16000) break;
        pad_hidden = 1;   /* Auto: a real gamepad plays */
        pad_devices_changed();
        host_log("touch: a gamepad plays, the on-screen pad hides\n");
        break;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        if (e->tfinger.touchID == SDL_MOUSE_TOUCHID || e->tfinger.touchID == SDL_PEN_TOUCHID) break;
        if (e->type == SDL_EVENT_FINGER_DOWN && pad_hidden && g_touch.mode == 1) { pad_hidden = 0; pad_devices_changed(); host_log("touch: the on-screen pad is back\n"); }
        SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
        to_screen(e->tfinger.x * ww, e->tfinger.y * wh, &x, &y);
        if (e->type == SDL_EVENT_FINGER_DOWN) { if (shown()) finger_down(e->tfinger.fingerID + 1, x, y); }   /* (+ 1: 0 is a free slot) */
        else if (e->type == SDL_EVENT_FINGER_MOTION) finger_move(e->tfinger.fingerID + 1, x, y);
        else finger_up(e->tfinger.fingerID + 1);
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int m = cur_mode(), d = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN, u = e->type == SDL_EVENT_MOUSE_BUTTON_UP;
        float px = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.x : e->button.x, py = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.y : e->button.y;
        float k = SDL_GetWindowPixelDensity(g_window);
        if ((e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.which : e->button.which) != SDL_TOUCH_MOUSEID) { twin_seen = 0; break; }
        /* a twin (it comes before its finger's event): the pad's when the finger lands on a control, or anywhere in play
           (Auto: a touch shows the pad, so it counts as shown) */
        if (d) {
            to_screen(px * k, py * k, &x, &y);
            twin_pad = (shown() || (g_touch.mode == 1 && pad_hidden)) && pad_game_input_enabled() && (m == TM_PLAY || m == TM_LOOK || hit(x, y) >= 0);
            if (!pad_game_input_enabled() && shown() && hit(x, y) >= 0) twin_pad = 1;   /* (the F key over an overlay window) */
        }
        if (sim && (d || u)) host_log("touch: frame %llu mouse twin %s at %.0f %.0f: %s\n", (unsigned long long)gs_frame_count(), d ? "down" : "up", px, py, twin_pad ? "the pad's" : "a click");
        if (twin_pad) { if (u) twin_pad = 0; return 1; }
        twin_x = px; twin_y = py; twin_seen = 1;
        if (d || u) twin_held = d;
        break;
    }
    }
    return 0;
}

int touch_mouse(float* x, float* y, int* held_out)
{
    if (avail <= 0) return 0;
    if (twin_pad) return -1;
    if (!twin_seen) return 0;
    *x = twin_x; *y = twin_y; *held_out = twin_held;
    return 1;
}

/* ---------------------------------------------------------------- the game's side */
void touch_set_mode(int mode, unsigned confirm, unsigned skip) { gmode = mode; confirm_bits = confirm; skip_bits = skip; }

unsigned touch_pad_bits(void)
{
    if (avail <= 0) return 0;
    return (Sint32)((Uint32)SDL_GetTicks() - SDL_GetAtomicU32(&bits_until)) < 0 ? tap_bits : 0;
}

int touch_take_look(float* dx, float* dy)
{
    if (avail <= 0) return 0;
    *dx = __atomic_exchange_n(&look_x, 0, __ATOMIC_RELAXED) / 64.0f;
    *dy = __atomic_exchange_n(&look_y, 0, __ATOMIC_RELAXED) / 64.0f;
    return *dx != 0 || *dy != 0;
}

int touch_looking(void) { return avail > 0 && held[TC_LOOK] > 0; }

unsigned touch_pad_id(int* wanted)
{
    *wanted = shown();
    return avail > 0 ? vid : 0;
}

int touch_visible(int* mode)
{
    int m = cur_mode();
    *mode = m;
    return shown() && (m == TM_MENU || m == TM_PLAY || m == TM_LOOK || !pad_game_input_enabled());
}

int touch_live(int ctl) { return live(ctl, cur_mode()); }

int touch_state(int ctl, float* dx, float* dy)
{
    if (ctl == TC_STICK) { *dx = stick_dx; *dy = stick_dy; }
    return held[ctl] > 0;
}

int touch_stick_base(float* x, float* y)
{
    *x = stick_bx; *y = stick_by;
    return held[TC_STICK] > 0 && stick_floating;
}

int touch_fmenu(void) { return fmenu; }

/* ---------------------------------------------------------------- the test script */
static void push_finger(Uint32 type, int id, float x, float y)
{
    static int first;   /* SDL's mouse follows the first finger down until it is lifted */
    int w = 1, h = 1;
    SDL_Event e;
    SDL_GetWindowSize(g_window, &w, &h);
    if ((type == SDL_EVENT_FINGER_DOWN && !first) || first == id) {
        if (type == SDL_EVENT_FINGER_DOWN) first = id;
        SDL_zero(e);
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = SDL_GetWindowID(g_window);
        e.motion.which = SDL_TOUCH_MOUSEID;
        e.motion.x = x * w; e.motion.y = y * h;
        SDL_PushEvent(&e);
        if (type != SDL_EVENT_FINGER_MOTION) {
            SDL_zero(e);
            e.type = type == SDL_EVENT_FINGER_DOWN ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            e.button.windowID = SDL_GetWindowID(g_window);
            e.button.which = SDL_TOUCH_MOUSEID;
            e.button.button = SDL_BUTTON_LEFT;
            e.button.down = type == SDL_EVENT_FINGER_DOWN;
            e.button.clicks = 1;
            e.button.x = x * w; e.button.y = y * h;
            SDL_PushEvent(&e);
        }
        if (type == SDL_EVENT_FINGER_UP) first = 0;
    }
    SDL_zero(e);
    e.type = type;
    e.tfinger.timestamp = SDL_GetTicksNS();
    e.tfinger.touchID = 1;
    e.tfinger.fingerID = (SDL_FingerID)id;
    e.tfinger.x = x; e.tfinger.y = y;
    e.tfinger.pressure = type == SDL_EVENT_FINGER_UP ? 0.0f : 1.0f;
    e.tfinger.windowID = SDL_GetWindowID(g_window);
    SDL_PushEvent(&e);
}

void touch_pump(void)
{
    static const char* p;
    static int checked;
    static float fx[16], fy[16];
    uint64_t now;
    if (!touch_available()) return;
    apply();   /* (quick taps let go) */
    if (!checked++) p = SDL_getenv("RECVX_TOUCH_SCRIPT");
    now = gs_frame_count();
    while (p && *p) {
        char* e;
        unsigned long at = strtoul(p, &e, 10);
        char kind;
        int id;
        if (*e != ':' || at > now) break;
        kind = e[1];
        e = strchr(e + 1, ':');
        id = e ? (int)strtol(e + 1, &e, 10) & 15 : 0;
        if (kind != 'u' && e && *e == ':') { fx[id] = strtof(e + 1, &e); if (*e == ':') fy[id] = strtof(e + 1, &e); }
        push_finger(kind == 'd' ? SDL_EVENT_FINGER_DOWN : kind == 'm' ? SDL_EVENT_FINGER_MOTION : SDL_EVENT_FINGER_UP, id, fx[id], fy[id]);
        p = e ? e + strcspn(e, ",") : "";
        if (*p == ',') p++;
    }
}
