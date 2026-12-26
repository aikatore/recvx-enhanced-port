/* Mouse in the inventory and its sub-screens (pc/glue/menu_glue.c, game thread) fed by the
   host (pc/src/input/menu_mouse.c, main thread). */
#ifndef RECVX_MENU_MOUSE_H
#define RECVX_MENU_MOUSE_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct MenuMouse {
    volatile int on;        /* option (ini "menu_mouse", F1 Gameplay), default on */
    volatile int active;    /* game thread: a screen with mouse support is open */
    volatile int play;      /* game thread, every frame: the player has control (pc_in_play), which
                               overrides active: the cursor never outlasts a screen that ended another way */
    /* main thread -> game thread */
    volatile int x, y;      /* cursor in the game's 2D screen space (njDrawSprite2D: 640x480, 4:3 part), 1/16 px */
    volatile int held;      /* 1 left, 2 right */
    volatile int left, right, left_up;   /* button presses / left releases since the game last looked */
    volatile int wheel;     /* notches, > 0 = away from the player */
    /* a finger on a menu (touch.c "a finger on a menu"): lifted where it landed it is a click, moved up or down it scrolls */
    volatile int scroll;    /* ... how far, 1/16 px, > 0 down (the list goes with the finger) */
    volatile int swipe;     /* ... moved sideways: 1 to the right, -1 to the left, once per finger */
    volatile int drag;      /* ... sideways on a screen that wants it (hdrag): the coming press is where a drag began, no click */
    /* game thread -> main thread, from the screen's MouseTake: */
    volatile int hdrag;     /* it takes sideways drags (a slider's knob) */
    volatile float grab[4]; /* x0, y0, x1, y1 (game 2D px): there a finger is the held mouse button from the start (a scroll bar, a
                               map, an item turned); x1 <= x0: nowhere */
    volatile int pinch;     /* touch, two fingers off the pad: apart (> 0) or together, 1/1024 of the log of their distances' ratio */
} MenuMouse;

extern MenuMouse g_menu_mouse;

/* main thread */
void menu_mouse_event(const void* sdl_event);
void menu_mouse_update(void* window, int overlay_open);   /* once per presented frame */
int  menu_mouse_on(void);       /* any thread: the "menu_mouse" option and the input source lets the mouse play */
int  menu_mouse_cursor(void);   /* the OS cursor belongs to a menu, not play (third person releases the mouse) */
/* game thread (pc/glue/lobby_glue.c): what the mouse did since this screen last looked - the pointer in
   game 2D px, moved, button presses and wheel notches (none when the mouse is off); each screen keeps its
   own MouseTake (zeroed) */
typedef struct MouseTake {
    float x, y; int moved, left, right, wheel, px, py, seen, pinch;
    int rows;               /* a finger scrolls: rows since the last look, as the wheel's sign (> 0 up the list) */
    int drag;               /* the press (left) is a sideways drag's beginning: sliders only */
    /* set by the screen: */
    float row_h;            /* a row's height for rows (0: 22) */
    int hdrag;              /* MenuMouse.hdrag */
    float grab[4];          /* MenuMouse.grab */
    float dy;               /* (what is left of a row) */
} MouseTake;
void menu_mouse_take(MouseTake* t);
/* a list scrolled by rows (MouseTake.rows): its first row *top, the cursor *sel kept in view */
static inline void menu_drag_list(int rows, int* top, int* sel, int n, int vis)
{
    *top -= rows;
    if (*top > n - vis) *top = n - vis;
    if (*top < 0) *top = 0;
    if (*sel < *top) *sel = *top;
    if (*sel >= *top + vis) *sel = *top + vis - 1;
}

#ifdef __cplusplus
}
#endif
#endif
