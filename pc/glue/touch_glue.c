/* The on-screen pad's game side (touch.h, pc/src/input/touch.c): each game frame, after every task drew (main.c njUserMain
   -> pc_frame_2d), it tells the input side what the game is doing (play, a menu screen, the third-person camera, a
   cutscene, neither) and draws the pad with the game's 2D layer (njDrawPolygon and the game's font, as the new menu), so
   it needs nothing of the renderer. The shoulder buttons, Start, Select
   and R3 are labelled with what they do now (the gamepad bindings, the key type; the modern third-person rows while those
   play); the face buttons carry their symbols. Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaTextureFunction.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_dummy.h"
#include "../src/host/touch.h"
#include "../src/host/tps.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/bindings.h"
#include "../src/host/lang.h"
#include <stdio.h>
#include <string.h>

float pc_hor_scale(void);
int pc_in_game(void);
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
void pc_ui_poly(const float* p, int n, unsigned int col, float z);
void pc_ui_disc(float cx, float cy, float r, unsigned int col, float z);
void pc_ui_rrect(float x0, float y0, float x1, float y1, float r, unsigned int col, float z);
void pc_ui_bar(float x0, float y0, float x1, float y1, float w, unsigned int col, float z);

#define Z 0.6f    /* in front of the game's 2D and the menus' (their icons: 0.45) */
#define ZD 0.002f
static float alpha;
/* the texture state the game's next frame may go on with (the OPTION screen's title draws without setting its texture):
   the font's letters change it, so it is put back after the pad */
extern unsigned int Ps2_current_gindex;
static NJS_TEXLIST* tex_list;
static unsigned int tex_no, tex_g;
static NJS_TEXMEMLIST *tex_mem, *tex_now;
static void tex_restore(void)
{
    if (Ps2_now_tex != tex_now && tex_now && tex_now->texinfo.texsurface.pSurface) Ps2TexLoad(tex_now);   /* (released since:
        the first frame back from PAUSE; Ps2TexLoad would only print its error) */
    Ps2_current_texlist = tex_list; Ps2_current_texno = tex_no; Ps2_current_texmemlist = tex_mem; Ps2_current_gindex = tex_g;
}

static unsigned col(float a, unsigned rgb) { return (unsigned)(a * alpha * 255.0f) << 24 | (rgb & 0xFFFFFF); }

/* what the game does, for the input side: the pad in play and on screens with mouse support, else a tap confirms
   (in a cutscene also skips) */
static int game_mode(void)
{
    int play;
    if (!sys) return TM_HIDDEN;
    if (sys->cb_flg & 0x4) return TM_CUT;
    if (g_menu_mouse.active && !g_menu_mouse.play) return TM_MENU;
    /* play: the game running, no event, door or pause (hits and grabs too, where the stick and buttons break free) */
    play = g_menu_mouse.play || (pc_in_game() && (sys->sp_flg & 0x40) && !(sys->ss_flg & 0x400000) && !(sys->cb_flg & 0x5) &&
                                 !(sys->ts_flg & 0x80) && !sys->mn_md0);
    if (!play) return TM_HIDDEN;
    return g_tps.on && g_tps.cam_active ? TM_LOOK : TM_PLAY;
}

/* what a gamepad input (binding code) does now: the first row bound to it that does something, cut to its first action
   (the modern third-person rows first while they play: they take their buttons over) */
static const char* action(int code, char* buf, int n)
{
    const char* none = tr("Not used");
    char* cut;
    if (pc_in_game())
        for (int pass = !g_tps.pad_play; pass < 2; pass++)
            for (int r = pass ? 0 : B_TPS_FWD; r < (pass ? B_TPS_FWD : B_TPS_TOGGLE); r++)
                for (int k = 0; k < BIND_SLOTS; k++)
                    if (bind_row_shown(r, BIND_PAD) && bind_get(r, BIND_PAD, k) == code && strncmp(bind_row_label(r, buf, n), none, strlen(none))) {
                        if ((cut = strstr(buf, " / "))) *cut = 0;
                        if ((cut = strstr(buf, " ("))) *cut = 0;
                        return buf;
                    }
    buf[0] = 0;
    return buf;
}

static void text_c(float cx, float y, const char* s, float sc, unsigned argb) { pc_ui_text(cx - pc_ui_text_w(s, sc) / 2, y, s, sc, argb); }

static void face(int i, float x, float y, float r, int down)
{
    static const unsigned sym[4] = { 0x8DB2F0, 0xF07A78, 0xE89CD0, 0x5CD0A8 };   /* cross, circle, square, triangle (the menus' icons) */
    unsigned c = col(1, sym[i - TC_CROSS]), hole = col(1, down ? 0x5A5A5A : 0x202020);
    float k = r * 0.45f;
    pc_ui_disc(x, y, r, col(0.9f, 0xC8C8C8), Z);
    pc_ui_disc(x, y, r - 1.5f, col(down ? 0.8f : 0.55f, down ? 0x5A5A5A : 0x202020), Z + ZD);
    switch (i) {
    case TC_CROSS: pc_ui_bar(x - k, y - k, x + k, y + k, r * 0.2f, c, Z + 2 * ZD); pc_ui_bar(x - k, y + k, x + k, y - k, r * 0.2f, c, Z + 2 * ZD); break;
    case TC_CIRCLE: pc_ui_disc(x, y, r * 0.55f, c, Z + 2 * ZD); pc_ui_disc(x, y, r * 0.36f, hole, Z + 3 * ZD); break;
    case TC_SQUARE: pc_ui_rrect(x - k, y - k, x + k, y + k, 0, c, Z + 2 * ZD); pc_ui_rrect(x - k * 0.6f, y - k * 0.6f, x + k * 0.6f, y + k * 0.6f, 0, hole, Z + 3 * ZD); break;
    default: {
        float o[6] = { x, y - r * 0.6f, x + r * 0.58f, y + r * 0.4f, x - r * 0.58f, y + r * 0.4f }, in[6];
        for (int j = 0; j < 6; j++) in[j] = (j & 1 ? y + r * 0.067f : x) + (o[j] - (j & 1 ? y + r * 0.067f : x)) * 0.45f;
        pc_ui_poly(o, 3, c, Z + 2 * ZD);
        pc_ui_poly(in, 3, hole, Z + 3 * ZD);
    }
    }
}

static void pill(const TouchCtl* c, const char* name, const char* act, int act_above, int down, float s, int left)
{
    float x0 = c->x - c->w / 2, y0 = c->y - c->h / 2, x1 = c->x + c->w / 2, y1 = c->y + c->h / 2;
    pc_ui_rrect(x0, y0, x1, y1, c->h / 2, col(0.9f, 0xC8C8C8), Z);
    pc_ui_rrect(x0 + 1.5f, y0 + 1.5f, x1 - 1.5f, y1 - 1.5f, c->h / 2 - 1.5f, col(down ? 0.8f : 0.55f, down ? 0x5A5A5A : 0x202020), Z + ZD);
    if (left) pc_ui_text(x0 + 12 * s, c->y - 8 * s, name, 0.5f * s, col(1, 0xFFFFFF));
    else text_c(c->x, c->y - 8 * s, name, 0.55f * s, col(1, 0xFFFFFF));
    if (act && act[0]) text_c(c->x, act_above ? y0 - 15 * s : y1 + 3 * s, act, 0.4f * s, col(1, 0xFFFFFF));
}

void pc_frame_2d(void)
{
    static const int code[TC_N] = { [TC_L1] = 1 + 9 /* leftshoulder */, [TC_R1] = 1 + 10, [TC_L2] = BIND_AXIS + 4 * 2, [TC_R2] = BIND_AXIS + 5 * 2,
                                    [TC_R3] = 1 + 8 /* rightstick */, [TC_START] = 1 + 6, [TC_SELECT] = 1 + 4 /* back */ };
    static const char* const names[TC_N] = { [TC_L1] = "L1", [TC_R1] = "R1", [TC_L2] = "L2", [TC_R2] = "R2", [TC_R3] = "R3",
                                             [TC_START] = "START", [TC_SELECT] = "SELECT" };
    TouchCtl c[TC_N];
    int mode, ok = pc_keytype_mask(11), skip = pc_keytype_mask(16);
    float l, r, s = g_touch.size / 100.0f, dx, dy;
    char buf[96];
    if (!touch_available()) return;
    touch_set_mode(game_mode(), ok < 0 ? 0x4000 | 0x8 /* Cross, Start */ : (unsigned)ok, skip < 0 ? 0 : (unsigned)skip);
    if (!touch_visible(&mode)) return;
    alpha = g_touch.opacity / 100.0f;
    tex_list = Ps2_current_texlist; tex_no = Ps2_current_texno; tex_mem = Ps2_current_texmemlist; tex_now = Ps2_now_tex; tex_g = Ps2_current_gindex;
    l = 320.0f - 320.0f * pc_hor_scale();
    r = 320.0f + 320.0f * pc_hor_scale();
    touch_layout(c, l, r);
    for (int i = 0; i < TC_LOOK; i++) {
        int down = touch_state(i, &dx, &dy);
        if (!touch_live(i)) continue;
        switch (i) {
        case TC_STICK: {
            float bx = c[i].x, by = c[i].y, rad = c[i].w, idle = !down && !g_touch.stick && mode != TM_MENU;
            touch_stick_base(&bx, &by);
            if (!down) bx = c[i].x, by = c[i].y;
            pc_ui_disc(bx, by, rad, col(idle ? 0.35f : 0.7f, 0xC8C8C8), Z);
            pc_ui_disc(bx, by, rad - 1.5f, col(idle ? 0.2f : 0.35f, 0x202020), Z + ZD);
            pc_ui_disc(bx + dx * rad * 0.8f, by + dy * rad * 0.8f, rad * 0.45f, col(0.9f, 0xC8C8C8), Z + 2 * ZD);
            pc_ui_disc(bx + dx * rad * 0.8f, by + dy * rad * 0.8f, rad * 0.45f - 1.5f, col(down ? 0.85f : 0.6f, down ? 0x6A6A6A : 0x383838), Z + 3 * ZD);
            break;
        }
        case TC_CROSS: case TC_CIRCLE: case TC_SQUARE: case TC_TRIANGLE:
            face(i, c[i].x, c[i].y, c[i].w, down);
            break;
        case TC_R3:
            pc_ui_disc(c[i].x, c[i].y, c[i].w, col(0.9f, 0xC8C8C8), Z);
            pc_ui_disc(c[i].x, c[i].y, c[i].w - 1.5f, col(down ? 0.8f : 0.55f, down ? 0x5A5A5A : 0x202020), Z + ZD);
            text_c(c[i].x, c[i].y - 8 * s, "R3", 0.5f * s, col(1, 0xFFFFFF));
            text_c(c[i].x, c[i].y - c[i].w - 15 * s, action(code[i], buf, sizeof(buf)), 0.4f * s, col(1, 0xFFFFFF));
            break;
        case TC_FKEY:
            pc_ui_disc(c[i].x, c[i].y, c[i].w, col(0.9f, 0xC8C8C8), Z);
            pc_ui_disc(c[i].x, c[i].y, c[i].w - 1.5f, col(down || touch_fmenu() ? 0.8f : 0.55f, down || touch_fmenu() ? 0x5A5A5A : 0x202020), Z + ZD);
            text_c(c[i].x, c[i].y - 8 * s, "F", 0.55f * s, col(1, 0xFFFFFF));
            break;
        case TC_F1: case TC_F2: case TC_F3: {
            int row = B_SETTINGS + i - TC_F1;
            char key[32], name[64];
            snprintf(buf, sizeof(buf), "%s  %s", bind_code_name(BIND_KB, bind_get(row, BIND_KB, 0), key, sizeof(key)), bind_row_label(row, name, sizeof(name)));
            pill(&c[i], buf, NULL, 0, down, s, 1);
            break;
        }
        default:
            pill(&c[i], names[i], action(code[i], buf, sizeof(buf)), i == TC_L2 || i == TC_R2, down, s, 0);
        }
    }
    tex_restore();
}
