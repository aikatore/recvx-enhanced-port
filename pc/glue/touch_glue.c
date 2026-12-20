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
#include <stdlib.h>

float pc_hor_scale(void);
int pc_in_game(void);
int pc_game_menu(void);   /* menu_glue.c */
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
void pc_ui_poly(const float* p, int n, unsigned int col, float z);
void pc_ui_disc(float cx, float cy, float r, unsigned int col, float z);
void pc_ui_rrect(float x0, float y0, float x1, float y1, float r, unsigned int col, float z);
void pc_ui_bar(float x0, float y0, float x1, float y1, float w, unsigned int col, float z);

#define Z (0.6f + zb)   /* in front of the game's 2D and the menus' (their icons: 0.45); the editor's buttons over the controls */
#define ZD 0.002f
static float alpha, zb;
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

/* a screen the game reads with the d-pad (its other modes: hidden or a cutscene, where a tap only confirms; the dial: play,
   where a tap on the floating stick has no direction): a terminal's keyboard (sp_evt.c bhControlComEvtKeyboard: the
   passwords VERONICA, NTC0394, 1971), the dial (effsub1b.c bhEff133, 7/05), the crane (bhEff134, 4/02), the monitor
   camera (bhEff137, 3/14), the tanks (bhEff138, 8/00), the Battle Game's character and view select (RM_5500's script,
   while it takes the d-pad: sp_flg 0x4000000) and the game over's Retry? Yes / No (gameover.c bhMainGameOver, its task
   running) */
static int dpad_screen(void)
{
    if ((sys->cb_flg & 0x400000) && (sys->com_flg & 0x10)) return 1;
    if (sys->st_flg & 0x40000000) return 1;
    if ((sys->tk_flg & 0x4000) && !(sys->ts_flg & 0x4000) && sys->gov_md0 == 2 && sys->gov_md1 == 2) return 1;
    if (sys->stg_no == 5 && sys->rom_no == 50 && (sys->sp_flg & 0x4000000)) return 1;
    for (int i = 0; i < 512; i++)
        if ((eff[i].flg & 0x1) && eff[i].mode1 && (eff[i].id == 134 || eff[i].id == 137 || eff[i].id == 138)) return 1;
    return 0;
}

/* a document read page by page (fileview.c FileViewMain, fvwork.mode_00 2 from FileViewInit, with the status screen's
   0x800): a file picked up, one opened on the inventory's FILE screen, an item read with CHECK (85). The game turns the
   page with the d-pad's left / right (FileScrollSet: pad_on 0x4 / 0x8) and leaves with confirm or cancel; in the menus'
   compact set only a drag on the stick turned it (a tap there is a click, which the reader ignores) */
extern S_WORK swork;    /* sub1.c */
extern FV_WORK fvwork;  /* fileview.c */
static int file_reading(void)
{
    static int sim = -1, page = -1;
    int on = pc_game_menu() && (swork.statusflg & 0x800) && fvwork.mode_00 == 2;
    if (sim < 0) sim = getenv("RECVX_TOUCH_SIM") && atoi(getenv("RECVX_TOUCH_SIM"));
    if (sim && on && fvwork.page != page) printf("touch: document page %d\n", fvwork.page);   /* (touch_doc_check.sh) */
    page = on ? fvwork.page : -1;
    return on;
}

/* a room script waiting for a button (event.c bhPadCheck, script op 0x5d: "While PadCheck"): its close-up views wait for
   cancel (1/05's switch panel, 1/09's office, 3/13, 9/18) or a direction (2/04, 0/15, 1/09, 8/00 ...) to go back. A tap
   in an event only confirms, so there it was a dead end. The bits it asked for this game frame and the last (the op runs
   each frame its event loops; pad_check wraps the table's entry, installed with the touch controls only) */
extern unsigned int (*bhScenarioJmpT[256])();
extern unsigned char* bhScePtr;
unsigned int bhPadCheck();
static unsigned int (*pad_check_orig)(), pad_check_hooked;
static unsigned asked, asked_last;
static unsigned int pad_check(void)
{
    if (bhScePtr[2] <= 2 && bhScePtr[1] < 32) asked |= 1u << bhScePtr[1];   /* (modes 0-2: that bit pressed / held; 3-6 any
                                                                               button or confirm, which a tap gives) */
    return pad_check_orig();
}
static int script_waits(void)
{
    unsigned w = asked | asked_last;
    asked_last = asked; asked = 0;
    return (w & ~0xB00u) != 0;   /* (0xB00: the key type's confirm, a tap's) */
}

/* what the game does, for the input side: the pad in play and on screens with mouse support, else a tap confirms
   (in a cutscene also skips) */
static int game_mode(void)
{
    int play, wait;
    if (!sys) return TM_HIDDEN;
    wait = script_waits() && pc_in_game();
    if (pc_in_game() && (dpad_screen() || file_reading())) return TM_DPAD;
    if (pc_game_menu()) return TM_GMENU;   /* the inventory, the item box, the files, the map, a message's choices (also in
                                              an event's cinema, where a tap only confirmed the highlighted choice) */
    if (sys->cb_flg & 0x4) return wait ? TM_DPAD : TM_CUT;
    if (g_menu_mouse.active && !g_menu_mouse.play) return TM_MENU;
    /* play: the game running, no event, door or pause (hits and grabs too, where the stick and buttons break free) */
    play = g_menu_mouse.play || (pc_in_game() && (sys->sp_flg & 0x40) && !(sys->ss_flg & 0x400000) && !(sys->cb_flg & 0x5) &&
                                 !(sys->ts_flg & 0x80) && !sys->mn_md0);
    if (!play) return wait ? TM_DPAD : TM_HIDDEN;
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
    else {   /* (a long word made smaller to fit) */
        float sc = 0.55f * s, tw = pc_ui_text_w(name, sc);
        if (tw > c->w - 10 * s) sc *= (c->w - 10 * s) / tw;
        text_c(c->x, c->y - 8 * s, name, sc, col(1, 0xFFFFFF));
    }
    if (act && act[0]) text_c(c->x, act_above ? y0 - 15 * s : y1 + 3 * s, act, 0.4f * s, col(1, 0xFFFFFF));
}

/* control i at c (held: down, the stick's knob dx, dy); acts: the words under the buttons */
static void draw_ctl(int i, const TouchCtl* c, int down, float dx, float dy, int mode, float s, int acts)
{
    static const int code[TC_N] = { [TC_L1] = 1 + 9 /* leftshoulder */, [TC_R1] = 1 + 10, [TC_L2] = BIND_AXIS + 4 * 2, [TC_R2] = BIND_AXIS + 5 * 2,
                                    [TC_R3] = 1 + 8 /* rightstick */, [TC_START] = 1 + 6, [TC_SELECT] = 1 + 4 /* back */ };
    static const char* const names[TC_N] = { [TC_L1] = "L1", [TC_R1] = "R1", [TC_L2] = "L2", [TC_R2] = "R2", [TC_R3] = "R3",
                                             [TC_START] = "START", [TC_SELECT] = "SELECT" };
    char buf[96];
    float ts = s * touch_scale(i) / 100.0f;   /* the label's scale: the player's size of this control */
    switch (i) {
    case TC_STICK: {
        float bx = c->x, by = c->y, rad = c->w, idle = !down && !g_touch.stick && mode != TM_MENU && mode != TM_GMENU;
        if (mode == TM_DPAD) {   /* the d-pad: four arrows, the held ones lit */
            static const float ax[4] = { 0, 1, 0, -1 }, ay[4] = { -1, 0, 1, 0 };
            unsigned held = touch_dpad();
            pc_ui_disc(bx, by, rad, col(0.7f, 0xC8C8C8), Z);
            pc_ui_disc(bx, by, rad - 1.5f, col(0.35f, 0x202020), Z + ZD);
            for (int k = 0; k < 4; k++) {   /* a triangle pointing out, its tip at 0.85 of the radius */
                float tx = bx + ax[k] * rad * 0.85f, ty = by + ay[k] * rad * 0.85f, mx = bx + ax[k] * rad * 0.45f, my = by + ay[k] * rad * 0.45f;
                float p[6] = { tx, ty, mx - ay[k] * rad * 0.3f, my + ax[k] * rad * 0.3f, mx + ay[k] * rad * 0.3f, my - ax[k] * rad * 0.3f };
                pc_ui_poly(p, 3, col(held >> k & 1 ? 1.0f : 0.6f, held >> k & 1 ? 0xFFFFFF : 0xC8C8C8), Z + 2 * ZD);
            }
            break;
        }
        touch_stick_base(&bx, &by);
        if (!down) bx = c->x, by = c->y;
        pc_ui_disc(bx, by, rad, col(idle ? 0.35f : 0.7f, 0xC8C8C8), Z);
        pc_ui_disc(bx, by, rad - 1.5f, col(idle ? 0.2f : 0.35f, 0x202020), Z + ZD);
        pc_ui_disc(bx + dx * rad * 0.8f, by + dy * rad * 0.8f, rad * 0.45f, col(0.9f, 0xC8C8C8), Z + 2 * ZD);
        pc_ui_disc(bx + dx * rad * 0.8f, by + dy * rad * 0.8f, rad * 0.45f - 1.5f, col(down ? 0.85f : 0.6f, down ? 0x6A6A6A : 0x383838), Z + 3 * ZD);
        break;
    }
    case TC_CROSS: case TC_CIRCLE: case TC_SQUARE: case TC_TRIANGLE:
        face(i, c->x, c->y, c->w, down);
        break;
    case TC_R3:
        pc_ui_disc(c->x, c->y, c->w, col(0.9f, 0xC8C8C8), Z);
        pc_ui_disc(c->x, c->y, c->w - 1.5f, col(down ? 0.8f : 0.55f, down ? 0x5A5A5A : 0x202020), Z + ZD);
        text_c(c->x, c->y - 8 * ts, "R3", 0.5f * ts, col(1, 0xFFFFFF));
        if (acts) text_c(c->x, c->y - c->w - 15 * s, action(code[i], buf, sizeof(buf)), 0.4f * s, col(1, 0xFFFFFF));
        break;
    case TC_FKEY:
        pc_ui_disc(c->x, c->y, c->w, col(0.9f, 0xC8C8C8), Z);
        pc_ui_disc(c->x, c->y, c->w - 1.5f, col(down || touch_fmenu() ? 0.8f : 0.55f, down || touch_fmenu() ? 0x5A5A5A : 0x202020), Z + ZD);
        text_c(c->x, c->y - 8 * ts, "F", 0.55f * ts, col(1, 0xFFFFFF));
        break;
    case TC_F1: case TC_F2: case TC_F3: {
        int row = B_SETTINGS + i - TC_F1;
        char key[32], name[64];
        snprintf(buf, sizeof(buf), "%s  %s", bind_code_name(BIND_KB, bind_get(row, BIND_KB, 0), key, sizeof(key)), bind_row_label(row, name, sizeof(name)));
        pill(c, buf, NULL, 0, down, s, 1);
        break;
    }
    case TC_FEDIT:
        pill(c, tr("Edit Touch Layout"), NULL, 0, down, s, 1);
        break;
    case TC_CLOSE:
        pill(c, tr("CLOSE"), NULL, 0, down, ts, 0);
        break;
    default:
        pill(c, names[i], acts ? action(code[i], buf, sizeof(buf)) : NULL, i == TC_L2 || i == TC_R2, down, ts, 0);
    }
}

/* the layout editor (touch.h): every control as placed, the hidden ones faint, the selected one outlined; its buttons */
static void draw_editor(const TouchCtl* c, float l, float r, float s)
{
    static const char* const bn[TE_N] = { "-", "+", "HIDE", "RESET", "DONE" };
    TouchCtl b[TE_N];
    int sel = touch_edit_sel();
    float ty;
    char buf[TR_TEXT_MAX];
    pc_ui_rrect(l, 0, r, 480, 0, 0x90000000, Z - 0.05f);
    for (int i = 0; i < TC_EDIT_N; i++) {
        alpha = touch_hidden(i) ? 0.3f : 0.95f;
        if (i == sel) {   /* the outline */
            if (c[i].h) {
                pc_ui_rrect(c[i].x - c[i].w / 2 - 4, c[i].y - c[i].h / 2 - 4, c[i].x + c[i].w / 2 + 4, c[i].y + c[i].h / 2 + 4, c[i].h / 2 + 4, 0xFFFFD040, Z - 2 * ZD);
                pc_ui_rrect(c[i].x - c[i].w / 2, c[i].y - c[i].h / 2, c[i].x + c[i].w / 2, c[i].y + c[i].h / 2, c[i].h / 2, 0xFF000000, Z - ZD);
            } else {
                pc_ui_disc(c[i].x, c[i].y, c[i].w + 4, 0xFFFFD040, Z - 2 * ZD);
                pc_ui_disc(c[i].x, c[i].y, c[i].w, 0xFF000000, Z - ZD);   /* (a ring: a faint hidden one does not turn yellow) */
            }
        }
        draw_ctl(i, &c[i], 0, 0, 0, TM_MENU, s, 0);
    }
    alpha = 1;
    zb = 0.02f;
    touch_edit_ui(b);
    for (int i = 0; i < TE_N; i++) pill(&b[i], i < TE_HIDE ? bn[i] : tr(i == TE_HIDE && touch_hidden(sel) ? "SHOW" : bn[i]), NULL, 0, i < TE_RESET && sel < 0, 1, 0);
    ty = b[0].y > 160 ? b[0].y - 62 : b[0].y + 26;   /* the words above the buttons (below them near the top) */
    text_c((l + r) / 2, ty, tr("EDIT TOUCH LAYOUT"), 0.6f, 0xFFFFD040);
    if (sel >= 0) tr_snprintf(buf, sizeof(buf), tr("Size %d%%. Drag to move, pinch to resize."), touch_scale(sel));
    else snprintf(buf, sizeof(buf), "%s", tr("Tap a control to choose it."));
    text_c((l + r) / 2, ty + 18, buf, 0.45f, 0xFFFFFFFF);
    zb = 0;
}

void pc_frame_2d(void)
{
    TouchCtl c[TC_N];
    int mode, ok = pc_keytype_mask(11), skip = pc_keytype_mask(16), cancel = pc_keytype_mask(12);
    float l, r, s = g_touch.size / 100.0f, dx, dy;
    if (!touch_available()) return;
    if (!pad_check_hooked++ && bhScenarioJmpT[0x5d] == bhPadCheck) pad_check_orig = bhScenarioJmpT[0x5d], bhScenarioJmpT[0x5d] = pad_check;
    touch_set_mode(game_mode(), ok < 0 ? 0x4000 | 0x8 /* Cross, Start */ : (unsigned)ok, skip < 0 ? 0 : (unsigned)skip, cancel < 0 ? 0x2000 /* Circle */ : (unsigned)cancel,
                   pc_in_game() && g_tps.pad_play);
    if (!touch_visible(&mode)) return;
    alpha = g_touch.opacity / 100.0f;
    tex_list = Ps2_current_texlist; tex_no = Ps2_current_texno; tex_mem = Ps2_current_texmemlist; tex_now = Ps2_now_tex; tex_g = Ps2_current_gindex;
    l = 320.0f - 320.0f * pc_hor_scale();
    r = 320.0f + 320.0f * pc_hor_scale();
    touch_layout(c, l, r);
    if (touch_editing()) draw_editor(c, l, r, s);
    else
        for (int i = 0; i < TC_LOOK; i++) {
            int down = touch_state(i, &dx, &dy);
            if (touch_live(i)) draw_ctl(i, &c[i], down, dx, dy, mode, s, 1);
        }
    tex_restore();
}
