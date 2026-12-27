/* Touch controls (pc/src/input/touch.c, docs/ANDROID.md "Controls"): an on-screen pad for playing without a gamepad.
   The pad is a virtual SDL gamepad (a DualSense to the menus' button icons), so everything a gamepad does (the DS2 rows,
   the modern third-person rows, free aim, the quick knife, the weapon wheel) works through the gamepad bindings; the
   third-person look area adds to the mouse look (tps_input.c). Drawn by pc/glue/touch_glue.c with the game's 2D layer
   at each frame hand-off. On Android always there; on the desktop only with RECVX_TOUCH_SIM=1 (a test aid). */
#ifndef RECVX_TOUCH_H
#define RECVX_TOUCH_H
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct TouchConfig {
    int mode;      /* "Touch Controls": 0 Off, 1 Auto (hidden while a gamepad plays, back on a touch), 2 On */
    int size;      /* percent, 50..130 */
    int opacity;   /* percent, 5..100 */
    int style;     /* 0 Filled, 1 Outline: the rim and the symbol alone */
    int stick;     /* 0 Floating (centred where the thumb lands), 1 Fixed */
    int look;      /* third-person look area, percent */
    int vibrate;   /* a short vibration on a button press */
    int aim;       /* "Aim": 0 Hold, 1 Toggle: a tap on the aim button keeps it down until the next one */
} TouchConfig;
extern TouchConfig g_touch;

/* controls, game 2D space (640x480, hor+ margins outside 0..640); the layout editor moves, resizes and hides the first
   TC_EDIT_N (the F list follows the F key) */
enum { TC_STICK, TC_CROSS, TC_CIRCLE, TC_SQUARE, TC_TRIANGLE, TC_L1, TC_R1, TC_L2, TC_R2, TC_R3, TC_START, TC_SELECT,
       TC_FKEY, TC_CLOSE, TC_EDIT_N, TC_F1 = TC_EDIT_N, TC_F2, TC_F3, TC_FEDIT, TC_BAG, TC_LOOK, TC_N };
typedef struct TouchCtl { float x, y, w, h; } TouchCtl;   /* centre; a circle when h == 0 (w: its radius), else a w x h pill */
/* the game's state as the pad sees it (touch_glue.c, each frame hand-off) */
enum { TM_HIDDEN, TM_MENU, TM_PLAY, TM_LOOK, TM_CUT, TM_GMENU, TM_DPAD };   /* TM_MENU: a screen with mouse support; TM_LOOK:
    play with the third-person camera (the look area); TM_HIDDEN: no pad (a door, an event), a tap confirms; TM_CUT: a
    cutscene (also a movie), a tap confirms and skips; TM_GMENU: the game's own inventory, item box, files or a message's
    choices (a few controls and CLOSE; also while a gamepad plays); TM_DPAD: a screen the game reads with the d-pad (a
    terminal's keyboard, a dial, the crane): the stick is a d-pad, the face buttons, no tap confirms */
/* the layout editor's buttons (touch_edit_ui) */
enum { TE_SMALLER, TE_BIGGER, TE_HIDE, TE_RESET, TE_DONE, TE_N };

int  touch_available(void);                     /* Android, or RECVX_TOUCH_SIM */
void touch_init(void);                          /* main thread, after SDL_Init */
void touch_pump(void);                          /* main thread, before each event poll: the test script */
int  touch_event(const void* sdl_event);        /* main thread, each event first: 1 = the pad's (the mouse twin of a finger on it) */
int  touch_mouse(float* x, float* y, int* held);   /* menu_mouse.c: -1 a finger on the pad has the mouse; 1 the last touch's
                                                      pointer (window points, held), 0 the mouse's own */
int  touch_take_look(float* dx, float* dy);     /* game thread (tps_input.c): the look area's drag since the last call, as mouse pixels */
int  touch_looking(void);                       /* a finger is on the look area */
unsigned touch_pad_id(int* wanted);             /* the virtual gamepad's SDL id (0: none); wanted: it is the gamepad to read (shown
                                                   and no real gamepad played since the last touch: bind_pick_pad, pad.c), else it is
                                                   never picked */
unsigned touch_pad_bits(void);                  /* game thread (pad.c): the DS2 bits of a tap without the pad, or of CLOSE */
void touch_pad_read(void);                      /* game thread (pad.c), after each read of the pad: a tap stays down until the game saw it */
void touch_set_mode(int mode, unsigned confirm, unsigned skip, unsigned cancel, int pause_start, int back);   /* game thread, each frame:
                                                   TM_*, the key type's DS2 bits; START opens the PAUSE menu (the modern
                                                   third-person rows play), else Select does; back: the menu has
                                                   something to go back to (BACK shows) */
/* The upright layout: a window clearly taller than wide (an unfolded phone or a tablet held upright; the shape decides, not the
   device) with Touch Controls not Off. The picture, 4:3 at the full width, stands at the top inside the safe area; below it, to
   the safe area's end, lies the deck, one rectangle that holds every control. The game's 2D space goes on below y 480, so
   layout and hits work as everywhere. The deck is drawn by overlay.cpp deck_draw (the game's own picture ends above it).
   A new part of the deck: its place in touch.c deck_layout, its look in deck_draw. TC_BAG, the panel with the health meter and
   the bag, is one: a tap on an item goes to the weapon shortcuts or opens the inventory on it (weapon_glue.c bag_tap). */
#define UPRIGHT_MIN_DECK 240.0f                 /* a window with less room than this (2D units) below the picture is not upright */
int  touch_upright(int ww, int wh, float* x, float* y, float* k);   /* a window of ww x wh pixels: the picture's top left corner and
                                                              pixels per 2D unit; 0 not upright. Main thread */
int  touch_deck(TouchCtl* d);                   /* main thread: the deck's rectangle (2D space); 0 none, 1 empty (a gamepad plays), 2 with
                                                              the controls (touch_layout) */
void touch_bag(int n, TouchCtl* meter, TouchCtl* cell);   /* main thread: the panel's parts for a bag of n cells (8 or 10): the health
                                                              meter's row, cell[0] the lighter's slot, [1..n] the bag's (two-slot items: two side by side) */
void touch_set_bag(int n);                      /* game thread, each frame: that many cells take taps now (0: none) */
int  touch_take_bag(void);                      /* game thread: the cell tapped since the last call, -1 none */
int  touch_upright_now(void);                   /* any thread, as of the last touch_pump */
int  touch_corner_camera(void);                 /* main thread: upright, and a camera lies on the picture's top right corner (iPhone Duo folded) */
int  touch_visible(int* mode);                  /* the pad is drawn (its mode); with an overlay window open only its F key */
float touch_top_mid(void);                     /* 0..1 of the width: the middle of the frame rate at the top, clear of the controls */
#define TOUCH_TOP_W 182.0f                      /* ... the room it needs with the ping (13 point font, iPhone Duo folded), 2D units */
#define TOUCH_TOP_H 32.0f
void touch_layout(TouchCtl* c, float left, float right);   /* the controls at the size setting and the player's layout, between
                                                              the screen's edges */
#define TOUCH_MENU_TOP 36.0f                    /* no menu of ours or the game's has anything to tap above this y at its right end */
void touch_layout_for(TouchCtl* c, float left, float right, int mode);   /* ... as the screen of that TM_* mode shows them: none
                                                              over one that takes taps */
int  touch_tap_menu(int mode);                  /* a screen of that mode takes taps: the controls stand beside it */
int  touch_pointer(void);                       /* the last input was a finger's (a phone: also before any): no keys to name */
int  touch_live(int ctl);                       /* the control is shown and takes touches now */
int  touch_state(int ctl, float* dx, float* dy);   /* held (2: left on by a tap: the aim button, the weapon wheel's); the stick: its knob's offset (-1..1) */
/* "Aim" Toggle (the quick knife's button too: knife_glue.c sees it held): which control aims, and when the aim cannot go on, is the game thread's to say (touch_glue.c aim_state) */
void touch_aim_set(unsigned ctls, unsigned knives);   /* game thread, each frame: the controls that aim now (1 << TC_*), 0: a press is only held;
                                                   knives: those of them that aim with the quick knife */
int  touch_knife_on(void);                      /* any thread: a tap left the quick knife's button on */
void touch_knife_off(const char* why);          /* any thread: lets go of it; an aim it took over from goes on */
int  touch_aim_on(void);                        /* any thread: the aim button a tap left on (TC_*), 0 none */
void touch_aim_off(const char* why);            /* any thread: lets go of it */
void touch_aim_pause(int on);                   /* game thread, each frame: up for a moment, but still on (the weapon is changed) */
/* The weapon wheel (weapon_glue.c): its button held, or a tap on it, which leaves it open (wheel_ctl); the stick is a d-pad while it is up */
float touch_wheel(TouchCtl* c);                 /* any thread: the wheel's parts for a finger, [0..3] up, right, down, left, [4] the page in the
                                                   middle; returns its scale, 0: the touch pad does not play (the wheel where it always is) */
void touch_wheel_set(unsigned hold, unsigned page, int on);   /* game thread, each frame: the controls (1 << TC_*) that open it (0: it cannot
                                                   be now) and turn its page; it is up */
int  touch_wheel_open(void);                    /* any thread: the control whose tap left it open (TC_*), 0 none */
void touch_wheel_off(const char* why);          /* any thread: closes it (one that is held stays, and is no tap any more) */
unsigned touch_take_wheel(void);                /* game thread: its parts tapped since the last call (1 << part: pad_wpn_dirs' bits) */
int  touch_stick_dpad(void);                    /* the stick is a d-pad now (TM_DPAD, the wheel) */
unsigned touch_dpad(void);                      /* then the d-pad's directions held (1 up, 2 right, 4 down, 8 left) */
/* the d-pad's direction for the stick's offset (in travels, unclamped): 8 sectors of 45 degrees (sin 22.5 = 0.383) past a
   third of the travel (a tap on an arm); test_touch_dpad */
static inline unsigned touch_dpad_dir(float dx, float dy)
{
    float len = sqrtf(dx * dx + dy * dy);
    return len < 0.35f ? 0 : (dy < -0.383f * len) | (dx > 0.383f * len) << 1 | (dy > 0.383f * len) << 2 | (dx < -0.383f * len) << 3;
}
int  touch_stick_base(float* x, float* y);      /* the floating stick's base while held */
TouchCtl touch_word(const TouchCtl* c, int ctl);   /* the box for the word beside a face button (the one that opens the inventory), c the layout: clear
                                                   of the other controls and their words */
int  touch_fmenu(void);                         /* the F key's list is open */

/* the layout editor (SETTINGS > CONTROLS > TOUCH "Edit Touch Layout", the F list): drag a control to move it, pinch or
   - / + to resize it, HIDE / SHOW; saved in recvx.ini as touch_pos_<control> = <x> <y> <size%> <shown> (x, y:
   0..1 of the screen's width and height, so a resolution or aspect change keeps it); the upright layout has its own places,
   touch_deck_<control> (x, y: 0..1 of the deck) */
void touch_edit_begin(void);                    /* any thread */
int  touch_editing(void);                       /* the editor is up: the controls show as edited, no touch reaches the game */
int  touch_edit_sel(void);                      /* the selected control (TC_*), -1 none */
void touch_edit_done(void);                     /* main thread: its DONE (also Esc, Back, a controller's B / Back / Start, a right click: overlay.cpp) */
int  overlay_windows_open(void);                /* overlay.cpp: an F window is open (over the editor and the game: Back closes it first) */
void overlay_windows_close(void);
int  overlay_covers(float x, float y);         /* overlay.cpp: one of them is at this point (SDL window coordinates) */
int  touch_hidden(int ctl);                     /* the player hid it */
int  touch_scale(int ctl);                      /* its size, percent of the Size setting */
void touch_edit_ui(TouchCtl* b);                /* the editor's buttons (TE_N pills) */
int  touch_ini_line(const char* key, const char* value);   /* config.c: 1 = a touch_pos_ or touch_deck_ line */
void touch_ini_write(void* FILE_ptr);           /* config.c */

#ifdef __cplusplus
}
#endif
#endif
