/*
 * Touch controls (touch.h, docs/ANDROID.md "Controls"), main thread unless noted. Each finger owns the control it landed
 * on until it is lifted: the left stick (floating: centred where the thumb lands, in play; fixed: its ring), a button, the
 * F key (a list of the F1/F2/F3 windows and the layout editor), CLOSE (the game's menus: a right click, which leaves them)
 * or, with the third-person camera, the look area (the half without the stick). The buttons and the stick are a virtual
 * SDL gamepad, so the game sees a controller: the gamepad bindings, both control schemes and the menus' button icons apply
 * as they are (the dead zones too: Movement Dead Zone, the game's own for the classic scheme).
 * SDL turns the first finger into mouse events (which = SDL_TOUCH_MOUSEID) before the finger event: in play and in the menus
 * all of them are swallowed here (an F window gets them), so one touch never does two things. On a screen that takes taps a
 * finger is either a control's or the menu's, from where it lands until it is lifted ("a finger on a menu"): lifted where it
 * landed it is a click there, moved up or down it scrolls the list and presses nothing, moved sideways it holds a slider's knob
 * where the screen has some. No control lies over such a screen (touch_layout_for): the stick, CROSS, CIRCLE and the F key are
 * shown in the free strips beside it where those are wide enough, else BACK alone, in the empty line above it. (With Mouse In
 * Menus off nothing takes taps: the whole pad.) In a cutscene, a
 * movie or another screen without the pad a tap presses the key type's confirm (and, in a cutscene or movie, skip)
 * buttons. On a screen the game reads with the d-pad (TM_DPAD, touch_glue.c dpad_screen) the stick is a d-pad: its
 * 8-way direction from the ring's centre goes out as the gamepad's d-pad buttons (no axes), a quick tap held as a
 * button's, so the game's own repeat applies; a tap off the pad does nothing there. A real gamepad's press makes it the
 * gamepad read (Auto also hides the pad, but for the game's menus' CROSS, CIRCLE and CLOSE); a touch makes the pad the
 * one read again (and shows it).
 * The aim button ("Aim" Toggle; any button that aims now, the plain and the free aim: touch_glue.c says which) stays down after a
 * tap (aim_ctl) until the next one: aim and fire are under the same thumb. The game thread lets go of it where the player cannot
 * go on aiming (touch_glue.c aim_state), and here a menu, a turned device, the background or a gamepad does.
 * The weapon wheel's button (R3) works held, as on a controller, and tapped: the wheel stays open (wheel_ctl) until a weapon is
 * picked, by a tap on it or with the stick, or a tap lands beside it. While it is up the stick is a d-pad (it does not walk),
 * and what it held as the wheel came or went counts for nothing until it is let go.
 * Two fingers off the pad on a screen with mouse support pinch (MenuMouse.pinch: the spoiler log's door map zooms).
 * The layout editor: a finger on a control selects and drags it, a second finger pinches its size; the buttons resize,
 * hide, reset and close. Positions are kept as parts of the screen's width and height (touch_pos_ lines in recvx.ini).
 * Test aid (desktop): RECVX_TOUCH_SIM=1 makes it available (the mouse's left button is a finger in the editor);
 * RECVX_TOUCH_SCRIPT="<frame>:down:<id>:<x>:<y>,<frame>:move:<id>:<x>:<y>,<frame>:up:<id>,..." sends finger events
 * (x, y: 0..1 of the window) at those presented frames, with SDL's mouse twin for the first finger; RECVX_TOUCH_SAFE="l,t,r,b"
 * the window's unsafe edges in pixels, as iOS gives them; the log says what
 * the pad did ("touch:" lines).
 */
#include "../ps2_platform.h"
#include "../host/touch.h"
#include "../host/bindings.h"
#include "../host/menu_mouse.h"
#include "../host/settings.h"
#include "../host/lang.h"
#include <SDL3/SDL.h>
#include "../host/mobile.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

TouchConfig g_touch = { .mode = 1, .size = 100, .opacity = 50, .style = 1, .stick = 0, .look = 100, .vibrate = 1, .aim = 1 };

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
static volatile int has_back;         /* the menu has something to go back to (from the game thread) */
static volatile int pause_start;      /* START opens the PAUSE menu, else Select (from the game thread) */
static uint64_t edit_at;              /* the editor opens at this presented frame (after the PAUSE menu's press) */
static unsigned tap_bits;             /* a tap's: confirm, in a cutscene or movie also skip; CLOSE's: cancel */
static SDL_AtomicU32 bits_until;      /* a tap's DS2 bits are held until then (SDL_GetTicks, low 32 bits) */
static volatile int finger_plays = -1;   /* touch_pointer: the last input was a finger's (-1: none yet) */
static int look_x, look_y;            /* the look area's drag, 1/64 mouse pixel (atomic) */

typedef struct { SDL_FingerID id; int ctl, cell; float x, y; } Finger;   /* ctl: TC_*, -1 none (a menu's: gest), -2 a tap, -4 spent (it
    held a control as another kind of screen came up) */
static Finger fingers[10];
static int held[TC_N];
static Uint64 hold_until[TC_N];       /* a quick tap stays down this long (ms) at least, and until the game saw it: quick() */
#define SEEN 2                          /* the game's pad reads that must have seen a tap (the second one ends the first one's game frame) */
#define SEEN_MS 1000                    /* ... but no longer than this: nothing reads the pad (a door loads, a movie) */
static int tap_reads[TC_N], bits_reads;   /* those reads since the finger came down (touch_pad_read, game thread; atomic) */
static volatile unsigned aim_ctls;    /* the controls that aim now, a bit each (touch_aim_set, game thread) */
static volatile unsigned aim_knives;  /* ... those that draw the quick knife */
static int aim_was;                   /* the aim button that was on as the knife's was tapped, 0 none (atomic) */
static volatile int aim_pause;        /* the weapon comes down for a moment (touch_aim_pause, game thread) */
static int aim_ctl;                   /* the one a tap left on (TC_*), 0 none (atomic) */
static volatile unsigned wheel_ctls, wheel_page;   /* the controls that open the weapon wheel, and turn its page (touch_wheel_set, game thread) */
static volatile int wheel_up;         /* it is up (game thread) */
static int wheel_ctl;                 /* the control whose tap left it open (TC_*), 0 none (atomic) */
static unsigned wheel_tapped;         /* its parts tapped (atomic) */
static Uint64 wheel_at;               /* when its button went down (ms), 0 once something was picked: no tap (atomic) */
static volatile int wheel_stick;      /* it is up by a button of ours: the stick picks (apply) */
static int stick_stale;               /* ... but not with where it stood as the wheel came up */
static float stick_bx, stick_by, stick_dx, stick_dy;   /* the stick's base (2D) and its knob (-1..1) */
static unsigned dpad_dir;             /* TM_DPAD: the stick's 8-way direction (touch_dpad bits), kept past a quick tap's lift */
static volatile int bag_n;            /* the panel's cells that take taps (touch_set_bag, game thread) */
static int bag_tapped = -1;           /* the cell tapped (atomic) */
static int stick_floating, fmenu;
static int twin_pad, twin_seen, twin_held;   /* the mouse twin: swallowed; the pointer a finger on a menu left there, held */
static float twin_x, twin_y;

/* the player's layout (the editor, recvx.ini): set = moved, resized or hidden; x, y parts of the screen (0..1) */
typedef struct { float x, y; int scale, hide, set; } TouchPos;
static TouchPos pos_of[2][TC_EDIT_N];  /* sideways, upright (parts of the deck) */
static volatile int up;                /* the upright layout (touch.h), as of the last shape_change */
static TouchCtl deck;                  /* its lower part, 2D space */
#define pos pos_of[up]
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
/* the app goes to the background: SDL tells its watchers only, never the event queue; touch_pump then lets everything go
   (the fingers' ends may never come) */
static SDL_AtomicInt gone_back;
static bool SDLCALL back_watch(void* ud, SDL_Event* e)
{
    (void)ud;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) SDL_SetAtomicInt(&gone_back, 1);
    return true;
}

void touch_init(void)
{
    SDL_VirtualJoystickDesc d;
    if (!touch_available()) return;
    SDL_AddEventWatch(back_watch, NULL);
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
   clear of them (touch_pump; a test's RECVX_TOUCH_SAFE). Android: the camera's cut-out, only upright: sideways its app has the whole
   screen and the player's editor */
static float safe_in[4], safe_px[4];   /* (safe_px: the same edges in window pixels) */
static int side_cam;                    /* ... a camera at the right is not kept free (safe_use) */
static void keep_in(TouchCtl* c, float l, float r, float top, float bot)   /* a control the player placed (on another screen) */
{
    float hw = c->h ? c->w / 2 : c->w, hh = c->h ? c->h / 2 : c->w;
    if (!up && safe_in[0] + safe_in[1] + safe_in[2] + safe_in[3] <= 0) return;
    if (c->x > r - hw) c->x = r - hw;
    if (c->x < l + hw) c->x = l + hw;
    if (c->y > bot - hh) c->y = bot - hh;
    if (c->y < top + hh) c->y = top + hh;
}

int touch_upright(int ww, int wh, float* x, float* y, float* k)
{
    if (!touch_available() || !g_touch.mode || wh <= ww) return 0;
    *x = safe_px[0]; *y = safe_px[1];
    *k = (ww - safe_px[0] - safe_px[2]) / 640.0f;
    return *k > 0 && (wh - safe_px[1] - safe_px[3]) / *k >= 480 + UPRIGHT_MIN_DECK;
}
int touch_upright_now(void) { return up; }
int touch_corner_camera(void) { return up && side_cam; }
int touch_deck(TouchCtl* d)
{
    *d = deck;
    return !up ? 0 : editing || shown() ? 2 : 1;
}

static int inside(const TouchCtl* c, float x, float y, float pad)
{
    float dx = x - c->x, dy = y - c->y;
    return c->h ? fabsf(dx) <= c->w / 2 + pad && fabsf(dy) <= c->h / 2 + pad : dx * dx + dy * dy <= (c->w + pad) * (c->w + pad);
}

/* the area the player's places are parts of: the screen, or the deck */
static TouchCtl area(float l, float r) { return up ? deck : (TouchCtl){ (l + r) / 2, 240, r - l, 480 }; }

static void own_places(TouchCtl* c, float l, float r, float top, float bot)
{
    TouchCtl a = area(edge_l(), edge_r());
    for (int i = 0; i < TC_EDIT_N; i++)
        if (pos[i].set) {
            float k = pos[i].scale / 100.0f;
            c[i].x = a.x + (pos[i].x - 0.5f) * a.w; c[i].y = a.y + (pos[i].y - 0.5f) * a.h;
            c[i].w *= k; c[i].h *= k;
            keep_in(&c[i], l, r, top, bot);
        }
}

TouchCtl touch_word(const TouchCtl* c, int ctl)
{
    const TouchCtl* t = &c[ctl];
    float u = t->w / (up ? 34 : 24), l = up ? 0 : edge_l() + safe_in[0], r = up ? 640 : edge_r() - safe_in[2];
    TouchCtl b[2] = { { 0 } };
    /* CIRCLE and SQUARE: in the middle of the four; else at the right, or the left where something is in the way */
    float w = (ctl == TC_CIRCLE || ctl == TC_SQUARE ? 48 : up ? 84 : 60) * u;
    for (int k = 0; k < 2; k++) {
        int clear = 1, right = (ctl == TC_CIRCLE) == k;
        b[k] = (TouchCtl){ t->x + (right ? 1 : -1) * (t->w + 4 * u + w / 2), t->y, w, 14 * u };
        for (int i = TC_STICK; i < TC_CLOSE && clear; i++) {
            float hw = c[i].h ? c[i].w / 2 : c[i].w, hh = c[i].h ? c[i].h / 2 + 16 * u : c[i].w;   /* (a pill's word above or below it) */
            if (i != ctl && !touch_hidden(i) && fabsf(c[i].x - b[k].x) < hw + w / 2 && fabsf(c[i].y - b[k].y) < hh + b[k].h / 2) clear = 0;
        }
        if (clear && b[k].x - w / 2 >= l && b[k].x + w / 2 <= r) return b[k];
    }
    return b[0];
}

/* The controls on the deck, one line each: x from its left or right edge or its middle, y up from its bottom, of a DECK_H high
   layout that is made as large as the deck allows ("Size" 100%; more than fits is not given). At its top the panel with the
   health meter and the bag: on a tall deck (a phone) above the controls, else between the shoulder buttons, SELECT and START
   moved down out of its way. */
#define DECK_H 366.0f
#define PANEL_H 170.0f                  /* the panel above the controls: at least this high */
static void deck_layout(TouchCtl* c, int own)
{
    float l = deck.x - deck.w / 2, r = deck.x + deck.w / 2, m = deck.x, bot = deck.y + deck.h / 2, top = deck.y - deck.h / 2;
    int tall = deck.h >= DECK_H * 1.1f + PANEL_H;
    float fit = fminf((deck.h - (tall ? PANEL_H : 0)) / DECK_H, tall ? 1.25f : 1.1f), s = fit * g_touch.size / 100.0f, u, w;
    if (s > fit) s = fit;
#define AT(i, X, Y, W, H) c[i] = (TouchCtl){ X, bot - (Y) * s, (W) * s, (H) * s }
    AT(TC_L2, l + 66 * s, 338, 96, 38);        AT(TC_R2, r - 66 * s, 338, 96, 38);
    AT(TC_L1, l + 66 * s, 282, 96, 38);        AT(TC_R1, r - 66 * s, 282, 96, 38);
    if (tall) { AT(TC_SELECT, m - 56 * s, 338, 88, 34); AT(TC_START, m + 56 * s, 338, 88, 34); AT(TC_CLOSE, m, 232, 104, 38); }
    else      { AT(TC_SELECT, m - 45 * s, 200, 82, 32); AT(TC_START, m + 45 * s, 200, 82, 32); AT(TC_CLOSE, m - 4 * s, 126, 64, 34); }
    AT(TC_STICK, l + 130 * s, 126, 84, 0);
    AT(TC_TRIANGLE, r - 126 * s, 188, 34, 0);  AT(TC_CROSS, r - 126 * s, 64, 34, 0);
    AT(TC_SQUARE, r - 188 * s, 126, 34, 0);    AT(TC_CIRCLE, r - 64 * s, 126, 34, 0);
    AT(TC_FKEY, m - 38 * s, 46, 25, 0);        AT(TC_R3, m + 38 * s, 46, 25, 0);
    if (own) own_places(c, l, r, top, bot);
    for (int i = 0; i < 4; i++) AT(TC_F1 + i, m, 208 - 36 * i, 250, 34);
#undef AT
    u = bot - (tall ? 364 : 228) * s;   /* the panel's lower edge */
    w = tall ? deck.w - 20 : deck.w - 2 * 126 * s;
    c[TC_BAG] = (TouchCtl){ m, (top + 8 + u) / 2, w, u - top - 8 };
    c[TC_LOOK] = deck;   /* (hit_as: the picture too, and the deck's half without the stick) */
}

void touch_bag(int n, TouchCtl* meter, TouchCtl* cell)
{
    TouchCtl c[TC_N], p;
    const float gap = 4;
    int cols = n / 4 * 2, k;   /* two rows; 8 cells: 4 and 4, 10: 6 and 4, so the halves of a two-slot item always lie side by side */
    float hm, ch, cw, x0, y0;
    if (n != 8) cols = 6;
    deck_layout(c, 0);
    p = c[TC_BAG];
    hm = fminf(p.h * 0.32f, 84);
    cw = fminf((p.w - 5 * gap) / (n == 8 ? 5 : 6), (p.h - hm - 2 * gap) / 2 * 68 / 48);   /* (an icon's shape) */
    ch = cw * 48 / 68;
    y0 = p.y - p.h / 2;
    x0 = p.x - ((n == 8 ? 5 : 6) * (cw + gap) - gap) / 2;
    *meter = (TouchCtl){ p.x, y0 + hm / 2, 2 * (p.x - x0), hm };
    y0 += hm + gap;
    for (k = 0; k < n; k++) cell[k + 1] = (TouchCtl){ x0 + k % cols * (cw + gap) + cw / 2, y0 + k / cols * (ch + gap) + ch / 2, cw, ch };
    cell[0] = (TouchCtl){ x0 + (n == 8 ? 4 : 5) * (cw + gap) + cw / 2, y0 + (ch + gap) + ch / 2, cw, ch };
}
static int bag_hit(float x, float y)
{
    TouchCtl meter, c[11];
    int n = bag_n;
    if (!n) return -1;
    touch_bag(n, &meter, c);
    for (int i = 0; i <= n; i++) if (inside(&c[i], x, y, 2)) return i;   /* (the gap's halves too) */
    return -1;
}
void touch_set_bag(int n) { bag_n = n; }
int touch_take_bag(void) { return __atomic_exchange_n(&bag_tapped, -1, __ATOMIC_RELAXED); }

static void layout(TouchCtl* c, float l, float r, int own)   /* own: the player's places */
{
    if (up) { deck_layout(c, own); return; }
    float s = g_touch.size / 100.0f, o = 52 * s, b = 24 * s, fx, fy, sy, y2, l0 = l, r0 = r, top = safe_in[1], bot = 480 - safe_in[3];
    l += safe_in[0]; r -= safe_in[2];
    /* clear of the HUD (overlay.cpp hud_draw: the weapon circle or the bar of either style in a bottom corner, up to about
       140 x 115 of the 2D screen): the stick and the face buttons end above y 362, the face buttons a little in from the
       edge; the shoulder buttons above them (beside them at the larger sizes, the face buttons further in) */
    sy = bot - 112 * s < 362 - 64 * s ? bot - 112 * s : 362 - 64 * s;
    fy = bot - 112 * s < 362 - 76 * s ? bot - 112 * s : 362 - 76 * s;
    fx = r - s * (116 + (s > 1 ? 150 * (s - 1) : 0));
    y2 = bot - 340 * s > 96 * s ? bot - 340 * s : 96 * s;
    if (s < 1 && y2 > fy - 141 * s) y2 = fy - 141 * s;   /* (a small pad: L1 and R1 above the stick and TRIANGLE, not on them) */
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
    if (own) own_places(c, l, r, top, bot);
    {   /* the F list below the F key (above it in the lower half), inside the screen */
        float x = c[TC_FKEY].x, d = c[TC_FKEY].y > 240 ? -1.0f : 1.0f;
        if (x > r - 112 * s) x = r - 112 * s;
        if (x < l + 112 * s) x = l + 112 * s;
        for (int i = 0; i < 4; i++) PILL(TC_F1 + i, x, c[TC_FKEY].y + d * (46 + 40 * i) * s, 220 * s, 34 * s);
    }
    /* the look area: the half without the stick */
    c[TC_BAG] = (TouchCtl){ 0 };
    c[TC_LOOK] = c[TC_STICK].x < (l0 + r0) / 2 ? (TouchCtl){ (l0 + 3 * r0) / 4, 240, (r0 - l0) / 2, 480 } : (TouchCtl){ (3 * l0 + r0) / 4, 240, (r0 - l0) / 2, 480 };
#undef CIRC
#undef PILL
}

void touch_layout(TouchCtl* c, float left, float right) { layout(c, left, right, 1); }

static int cur_mode(void) { return pc_movie_on() ? TM_CUT : gmode; }   /* (a movie stops the game's frames) */
/* a screen that takes taps: a finger off the pad is its (not while it waits for a button to bind: the pad's are wanted) */
static int tap_menu(int m) { return (m == TM_MENU || m == TM_GMENU) && menu_mouse_on() && bind_capture_left_ms() <= 0; }

int touch_tap_menu(int m) { return tap_menu(m); }

#define STRIP_MIN 56.0f                 /* a strip beside the menu narrower than this holds no controls */
static float strip(float l, float r)    /* how wide the free strips beside the 640 wide menu are (0: too narrow, or the screen draws there) */
{
    float a = -4 - (l + safe_in[0]), b = r - safe_in[2] - 644, w = a < b ? a : b;
    return w < STRIP_MIN || g_menu_mouse.grab[2] > 640 ? 0 : w;
}

/* the controls as the screen of mode m shows them: where it takes taps none lies over it. A control the player placed clear of it
   stays there; the others go to the middle of their side's strip, smaller if they must be. BACK without a strip: the empty line
   above every menu (y < TOUCH_MENU_TOP) */
void touch_layout_for(TouchCtl* c, float l, float r, int m)
{
    static const int set[] = { TC_STICK, TC_CROSS, TC_CIRCLE, TC_FKEY, TC_CLOSE };
    float w, al = l + safe_in[0], ar = r - safe_in[2];
    layout(c, l, r, 1);
    if (up || (!tap_menu(m) && m != TM_DPAD)) return;   /* (upright: the deck lies over nothing) */
    if (!(w = strip(l, r)) || m == TM_DPAD) {
        float bw = 84, h = 28, y = safe_in[1] + 5 + h / 2;
        if (y > TOUCH_MENU_TOP - h / 2) y = TOUCH_MENU_TOP - h / 2;
        c[TC_CLOSE] = w ? (TouchCtl){ (ar + 644) / 2, safe_in[1] + 28, w - 4 < 96 ? w - 4 : 96, 34 } : (TouchCtl){ lang_rtl_text() ? (al > 6 ? al : 6) + bw / 2 : (ar < 634 ? ar : 634) - bw / 2, y, bw, h };   /* (Arabic: the titles are at the right) */
        return;
    }
    for (int own = 1; own >= 0; own--) {   /* (the player's places; where they do not go together here, the default ones) */
        int clash = 0, left = c[TC_STICK].x < (l + r) / 2;   /* the stick's side */
        for (int k = 0; k < 5; k++) {
            TouchCtl* t = &c[set[k]];
            int side = (set[k] == TC_STICK) == left;   /* 1 the left strip */
            float hw = t->h ? t->w / 2 : t->w, max = w / 2 - (t->h ? 2 : 0);
            if (t->x + hw <= -4 || t->x - hw >= 644) continue;
            if (hw > max) { t->w *= max / hw; }
            t->x = side ? (al - 4) / 2 : (ar + 644) / 2;
        }
        for (int k = 0; k < 5; k++) for (int j = 0; j < k; j++) {
            const TouchCtl *a = &c[set[j]], *b = &c[set[k]];
            float ax = a->h ? a->w / 2 : a->w, ay = a->h ? a->h / 2 : a->w, bx = b->h ? b->w / 2 : b->w, by = b->h ? b->h / 2 : b->w;
            if (fabsf(a->x - b->x) < ax + bx && fabsf(a->y - b->y) < ay + by) clash = 1;
        }
        if (!clash || !own) break;
        layout(c, l, r, 0);
    }
}

/* which controls take a touch now. full: the whole pad (shown, or a finger is landing, which shows it); else only the
   game's menus' CROSS, CIRCLE and BACK (Auto while a gamepad plays). An overlay window open: only the F key. A screen that
   takes taps: BACK, and with room beside it the stick, CROSS, CIRCLE and the F key (touch_layout_for). Upright: all of it, always, as
   a controller in the hand (in a menu, a cutscene or a door too), BACK where there is a step back. */

static int live_as(int i, int m, int full)
{
    int g = m == TM_GMENU, tap = tap_menu(m), list = fmenu && i >= TC_F1 && i <= TC_FEDIT, room;
    if (editing || !touch_available() || !g_touch.mode) return 0;
    room = tap && strip(edge_l(), edge_r()) > 0;
    if (i == TC_CLOSE && !up && pad_game_input_enabled() && (tap || m == TM_DPAD))   /* (hidden by the player: only where CIRCLE goes back) */
        return has_back && (full || g) && !(pos[i].set && pos[i].hide && room);
    if (i == TC_BAG && (!up || !bag_n || (m != TM_PLAY && m != TM_LOOK))) return 0;
    if (i < TC_EDIT_N && pos[i].set && pos[i].hide) return 0;
    if (fmenu && !list && i != TC_FKEY && i != TC_STICK && shown()) return 0;   /* (the F list lies there) */
    if (!full) return g && !up && room && pad_game_input_enabled() && (i == TC_CROSS || i == TC_CIRCLE);
    if (!pad_game_input_enabled()) return i == TC_FKEY || list;
    if (up) return i == TC_CLOSE ? has_back && (tap || m == TM_DPAD) : i == TC_LOOK ? m == TM_LOOK : i < TC_EDIT_N || i == TC_BAG || list;
    if (m == TM_DPAD) return i == TC_STICK || (i >= TC_CROSS && i <= TC_TRIANGLE) || i == TC_FKEY || list;
    if (m != TM_MENU && m != TM_PLAY && m != TM_LOOK && !g) return 0;
    if (i >= TC_F1 && i <= TC_FEDIT) return fmenu;
    if (tap) return room && (i == TC_STICK || i == TC_CROSS || i == TC_CIRCLE || i == TC_FKEY);
    if (i == TC_CLOSE) return g;
    return i != TC_LOOK || m == TM_LOOK;
}
static int live(int i, int m) { return live_as(i, m, shown()); }

static int hit_as(float x, float y, int full)
{
    TouchCtl c[TC_N];
    int m = cur_mode(), left, tap = tap_menu(m);
    touch_layout_for(c, edge_l(), edge_r(), m);
    for (int i = TC_N - 1; i >= 0; i--)   /* (the F list, the F key and the buttons before the stick and the look area) */
        if (live_as(i, m, full) && i != TC_STICK && i != TC_LOOK && i != TC_BAG && inside(&c[i], x, y, 6 * g_touch.size / 100.0f) &&
            !(up ? y < 480 : tap && !(i >= TC_F1 && i <= TC_FEDIT) && x > 0 && x < 640 && y > TOUCH_MENU_TOP)) return i;   /* (never over a row, however near) */
    if (live_as(TC_BAG, m, full) && inside(&c[TC_BAG], x, y, 0)) return TC_BAG;   /* (a control the player put over it comes first) */
    if (live_as(TC_STICK, m, full)) {
        float dx = x - c[TC_STICK].x, dy = y - c[TC_STICK].y, r = c[TC_STICK].w * 1.4f;
        if (dx * dx + dy * dy <= r * r && !(up && y < 480)) return tap && !up && x > 0 && x < 640 ? -1 : TC_STICK;
        /* floating, in play: anywhere on the stick's side (45% of the width), below the top row */
        left = c[TC_STICK].x < (edge_l() + edge_r()) / 2;
        if (!g_touch.stick && !tap && m != TM_MENU && m != TM_GMENU && m != TM_DPAD && y > (up ? c[TC_L1].y + c[TC_L1].h : 60 * g_touch.size / 100.0f) &&
            (left ? x < edge_l() + (edge_r() - edge_l()) * 0.45f : x > edge_r() - (edge_r() - edge_l()) * 0.45f)) return TC_STICK;
    }
    if (up && live_as(TC_LOOK, m, full)) return y < 480 || (x < deck.x) != (c[TC_STICK].x < deck.x) ? TC_LOOK : -1;
    if (live_as(TC_LOOK, m, full) && inside(&c[TC_LOOK], x, y, 0)) return TC_LOOK;
    return -1;
}

static void stick_to(float x, float y)
{
    TouchCtl c[TC_N];
    float travel, dx, dy, len;
    touch_layout_for(c, edge_l(), edge_r(), cur_mode());
    travel = c[TC_STICK].w * 0.8f;
    dx = (x - stick_bx) / travel; dy = (y - stick_by) / travel;
    dpad_dir = touch_dpad_dir(dx, dy);   /* (before the knob is clamped to the travel: the sectors stay 45 degrees out there) */
    len = sqrtf(dx * dx + dy * dy);
    if (tap_menu(cur_mode())) {   /* a menu: one axis at a time, the first one kept until the other is twice as far: a thumb that
                                     scrolls a little askew changes no value */
        static int across;
        if (len < 0.3f) across = -1;
        else if (across < 0) across = fabsf(dx) > 1.5f * fabsf(dy);
        else if (across ? fabsf(dy) > 2 * fabsf(dx) : fabsf(dx) > 2 * fabsf(dy)) across = !across;
        if (across > 0) dy = 0; else dx = 0;
        len = fabsf(dx + dy);
    }
    if (len > 1) dx /= len, dy /= len;
    stick_dx = dx; stick_dy = dy;
}

int touch_aim_on(void) { return __atomic_load_n(&aim_ctl, __ATOMIC_RELAXED); }
void touch_aim_off(const char* why)
{
    __atomic_store_n(&aim_was, 0, __ATOMIC_RELAXED);
    if (__atomic_exchange_n(&aim_ctl, 0, __ATOMIC_RELAXED) && sim) host_log("touch: frame %llu aim off (%s)\n", (unsigned long long)gs_frame_count(), why);
}
int touch_knife_on(void) { return aim_knives >> touch_aim_on() & 1; }
void touch_knife_off(const char* why)
{
    int was = __atomic_exchange_n(&aim_was, 0, __ATOMIC_RELAXED);
    if (!touch_knife_on()) return;
    __atomic_store_n(&aim_ctl, was, __ATOMIC_RELAXED);
    if (sim) host_log("touch: frame %llu knife off, aim %d (%s)\n", (unsigned long long)gs_frame_count(), was, why);
}
void touch_aim_set(unsigned ctls, unsigned knives) { aim_ctls = ctls; aim_knives = knives; }
void touch_aim_pause(int on) { aim_pause = on; }

int touch_wheel_open(void) { return __atomic_load_n(&wheel_ctl, __ATOMIC_RELAXED); }
void touch_wheel_off(const char* why)
{
    __atomic_store_n(&wheel_at, 0, __ATOMIC_RELAXED);
    if (__atomic_exchange_n(&wheel_ctl, 0, __ATOMIC_RELAXED) && sim) host_log("touch: frame %llu wheel closed (%s)\n", (unsigned long long)gs_frame_count(), why);
}
void touch_wheel_set(unsigned hold, unsigned page, int on) { wheel_ctls = hold; wheel_page = page; wheel_up = on; }
unsigned touch_take_wheel(void) { return __atomic_exchange_n(&wheel_tapped, 0, __ATOMIC_RELAXED); }
static void toggles_off(const char* why) { touch_aim_off(why); touch_wheel_off(why); }

/* in the middle of the picture, as large as fits between the stick and the face buttons (upright nothing lies on the picture) */
float touch_wheel(TouchCtl* c)
{
    static const float off[5][2] = { { 0, -50 }, { 90, 0 }, { 0, 50 }, { -90, 0 }, { 0, 0 } };
    TouchCtl t[TC_N];
    float a = 0, b = 640, k = 1.5f, x = 320;
    if (!shown() || real_plays) return 0;
    if (!up) {
        a = edge_l(); b = edge_r();
        layout(t, a, b, 1);
        for (int i = TC_STICK; i <= TC_TRIANGLE; i++) {
            if (touch_hidden(i)) continue;
            if (t[i].x < 320) a = fmaxf(a, t[i].x + t[i].w); else b = fminf(b, t[i].x - t[i].w);
        }
        k = fmaxf(1, fminf(k, (b - a - 8) / 264));   /* (264: its width at 1; never smaller, it comes before the controls: finger_down) */
        x = (a + b) / 2;
    }
    for (int i = 0; i < 5; i++) c[i] = (TouchCtl){ x + off[i][0] * k, 240 + off[i][1] * k, 84 * k, 50 * k };
    return k;
}

static const int btn[TC_N] = { [TC_CROSS] = 1 + SDL_GAMEPAD_BUTTON_SOUTH, [TC_CIRCLE] = 1 + SDL_GAMEPAD_BUTTON_EAST, [TC_SQUARE] = 1 + SDL_GAMEPAD_BUTTON_WEST,
                               [TC_TRIANGLE] = 1 + SDL_GAMEPAD_BUTTON_NORTH, [TC_L1] = 1 + SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
                               [TC_R1] = 1 + SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, [TC_R3] = 1 + SDL_GAMEPAD_BUTTON_RIGHT_STICK,
                               [TC_START] = 1 + SDL_GAMEPAD_BUTTON_START, [TC_SELECT] = 1 + SDL_GAMEPAD_BUTTON_BACK };

/* a lifted finger's tap still counts as held: 70 ms, and until the game read it (with slow frames the time alone was over before
   the next read: START did nothing) */
static int quick(int i)
{
    Uint64 now = SDL_GetTicks();
    return now < hold_until[i] || (now < hold_until[i] + SEEN_MS && hold_until[i] && __atomic_load_n(&tap_reads[i], __ATOMIC_RELAXED) < SEEN);
}
static void hold_tap(int i, int ms)
{
    __atomic_store_n(&tap_reads[i], 0, __ATOMIC_RELAXED);
    hold_until[i] = SDL_GetTicks() + ms;
}

/* the gamepad's state from the controls held (a quick tap held a little longer) */
static void apply(void)
{
    static int was[TC_N];
    static Sint16 was_x, was_y;
    static unsigned was_dir;
    int dpad, wheel = 0;   /* (the stick is the d-pad: digital directions, as the screen reads them, no axes) */
    Sint16 sx, sy;
    unsigned dir;
    if (!vjoy) return;
    for (int i = TC_CROSS; i <= TC_SELECT && wheel_up; i++) wheel |= (wheel_ctls >> i & 1) && (held[i] > 0 || quick(i) || i == touch_wheel_open());
    if (wheel != wheel_stick) {
        wheel_stick = wheel;
        stick_stale = wheel && held[TC_STICK] > 0;
        if (wheel) hold_until[TC_STICK] = 0;
        else {   /* the thumb that picked does not walk on */
            for (int i = 0; i < 10; i++) if (fingers[i].id && fingers[i].ctl == TC_STICK) { fingers[i].ctl = -4; held[TC_STICK] = 0; }
            if (!held[TC_STICK]) { stick_dx = stick_dy = 0; hold_until[TC_STICK] = 0; }
        }
        if (sim) host_log("touch: frame %llu wheel %s\n", (unsigned long long)gs_frame_count(), wheel ? "up" : "down");
    }
    if (!dpad_dir || !held[TC_STICK]) stick_stale = 0;
    dpad = touch_stick_dpad();
    sx = dpad ? 0 : (Sint16)(stick_dx * 32767); sy = dpad ? 0 : (Sint16)(stick_dy * 32767);
    dir = touch_dpad();
    if (dir != was_dir) {
        static const int b[4] = { SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT };
        for (int k = 0; k < 4; k++) if ((dir ^ was_dir) >> k & 1) SDL_SetJoystickVirtualButton(vjoy, b[k], dir >> k & 1);
        was_dir = dir;
        if (sim) host_log("touch: frame %llu d-pad %x\n", (unsigned long long)gs_frame_count(), dir);
    }
    for (int i = TC_CROSS; i <= TC_SELECT; i++) {
        int down = held[i] > 0 || quick(i) || (i == touch_aim_on() && !aim_pause) || i == touch_wheel_open();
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
        if (sim) host_log("touch: frame %llu stick %.2f %.2f\n", (unsigned long long)gs_frame_count(), sx / 32767.0, sy / 32767.0);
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
    __atomic_store_n(&bits_reads, 0, __ATOMIC_RELAXED);
    SDL_SetAtomicU32(&bits_until, (Uint32)SDL_GetTicks() + 100);
}

/* ---- a finger on a menu: a click when it is lifted where it landed, else it scrolls, or holds a knob */
enum { G_NONE, G_DOWN, G_SCROLL, G_HOLD, G_SPENT };
#define SLOP 9.0f                       /* 2D units a finger may wander and still tap */
static struct { SDL_FingerID id; int st; float x0, y0, y, wx, wy; } gest;   /* where it landed: 2D, window */

static void button(int down)   /* the menus' mouse button, at the finger's pointer */
{
    SDL_Event e;
    SDL_zero(e);
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.which = SDL_TOUCH_MOUSEID; e.button.button = SDL_BUTTON_LEFT; e.button.down = down;
    e.button.windowID = SDL_GetWindowID(g_window); e.button.x = twin_x; e.button.y = twin_y;
    menu_mouse_event(&e);
    twin_held = down;
}
static void gest_down(SDL_FingerID id, float x, float y, float wx, float wy)
{
    volatile float* g = g_menu_mouse.grab;
    if (gest.st) {   /* a second finger: no click, no scroll (a pinch: finger_move) */
        if (gest.st != G_HOLD) gest.st = G_SPENT;
        return;
    }
    gest.id = id; gest.st = G_DOWN; gest.x0 = x; gest.y0 = gest.y = y; gest.wx = wx; gest.wy = wy;
    if (x >= g[0] && x < g[2] && y >= g[1] && y < g[3]) {   /* (a scroll bar, a map, an item to turn) */
        twin_x = wx; twin_y = wy; twin_seen = 1;
        button(1);
        gest.st = G_HOLD;
    }
}
static void gest_move(float x, float y, float wx, float wy)
{
    float dx = x - gest.x0, dy = y - gest.y0;
    if (gest.st == G_DOWN && (fabsf(dx) > SLOP || fabsf(dy) > SLOP)) {
        twin_seen = 1; twin_held = 0;
        if (fabsf(dy) >= fabsf(dx)) { gest.st = G_SCROLL; gest.y = y; twin_x = twin_y = -30000; }   /* (the pointer away: no row lights up under it) */
        else if (g_menu_mouse.hdrag) {   /* the press where it landed, so the knob there is meant */
            twin_x = gest.wx; twin_y = gest.wy;
            __atomic_store_n(&g_menu_mouse.drag, 1, __ATOMIC_RELAXED);
            button(1);
            gest.st = G_HOLD;
        } else {
            __atomic_store_n(&g_menu_mouse.swipe, dx > 0 ? 1 : -1, __ATOMIC_RELAXED);
            gest.st = G_SPENT;
        }
        if (sim) host_log("touch: frame %llu a finger on the menu %s\n", (unsigned long long)gs_frame_count(), gest.st == G_SCROLL ? "scrolls" : gest.st == G_HOLD ? "drags" : "swipes");
    }
    if (gest.st == G_SCROLL) { __atomic_add_fetch(&g_menu_mouse.scroll, (int)((y - gest.y) * 16), __ATOMIC_RELAXED); gest.y += (int)((y - gest.y) * 16) / 16.0f; }
    if (gest.st == G_HOLD) { twin_x = wx; twin_y = wy; }
}
static void gest_up(int cancelled)
{
    if (gest.st == G_DOWN && !cancelled) {
        twin_x = gest.wx; twin_y = gest.wy; twin_seen = 1;
        if (sim) host_log("touch: frame %llu a tap on the menu at %.0f %.0f\n", (unsigned long long)gs_frame_count(), gest.x0, gest.y0);
        button(1);
        button(0);
    } else if (gest.st == G_HOLD) button(0);
    gest.st = G_NONE; gest.id = 0;
}

static void finger_down(SDL_FingerID id, float x, float y, float wx, float wy)
{
    Finger* f = NULL;
    int c, m = cur_mode();
    for (int i = 0; i < 10 && !f; i++) if (!fingers[i].id) f = &fingers[i];
    if (!f) return;
    f->id = id; f->x = x; f->y = y;
    if (wheel_stick) {   /* the weapon wheel comes before what lies under it */
        TouchCtl w[5];
        for (int i = touch_wheel(w) > 0 ? 4 : -1; i >= 0; i--)
            if (inside(&w[i], x, y, 0)) {
                f->ctl = -4;
                __atomic_or_fetch(&wheel_tapped, 1u << i, __ATOMIC_RELAXED);
                if (sim) host_log("touch: frame %llu a tap on the wheel's part %d\n", (unsigned long long)gs_frame_count(), i);
                if (g_touch.vibrate) vibrate(0.5f, 18);
                return;
            }
    }
    c = f->ctl = hit_as(x, y, 1);
    if (touch_wheel_open()) {   /* a tap on its button closes it and does nothing more; one beside it closes it (the stick: finger_up) */
        int own = c == touch_wheel_open();
        if (own || (wheel_stick && c != TC_STICK && !(c >= 0 && (wheel_page >> c & 1)))) touch_wheel_off(own ? "its button" : "a tap beside it");
        if (own) { f->ctl = -4; if (g_touch.vibrate) vibrate(0.5f, 18); }
        apply();
        if (own) return;
    }
    if (c < 0 && up && y >= 480) { f->ctl = -4; return; }   /* (the deck between its controls: nothing) */
    if (c < 0 && tap_menu(m) && pad_game_input_enabled()) { gest_down(id, x, y, wx, wy); return; }
    if (c < 0 && g_touch.mode && m != TM_MENU && m != TM_PLAY && m != TM_LOOK && m != TM_GMENU && m != TM_DPAD && pad_game_input_enabled()) {   /* no pad: a tap confirms or skips */
        f->ctl = -2;
        press_bits(confirm_bits | (m == TM_CUT ? skip_bits : 0));
        if (sim) host_log("touch: frame %llu tap, buttons %04x\n", (unsigned long long)gs_frame_count(), tap_bits);
        return;
    }
    if (c < 0) return;
    if (g_touch.aim && (aim_ctls >> c & 1)) {   /* aim, a toggle: the finger has nothing more to do */
        int cur = touch_aim_on(), on = cur != c;
        f->ctl = -4;
        if (!on && touch_knife_on()) touch_knife_off("its button");   /* (back to the gun, aimed if it was) */
        else {
            __atomic_store_n(&aim_was, (aim_knives >> c & 1) && !touch_knife_on() ? cur : 0, __ATOMIC_RELAXED);
            __atomic_store_n(&aim_ctl, on ? c : 0, __ATOMIC_RELAXED);
        }
        if (on) hold_tap(c, 70); else hold_until[c] = 0;
        if (sim) host_log("touch: frame %llu aim %s (control %d)\n", (unsigned long long)gs_frame_count(), on ? "on" : "off", c);
        if (g_touch.vibrate) vibrate(0.5f, 18);
        apply();
        return;
    }
    f->cell = c == TC_BAG ? bag_hit(x, y) : c == TC_STICK && wheel_stick ? 0 : -1;   /* (the stick: 1 once it pointed anywhere) */
    if (wheel_ctls >> c & 1) __atomic_store_n(&wheel_at, SDL_GetTicks(), __ATOMIC_RELAXED);
    held[c]++;
    hold_tap(c, 70);
    if (c == TC_STICK) {
        TouchCtl l[TC_N];
        touch_layout_for(l, edge_l(), edge_r(), m);
        stick_floating = !g_touch.stick && m != TM_MENU && m != TM_GMENU && m != TM_DPAD;
        stick_bx = stick_floating ? x : l[TC_STICK].x;
        stick_by = stick_floating ? y : l[TC_STICK].y;
        stick_to(x, y);
        if (!f->cell && dpad_dir) f->cell = 1;
    } else if (c != TC_LOOK && c != TC_BAG && g_touch.vibrate) vibrate(0.5f, 18);
    if (c == TC_FKEY) { if (overlay_windows_open()) { overlay_windows_close(); fmenu = 0; } else fmenu = !fmenu; }   /* (its list may lie under the window) */
    if (c >= TC_F1 && c <= TC_F3) { push_hotkey(B_SETTINGS + c - TC_F1); fmenu = 0; }
    if (c == TC_FEDIT) {   /* the editor; in play over the PAUSE menu, so the game waits (its press read before the editor
                              takes the input) */
        fmenu = 0;
        edit_req = 1;
        edit_at = gs_frame_count() + (m == TM_PLAY || m == TM_LOOK ? 15 : 0);
        if ((m == TM_PLAY || m == TM_LOOK) && pause_start) hold_tap(TC_START, 120);
        else if (m == TM_PLAY || m == TM_LOOK) press_bits(0x1);   /* (Select, as the back button) */
    }
    if (c == TC_CLOSE) {   /* a menu: a right click (one step back, the item grid closes); without the mouse cancel */
        if (menu_mouse_on()) __atomic_add_fetch(&g_menu_mouse.right, 1, __ATOMIC_RELAXED);
        else press_bits(cancel_bits);
        if (sim) host_log("touch: frame %llu close\n", (unsigned long long)gs_frame_count());
    }
    apply();
}

#define WHEEL_TAP 350                  /* ms: longer is a hold */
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

static void finger_move(SDL_FingerID id, float x, float y, float wx, float wy)
{
    Finger* f = finger_of(id);
    if (!f) return;
    if (f->ctl == -1 && gest.st && gest.id == id) gest_move(x, y, wx, wy);
    if (f->ctl == TC_STICK) { stick_to(x, y); if (!f->cell && dpad_dir) f->cell = 1; apply(); }
    if (f->ctl == TC_LOOK) {   /* as mouse pixels: half the 4:3 width is 800 at 100% (96 degrees at the mouse's 100%) */
        float k = 2.5f * g_touch.look / 100.0f;
        __atomic_add_fetch(&look_x, (int)((x - f->x) * k * 64), __ATOMIC_RELAXED);
        __atomic_add_fetch(&look_y, (int)((y - f->y) * k * 64), __ATOMIC_RELAXED);
    }
    if (f->ctl == -1 && cur_mode() == TM_MENU) pinch(f, x, y);
    f->x = x; f->y = y;
}

static void finger_up(SDL_FingerID id, int cancelled)
{
    Finger* f = finger_of(id);
    if (!f) return;
    if (f->ctl == -1 && gest.st && gest.id == id) gest_up(cancelled);
    if (f->ctl >= 0 && held[f->ctl]) held[f->ctl]--;
    if (f->ctl == TC_BAG && !cancelled && live(TC_BAG, cur_mode())) {   /* an item: lifted where it landed (a brush over it does nothing) */
        int cell = bag_hit(f->x, f->y);
        if (cell >= 0 && cell == f->cell) {
            __atomic_store_n(&bag_tapped, cell, __ATOMIC_RELAXED);
            if (g_touch.vibrate) vibrate(0.5f, 18);
            if (sim) host_log("touch: frame %llu a tap on the bag's cell %d\n", (unsigned long long)gs_frame_count(), cell);
        }
    }
    if (f->ctl == TC_STICK && !held[TC_STICK]) stick_dx = stick_dy = 0;
    if (f->ctl == TC_STICK && wheel_stick && !f->cell && !cancelled) touch_wheel_off("a tap beside it");   /* (the floating stick's area) */
    if (f->ctl >= 0 && (wheel_ctls >> f->ctl & 1) && !cancelled) {   /* a tap on the wheel's button leaves it open */
        Uint64 at = __atomic_exchange_n(&wheel_at, 0, __ATOMIC_RELAXED);
        if (at && SDL_GetTicks() - at < WHEEL_TAP) {
            __atomic_store_n(&wheel_ctl, f->ctl, __ATOMIC_RELAXED);
            if (sim) host_log("touch: frame %llu wheel left open (control %d)\n", (unsigned long long)gs_frame_count(), f->ctl);
        }
    }
    f->id = 0;
    apply();
}

/* another kind of screen came up (a menu over the game, the game after it): what the fingers hold is let go, and each does
   nothing more until it is lifted, so a thumb that walked does not go on in the menu */
static void let_go(void)
{
    toggles_off("a menu or another shape");
    for (int i = 0; i < 10; i++)
        if (fingers[i].id && fingers[i].ctl >= 0) { if (held[fingers[i].ctl]) held[fingers[i].ctl]--; fingers[i].ctl = -4; }
    if (!held[TC_STICK]) stick_dx = stick_dy = 0;
    if (gest.st) { if (gest.st == G_HOLD) button(0); gest.st = G_SPENT; }
}
static void mode_change(void)
{
    static int was;
    int m = cur_mode(), now = m == TM_DPAD ? 2 : tap_menu(m);
    if (now != was) let_go();
    was = now;
}

/* the window's shape: turned, folded, unfolded, resized. What the fingers held is let go, as when a menu comes up */
static void shape_change(void)
{
    static int ow, oh;
    float x, y, k = 1, h;
    int w = 0, wh = 0, u;
    SDL_GetWindowSizeInPixels(g_window, &w, &wh);
    u = touch_upright(w, wh, &x, &y, &k);
    if (u) { h = (wh - safe_px[1] - safe_px[3]) / k - 480; deck = (TouchCtl){ 320, 480 + h / 2, 640, h }; }
    if (w == ow && wh == oh && u == up) return;
    if (ow) { let_go(); memset(&ed, 0, sizeof(ed)); sel = -1; }
    if (u != up) host_log("touch: %s layout, window %dx%d\n", u ? "upright" : "sideways", w, wh);
    ow = w; oh = wh; up = u;
}

static void release_all(void)   /* (the editor opens, the app goes to the background: nothing stays held) */
{
    toggles_off("everything let go");
    if (gest.st == G_HOLD) button(0);
    memset(fingers, 0, sizeof(fingers));
    memset(held, 0, sizeof(held));
    memset(hold_until, 0, sizeof(hold_until));
    memset(&gest, 0, sizeof(gest));
    twin_held = 0;
    stick_dx = stick_dy = 0;
    apply();
}

/* ---------------------------------------------------------------- the layout editor */
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static void own(int i)   /* the control's place becomes the player's (from where it is now) */
{
    TouchCtl c[TC_N], a = area(edge_l(), edge_r());
    if (pos[i].set) return;
    touch_layout(c, edge_l(), edge_r());
    pos[i] = (TouchPos){ (c[i].x - a.x) / a.w + 0.5f, (c[i].y - a.y) / a.h + 0.5f, 100, 0, 1 };
}

static void place(int i, float x, float y)
{
    TouchCtl a = area(edge_l(), edge_r());
    own(i);
    pos[i].x = clampf((x - a.x) / a.w + 0.5f, 0, 1);
    pos[i].y = clampf((y - a.y) / a.h + 0.5f, 0, 1);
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
    static const float rows[] = { 240, 150, 330, 420, 71 };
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
    int d = !strncmp(key, "touch_deck_", 11);
    if (!d && strncmp(key, "touch_pos_", 10)) return 0;
    for (int i = 0; i < TC_EDIT_N; i++)
        if (!strcmp(key + 10 + d, pos_name[i]) && sscanf(value, "%f %f %d %d", &x, &y, &s, &shown_) == 4 && isfinite(x) && isfinite(y))   /* (not "nan"/"inf") */
            pos_of[d][i] = (TouchPos){ clampf(x, 0, 1), clampf(y, 0, 1), s < 50 ? 50 : s > 200 ? 200 : s, !shown_, 1 };
    return 1;
}

void touch_ini_write(void* fp)
{
    for (int d = 0; d < 2; d++) for (int i = 0; i < TC_EDIT_N; i++) {
        const TouchPos* p = &pos_of[d][i];
        if (p->set) fprintf((FILE*)fp, "touch_%s_%s = %.4f %.4f %d %d\n", d ? "deck" : "pos", pos_name[i], p->x, p->y, p->scale, !p->hide);
    }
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
    if (on) { finger_plays = 0; toggles_off("a gamepad plays"); }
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
        toggles_off("a gamepad was connected");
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
    case SDL_EVENT_KEY_DOWN:
        if (e->key.scancode != SDL_SCANCODE_AC_BACK) finger_plays = 0;
        break;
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
        finger_plays = 1;
        SDL_GetWindowSizeInPixels(g_window, &ww, &wh);
        to_screen(e->tfinger.x * ww, e->tfinger.y * wh, &x, &y);
        if (editing) {
            if (e->type == SDL_EVENT_FINGER_DOWN) edit_down(e->tfinger.fingerID + 1, x, y);
            else if (e->type == SDL_EVENT_FINGER_MOTION) edit_move(e->tfinger.fingerID + 1, x, y);
            else edit_up(e->tfinger.fingerID + 1);
            return 1;
        }
        {
            int lw, lh;
            float px, py;
            SDL_GetWindowSize(g_window, &lw, &lh);
            px = e->tfinger.x * lw; py = e->tfinger.y * lh;
            if (e->type == SDL_EVENT_FINGER_DOWN) { if (!overlay_covers(px, py)) finger_down(e->tfinger.fingerID + 1, x, y, px, py); }   /* (+ 1: 0 is a free slot) */
            else if (e->type == SDL_EVENT_FINGER_MOTION) finger_move(e->tfinger.fingerID + 1, x, y, px, py);
            else finger_up(e->tfinger.fingerID + 1, e->type == SDL_EVENT_FINGER_CANCELED);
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
        if (which != SDL_TOUCH_MOUSEID) { twin_seen = 0; finger_plays = 0; break; }
        /* a twin (it comes before its finger's event): swallowed on a screen that takes taps (the finger's own events do it all),
           when the finger lands on a control, or anywhere in play (the touch shows the pad, so it counts as shown) */
        if (d) {
            to_screen(px * k, py * k, &x, &y);
            twin_pad = pad_game_input_enabled() && (tap_menu(m) || (up && y >= 480) || (g_touch.mode && (m == TM_PLAY || m == TM_LOOK || hit_as(x, y, 1) >= 0)));
            if (!pad_game_input_enabled() && shown() && hit_as(x, y, 1) >= 0 && !overlay_covers(px, py)) twin_pad = 1;   /* (the F key beside an overlay window) */
        }
        if (sim && (d || u)) host_log("touch: frame %llu mouse twin %s at %.0f %.0f: %s\n", (unsigned long long)gs_frame_count(), d ? "down" : "up", px, py, twin_pad ? "swallowed" : "a click");
        if (twin_pad) { if (u) twin_pad = 0; return 1; }
        break;
    }
    }
    return 0;
}

int touch_pointer(void)
{
#ifdef RECVX_MOBILE
    return finger_plays != 0;
#else
    return finger_plays > 0;
#endif
}

int touch_mouse(float* x, float* y, int* held_out)
{
    if (avail <= 0) return 0;
    if (!twin_seen) return twin_pad ? -1 : 0;
    *x = twin_x; *y = twin_y; *held_out = twin_held;
    return 1;
}

/* ---------------------------------------------------------------- the game's side */
void touch_set_mode(int mode, unsigned confirm, unsigned skip, unsigned cancel, int pause, int back)
{
    has_back = back;
    if (sim && mode != gmode) host_log("touch: frame %llu mode %d\n", (unsigned long long)gs_frame_count(), mode);   /* (TM_*: the checks) */
    gmode = mode; confirm_bits = confirm; skip_bits = skip; cancel_bits = cancel; pause_start = pause;
}

unsigned touch_pad_bits(void)
{
    Sint32 over = (Sint32)((Uint32)SDL_GetTicks() - SDL_GetAtomicU32(&bits_until));
    if (avail <= 0 || !tap_bits) return 0;
    return over < 0 || (over < SEEN_MS && __atomic_load_n(&bits_reads, __ATOMIC_RELAXED) < SEEN) ? tap_bits : 0;
}

/* the game read the pad: the taps it saw (quick). The virtual gamepad as SDL has it now, not what apply set: SDL takes that over
   when it polls */
void touch_pad_read(void)
{
    if (avail <= 0 || !vjoy) return;
    __atomic_add_fetch(&bits_reads, 1, __ATOMIC_RELAXED);
    for (int i = TC_CROSS; i <= TC_SELECT; i++)
        if (btn[i] ? SDL_GetJoystickButton(vjoy, btn[i] - 1) : SDL_GetJoystickAxis(vjoy, i == TC_L2 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 0)
            __atomic_add_fetch(&tap_reads[i], 1, __ATOMIC_RELAXED);
    /* the stick: a tap is only the d-pad's */
    if (!touch_stick_dpad() || !dpad_dir || SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_DPAD_UP) || SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) ||
        SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_DPAD_LEFT))
        __atomic_add_fetch(&tap_reads[TC_STICK], 1, __ATOMIC_RELAXED);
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

/* where the frame rate stands at the top (the middle of its window, 0..1 of the screen's width): the screen's middle, or
   beside it where a control reaches there (a large pad in a window with a camera at its side) */
float touch_top_mid(void)
{
    TouchCtl c[TC_N];
    float l = edge_l(), r = edge_r(), a = l + safe_in[0], b = r - safe_in[2], x = 320;
    touch_layout_for(c, l, r, cur_mode());
    if (tap_menu(cur_mode())) x = c[TC_CLOSE].x > 320 ? a : b;   /* (the menu's title is in the middle: the end without BACK) */
    for (int i = 0; i < TC_LOOK; i++) {
        float w = c[i].h ? c[i].w / 2 : c[i].w, h = c[i].h ? c[i].h / 2 : c[i].w;
        if (!touch_live(i) || c[i].y - h > TOUCH_TOP_H) continue;
        if (c[i].x < 320) a = fmaxf(a, c[i].x + w); else b = fminf(b, c[i].x - w);
    }
    if (x > b - TOUCH_TOP_W / 2) x = b - TOUCH_TOP_W / 2;
    if (x < a + TOUCH_TOP_W / 2) x = a + TOUCH_TOP_W / 2;
    return (x - l) / (r - l);
}

int touch_state(int ctl, float* dx, float* dy)
{
    if (ctl == TC_STICK) { *dx = stick_dx; *dy = stick_dy; }
    return ctl && (ctl == touch_aim_on() || ctl == touch_wheel_open()) ? 2 : held[ctl] > 0;
}

int touch_stick_dpad(void) { return wheel_stick || cur_mode() == TM_DPAD; }
unsigned touch_dpad(void) { return touch_stick_dpad() && !(wheel_stick && stick_stale) && (held[TC_STICK] > 0 || quick(TC_STICK)) ? dpad_dir : 0; }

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

static void safe_set(float wx0, float wy0, float wx1, float wy1)   /* the safe part of the window, pixels */
{
    float x0, y0, x1, y1;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    safe_px[0] = wx0; safe_px[1] = wy0; safe_px[2] = w - wx1; safe_px[3] = h - wy1;   /* (first: upright they place the picture) */
    gs_window_to_screen(wx0, wy0, &x0, &y0);
    gs_window_to_screen(wx1, wy1, &x1, &y1);
    safe_in[0] = fmaxf(0, x0 - edge_l()); safe_in[1] = fmaxf(0, y0);
    safe_in[2] = fmaxf(0, edge_r() - x1); safe_in[3] = fmaxf(0, 480 - y1);
}
/* what of the system's safe area a in a window of w x h the controls keep to. iOS: an unsafe edge at the left or right alone is no
   notch (that has the same width on both sides): the iPhone Duo's outer screen has the system's bar there, 84 of 466 points for a
   small camera in its corner; picture and controls use it. Android gives the cut-out's own side, so one side alone can be a real
   notch (a tablet's on its long edge, held upright) and stays free; sideways its app has the whole screen */
static SDL_Rect safe_use(SDL_Rect a, int w, int h, int android)
{
    int r = w - a.x - a.w;
    side_cam = 0;
    if (android) return w >= h ? (SDL_Rect){ 0, 0, w, h } : a;
    if ((a.x > 0) == (r > 0)) return a;
    side_cam = r > 0;
    return (SDL_Rect){ 0, a.y, w, a.h };
}
#ifdef RECVX_MOBILE
static void safe_area(void)   /* each turn: a rotation, another screen or window size changes it */
{
    SDL_Rect a;
    int w, h;
    float k = SDL_GetWindowPixelDensity(g_window);
    static int was[6];
    if (!SDL_GetWindowSafeArea(g_window, &a) || !SDL_GetWindowSize(g_window, &w, &h) || a.w <= 0 || a.h <= 0) return;
    if (memcmp(was, (int[6]){ a.x, a.y, a.w, a.h, w, h }, sizeof(was))) {
        memcpy(was, (int[6]){ a.x, a.y, a.w, a.h, w, h }, sizeof(was));
        host_log("touch: window %.0fx%.0f, unsafe edges left %.0f top %.0f right %.0f bottom %.0f\n", w * k, h * k, a.x * k, a.y * k, (w - a.x - a.w) * k, (h - a.y - a.h) * k);
    }
#ifdef __ANDROID__
    a = safe_use(a, w, h, 1);
#else
    a = safe_use(a, w, h, 0);
#endif
    safe_set(a.x * k, a.y * k, (a.x + a.w) * k, (a.y + a.h) * k);
}
#endif

void touch_pump(void)
{
    static const char* p;
    static int checked, safe_read;
    const char* e;
    static float fx[16], fy[16], safe_test[4];   /* (RECVX_TOUCH_SAFE) */
    uint64_t now;
    if (!touch_available()) return;
#ifdef RECVX_MOBILE
    safe_area();
#endif
    if (!safe_read++ && (e = SDL_getenv("RECVX_TOUCH_SAFE"))) sscanf(e, "%f,%f,%f,%f", &safe_test[0], &safe_test[1], &safe_test[2], &safe_test[3]);
    if (safe_read > 0 && safe_test[0] + safe_test[1] + safe_test[2] + safe_test[3] > 0) {
        int w, h;
        SDL_Rect a;
        SDL_GetWindowSizeInPixels(g_window, &w, &h);
        a = safe_use((SDL_Rect){ (int)safe_test[0], (int)safe_test[1], w - (int)(safe_test[0] + safe_test[2]), h - (int)(safe_test[1] + safe_test[3]) }, w, h, 0);   /* (as iOS) */
        safe_set(a.x, a.y, a.x + a.w, a.y + a.h);
    }
    if (SDL_SetAtomicInt(&gone_back, 0)) release_all();
    shape_change();
    mode_change();
    if (edit_req && gs_frame_count() >= edit_at) edit_open();
    if (!pad_game_input_enabled() || pc_movie_on()) toggles_off("an F window or a movie");
    if (!g_touch.aim) touch_aim_off("Hold");
    apply();   /* (quick taps let go) */
    if (!checked++) p = SDL_getenv("RECVX_TOUCH_SCRIPT");
    now = gs_frame_count();
    while (p && *p) {
        char* e;   /* (the script's, not the one above) */
        unsigned long at = strtoul(p, &e, 10);
        char kind;
        int id;
        if (*e != ':' || at > now) break;
        kind = e[1];
        e = strchr(e + 1, ':');
        id = e ? (int)strtol(e + 1, &e, 10) & 15 : 0;
        if (kind != 'u' && e && *e == ':') { fx[id] = strtof(e + 1, &e); if (*e == ':') fy[id] = strtof(e + 1, &e); }
        if (kind == 's') SDL_SetWindowSize(g_window, (int)fx[id], (int)fy[id]);   /* ("f:size:0:w:h": the device turned or unfolded) */
        else push_finger(kind == 'd' ? SDL_EVENT_FINGER_DOWN : kind == 'm' ? SDL_EVENT_FINGER_MOTION : SDL_EVENT_FINGER_UP, id, fx[id], fy[id]);
        p = e ? e + strcspn(e, ",") : "";
        if (*p == ',') p++;
    }
}
