/*
 * Touch controls (touch.h, docs/ANDROID.md "Controls"), main thread unless noted. Each finger owns the control it landed
 * on until it is lifted: the left stick (floating: centred where the thumb lands, in play; fixed: its ring), a button, the
 * F key (a list of the F1/F2/F3 windows and the layout editor), CLOSE (the game's menus: a right click, which leaves them)
 * or, with the third-person camera, the look area (the half without the stick). The buttons and the stick are a virtual
 * SDL gamepad, so the game sees a controller: the gamepad bindings, both control schemes and the menus' button icons apply
 * as they are (the dead zones too: Movement Dead Zone, the game's own for the classic scheme).
 * SDL turns the first finger into mouse events (which = SDL_TOUCH_MOUSEID) before the finger event: such a twin of a
 * finger on the pad, and in play every one, is swallowed here, so the pad never clicks a menu or fires; a tap elsewhere in
 * a menu stays a click (also with Input Devices "Gamepad Only": touch is the screen, not the mouse); in a menu a finger
 * on the stick drives it only once it moves, a tap there is a click too (a row under the stick). In a cutscene, a
 * movie or another screen without the pad a tap presses the key type's confirm (and, in a cutscene or movie, skip)
 * buttons. On a screen the game reads with the d-pad (TM_DPAD, touch_glue.c dpad_screen) the stick is a d-pad: its
 * 8-way direction from the ring's centre goes out as the gamepad's d-pad buttons (no axes), a quick tap held as a
 * button's, so the game's own repeat applies; a tap off the pad does nothing there. A real gamepad's press makes it the
 * gamepad read (Auto also hides the pad, but for the game's menus' CROSS, CIRCLE and CLOSE); a touch makes the pad the
 * one read again (and shows it).
 * Two fingers off the pad on a screen with mouse support pinch (MenuMouse.pinch: the spoiler log's door map zooms).
 * The layout editor: a finger on a control selects and drags it, a second finger pinches its size; the buttons resize,
 * hide, reset and close. Positions are kept as parts of the screen's width and height (touch_pos_ lines in recvx.ini).
 * Test aid (desktop): RECVX_TOUCH_SIM=1 makes it available (the mouse's left button is a finger in the editor);
 * RECVX_TOUCH_SCRIPT="<frame>:down:<id>:<x>:<y>,<frame>:move:<id>:<x>:<y>,<frame>:up:<id>,..." sends finger events
 * (x, y: 0..1 of the window) at those presented frames, with SDL's mouse twin for the first finger; the log says what
 * the pad did ("touch:" lines).
 */
#include "../ps2_platform.h"
#include "../host/touch.h"
#include "../host/bindings.h"
#include "../host/menu_mouse.h"
#include "../host/settings.h"
#include <SDL3/SDL.h>
#include "../host/mobile.h"
#include <math.h>
#include <stdio.h>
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
static SDL_Gamepad* real[8];          /* the real gamepads, open so their presses are seen */
static Uint64 real_at[8];             /* when each was opened (its first values are no press) */
static SDL_Haptic* haptic;            /* the phone's vibrator */
static volatile int real_plays;       /* a real gamepad played since the last touch: it is the one read (Auto: the pad hides) */
static volatile int gmode;            /* TM_*, from the game thread */
static volatile unsigned confirm_bits, skip_bits, cancel_bits;   /* the key type's buttons, from the game thread */
static volatile int pause_start;      /* START opens the PAUSE menu, else Select (from the game thread) */
static uint64_t edit_at;              /* the editor opens at this presented frame (after the PAUSE menu's press) */
static unsigned tap_bits;             /* a tap's: confirm, in a cutscene or movie also skip; CLOSE's: cancel */
static SDL_AtomicU32 bits_until;      /* a tap's DS2 bits are held until then (SDL_GetTicks, low 32 bits) */
static int look_x, look_y;            /* the look area's drag, 1/64 mouse pixel (atomic) */

typedef struct { SDL_FingerID id; int ctl; float x, y, x0, y0, wx, wy; } Finger;   /* ctl: TC_*, -1 none (a click), -2 a tap,
    -3 on the stick in a menu, not yet moved (x0, y0: where it landed; wx, wy: there in window coordinates) */
static Finger fingers[10];
static int held[TC_N];
static Uint64 hold_until[TC_N];       /* a quick tap stays down this long (ms), so a game frame sees it */
static float stick_bx, stick_by, stick_dx, stick_dy;   /* the stick's base (2D) and its knob (-1..1) */
static unsigned dpad_dir;             /* TM_DPAD: the stick's 8-way direction (touch_dpad bits), kept past a quick tap's lift */
static int stick_floating, fmenu;
static int twin_pad, twin_seen, twin_held;   /* the mouse twin: of a finger on the pad; the last touch's pointer */
static float twin_x, twin_y;

/* the player's layout (the editor, recvx.ini): set = moved, resized or hidden; x, y parts of the screen (0..1) */
typedef struct { float x, y; int scale, hide, set; } TouchPos;
static TouchPos pos[TC_EDIT_N];
static const char* const pos_name[TC_EDIT_N] = { "stick", "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "r3",
                                                 "start", "select", "f", "close" };
static volatile int editing, edit_req;   /* edit_req: touch_edit_begin (any thread), opened by touch_pump */
static int sel = -1;
static struct { SDL_FingerID id, id2; float ox, oy, x, y, x2, y2, d0; int s0; } ed;   /* the dragging finger, the pinching one */

int touch_available(void)
{
    if (avail < 0) {
#ifdef RECVX_MOBILE
        avail = 1;
#else
        sim = SDL_getenv("RECVX_TOUCH_SIM") && SDL_atoi(SDL_getenv("RECVX_TOUCH_SIM"));
        avail = sim;
#endif
    }
    return avail;
}

/* the pad is drawn whole (Auto: not while a real gamepad plays) */
static int shown(void) { return touch_available() && g_touch.mode && !(g_touch.mode == 1 && real_plays); }

static void vibrate(float k, Uint32 ms)
{
    if (haptic) SDL_PlayHapticRumble(haptic, k, ms);
#ifdef RECVX_IOS
    ios_haptic(k, (int)ms);
#endif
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
#ifdef RECVX_IOS
    ios_haptic(k, 1000);
#endif
    if (haptic) { if (k > 0) SDL_PlayHapticRumble(haptic, k, 1000); else SDL_StopHapticRumble(haptic); }   /* (pad.c sends 0 when it ends) */
    return true;
}

#ifdef RECVX_IOS
#define PHONE_HAPTIC ios_haptic_available()
#else
#define PHONE_HAPTIC 0
#endif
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
    host_log("touch: on-screen pad %s, vibrator %s\n", vjoy ? "ready" : SDL_GetError(), haptic || PHONE_HAPTIC ? "found" : "none");
}

/* ---------------------------------------------------------------- layout and state */
static float edge_l(void) { return 320.0f - 320.0f * gs_hor_scale(); }
static float edge_r(void) { return 320.0f + 320.0f * gs_hor_scale(); }

/* the screen's rounded corners, camera and home bar, 2D units from each edge (left, top, right, bottom): the controls stay
   clear of them. iOS only (touch_pump), else 0: Android's app has the whole screen and the player's editor */
static float safe_in[4];
static void keep_in(TouchCtl* c, float l, float r, float top, float bot)   /* a control the player placed (on another screen) */
{
    float hw = c->h ? c->w / 2 : c->w, hh = c->h ? c->h / 2 : c->w;
    if (safe_in[0] + safe_in[1] + safe_in[2] + safe_in[3] <= 0) return;
    if (c->x > r - hw) c->x = r - hw;
    if (c->x < l + hw) c->x = l + hw;
    if (c->y > bot - hh) c->y = bot - hh;
    if (c->y < top + hh) c->y = top + hh;
}

void touch_layout(TouchCtl* c, float l, float r)
{
    float s = g_touch.size / 100.0f, o = 52 * s, b = 24 * s, fx, fy, sy, y2, l0 = l, r0 = r, top = safe_in[1], bot = 480 - safe_in[3];
    l += safe_in[0]; r -= safe_in[2];
    /* clear of the HUD (overlay.cpp hud_draw: the weapon circle or the bar of either style in a bottom corner, up to about
       140 x 115 of the 2D screen): the stick and the face buttons end above y 362, the face buttons a little in from the
       edge; the shoulder buttons above them (beside them at the larger sizes, the face buttons further in) */
    sy = bot - 112 * s < 362 - 64 * s ? bot - 112 * s : 362 - 64 * s;
    fy = bot - 112 * s < 362 - 76 * s ? bot - 112 * s : 362 - 76 * s;
    fx = r - s * (116 + (s > 1 ? 150 * (s - 1) : 0));
    y2 = bot - 340 * s > 96 * s ? bot - 340 * s : 96 * s;
    if (y2 < top + 66 * s) y2 = top + 66 * s;   /* (under Select) */
#define CIRC(i, X, Y, R) c[i] = (TouchCtl){ X, Y, R, 0 }
#define PILL(i, X, Y, W, H) c[i] = (TouchCtl){ X, Y, W, H }
    CIRC(TC_STICK, l + 112 * s, sy, 64 * s);
    CIRC(TC_CROSS, fx, fy + o, b); CIRC(TC_CIRCLE, fx + o, fy, b); CIRC(TC_SQUARE, fx - o, fy, b); CIRC(TC_TRIANGLE, fx, fy - o, b);
    PILL(TC_L1, l + 72 * s, y2 + 44 * s, 80 * s, 34 * s); PILL(TC_L2, l + 72 * s, y2, 80 * s, 34 * s);
    PILL(TC_R1, r - 72 * s, y2 + 44 * s, 80 * s, 34 * s); PILL(TC_R2, r - 72 * s, y2, 80 * s, 34 * s);
    CIRC(TC_R3, r - 200 * s, bot - 42 * s, 20 * s);
    PILL(TC_START, r - 62 * s, top + 30 * s, 76 * s, 30 * s);
    PILL(TC_SELECT, l + 124 * s, top + 30 * s, 76 * s, 30 * s);
    CIRC(TC_FKEY, r - 140 * s, top + 30 * s, 20 * s);   /* (beside Start: the F windows open at the left) */
    PILL(TC_CLOSE, r - 62 * s, bot - 36 * s, 96 * s, 34 * s);   /* (the game's menus only, where no HUD shows) */
    for (int i = 0; i < TC_EDIT_N; i++)
        if (pos[i].set) {
            float k = pos[i].scale / 100.0f;
            c[i].x = l0 + pos[i].x * (r0 - l0); c[i].y = pos[i].y * 480;
            c[i].w *= k; c[i].h *= k;
            keep_in(&c[i], l, r, top, bot);
        }
    {   /* the F list below the F key (above it in the lower half), inside the screen */
        float x = c[TC_FKEY].x, d = c[TC_FKEY].y > 240 ? -1.0f : 1.0f;
        if (x > r - 112 * s) x = r - 112 * s;
        if (x < l + 112 * s) x = l + 112 * s;
        for (int i = 0; i < 4; i++) PILL(TC_F1 + i, x, c[TC_FKEY].y + d * (46 + 40 * i) * s, 220 * s, 34 * s);
    }
    /* the look area: the half without the stick */
    c[TC_LOOK] = c[TC_STICK].x < (l0 + r0) / 2 ? (TouchCtl){ (l0 + 3 * r0) / 4, 240, (r0 - l0) / 2, 480 } : (TouchCtl){ (3 * l0 + r0) / 4, 240, (r0 - l0) / 2, 480 };
#undef CIRC
#undef PILL
}

/* which controls take a touch now. full: the whole pad (shown, or a finger is landing, which shows it); else only the
   game's menus' CROSS, CIRCLE and CLOSE (Auto while a gamepad plays). An overlay window open: only the F key. The game's
   menus with touch as the mouse (taps pick, CLOSE leaves): the stick, CROSS, CIRCLE, CLOSE and the F key. */
static int cur_mode(void) { return pc_movie_on() ? TM_CUT : gmode; }   /* (a movie stops the game's frames) */

static int live_as(int i, int m, int full)
{
    int g = m == TM_GMENU;
    if (editing || !touch_available() || !g_touch.mode) return 0;
    if (i < TC_EDIT_N && pos[i].set && pos[i].hide) return 0;
    if (!full) return g && pad_game_input_enabled() && (i == TC_CROSS || i == TC_CIRCLE || i == TC_CLOSE);
    if (!pad_game_input_enabled()) return i == TC_FKEY || (fmenu && i >= TC_F1 && i <= TC_FEDIT);
    if (m == TM_DPAD) return i == TC_STICK || (i >= TC_CROSS && i <= TC_TRIANGLE) || i == TC_FKEY || (fmenu && i >= TC_F1 && i <= TC_FEDIT);
    if (m != TM_MENU && m != TM_PLAY && m != TM_LOOK && !g) return 0;
    if (i >= TC_F1 && i <= TC_FEDIT) return fmenu;
    if (i == TC_CLOSE) return g;
    if (g && menu_mouse_on()) return i == TC_STICK || i == TC_CROSS || i == TC_CIRCLE || i == TC_FKEY;
    return i != TC_LOOK || m == TM_LOOK;
}
static int live(int i, int m) { return live_as(i, m, shown()); }

static int inside(const TouchCtl* c, float x, float y, float pad)
{
    float dx = x - c->x, dy = y - c->y;
    return c->h ? fabsf(dx) <= c->w / 2 + pad && fabsf(dy) <= c->h / 2 + pad : dx * dx + dy * dy <= (c->w + pad) * (c->w + pad);
}

static int hit_as(float x, float y, int full)
{
    TouchCtl c[TC_N];
    int m = cur_mode(), left;
    touch_layout(c, edge_l(), edge_r());
    for (int i = TC_N - 1; i >= 0; i--)   /* (the F list, the F key and the buttons before the stick and the look area) */
        if (live_as(i, m, full) && i != TC_STICK && i != TC_LOOK && inside(&c[i], x, y, 6 * g_touch.size / 100.0f)) return i;
    if (live_as(TC_STICK, m, full)) {
        float dx = x - c[TC_STICK].x, dy = y - c[TC_STICK].y, r = c[TC_STICK].w * 1.4f;
        if (dx * dx + dy * dy <= r * r) return TC_STICK;
        /* floating, in play: anywhere on the stick's side (45% of the width), below the top row */
        left = c[TC_STICK].x < (edge_l() + edge_r()) / 2;
        if (!g_touch.stick && m != TM_MENU && m != TM_GMENU && m != TM_DPAD && y > 60 * g_touch.size / 100.0f &&
            (left ? x < edge_l() + (edge_r() - edge_l()) * 0.45f : x > edge_r() - (edge_r() - edge_l()) * 0.45f)) return TC_STICK;
    }
    if (live_as(TC_LOOK, m, full) && inside(&c[TC_LOOK], x, y, 0)) return TC_LOOK;
    return -1;
}

static void stick_to(float x, float y)
{
    TouchCtl c[TC_N];
    float travel, dx, dy, len;
    touch_layout(c, edge_l(), edge_r());
    travel = c[TC_STICK].w * 0.8f;
    dx = (x - stick_bx) / travel; dy = (y - stick_by) / travel;
    dpad_dir = touch_dpad_dir(dx, dy);   /* (before the knob is clamped to the travel: the sectors stay 45 degrees out there) */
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
    static unsigned was_dir;
    Uint64 now = SDL_GetTicks();
    int dpad = cur_mode() == TM_DPAD;   /* (the stick is the d-pad: digital directions, as the screen reads them, no axes) */
    Sint16 sx = dpad ? 0 : (Sint16)(stick_dx * 32767), sy = dpad ? 0 : (Sint16)(stick_dy * 32767);
    unsigned dir = touch_dpad();
    if (!vjoy) return;
    if (dir != was_dir) {
        static const int b[4] = { SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT };
        for (int k = 0; k < 4; k++) if ((dir ^ was_dir) >> k & 1) SDL_SetJoystickVirtualButton(vjoy, b[k], dir >> k & 1);
        was_dir = dir;
        if (sim) host_log("touch: frame %llu d-pad %x\n", (unsigned long long)gs_frame_count(), dir);
    }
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

static void press_bits(unsigned bits)   /* the DS2 bits for a moment (touch_pad_bits) */
{
    tap_bits = bits;
    SDL_SetAtomicU32(&bits_until, (Uint32)SDL_GetTicks() + 100);
}

static void finger_down(SDL_FingerID id, float x, float y)
{
    Finger* f = NULL;
    int c, m = cur_mode();
    for (int i = 0; i < 10 && !f; i++) if (!fingers[i].id) f = &fingers[i];
    if (!f) return;
    f->id = id; f->x = x; f->y = y;
    c = f->ctl = hit_as(x, y, 1);
    if (c < 0 && m != TM_MENU && m != TM_PLAY && m != TM_LOOK && m != TM_GMENU && m != TM_DPAD && pad_game_input_enabled()) {   /* no pad: a tap confirms or skips */
        f->ctl = -2;
        press_bits(confirm_bits | (m == TM_CUT ? skip_bits : 0));
        if (sim) host_log("touch: frame %llu tap, buttons %04x\n", (unsigned long long)gs_frame_count(), tap_bits);
        return;
    }
    if (c < 0) return;
    if (c == TC_STICK && (m == TM_MENU || (m == TM_GMENU && menu_mouse_on()))) {   /* a menu's rows may lie under the stick (PAUSE's
        RETURN TO TITLE on a wide screen): there a tap is a click (finger_up) and only a finger that moves drives the stick */
        f->ctl = -3; f->x0 = x; f->y0 = y;
        return;
    }
    held[c]++;
    hold_until[c] = SDL_GetTicks() + 70;
    if (c == TC_STICK) {
        TouchCtl l[TC_N];
        touch_layout(l, edge_l(), edge_r());
        stick_floating = !g_touch.stick && m != TM_MENU && m != TM_GMENU && m != TM_DPAD;
        stick_bx = stick_floating ? x : l[TC_STICK].x;
        stick_by = stick_floating ? y : l[TC_STICK].y;
        stick_to(x, y);
    } else if (c != TC_LOOK && g_touch.vibrate) vibrate(0.5f, 18);
    if (c == TC_FKEY) fmenu = !fmenu;
    if (c >= TC_F1 && c <= TC_F3) { push_hotkey(B_SETTINGS + c - TC_F1); fmenu = 0; }
    if (c == TC_FEDIT) {   /* the editor; in play over the PAUSE menu, so the game waits (its press read before the editor
                              takes the input) */
        fmenu = 0;
        edit_req = 1;
        edit_at = gs_frame_count() + (m == TM_PLAY || m == TM_LOOK ? 15 : 0);
        if ((m == TM_PLAY || m == TM_LOOK) && pause_start) hold_until[TC_START] = SDL_GetTicks() + 120;
        else if (m == TM_PLAY || m == TM_LOOK) press_bits(0x1);   /* (Select, as the back button) */
    }
    if (c == TC_CLOSE) {   /* the game's menus: a right click (the item grid closes, another step goes back); without the mouse cancel */
        if (menu_mouse_on()) __atomic_add_fetch(&g_menu_mouse.right, 1, __ATOMIC_RELAXED);
        else press_bits(cancel_bits);
        if (sim) host_log("touch: frame %llu close\n", (unsigned long long)gs_frame_count());
    }
    apply();
}

static Finger* finger_of(SDL_FingerID id)
{
    for (int i = 0; i < 10; i++) if (fingers[i].id == id) return &fingers[i];
    return NULL;
}

/* finger f off the pad on a screen with mouse support moves to x, y: with another one there, a pinch (the spoiler log's door map) */
__attribute__((cold)) static void pinch(const Finger* f, float x, float y)
{
    for (int i = 0; i < 10; i++) {
        const Finger* o = &fingers[i];
        float d0 = sqrtf((f->x - o->x) * (f->x - o->x) + (f->y - o->y) * (f->y - o->y)),   /* (not hypotf: GLIBC_2.35, past the release floor 2.34) */
              d1 = sqrtf((x - o->x) * (x - o->x) + (y - o->y) * (y - o->y));
        if (!o->id || o == f || o->ctl != -1) continue;
        if (d0 > 8 && d1 > 8) __atomic_add_fetch(&g_menu_mouse.pinch, (int)(1024 * logf(d1 / d0)), __ATOMIC_RELAXED);
        return;
    }
}

static void finger_move(SDL_FingerID id, float x, float y)
{
    Finger* f = finger_of(id);
    if (!f) return;
    if (f->ctl == -3 && (x - f->x0) * (x - f->x0) + (y - f->y0) * (y - f->y0) > 4 * 4) {   /* moved: the stick's (as finger_down) */
        TouchCtl l[TC_N];
        touch_layout(l, edge_l(), edge_r());
        f->ctl = TC_STICK;
        held[TC_STICK]++;
        stick_floating = 0;
        stick_bx = l[TC_STICK].x; stick_by = l[TC_STICK].y;
    }
    if (f->ctl == TC_STICK) { stick_to(x, y); apply(); }
    if (f->ctl == TC_LOOK) {   /* as mouse pixels: half the 4:3 width is 800 at 100% (96 degrees at the mouse's 100%) */
        float k = 2.5f * g_touch.look / 100.0f;
        __atomic_add_fetch(&look_x, (int)((x - f->x) * k * 64), __ATOMIC_RELAXED);
        __atomic_add_fetch(&look_y, (int)((y - f->y) * k * 64), __ATOMIC_RELAXED);
    }
    if (f->ctl == -1 && cur_mode() == TM_MENU) pinch(f, x, y);
    f->x = x; f->y = y;
}

static void finger_up(SDL_FingerID id)
{
    Finger* f = finger_of(id);
    if (!f) return;
    if (f->ctl == -3) {   /* a tap on the stick in a menu: a click there, as a tap elsewhere (its mouse twin was the pad's) */
        SDL_Event e;
        SDL_zero(e);
        e.button.which = SDL_TOUCH_MOUSEID; e.button.button = SDL_BUTTON_LEFT;
        e.button.windowID = SDL_GetWindowID(g_window); e.button.x = f->wx; e.button.y = f->wy;
        for (int d = 1; d >= 0; d--) { e.type = d ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP; menu_mouse_event(&e); }
        twin_x = f->wx; twin_y = f->wy; twin_seen = 1; twin_held = 0;   /* (menu_mouse_update keeps the pointer there) */
        if (sim) host_log("touch: frame %llu stick tap in a menu: a click at %.0f %.0f\n", (unsigned long long)gs_frame_count(), f->wx, f->wy);
    }
    if (f->ctl >= 0 && held[f->ctl]) held[f->ctl]--;
    if (f->ctl == TC_STICK && !held[TC_STICK]) stick_dx = stick_dy = 0;
    f->id = 0;
    apply();
}

static void release_all(void)   /* (the editor opens: nothing stays held) */
{
    memset(fingers, 0, sizeof(fingers));
    memset(held, 0, sizeof(held));
    memset(hold_until, 0, sizeof(hold_until));
    stick_dx = stick_dy = 0;
    apply();
}

/* ---------------------------------------------------------------- the layout editor */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void own(int i)   /* the control's place becomes the player's (from where it is now) */
{
    TouchCtl c[TC_N];
    float l = edge_l(), r = edge_r();
    if (pos[i].set) return;
    touch_layout(c, l, r);
    pos[i] = (TouchPos){ (c[i].x - l) / (r - l), c[i].y / 480, 100, 0, 1 };
}

static void place(int i, float x, float y)
{
    float l = edge_l(), r = edge_r();
    own(i);
    pos[i].x = clampf((x - l) / (r - l), 0, 1);
    pos[i].y = clampf(y / 480, 0, 1);
}

static void resize(int i, int scale)
{
    own(i);
    pos[i].scale = scale < 50 ? 50 : scale > 200 ? 200 : scale;
}

void touch_edit_begin(void) { if (touch_available()) edit_req = 1; }

static void edit_open(void)
{
    edit_req = 0;
    if (editing) return;
    fmenu = 0;
    sel = -1;
    memset(&ed, 0, sizeof(ed));
    release_all();
    editing = 1;
    host_log("touch: layout editor open\n");
}

int touch_editing(void) { return editing; }
int touch_edit_sel(void) { return sel; }
int touch_hidden(int ctl) { return ctl >= 0 && ctl < TC_EDIT_N && pos[ctl].set && pos[ctl].hide; }
int touch_scale(int ctl) { return ctl >= 0 && ctl < TC_EDIT_N && pos[ctl].set ? pos[ctl].scale : 100; }

/* the buttons in a row across the middle, at the first height where no control is under them */
void touch_edit_ui(TouchCtl* b)
{
    static const float rows[] = { 240, 150, 330, 420, 60 };
    TouchCtl c[TC_N];
    float l = edge_l(), r = edge_r(), w = (r - l) - 16 < 520 ? ((r - l) - 16 - 4 * 6) / 5 : 96, x0 = (l + r) / 2 - (5 * w + 4 * 6) / 2, y = rows[0];
    touch_layout(c, l, r);
    for (int k = 0; k < 5; k++) {
        int clear = 1;
        for (int i = 0; i < TC_EDIT_N && clear; i++) {
            float hw = c[i].h ? c[i].w / 2 : c[i].w, hh = c[i].h ? c[i].h / 2 : c[i].w;
            if (i == sel && ed.id) continue;   /* (the one being dragged) */
            if (c[i].x + hw > x0 && c[i].x - hw < x0 + 5 * w + 24 && c[i].y + hh > rows[k] - 17 && c[i].y - hh < rows[k] + 17) clear = 0;
        }
        if (clear) { y = rows[k]; break; }
    }
    for (int i = 0; i < TE_N; i++) b[i] = (TouchCtl){ x0 + w / 2 + i * (w + 6), y, w, 34 };
}

static void edit_button(int i)
{
    if (i == TE_DONE) {
        editing = 0;
        sel = -1;
        settings_save_later();
        host_log("touch: layout editor closed\n");
        return;
    }
    if (i == TE_RESET) { memset(pos, 0, sizeof(pos)); sel = -1; }
    else if (sel < 0) return;
    else if (i == TE_HIDE) { own(sel); pos[sel].hide = !pos[sel].hide; }
    else resize(sel, touch_scale(sel) + (i == TE_BIGGER ? 10 : -10));
    if (g_touch.vibrate) vibrate(0.5f, 18);
    if (sim) host_log("touch: editor button %d, control %d at %.3f %.3f size %d hidden %d\n", i, sel, sel >= 0 ? pos[sel].x : 0.0,
                      sel >= 0 ? pos[sel].y : 0.0, touch_scale(sel), touch_hidden(sel));
    settings_save_later();
}
void touch_edit_done(void) { if (editing) edit_button(TE_DONE); }

static void edit_down(SDL_FingerID id, float x, float y)
{
    TouchCtl b[TE_N], c[TC_N];
    if (ed.id && !ed.id2 && sel >= 0) {   /* a second finger: pinch the selected control */
        ed.id2 = id; ed.x2 = x; ed.y2 = y;
        ed.d0 = sqrtf((x - ed.x) * (x - ed.x) + (y - ed.y) * (y - ed.y));
        ed.s0 = touch_scale(sel);
        return;
    }
    if (ed.id) return;
    touch_edit_ui(b);
    for (int i = 0; i < TE_N; i++) if (inside(&b[i], x, y, 2)) { edit_button(i); return; }
    touch_layout(c, edge_l(), edge_r());
    for (int i = TC_EDIT_N - 1; i >= 0; i--)
        if (inside(&c[i], x, y, 6)) {
            sel = i;
            ed.id = id; ed.x = x; ed.y = y; ed.ox = c[i].x - x; ed.oy = c[i].y - y;
            if (sim) host_log("touch: editor picks control %d\n", i);
            return;
        }
}

static void edit_move(SDL_FingerID id, float x, float y)
{
    if (id == ed.id) { ed.x = x; ed.y = y; }
    else if (id == ed.id2) { ed.x2 = x; ed.y2 = y; }
    else return;
    if (ed.id2 && ed.d0 > 8) resize(sel, (int)(ed.s0 * sqrtf((ed.x2 - ed.x) * (ed.x2 - ed.x) + (ed.y2 - ed.y) * (ed.y2 - ed.y)) / ed.d0));
    else if (!ed.id2) place(sel, x + ed.ox, y + ed.oy);
}

static void edit_up(SDL_FingerID id)
{
    if (id == ed.id) {
        if (sim && sel >= 0) host_log("touch: editor drops control %d at %.3f %.3f size %d\n", sel, pos[sel].x, pos[sel].y, touch_scale(sel));
        memset(&ed, 0, sizeof(ed));
        settings_save_later();
    } else if (id == ed.id2) {   /* the pinch ends: the first finger drags on from where it is */
        TouchCtl c[TC_N];
        touch_layout(c, edge_l(), edge_r());
        ed.id2 = 0;
        ed.ox = c[sel].x - ed.x; ed.oy = c[sel].y - ed.y;
        settings_save_later();
    }
}

int touch_ini_line(const char* key, const char* value)
{
    float x, y;
    int s, shown_;
    if (strncmp(key, "touch_pos_", 10)) return 0;
    for (int i = 0; i < TC_EDIT_N; i++)
        if (!strcmp(key + 10, pos_name[i]) && sscanf(value, "%f %f %d %d", &x, &y, &s, &shown_) == 4 && isfinite(x) && isfinite(y))   /* (not "nan"/"inf") */
            pos[i] = (TouchPos){ clampf(x, 0, 1), clampf(y, 0, 1), s < 50 ? 50 : s > 200 ? 200 : s, !shown_, 1 };
    return 1;
}

void touch_ini_write(void* fp)
{
    for (int i = 0; i < TC_EDIT_N; i++)
        if (pos[i].set) fprintf((FILE*)fp, "touch_pos_%s = %.4f %.4f %d %d\n", pos_name[i], pos[i].x, pos[i].y, pos[i].scale, !pos[i].hide);
}

/* ---------------------------------------------------------------- events */
static void to_screen(float wx, float wy, float* x, float* y)   /* window pixels -> 2D */
{
    gs_window_to_screen(wx, wy, x, y);
}

static void set_real(int on, const char* why)
{
    if (real_plays == on) return;
    real_plays = on;
    pad_devices_changed();
    host_log("touch: %s\n", why);
}

int touch_event(const void* ev)
{
    const SDL_Event* e = (const SDL_Event*)ev;
    int ww = 1, wh = 1;
    float x, y;
    if (avail <= 0) return 0;
    switch (e->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (e->gdevice.which == vid) break;
        for (int i = 0; i < 8; i++)
            if (!real[i]) {
                real[i] = SDL_OpenGamepad(e->gdevice.which);
                real_at[i] = SDL_GetTicks();
                host_log("touch: gamepad %u \"%s\" connected\n", (unsigned)e->gdevice.which, real[i] ? SDL_GetGamepadName(real[i]) : SDL_GetError());
                break;
            }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED: {
        int left = 0;
        for (int i = 0; i < 8; i++)
            if (real[i] && SDL_GetGamepadID(real[i]) == e->gdevice.which) { SDL_CloseGamepad(real[i]); real[i] = NULL; }
            else if (real[i]) left++;
        if (!left) set_real(0, "no gamepad left, the on-screen pad plays");
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (e->gbutton.which == vid || real_plays || !g_touch.mode) break;
        if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {   /* a stick past half or a trigger pressed, not a gamepad's first values */
            int i = 0;
            while (i < 8 && !(real[i] && SDL_GetGamepadID(real[i]) == e->gaxis.which)) i++;
            if (abs(e->gaxis.value) < 16000 || (i < 8 && SDL_GetTicks() - real_at[i] < 1500) ||
                ((e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) && e->gaxis.value < 0)) break;
        }
        set_real(1, g_touch.mode == 1 ? "a gamepad plays, the on-screen pad hides" : "a gamepad plays");
        break;
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        if (e->tfinger.touchID == SDL_MOUSE_TOUCHID || e->tfinger.touchID == SDL_PEN_TOUCHID) break;
        if (e->type == SDL_EVENT_FINGER_DOWN && g_touch.mode) set_real(0, "the on-screen pad plays");
        SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
        to_screen(e->tfinger.x * ww, e->tfinger.y * wh, &x, &y);
        if (editing) {
            if (e->type == SDL_EVENT_FINGER_DOWN) edit_down(e->tfinger.fingerID + 1, x, y);
            else if (e->type == SDL_EVENT_FINGER_MOTION) edit_move(e->tfinger.fingerID + 1, x, y);
            else edit_up(e->tfinger.fingerID + 1);
            return 1;
        }
        if (e->type == SDL_EVENT_FINGER_DOWN) {   /* (+ 1: 0 is a free slot) */
            Finger* f;
            int lw, lh;
            SDL_GetWindowSize(g_window, &lw, &lh);
            if (!shown() || overlay_covers(e->tfinger.x * lw, e->tfinger.y * lh)) break;
            finger_down(e->tfinger.fingerID + 1, x, y);
            if ((f = finger_of(e->tfinger.fingerID + 1))) f->wx = e->tfinger.x * lw, f->wy = e->tfinger.y * lh;
        }
        else if (e->type == SDL_EVENT_FINGER_MOTION) finger_move(e->tfinger.fingerID + 1, x, y);
        else {
            Finger* f = finger_of(e->tfinger.fingerID + 1);
            if (f && f->ctl == -3 && e->type == SDL_EVENT_FINGER_CANCELED) f->ctl = -1;   /* (no click) */
            finger_up(e->tfinger.fingerID + 1);
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        int m = cur_mode(), d = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN, u = e->type == SDL_EVENT_MOUSE_BUTTON_UP;
        float px = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.x : e->button.x, py = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.y : e->button.y;
        float k = SDL_GetWindowPixelDensity(g_window);
        SDL_MouseID which = e->type == SDL_EVENT_MOUSE_MOTION ? e->motion.which : e->button.which;
        if (editing) {   /* the editor takes every touch; a mouse is a finger there (DeX, a Chromebook; the desktop test aid's) */
            if (which == SDL_TOUCH_MOUSEID) return 1;
            if (overlay_windows_open() || ((d || u) && e->button.button == SDL_BUTTON_RIGHT)) break;   /* (an F window over it; the right
                                                                                                           button is DONE: overlay.cpp) */
            to_screen(px * k, py * k, &x, &y);
            if (d && e->button.button == SDL_BUTTON_LEFT) edit_down(1000, x, y);
            else if (u && e->button.button == SDL_BUTTON_LEFT) edit_up(1000);
            else if (!d && !u) edit_move(1000, x, y);
            return 1;
        }
        if (which != SDL_TOUCH_MOUSEID) { twin_seen = 0; break; }
        /* a twin (it comes before its finger's event): the pad's when the finger lands on a control, or anywhere in play
           (the touch shows the pad, so it counts as shown) */
        if (d) {
            to_screen(px * k, py * k, &x, &y);
            twin_pad = g_touch.mode && pad_game_input_enabled() && (m == TM_PLAY || m == TM_LOOK || hit_as(x, y, 1) >= 0);
            if (!pad_game_input_enabled() && shown() && hit_as(x, y, 1) >= 0 && !overlay_covers(px, py)) twin_pad = 1;   /* (the F key beside an overlay window) */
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
void touch_set_mode(int mode, unsigned confirm, unsigned skip, unsigned cancel, int pause)
{
    if (sim && mode != gmode) host_log("touch: frame %llu mode %d\n", (unsigned long long)gs_frame_count(), mode);   /* (TM_*: the checks) */
    gmode = mode; confirm_bits = confirm; skip_bits = skip; cancel_bits = cancel; pause_start = pause;
}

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
    *wanted = touch_available() && g_touch.mode && !real_plays;
    return avail > 0 ? vid : 0;
}

int touch_visible(int* mode)
{
    int m = cur_mode();
    *mode = m;
    if (editing) return 1;
    if (!touch_available() || !g_touch.mode) return 0;
    if (!shown()) return m == TM_GMENU && pad_game_input_enabled();   /* (Auto, a gamepad plays: the menus' CROSS, CIRCLE, CLOSE) */
    return m == TM_MENU || m == TM_PLAY || m == TM_LOOK || m == TM_GMENU || m == TM_DPAD || !pad_game_input_enabled();
}

int touch_live(int ctl) { return live(ctl, cur_mode()); }

int touch_state(int ctl, float* dx, float* dy)
{
    if (ctl == TC_STICK) { *dx = stick_dx; *dy = stick_dy; }
    return held[ctl] > 0;
}

unsigned touch_dpad(void) { return cur_mode() == TM_DPAD && (held[TC_STICK] > 0 || SDL_GetTicks() < hold_until[TC_STICK]) ? dpad_dir : 0; }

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

#ifdef RECVX_IOS
static void safe_area(void)   /* each turn: a rotation, another screen or window size changes it */
{
    SDL_Rect a;
    int w, h;
    float k = SDL_GetWindowPixelDensity(g_window), x0, y0, x1, y1;
    if (!SDL_GetWindowSafeArea(g_window, &a) || !SDL_GetWindowSize(g_window, &w, &h) || a.w <= 0 || a.h <= 0) return;
    gs_window_to_screen(a.x * k, a.y * k, &x0, &y0);
    gs_window_to_screen((a.x + a.w) * k, (a.y + a.h) * k, &x1, &y1);
    safe_in[0] = fmaxf(0, x0 - edge_l()); safe_in[1] = fmaxf(0, y0);
    safe_in[2] = fmaxf(0, edge_r() - x1); safe_in[3] = fmaxf(0, 480 - y1);
}
#endif

void touch_pump(void)
{
    static const char* p;
    static int checked;
    static float fx[16], fy[16];
    uint64_t now;
    if (!touch_available()) return;
#ifdef RECVX_IOS
    safe_area();
#endif
    if (edit_req && gs_frame_count() >= edit_at) edit_open();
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
