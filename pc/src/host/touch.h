/* Touch controls (pc/src/input/touch.c, docs/ANDROID.md "Controls"): an on-screen pad for playing without a gamepad.
   The pad is a virtual SDL gamepad (a DualSense to the menus' button icons), so everything a gamepad does (the DS2 rows,
   the modern third-person rows, free aim, the quick knife, the weapon wheel) works through the gamepad bindings; the
   third-person look area adds to the mouse look (tps_input.c). Drawn by pc/glue/touch_glue.c with the game's 2D layer
   at each frame hand-off. On Android always there; on the desktop only with RECVX_TOUCH_SIM=1 (a test aid). */
#ifndef RECVX_TOUCH_H
#define RECVX_TOUCH_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct TouchConfig {
    int mode;      /* "Touch Controls": 0 Off, 1 Auto (hidden while a gamepad plays, back on a touch), 2 On */
    int size;      /* percent, 50..150 */
    int opacity;   /* percent, 20..100 */
    int stick;     /* 0 Floating (centred where the thumb lands), 1 Fixed */
    int look;      /* third-person look area, percent */
    int vibrate;   /* a short vibration on a button press */
} TouchConfig;
extern TouchConfig g_touch;

/* controls, game 2D space (640x480, hor+ margins outside 0..640) */
enum { TC_STICK, TC_CROSS, TC_CIRCLE, TC_SQUARE, TC_TRIANGLE, TC_L1, TC_R1, TC_L2, TC_R2, TC_R3, TC_START, TC_SELECT,
       TC_FKEY, TC_F1, TC_F2, TC_F3, TC_LOOK, TC_N };
typedef struct TouchCtl { float x, y, w, h; } TouchCtl;   /* centre; a circle when h == 0 (w: its radius), else a w x h pill */
/* the game's state as the pad sees it (touch_glue.c, each frame hand-off) */
enum { TM_HIDDEN, TM_MENU, TM_PLAY, TM_LOOK, TM_CUT };   /* TM_MENU: a screen with mouse support; TM_LOOK: play with the
    third-person camera (the look area); TM_HIDDEN: no pad (a door, an event), a tap confirms; TM_CUT: a cutscene (also a
    movie), a tap confirms and skips */

int  touch_available(void);                     /* Android, or RECVX_TOUCH_SIM */
void touch_init(void);                          /* main thread, after SDL_Init */
void touch_pump(void);                          /* main thread, before each event poll: the test script */
int  touch_event(const void* sdl_event);        /* main thread, each event first: 1 = the pad's (the mouse twin of a finger on it) */
int  touch_mouse(float* x, float* y, int* held);   /* menu_mouse.c: -1 a finger on the pad has the mouse; 1 the last touch's
                                                      pointer (window points, held), 0 the mouse's own */
int  touch_take_look(float* dx, float* dy);     /* game thread (tps_input.c): the look area's drag since the last call, as mouse pixels */
int  touch_looking(void);                       /* a finger is on the look area */
unsigned touch_pad_id(int* wanted);             /* the virtual gamepad's SDL id (0: none); wanted: the pad is shown, so it is the
                                                   gamepad to read (bind_pick_pad, pad.c), else it is never picked */
unsigned touch_pad_bits(void);                  /* game thread (pad.c): the DS2 bits of a tap without the pad */
void touch_set_mode(int mode, unsigned confirm, unsigned skip);   /* game thread, each frame: TM_*, the key type's DS2 bits */
int  touch_visible(int* mode);                  /* the pad is drawn (its mode); with an overlay window open only its F key */
void touch_layout(TouchCtl* c, float left, float right);   /* the controls at the size setting, between the screen's edges */
int  touch_live(int ctl);                       /* the control is shown and takes touches now */
int  touch_state(int ctl, float* dx, float* dy);   /* held; the stick: its knob's offset (-1..1) */
int  touch_stick_base(float* x, float* y);      /* the floating stick's base while held */
int  touch_fmenu(void);                         /* the F key's list is open */

#ifdef __cplusplus
}
#endif
#endif
