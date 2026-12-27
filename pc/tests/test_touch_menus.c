/* The touch controls over the menus (src/input/touch.c, the real file, fed SDL's finger events): on every screen shape we
   know of (iPhone Duo folded and unfolded, iPhone 13, 20:9 and 16:9 phones, a square foldable, an iPad, a 16:10 tablet), at
   Size 50 / 100 / 130 and with layouts the player saved,
   - no control that shows lies over a screen that takes taps, over another control or off the screen, and BACK is there;
   - a touch does one thing: every point of the menu is a click when lifted there, a scroll when moved up or down (no
     click, no control), a knob or a swipe when moved sideways; a finger on a control never reaches the menu, wherever it
     slides; a second finger adds nothing; a menu that comes up under a held control gets nothing of that finger.
   Upright (touch.h: the picture above, the deck below; the Duo, an iPad, a tablet, phones): every control lies on the deck inside the safe
   area and over no other, every one works in every mode, the picture takes taps and the look drag, the deck between the
   controls nothing; the shape changing under held fingers lets go of all of them; both layouts of the editor are kept.
   The deck's bag (touch_bag, 8 and 10 slots): its cells and the health meter lie on the deck over no control and not over one
   another, a two-slot item's halves side by side; a tap gives its cell once, when lifted there, and only in play.
   "Aim" Toggle: a tap on whichever control aims leaves it on, the next one ends it, the stick and CROSS work meanwhile, the two
   aims (R1, L2) change over; a menu, a turn, an F window, a movie, the background, a gamepad and the game let go of it, a change
   of weapon only lifts it.
   A quick tap stays down until the game has read the pad, however slow its frames are. */
#include <SDL3/SDL.h>
static int win_w = 640, win_h = 480;
int touch_upright(int ww, int wh, float* x, float* y, float* k);
static bool t_size(SDL_Window* w, int* x, int* y) { (void)w; *x = win_w; *y = win_h; return true; }
#define SDL_GetWindowSize t_size
#define SDL_GetWindowSizeInPixels t_size
#define SDL_GetWindowPixelDensity(w) 1.0f
#define SDL_GetWindowID(w) 1
#include "../src/input/touch.c"

SDL_Window* g_window;
MenuMouse g_menu_mouse;
static int clicks, ups, hdrag;
float gs_hor_scale(void) { float a = (float)win_w / win_h / (4 / 3.0f); return a > 1 ? a : 1; }
void gs_window_to_screen(float px, float py, float* x, float* y)
{
    float ux, uy, uk;
    if (touch_upright(win_w, win_h, &ux, &uy, &uk)) { *x = (px - ux) / uk; *y = (py - uy) / uk; return; }
    float a = (float)win_w / win_h, k = a >= 4 / 3.0f ? win_h / 480.0f : win_w / 640.0f;   /* (narrower than 4:3: bars above and below) */
    *x = 320 + (px - win_w / 2.0f) / k; *y = 240 + (py - win_h / 2.0f) / k;
}
static void to_win(float x, float y, float* px, float* py)
{
    float ux, uy, uk;
    if (touch_upright(win_w, win_h, &ux, &uy, &uk)) { *px = (ux + x * uk) / win_w; *py = (uy + y * uk) / win_h; return; }
    float a = (float)win_w / win_h, k = a >= 4 / 3.0f ? win_h / 480.0f : win_w / 640.0f;
    *px = ((x - 320) * k + win_w / 2.0f) / win_w; *py = ((y - 240) * k + win_h / 2.0f) / win_h;
}
void pad_devices_changed(void) {}
static int input_on = 1, movie;
int pad_game_input_enabled(void) { return input_on; }
int pc_movie_on(void) { return movie; }
uint64_t gs_frame_count(void) { return 0; }
int bind_capture_left_ms(void) { return 0; }
int bind_get(int r, int d, int s) { (void)r; (void)d; (void)s; return 0; }
void host_log(const char* f, ...) { (void)f; }
int menu_mouse_on(void) { return 1; }
static int rtl;
int lang_rtl_text(void) { return rtl; }
void menu_mouse_event(const void* e) { if (((const SDL_Event*)e)->button.down) clicks++; else ups++; }
int overlay_covers(float x, float y) { (void)x; (void)y; return 0; }
int overlay_windows_open(void) { return 0; }
void overlay_windows_close(void) {}
void settings_save_later(void) {}

static int fails;
static const char* what = "";
#define CHECK(c, ...) do { if (!(c)) { if (fails++ < 30) { printf("FAIL %s: ", what); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static void finger(Uint32 type, int id, float x, float y)   /* with SDL's mouse twin before it, for finger 1 */
{
    SDL_Event e;
    float px, py;
    to_win(x, y, &px, &py);
    if (id == 1) {
        SDL_zero(e);
        e.type = type == SDL_EVENT_FINGER_DOWN ? SDL_EVENT_MOUSE_BUTTON_DOWN : type == SDL_EVENT_FINGER_UP ? SDL_EVENT_MOUSE_BUTTON_UP : SDL_EVENT_MOUSE_MOTION;
        if (e.type == SDL_EVENT_MOUSE_MOTION) { e.motion.which = SDL_TOUCH_MOUSEID; e.motion.x = px * win_w; e.motion.y = py * win_h; }
        else { e.button.which = SDL_TOUCH_MOUSEID; e.button.button = 1; e.button.down = type == SDL_EVENT_FINGER_DOWN; e.button.x = px * win_w; e.button.y = py * win_h; }
        if (!touch_event(&e) && e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) clicks += 100;   /* (a twin let through: a second thing) */
    }
    SDL_zero(e);
    e.type = type;
    e.tfinger.touchID = 1; e.tfinger.fingerID = (SDL_FingerID)id; e.tfinger.x = px; e.tfinger.y = py;
    touch_event(&e);
}
#define DOWN(id, x, y) finger(SDL_EVENT_FINGER_DOWN, id, x, y)
#define UP(id, x, y) finger(SDL_EVENT_FINGER_UP, id, x, y)
static void slide(int id, float x0, float y0, float x1, float y1)
{
    for (int i = 1; i <= 12; i++) finger(SDL_EVENT_FINGER_MOTION, id, x0 + (x1 - x0) * i / 12, y0 + (y1 - y0) * i / 12);
}

typedef struct { int click, up, scroll, swipe, drag, right, ctl; float stick; } Did;
static int any_held(void) { int n = 0; for (int i = 0; i < TC_N; i++) n += held[i]; return n; }
static Did did(void)   /* since the last call */
{
    Did d = { clicks, ups, g_menu_mouse.scroll, g_menu_mouse.swipe, g_menu_mouse.drag, g_menu_mouse.right, any_held(), sqrtf(stick_dx * stick_dx + stick_dy * stick_dy) };
    clicks = ups = 0;
    g_menu_mouse.scroll = 0; g_menu_mouse.swipe = 0; g_menu_mouse.drag = 0; g_menu_mouse.right = 0;
    return d;
}
static void to_back(void) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_WILL_ENTER_BACKGROUND; SDL_PushEvent(&e); SDL_FlushEvent(e.type); touch_pump(); }   /* (as on a device: only the watchers see it) */
static void mode(int m) { touch_set_mode(m, 0x4000, 0, 0x2000, 0, 1); mode_change(); }

static void box(const TouchCtl* c, float* x0, float* y0, float* x1, float* y1)
{
    float hw = c->h ? c->w / 2 : c->w, hh = c->h ? c->h / 2 : c->w;
    *x0 = c->x - hw; *x1 = c->x + hw; *y0 = c->y - hh; *y1 = c->y + hh;
}

static int crosses(const TouchCtl* a, const TouchCtl* b)   /* a circle's real edge, not its box's corner */
{
    float x0, y0, x1, y1, a0, b0, a1, b1, dx, dy;
    box(a, &x0, &y0, &x1, &y1); box(b, &a0, &b0, &a1, &b1);
    if (!a->h && !b->h) return hypotf(a->x - b->x, a->y - b->y) < a->w + b->w;
    if (!a->h) return crosses(b, a);
    if (b->h) return x1 > a0 + 0.1f && x0 < a1 - 0.1f && y1 > b0 + 0.1f && y0 < b1 - 0.1f;
    dx = fmaxf(0, fabsf(a->x - b->x) - a->w / 2); dy = fmaxf(0, fabsf(a->y - b->y) - a->h / 2);
    return hypotf(dx, dy) < b->w - 0.1f;
}

static int android;
static void shape(int w, int h, const float* safe)
{
    SDL_Rect a = safe_use((SDL_Rect){ (int)safe[0], (int)safe[1], w - (int)(safe[0] + safe[2]), h - (int)(safe[1] + safe[3]) }, w, h, android);
    win_w = w; win_h = h;
    safe_set(a.x, a.y, a.x + a.w, a.y + a.h);
    shape_change();
}

static void deck_checks(int whole)   /* whole: the default layout */
{
    TouchCtl c[TC_N];
    static const int modes[] = { TM_PLAY, TM_LOOK, TM_CUT, TM_HIDDEN, TM_DPAD, TM_MENU, TM_GMENU };
    float x0, y0, x1, y1, px, py, t, b;
    to_win(0, 480, &px, &t); to_win(640, deck.y + deck.h / 2, &py, &b);
    CHECK(px * win_w >= safe_px[0] - 1 && py * win_w <= win_w - safe_px[2] + 1 && b * win_h <= win_h - safe_px[3] + 1, "the deck is not inside the safe area");
    to_win(0, 0, &px, &py);
    CHECK(py * win_h >= safe_px[1] - 1, "the picture is not inside the safe area");
    for (size_t k = 0; k < SDL_arraysize(modes); k++) {
        int m = modes[k];
        mode(m); did();
        touch_layout_for(c, edge_l(), edge_r(), m);
        for (int i = 0; i < TC_EDIT_N; i++) {
            if (i == TC_CLOSE && !touch_live(i)) { CHECK(m != TM_DPAD && m != TM_MENU && m != TM_GMENU, "upright, mode %d: no BACK", m); continue; }
            CHECK(touch_live(i), "upright, mode %d: control %d is off", m, i);
            box(&c[i], &x0, &y0, &x1, &y1);
            CHECK(x0 >= -0.1f && x1 <= 640.1f && y0 >= 480 && y1 <= deck.y + deck.h / 2 + 0.1f, "upright: control %d (%.0f..%.0f, %.0f..%.0f) is not on the deck (480..%.0f)", i, x0, x1, y0, y1, deck.y + deck.h / 2);
            if (!whole) continue;
            for (int j = 0; j < i; j++) CHECK(!touch_live(j) || !crosses(&c[i], &c[j]), "upright: controls %d and %d overlap", j, i);
            DOWN(1, c[i].x, c[i].y);
            CHECK(held[i] == 1 && any_held() == 1, "upright, mode %d: control %d does not work", m, i);
            UP(1, c[i].x, c[i].y);
            CHECK(!any_held(), "upright, mode %d: control %d stays held", m, i);
            if (i == TC_FKEY) fmenu = 0;
        }
        if (!whole) continue;
        if (m == TM_CUT || m == TM_HIDDEN) {   /* a tap on the picture confirms; one between the controls does nothing */
            SDL_SetAtomicU32(&bits_until, 0); DOWN(1, 320, 200); UP(1, 320, 200);
            CHECK(SDL_GetAtomicU32(&bits_until), "upright, mode %d: a tap on the picture does nothing", m);
            SDL_SetAtomicU32(&bits_until, 0); DOWN(1, 320, c[TC_L1].y); UP(1, 320, c[TC_L1].y);
            CHECK(!SDL_GetAtomicU32(&bits_until), "upright, mode %d: a tap between the controls confirms", m);
        }
        for (int j = 0; j < 3; j++) {   /* the picture, the deck's right half and left half between the controls */
            float x = j == 1 ? 360 : j == 2 ? 240 : 320, y = j ? c[TC_STICK].y : 240;
            if (inside(&c[TC_SQUARE], x, y, 8) || inside(&c[TC_STICK], x, y, 8)) continue;
            did(); look_x = 0;
            DOWN(1, x, y); slide(1, x, y, x + 40, y);
            CHECK((look_x != 0) == (m == TM_LOOK && j < 2), "upright, mode %d, part %d: the look area", m, j);
            CHECK(j == 0 || !gest.st, "upright, mode %d: a finger on the deck is the menu's", m);
            UP(1, x + 40, y);
        }
        did();
    }
}

static void bag_checks(int whole)
{
    static const int modes[] = { TM_PLAY, TM_LOOK, TM_CUT, TM_HIDDEN, TM_DPAD, TM_MENU, TM_GMENU };
    TouchCtl c[TC_N], k[12];
    float x0, y0, x1, y1;
    for (int n = 8; n <= 10; n += 2) {
        touch_set_bag(n);
        mode(TM_PLAY); did(); touch_take_bag();
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
        touch_bag(n, &k[n + 1], k);   /* (the last: the meter) */
        for (int i = 0; i <= n + 1; i++) {
            box(&k[i], &x0, &y0, &x1, &y1);
            CHECK(x0 >= -0.1f && x1 <= 640.1f && y0 >= 480 && y1 <= deck.y + deck.h / 2, "bag %d, cell %d (%.0f..%.0f, %.0f..%.0f) is not on the deck", n, i, x0, x1, y0, y1);
            CHECK(x1 - x0 > 30 && y1 - y0 > 20, "bag %d, cell %d is %.0f x %.0f", n, i, x1 - x0, y1 - y0);
            for (int j = 0; j < i; j++) CHECK(!crosses(&k[i], &k[j]), "bag %d: cells %d and %d overlap", n, j, i);
            for (int j = 0; whole && j < TC_EDIT_N; j++) CHECK(!touch_live(j) || !crosses(&k[i], &c[j]), "bag %d: cell %d lies on control %d", n, i, j);
        }
        for (int i = 1; i < n; i += 2) CHECK(k[i].y == k[i + 1].y && fabsf(k[i + 1].x - k[i].x - k[i].w) < 8, "bag %d: slots %d and %d are not side by side", n, i, i + 1);
        if (!whole) continue;   /* (a control the player placed may lie on a cell: it is the control's) */
        for (size_t q = 0; q < SDL_arraysize(modes); q++) for (int i = 0; i <= n; i++) {
            int play = modes[q] == TM_PLAY || modes[q] == TM_LOOK;
            mode(modes[q]); did();
            DOWN(1, k[i].x, k[i].y);
            CHECK(touch_take_bag() == -1 && any_held() == play, "bag %d, mode %d: a finger that only landed on cell %d did something", n, modes[q], i);
            UP(1, k[i].x + 1, k[i].y);
            CHECK(touch_take_bag() == (play ? i : -1), "bag %d, mode %d: a tap on cell %d", n, modes[q], i);
            CHECK(touch_take_bag() == -1, "bag %d: a tap counts twice", n);
        }
        mode(TM_PLAY);
        DOWN(1, k[1].x, k[1].y); slide(1, k[1].x, k[1].y, k[3].x, k[3].y); UP(1, k[3].x, k[3].y);
        CHECK(touch_take_bag() == -1, "bag %d: a brush over the cells is a tap", n);
        DOWN(1, k[1].x, k[1].y); mode(TM_MENU); UP(1, k[1].x, k[1].y);
        CHECK(touch_take_bag() == -1, "bag %d: a menu came up under the finger, a tap all the same", n);
        did();
    }
    touch_set_bag(0); mode(TM_PLAY);
    DOWN(1, k[1].x, k[1].y); UP(1, k[1].x, k[1].y);
    CHECK(touch_take_bag() == -1, "no bag: a tap on it");
}

static void safe_checks(void)   /* which unsafe edges are kept free: the iPhone Duo's outer screen uses its side bar, no other device's camera is covered */
{
    static const struct { const char* name; int android, w, h; float safe[4], free[4]; int corner; } s[] = {
        { "Duo folded, camera left", 0, 2034, 1398, { 252, 0, 0, 102 }, { 0, 0, 0, 102 }, 0 }, { "Duo folded, camera right", 0, 2034, 1398, { 0, 0, 252, 102 }, { 0, 0, 0, 102 }, 0 },
        { "Duo folded, upright", 0, 1398, 2034, { 0, 0, 252, 102 }, { 0, 0, 0, 102 }, 1 },
        { "iPhone 13", 0, 2532, 1170, { 141, 0, 141, 63 }, { 141, 0, 141, 63 }, 0 }, { "iPhone 13, upright", 0, 1170, 2532, { 0, 141, 0, 102 }, { 0, 141, 0, 102 }, 0 },
        { "Android, a camera at the side", 1, 2400, 1080, { 120, 0, 0, 0 }, { 0 }, 0 },   /* (the whole screen, as ever) */
        { "Android, a notch at the top, upright", 1, 1080, 2400, { 0, 120, 0, 0 }, { 0, 120, 0, 0 }, 0 },
        { "Android tablet, a notch at the long edge, upright", 1, 1848, 2960, { 0, 0, 90, 0 }, { 0, 0, 90, 0 }, 0 } };
    memset(pos_of, 0, sizeof(pos_of)); g_touch.size = 100;
    for (size_t i = 0; i < SDL_arraysize(s); i++) {
        what = s[i].name; android = s[i].android;
        shape(s[i].w, s[i].h, s[i].safe);
        CHECK(!memcmp(safe_px, s[i].free, sizeof(safe_px)), "kept free: left %.0f top %.0f right %.0f bottom %.0f", safe_px[0], safe_px[1], safe_px[2], safe_px[3]);
        CHECK(touch_corner_camera() == s[i].corner, "a camera in the corner: %d", touch_corner_camera());
    }
    android = 0;
}

static void turn_checks(void)   /* the Duo turned, folded, unfolded with fingers down */
{
    static const struct { int w, h; float safe[4]; } s[] = { { 2853, 2007, { 0, 0, 0, 102 } }, { 2007, 2853, { 0, 0, 0, 102 } }, { 2034, 1398, { 252, 0, 0, 102 } }, { 1398, 2034, { 0, 0, 252, 102 } } };
    TouchCtl c[TC_N];
    memset(pos_of, 0, sizeof(pos_of)); g_touch.size = 100;
    for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) if (a != b) {
        what = "turned";
        shape(s[a].w, s[a].h, s[a].safe);
        CHECK(up == (a & 1), "shape %d: upright %d", a, up);
        mode(TM_PLAY); did();
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
        DOWN(1, c[TC_STICK].x, c[TC_STICK].y); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x + 60, c[TC_STICK].y);
        DOWN(2, c[TC_R1].x, c[TC_R1].y);
        if (up) { TouchCtl me, k[11]; touch_set_bag(8); touch_bag(8, &me, k); DOWN(3, k[2].x, k[2].y); }
        CHECK(any_held() == 2 + up && stick_dx > 0.5f, "%d: stick and R1 are not held", a);
        shape(s[b].w, s[b].h, s[b].safe);
        CHECK(!any_held() && stick_dx == 0, "%d to %d: still held", a, b);
        slide(1, 100, 200, 300, 300);
        CHECK(!any_held() && stick_dx == 0, "%d to %d: the old finger does something", a, b);
        UP(1, 300, 300); UP(2, 300, 300); UP(3, 300, 300);
        CHECK(touch_take_bag() == -1, "%d to %d: the turn tapped an item", a, b);
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
        DOWN(1, c[TC_CROSS].x, c[TC_CROSS].y);
        CHECK(held[TC_CROSS] == 1, "%d to %d: the buttons do not work", a, b);
        UP(1, c[TC_CROSS].x, c[TC_CROSS].y);
        mode(TM_MENU); did();   /* a finger on a menu's row */
        DOWN(1, 300, 300); shape(s[a].w, s[a].h, s[a].safe); UP(1, 300, 300);
        CHECK(!did().click, "%d to %d: a finger from before the turn clicked", b, a);
        DOWN(1, 300, 300); UP(1, 300, 300);
        CHECK(did().click == 1, "%d to %d: a tap does not click", b, a);
    }
    {   /* the editor: each shape its own places, both in recvx.ini */
        FILE* f = tmpfile();
        char l[128], k[64], v[64];
        float dx, dy, sx;
        shape(s[0].w, s[0].h, s[0].safe); place(TC_CROSS, 300, 100); sx = pos[TC_CROSS].x;
        shape(s[1].w, s[1].h, s[1].safe); CHECK(!pos[TC_CROSS].set, "a place of the sideways layout is on the deck");
        place(TC_CROSS, 300, 700); resize(TC_CROSS, 150);
        touch_layout(c, 0, 640); dx = c[TC_CROSS].x; dy = c[TC_CROSS].y;
        CHECK(fabsf(dx - 300) < 0.5f && fabsf(dy - 700) < 0.5f, "the deck's CROSS is at %.0f %.0f", dx, dy);
        place(TC_L2, 100, 200); touch_layout(c, 0, 640);
        CHECK(c[TC_L2].y - c[TC_L2].h / 2 >= 479.9f, "a control dragged onto the picture");
        touch_ini_write(f); rewind(f); memset(pos_of, 0, sizeof(pos_of));
        while (fgets(l, sizeof(l), f)) if (sscanf(l, "%63s = %63[^\n]", k, v) == 2) touch_ini_line(k, v);
        fclose(f);
        touch_layout(c, 0, 640);
        CHECK(fabsf(c[TC_CROSS].x - dx) < 0.5f && fabsf(c[TC_CROSS].y - dy) < 0.5f && pos[TC_CROSS].scale == 150 && fabsf(pos_of[0][TC_CROSS].x - sx) < 0.001f && pos_of[0][TC_CROSS].scale == 100, "the layouts read back differ");
        memset(pos_of, 0, sizeof(pos_of));
    }
    /* no upright layout: Touch Controls off, a nearly square window, a wide one */
    g_touch.mode = 0; shape(2007, 2853, s[1].safe); CHECK(!up, "upright with the controls off"); g_touch.mode = 1;
    shape(1000, 1010, (float[4]){ 0 }); CHECK(!up, "a square window is upright");
}

static int aims(int c)   /* the control as the virtual gamepad has it */
{
    apply();
    SDL_UpdateJoysticks();
    return c == TC_L2 ? SDL_GetJoystickAxis(vjoy, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 0 : c == TC_R2 ? SDL_GetJoystickAxis(vjoy, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 0 :
           SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
}
static void aim_checks(void)
{
    static const float none[4] = { 0 };
    TouchCtl c[TC_N];
    float dx, dy;
    SDL_Event e;
    if (!vjoy) { CHECK(0, "no virtual gamepad: %s", SDL_GetError()); return; }
    memset(pos_of, 0, sizeof(pos_of)); g_touch.size = 100;
    memset(hold_until, 0, sizeof(hold_until));
    for (int s = 0; s < 2; s++) {
        what = s ? "aim, upright" : "aim, sideways";
        shape(s ? 2007 : 2853, s ? 2853 : 2007, none); mode(TM_PLAY); did();
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
#define TAP(i) do { DOWN(5, c[i].x, c[i].y); UP(5, c[i].x, c[i].y); hold_until[i] = 0; } while (0)
        for (int k = 0; k < 2; k++) {
            int i = k ? TC_L2 : TC_R1, o = k ? TC_R1 : TC_L2;
            touch_aim_set(1u << TC_R1 | 1u << TC_L2, 0);
            CHECK(!aims(i), "%d: on before the tap", i);
            DOWN(5, c[i].x, c[i].y); CHECK(aims(i), "%d: not on as the finger lands", i);
            UP(5, c[i].x, c[i].y); hold_until[i] = 0;
            CHECK(aims(i) && touch_state(i, &dx, &dy) == 2, "%d: a tap does not leave it on", i);
            /* the stick and CROSS, held and tapped, while it is on */
            DOWN(1, c[TC_STICK].x, c[TC_STICK].y); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x, c[TC_STICK].y - 60);
            for (int n = 0; n < 3; n++) { DOWN(2, c[TC_CROSS].x, c[TC_CROSS].y); CHECK(aims(i) && held[TC_CROSS] && stick_dy < -0.5f, "%d: aim, stick and CROSS together", i); UP(2, c[TC_CROSS].x, c[TC_CROSS].y); }
            UP(1, 0, 0);
            CHECK(aims(i), "%d: off after firing", i);
            TAP(o); CHECK(aims(o) && !aims(i), "%d: %d does not take over", i, o);
            TAP(o); CHECK(!aims(o) && !aims(i) && !touch_state(o, &dx, &dy), "%d: the second tap does not end it", o);
            TAP(i); touch_aim_pause(1); CHECK(!aims(i) && touch_aim_on() == i, "%d: not lifted for a change of weapon", i);
            touch_aim_pause(0); CHECK(aims(i), "%d: not back after it", i);
            touch_aim_off("test"); CHECK(!aims(i), "%d: the game does not end it", i);
#define ENDS(name, how) do { TAP(i); CHECK(aims(i), "%d: not on before %s", i, name); how; CHECK(!touch_aim_on() && !aims(i), "%d: still on after %s", i, name); did(); } while (0)
            ENDS("a menu", (mode(TM_MENU), mode(TM_PLAY)));
            ENDS("the inventory", (mode(TM_GMENU), mode(TM_PLAY)));
            ENDS("a turn", (shape(s ? 2853 : 2007, s ? 2007 : 2853, none), shape(s ? 2007 : 2853, s ? 2853 : 2007, none)));
            ENDS("the background", to_back());
            ENDS("a movie", (movie = 1, touch_pump(), movie = 0));
            ENDS("an F window", (input_on = 0, touch_pump(), input_on = 1));
            SDL_zero(e); e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN; e.gbutton.which = vid + 1;
            ENDS("a gamepad's press", touch_event(&e));
            set_real(0, ""); SDL_zero(e); e.type = SDL_EVENT_GAMEPAD_ADDED; e.gdevice.which = vid + 1;
            ENDS("a gamepad connected", touch_event(&e));
            memset(real, 0, sizeof(real));
            /* it does not aim now (no weapon, a door), or "Hold": held as any button */
            for (int h = 0; h < 2; h++) {
                g_touch.aim = h; touch_aim_set(h ? 0 : 1u << i, 0);
                DOWN(5, c[i].x, c[i].y); CHECK(aims(i) && touch_state(i, &dx, &dy) == 1, "%d: not held (%d)", i, h);
                UP(5, c[i].x, c[i].y); hold_until[i] = 0; CHECK(!aims(i) && !touch_aim_on(), "%d: left on (%d)", i, h);
            }
        }
        /* the quick knife's button (R2) with it: the knife out, from the aim to the knife and back to the aim, and where the game puts it away */
        g_touch.aim = 1; touch_aim_set(1u << TC_R1 | 1u << TC_L2 | 1u << TC_R2, 1u << TC_R2);
        TAP(TC_R2); CHECK(aims(TC_R2) && touch_knife_on() && touch_state(TC_R2, &dx, &dy) == 2, "a tap does not keep the knife out");
        TAP(TC_R2); CHECK(!aims(TC_R2) && !touch_aim_on(), "the second tap does not put it away");
        TAP(TC_R1); TAP(TC_R2); CHECK(aims(TC_R2) && !aims(TC_R1), "R1, then R2: not the knife");
        TAP(TC_R2); CHECK(aims(TC_R1) && !aims(TC_R2) && !touch_knife_on(), "R2 again: not back to the aim");
        TAP(TC_R2); touch_knife_off("test"); CHECK(aims(TC_R1) && !touch_knife_on(), "the game puts it away: not back to the aim");
        touch_knife_off("test"); CHECK(aims(TC_R1), "no knife out: the aim ended");
        TAP(TC_R2); touch_aim_off("test"); CHECK(!touch_aim_on(), "the game ends it: still on");
        TAP(TC_R2); touch_knife_off("test"); CHECK(!touch_aim_on(), "an aim ended before came back");
        TAP(TC_R2); TAP(TC_R1); CHECK(aims(TC_R1) && !aims(TC_R2), "the knife, then R1: not the gun");
        TAP(TC_R1); CHECK(!touch_aim_on(), "R1 again: still on");
        for (int i = TC_R2, k = 0; k < 2; k++) {   /* (k: with the aim on before: that ends with it) */
            if (k) TAP(TC_R1);
            ENDS("a menu", (mode(TM_MENU), mode(TM_PLAY)));
            if (k) TAP(TC_R1);
            ENDS("the background", to_back());
        }
    }
    touch_aim_set(0, 0);
}

/* the word beside a face button: on the screen's or deck's safe part, over no control and no word of the shoulder buttons, START, SELECT */
static void word_checks(int w, int h)
{
    TouchCtl c[TC_N];
    touch_layout_for(c, edge_l(), edge_r(), TM_LOOK);
    for (int b = TC_CROSS; b <= TC_TRIANGLE; b++) {
        TouchCtl t = touch_word(c, b);
        float l = up ? 0 : edge_l() + safe_in[0], r = up ? 640 : edge_r() - safe_in[2], ts = c[b].w / (up ? 34 : 24);
        CHECK(t.x - t.w / 2 >= l && t.x + t.w / 2 <= r, "%dx%d: the word at %d leaves the screen", w, h, b);
        CHECK(t.w >= 47 * ts, "%dx%d: no room for the word at %d", w, h, b);
        for (int i = TC_STICK; i < TC_CLOSE; i++) {
            float hw = c[i].h ? c[i].w / 2 : c[i].w, hh = c[i].h ? c[i].h / 2 + 15 * ts : c[i].w;
            CHECK(!(fabsf(c[i].x - t.x) < hw + t.w / 2 && fabsf(c[i].y - t.y) < hh + t.h / 2), "%dx%d, size %d: the word at %d lies on control %d", w, h, g_touch.size, b, i);
        }
    }
}

/* a quick tap while the pictures are slow: its button stays down until the game read the pad twice, however long that takes (up to a
   second), and then comes up; the same for the stick as a d-pad and for a tap that confirms where no pad shows */
static void slow_checks(void)
{
    static const float none[4] = { 0 };
    static const int set[] = { TC_START, TC_SELECT, TC_CROSS, TC_TRIANGLE, TC_L2, TC_R2 };
    TouchCtl c[TC_N];
    if (!vjoy) return;
    memset(pos_of, 0, sizeof(pos_of)); memset(hold_until, 0, sizeof(hold_until)); g_touch.size = 100;
    for (int s = 0; s < 2; s++) {
        what = s ? "slow, upright" : "slow, sideways";
        shape(s ? 1398 : 2034, s ? 2034 : 1398, none); mode(TM_PLAY); did();
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
        for (size_t i = 0; i < SDL_arraysize(set); i++) { DOWN(5, c[set[i]].x, c[set[i]].y); UP(5, 0, 0); }
        SDL_Delay(120);
        for (int r = 0; r <= 2; r++) {
            apply(); SDL_UpdateJoysticks();
            for (size_t i = 0; i < SDL_arraysize(set); i++)
                CHECK((set[i] == TC_L2 || set[i] == TC_R2 ? aims(set[i]) : SDL_GetJoystickButton(vjoy, btn[set[i]] - 1)) == (r < 2), "control %d after %d reads: %s", set[i], r, r < 2 ? "let go unseen" : "still down");
            touch_pad_read();
        }
        mode(TM_DPAD);
        touch_layout_for(c, edge_l(), edge_r(), TM_DPAD);
        DOWN(5, c[TC_STICK].x + c[TC_STICK].w * 0.8f, c[TC_STICK].y); UP(5, 0, 0);
        SDL_Delay(120);
        for (int r = 0; r <= 2; r++) { apply(); SDL_UpdateJoysticks(); CHECK(touch_dpad() == (r < 2 ? 2 : 0), "the d-pad after %d reads: %x", r, touch_dpad()); touch_pad_read(); }
        press_bits(0x4000);
        SDL_Delay(150);
        for (int r = 0; r <= 2; r++) { CHECK(touch_pad_bits() == (r < 2 ? 0x4000 : 0), "a tap's buttons after %d reads: %x", r, touch_pad_bits()); touch_pad_read(); }
        DOWN(5, c[TC_CROSS].x, c[TC_CROSS].y); UP(5, 0, 0); hold_until[TC_CROSS] -= SEEN_MS + 70;   /* (nobody reads: not for ever) */
        apply(); CHECK(!quick(TC_CROSS), "a tap nobody reads stays down");
    }
}

/* the weapon wheel by touch (R3): held, tapped open, its parts, a tap beside it, the stick as its d-pad */
static int r3(void) { apply(); SDL_UpdateJoysticks(); return SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_RIGHT_STICK); }
static void wheel_checks(void)
{
    static const float none[4] = { 0 };
    static const struct { int w, h; } shapes[] = { { 640, 480 }, { 2853, 2007 }, { 1600, 720 }, { 2007, 2853 } };
    const unsigned hold = 1u << TC_R3, page = 1u << TC_R1;
    TouchCtl c[TC_N], w[5];
    float x0, y0, x1, y1, k;
    if (!vjoy) return;
    memset(pos_of, 0, sizeof(pos_of)); memset(hold_until, 0, sizeof(hold_until)); g_touch.size = 100;
    for (int s = 0; s < 4; s++) {
        what = "wheel";
        shape(shapes[s].w, shapes[s].h, none); mode(TM_PLAY); did();
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
        k = touch_wheel(w);
        CHECK(k >= 1 && k <= 1.5f, "shape %d: scale %.2f", s, k);
        for (int i = 0; i < 5; i++) for (int j = TC_STICK; j <= TC_SELECT; j++) {
            box(&c[j], &x0, &y0, &x1, &y1);
            CHECK(fabsf(w[i].x - (x0 + x1) / 2) >= w[i].w / 2 + (x1 - x0) / 2 - 1 || fabsf(w[i].y - (y0 + y1) / 2) >= w[i].h / 2 + (y1 - y0) / 2 - 1, "shape %d: part %d lies on control %d", s, i, j);
        }
#define UPW(on) (touch_wheel_set(hold, (on) ? page : 0, on), apply())
#define OPEN() do { UPW(0); DOWN(5, c[TC_R3].x, c[TC_R3].y); UPW(1); UP(5, 0, 0); hold_until[TC_R3] = 0; CHECK(r3() && touch_wheel_open() == TC_R3 && wheel_stick, "shape %d: a tap does not leave it open", s); } while (0)
#define SHUT(name) do { CHECK(!touch_wheel_open() && !r3() && !wheel_stick, "shape %d: still open after %s", s, name); UPW(0); did(); } while (0)
        OPEN(); DOWN(6, c[TC_R3].x, c[TC_R3].y); UP(6, 0, 0); SHUT("its button");
        OPEN(); DOWN(6, 320, 420); UP(6, 320, 420); SHUT("a tap beside it");
        OPEN(); DOWN(6, c[TC_CIRCLE].x, c[TC_CIRCLE].y); CHECK(held[TC_CIRCLE], "shape %d: run does nothing", s); UP(6, 0, 0); hold_until[TC_CIRCLE] = 0; SHUT("run");
        OPEN(); DOWN(6, c[TC_STICK].x, c[TC_STICK].y); UP(6, c[TC_STICK].x, c[TC_STICK].y); SHUT("a tap on the stick's side");
        for (int i = 0; i < 5; i++) {   /* (what it picks, and that it closes then, is the game's) */
            OPEN(); touch_take_wheel(); DOWN(6, w[i].x, w[i].y); UP(6, 0, 0);
            CHECK(touch_take_wheel() == 1u << i && touch_wheel_open(), "shape %d: a tap on part %d", s, i);
            touch_wheel_off("picked"); SHUT("a pick");
        }
        OPEN(); DOWN(6, c[TC_R1].x, c[TC_R1].y); CHECK(held[TC_R1] && touch_wheel_open(), "shape %d: the page button closes it", s); UP(6, 0, 0); hold_until[TC_R1] = 0;
        /* the stick: a d-pad, no axes; the thumb that picked does not walk on, a new one does */
        DOWN(1, c[TC_STICK].x, c[TC_STICK].y); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x + 60, c[TC_STICK].y); apply(); SDL_UpdateJoysticks();
        CHECK(touch_dpad() == 2 && !SDL_GetJoystickAxis(vjoy, SDL_GAMEPAD_AXIS_LEFTX), "shape %d: the stick is no d-pad", s);
        touch_wheel_off("picked"); apply(); SDL_UpdateJoysticks();
        CHECK(!touch_dpad() && !SDL_GetJoystickAxis(vjoy, SDL_GAMEPAD_AXIS_LEFTX) && !SDL_GetJoystickButton(vjoy, SDL_GAMEPAD_BUTTON_DPAD_RIGHT), "shape %d: the pick walks on", s);
        SHUT("the stick's pick"); UP(1, 0, 0);
        /* one that walked as it came up picks nothing before it was back in the middle */
        DOWN(1, c[TC_STICK].x, c[TC_STICK].y); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x + 60, c[TC_STICK].y); apply(); SDL_UpdateJoysticks();
        CHECK(SDL_GetJoystickAxis(vjoy, SDL_GAMEPAD_AXIS_LEFTX) > 20000, "shape %d: the stick does not walk", s);
        OPEN(); SDL_UpdateJoysticks();
        CHECK(!touch_dpad() && !SDL_GetJoystickAxis(vjoy, SDL_GAMEPAD_AXIS_LEFTX), "shape %d: the walking thumb walks or picks", s);
        slide(1, c[TC_STICK].x + 60, c[TC_STICK].y, c[TC_STICK].x, c[TC_STICK].y); apply(); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x, c[TC_STICK].y - 60); apply();
        CHECK(touch_dpad() == 1, "shape %d: then it does not pick", s);
        UP(1, 0, 0); hold_until[TC_STICK] = 0;
        mode(TM_MENU); mode(TM_PLAY); SHUT("a menu");
        OPEN(); to_back(); SHUT("the background");
        /* held: open while held; a pick with it held is no tap */
        UPW(0); DOWN(5, c[TC_R3].x, c[TC_R3].y); UPW(1); wheel_at -= WHEEL_TAP; UP(5, 0, 0); hold_until[TC_R3] = 0; r3(); SHUT("holding it");
        DOWN(5, c[TC_R3].x, c[TC_R3].y); UPW(1); touch_wheel_off("picked"); CHECK(r3() && wheel_stick, "shape %d: a pick closes a held one", s); UP(5, 0, 0); hold_until[TC_R3] = 0; r3(); SHUT("a pick, held");
        touch_wheel_set(0, 0, 0); DOWN(5, c[TC_R3].x, c[TC_R3].y); UP(5, 0, 0); hold_until[TC_R3] = 0; r3(); SHUT("a tap where it cannot be");
    }
}

static void top_check(const TouchCtl* c)   /* the frame rate and ping (overlay.cpp) lie over no control */
{
    float x0, y0, x1, y1, x = edge_l() + touch_top_mid() * (edge_r() - edge_l());
    for (int i = 0; i < TC_LOOK; i++) {
        if (!touch_live(i)) continue;
        box(&c[i], &x0, &y0, &x1, &y1);
        CHECK(!(x1 > x - TOUCH_TOP_W / 2 + 0.1f && x0 < x + TOUCH_TOP_W / 2 - 0.1f && y0 < TOUCH_TOP_H), "control %d (%.0f..%.0f, %.0f..%.0f) lies under the frame rate at %.0f", i, x0, x1, y0, y1, x);
    }
}
static void layout_checks(int m)
{
    TouchCtl c[TC_N];
    float l = edge_l(), r = edge_r(), x0, y0, x1, y1, a0, b0, a1, b1;
    touch_layout_for(c, l, r, m);
    CHECK(touch_live(TC_CLOSE), "no BACK");
    top_check(c);
    for (int i = 0; i < TC_LOOK; i++) {
        if (!touch_live(i)) continue;
        box(&c[i], &x0, &y0, &x1, &y1);
        CHECK(up || !(x1 > 0 && x0 < 640 && y1 > TOUCH_MENU_TOP + 0.01f), "control %d (%.0f..%.0f, %.0f..%.0f) lies over the menu", i, x0, x1, y0, y1);
        CHECK(up || (x0 >= l - 9 && x1 <= r + 9 && y0 >= -1 && y1 <= 481), "control %d (%.0f..%.0f, %.0f..%.0f) is off the screen %.0f..%.0f", i, x0, x1, y0, y1, l, r);
        if (!up) for (int k = 0; k < i; k++) if (touch_live(k)) {
            box(&c[k], &a0, &b0, &a1, &b1);
            CHECK(!(x1 > a0 + 0.1f && x0 < a1 - 0.1f && y1 > b0 + 0.1f && y0 < b1 - 0.1f), "controls %d and %d overlap", k, i);
        }
    }
}

static void touch_checks(int m)
{
    TouchCtl c[TC_N];
    Did d;
    touch_layout_for(c, edge_l(), edge_r(), m);
    did();
    for (int y = 40; y < 478; y += 23) for (int x = 3; x < 640; x += 29) {
        DOWN(1, x, y); d = did();
        CHECK(!d.click && !d.ctl, "%d,%d: a finger that only landed did something (click %d, control %d)", x, y, d.click, d.ctl);
        UP(1, x, y); d = did();
        CHECK(d.click == 1 && d.up == 1 && !d.scroll && !d.swipe && !d.right, "%d,%d: a tap is not one click (%d)", x, y, d.click);
        DOWN(1, x, y); slide(1, x, y, x + 12, y < 240 ? y + 150 : y - 150); d = did();   /* (a list, over whatever is there) */
        CHECK(d.scroll && !d.click && !d.ctl && !d.swipe && !d.drag, "%d,%d: a drag up or down is not only a scroll", x, y);
        UP(1, x, y); d = did();
        CHECK(!d.click && !d.ctl, "%d,%d: the drag's end pressed something", x, y);
        for (hdrag = 0; hdrag < 2; hdrag++) {
            g_menu_mouse.hdrag = hdrag;
            DOWN(1, x, y); slide(1, x, y, x < 320 ? x + 200 : x - 200, y + 6); d = did();
            CHECK(!d.scroll && !d.ctl && (hdrag ? d.click == 1 && d.drag && !d.swipe : !d.click && d.swipe), "%d,%d: a sideways drag (knobs %d)", x, y, hdrag);
            UP(1, x, y); d = did();
            CHECK(!d.click && d.up == hdrag, "%d,%d: a sideways drag's end", x, y);
        }
        g_menu_mouse.hdrag = 0;
    }
    /* two fingers: the second one, and then the first, press and scroll nothing more */
    DOWN(1, 300, 200); DOWN(2, 340, 300); UP(2, 340, 300); UP(1, 300, 200); d = did();
    CHECK(!d.click && !d.scroll && !d.ctl, "two fingers pressed something");
    /* every control: held and slid across the whole menu and back, it is that control's alone */
    for (int i = 0; i < TC_LOOK; i++) if (touch_live(i) && i != TC_FKEY) {
        if (up && (pos[TC_CLOSE].set || pos[TC_CROSS].set || pos[TC_STICK].set) && hit_as(c[i].x, c[i].y, 1) != i) continue;   /* (a control the player placed lies there) */
        DOWN(1, c[i].x, c[i].y); d = did();
        CHECK(d.ctl == 1 && held[i] == 1 && !d.click, "control %d is not held by a finger on it", i);
        CHECK(d.right == (i == TC_CLOSE), "control %d: BACK %d", i, d.right);
        slide(1, c[i].x, c[i].y, 320, 400); slide(1, 320, 400, 320, 100); d = did();
        CHECK(held[i] == 1 && !d.click && !d.scroll && !d.swipe && !d.drag && !d.right, "a finger off control %d onto the menu did something there", i);
        CHECK(i != TC_STICK || d.stick > 0.9f, "the stick does not follow the finger (%.2f)", d.stick);
        DOWN(2, 320, 300); UP(2, 320, 300); d = did();   /* (another finger is its own: a tap beside a held control) */
        CHECK(d.click == 1 && held[i] == 1, "a second finger's tap beside held control %d", i);
        UP(1, 320, 100); d = did();
        CHECK(!d.click && !d.ctl && !d.scroll && d.stick == 0, "lifted over the menu, control %d's finger did something", i);
    }
    /* just beside the stick: the menu's, whole */
    if (touch_live(TC_STICK) && c[TC_STICK].x < 320) {
        DOWN(1, 2, c[TC_STICK].y); d = did();
        CHECK(!d.ctl, "a finger on the menu beside the stick took the stick");
        slide(1, 2, c[TC_STICK].y, c[TC_STICK].x, c[TC_STICK].y - 60); d = did();
        CHECK(!d.ctl && !d.click, "a finger from the menu onto the stick took it");
        UP(1, c[TC_STICK].x, 100); did();
    }
}

int main(void)
{
    static const struct { const char* name; int w, h; float safe[4]; } dev[] = {   /* (the Duo's safe areas: as the iOS 27.3 simulator gives them) */
        { "Duo unfolded", 2853, 2007, { 0, 0, 0, 102 } }, { "Duo unfolded, upright", 2007, 2853, { 0, 0, 0, 102 } },
        { "Duo folded, camera left", 2034, 1398, { 252, 0, 0, 102 } }, { "Duo folded, camera right", 2034, 1398, { 0, 0, 252, 102 } }, { "iPhone 13", 2532, 1170, { 141, 0, 141, 63 } },
        { "20:9 phone", 2400, 1080, { 0 } }, { "16:9 small phone", 1136, 640, { 0 } }, { "square foldable", 2176, 1812, { 0 } }, { "taller than wide", 1080, 1300, { 0 } },
        { "iPad", 2732, 2048, { 0, 0, 0, 40 } }, { "16:10 tablet", 2560, 1600, { 0 } }, { "4:3", 640, 480, { 0 } },
        { "Duo folded, upright", 1398, 2034, { 0, 0, 252, 102 } }, { "iPad, upright", 2048, 2732, { 0, 0, 0, 40 } }, { "16:10 tablet, upright", 1600, 2560, { 0 } }, { "16:9 small phone, upright", 640, 1136, { 0 } },
        { "20:9 phone, upright", 1080, 2400, { 0 } }, { "iPhone 13, upright", 1170, 2532, { 0, 141, 0, 102 } } };
    static const char* const saved[][2] = { { NULL }, { "touch_pos_stick", "0.35 0.55 100 1" }, { "touch_pos_close", "0.50 0.50 200 1" }, { "touch_pos_cross", "0.60 0.95 200 1" } };
    static const int sizes[] = { 50, 80, 100, 130 };
    char t[128];
    avail = 1;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_GAMEPAD)) touch_init();
    for (size_t i = 0; i < SDL_arraysize(dev); i++) for (int s = 0; s < 4; s++) for (size_t p = 0; p < SDL_arraysize(saved); p++) for (int m = 0; m < 2; m++) {
        int md = m ? TM_GMENU : TM_MENU;
        g_touch.size = sizes[s];
        memset(pos_of, 0, sizeof(pos_of));
        if (saved[p][0]) {
            char deck_key[64];
            touch_ini_line(saved[p][0], saved[p][1]);
            snprintf(deck_key, sizeof(deck_key), "touch_deck_%s", saved[p][0] + 10);
            touch_ini_line(deck_key, saved[p][1]);
        }
        shape(dev[i].w, dev[i].h, dev[i].safe);
        if (!m && !saved[p][0]) word_checks(dev[i].w, dev[i].h);
        snprintf(t, sizeof(t), "%s, size %d, layout %d, %s", dev[i].name, sizes[s], (int)p, m ? "the game's menu" : "our menu");
        what = t;
        rtl = p == 1;   /* (BACK at the other end) */
        mode(md);
        if (up) { deck_checks(!p); bag_checks(!p); mode(md); did(); }
        layout_checks(md);
        touch_checks(md);
        if (up && p) continue;   /* (the player's own overlaps) */
        /* a menu comes up under a walking thumb, and goes again */
        mode(TM_PLAY); did();
        {
            TouchCtl c[TC_N];
            touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
            if (!p) top_check(c);
            if (!p) for (int j = 0; j <= TC_FKEY; j++) for (int k = 0; k < j; k++) {   /* (the default layout) */
                if (g_touch.size > 100 && !k && j == TC_L1) continue;   /* (130%: L1 touches the top of the stick's ring by 8 units; there is no room) */
                CHECK(!crosses(&c[j], &c[k]), "play: controls %d and %d overlap", k, j);
            }
            DOWN(1, c[TC_STICK].x, c[TC_STICK].y); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x, c[TC_STICK].y - 60);
            CHECK(held[TC_STICK] == 1 && stick_dy < -0.5f, "play: the stick does not walk (held %d, %.2f, gest %d)", held[TC_STICK], stick_dy, gest.st);
            mode(md); did();
            slide(1, 100, 300, 300, 100);
            CHECK(stick_dx == 0 && stick_dy == 0, "a thumb that walked steers the menu");
            UP(1, 300, 100);
            Did d = did();
            CHECK(!d.click && !d.ctl && !d.scroll && !d.swipe && d.stick == 0, "a thumb that walked went on in the menu");
        }
    }
    /* the app goes to the background under a walking thumb: the stick is let go, also if the finger's end never comes */
    what = "background"; memset(pos_of, 0, sizeof(pos_of)); g_touch.size = 100; shape(2853, 2007, (float[4]){ 0 });
    mode(TM_PLAY); did();
    {
        TouchCtl c[TC_N];
        touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
        DOWN(1, c[TC_STICK].x, c[TC_STICK].y); slide(1, c[TC_STICK].x, c[TC_STICK].y, c[TC_STICK].x, c[TC_STICK].y - 60);
        CHECK(held[TC_STICK] == 1 && stick_dy < -0.5f, "the stick does not walk");
        to_back();
        CHECK(!any_held() && stick_dx == 0 && stick_dy == 0, "the stick stays held");
        DOWN(2, c[TC_CROSS].x, c[TC_CROSS].y);
        CHECK(held[TC_CROSS] == 1, "no touch after it");
        UP(2, c[TC_CROSS].x, c[TC_CROSS].y); UP(1, 0, 0);
        CHECK(!any_held(), "held after it");
    }
    /* a gamepad plays (Auto), or the controls are off: nothing of ours over our menus (the game's keep BACK), and a tap still clicks */
    safe_checks();
    turn_checks();
    aim_checks();
    slow_checks();
    wheel_checks();
    what = "no pad"; memset(pos_of, 0, sizeof(pos_of)); g_touch.size = 100; rtl = 0; shape(2853, 2007, (float[4]){ 0 });
    for (int off = 0; off < 2; off++) for (int m = 0; m < 2; m++) {
        int n = 0;
        real_plays = !off; g_touch.mode = !off;
        mode(m ? TM_GMENU : TM_MENU); did();
        for (int i = 0; i < TC_N; i++) n += touch_live(i) != 0;
        CHECK(n == (m && !off), "%s, menu %d: %d controls", off ? "off" : "gamepad", m, n);
        DOWN(1, 300, 300); UP(1, 300, 300);
        CHECK(did().click == 1, "%s, menu %d: a tap does not click", off ? "off" : "gamepad", m);
    }
    printf("%s: %d failures\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
