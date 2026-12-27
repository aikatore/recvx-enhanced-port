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
#include "../src/host/cheat.h"
#include "../src/host/hub.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

float pc_hor_scale(void);
int pc_in_game(void);
int pc_game_menu(void);   /* menu_glue.c */
int pc_title_root(void);   /* lobby_glue.c */
extern int pc_options_buttons;   /* options_glue.c */
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
void pc_ui_poly(const float* p, int n, unsigned int col, float z);
void pc_ui_disc(float cx, float cy, float r, unsigned int col, float z);
void pc_ui_rrect(float x0, float y0, float x1, float y1, float r, unsigned int col, float z);
void pc_ui_bar(float x0, float y0, float x1, float y1, float w, unsigned int col, float z);
void pc_ui_band(const float* o, const float* in, int n, unsigned int col, float z);
void pc_ui_ring(float cx, float cy, float r, float w, unsigned int col, float z);
void pc_ui_rring(float x0, float y0, float x1, float y1, float r, float w, unsigned int col, float z);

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
    if (!pc_in_game() && g_menu_mouse.active) return TM_MENU;   /* (the title: Load Game leaves the sub-screen flags pc_game_menu reads) */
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
static const int act_code[TC_N] = { [TC_CROSS] = 1 + 0, [TC_CIRCLE] = 1 + 1, [TC_SQUARE] = 1 + 2, [TC_TRIANGLE] = 1 + 3, [TC_L1] = 1 + 9 /* leftshoulder */, [TC_R1] = 1 + 10, [TC_L2] = BIND_AXIS + 4 * 2, [TC_R2] = BIND_AXIS + 5 * 2,
                                    [TC_R3] = 1 + 8 /* rightstick */, [TC_START] = 1 + 6, [TC_SELECT] = 1 + 4 /* back */ };
int pc_weapon_shortcuts_on(void);   /* host.c */
static const char* action(int code, char* buf, int n)
{
    const char* none = tr("Not used");
    char* cut;
    if (pc_in_game() && pc_weapon_shortcuts_on() && (bind_get(B_WPN_HOLD, BIND_PAD, 0) == code || bind_get(B_WPN_HOLD, BIND_PAD, 1) == code)) {
        snprintf(buf, n, "%s", tr("Weapon Shortcuts"));
        return buf;
    }   /* (before Center Camera, R3's in third person: the wheel takes the button) */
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

/* the word at a control, "" none (also overlay.cpp deck_draw, main thread; it only reads). The one that opens the inventory always says so, a
   face button too: over the shoulder that is TRIANGLE, and START opens the PAUSE menu (its row is "Options"). The other face buttons have
   no word */
int pc_new_menu_on(void);    /* pause_glue.c */
const char* pc_touch_action(int ctl, char* buf, int n)
{
    int code = act_code[ctl];
    buf[0] = 0;
    if (!code) return buf;
    if (pc_in_game() && bind_pad_inventory(code) && !(pc_weapon_shortcuts_on() && (bind_get(B_WPN_HOLD, BIND_PAD, 0) == code || bind_get(B_WPN_HOLD, BIND_PAD, 1) == code)))
        snprintf(buf, n, "%s", tr("Inventory"));
    else if (ctl < TC_CROSS || ctl > TC_TRIANGLE) action(code, buf, n);
    if (ctl == TC_START && pc_new_menu_on() && !strcmp(buf, tr("Options"))) snprintf(buf, n, "%s", tr("PAUSE"));
    return buf;
}

/* ---- "Aim" Toggle (touch.h): the aim button a tap left on is a held one to the game. Where the player cannot go on aiming it is let go
   for good, so nobody comes out of a door, a scene, a menu or a grab with the weapon up by surprise (a held button does that in the
   original): no play, an enemy's grab or a death (mode0 4, 5, 3), nothing in the hand that aims (flg 0x20000: not the lighter).
   It stays through a plain hit (mode0 2: the weapon comes up again after it, as with a held button), a reload, a change of target and a change
   of weapon (mn_md0 3: its file loads). The quick knife's button is one of them: knife_glue.c draws the knife as for a held one and gives
   the weapon before back once it is let go. From an aimed gun it goes straight to the knife, and with the next tap back to the aimed gun */
int pc_trade_screen(void);   /* trade_glue.c */
int pc_quick_knife_on(void); /* host.c */
int knife_in_bag(void);      /* knife_glue.c */
int knife_drawn(void);
/* a message or prompt shows and the player waits: a tap switches neither on (the character could not follow yet) */
static int halted(void) { return (sys->st_flg & 0x200) || !(sys->sp_flg & 0x40); }
static unsigned wheel_pages;   /* the controls that turn the weapon wheel's page now */
static void aim_state(int mode)
{
    int load = plp && plp->mode0 == 1 && (*(int*)&sys->mn_mode0 == 3 || sys->mn_md0 == 3);
    int play = plp == &ply && pc_in_game() && !pc_hub_on() && !pc_trade_screen() && plp->hp > 0;
    int keep = play && (load || ((mode == TM_PLAY || mode == TM_LOOK) && (plp->mode0 == 1 || plp->mode0 == 2) && (plp->flg & 0x20000)));
    /* the quick knife: also from empty hands or the lighter, as long as there is one in the bag */
    int kn = play && (load || ((mode == TM_PLAY || mode == TM_LOOK) && (plp->mode0 == 1 || plp->mode0 == 2))) && pc_quick_knife_on() && knife_in_bag();
    unsigned c = 0, k = 0;
    for (int i = TC_CROSS; kn && g_cheat.noclip != 2 && i <= TC_SELECT; i++) if (bind_pad_knife(act_code[i])) k |= 1u << i;
    if (k >> touch_aim_on() & 1) keep = 1;
    for (int i = TC_CROSS; keep && g_cheat.noclip != 2 && i <= TC_SELECT; i++) if (bind_pad_aims(act_code[i])) c |= 1u << i;
    c |= k;
    if (!keep) touch_aim_off(!play ? "not in play" : plp->mode0 != 1 && plp->mode0 != 2 ? "grabbed or dead" : !(plp->flg & 0x20000) ? "no weapon" : "no control");
    else if (!load && !(c >> touch_aim_on() & 1)) touch_aim_off("it aims no more");
    touch_aim_set(!touch_aim_on() && halted() ? 0 : c & ~wheel_pages, k);   /* (the weapon wheel is up: that button turns its page) */
}

/* the weapon wheel left open by a tap (touch.h): its button is a held one to weapon_glue.c. It closes for good where the aim ends, and
   when it cannot come up within two seconds (climbing, the quick knife, a trade: nobody finds it open later by surprise) */
static void wheel_state(int mode)
{
    static int wait;
    int load = plp && plp->mode0 == 1 && (*(int*)&sys->mn_mode0 == 3 || sys->mn_md0 == 3);
    int keep = plp == &ply && pc_in_game() && !pc_hub_on() && !pc_trade_screen() && plp->hp > 0 && g_cheat.noclip != 2 && pc_weapon_shortcuts_on() &&
               (load || ((mode == TM_PLAY || mode == TM_LOOK) && (plp->mode0 == 1 || plp->mode0 == 2)));
    unsigned c = 0;
    wheel_pages = 0;
    for (int i = TC_CROSS; keep && i <= TC_SELECT; i++)
        for (int k = 0; k < BIND_SLOTS; k++) {
            if (bind_get(B_WPN_HOLD, BIND_PAD, k) == act_code[i]) c |= 1u << i;
            if (g_wpn_overlay && bind_get(B_WPN_PAGE, BIND_PAD, k) == act_code[i]) wheel_pages |= 1u << i;
        }
    wait = touch_wheel_open() && !g_wpn_overlay ? wait + 1 : 0;
    if (!keep) touch_wheel_off("not in play, grabbed or dead");
    else if (wait > 60) touch_wheel_off("it did not come up");
    touch_wheel_set(!touch_wheel_open() && !g_wpn_overlay && halted() ? 0 : c, wheel_pages, g_wpn_overlay);
}

/* pad.c bhSetPad, after every other step (weapon_glue.c wpn_pad): the ways out of an aim that a tap left on. The game opens no inventory,
   map or options and does not run while the weapon is up, which a player who holds the button knows: here those buttons lower it, and the
   screen opens once it is down */
unsigned int touch_aim_pad(unsigned int pad)
{
    static unsigned int was, want;
    static int left;
    unsigned int press = pad & ~was;
    if (!sys || !plp || !touch_available()) return pad;
    was = pad;
    if (touch_aim_on() && plp->mode0 == 1 && plp->mode1 == 1) {
        if (press & 0xE000) { want = press & 0xE000; left = 90; touch_aim_off("a menu's button"); }
        else if ((press & 0x400) && !(g_tps.on && plp->mode2 == 71)) touch_aim_off("run");   /* (Over Shoulder's scope: run zooms) */
    }
    if (want) {
        pad &= ~want;
        if (plp->mode0 != 1 || --left < 0) want = 0;
        else if (!(sys->st_flg & 0x4) && !knife_drawn() && !*(int*)&sys->mn_mode0 && !*(int*)&sys->mn_md0) { pad |= want; want = 0; }
    }
    return pad;
}

#define AIM_ON 0xE0FFC83C               /* the aim button left on: bright, at any Style and Opacity, */
#define AIM_INK 0xFF101010              /* ... its letters dark, without the font's shadow */
void pc_ui_text_flat(float x, float y, const char* s, float sc, unsigned int argb);
static void text_c(float cx, float y, const char* s, float sc, unsigned argb) { (argb == AIM_INK ? pc_ui_text_flat : pc_ui_text)(cx - pc_ui_text_w(s, sc) / 2, y, s, sc, argb); }

/* A control's look ("Style"): Filled, a grey body with a light rim and the symbol; Outline, the rim and the symbol alone, each
   with a thin dark edge so they show on bright pictures too. No layer lies on another of the same control, so the picture is
   covered exactly as much as "Opacity" says (two stacked discs made 20% look like 27%, a stick's knob like 42%). Held: a
   light fill, more solid than the setting. */
#define RIM 1.5f
#define EDGE 0.9f                       /* the dark edge */
#define DARK col(0.6f, 0x000000)
static unsigned lit(void) { float a = alpha * 0.5f + 0.25f; return (unsigned)(a * 255) << 24 | 0xE0E0E0; }
static void body(const TouchCtl* c, int down, float k)   /* k: how strong, of the setting */
{
    float x0 = c->x - c->w / 2, y0 = c->y - c->h / 2, x1 = c->x + c->w / 2, y1 = c->y + c->h / 2, r = c->h / 2;
    unsigned rim = col(k, 0xD8D8D8), fill = down == 2 ? AIM_ON : down ? lit() : col(k, 0x606060);
    if (c->h) {
        if (g_touch.style) pc_ui_rring(x0 - EDGE, y0 - EDGE, x1 + EDGE, y1 + EDGE, r + EDGE, EDGE, DARK, Z);
        pc_ui_rring(x0, y0, x1, y1, r, RIM, rim, Z);
        if (down || !g_touch.style) pc_ui_rrect(x0 + RIM, y0 + RIM, x1 - RIM, y1 - RIM, r - RIM, fill, Z);
    } else {
        if (g_touch.style) pc_ui_ring(c->x, c->y, c->w + EDGE, EDGE, DARK, Z);
        pc_ui_ring(c->x, c->y, c->w, RIM, rim, Z);
        if (down || !g_touch.style) pc_ui_disc(c->x, c->y, c->w - RIM, fill, Z);
    }
}

/* a triangle's outline, its centre x, y; tx, ty the way its tip points; g: that much wider on both sides */
static void tri(float x, float y, float r, float tx, float ty, float w, float g, unsigned c)
{
    float o[6], in[6], ro = r + 2 * g, ri = r - 2 * (w + g);   /* (an equilateral one: its sides are r / 2 from the centre) */
    for (int k = 0; k < 3; k++) {
        static const float cs[3] = { 1, -0.5f, -0.5f }, sn[3] = { 0, 0.8660254f, -0.8660254f };
        float dx = tx * cs[k] - ty * sn[k], dy = tx * sn[k] + ty * cs[k];
        o[2 * k] = x + dx * ro; o[2 * k + 1] = y + dy * ro;
        in[2 * k] = x + dx * ri; in[2 * k + 1] = y + dy * ri;
    }
    if (ri > 0) pc_ui_band(o, in, 3, c, Z + ZD); else pc_ui_poly(o, 3, c, Z + ZD);
}

static void face(int i, const TouchCtl* t, int down)
{
    static const unsigned sym[4] = { 0x8DB2F0, 0xF07A78, 0xE89CD0, 0x5CD0A8 };   /* cross, circle, square, triangle (the menus' icons) */
    float x = t->x, y = t->y, r = t->w, w = r * 0.18f;
    body(t, down, 1);
    for (int pass = !g_touch.style; pass < 2; pass++) {   /* the dark edge, the symbol */
        unsigned c = pass ? col(1, sym[i - TC_CROSS]) : DARK;
        float g = pass ? 0 : EDGE * 0.8f, k = r * 0.42f + g * 0.7f, q = (w / 2 + g) * 0.7071f;
        switch (i) {
        case TC_CROSS:   /* (the second stroke in two halves: the middle is not covered twice) */
            pc_ui_bar(x - k, y - k, x + k, y + k, w + 2 * g, c, Z + ZD);
            pc_ui_bar(x - k, y + k, x - q, y + q, w + 2 * g, c, Z + ZD);
            pc_ui_bar(x + q, y - q, x + k, y - k, w + 2 * g, c, Z + ZD);
            break;
        case TC_CIRCLE: pc_ui_ring(x, y, r * 0.55f + g, w + 2 * g, c, Z + ZD); break;
        case TC_SQUARE: k = r * 0.45f + g; pc_ui_rring(x - k, y - k, x + k, y + k, 0, w + 2 * g, c, Z + ZD); break;
        default: tri(x, y + r * 0.08f, r * 0.68f, 0, -1, w, g, c);
        }
    }
}

static void pill(const TouchCtl* c, const char* name, const char* act, int act_above, int down, float s, int left)
{
    float x0 = c->x - c->w / 2, y0 = c->y - c->h / 2, y1 = c->y + c->h / 2;
    body(c, down, 1);
    if (left) pc_ui_text(x0 + 12 * s, c->y - 8 * s, name, 0.5f * s, col(1, 0xFFFFFF));
    else {   /* (a long word made smaller to fit) */
        float sc = 0.55f * s, tw = pc_ui_text_w(name, sc);
        if (tw > c->w - 10 * s) sc *= (c->w - 10 * s) / tw;
        text_c(c->x, c->y - 8 * s, name, sc, down == 2 ? AIM_INK : col(1, 0xFFFFFF));
    }
    if (act && act[0]) text_c(c->x, act_above ? y0 - 15 * s : y1 + 3 * s, act, 0.4f * s, col(1, 0xFFFFFF));
}

/* control i at c (held: down, the stick's knob dx, dy); acts: the words under the buttons */
static void draw_ctl(int i, const TouchCtl* c, int down, float dx, float dy, int mode, float s, int acts)
{
    static const char* const names[TC_N] = { [TC_L1] = "L1", [TC_R1] = "R1", [TC_L2] = "L2", [TC_R2] = "R2", [TC_R3] = "R3",
                                             [TC_START] = "START", [TC_SELECT] = "SELECT" };
    char buf[96];
    float ts = s * touch_scale(i) / 100.0f;   /* the label's scale: the player's size of this control */
    switch (i) {
    case TC_STICK: {
        TouchCtl b = *c, n;
        float idle = !down && !g_touch.stick && mode != TM_MENU && mode != TM_GMENU ? 0.6f : 1, k = g_touch.style ? idle : idle * 0.5f;
        if (down) touch_stick_base(&b.x, &b.y);
        if (mode != TM_MENU && touch_stick_dpad()) {   /* the d-pad: four arrows, the held ones lit */
            static const float ax[4] = { 0, 1, 0, -1 }, ay[4] = { -1, 0, 1, 0 };
            unsigned held = touch_dpad();
            body(&b, 0, g_touch.style ? 1 : 0.5f);
            for (int j = 0; j < 4; j++)
                tri(b.x + ax[j] * b.w * 0.62f, b.y + ay[j] * b.w * 0.62f, b.w * 0.25f, ax[j], ay[j], held >> j & 1 ? b.w : RIM * 1.5f, 0,
                    held >> j & 1 ? 0xFFFFFFFF : col(1, 0xD8D8D8));
            break;
        }
        body(&b, 0, k);
        n = (TouchCtl){ b.x + dx * b.w * 0.8f, b.y + dy * b.w * 0.8f, b.w * 0.45f, 0 };
        body(&n, down, g_touch.style ? idle : (1 - k) / (1 - k * alpha));   /* (with the field under it: as the setting) */
        break;
    }
    case TC_CROSS: case TC_CIRCLE: case TC_SQUARE: case TC_TRIANGLE:
        face(i, c, down);
        break;
    case TC_R3:
        body(c, down, 1);
        text_c(c->x, c->y - 8 * ts, "R3", 0.5f * ts, down == 2 ? AIM_INK : col(1, 0xFFFFFF));
        if (acts) text_c(c->x, c->y - c->w - 15 * s, pc_touch_action(i, buf, sizeof(buf)), 0.4f * s, col(1, 0xFFFFFF));
        break;
    case TC_FKEY:
        body(c, down || touch_fmenu(), 1);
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
        pill(c, tr("BACK"), NULL, 0, down, ts, 0);
        break;
    default:
        pill(c, names[i], acts ? pc_touch_action(i, buf, sizeof(buf)) : NULL, i == TC_L2 || i == TC_R2, down, ts, 0);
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
    if (!touch_upright_now()) for (int i = 0; i < TC_EDIT_N; i++) {   /* (upright they are on the deck: overlay.cpp) */
        alpha = touch_hidden(i) ? 0.3f : 0.95f;
        if (i == sel) {   /* the outline */
            if (c[i].h) pc_ui_rring(c[i].x - c[i].w / 2 - 5, c[i].y - c[i].h / 2 - 5, c[i].x + c[i].w / 2 + 5, c[i].y + c[i].h / 2 + 5, c[i].h / 2 + 5, 3.5f, 0xFFFFD040, Z);
            else pc_ui_ring(c[i].x, c[i].y, c[i].w + 5, 3.5f, 0xFFFFD040, Z);
        }
        draw_ctl(i, &c[i], 0, 0, 0, TM_MENU, s, 0);
    }
    alpha = 1;
    zb = 0.02f;
    touch_edit_ui(b);
    for (int i = 0; i < TE_N; i++) {   /* (- + HIDE dim until a control is chosen) */
        alpha = 1;
        pc_ui_rrect(b[i].x - b[i].w / 2, b[i].y - b[i].h / 2, b[i].x + b[i].w / 2, b[i].y + b[i].h / 2, b[i].h / 2, 0xE0181818, Z - ZD);
        if (i < TE_RESET && sel < 0) alpha = 0.3f;
        pill(&b[i], i < TE_HIDE ? bn[i] : tr(i == TE_HIDE && touch_hidden(sel) ? "SHOW" : bn[i]), NULL, 0, 0, 1, 0);
    }
    alpha = 1;
    ty = b[0].y > 160 ? b[0].y - 62 : b[0].y + 26;   /* the words above the buttons (below them near the top) */
    text_c((l + r) / 2, ty, tr("EDIT TOUCH LAYOUT"), 0.6f, 0xFFFFD040);
    if (sel >= 0) tr_snprintf(buf, sizeof(buf), tr("Size %d%%. Drag to move, pinch to resize."), touch_scale(sel));
    else snprintf(buf, sizeof(buf), "%s", tr("Tap a control to choose it."));
    text_c((l + r) / 2, ty + 18, buf, 0.45f, 0xFFFFFFFF);
    zb = 0;
}

/* SETTINGS, "Opacity" and "Style": a button as they make it, over dark and over bright (ui_rows.c) */
void pc_touch_sample(float x, float y)
{
    alpha = g_touch.opacity / 100.0f;
    pc_ui_rrect(x - 20, y - 10, x, y + 10, 0, 0xFF101010, Z - 0.05f);
    pc_ui_rrect(x, y - 10, x + 20, y + 10, 0, 0xFFC8C0B0, Z - 0.05f);
    face(TC_CROSS, &(TouchCtl){ x - 10, y, 8, 0 }, 0);
    face(TC_CIRCLE, &(TouchCtl){ x + 10, y, 8, 0 }, 0);
}

/* the desktop's touch simulation: the words in play as they change (touch_aim_check.sh) */
static void log_words(int mode)
{
    static int sim = -1;
    static char last[256];
    char t[256] = "", w[96];
    if (sim < 0) sim = getenv("RECVX_TOUCH_SIM") && atoi(getenv("RECVX_TOUCH_SIM"));
    if (!sim || (mode != TM_PLAY && mode != TM_LOOK)) return;
    snprintf(t, sizeof(t), "start=%s", pc_touch_action(TC_START, w, sizeof(w)));
    snprintf(t + strlen(t), sizeof(t) - strlen(t), " select=%s", pc_touch_action(TC_SELECT, w, sizeof(w)));
    snprintf(t + strlen(t), sizeof(t) - strlen(t), " triangle=%s", pc_touch_action(TC_TRIANGLE, w, sizeof(w)));
    if (strcmp(t, last)) printf("touch: words %s\n", t);
    strcpy(last, t);
}

void pc_frame_2d(void)
{
    TouchCtl c[TC_N];
    int mode, back, ok = pc_keytype_mask(11), skip = pc_keytype_mask(16), cancel = pc_keytype_mask(12);
    float l, r, s = g_touch.size / 100.0f, dx, dy;
    char word[96];
    if (!touch_available()) return;
    if (!pad_check_hooked++ && bhScenarioJmpT[0x5d] == bhPadCheck) pad_check_orig = bhScenarioJmpT[0x5d], bhScenarioJmpT[0x5d] = pad_check;
    mode = game_mode();
    if (pc_options_buttons) mode = TM_DPAD, back = 1;   /* KEY CONFIG, SCREEN SETUP, MONITOR ADJUSTMENT: no clicks there, the d-pad */
    else back = !(mode == TM_MENU && pc_title_root()) && !(mode == TM_GMENU && !(sys->ts_flg & 0x80));   /* (not a message's
        question: CANCEL does nothing there) */
    if (mode == TM_DPAD && !pc_options_buttons) back = 0;
    pc_options_buttons = 0;
    touch_set_mode(mode, ok < 0 ? 0x4000 | 0x8 /* Cross, Start */ : (unsigned)ok, skip < 0 ? 0 : (unsigned)skip, cancel < 0 ? 0x2000 /* Circle */ : (unsigned)cancel,
                   pc_in_game() && g_tps.pad_play, back);
    wheel_state(mode);
    aim_state(mode);
    log_words(mode);
    if (!touch_visible(&mode) || (touch_upright_now() && !touch_editing())) return;   /* (upright: overlay.cpp deck_draw) */
    tex_list = Ps2_current_texlist; tex_no = Ps2_current_texno; tex_mem = Ps2_current_texmemlist; tex_now = Ps2_now_tex; tex_g = Ps2_current_gindex;
    l = 320.0f - 320.0f * pc_hor_scale();
    r = 320.0f + 320.0f * pc_hor_scale();
    if (touch_editing()) touch_layout(c, l, r); else touch_layout_for(c, l, r, mode);
    if (touch_editing()) draw_editor(c, l, r, s);
    else
        for (int i = 0; i < TC_LOOK; i++) {
            int down = touch_state(i, &dx, &dy);
            /* beside a menu they cover nothing, and the F list is words to read: never too faint to find */
            float least = i >= TC_F1 && i <= TC_FEDIT ? 0.7f : touch_tap_menu(mode) ? 0.5f : 0;
            alpha = g_touch.opacity / 100.0f;
            if (alpha < least) alpha = least;
            if (!touch_live(i)) continue;
            draw_ctl(i, &c[i], down, dx, dy, mode, s, 1);
            if (i >= TC_CROSS && i <= TC_TRIANGLE && !touch_tap_menu(mode) && *pc_touch_action(i, word, sizeof(word))) {
                TouchCtl b = touch_word(c, i);
                float sc = 0.4f * s, tw = pc_ui_text_w(word, sc);
                if (tw > b.w) sc *= b.w / tw;
                text_c(b.x, b.y - 18 * sc, word, sc, col(1, 0xFFFFFF));
            }
        }
    tex_restore();
}
