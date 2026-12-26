/* The touch controls over the menus (src/input/touch.c, the real file, fed SDL's finger events): on every screen shape we
   know of (iPhone Duo folded and unfolded, iPhone 13, 20:9 and 16:9 phones, a square foldable, an iPad, a 16:10 tablet), at
   Size 50 / 100 / 130 and with layouts the player saved,
   - no control that shows lies over a screen that takes taps, over another control or off the screen, and BACK is there;
   - a touch does one thing: every point of the menu is a click when lifted there, a scroll when moved up or down (no
     click, no control), a knob or a swipe when moved sideways; a finger on a control never reaches the menu, wherever it
     slides; a second finger adds nothing; a menu that comes up under a held control gets nothing of that finger. */
#include <SDL3/SDL.h>
static int win_w = 640, win_h = 480;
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
    float a = (float)win_w / win_h, k = a >= 4 / 3.0f ? win_h / 480.0f : win_w / 640.0f;   /* (narrower than 4:3: bars above and below) */
    *x = 320 + (px - win_w / 2.0f) / k; *y = 240 + (py - win_h / 2.0f) / k;
}
static void to_win(float x, float y, float* px, float* py)
{
    float a = (float)win_w / win_h, k = a >= 4 / 3.0f ? win_h / 480.0f : win_w / 640.0f;
    *px = ((x - 320) * k + win_w / 2.0f) / win_w; *py = ((y - 240) * k + win_h / 2.0f) / win_h;
}
void pad_devices_changed(void) {}
int pad_game_input_enabled(void) { return 1; }
int pc_movie_on(void) { return 0; }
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
static void to_back(void) { SDL_Event e; SDL_zero(e); e.type = SDL_EVENT_WILL_ENTER_BACKGROUND; touch_event(&e); }
static void mode(int m) { touch_set_mode(m, 0x4000, 0, 0x2000, 0, 1); mode_change(); }

static void box(const TouchCtl* c, float* x0, float* y0, float* x1, float* y1)
{
    float hw = c->h ? c->w / 2 : c->w, hh = c->h ? c->h / 2 : c->w;
    *x0 = c->x - hw; *x1 = c->x + hw; *y0 = c->y - hh; *y1 = c->y + hh;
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
        CHECK(!(x1 > 0 && x0 < 640 && y1 > TOUCH_MENU_TOP + 0.01f), "control %d (%.0f..%.0f, %.0f..%.0f) lies over the menu", i, x0, x1, y0, y1);
        CHECK(x0 >= l - 9 && x1 <= r + 9 && y0 >= -1 && y1 <= 481, "control %d (%.0f..%.0f, %.0f..%.0f) is off the screen %.0f..%.0f", i, x0, x1, y0, y1, l, r);
        for (int k = 0; k < i; k++) if (touch_live(k)) {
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
        { "iPad", 2732, 2048, { 0, 0, 0, 40 } }, { "16:10 tablet", 2560, 1600, { 0 } }, { "4:3", 640, 480, { 0 } } };
    static const char* const saved[][2] = { { NULL }, { "touch_pos_stick", "0.35 0.55 100 1" }, { "touch_pos_close", "0.50 0.50 200 1" }, { "touch_pos_cross", "0.60 0.95 200 1" } };
    static const int sizes[] = { 50, 80, 100, 130 };
    char t[128];
    avail = 1;
    for (size_t i = 0; i < SDL_arraysize(dev); i++) for (int s = 0; s < 4; s++) for (size_t p = 0; p < SDL_arraysize(saved); p++) for (int m = 0; m < 2; m++) {
        int md = m ? TM_GMENU : TM_MENU;
        win_w = dev[i].w; win_h = dev[i].h;
        g_touch.size = sizes[s];
        memset(pos, 0, sizeof(pos));
        if (saved[p][0]) touch_ini_line(saved[p][0], saved[p][1]);
        safe_set(dev[i].safe[0], dev[i].safe[1], win_w - dev[i].safe[2], win_h - dev[i].safe[3]);
        snprintf(t, sizeof(t), "%s, size %d, layout %d, %s", dev[i].name, sizes[s], (int)p, m ? "the game's menu" : "our menu");
        what = t;
        rtl = p == 1;   /* (BACK at the other end) */
        mode(md);
        layout_checks(md);
        touch_checks(md);
        /* a menu comes up under a walking thumb, and goes again */
        mode(TM_PLAY); did();
        {
            TouchCtl c[TC_N];
            touch_layout_for(c, edge_l(), edge_r(), TM_PLAY);
            if (!p) top_check(c);
            if (!p) for (int j = 0; j <= TC_FKEY; j++) for (int k = 0; k < j; k++) {   /* (the default layout) */
                if (g_touch.size > 100 && !k && j == TC_L1) continue;   /* (130%: L1 touches the top of the stick's ring by 8 units; there is no room) */
                float x0, y0, x1, y1, a0, b0, a1, b1;
                box(&c[j], &x0, &y0, &x1, &y1); box(&c[k], &a0, &b0, &a1, &b1);
                CHECK(!(x1 > a0 + 0.1f && x0 < a1 - 0.1f && y1 > b0 + 0.1f && y0 < b1 - 0.1f) ||
                      (!c[j].h && !c[k].h && hypotf(c[j].x - c[k].x, c[j].y - c[k].y) >= c[j].w + c[k].w), "play: controls %d and %d overlap", k, j);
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
    what = "background"; memset(pos, 0, sizeof(pos)); g_touch.size = 100; win_w = 2853; win_h = 2007; safe_set(0, 0, win_w, win_h);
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
    what = "no pad"; memset(pos, 0, sizeof(pos)); g_touch.size = 100; rtl = 0; win_w = 2853; win_h = 2007; safe_set(0, 0, win_w, win_h);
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
