/* Co-op lobby (docs/COOP.md "Lobby"): the title menu's MULTIPLAYER entry and its screen.
 *
 * Game thread, called by the title task (adv.c Adv_BioCvTitle; mode 30 is the lobby). All of
 * it is drawn with the game's own means: the title picture and plates (the MULTIPLAYER row is
 * set from letters of the plate texture), the game's font (sys->ef_tlist, ASCII 32..126 as
 * codes 0..94), and the player and actor models, loaded with the stock loaders into buffers of
 * our own and posed, lit and drawn in a small scene of their own in front of the picture.
 * Networking stays in pc/glue/coop_glue.c: the lobby only sets g_coop and requests.
 * The title menu's EXTRA submenu (BIORAND, BIORAND LEGACY and IMPORT while biorand_shown, BATTLE GAME) is here too; mode 30 is then
 * the native BIORAND screen (pc/glue/brn_menu.c), BIORAND LEGACY's screen (pc/glue/biorand_menu.c) or the IMPORT screen
 * (pc/glue/import_menu.c) instead of the lobby.
 */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/adxwrap.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/message.h"
#include "../../decomp/include/ps2/veronica/prog/dread.h"
#include "../../decomp/include/ps2/veronica/prog/Motion.h"
#include "../../decomp/include/ps2/veronica/prog/MdlPut.h"
#include "../../decomp/include/ps2/veronica/prog/objitm.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../../decomp/include/ps2/veronica/prog/effect.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_texture.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaTextureFunction.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaMatrix.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaView.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaDraw.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaDraw2D.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NinjaCnk.h"
#include "../src/host/menu_layout.h"
#include "../src/host/coop.h"
#include "../src/host/actors.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/touch.h"
#include "../src/host/lobby.h"
#include "../src/host/settings.h"
#include "../src/host/enemies.h"
#include "../src/host/cast.h"
#include "../src/host/biorand.h"
#include "../src/host/brn.h"
#include "../src/host/modpack.h"
#include "../src/host/tps.h"
#include "../src/net/net.h"
#include "../src/host/hub.h"
int hubc_error(uint32_t* detail);       /* hub_client.h: why the hub's connection failed (MULTIPLAYER > HUB) */
#include "../src/net/rdv_proto.h"
#include "../src/net/coop_proto.h"   /* REC_*: what the host keeps for us */
#include "../src/net/update.h"
#include "../src/host/lang.h"
#include "../src/host/bindings.h"
#include "../src/host/textgrid.h"
#include "lobby_pick.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
void bhDispFontEx(NJS_POINT2* pos, int code, unsigned int argb, float pri);
void coop_own_from_save(const void* save);
void bhReturnTitle(void);
int  pc_biorand_menu(void);             /* biorand_menu.c: the BIORAND screen, once per frame; 1 back to the title menu */
void pc_biorand_menu_close(void);
void pc_biorand_flow_open(int what, int d);   /* ... its dialogs alone: 3 a co-op guest generates the host's seed (the new lobby) */
int  pc_biorand_flow(void);
void pc_game_setup_open(int biorand);   /* setup_glue.c: GAME SETUP, NEW GAME's and EXTRA > BIORAND's */
int  pc_game_setup(void);               /* ... once per frame: 1 back to the title menu, 2 START GAME's new game */
void pc_game_setup_close(void);
int  pc_import_menu(void);              /* import_menu.c: the IMPORT screen, once per frame; 1 back to the title menu */
int  pc_update_menu(void);              /* update_menu.c: the update dialog, once per frame; 1 back to the title menu */
void pc_update_menu_close(void);
int  pc_update_menu_offer(void);
void pc_import_menu_close(void);
void pc_brn_menu_open(void);            /* brn_menu.c: EXTRA > BIORAND, the native randomizer's screen */
int  pc_brn_menu(void);                 /* ... once per frame: 1 back to the title menu */
void pc_brn_menu_close(void);
int  pc_import_update_offer(void);      /* import_menu.c: the question about older imports, once per run; 1 to open it */
int  pc_import_update(void);            /* ... once per frame: 1 back to the title menu, 2 the IMPORT screen */
void pc_import_update_close(void);
int  pc_chd_menu_offer(void);           /* chd_menu.c: the question about a CHD disc image (once per run, or the setting); 1 to open it */
int  pc_chd_menu(void);                 /* ... once per frame: 1 back to the title menu */
void pc_chd_menu_close(void);
int  pc_bench_offer(void);              /* bench_glue.c: the benchmark's question or result, Recommended Settings; 1 to open it */
int  pc_bench_menu(void);               /* ... once per frame: 1 back to the title menu, 2 the benchmark's game */
void pc_bench_menu_close(void);
void host_quit(void);                   /* host.c: as the window's close button */
void pc_whatsnew_button(float fade);    /* whatsnew_menu.c: WHAT'S NEW's corner button on the title menu */
int  pc_whatsnew_title(const MouseTake* m, unsigned int press);   /* ... its hover and click, Triangle: 1 open it */
int  pc_whatsnew(void);                 /* ... the screen, once per frame: 1 back to the title menu */
void pc_whatsnew_close(void);           /* ... left without its Back */
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);   /* options_glue.c */
void pc_ui_dialog(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                  const char* b0, const char* b1, int sel, int glyphs);
int  pc_ui_dialog_hit(float y1, const char* b0, const char* b1, int glyphs, float x, float y);
void pc_ui_dialog_btns(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                       const char* const* b, int n, int sel);   /* (n buttons: the co-op hub's request, NS_REQ) */
int  pc_ui_dialog_btns_hit(float y1, const char* const* b, int n, float x, float y);
/* cast_list.c: the cutscene cast's "Custom" list, at its place (as our model page); 1 back */
void cast_list_open(int appear, float x0, float x1, float y0, float h, float sc, int rows);   /* appear: "Randomize Character Model"'s list */
int  cast_list_input(const MouseTake* m, unsigned int press, unsigned int rept, unsigned int ok, unsigned int cancel);
void cast_list_draw(void);
const char* cast_list_help(void);
const char* cast_list_summary(int appear, const unsigned char* off, int imports, char* buf, int n);
/* rate_list.c: the enemy randomizer's "Custom" rates, at the same place (step 9); 1 back */
void rate_list_open(int ro, float x0, float x1, float y0, float h, float sc, int rows);
int  rate_list_input(const MouseTake* m, unsigned int press, unsigned int rept, unsigned int ok, unsigned int cancel);
void rate_list_draw(void);
const char* rate_list_help(void);
const char* rate_list_summary(const unsigned char* rate, char* buf, int n);
extern ADV_WORK AdvWork;
extern float FontScaleY;
extern const char PlyFlip[23];

enum { BTN_START = 0x800, BTN_UP = 0x1000, BTN_RIGHT = 0x2000, BTN_DOWN = 0x4000, BTN_LEFT = 0x8000 };   /* Pad[] bits */
#define TITLE_MP 4                      /* ModeCommandId of the MULTIPLAYER row */

/* ---------------------------------------------------------------- text */
#define PRI_TEXT -1.0f
/* 2D depth (njDrawPolygon / njDrawQuadTexture z: the GS depth is -1/z, as a 3D point at view
   distance 1/z): the title picture is at 0.01 (100 units), the models stand 34 units away */
#define Z_DIM 0.012f                    /* behind the models */
#define Z_FRONT 0.3f                    /* in front of them */

/* UTF-8, the letters of the loaded font (lang.h pc_glyph_next: accents with a language's font) */
static float adv(int c) { return c ? pc_glyph_w(c) : 11.0f; }   /* the font's space is a full cell */

#define TRACK (lang_font() == LANG_RU || lang_font() == LANG_AR ? 1.0f : 0.88f)   /* a little tighter than the game's messages (the Russian widths are tight; Arabic letters join) */

/* The ASCII signs every game font draws as pictures: # biohazard, $ crown, & heart, * spade, < > = arrow heads and "AA",
   @ circle, [ ] corner brackets (Russian: blank, ©), \ cross, ^ dot, ` blank, { } | alpha, Umbrella logo, sigma; the
   Japanese font has no _ ; and draws , as a space. Ours (names, addresses, key caps, mod names) are drawn as strokes
   instead, as the menus draw their arrows: polylines in the font's 28-unit cell (capitals from y 1 to 20), PEN lifts
   the pen. opt: only where the font shows '?' or a space for it. '*' is the font's dot (・, the US code of '^'): the
   password masks. */
enum { PEN = -1, END = -2 };
typedef struct { char c, w, opt; signed char pt[48]; } Sign;
static const Sign signs[] = {
    { '#', 16, 0, { 6, 2, 4, 20, PEN, 12, 2, 10, 20, PEN, 2, 8, 15, 8, PEN, 1, 14, 14, 14, END } },
    { '$', 14, 0, { 11, 6, 9, 4, 5, 4, 3, 6, 3, 9, 5, 11, 9, 11, 11, 13, 11, 16, 9, 18, 5, 18, 3, 16, PEN, 7, 1, 7, 21, END } },
    { '&', 16, 0, { 15, 20, 5, 9, 5, 5, 7, 3, 9, 3, 11, 5, 11, 7, 3, 13, 3, 17, 5, 20, 9, 20, 14, 14, END } },
    { '<', 13, 0, { 11, 6, 2, 12, 11, 18, END } },
    { '=', 13, 0, { 2, 9, 11, 9, PEN, 2, 15, 11, 15, END } },
    { '>', 13, 0, { 2, 6, 11, 12, 2, 18, END } },
    { '@', 20, 0, { 14, 7, 14, 15, 16, 16, 18, 13, 18, 8, 15, 4, 10, 3, 5, 4, 2, 8, 2, 15, 5, 19, 10, 20, 15, 19, PEN,
                    14, 9, 12, 7, 9, 7, 7, 9, 7, 13, 9, 15, 12, 15, 14, 13, END } },
    { '[', 8, 0, { 6, 1, 3, 1, 3, 21, 6, 21, END } },
    { '\\', 11, 0, { 2, 2, 9, 20, END } },
    { ']', 8, 0, { 2, 1, 5, 1, 5, 21, 2, 21, END } },
    { '^', 12, 0, { 2, 9, 6, 3, 10, 9, END } },
    { '`', 8, 0, { 3, 2, 6, 6, END } },
    { '{', 9, 0, { 7, 1, 5, 1, 4, 2, 4, 10, 2, 11, 4, 12, 4, 20, 5, 21, 7, 21, END } },
    { '|', 7, 0, { 3, 0, 3, 22, END } },
    { '}', 9, 0, { 2, 1, 4, 1, 5, 2, 5, 10, 7, 11, 5, 12, 5, 20, 4, 21, 2, 21, END } },
    { '_', 13, 1, { 1, 21, 12, 21, END } },
    { ';', 6, 1, { 3, 9, 3, 11, PEN, 3, 17, 2, 22, END } },
    { ',', 6, 1, { 3, 18, 2, 22, END } },
};

/* the next glyph of *s (advances it): its code (-1 the end, 0 a space); *sg the strokes drawn instead (NULL none) */
static int glyph(const char** s, const Sign** sg)
{
    const char* a = *s;
    int c = pc_glyph_next(s);
    *sg = NULL;
    if (*a == '*') {   /* the dot (the Korean font's is small and raised: the US font's) */
        const char* d = "^";
        return lang_font() == LANG_KO ? LANG_OTHER(LANG_EN, '^' - 32) : pc_glyph_next(&d);
    }
    for (int i = 0; i < (int)(sizeof(signs) / sizeof(signs[0])) && *s == a + 1; i++) {
        const char* q = "?";
        if (signs[i].c == *a && (!signs[i].opt || !c || c == pc_glyph_next(&q))) *sg = &signs[i];
    }
    return c;
}
/* the font's apostrophe sits at the left of a whole cell, so "Ann's" reads "Ann' s": pc_ui_tight_apos (the hub's screens,
   whose texts put names before possessives) draws it with a narrow advance; elsewhere the menus stay as they were */
static int apos_tight;
void pc_ui_tight_apos(int on) { apos_tight = on; }
static int apos_code(void) { const char* q = "'"; return pc_glyph_next(&q); }
static float glyph_adv(int c, const Sign* sg) { return sg ? sg->w : apos_tight && c && c == apos_code() ? adv(c) * 0.45f : adv(c); }

/* a stroke from a to b, half width h, square ends (in front as the font's letters: their 2D priority) */
static void seg(float ax, float ay, float bx, float by, float h, unsigned int argb)
{
    float dx = bx - ax, dy = by - ay, l = sqrtf(dx * dx + dy * dy);
    NJS_POINT2 p[4];
    NJS_COLOR col[4];
    NJS_POINT2COL q = { .p = p, .col = col, .tex = col, .num = 1 };
    dx *= h / l; dy *= h / l;
    ax -= dx; ay -= dy; bx += dx; by += dy;
    p[0].x = ax - dy; p[0].y = ay + dx; p[1].x = bx - dy; p[1].y = by + dx;
    p[2].x = bx + dy; p[2].y = by - dx; p[3].x = ax + dy; p[3].y = ay - dx;
    for (int i = 0; i < 4; i++) col[i].color = argb;
    njColorBlendingMode(0, 8);
    njColorBlendingMode(1, 6);
    njDrawPolygon2DM(&q, 4, PRI_TEXT, 0x60);   /* (untextured: a fan, blended) */
}
static void sign_draw(const Sign* g, float x, float y, float sc, unsigned int argb)
{
    argb = (argb & 0xFF000000) | ((argb >> 16 & 0xFF) * 189 / 255) << 16 | ((argb >> 8 & 0xFF) * 189 / 255) << 8 | (argb & 0xFF) * 173 / 255;   /* (the font's ink) */
    for (const signed char* p = g->pt; *p != END; p += 2) {
        if (*p == PEN) p++;
        if (p[2] >= 0) seg(x + p[0] * sc, y + p[1] * sc, x + p[2] * sc, y + p[3] * sc, 1.3f * sc, argb);
    }
}

static int text_raw;                    /* pc_ui_raw: the text as it is, not looked up (the changelog: English) */
static float text_w(const char* s, float sc)
{
    float w = 0;
    const Sign* sg;
    if (!text_raw) s = tr(s);   /* (our texts in the language: drawn and measured the same) */
    for (int c; (c = glyph(&s, &sg)) >= 0;) w += glyph_adv(c, sg) * sc * TRACK;
    return w;
}

/* the game's font, left-aligned at x (bhDispMessage's advance), with a drop shadow */
static int font_ok;                     /* the game's font is loaded (font_ready) */
static int font_state;                  /* lobby_glue loads it: 1 reading, 2 loaded by us */
static int text_flat;                   /* no drop shadow (pc_ui_text_flat: letters on the new menu's button icons) */

static void text(float x, float y, const char* s, float sc, unsigned int argb)
{
    float kx = FontScaleX, ky = FontScaleY, kc = FontScaleCR, x0 = x;
    const char* p;
    int pass;
    if (!font_ok) return;
    if (!text_raw) s = tr(s);
    bhFontScaleSet(sc, sc, sc);
    for (pass = text_flat; pass < 2; pass++)
        for (p = s, x = x0; *p;) {
            const Sign* sg;
            int c = glyph(&p, &sg);
            unsigned int col = pass ? argb : (argb & 0xFF000000) >> 1 & 0xFF000000;
            NJS_POINT2 pos = { x + (pass ? 0 : 2), y + (pass ? 0 : 2) };
            if (sg) sign_draw(sg, pos.x, pos.y, sc, col);
            else if (c) bhDispFontEx(&pos, c, col, PRI_TEXT);
            x += glyph_adv(c, sg) * sc * TRACK;
        }
    bhFontScaleSet(kx, ky, kc);
}

static void text_c(float cx, float y, const char* s, float sc, unsigned int argb) { text(cx - text_w(s, sc) / 2, y, s, sc, argb); }

static float rtl_w(const char* s, int n, void* sc)
{
    char line[400];
    if (n >= (int)sizeof(line)) return 1e9f;
    memcpy(line, s, (size_t)n);
    line[n] = 0;
    return text_w(line, *(float*)sc);
}

/* at most `w` wide: the words that fit, then the next line (returns the lines drawn). Arabic (in display order,
   lang.h lang_shape): its first line is the right end of the text, so lines are taken from there (lang_rtl_cut).
   wrap_right (pc_ui_text_wrap_r): each line right-aligned in x..x + w; wrap_dry: the lines counted, none drawn.
   s is translated (text_raw: its lines are not looked up again) */
static int wrap_right, wrap_dry;
static int wrap_lines(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines)
{
    char line[160], rl[400];
    int n = 0;
    if (lang_rtl(s)) {
        for (int len = (int)strlen(s); len > 0 && n < max_lines;) {
            int cut = lang_rtl_cut(s, len, w, rtl_w, &sc);
            if (!wrap_dry && len - cut < (int)sizeof(rl)) {
                memcpy(rl, s + cut, (size_t)(len - cut));
                rl[len - cut] = 0;
                text(wrap_right ? x + w - text_w(rl, sc) : x, y + n * 28 * sc * 1.05f, rl, sc, argb);
            }
            n++;
            for (len = cut; len > 0 && s[len - 1] == ' '; len--) {}
        }
        return n;
    }
    while (*s && n < max_lines) {
        int len = 0, fit = 0;
        while (s[len] && len < (int)sizeof(line) - 4) {   /* (a whole UTF-8 letter at a time; a line may end after a kana or kanji) */
            unsigned char c = (unsigned char)s[len];
            int k = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            memcpy(line, s, len + k); line[len + k] = 0;
            if (text_w(line, sc) > w) break;
            len += k;
            if (!s[len] || s[len] == ' ' || lang_cjk_break(c, s + len)) fit = len;
        }
        if (!s[len]) fit = len;
        if (!fit) fit = len ? len : 1;
        memcpy(line, s, fit); line[fit] = 0;
        if (!wrap_dry) text(wrap_right ? x + w - text_w(line, sc) : x, y + n * 28 * sc * 1.05f, line, sc, argb);
        n++;
        s += fit;
        while (*s == ' ') s++;
    }
    return n;
}
/* the same, a text that needs more than max_lines at sc shrunk until it fits (down to WRAP_MIN of sc; below that
   cut at max_lines). *k: the scale it gets; the lines it needs there (more than max_lines: cut) */
#define WRAP_MIN 0.75f
static int wrap_fit(float w, const char* s, float sc, int max_lines, float* k)
{
    int n;
    wrap_dry = 1;
    for (*k = sc; (n = wrap_lines(0, 0, w, s, *k, 0, max_lines + 1)) > max_lines && *k * 0.96f >= sc * WRAP_MIN;) *k *= 0.96f;
    wrap_dry = 0;
    return n;
}
static int text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines)
{
    int raw = text_raw, n;
    float k;
    if (!raw) s = tr(s);
    text_raw = 1;   /* (a line of a translated text is no key: not looked up, so not replaced by another row's translation) */
    wrap_fit(w, s, sc, max_lines, &k);
    n = wrap_lines(x, y, w, s, k, argb, max_lines);
    text_raw = raw;
    return n;
}

static void rect(float x0, float y0, float x1, float y1, unsigned int argb, float z)
{
    NJS_POLYGON_VTX v[4] = { { x0, y0, z, argb }, { x0, y1, z, argb }, { x1, y0, z, argb }, { x1, y1, z, argb } };
    njDrawPolygon(v, 4, 1);
}

/* a small arrow head pointing left (dir -1) or right (1), its tip at x */
static void arrow(float x, float y, int dir, unsigned int argb)
{
    NJS_POLYGON_VTX v[3] = { { x, y, 0.3f, argb }, { x - dir * 7.0f, y - 6.0f, 0.3f, argb }, { x - dir * 7.0f, y + 6.0f, 0.3f, argb } };
    njDrawPolygon(v, 3, 1);
}

/* ---------------------------------------------------------------- title menu */
/* The MULTIPLAYER row in the plates' own lettering: each letter cut from a plate of the title
   texture (texture 1: LOAD GAME at v 64, OPTION 128, SOUND MUSEUM 192, EASY 288, NORMAL 320;
   u = the letter's left edge, w its width, measured from the texture's alpha with a pixel each side). */
typedef struct { short u, v, w; } Letter;
static const Letter mp_letters[] = {
    { 312, 64, 25 },  /* M of GAME */
    { 174, 192, 23 }, /* U of SOUND */
    { 160, 64, 20 },  /* L of LOAD */
    { 246, 128, 21 }, /* T of OPTION */
    { 268, 128, 12 }, /* I */
    { 224, 128, 21 }, /* P */
    { 160, 64, 20 },  /* L */
    { 286, 64, 24 },  /* A of GAME */
    { 107, 288, 23 }, /* Y of EASY */
    { 339, 64, 20 },  /* E of GAME */
    { 67, 320, 23 },  /* R of NORMAL */
};
/* BIORAND (biorand_shown) the same way: B of BATTLE (v 224), I O N of OPTION, R of NORMAL, A of GAME, D of LOAD */
static const Letter br_letters[] = {
    { 146, 224, 20 }, { 268, 128, 12 }, { 201, 128, 22 }, { 67, 320, 23 }, { 286, 64, 24 }, { 304, 128, 22 }, { 226, 64, 23 },
};
/* BIORAND LEGACY: BIORAND's, a space (u -1: nothing drawn), L of LOAD, E G A of GAME, C of MODE SELECT (v 160), Y of EASY */
static const Letter bl_letters[] = {
    { 146, 224, 20 }, { 268, 128, 12 }, { 201, 128, 22 }, { 67, 320, 23 }, { 286, 64, 24 }, { 304, 128, 22 }, { 226, 64, 23 },
    { -1, 0, 12 }, { 160, 64, 20 }, { 339, 64, 20 }, { 264, 64, 23 }, { 286, 64, 24 }, { 334, 160, 22 }, { 107, 288, 23 },
};
/* EXTRA: E X T R A of EXTREAM (v 384, the PAL/JP battle game's plates, unused in the US menu) */
static const Letter ex_letters[] = { { 46, 384, 18 }, { 65, 384, 21 }, { 86, 384, 19 }, { 105, 384, 22 }, { 147, 384, 22 } };
/* IMPORT: I of OPTION, M of GAME, P O of OPTION, R of NORMAL, T of OPTION */
static const Letter im_letters[] = {
    { 268, 128, 12 }, { 312, 64, 25 }, { 224, 128, 21 }, { 201, 128, 22 }, { 67, 320, 23 }, { 246, 128, 21 },
};
/* EXIT: E X of EXTREAM, I of OPTION, T of EXTREAM */
static const Letter xt_letters[] = { { 46, 384, 18 }, { 65, 384, 21 }, { 268, 128, 12 }, { 86, 384, 19 } };
enum { W_MP, W_BR, W_EX, W_IM, W_XT, W_BL };
static const struct { const Letter* l; int n; } plate_words[] = {
    { mp_letters, 11 }, { br_letters, 7 }, { ex_letters, 5 }, { im_letters, 6 }, { xt_letters, 4 }, { bl_letters, 14 },
};

/* (every language's picture: our words in English, from the US plates; the pictures are all the same size) */
static void plate_word(int word, float cx, float y, unsigned int col, unsigned int shadow, float scale)
{
    const Letter* l = plate_words[word].l;
    int i, n = plate_words[word].n, tex = lang_us_plates(2) ? 0 : 1;
    float w = 0, x, z = word == W_XT ? 0.49f : 0.5f;   /* (EXIT's E X T are EXTRA's: a look of their own for Smooth Menus) */
    QUAD q;
    for (i = 0; i < n; i++) w += (l[i].w + 1) * scale;
    x = cx - w / 2;
    for (i = 0; i < n; i++) {
        if (l[i].u < 0) { x += (l[i].w + 1) * scale; continue; }   /* (a space) */
        SetQuadPos(x, y, l[i].w * scale, 33.0f * scale, &q);
        SetQuadUv2(l[i].u, l[i].v, l[i].w, 33.0f, 1, &q);
        AdvEasyDrawTextureS(tex, col, &q, z, 1, shadow);
        x += (l[i].w + 1) * scale;
    }
    if (!tex) AdvEasySetTextureList(0);   /* the title's textures again */
}
static void mp_word(float cx, float y, unsigned int col, unsigned int shadow, float scale) { plate_word(W_MP, cx, y, col, shadow, scale); }
void pc_title_word_br(float cx, float y, unsigned int col, unsigned int shadow) { plate_word(W_BR, cx, y, col, shadow, 1.0f); }   /* biorand_menu.c */
void pc_title_word_import(float cx, float y, unsigned int col, unsigned int shadow) { plate_word(W_IM, cx, y, col, shadow, 1.0f); }   /* import_menu.c */
void pc_tex_keep_original(int texno);
/* NEW GAME's own plate (texture 1, v 96, as the title menu draws it): GAME SETUP's title (setup_glue.c) */
void pc_title_word_newgame(float cx, float y, unsigned int col, unsigned int shadow)
{
    QUAD q;
    SetQuadPos(cx - 256.0f, y, 513.0f, 33.0f, &q);
    SetQuadUv2(0, 96.0f, 513.0f, 33.0f, 1, &q);
    pc_tex_keep_original(1);
    AdvEasyDrawTextureS(1, col, &q, 0.5f, 1, shadow);
    FlushPlate();
}

/* the rows between the logo (to y 235) and the copyright (from y 396): 4 rows as the game's
   own 4-row layout but 16 higher, 5 rows closer together, 6 closer still and smaller (the letters 7/8 high) */
static float title_row_y(int i, int n) { return n >= 6 ? 234.0f + 26.0f * i : n == 5 ? 234.0f + 30.0f * i : 256.0f + 32.0f * i; }
static float title_row_h(int n) { return n >= 6 ? 26.0f : n == 5 ? 30.0f : 32.0f; }
static float title_row_sc(int n) { return n >= 6 ? 0.875f : 1.0f; }

/* The title menu: LOAD GAME, NEW GAME, OPTION, EXTRA, MULTIPLAYER, EXIT. EXIT (TITLE_EXIT) asks first (quit_menu). EXTRA (ModeCommandId TITLE_EXTRA, which CheckButton
   does nothing for) opens a submenu in level 0 itself, laid out as the difficulty screen: the word EXTRA where MODE
   SELECT is, its rows below: BIORAND and BIORAND LEGACY (biorand_shown), BATTLE GAME (unlocked, or the setting), IMPORT (biorand_shown);
   four rows are set as the title menu's five (the word and the rows between the logo and the copyright). Without any
   EXTRA is not there (the menu as the game's, with MULTIPLAYER). pc_title_mouse runs the submenu before CheckButton
   reads the pad and takes the keys it used (its own cursor: CheckButton moves Cursor[0] off row 0 while there is no
   save); the switch fades the menu out and in again (mode 10, then 8: ex.pending applied on mode 8's first frame). */
#define TITLE_EXTRA 5
#define TITLE_EXIT 6
enum { XR_BIORAND, XR_BIORAND_LEGACY, XR_BATTLE, XR_IMPORT };   /* (BIORAND: the native randomizer; LEGACY: BioRand's program) */
static struct {
    int on, pending, cur, n, main_row;  /* the submenu is shown; becomes shown (1) / hidden (0) at mode 8, -1 none; its
                                           cursor and rows; EXTRA's row in the menu (-1 none) */
    int row[4];
} ex = { .pending = -1, .main_row = -1 };
/* DisplayNewGamePlate's rows, EXTRA at 272 as MODE SELECT; four rows: the title menu's five-row layout, the word first */
static float ex_row_y(int i) { return ex.n >= 4 ? title_row_y(i + 1, ex.n + 1) : 304.0f + 32.0f * i; }
static float ex_word_y(void) { return ex.n >= 4 ? title_row_y(0, ex.n + 1) : 272.0f; }
static float ex_row_h(void) { return ex.n >= 4 ? title_row_h(ex.n + 1) : 32.0f; }

void pc_brn_flow_close(void);           /* brn_menu.c */
int  pc_brn_flow(void);
int  pc_brn_regen(const char* code, int go, char* ver, int vern);
int  pc_brn_code_locks(const char* code);
static int run_wait(int r);
static int br_screen;                   /* mode 30 is the BioRand screen (biorand_menu.c), not the lobby */
static int gs_screen;                   /* ... GAME SETUP (setup_glue.c, the new menu): NEW GAME, EXTRA > BIORAND LEGACY */
static int nb_screen;                   /* ... the native BIORAND screen (brn_menu.c) */
static int im_screen;                   /* ... the IMPORT screen (import_menu.c) */
static int up_screen;                   /* ... the update dialog (update_menu.c) */
static int iu_screen;                   /* ... the question about older imports (import_menu.c pc_import_update) */
static int cv_screen;                   /* ... the question about a CHD disc image and its conversion (chd_menu.c) */
static int qt_screen;                   /* ... EXIT's question (quit_menu) */
static int wn_screen;                   /* ... WHAT'S NEW (whatsnew_menu.c), from the corner button */
static int hb_screen;                   /* ... the co-op hub's game starting (hub_glue.c hub_title_go): a new game at once */
static int nm_hub_host;                 /* from the hub: MULTIPLAYER's lobby opens hosting (1: CREATE GAME, an accepted invite) or
                                           on the JOIN page for the room the host's game handed over (2) (nm_open) */
static int bm_screen;                   /* ... the benchmark and Recommended Settings (bench_glue.c) */
static struct { int sel, going; } qt;   /* EXIT's question: the answer chosen (0 YES, 1 NO); YES given */

void pc_title_menu_init(void)
{
    ADV_WORK* ap = &AdvWork;
    int n = 0, i;
    if (pc_battle_unlocked()) ap->ExtraFlag = 1;   /* setting: BATTLE GAME as after a cleared game; the system data's clear flag (ssd_flg 1) stays as it is (its characters: event.c bhCk) */
    biorand_scan();   /* BioRand's pack (the BIORAND screen, the lobby) */
    biorand_game(0);   /* NEW GAME and BATTLE GAME are plain games; START (BIORAND), a save or the lobby's rule turn it on */
    brn_game(0);       /* ... nor a native BioRand run (GENERATE, Game Type BioRand's START GAME: brn_menu.c) */
    pc_brn_flow_close();   /* (a soft reset while the load screen made a save's run again) */
    if (getenv("RECVX_BRN_RUN") && *getenv("RECVX_BRN_RUN"))   /* (test aid: the next game plays that run folder, as GENERATE) */
        brn_play(getenv("RECVX_BRN_RUN"));
    ex.n = 0;
    if (biorand_shown()) { ex.row[ex.n++] = XR_BIORAND; ex.row[ex.n++] = XR_BIORAND_LEGACY; }
    if (ap->ExtraFlag) ex.row[ex.n++] = XR_BATTLE;
    if (biorand_shown()) ex.row[ex.n++] = XR_IMPORT;
    ap->ModeCommandId[n++] = 0;
    ap->ModeCommandId[n++] = 1;
    ap->ModeCommandId[n++] = 2;
    ex.main_row = -1;
    if (ex.n) { ex.main_row = n; ap->ModeCommandId[n++] = TITLE_EXTRA; }
    ap->ModeCommandId[n++] = TITLE_MP;
    ap->ModeCommandId[n++] = TITLE_EXIT;
    for (i = 0; i < n; i++) ap->CursorFlag[0][i] = 1;
    ap->CursorMax[0] = n;
    ex.on = 0;
    ex.pending = -1;
    ex.cur = 0;
    if (ap->FromTitle == 2) ap->Cursor[0] = 2;   /* back from OPTION */
    if (ap->FromTitle == 3 && ex.main_row >= 0) {   /* back from BATTLE GAME: into EXTRA, on its row */
        ex.on = 1;
        ap->Cursor[0] = ex.main_row;
        for (i = 0; i < ex.n; i++) if (ex.row[i] == XR_BATTLE) ex.cur = i;
    }
    hub_title();   /* the co-op hub: left (we are back at the title), or to be entered (hub_glue.c) */
}

void pc_tex_keep_original(int texno);

/* DisplayNewGamePlate's hook: the game draws the difficulty screen itself (0) */
int pc_newgame_plates(int cursor, float fade, int flag) { (void)cursor; (void)fade; (void)flag; return 0; }

/* DisplayGameModePlate with our rows (the game's 3 or 4 rows moved up to make room), or the EXTRA submenu */
void pc_title_plates(int cursor, int n, float fade, int flag)
{
    static const float v[4] = { 64.0f, 96.0f, 128.0f, 224.0f };   /* ModeCommandId 0..3: LOAD GAME, NEW GAME, OPTION, BATTLE GAME */
    ADV_WORK* ap = &AdvWork;
    int i;
    pc_tex_keep_original(1);   /* our words are cut from it: no HD replacement (texture_glue.c) */
    if (ex.on) {
        plate_word(W_EX, 320.0f, ex_word_y(), (PM_FTOU(fade) << 24) | 0xFFFFFF, PM_FTOU(fade), 1.0f);   /* as MODE SELECT */
        n = ex.n;
    }
    for (i = 0; i < n; i++) {
        unsigned int alpha = PM_FTOU(fade), col = 0x7F7F7F;
        int id = ex.on ? -1 - ex.row[i] : ap->ModeCommandId[i];
        float y = ex.on ? ex_row_y(i) : title_row_y(i, n), sc = ex.on ? 1.0f : title_row_sc(n);
        if (i == (ex.on ? ex.cur : cursor)) { alpha += PM_FTOU(ap->FlushCount2); col = ap->FontBaseColor; }
        alpha <<= 24;
        if (flag == 0) alpha = 0xFF000000;
        if (id == TITLE_MP) mp_word(320.0f, y, alpha | col, PM_FTOU(fade), sc);
        else if (id == TITLE_EXTRA) plate_word(W_EX, 320.0f, y, alpha | col, PM_FTOU(fade), sc);
        else if (id == TITLE_EXIT) plate_word(W_XT, 320.0f, y, alpha | col, PM_FTOU(fade), sc);
        else if (id == -1 - XR_BIORAND) plate_word(W_BR, 320.0f, y, alpha | col, PM_FTOU(fade), 1.0f);
        else if (id == -1 - XR_BIORAND_LEGACY) plate_word(W_BL, 320.0f, y, alpha | col, PM_FTOU(fade), 1.0f);
        else if (id == -1 - XR_IMPORT) plate_word(W_IM, 320.0f, y, alpha | col, PM_FTOU(fade), 1.0f);
        else {
            QUAD q;
            SetQuadPos(320.0f - 256.0f * sc, y, 513.0f * sc, 33.0f * sc, &q);   /* (x 64 at full size) */
            SetQuadUv2(0, v[id == -1 - XR_BATTLE ? 3 : id & 3], 513.0f, 33.0f, 1, &q);
            AdvEasyDrawTextureS(1, alpha | col, &q, 0.5f, 1, PM_FTOU(fade));
        }
    }
    FlushPlate();
    DisplayTitleBg();
    if (!ex.on) pc_whatsnew_button(flag ? fade / 255.0f : 1.0f);   /* WHAT'S NEW in the top corner, faded with the rows */
}

/* ---------------------------------------------------------------- mouse */
static MouseTake mt;                    /* the pointer (game 2D px) and what it did */

static void title_version(void);

/* Adv_BioCvTitle, every frame before its mode's work */
int pc_title_root(void) { return AdvWork.Mode == 9 && !ex.on; }   /* the title's first menu: nothing to go back to (touch_glue.c) */
void pc_title_mouse_active(int on)
{
    if (ex.pending >= 0 && AdvWork.Mode == 8) { ex.on = ex.pending; ex.pending = -1; }   /* EXTRA in or out, as the menu fades in */
    g_menu_mouse.active = on;
    title_version();
}

void menu_mouse_take(MouseTake* t)
{
    int x = g_menu_mouse.x, y = g_menu_mouse.y;
    t->left = __atomic_exchange_n(&g_menu_mouse.left, 0, __ATOMIC_RELAXED);
    t->right = __atomic_exchange_n(&g_menu_mouse.right, 0, __ATOMIC_RELAXED);
    t->wheel = __atomic_exchange_n(&g_menu_mouse.wheel, 0, __ATOMIC_RELAXED);
    t->pinch = __atomic_exchange_n(&g_menu_mouse.pinch, 0, __ATOMIC_RELAXED);
    __atomic_exchange_n(&g_menu_mouse.left_up, 0, __ATOMIC_RELAXED);
    __atomic_exchange_n(&g_menu_mouse.swipe, 0, __ATOMIC_RELAXED);
    t->drag = __atomic_exchange_n(&g_menu_mouse.drag, 0, __ATOMIC_RELAXED) && t->left;
    {   /* a finger's scroll in rows, and what this screen wants of a finger */
        float h = t->row_h > 0 ? t->row_h : 22;
        t->dy += __atomic_exchange_n(&g_menu_mouse.scroll, 0, __ATOMIC_RELAXED) / 16.0f;
        t->rows = (int)(t->dy / h);
        t->dy -= t->rows * h;
        g_menu_mouse.hdrag = t->hdrag;
        for (int i = 0; i < 4; i++) g_menu_mouse.grab[i] = t->grab[i];
    }
    t->moved = (x != t->px || y != t->py) && t->seen;
    t->px = x; t->py = y; t->seen = 1;
    t->x = x / 16.0f; t->y = y / 16.0f;
    if (!menu_mouse_on()) t->left = t->right = t->wheel = t->moved = t->pinch = t->rows = t->drag = 0;
}

/* the menu fades out, then in again with (1) or without (0) the EXTRA submenu */
static void ex_switch(int on)
{
    ADV_WORK* ap = &AdvWork;
    ex.pending = on;
    if (!on) ap->Cursor[0] = ex.main_row;
    ap->NextMode = 8;
    ap->Mode = 10;
}

/* mode 30 instead of the lobby: a screen of ours (br_screen, im_screen), as CheckButton opens MULTIPLAYER's */
static void to_screen(int* screen)
{
    ADV_WORK* ap = &AdvWork;
    ap->LastLevel = 0;
    ap->NextMode = 30;
    ap->Mode = 10;
    *screen = 1;
}

/* the EXTRA submenu (level 0 while ex.on): up/down (wrapping, as the difficulty screen), hover, confirm or a click, cancel
   or a right click back to the menu; the keys it reads are taken from the pad so CheckButton does nothing with them */
static void extra_input(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int ok = BTN_START | AdvGetOkButton(), cancel = AdvGetCancelButton();
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    int hit = -1, i;
    for (i = 0; i < ex.n; i++)
        if (mt.x >= 140 && mt.x < 500 && mt.y >= ex_row_y(i) && mt.y < ex_row_y(i) + ex_row_h()) hit = i;
    Pad[ap->PortId].press &= ~(ok | cancel | BTN_UP | BTN_DOWN);
    Pad[ap->PortId].Rept &= ~(BTN_UP | BTN_DOWN);
    if (hit >= 0 && (mt.moved || mt.left) && hit != ex.cur) { ex.cur = hit; CallSystemSe(0, 2); }
    if ((mt.left && hit >= 0) || (press & ok)) {
        switch (ex.row[ex.cur]) {
        case XR_BIORAND:   /* the native randomizer's screen (both menu styles: a row screen) */
            pc_brn_menu_open();
            to_screen(&nb_screen);
            CallSystemSe(0, 3);
            break;
        case XR_BIORAND_LEGACY:   /* BioRand's program, as BIORAND was (the new menu: GAME SETUP with Game Type BioRand, on its BIORAND category) */
            if (g_new_menu) { pc_game_setup_open(1); to_screen(&gs_screen); }
            else to_screen(&br_screen);
            CallSystemSe(0, 3);
            break;
        case XR_IMPORT: to_screen(&im_screen); CallSystemSe(0, 3); break;
        default:   /* BATTLE GAME, as CheckButton's ModeCommandId 3 */
            ap->AppMode = 1;
            ap->FromTitle = 3;
            ap->LastLevel = 0;
            sys->gm_mode = 3;
            TitleCall(ap->PortId, 6);
            break;
        }
    } else if (mt.right || (press & cancel)) { ex_switch(0); CallSystemSe(0, 0); }
    else if ((rept & (BTN_UP | BTN_DOWN)) && ex.n > 1) {
        ex.cur = (ex.cur + ((rept & BTN_UP) ? ex.n - 1 : 1)) % ex.n;
        CallSystemSe(0, 2);
    }
}

/* CheckButton (before it reads the pad): hovering a row moves the cursor to it, a click on it
   confirms (as Start), a right click cancels. Level 0 the game modes (or EXTRA's), 1 the difficulty,
   2 the extra games (not reached in the US menu). */
void pc_title_mouse(int level, int flag)
{
    ADV_WORK* ap = &AdvWork;
    int hit = -1, i, n = ap->CursorMax[level];
    if (level == 0) menu_choice_apply();   /* Menu Style Legacy switched (menu_layout.h): here, with no menu of ours or OPTION open */
    if (level == 0 && (sys->ss_flg & 0x40)) {   /* RECVX_HELP_CHECK=1: every help text measured once, in this language (ui_rows.c) */
        static int checked;
        void ui_rows_help_check(void);
        if (!checked && getenv("RECVX_HELP_CHECK")) ui_rows_help_check();
        checked = 1;
    }
    menu_mouse_take(&mt);
    if (level == 0 && !ex.on && (hb_screen = hub_title_go())) {   /* the co-op hub's game (or a game from the hub): started at once */
        to_screen(&hb_screen);
        return;
    }
    if (level == 0 && !ex.on && g_new_menu && g_coop.state == COOP_OFF && (i = hub_pending()) >= 0) {   /* the hub's CREATE GAME or an
                                                       accepted invite: MULTIPLAYER's lobby as its host at once (HOST GAME's path),
                                                       Listing as chosen there; a handoff: the JOIN with the host's room (hub_join_take) */
        static int host_screen;   /* (mode 30 with no screen of ours set: the lobby) */
        nm_hub_host = i == HUB_LEAVE_HOST ? 1 : 2;
        to_screen(&host_screen);
        return;
    }
    if (level == 0 && coop_biorand_offer(NULL)) {   /* a co-op guest (F3, --coop-join): the host's BioRand seed, offered on the
                                                       BIORAND screen as from its row (the lobby opens it itself: pc_lobby);
                                                       the new menu: the lobby, which offers it (GENERATE) */
        static int lobby_screen;   /* (mode 30 with no screen of ours set: the lobby) */
        to_screen(g_new_menu ? &lobby_screen : &br_screen);
        return;
    }
    if (level == 0 && !ex.on && g_coop.state == COOP_OFF && pc_update_menu_offer()) {   /* a newer release to install (net/update.h) */
        to_screen(&up_screen);
        return;
    }
    if (level == 0 && !ex.on && g_coop.state == COOP_OFF && pc_bench_offer()) {   /* the benchmark (its result), Recommended Settings */
        to_screen(&bm_screen);
        return;
    }
    if (level == 0 && !ex.on && g_coop.state == COOP_OFF && pc_chd_menu_offer()) {   /* the disc a CHD: an ISO offered (import/chd.h) */
        to_screen(&cv_screen);
        return;
    }
    if (level == 0 && !ex.on && g_coop.state == COOP_OFF && pc_import_update_offer()) {   /* imports older than import_versions (import.h) */
        to_screen(&iu_screen);
        return;
    }
    if (level == 0 && ex.on) { extra_input(); return; }
    if (level == 0) {   /* WHAT'S NEW: its corner button (hover, a click) or Triangle */
        ui_device(Pad[ap->PortId].press, mt.moved || mt.left || mt.right || mt.wheel);
        if (pc_whatsnew_title(&mt, Pad[ap->PortId].press)) {
            Pad[ap->PortId].press = 0;
            to_screen(&wn_screen);
            CallSystemSe(0, 3);
            return;
        }
    }
    for (i = 0; i < n; i++) {
        float x0, y0, w;
        if (level == 0) { x0 = 140; w = 360; y0 = title_row_y(i, n); }
        else if (level == 1) { x0 = 224; w = 193; y0 = 304.0f + 32.0f * i; }   /* DisplayNewGamePlate, DisplayExtraGamePlate */
        else { x0 = 64.0f + 256.0f * i; w = 256; y0 = 352; }
        if (mt.x >= x0 && mt.x < x0 + w && mt.y >= y0 && mt.y < y0 + (level == 0 ? title_row_h(n) : 32)) hit = i;
    }
    if (hit >= 0 && (!ap->CursorFlag[level][hit] || (level == 0 && hit == 0 && !flag))) hit = -1;   /* not selectable now */
    if (hit >= 0 && (mt.moved || mt.left) && hit != ap->Cursor[level]) {
        ap->Cursor[level] = hit;
        CallSystemSe(0, 2);
    }
    if (mt.left && hit >= 0) Pad[ap->PortId].press |= BTN_START;
    else if (mt.right) Pad[ap->PortId].press |= AdvGetCancelButton();
    if (level == 0 && g_new_menu && ap->ModeCommandId[(int)ap->Cursor[0]] == 1 && (Pad[ap->PortId].press & (BTN_START | AdvGetOkButton()))) {
        Pad[ap->PortId].press &= ~(BTN_START | AdvGetOkButton());   /* NEW GAME: GAME SETUP (setup_glue.c), not the difficulty menu */
        pc_game_setup_open(0);
        to_screen(&gs_screen);
        CallSystemSe(0, 3);
        return;
    }
    if (level == 0 && ap->ModeCommandId[(int)ap->Cursor[0]] >= TITLE_EXTRA && (Pad[ap->PortId].press & (BTN_START | AdvGetOkButton()))) {
        Pad[ap->PortId].press &= ~(BTN_START | AdvGetOkButton());
        if (ap->ModeCommandId[(int)ap->Cursor[0]] == TITLE_EXIT) { qt.sel = 1; to_screen(&qt_screen); }   /* EXIT: its question */
        else { ex.cur = 0; ex_switch(1); }   /* EXTRA: its submenu */
        CallSystemSe(0, 3);
    }
}

/* EXIT's question (mode 30, as the update dialog): the title picture darkened under RETURN TO TITLE's box
   (options_glue.c pc_ui_dialog), NO preselected; left/right (or hover) choose, confirm or a click answers, cancel or
   a right click is NO. YES closes the game as the window's close button does (host.c host_quit: recvx.ini written if
   a setting is still to be saved, co-op's goodbye to a partner). 1 back to the menu. */
#define QT_TEXT "Quit the game?"
static int quit_menu(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    float y0, y1;
    int hit, r = 0;
    pc_ui_dialog_place(QT_TEXT, NULL, 0.55f, 0, 0, &y0, &y1);
    menu_mouse_take(&mt);
    if (press || rept || mt.left || mt.right || mt.moved) StopAdvScreenSaver(0);
    hit = pc_ui_dialog_hit(y1, "YES", "NO", 0, mt.x, mt.y);
    if (!qt.going && hit >= 0 && (mt.moved || mt.left) && hit != qt.sel) { qt.sel = hit; CallSystemSe(0, 2); }   /* (and a tap answers at once, as the other questions) */
    if (qt.going) ;   /* (the window closes) */
    else if (rept & (BTN_LEFT | BTN_RIGHT)) { qt.sel ^= 1; CallSystemSe(0, 2); }
    else if ((mt.left && hit >= 0) || (press & (BTN_START | AdvGetOkButton()))) {
        CallSystemSe(0, qt.sel ? 0 : 3);
        if (qt.sel) r = 1;
        else { qt.going = 1; host_log("title: EXIT, the game closes\n"); host_quit(); }
    } else if (mt.right || (press & AdvGetCancelButton())) { CallSystemSe(0, 0); r = 1; }
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, as the lobby */
    rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    pc_ui_dialog(y0, y1, 0.303f, QT_TEXT, NULL, 0.55f, 0, 0, "YES", "NO", qt.sel, 0);
    AdvEasySetTextureList(0);   /* the title's texture list again (the font set its own) */
    return r;
}

/* ---------------------------------------------------------------- previews */
/* Two models: ours (slot 0) and the partner's (slot 1), each a player part file loaded with
   bhReadPlayerData into buffers of its own (as coop_glue.c does for the partner in game) and,
   for an enemy/NPC model, the display actor of the same slot (actor_glue.c) posed from it. The
   actor slots are free at the title (co-op uses them only in game). The bodies have no hands: in
   game they are the weapon's pieces linked to hand nodes 9 and 13 (sys->obwp[0..1]), unarmed those
   of weapon file 0 (bhReadWeaponData). Here the pieces of the character the model is (appear_voice:
   the cast their own, other men Chris's, women Claire's), on a display actor where its hands are
   (actor_pose moves the hand nodes there) and it has none of its own (the story cast). */
typedef struct Preview {
    BH_PWORK w;
    O_WRK obj[3];                       /* [0], [1]: right/left hand, [2]: Claire's hair / Wesker's piece, as sys->obwp[0..2] */
    int chr, file, hands;               /* "You appear as" shown; part file - 10 loaded; whose hands (-1 none) */
    int tex_gone;
    int fail_chr, fails;                /* a choice whose part file could not be read: tried again after a pause */
    unsigned int fail_at;
    unsigned char exw[128], hdw[128];
} Preview;
static Preview pv[2] = { { .chr = -1, .file = -1, .hands = -1, .fail_chr = -1 }, { .chr = -1, .file = -1, .hands = -1, .fail_chr = -1 } };
static struct {
    unsigned char mdl[131072], bmt[393216], mth[12288], zmt[8192], etc[32768];
    unsigned char wr[32768], wl[32768], wmt[65536];   /* the hands (sys->wrmdlp, wlmdlp, plwmtp) */
    unsigned char hair0[0x4000], hair3[0x1000];
} pvb[2] __attribute__((aligned(64)));
static unsigned char pv_file[1 << 21] __attribute__((aligned(64)));

static void pv_hands_drop(Preview* p)
{
    int i;
    for (i = 0; i < 2; i++) {
        ML_WORK* m = p->obj[i].mlwP;
        if (!p->tex_gone && m && m->texP && (m->flg & 0x200)) njReleaseTexture(m->texP);
        memset(&p->obj[i], 0, sizeof(p->obj[i]));
    }
    p->hands = -1;
}

static void pv_release(Preview* p, int k)
{
    int i;
    if (!p->tex_gone)
        for (i = 0; i < p->w.mdl_n; i++)
            if (p->w.mdl[i].texP) njReleaseTexture(p->w.mdl[i].texP);
    pv_hands_drop(p);
    if (!p->tex_gone && p->w.mdl_n) bhGarbageTexture(NULL, 0);
    actor_set(k, -1);
    memset(&p->w, 0, sizeof(p->w));
    memset(p->obj, 0, sizeof(p->obj));
    p->chr = p->file = -1;
    p->tex_gone = 0;
}

static void pv_failed(Preview* p, int chr)
{
    p->fails = chr == p->fail_chr ? p->fails + 1 : 1;
    p->fail_chr = chr;
    p->fail_at = net_ms();
}

/* the hand pieces of player character c (weapon file 0's, as the game loads them unarmed) on slot k's model */
static void pv_hands(Preview* p, int k, int c)
{
    int i;
    if (c == p->hands) return;
    pv_hands_drop(p);
    bhGarbageTexture(NULL, 0);
    for (i = 0; i < 2; i++) p->obj[i].mlwP = p->obj[i].mdl;   /* (the loader releases this one's textures: none) */
    if (!afs_read(sys->sys_partid, c * 30 + 20, pv_file, sizeof(pv_file))) { host_log("lobby: cannot read weapon file %d\n", c * 30 + 20); return; }
    player_weapon_read(&p->w, p->obj, 0, pv_file, pvb[k].wr, pvb[k].wl, pvb[k].wmt);   /* (actor_glue.c) */
    p->hands = c;
}

/* "You appear as" chr (g_coop.chr) for preview slot k; `played`: the character "as played" means */
static void pv_set(int k, int chr, int played)
{
    Preview* p = &pv[k];
    int file = chr == 0 ? played : appear_file(chr) >= 0 ? appear_file(chr) : played & 3, i, ok = 1;
    if (chr == p->chr && (chr < 0 || file == p->file)) return;   /* (the same entry as another character: its file) */
    if (chr < 0) { pv_release(p, k); return; }
    if (chr == p->fail_chr && net_ms() - p->fail_at < (1000u << (p->fails < 5 ? p->fails : 5))) return;   /* 2, 4 .. 32 s */
    if (file != p->file) {
        pv_release(p, k);
        if (!afs_read(sys->sys_partid, file + 10, pv_file, sizeof(pv_file))) { host_log("lobby: cannot read part file %d\n", file + 10); pv_failed(p, chr); return; }
        memset(&pvb[k], 0, sizeof(pvb[k]) - sizeof(pvb[k].hair0) - sizeof(pvb[k].hair3));
        player_model_read(&p->w, pv_file, pvb[k].mdl, pvb[k].bmt, pvb[k].mth, pvb[k].zmt);   /* (actor_glue.c) */
        for (i = 0; i < p->w.mdl_n; i++) ok &= p->w.mdl[i].owP != NULL;
        if (!p->w.mdl_n || !ok) { host_log("lobby: part file %d did not load\n", file + 10); pv_release(p, k); pv_failed(p, chr); return; }
        p->w.flg = 0x119;
        p->w.mdflg = 0x20;
        p->w.exp0 = p->exw; p->w.exp1 = p->hdw; p->w.exp3 = pvb[k].etc;
        p->w.mtx = (float(*)[16])p->w.mtxbuf;
        p->w.sx = p->w.sy = p->w.sz = p->w.sxb = p->w.syb = p->w.szb = 1.0f;
        p->w.mtn_tp = (unsigned char*)PlyFlip;
        p->w.mlwP->owP[7].flg |= 0x8;   /* as bhSetPlayer */
        p->w.mlwP->owP[11].flg |= 0x8;
        p->w.mtn_no = p->w.mnwP && p->w.mnwP[42].datP ? 42 : 0;   /* standing (PlMtnAct, as bhSetPlayer) */
        p->file = file;
    }
    p->chr = chr;
    p->fail_chr = -1;
    p->fails = 0;
    if (actor_set(k, appear_actor(chr))) p->obj[2].flg = 0;   /* no hair on another model */
    else player_hair(p->obj, &p->w, file & 3, pvb[k].hair0, pvb[k].hair3);   /* Claire's hair simulates in work of its own */
    pv_hands(p, k, appear_voice(chr) >= 0 ? appear_voice(chr) : file & 3);
    host_log("lobby: preview %d shows %s\n", k, appear_actor(chr) >= 0 ? appear_name(chr) : "a player model");
}

static void pv_pose(int k, float x, int ay)
{
    Preview* p = &pv[k];
    O_WRK* op = &p->obj[2];
    int i;
    if (p->file < 0) return;
    p->w.px = x; p->w.py = 0; p->w.pz = 0;
    p->w.ax = p->w.az = 0; p->w.ay = ay;
    if (p->w.mnwP && p->w.mnwP[p->w.mtn_no].datP) bhSetMotion(&p->w, 65536, 0, NULL);
    bhCalcModel(&p->w);
    if (op->flg & 0x1) {
        njCalcPoint(&p->w.mlwP->owP[op->lkono].mtx, (NJS_POINT3*)&op->lox, (NJS_POINT3*)&op->px);
        if (op->id == 1211) bhObjClpn(op);
        bhCalcModel((BH_PWORK*)op);
    }
    if (actor_shown(k)) actor_pose(k, &p->w);   /* (moves hand nodes 9 and 13 to the model's hands) */
    for (i = 0; i < 2; i++)
        if ((p->obj[i].flg & 0x1) && p->obj[i].mlwP && p->obj[i].mlwP->objP) bhCalcModel((BH_PWORK*)&p->obj[i]);
}

static void pv_draw(int k)
{
    Preview* p = &pv[k];
    O_WRK* op;
    if (p->file < 0) return;
    if (actor_shown(k)) actor_draw(k);
    else bhPutModel(&p->w);
    for (op = p->obj; op < p->obj + 3; op++)   /* hands (on a display actor where it has none), hair (not there) */
        if ((op->flg & 0x1) && op->mlwP && op->mlwP->objP && (!actor_shown(k) || actor_hand_free(k, op->lkono))) bhPutModel((BH_PWORK*)op);
}

/* the model shown in slot k (the display actor, or the player model) */
static BH_PWORK* pv_shown(int k) { return actor_shown(k) && actor_work(k) ? actor_work(k) : &pv[k].w; }

/* the top of the posed model (world y), 0 when nothing is shown */
static float pv_top(int k)
{
    BH_PWORK* w = pv_shown(k);
    ML_WORK* m = w->mlwP;   /* the model bhPutModel draws */
    float top = 0;
    int i;
    if (pv[k].file < 0 || !m || !m->owP || !m->objP) return 0;
    for (i = 0; i < (int)m->obj_num; i++) if (m->owP[i].mtx[13] > top) top = m->owP[i].mtx[13];
    return top;
}

/* above the model's top: where its name goes (game 2D px) */
static NJS_POINT2 pv_head(int k)
{
    NJS_POINT3 h = { pv[k].w.px, pv_top(k) + 2.0f, pv[k].w.pz };
    NJS_POINT2 s;
    njProjectScreen((NJS_MATRIX*)cam.mtx, &h, &s);
    s.x -= 1728.0f; s.y -= 1808.0f;
    return s;
}

/* the scene: the camera looks along -z at models standing at the origin's height, lit as in a
   studio (studio_light); cam.mtx is the view while it is drawn */
/* the camera stands back for a tall model: the taller one of both spans y 110..370 */
static float cam_z = 34.0f;
#define CAM_Y (cam_z * 0.26f)
#define CAM_Z cam_z
static NJS_MATRIX view;
static float (*cam_keep)[16];           /* the game's view (none before a game ran) */

static float screen_to_world_x(float sx) { return (sx - 320.0f) * CAM_Z / 500.0f / 1.174f; }

/* a studio light: an ambient, a warm key from the upper left front, a cool fill from the right and a
   rim from behind above, as point lights far off (no falloff). The light count is set: the boot
   value (6) is more than the chunk lighting masks (ps2_NinjaCnk.c njCnkCvVnPs2: mask[0..4]), which
   left the models lit by the ambient alone (the game sets its count in each room: light.c). No fog:
   the title has none (adv.c) */
static void studio_light(void)
{
    static const float pos[3][3] = { { -200, 250, 250 }, { 250, 60, 200 }, { 60, 250, -300 } };
    static const float c[3][3] = { { 0.85f, 0.82f, 0.76f }, { 0.28f, 0.31f, 0.38f }, { 0.35f, 0.35f, 0.38f } }, amb = 0.3f;
    int i;
    njCnkSetEasyMultiLight(3);
    njCnkSetSimpleMultiLight(3);
    njCnkSetEasyMultiAmbient(amb, amb, amb * 1.05f);
    njCnkSetSimpleMultiAmbient(amb, amb, amb * 1.05f);
    for (i = 0; i < 3; i++) {
        njCnkSetEasyMultiLightPoint(i + 1, pos[i][0], pos[i][1], pos[i][2]);
        njCnkSetEasyMultiLightRange(i + 1, 4000.0f, 4000.0f);
        njCnkSetEasyMultiLightColor(i + 1, c[i][0], c[i][1], c[i][2]);
        njCnkSetSimpleMultiLightPoint(i + 1, pos[i][0], pos[i][1], pos[i][2]);
        njCnkSetSimpleMultiLightRange(i + 1, 4000.0f, 4000.0f);
        njCnkSetSimpleMultiLightColor(i + 1, c[i][0], c[i][1], c[i][2]);
    }
    /* the single light models (draw_tp 2, 3): the key */
    njCnkSetEasyLightColor(c[0][0], c[0][1], c[0][2]);
    njCnkSetEasyLightIntensity(1.0f, amb);
    njCnkSetEasyLight(0.5f, -0.6f, -0.62f);
    njCnkSetSimpleLightColor(c[0][0], c[0][1], c[0][2]);
    njCnkSetSimpleLightIntensity(1.0f, amb);
    njCnkSetSimpleLight(0.5f, -0.6f, -0.62f);
}

/* The co-op hub's locker (pc_hub_look_*, below) draws the picker inside a game, over PAUSE: whatever the scene changes is
   the game's state there (the room's screen, aspect, 3D flags and lights), so it is kept here and put back by scene_end,
   and the hub's room draws unchanged once the pause closes. At the title nothing is kept (as before: nothing to keep). */
static int pv_hub;                      /* the picker is the hub's locker: our preview in slot 1 (slot 0 is our player's look) */
extern CNK_LIGHT NaCnkLightEs, NaCnkLightEm[6], NaCnkLightSs, NaCnkLightSm[6];
extern CNK_LIGHTING NaCnkLighting[4];
extern unsigned int Ps2_njControl3D_flag;
extern VU1_COLOR NaCnkAmbientFunctionEm, NaCnkAmbientFunctionSm, NaCnkAmbientEs, NaCnkAmbientEm, NaCnkAmbientSs, NaCnkAmbientSm;
static struct {
    NJS_SCREEN sc;
    float aw, ah;
    unsigned int c3d;
    CNK_LIGHT es, em[6], ss, sm[6];
    CNK_LIGHTING lt[4];
    VU1_COLOR afe, afs, aes, aem, ass, asm_;
} scene_keep;

static void scene_begin(void)
{
    NJS_SCREEN sc = { 500.0f, 640.0f, 480.0f, 320.0f, 240.0f };
    if (pv_hub) {
        scene_keep.sc = _nj_screen_;
        scene_keep.aw = fNaViwAspectW; scene_keep.ah = fNaViwAspectH;
        scene_keep.c3d = Ps2_njControl3D_flag;
        scene_keep.es = NaCnkLightEs; scene_keep.ss = NaCnkLightSs;
        memcpy(scene_keep.em, NaCnkLightEm, sizeof(scene_keep.em));
        memcpy(scene_keep.sm, NaCnkLightSm, sizeof(scene_keep.sm));
        memcpy(scene_keep.lt, NaCnkLighting, sizeof(scene_keep.lt));
        scene_keep.afe = NaCnkAmbientFunctionEm; scene_keep.afs = NaCnkAmbientFunctionSm;
        scene_keep.aes = NaCnkAmbientEs; scene_keep.aem = NaCnkAmbientEm; scene_keep.ass = NaCnkAmbientSs; scene_keep.asm_ = NaCnkAmbientSm;
    }
    cam_keep = cam.mtx;
    cam.mtx = (float(*)[16])&view;   /* bhPutModel draws with cam.mtx */
    njSetScreen(&sc);
    njSetAspect(1.174f, 1.0f);
    njSetMatrix(NULL, cmat);
    njTranslate(NULL, 0, -CAM_Y, -CAM_Z);
    njGetMatrix(cam.mtx);
    njControl3D(0);
    studio_light();
    njSetMatrix(NULL, cam.mtx);
    njCnkSetEasyMultiLightMatrices();
    njCnkSetSimpleMultiLightMatrices();
}

static void scene_end(void)
{
    cam.mtx = cam_keep;
    if (cam.mtx) njSetMatrix(NULL, cam.mtx);
    if (!pv_hub) return;
    njSetScreen(&scene_keep.sc);   /* (its derived state too: the screen matrix, the VU1's projection and offset) */
    njSetAspect(scene_keep.aw, scene_keep.ah);
    njControl3D(scene_keep.c3d);
    NaCnkLightEs = scene_keep.es; NaCnkLightSs = scene_keep.ss;
    memcpy(NaCnkLightEm, scene_keep.em, sizeof(scene_keep.em));
    memcpy(NaCnkLightSm, scene_keep.sm, sizeof(scene_keep.sm));
    memcpy(NaCnkLighting, scene_keep.lt, sizeof(scene_keep.lt));
    NaCnkAmbientFunctionEm = scene_keep.afe; NaCnkAmbientFunctionSm = scene_keep.afs;
    NaCnkAmbientEs = scene_keep.aes; NaCnkAmbientEm = scene_keep.aem; NaCnkAmbientSs = scene_keep.ass; NaCnkAmbientSm = scene_keep.asm_;
}

/* njReleaseTextureAll took everything (ps2_NaTextureFunction.c) */
void pc_hub_look_close(void);
void pc_lobby_textures_released(void)
{
    int k;
    actor_textures_released();
    font_state = 0;   /* the game's own: whoever loads it next releases it */
    for (k = 0; k < 2; k++) {   /* forget them; the lobby loads them again when it is still open */
        pv[k].tex_gone = 1;
        pv_release(&pv[k], k);
    }
    pc_hub_look_close();   /* (the hub's locker: a soft reset from it; nothing of it is left for the title) */
}

/* ---------------------------------------------------------------- saves */
typedef struct SaveInfo { int slot, ply_id, stg, rom, gm_mode, count; } SaveInfo;
static SaveInfo* saves;   /* the valid ones by slot (lobby.h: the cards' 0..29 or native save number - 1) */
static int n_saves;
static unsigned char save_buf[LOBBY_SAVE_BYTES];   /* the host's chosen save, read when the game starts */

/* read when the lobby opens (and when a chosen save cannot be read): no save is written at the title */
static void scan_saves(void)
{
    static unsigned char b[LOBBY_SAVE_BYTES];
    LobbySave* l;
    int i, n = lobby_save_list(&l);
    free(saves);
    saves = n ? malloc(sizeof(SaveInfo) * n) : NULL;   /* n <= SAVESTORE_MAX */
    n_saves = 0;
    for (i = 0; saves && i < n; i++) {
        const SAVEFILE* sf = (const SAVEFILE*)b;
        SaveInfo* s = &saves[n_saves];
        if (!lobby_read_listed(&l[i], b)) continue;
        s->slot = l[i].slot; s->ply_id = sf->ply_id & 3; s->stg = sf->stg_no; s->rom = sf->rom_no; s->gm_mode = sf->gm_mode; s->count = sf->save_ct;
        n_saves++;
    }
    free(l);
}

/* the index in saves of a slot, -1 none */
static int save_at(int slot)
{
    int lo = 0, hi = n_saves - 1;
    while (lo <= hi) {
        int m = lo + (hi - lo) / 2;
        if (saves[m].slot == slot) return m;
        if (saves[m].slot < slot) lo = m + 1; else hi = m - 1;
    }
    return -1;
}

static const char* chr_names[] = { "Claire", "Chris", "Steve", "Wesker" };

static void save_label(char* out, int n, int slot)
{
    int i = save_at(slot);
    if (i < 0) { snprintf(out, n, tr("Save %02d"), slot + 1); return; }
    snprintf(out, n, tr("Save %02d: %s %d-%02d"), slot + 1, chr_names[saves[i].ply_id], saves[i].stg, saves[i].rom);
}

/* the choices as lists: host START WITH: 0..2 new game, 3 + slot; joining ITEMS FROM: saved with the host, new, slot */
static int start_valid(int v) { return v >= 0 && (v < 3 || save_at(v - 3) >= 0); }
static int items_valid(int v) { return v == COOP_ITEMS_HOST || v == COOP_ITEMS_NEW || (v >= 0 && save_at(v) >= 0); }

/* the next choice in that list: the fixed ones first .. first + nfixed - 1, then base + each save's slot */
static int step_choice(int v, int dir, int first, int nfixed, int base)
{
    int n = nfixed + n_saves, k = v - base >= 0 ? save_at(v - base) : -1;
    int i = v >= first && v < first + nfixed ? v - first : k >= 0 ? nfixed + k : dir > 0 ? -1 : n;
    i = (i + dir + n) % n;
    return i < nfixed ? first + i : base + saves[i - nfixed].slot;
}

static void start_label(char* out, int n, int v)
{
    static const char* diff[] = { "New Game: Normal", "New Game: Easy", "New Game: Very Easy" };
    if (v < 3) snprintf(out, n, "%s", diff[v < 0 ? 0 : v]);
    else save_label(out, n, v - 3);
}

static void items_label(char* out, int n, int v)
{
    if (v == COOP_ITEMS_HOST)   /* the host says whether it has them once we are in its lobby */
        snprintf(out, n, tr("Saved with the host%s"), g_coop.state == COOP_OFF || g_coop.host || g_coop.peer_rec < 0 ? ""
                 : g_coop.peer_rec == REC_HAVE ? " (available)" : g_coop.peer_rec == REC_OFF ? " (host: off)" : " (none)");
    else if (v < 0) snprintf(out, n, tr("New inventory"));
    else save_label(out, n, v);
}

/* ---------------------------------------------------------------- font */
/* The title runs without the game's font (sys->ef_tlist: the boot's warning screen releases all
   textures; the option menu loads it for itself, as here). Loaded while the lobby is open. */
static unsigned char font_file[3 << 20] __attribute__((aligned(64)));

static void font_load(void)
{
    int n;
    if (sys->ss_flg & 0x40) return;
    n = GetInsideFileSize(sys->sys_partid, 1);
    if (n <= 0 || n > (int)sizeof(font_file)) { host_log("lobby: font file of %d bytes\n", n); return; }
    RequestReadInsideFile(sys->sys_partid, 1, font_file);
    font_state = 1;
}

static int font_ready(void)
{
    if (font_state == 1 && GetReadFileStatus() == 0) {
        bhSetFontTexture(font_file);
        font_state = 2;
    }
    return (sys->ss_flg & 0x40) != 0;
}

static void font_release(void)
{
    if (font_state == 2 && (sys->ss_flg & 0x40)) {
        njReleaseTexture(&sys->ef_tlist);
        bhGarbageTexture(NULL, 0);
        sys->ss_flg &= ~0x40;
    }
    font_state = 0;
}

/* The installed and the newest version at the bottom right of the title's 4:3 picture, below
   the copyright, in the game's font (title_version): Adv_BioCvTitle modes 4..17 (PRESS START, the menus and
   the title's fades; not the lobby, 30). The font as the lobby has it, its file read at once (the
   game's file reader stays free) and kept; released when the title ends (lobby_close). */
static void title_font(void)
{
    static int have, have_lang;   /* font_file holds the font: 1; -1 it cannot be read; of which language (lang.h) */
    if (!(sys->ss_flg & 0x40) && !font_state) {
        if (have_lang != g_lang) { have = 0; have_lang = g_lang; }
        if (!have) have = afs_read(sys->sys_partid, 1, font_file, sizeof(font_file)) ? 1 : -1;
        if (have < 0) return;
        bhSetFontTexture(font_file);
        font_state = 2;
    }
    font_ok = (sys->ss_flg & 0x40) != 0;
}

/* a version, its "."s at half advance (the font's "." is as wide as a digit: v0.6.9, not v0. 6. 9);
   draw 0: only the width */
static float ver_text(float x, float y, const char* s, float sc, unsigned int argb, int draw)
{
    float x0 = x, dot = text_w(".", sc);
    char c[8];
    for (int n; *s; s += n) {   /* (a character at a time: "unknown" in another language is UTF-8) */
        for (n = 1; n < 4 && (s[n] & 0xC0) == 0x80; n++) {}
        memcpy(c, s, n);
        c[n] = 0;
        if (draw) text(*s == '.' ? x - dot * 0.25f : x, y, c, sc, argb);
        x += *s == '.' ? dot * 0.5f : text_w(c, sc);
    }
    return x - x0;
}

/* Installed and newest version (net/update.h) below the copyright, right-aligned in the 4:3
   picture's corner: labels and versions each in a column. The installed one is red when a newer
   one is out; the newest "..." (asking), "unknown" (no answer) or "off" in grey. Started by RecompLauncher (no update
   check, net/update.h update_launcher): below the installed one only that RecompLauncher keeps it up to date. */
#define VER_SC 0.5f
static void title_version(void)
{
    const int rl = update_launcher();
    const char* const label[2] = { "Game Version:", rl ? "" : "Latest Version:" };
    ADV_WORK* ap = &AdvWork;
    unsigned int a = PM_FTOU(255.0f * (1.0f - ap->FadeRate) * (1.0f - ap->SaverRate)) << 24;   /* under the title's fade and screen saver */
    char newest[32];
    const char* val[2];
    unsigned int col[2];
    int st, i;
    float lw, w0, w1, x;
    if (ap->Mode < 4 || ap->Mode > 17 || a < 8u << 24) return;
    title_font();
    st = update_newest(newest, sizeof(newest));
    val[0] = update_installed();
    val[1] = rl ? tr("RecompLauncher keeps this up to date.") : st == UPD_KNOWN ? newest : st == UPD_OFF ? tr("off") : st == UPD_CHECKING ? "..." : tr("unknown");
    col[0] = st == UPD_KNOWN && upd_newer(newest, val[0]) ? 0xE04040 : 0x60D060;
    col[1] = st == UPD_KNOWN ? 0x60D060 : 0xA0A0A0;
    lw = text_w(label[0], VER_SC);   /* the longer label (in another language either), then the versions' column */
    if (text_w(label[1], VER_SC) > lw) lw = text_w(label[1], VER_SC);
    lw += text_w("  ", VER_SC);
    w0 = ver_text(0, 0, val[0], VER_SC, 0, 0);
    w1 = ver_text(0, 0, val[1], VER_SC, 0, 0);
    {   /* the column as wide as the widest it can show ("unknown"), so the block never moves when the answer comes */
        float wu = ver_text(0, 0, tr("unknown"), VER_SC, 0, 0), wm = w0 > w1 ? w0 : w1;
        x = 632 - lw - (wm > wu ? wm : wu);
    }
    for (i = 0; i < 2; i++) {
        float y = 445 + i * 14;
        text(x, y, label[i], VER_SC, a | 0xC8C8C8);
        ver_text(x + lw, y, val[i], VER_SC, a | col[i], 1);
    }
    AdvEasySetTextureList(0);   /* the title's texture list again */
}

/* ---------------------------------------------------------------- the lobby */
/* In steps (docs/COOP.md "Lobby"): 1 how to connect (Direct / Via server) and Host or Join,
   2 only that choice's rows plus the player and game rows, 3 the game rules (host: edits them,
   guest: the host's, read-only), with their pages 4 enemies and 5 extra events, step 4's page 7 the
   cutscene cast (its page 8 the "Custom" models or enemies, cast_list.c) and page 9 the enemy randomizer's "Custom" rates (rate_list.c), and step 2's
   page 6 the model list. BACK goes one step back (from a page: to its entry); from step 1 it leaves the lobby.
   The rows in display order; a gap where the group changes. */
enum { R_MODE, R_HOSTSTEP, R_JOINSTEP,
       R_SERVER, R_SRVCUSTOM, R_PORT, R_ADDR, R_PW, R_RELAY,
       R_NAME, R_CHARMODE, R_CHAR, R_CHAR2,
       R_START, R_ITEMS, R_FOLLOW, R_RULES,
       R_BIORAND, R_LOOT, R_IMP, R_TFREEZE, R_SKIPS, R_RIBBON, R_GOVER, R_HEADSHOT, R_ENEMYCTL, R_ENEMYPG, R_EVENTPG,
       R_RAND, R_VARIETY, R_RATES, R_TYPES, R_EVENTS, R_SEED, R_RSEED, R_EXTRA, R_PLACE, R_CASTPG, R_CAST, R_CASTPOOL, R_CASTCUSTOM, R_CASTENEMY, R_CASTECUSTOM, R_CASTASSIGN,
       R_VOICES, R_MOUTHS, R_QUICK, R_DETECTOR, R_EXTRAOBJ,
       R_HOST, R_GO, R_COPY, R_RCOPY, R_KICK, R_STOP, R_JOIN,
       R_BACK, R_N };
static const unsigned char row_group[] = { 0, 1, 1, 0, 0, 0, 0, 0, 0, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 7, 7, 4, 4, 4, 4, 4, 4, 4, 8, 8, 9, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
                                            5, 5, 5, 5, 5, 5, 5, 6 };
_Static_assert(sizeof(row_group) == R_N, "row_group");
enum { F_NONE, F_NAME, F_ADDR, F_PORT, F_SEED, F_SERVER, F_PW };

static struct {
    int open, row, role;                /* role 0 host, 1 join */
    int step;                           /* 1 connection and role, 2 its options, 3 game rules, 4 / 5 its pages, 6 the models, 7 the cutscene cast (from 4),
                                           8 its "Custom" models (from 7; list 2: its enemies'), 9 the enemy rates (from 4) */
    int list;
    int pick, top;                      /* the model page: the cursor's and the first shown list position (appear_at) */
    int pick_c;                         /* ... whose model it chooses: 0 "Character Model" (Same for Both) or Claire's, 1 Chris's (R_CHAR2) */
    int mode;                           /* 0 direct (P2P), 1 via a co-op server (g_coop.conn Automatic or Via server) */
    int edit;                           /* F_* being edited */
    char buf[128];
    int caret, max;
    int spin;
    int want_chr, want_ply, chr_stable; /* debounce while the model choice is cycled */
    int items_sent;                     /* the joining items handed to coop_glue.c */
    char msg[COOP_MSG_MAX];
    int msg_t;
} lb = { .items_sent = -2 };

/* the model page over the BioRand screen (pc_lobby_models): the settings row it sets; it ends next frame (mp_end); the
   lobby's state while it is up (the screen may have been offered from the lobby) */
static const Setting* mp_set;
static int mp_end;
static __typeof__(lb) mp_keep;
static PickList* mp_list;   /* ... or its caller's own list (pc_lobby_pick; mp_set is set then too) */

static int session_on(void) { return g_coop.state != COOP_OFF; }
static int hosting(void) { return session_on() && g_coop.host; }
static int joining(void) { return session_on() && !g_coop.host; }

/* the enemy options the rules show: joining, the host's (EV_EOPTS) */
static const EnemyOpts* shown_eo(void) { return lb.role ? enemy_opts() : &g_enemy_opts; }

static int row_visible(int r)
{
    int host = lb.role == 0, srv = lb.mode;
    if (r == R_BACK) return 1;
    if (lb.step == 6 || lb.step == 8 || lb.step == 9) return 0;   /* the model page, "Custom" and the rates draw their lists themselves (draw_models,
                                                                     cast_list.c, rate_list.c) */
    if (lb.step == 1) return r == R_MODE || r == R_HOSTSTEP || r == R_JOINSTEP;
    if (r == R_VARIETY || r == R_EVENTS || r == R_TYPES) return lb.step == 4 && shown_eo()->rand;   /* only the randomizer has them */
    if (r == R_RATES) return lb.step == 4 && shown_eo()->rand && shown_eo()->variety == 2;   /* ... and Custom its rates */
    if (r == R_BIORAND) return lb.step == 3 && (host ? biorand_pack() : coop_biorand() == 1);   /* the host has a pack; a guest sees it while it is on */
    if (lb.step == 3) return r == R_GOVER || r == R_HEADSHOT || r == R_ENEMYCTL || r == R_ENEMYPG || r == R_EVENTPG || ((r == R_LOOT || r == R_TFREEZE || r == R_SKIPS || r == R_RIBBON) && host) ||
                             (r == R_IMP && host && !g_coop.loot);   /* only shared loot has it */
    if (lb.step == 4) return (r >= R_RAND && r <= R_PLACE && (r != R_RSEED || host)) || r == R_CASTPG;
    if (lb.step == 7)   /* the cutscene cast: its model and assignment rows while it is on (no imported models' row: the games checked in the lists decide) */
        return r == R_CAST || r == R_VOICES || (r == R_MOUTHS && shown_eo()->voices) ||
               ((r == R_CASTPOOL || r == R_CASTASSIGN || r == R_CASTCUSTOM || r == R_CASTENEMY || r == R_CASTECUSTOM) && shown_eo()->cast &&
                (r != R_CASTCUSTOM || shown_eo()->cast_all == 2) &&
                (r != R_CASTECUSTOM || shown_eo()->cast_enemy == CAST_ENEMY_CUSTOM));
    if (lb.step == 5) return (r == R_QUICK && !biorand_next()) || r == R_DETECTOR || r == R_EXTRAOBJ;   /* BioRand has its own start inventory */
    switch (r) {
    case R_PORT: return host && !srv;
    case R_SERVER: case R_PW: case R_RELAY: return srv;   /* the co-op server (docs/SERVER.md) */
    case R_SRVCUSTOM: return srv && g_coop.server_choice == COOP_SRV_CUSTOM;   /* its address, with SERVER Custom */
    case R_ADDR: case R_ITEMS: case R_FOLLOW: case R_JOIN: return !host;
    case R_NAME: case R_CHARMODE: case R_CHAR: return 1;
    case R_CHAR2: return g_appear_per;   /* "Per Character": CLAIRE (R_CHAR) and CHRIS */
    case R_START: return host;
    case R_RULES: return host || g_coop.state == COOP_CONNECTED;   /* guest: the host's, once known */
    case R_HOST: return host && !session_on();
    case R_GO: case R_STOP: return host && hosting();
    case R_COPY: return host && hosting() && !srv;
    case R_RCOPY: return host && hosting() && srv;
    case R_KICK: return host && hosting() && (g_coop.state == COOP_CONNECTED || g_coop.state == COOP_LOST);   /* a partner is there (or was, silent) */
    default: return 0;
    }
}

/* shown, but not to be changed now */
static int row_locked(int r)
{
    switch (r) {
    case R_MODE: case R_PORT: case R_LOOT: case R_IMP: case R_ADDR: case R_RELAY: case R_SERVER: case R_SRVCUSTOM: case R_PW: return session_on();
    case R_ENEMYCTL: return lb.role != 0 || coop_session_game();   /* the host's; until its game starts */
    case R_HOSTSTEP: return joining();
    case R_JOINSTEP: return hosting();
    case R_GOVER: case R_HEADSHOT: case R_QUICK: case R_DETECTOR: case R_EXTRAOBJ: case R_EXTRA: case R_PLACE: case R_RAND: case R_VARIETY: case R_TYPES: case R_EVENTS: case R_SEED: case R_BIORAND:
    case R_CAST: case R_CASTPOOL: case R_CASTCUSTOM: case R_CASTENEMY: case R_CASTECUSTOM: case R_CASTASSIGN: case R_VOICES: return lb.role != 0;   /* the host's choice */
    case R_RCOPY: return !g_coop.room[0];
    default: return 0;
    }
}

static int row_selectable(int r) { return row_visible(r) && !row_locked(r); }

static int first_row(void)
{
    int r;
    for (r = 0; r < R_N && !row_selectable(r); r++);
    return r < R_N ? r : R_BACK;
}

/* a settings table entry by its label (one not edited through a variable the glue sees: g_config) */
static const Setting* lset(const char* label)
{
    int i;
    for (i = 0; i < g_settings_n; i++) if (!strcmp(g_settings[i].label, label)) return &g_settings[i];
    return NULL;
}

static void say(const char* m) { tr_snprintf(lb.msg, sizeof(lb.msg), "%s", m); lb.msg_t = 150; }

/* the enemy options' entries of the settings table (F1 and the OPTION pages edit the same) */
static const Setting* eset(const int* var) { return settings_of(var); }

static int allowed(int field, int c)
{
    if (field == F_PORT || field == F_SEED) return c >= '0' && c <= '9';
    if (field == F_ADDR || field == F_SERVER) return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == ':' || c == '-' || (c == '#' && field == F_ADDR);
    if (field == F_PW) return c > 32 && c < 127;
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || strchr(" -_.!?'()+", c);
}

static const char* cycle_set(int field)
{
    return field == F_PORT || field == F_SEED ? "0123456789" : field == F_ADDR || field == F_SERVER ? "0123456789.:abcdefghijklmnopqrstuvwxyz-#ABCDEFGHJKLMNPQRSTUVWXYZ"
                                                          : " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.!?'";
}

static void edit_begin(int field)
{
    lb.edit = field;
    if (field == F_NAME) { snprintf(lb.buf, sizeof(lb.buf), "%s", g_coop.name); lb.max = COOP_NAME_MAX - 1; }
    else if (field == F_ADDR) { lb.buf[0] = 0; lb.max = 79; }   /* starts empty; left empty or cancelled, the old address stays */
    else if (field == F_SEED) { snprintf(lb.buf, sizeof(lb.buf), "%d", g_enemy_opts.seed); lb.max = 5; }
    else if (field == F_SERVER) { snprintf(lb.buf, sizeof(lb.buf), "%s", g_coop.server_custom); lb.max = 79; }
    else if (field == F_PW) { snprintf(lb.buf, sizeof(lb.buf), "%s", g_coop.password); lb.max = 40; }
    else { snprintf(lb.buf, sizeof(lb.buf), "%d", g_coop.port); lb.max = 5; }
    lb.caret = (int)strlen(lb.buf);
    g_lobby_io.tail = g_lobby_io.head;   /* nothing typed before counts */
    g_lobby_io.text_on = 1;
    CallSystemSe(0, 3);
}

static void edit_end(int accept)
{
    if (accept) {
        if (lb.edit == F_NAME) {
            char* s = lb.buf;
            while (*s == ' ') s++;
            if (*s) { snprintf(g_coop.name, sizeof(g_coop.name), "%.*s", (int)sizeof(g_coop.name) - 1, s); }
        } else if (lb.edit == F_ADDR) {
            if (lb.buf[0]) snprintf(g_coop.join, sizeof(g_coop.join), "%s", lb.buf);
        } else if (lb.edit == F_SERVER) {
            snprintf(g_coop.server_custom, sizeof(g_coop.server_custom), "%s", lb.buf);   /* empty: no server */
            coop_server_apply(&g_coop);
        } else if (lb.edit == F_PW) {
            snprintf(g_coop.password, sizeof(g_coop.password), "%.63s", lb.buf);
        } else if (lb.edit == F_SEED) {
            if (lb.buf[0]) settings_set(eset(&g_enemy_opts.seed), atoi(lb.buf));   /* clamped to the table's range */
        } else {
            int port = atoi(lb.buf);
            if (port >= 1 && port <= 65535) g_coop.port = port;
        }
        lobby_settings_changed();
    }
    if (lb.edit == F_PW) rdv_wipe(lb.buf, sizeof(lb.buf));   /* the edit copy of the password */
    lb.edit = F_NONE;
    g_lobby_io.text_on = 0;
    CallSystemSe(0, accept ? 3 : 0);
}

static void edit_insert(int c)
{
    int n = (int)strlen(lb.buf);
    if (n >= lb.max || !allowed(lb.edit, c)) return;
    memmove(lb.buf + lb.caret + 1, lb.buf + lb.caret, n - lb.caret + 1);
    lb.buf[lb.caret++] = (char)c;
}

/* keyboard (typed text) and pad (up/down change the character at the caret) */
static void edit_input(unsigned int press, unsigned int rept, unsigned int ok, unsigned int cancel)
{
    while (g_lobby_io.tail != __atomic_load_n(&g_lobby_io.head, __ATOMIC_ACQUIRE)) {
        int k = g_lobby_io.keys[g_lobby_io.tail & 63], n = (int)strlen(lb.buf);
        lobby_key_done();
        if (k == LK_ENTER) { edit_end(1); return; }
        if (k == LK_ESC) { edit_end(0); return; }
        if (k == LK_BACK && lb.caret > 0) { memmove(lb.buf + lb.caret - 1, lb.buf + lb.caret, n - lb.caret + 1); lb.caret--; }
        else if (k == LK_DEL && lb.caret < n) memmove(lb.buf + lb.caret, lb.buf + lb.caret + 1, n - lb.caret);
        else if (k == LK_LEFT && lb.caret > 0) lb.caret--;
        else if (k == LK_RIGHT && lb.caret < n) lb.caret++;
        else if (k == LK_HOME) lb.caret = 0;
        else if (k == LK_END) lb.caret = n;
        else if (k >= 32 && k < 127) edit_insert(k);
    }
    if (press & ok) { edit_end(1); return; }
    if (press & cancel) { edit_end(0); return; }
    if (rept & (BTN_UP | BTN_DOWN)) {
        const char* set = cycle_set(lb.edit);
        const char* at;
        int n = (int)strlen(set), i;
        if (lb.caret == (int)strlen(lb.buf)) { if ((int)strlen(lb.buf) >= lb.max) return; lb.buf[lb.caret] = set[0]; lb.buf[lb.caret + 1] = 0; }
        at = strchr(set, lb.buf[lb.caret]);
        i = at ? (int)(at - set) : 0;
        i = (i + ((rept & BTN_UP) ? 1 : n - 1)) % n;
        lb.buf[lb.caret] = set[i];
        CallSystemSe(0, 2);
    }
    if ((rept & BTN_LEFT) && lb.caret > 0) lb.caret--;
    if ((rept & BTN_RIGHT) && lb.caret < (int)strlen(lb.buf)) lb.caret++;
}

static void change(int r, int dir)
{
    switch (r) {
    case R_MODE: lb.mode ^= 1; g_coop.conn = lb.mode ? COOP_CONN_AUTO : COOP_CONN_DIRECT; break;   /* the server's default: direct first */
    case R_RELAY: g_coop.conn = g_coop.conn == COOP_CONN_SERVER ? COOP_CONN_AUTO : COOP_CONN_SERVER; break;
    case R_SERVER: settings_step(eset(&g_coop.server_choice), dir); break;   /* "Co-op Server": EU, US, Custom, None */
    case R_LOOT: g_coop.loot ^= 1; break;
    case R_TFREEZE: g_coop.trade_freeze ^= 1; break;
    case R_IMP: g_coop.important ^= 1; break;
    case R_SKIPS: g_coop.skip_sync ^= 1; break;
    case R_GOVER: g_coop.gameover_both ^= 1; break;
    case R_HEADSHOT: settings_step(eset(&g_tps.headshots), dir); break;   /* the THIRD PERSON setting */
    case R_ENEMYCTL: g_coop.shared_enemies ^= 1; break;
    case R_QUICK: g_coop.quick_start ^= 1; break;
    case R_BIORAND: if (!biorand_toggle()) { say(biorand_locked()); CallSystemSe(0, 1); return; } break;
    case R_DETECTOR: g_coop.skip_detector ^= 1; break;
    case R_RIBBON: settings_step(lset("Free Typewriter Saves"), dir); break;   /* the GAMEPLAY setting (g_config) */
    case R_EXTRAOBJ: settings_step(lset("Extra Item Boxes and Herbs"), dir); break;   /* also a GAMEPLAY setting */
    case R_START: g_coop.start = step_choice(g_coop.start, dir, 0, 3, 3); break;
    case R_ITEMS: g_coop.items = step_choice(g_coop.items, dir, COOP_ITEMS_HOST, 2, 0); break;
    case R_FOLLOW: g_coop.follow ^= 1; break;   /* the joining player's own choice, also during a session */
    case R_CHARMODE: g_appear_per ^= 1; break;   /* "Character Models" (ENHANCED SETTINGS APPEARANCE) */
    case R_EXTRA: settings_step(eset(&g_enemy_opts.extra), dir); break;
    case R_PLACE: settings_step(eset(&g_enemy_opts.place), dir); break;
    case R_RAND: settings_step(eset(&g_enemy_opts.rand), dir); break;
    case R_VARIETY: settings_step(eset(&g_enemy_opts.variety), dir); break;
    case R_TYPES: settings_step(eset(&g_enemy_opts.types), dir); break;
    case R_EVENTS: settings_step(eset(&g_enemy_opts.events), dir); break;
    case R_CAST: settings_step(eset(&g_enemy_opts.cast), dir); break;
    case R_CASTPOOL: settings_step(eset(&g_enemy_opts.cast_all), dir); break;
    case R_CASTENEMY: settings_step(eset(&g_enemy_opts.cast_enemy), dir); break;
    case R_CASTASSIGN: settings_step(eset(&g_enemy_opts.cast_assign), dir); break;
    case R_VOICES: settings_step(eset(&g_enemy_opts.voices), dir); break;
    case R_MOUTHS: settings_step(eset(&g_voice_mouths), dir); break;   /* (each screen's own: not locked for a guest) */
    default: return;
    }
    CallSystemSe(0, 2);
    lobby_settings_changed();
}

static int has_value(int r)
{
    return r == R_MODE || r == R_RELAY || r == R_SERVER || r == R_BIORAND || r == R_LOOT || r == R_IMP || r == R_TFREEZE || r == R_SKIPS || r == R_RIBBON || r == R_GOVER || r == R_HEADSHOT || r == R_ENEMYCTL || r == R_QUICK || r == R_DETECTOR || r == R_EXTRAOBJ || r == R_START || r == R_ITEMS || r == R_FOLLOW || r == R_CHARMODE ||
           r == R_EXTRA || r == R_PLACE || r == R_RAND || r == R_VARIETY || r == R_TYPES || r == R_EVENTS || r == R_CAST || r == R_CASTPOOL || r == R_CASTENEMY || r == R_CASTASSIGN ||
           r == R_VOICES || r == R_MOUTHS;
}

/* the joining player's items for coop_glue.c (own inventory on join) */
static void hand_items(void)
{
    int v = g_coop.items, ok = coop_items_apply();
    lb.items_sent = v;
    host_log("lobby: joining with %s\n", v == COOP_ITEMS_HOST ? "the items saved with the host (new-game items if it has none)"
                                        : ok ? "the items of a save" : "the new-game items");
    if (ok) host_log("lobby: items from save file %d\n", v + 1);
}

/* the host's join address for the partner: the public one once the router mapped the port */
static void join_address(char* out, int n)
{
    PortmapStatus pm;
    portmap_status(&pm);
    if (pm.public_ip[0]) snprintf(out, n, "%s:%d#%s", pm.public_ip, pm.public_port, g_coop.code);
    else snprintf(out, n, "%s:%d#%s", pm.local_ip[0] ? pm.local_ip : "127.0.0.1", g_coop.port, g_coop.code);
}

static void step_to(int s)
{
    lb.step = s;
    lb.row = first_row();
    host_log("lobby: step %d (%s, %s)\n", s, lb.role ? "join" : "host", lb.mode ? "via server" : "direct");
    CallSystemSe(0, 3);
}

/* one step back; from the first, out of the lobby (1) */
static int back(void)
{
    CallSystemSe(0, 0);
    if (mp_set) { mp_end = 1; return 0; }   /* (BACK on the BioRand screen's model page: unchanged) */
    if (lb.step <= 1) return 1;
    if (lb.step == 6) { lb.step = 2; lb.row = lb.pick_c ? R_CHAR2 : R_CHAR; }
    else if (lb.step == 8) { lb.step = 7; lb.row = lb.list ? R_CASTECUSTOM : R_CASTCUSTOM; }
    else if (lb.step == 9) { lb.step = 4; lb.row = R_RATES; }
    else if (lb.step == 7) { lb.step = 4; lb.row = R_CASTPG; }
    else if (lb.step > 3) { lb.row = lb.step == 4 ? R_ENEMYPG : R_EVENTPG; lb.step = 3; }
    else { lb.step--; lb.row = lb.step == 2 ? R_RULES : lb.role ? R_JOINSTEP : R_HOSTSTEP; }
    if (!row_selectable(lb.row)) lb.row = first_row();
    host_log("lobby: back to step %d\n", lb.step);
    return 0;
}

/* via a server needs its address before opening or joining */
static int need_server(void)
{
    if (!lb.mode || g_coop.server[0]) return 0;
    say(g_coop.server_choice == COOP_SRV_CUSTOM ? "Enter the co-op server address first." : "Choose a co-op server first.");
    CallSystemSe(0, 1);
    lb.row = g_coop.server_choice == COOP_SRV_CUSTOM ? R_SRVCUSTOM : R_SERVER;
    return 1;
}

static void pick_open(int c);   /* the model page (below) */
static void custom_open(int list);
static void rates_open(void);

/* START from the chosen save (g_coop.start >= 3): 3 load it, 0 not now (lb.msg says why) */
static int go_save(void)
{
    static int asked = -1;   /* the save BioRand's question was shown for: START again loads it */
    int differs;
    if (!lobby_read_save(g_coop.start - 3, save_buf)) { say("Cannot read that save. Choose another."); CallSystemSe(0, 1); scan_saves(); return 0; }
    if ((differs = pc_biorand_save_differs(save_buf)) >= 2) {   /* a native run that is not here (LOAD GAME can make it again) */
        char m[COOP_MSG_MAX];
        tr_snprintf(m, sizeof(m), "%s %s", pc_biorand_ask(0), tr(differs == 3 ? "Load it from LOAD GAME first." : "It cannot be loaded."));
        say(m);
        CallSystemSe(0, 1);
        return 0;
    }
    if (differs) {   /* (biorand_glue.c, as the load screen asks) */
        if (asked != g_coop.start) {
            char m[COOP_MSG_MAX];
            asked = g_coop.start;
            tr_snprintf(m, sizeof(m), tr("%s %s START again to load."), pc_biorand_ask(0), pc_biorand_ask(1));
            say(m);
            CallSystemSe(0, 1);
            return 0;
        }
        pc_biorand_save_accept(save_buf);
    }
    asked = -1;
    host_log("lobby: starting from save file %d\n", g_coop.start - 2);
    return 3;
}

/* 0 stay, 1 back to the menu, 2 new game, 3 the chosen save */
static int activate(int r)
{
    switch (r) {
    case R_HOSTSTEP: lb.role = 0; step_to(2); return 0;
    case R_JOINSTEP: lb.role = 1; step_to(2); return 0;
    case R_RULES: step_to(3); return 0;
    case R_ENEMYPG: step_to(4); return 0;
    case R_CASTPG: step_to(7); return 0;
    case R_CASTCUSTOM: custom_open(0); return 0;
    case R_CASTECUSTOM: custom_open(2); return 0;
    case R_RATES: rates_open(); return 0;
    case R_EVENTPG: step_to(5); return 0;
    case R_CHAR: pick_open(0); return 0;
    case R_CHAR2: pick_open(1); return 0;
    case R_NAME: edit_begin(F_NAME); return 0;
    case R_PORT: edit_begin(F_PORT); return 0;
    case R_SEED: edit_begin(F_SEED); return 0;
    case R_RSEED: {
        const Setting* st = eset(&g_enemy_opts.seed);
        char m[48];
        settings_set(st, (int)((net_ms() * 2654435761u >> 8) % (unsigned)(st->hi + 1)));
        snprintf(m, sizeof(m), tr("New seed: %d"), g_enemy_opts.seed);
        say(m);
        CallSystemSe(0, 3);
        return 0;
    }
    case R_ADDR: edit_begin(F_ADDR); return 0;
    case R_SRVCUSTOM: edit_begin(F_SERVER); return 0;
    case R_PW: edit_begin(F_PW); return 0;
    case R_RCOPY:
        snprintf(g_lobby_io.clip, sizeof(g_lobby_io.clip), "%.4s-%.4s", g_coop.room, g_coop.room + 4);
        __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
        say("Room code copied.");
        CallSystemSe(0, 3);
        return 0;
    case R_HOST:
        if (need_server()) return 0;
        g_coop.request = COOP_REQ_HOST;
        CallSystemSe(0, 3);
        return 0;
    case R_JOIN:
        if (session_on()) { g_coop.request = COOP_REQ_STOP; CallSystemSe(0, 0); return 0; }
        if (need_server()) return 0;
        hand_items();
        g_coop.request = COOP_REQ_JOIN;
        CallSystemSe(0, 3);
        return 0;
    case R_STOP: g_coop.request = COOP_REQ_STOP; CallSystemSe(0, 0); return 0;
    case R_KICK: g_coop.request = COOP_REQ_KICK; say("Partner removed. They can rejoin with the same code."); CallSystemSe(0, 0); return 0;
    case R_COPY:
        join_address(g_lobby_io.clip, sizeof(g_lobby_io.clip));
        __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
        say("Join address copied.");
        CallSystemSe(0, 3);
        return 0;
    case R_GO:
        if (coop_biorand_need_pc(NULL)) { say(coop_biorand_need_pc(NULL)); CallSystemSe(0, 1); return 0; }   /* (protocol 63, as nm_start) */
        if (g_coop.start >= 3) return go_save();
        sys->gm_mode = g_coop.start;
        biorand_game(biorand_setting());   /* the rule BIORAND (a pack is checked by biorand_active) */
        host_log("lobby: starting a new game (mode %d)\n", g_coop.start);
        return 2;
    case R_BACK: return back();
    default:
        if (has_value(r)) change(r, 1);
        return 0;
    }
}

/* the rows' layout: a heading, then the rows from ROW_Y0 to the info panel (y 384) */
#define ROW_X 316.0f
#define VAL_X 410.0f
#define HEAD_Y 70.0f
#define ROW_Y0 94.0f
#define ROW_SC 0.62f
#define GAP 8.0f

static int gaps(void)
{
    int r, g = -1, n = 0;
    for (r = 0; r < R_N; r++)
        if (row_visible(r)) { n += g >= 0 && row_group[r] != g; g = row_group[r]; }
    return n;
}

/* 25 px apart, closer when the rows would reach the info panel */
static float row_h(void)
{
    int r, n = 0;
    float h;
    for (r = 0; r < R_N; r++) n += row_visible(r);
    h = (382.0f - ROW_Y0 - gaps() * GAP) / n;
    return h < 25.0f ? h : 25.0f;
}

static float row_y(int row)
{
    int r, g = -1, n = 0, k = 0;
    for (r = 0; r < row; r++)
        if (row_visible(r)) { k += g >= 0 && row_group[r] != g; g = row_group[r]; n++; }
    k += g >= 0 && row_group[row] != g;
    return ROW_Y0 + n * row_h() + k * GAP;
}

static int row_at(float x, float y)
{
    int r;
    if (x < ROW_X - 8 || x > 636) return -1;
    for (r = 0; r < R_N; r++) {
        float ry = row_y(r);
        if (row_visible(r) && y >= ry - 3 && y < ry + row_h() - 3) return r;
    }
    return -1;
}

static void row_move(int dir)
{
    int i = lb.row, k;
    for (k = 0; k < R_N; k++) {
        i = (i + dir + R_N) % R_N;
        if (row_selectable(i)) { lb.row = i; CallSystemSe(0, 2); return; }
    }
}

static const char* heading(void)
{
    static char h[64];
    if (lb.step == 1) return "HOW DO YOU WANT TO PLAY?";
    if (lb.step == 3) return lb.role ? "THE HOST'S GAME RULES" : "GAME RULES";
    if (lb.step == 6) return !g_appear_per ? "CHARACTER MODEL" : lb.pick_c ? "CHRIS'S MODEL" : "CLAIRE'S MODEL";
    if (lb.step == 7) return lb.role ? "HOST RULES - CUTSCENE CAST" : "GAME RULES - CUTSCENE CAST";
    if (lb.step == 8) return lb.list ? "GAME RULES - CUSTOM ENEMIES" : "GAME RULES - CUSTOM MODELS";
    if (lb.step == 9) return lb.role ? "HOST RULES - ENEMY RATES" : "GAME RULES - ENEMY RATES";
    if (lb.step > 3) return lb.step == 4 ? (lb.role ? "HOST RULES - RANDOMIZER" : "GAME RULES - RANDOMIZER")
                                         : (lb.role ? "HOST RULES - EXTRA EVENTS" : "GAME RULES - EXTRA EVENTS");
    snprintf(h, sizeof(h), "%s - %s", tr(lb.role ? "JOIN A GAME" : "HOST A GAME"), tr(lb.mode ? "VIA SERVER" : "DIRECT"));
    return h;
}

static void row_text(int r, char* label, char* val, int n)
{
    static const char* loots[] = { "Shared", "Individual" };
    const EnemyOpts* eo = shown_eo();
    *val = 0;
    switch (r) {
    case R_MODE: strcpy(label, "CONNECT"); snprintf(val, n, "%s", lb.mode ? "Via server" : "Direct"); break;
    case R_HOSTSTEP: strcpy(label, hosting() ? "HOST A GAME (OPEN)" : "HOST A GAME"); break;
    case R_JOINSTEP: strcpy(label, joining() ? "JOINED LOBBY" : "JOIN A GAME"); break;
    case R_RELAY: strcpy(label, "RELAY"); snprintf(val, n, "%s", g_coop.conn == COOP_CONN_SERVER ? "Always" : "Only if needed"); break;
    case R_NAME: strcpy(label, "NAME"); snprintf(val, n, "%s", lb.edit == F_NAME ? lb.buf : g_coop.name); break;
    case R_CHARMODE: strcpy(label, "MODELS"); snprintf(val, n, "%s", g_appear_per ? "Per Character" : "Same for Both"); break;
    case R_CHAR: strcpy(label, g_appear_per ? "CLAIRE" : "MODEL"); snprintf(val, n, "%s", appear_name(appear_choice(g_coop.chr, 0))); break;
    case R_CHAR2: strcpy(label, "CHRIS"); snprintf(val, n, "%s", appear_name(appear_choice(g_coop.chr, 1))); break;
    case R_PORT: strcpy(label, "PORT"); if (lb.edit == F_PORT) snprintf(val, n, "%s", lb.buf); else snprintf(val, n, "%d", g_coop.port); break;
    case R_LOOT: strcpy(label, "LOOT"); snprintf(val, n, "%s", loots[g_coop.loot & 1]); break;
    case R_TFREEZE: strcpy(label, "TRADING"); snprintf(val, n, "%s", g_coop.trade_freeze ? "On" : "Off"); break;
    case R_IMP: strcpy(label, "GEAR"); snprintf(val, n, "%s", g_coop.important ? "For both" : "Shared"); break;
    case R_SKIPS: strcpy(label, "CUTSCENE SKIP"); snprintf(val, n, "%s", g_coop.skip_sync ? "Together" : "Separately"); break;
    case R_GOVER: strcpy(label, "GAME OVER"); snprintf(val, n, "%s", (lb.role ? coop_host_gameover_both() : g_coop.gameover_both) ? "Both" : "Each player"); break;
    case R_HEADSHOT: strcpy(label, "HEADSHOTS"); snprintf(val, n, "%s", (lb.role ? coop_headshots() : g_tps.headshots) ? "On" : "Off"); break;
    case R_ENEMYCTL: strcpy(label, "SHARED ENEMY CONTROL"); snprintf(val, n, "%s", (lb.role ? coop_shared_enemies() : g_coop.shared_enemies) ? "On" : "Off"); break;
    case R_BIORAND: strcpy(label, "BIORAND"); snprintf(val, n, tr((lb.role ? coop_biorand() == 1 : biorand_setting()) && biorand_seed_text()[0] ? "On (%s)" : "%s"),
                                                       (lb.role ? coop_biorand() == 1 : biorand_setting()) ? biorand_seed_text()[0] ? biorand_seed_text() : "On" : "Off"); break;
    case R_QUICK: strcpy(label, "QUICK START"); snprintf(val, n, "%s", (lb.role ? coop_quick_start() : g_coop.quick_start) ? "On" : "Off"); break;
    case R_DETECTOR: strcpy(label, "METAL DETECTOR"); snprintf(val, n, "%s", (lb.role ? coop_skip_detector() : g_coop.skip_detector) ? "Skipped" : "Original"); break;
    case R_EXTRAOBJ: strcpy(label, "BOXES/HERBS"); snprintf(val, n, "%s", (lb.role ? coop_extra_objects() : settings_get(lset("Extra Item Boxes and Herbs"))) ? "On" : "Off"); break;
    case R_RIBBON: strcpy(label, "INK RIBBONS"); snprintf(val, n, "%s", settings_get(lset("Free Typewriter Saves")) ? "Not needed" : "Needed"); break;
    case R_START: strcpy(label, "START"); start_label(val, n, g_coop.start); break;
    case R_RULES: strcpy(label, lb.role ? "HOST RULES" : "GAME RULES"); break;
    case R_ENEMYPG: strcpy(label, "RANDOMIZER"); snprintf(val, n, "%s", eo->rand ? "On" : "Off"); break;   /* a page (draw_rows adds its arrow) */
    case R_EVENTPG: strcpy(label, "EXTRA EVENTS"); break;   /* a page of many rules: no summary */
    case R_HOST: strcpy(label, "OPEN THE LOBBY"); break;
    case R_GO: strcpy(label, "START THE GAME"); break;
    case R_STOP: strcpy(label, "CLOSE THE LOBBY"); break;
    case R_KICK: strcpy(label, "REMOVE PARTNER"); break;
    case R_COPY: strcpy(label, "COPY JOIN ADDRESS"); break;
    case R_RCOPY: strcpy(label, g_coop.room[0] ? "COPY ROOM CODE" : "WAITING FOR ROOM CODE"); break;
    case R_ADDR: strcpy(label, lb.mode ? "CODE" : "ADDRESS"); snprintf(val, n, "%.*s", n - 1, lb.edit == F_ADDR ? lb.buf : coop_shown(g_coop.join)); break;
    case R_SERVER: strcpy(label, "SERVER"); settings_value(eset(&g_coop.server_choice), val, n); break;
    case R_SRVCUSTOM: strcpy(label, "ADDRESS"); snprintf(val, n, "%.*s", n - 1, lb.edit == F_SERVER ? lb.buf : g_coop.server_custom[0] ? coop_shown(g_coop.server_custom) : "-"); break;   /* a name: public, never masked */
    case R_PW: {   /* shown as stars, also while typing */
        int k, len = (int)strlen(lb.edit == F_PW ? lb.buf : g_coop.password);
        strcpy(label, "PASSWORD");
        for (k = 0; k < len && k < n - 1; k++) val[k] = '*';
        val[k] = 0;
        if (!len && lb.edit != F_PW) snprintf(val, n, "-");
        break;
    }
    case R_ITEMS: strcpy(label, "ITEMS"); items_label(val, n, g_coop.items); break;
    case R_FOLLOW: strcpy(label, "FOLLOW"); snprintf(val, n, "%s", g_coop.follow ? "On" : "Off"); break;
    case R_EXTRA: strcpy(label, "EXTRA ENEMIES"); snprintf(val, n, "%s", eset(&g_enemy_opts.extra)->names[(unsigned)eo->extra <= ENEMY_EXTRA_MAX ? eo->extra : 0]); break;
    case R_PLACE: strcpy(label, "LAYOUT"); snprintf(val, n, "%s", eo->place ? "On" : "Off"); break;
    case R_RAND: strcpy(label, "RANDOMIZER"); snprintf(val, n, "%s", eo->rand ? "On" : "Off"); break;
    case R_VARIETY: strcpy(label, "VARIETY"); snprintf(val, n, "%s", eset(&g_enemy_opts.variety)->names[(unsigned)eo->variety <= 2 ? eo->variety : 1]); break;
    case R_RATES: strcpy(label, "ENEMY RATES"); rate_list_summary(eo->rate, val, n); break;   /* a page: how many types can appear */
    case R_TYPES: strcpy(label, "TYPES PER ROOM"); snprintf(val, n, "%s", eset(&g_enemy_opts.types)->names[(unsigned)eo->types <= ENEMY_TYPES_MAX ? eo->types : 0]); break;
    case R_EVENTS: strcpy(label, "EVENT ENEMIES"); snprintf(val, n, "%s", eo->events ? "On" : "Off"); break;
    case R_CASTPG: strcpy(label, "CUTSCENE CAST"); snprintf(val, n, "%s", eo->cast ? "On" : "Off"); break;   /* a page */
    case R_CAST: strcpy(label, "RANDOMIZE CAST"); snprintf(val, n, "%s", eo->cast ? "On" : "Off"); break;
    case R_CASTPOOL: strcpy(label, "MODELS"); snprintf(val, n, "%s", eset(&g_enemy_opts.cast_all)->names[(unsigned)eo->cast_all <= 2 ? eo->cast_all : 0]); break;
    case R_CASTCUSTOM:   /* a page: how many are checked (joining: the host's, of our list) */
        strcpy(label, "CHOOSE MODELS");
        cast_list_summary(0, lb.role ? enemy_cast_off() : cast_off, __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE), val, n);
        break;
    case R_CASTENEMY: strcpy(label, "ENEMY MODELS"); snprintf(val, n, "%s", eset(&g_enemy_opts.cast_enemy)->names[eo->cast_enemy & 3]); break;
    case R_CASTECUSTOM: strcpy(label, "CHOOSE ENEMIES"); cast_list_summary(2, eo->cast_enemy_off, 0, val, n); break;   /* a page (joining: the host's) */
    case R_CASTASSIGN: strcpy(label, "ASSIGN"); snprintf(val, n, "%s", eset(&g_enemy_opts.cast_assign)->names[eo->cast_assign & 1]); break;
    case R_VOICES: strcpy(label, "RANDOMIZE VOICES"); snprintf(val, n, "%s", eo->voices ? "On" : "Off"); break;
    case R_MOUTHS: strcpy(label, "TALKING MOUTHS"); snprintf(val, n, "%s", g_voice_mouths ? "On" : "Off"); break;
    case R_SEED: strcpy(label, "SEED"); if (lb.edit == F_SEED) snprintf(val, n, "%s", lb.buf); else snprintf(val, n, "%d", eo->seed); break;
    case R_RSEED: strcpy(label, "RANDOM SEED"); break;
    case R_JOIN: strcpy(label, session_on() ? "LEAVE" : "JOIN"); break;
    case R_BACK: strcpy(label, "BACK"); break;
    }
}

/* the help line: what the selected row is for */
static const char* row_help(int r)
{
    int host = lb.role == 0;
    switch (r) {
    case R_MODE:
        return lb.mode ? "Join with a room code through a co-op server. Tries a direct connection first, then the server relay."
                       : "Connect to the host's address. The host must allow connections through their router.";
    case R_HOSTSTEP: return "Open a lobby for your partner, then start a new game or load a save.";
    case R_JOINSTEP: return "Enter the address or room code from your host. The host starts the game.";
    case R_SERVER: return eset(&g_coop.server_choice)->help;
    case R_SRVCUSTOM: return "Both players need the same co-op server. Enter its address, with an optional port (default: 7141).";
    case R_PORT: return "Port used to host (default: 7140). Internet partners need router forwarding or a server relay.";
    case R_ADDR:
        return lb.mode ? "Enter the host's room code; case and dash do not matter. Ctrl+V: paste."
                       : "Paste the host's join address, copied with COPY JOIN ADDRESS. Ctrl+V: paste.";
    case R_PW: return host ? "Set an optional room password for your partner to enter. The password is not saved." : "Enter the host's password, or leave blank if the room has none.";
    case R_RELAY: return "Only If Needed tries direct first, then relays through the server. Always uses the server relay.";
    case R_NAME: return "Choose the name your partner sees overhead and in the lobby.";
    case R_CHARMODE: return eset(&g_appear_per)->help;
    case R_CHAR2: if (lb.step != 6) return lset("Chris's Model")->help;   /* (the model page: as R_CHAR's) */
    /* fall through */
    case R_CHAR:
        if (lb.step == 6 && lb.pick >= appear_count()) return mp_set ? "Back without changing the model." : "Return to the lobby without changing your model.";
        if (lb.step == 6 && lb.pick < 0) return cast_list_game_help();
        if (lb.step != 6 && g_appear_per) return lset("Claire's Model")->help;
        return lb.step == 6 ? "Scroll with up/down, L1/R1, Page Up/Down or the wheel. Confirm: use model; BACK: cancel."
                            : "Choose your appearance. You and your partner both see it.";
    case R_START: return "Choose a new game and difficulty, or one of your saves.";
    case R_ITEMS: return "Join with items saved by the host, a new inventory, or items from one of your saves.";
    case R_FOLLOW: return eset(&g_coop.follow)->help;
    case R_RULES: return host ? "Set loot, trading, cutscene skipping, saving and game over rules. Open the other pages for more rules."
                              : "View the host's game rules, enemy settings and extra events. Only the host can change them.";
    case R_ENEMYPG: return host ? "Set extra enemies, their positions and types, and cutscene models."
                                : "View the host's enemy and cutscene model settings. Only the host can change them.";
    case R_EVENTPG: return host ? "Set quick start, the prison metal detector and extra item boxes and herbs."
                                : "View the host's quick start, metal detector and extra item box rules. Only the host can change them.";
    case R_LOOT: return "Shared divides supplies and shares the item box; Individual gives separate copies and boxes. Keys go to both.";
    case R_TFREEZE: return eset(&g_coop.trade_freeze)->help;
    case R_BIORAND: return host ? "Play your generated BioRand game. Your partner needs the same seed, options and matching game data."
                                : "Play the host's BioRand game with your matching generated game.";
    case R_QUICK: return "Start with the manual read and a knife in both players' inventories. No effect with BioRand.";
    case R_DETECTOR: return "Skipped lets you pass with weapons. Security boxes stay shut unless they hold your items.";
    case R_EXTRAOBJ: return lset("Extra Item Boxes and Herbs")->help;
    case R_IMP: return "For Both gives each player weapons and ink ribbons. Shared gives one pickup to divide between you.";
    case R_SKIPS: return "Together skips shared cutscenes when both players choose to skip. Separately lets either player skip alone.";
    case R_RIBBON: return "Not Needed lets both players save at typewriters without using ink ribbons.";
    case R_HEADSHOT: return eset(&g_tps.headshots)->help;
    case R_ENEMYCTL: return eset(&g_coop.shared_enemies)->help;
    case R_GOVER: return "Each Player retries alone. Both lets the host retry or return to the title screen for both players.";
    case R_EXTRA: return eset(&g_enemy_opts.extra)->help;
    case R_PLACE: return eset(&g_enemy_opts.place)->help;
    case R_RAND: return eset(&g_enemy_opts.rand)->help;
    case R_VARIETY: return eset(&g_enemy_opts.variety)->help;
    case R_RATES: return host ? "Set how often each enemy type is chosen." : "The host's rates. Only the host can change them.";
    case R_TYPES: return eset(&g_enemy_opts.types)->help;
    case R_EVENTS: return eset(&g_enemy_opts.events)->help;
    case R_CASTPG: return host ? "Choose how story characters' appearances are randomized in cutscenes."
                               : "View the host's randomized cutscene models. Only the host can change them.";
    case R_CAST: return eset(&g_enemy_opts.cast)->help;
    case R_CASTPOOL: return eset(&g_enemy_opts.cast_all)->help;
    case R_CASTCUSTOM: return host ? "Choose the models the characters can appear as." : "The models the host chose. Only the host can change them.";
    case R_CASTENEMY: return eset(&g_enemy_opts.cast_enemy)->help;
    case R_CASTECUSTOM: return host ? "Choose the enemies the monsters can appear as." : "The enemies the host chose. Only the host can change them.";
    case R_CASTASSIGN: return eset(&g_enemy_opts.cast_assign)->help;
    case R_VOICES: return eset(&g_enemy_opts.voices)->help;
    case R_MOUTHS: return eset(&g_voice_mouths)->help;
    case R_SEED: return eset(&g_enemy_opts.seed)->help;
    case R_RSEED: return "Picks a new random seed.";
    case R_HOST: return lb.mode ? "Open a lobby on the co-op server. Give your partner the room code shown here."
                                : "Open your lobby so a partner can join. You can still change the starting game and rules.";
    case R_GO: return "Start the game. Your partner joins once you can move.";
    case R_COPY: return "Copy the join address for your partner. Uses your public address if available, otherwise your local address.";
    case R_RCOPY: return "Copy your room code. Your partner uses JOIN A GAME > VIA SERVER > ROOM CODE.";
    case R_STOP: return "Close your lobby and disconnect your partner.";
    case R_KICK: return "Remove your partner and reopen their place. They can rejoin with the same address or room code.";
    case R_JOIN: return session_on() ? "Leaves the host's lobby." : "Joins the host's lobby; the host starts the game.";
    case R_BACK:
        return lb.step == 1 ? "Return to the title screen and close any open lobby or co-op session."
             : lb.step == 2 ? "Back to choosing how to connect (an open lobby stays open)." : lb.step == 3 ? "Back to the lobby." : lb.step == 7 ? "Back to the randomizer page." : "Back to the game rules.";
    default: return "";
    }
}

/* ---------------------------------------------------------------- the model page (step 6)
   "You appear as" as a list (docs/COOP.md "Lobby"): the menus' entries (actors.c appear_at, any
   count) PICK_ROWS at a time, then BACK (position appear_count()). The preview shows the entry under
   the cursor; confirm takes it into g_coop.chr (ini coop_char, sent to the partner as before). Above the
   entries, positions -g .. -1: a check box per imported game with models (cast_list.c cast_list_games; actors.h
   g_import_hidden, unchecked at first): only a checked game's looks are listed (and in the random pools). */
enum { BTN_L1 = 0x4, BTN_R1 = 0x8 };   /* Pad[] bits */
#define PICK_H 22.0f
#define PICK_ROWS 11
/* the new menu's look picker (GAME SETUP's look rows, the new lobby's Your Character; mockup 09): the list from the left
   third (the model on its left), more rows, no BACK row (Cancel goes back) */
static int pick_nl(void) { return mp_list || gs_screen || (g_new_menu && !br_screen); }
static int pick_rows(void) { return pick_nl() ? 13 : PICK_ROWS; }
static float pick_y0(void) { return pick_nl() ? 92.0f : ROW_Y0; }
static float pick_x(void) { return pick_nl() ? 232.0f : ROW_X; }
#define PICK_BACK_Y (pick_y0() + pick_rows() * PICK_H + GAP)
#define PICK_BAR_X 627.0f               /* the scroll bar, right of the names */

static int pick_src[CAST_GAMES];
static int pick_g(void) { return mp_list ? 0 : cast_list_games(pick_src); }   /* the games' rows (positions -g .. -1) */
/* the list's entries: the game's looks, or the caller's (mp_list) */
static int pick_n(void) { return mp_list ? mp_list->n : appear_count(); }
static int pick_chr(int i) { return mp_list ? mp_list->row[i].chr : appear_at(i); }
static const char* pick_name(int i) { return mp_list ? mp_list->row[i].name : appear_name(appear_at(i)); }
static const char* pick_group(int i) { return mp_list ? mp_list->row[i].group : appear_group(appear_at(i)); }
#define PICK_NONE (-9999)               /* pick_at: no row */
static int pick_max_top(void) { int n = pick_n(); return n + pick_g() > pick_rows() ? n - pick_rows() : -pick_g(); }
/* the current model's position (the BioRand screen's: its row's) */
static int pick_cur(void) { return mp_list ? mp_list->cur : mp_set ? settings_get(mp_set) : appear_pos(appear_choice(g_coop.chr, lb.pick_c)); }

/* the first shown position moved by d (clamped), the cursor kept on the page */
static void pick_scroll(int d)
{
    int n = pick_n(), was = lb.pick;
    lb.top += d;
    if (lb.top > pick_max_top()) lb.top = pick_max_top();
    if (lb.top < -pick_g()) lb.top = -pick_g();
    if (lb.pick < n) lb.pick = lb.pick < lb.top ? lb.top : lb.pick >= lb.top + pick_rows() ? lb.top + pick_rows() - 1 : lb.pick;
    if (lb.pick != was) CallSystemSe(0, 2);
}

/* the cursor to position i (clamped to the list, or wrapping through BACK); the page follows it */
static void pick_to(int i, int wrap)
{
    int n = pick_n(), g = pick_g();
    if (wrap) i = (i + g + n + g + !pick_nl()) % (n + g + !pick_nl()) - g;   /* (through BACK; the new look has none) */
    else i = i < -g ? -g : i >= n ? n - 1 : i;
    if (i != lb.pick) CallSystemSe(0, 2);
    lb.pick = i;
    if (i < n && i < lb.top) lb.top = i;
    if (i < n && i >= lb.top + pick_rows()) lb.top = i - pick_rows() + 1;
    pick_scroll(0);
}

/* the cutscene cast's "Custom" models or enemies (step 8; list: cast_list.c's 0, 2): its list where the model page's is */
static void custom_open(int list)
{
    lb.step = 8;
    lb.list = list;
    cast_list_open(list, pick_x(), 634, pick_y0(), PICK_H, ROW_SC, 10);
    host_log("lobby: the cutscene cast's custom %s\n", list ? "enemies" : "models");
}

/* the enemy randomizer's "Custom" rates (step 9), there too; joining: the host's, read-only */
static void rates_open(void)
{
    lb.step = 9;
    rate_list_open(lb.role != 0, pick_x(), 634, pick_y0(), PICK_H, ROW_SC, 11);
    host_log("lobby: the enemy rates\n");
}

static void pick_open(int c)
{
    lb.step = 6;
    lb.pick_c = g_appear_per ? c : 0;
    lb.pick = pick_cur();   /* the current model, in the middle of the page */
    if (mp_list && lb.pick < 0) lb.pick = 0;
    lb.top = lb.pick - pick_rows() / 2;
    pick_scroll(0);
    host_log("lobby: model page (%d %s)\n", pick_n(), mp_list ? "rows" : "models");
    CallSystemSe(0, 3);
}

/* confirm: the entry under the cursor (or BACK) */
static void pick_take(void)
{
    if (lb.pick < 0) {   /* a game's check box: its looks into the list or out (the cursor stays on it) */
        int s = pick_g() + lb.pick >= 0 ? pick_src[pick_g() + lb.pick] : -1;
        if (s >= 0) cast_list_game_set(s, !cast_list_game_on(s));
        CallSystemSe(0, 3);
        pick_scroll(0);
        host_log("lobby: model page: %s %s (%d models)\n", cast_list_game_name(s), cast_list_game_on(s) ? "checked" : "unchecked", pick_n());
        return;
    }
    if (lb.pick >= pick_n()) { back(); return; }
    if (mp_list) { mp_end = mp_list->take(lb.pick); CallSystemSe(0, 3); return; }
    if (mp_set) {   /* the BioRand screen's row: set as ENHANCED SETTINGS does */
        settings_set(mp_set, lb.pick);
        host_log("lobby: model page for the BioRand screen: %s = %s\n", mp_set->label, appear_name(appear_at(lb.pick)));
        mp_end = 1;
        CallSystemSe(0, 3);
        return;
    }
    *(g_appear_per ? &g_appear_own[lb.pick_c] : &g_coop.chr) = appear_at(lb.pick);
    lobby_settings_changed();
    host_log("lobby: %s %s\n", !g_appear_per ? "model" : lb.pick_c ? "Chris's model" : "Claire's model", appear_name(appear_at(lb.pick)));
    lb.step = 2;
    lb.row = lb.pick_c ? R_CHAR2 : R_CHAR;
    CallSystemSe(0, 3);
}

/* Triangle: the imported models out of the list or back (actors.h appear_sources_toggle; IMPORT > CHARACTERS has a game's
   own "Show in Model Lists"), the cursor kept on its model (a hidden one: the next listed) */
static int pick_hides(void) { return (actor_import_sources() & ~g_import_hidden) != 0; }   /* the toggle hides (else shows) */
static void pick_sources(void)
{
    int n = pick_n(), chr = lb.pick < n ? appear_at(lb.pick) : -1;
    appear_sources_toggle();
    settings_save_later();
    CallSystemSe(0, 3);
    lb.pick = chr >= 0 ? appear_pos(chr) : lb.pick < 0 ? lb.pick : pick_n();
    lb.top = lb.pick - pick_rows() / 2;
    pick_scroll(0);
    host_log("lobby: model page: imported models %s (%d models)\n", pick_hides() ? "shown" : "hidden", pick_n());
}

/* the position under the pointer (pick_n(): BACK; < 0 a game's check box), PICK_NONE none */
static int pick_at(float x, float y)
{
    int n = pick_n(), i;
    if (x < pick_x() - 8 || x > 636) return PICK_NONE;
    if (!pick_nl() && y >= PICK_BACK_Y - 3 && y < PICK_BACK_Y + PICK_H - 3) return n;
    if (y < pick_y0() - 3) return PICK_NONE;
    i = (int)((y - pick_y0() + 3) / PICK_H);
    return i < pick_rows() && lb.top + i < n ? lb.top + i : PICK_NONE;
}

/* the next game's first entry, or this one's and the one's before (mp_list) */
static void pick_jump(int d)
{
    int i = lb.pick, n = pick_n();
    #define FIRST(i) ((i) <= 0 || strcmp(pick_group(i), pick_group((i) - 1)))
    if (d < 0) for (i--; i > 0 && !FIRST(i); i--) ;
    else { for (i++; i < n && !FIRST(i); i++) ; if (i >= n) return; }
    #undef FIRST
    pick_to(i, 0);
    lb.top = lb.pick;   /* (the game's name at the top) */
    pick_scroll(0);
}

/* what the button bar names beyond Confirm and Cancel, for a tap on its words: L1/R1's page (or game), Triangle's imports */
static float pick_bar[3];   /* the words' left ends and the right one, as drawn (0: not there) */
static void pick_input(unsigned int press, unsigned int rept, unsigned int ok, unsigned int cancel)
{
    int n = pick_n(), page = pick_rows() - 1, hit;
    while (g_lobby_io.tail != __atomic_load_n(&g_lobby_io.head, __ATOMIC_ACQUIRE)) {   /* lobby_io.c: list_on */
        int k = g_lobby_io.keys[g_lobby_io.tail & 63];
        lobby_key_done();
        if (k == LK_PGUP) pick_to(lb.pick - page, 0);
        else if (k == LK_PGDN) pick_to(lb.pick + page, 0);
        else if (k == LK_HOME) pick_to(-pick_g(), 0);
        else if (k == LK_END) pick_to(n - 1, 0);
    }
    if (mt.wheel || mt.rows) pick_scroll(-3 * mt.wheel - mt.rows);   /* > 0: away from the player, up the list */
    if (mt.left && n + pick_g() > pick_rows() && mt.x >= PICK_BAR_X - 4 && mt.x <= PICK_BAR_X + 9 && mt.y >= pick_y0() - 2 && mt.y < pick_y0() + pick_rows() * PICK_H) {
        /* a click on the scroll bar: that part of the list (a long list: 300 and more with imports) */
        pick_scroll((int)((mt.y - pick_y0()) / (pick_rows() * PICK_H) * (pick_max_top() + pick_g() + 1)) - pick_g() - lb.top);
        return;
    }
    if (pick_nl() && mt.left && mt.y >= 455) {
        float x = lang_rtl_text() ? 640 - mt.x : mt.x;
        if (x >= pick_bar[0] && x < pick_bar[1]) { if (mp_list) pick_jump(1); else pick_to(lb.pick + page, 0); return; }
        if (x >= pick_bar[1] && x < pick_bar[2]) press |= 0x10;
    }
    hit = pick_at(mt.x, mt.y);
    if (hit != PICK_NONE && (mt.moved || mt.left || mt.wheel) && hit != lb.pick) { lb.pick = hit; CallSystemSe(0, 2); }
    if (mt.left && hit != PICK_NONE) { pick_take(); return; }
    if (mt.right) { back(); return; }
    if ((press & 0x10) && !mp_list && actor_import_sources()) { pick_sources(); return; }   /* (Triangle) */
    if (rept & BTN_UP) pick_to(lb.pick - 1, 1);
    else if (rept & BTN_DOWN) pick_to(lb.pick + 1, 1);
    else if (mp_list && rept & (BTN_L1 | BTN_R1)) pick_jump(rept & BTN_L1 ? -1 : 1);
    else if (rept & (BTN_L1 | BTN_LEFT)) pick_to(lb.pick - page, 0);
    else if (rept & (BTN_R1 | BTN_RIGHT)) pick_to(lb.pick + page, 0);
    else if (press & ok) pick_take();
    else if (press & cancel) back();
}

uint64_t stream_game_frames(void);
int  pc_menu_moves(void);   /* view_glue.c */
void pc_menu_moved(float dy, float y0, float y1);
static struct { uint64_t frame; const void* of; int n, top, pick; } pick_was;   /* the list as last drawn: how it moves in the in-between images (as ui_case.c draw_list) */
static void draw_models(void)
{
    int n = pick_n(), cur = pick_cur(), i, g = pick_g();
    float right = n + g > pick_rows() ? PICK_BAR_X - 6 : 634;   /* the names stop before the scroll bar */
    char pos[48];
    int ptop = lb.top, ppick = lb.pick, rows = pick_rows();
    float l0 = pick_y0() - 3, l1 = l0 + rows * PICK_H + 3;   /* the list's edges (the last row's low letters end below it) */
    if (pc_menu_moves() && pick_was.frame + 1 == stream_game_frames() && pick_was.of == mp_list && pick_was.n == n + g && abs(pick_was.top - lb.top) < rows) {
        ptop = pick_was.top;
        if (pick_was.pick < n) ppick = pick_was.pick;
    }
    pick_was.frame = stream_game_frames(); pick_was.of = mp_list; pick_was.n = n + g; pick_was.top = lb.top; pick_was.pick = lb.pick;
    if (!pick_nl()) text(pick_x() - 4, HEAD_Y, heading(), 0.5f, 0xFFFFE080);
    snprintf(pos, sizeof(pos), "%d / %d", (lb.pick >= 0 && lb.pick < n ? lb.pick : cur) + 1, n);
    if (mp_list) {   /* the game the cursor is in, and how many are ticked */
        if (mp_list->count[0]) snprintf(pos, sizeof(pos), "%s", mp_list->count);
        if (n) text(pick_x() - 4, HEAD_Y, pick_group(lb.pick), 0.48f, 0xFFD6B668);
    }
    text(634 - text_w(pos, 0.45f), HEAD_Y + 2, pos, 0.45f, 0xFFA0A0A0);
    pc_menu_moved((lb.top - ptop) * PICK_H, l0, l1);   /* the rows as one, with those that left the page */
    i = ptop < lb.top ? ptop : lb.top;
    for (i = i < -g ? -g : i; i < n && i < (ptop > lb.top ? ptop : lb.top) + rows; i++) {
        float y = pick_y0() + (i - lb.top) * PICK_H, w, sc, lim = right;
        if (i < 0) { cast_list_game_draw(pick_x(), right, y, PICK_H, ROW_SC, pick_src[g + i], i == lb.pick, i == lb.top || i == -g); continue; }
        const char* nm = pick_name(i);
        const char* grp = pick_group(i);
        const PickRow* pr = mp_list ? &mp_list->row[i] : NULL;
        float x0 = pick_x() + 12;
        unsigned int col = i == cur ? 0xFFFFE080 : i == lb.pick ? 0xFFFFFFFF : pr && pr->away ? 0xFF7C7C78 : 0xFFB0B0B0;   /* the current one: gold, with an arrow */
        if (i == lb.top || i == 0 || strcmp(grp, pick_group(i - 1)) || (pr && pr->right[0])) {   /* a group's first row (and the page's): its name on the right */
            float gw;
            if (pr && pr->right[0]) grp = pr->right;
            gw = text_w(grp, 0.35f);
            if (i > lb.top) rect(pick_x() - 8, y - 3, right, y - 2, 0x60FFE080, Z_FRONT);
            text(right - gw - 2, y + 4, grp, 0.35f, 0xFFC8A860);
            lim = right - gw - 10;
        }
        if (i == lb.pick) {   /* the light bar goes from row to row */
            pc_menu_moved((ppick - ptop - lb.pick + lb.top) * PICK_H, l0, l1);
            rect(pick_x() - 8, y - 2, right, y + PICK_H - 3, 0x50FFFFFF, Z_FRONT);
            pc_menu_moved((lb.top - ptop) * PICK_H, l0, l1);
        }
        if (i == cur) arrow(pick_x() + 4, y + 9, 1, col);
        if (pr && pr->on >= 0) {   /* (as cast_list.c's box; some of a game's: a bar) */
            rect(x0 - 8, y + 3, x0 + 4, y + 15, col, Z_FRONT + 0.001f);
            rect(x0 - 7, y + 4, x0 + 3, y + 14, 0xFF202024, Z_FRONT + 0.002f);
            if (pr->on) rect(x0 - 5, y + (pr->on > 1 ? 8 : 6), x0 + 1, y + (pr->on > 1 ? 10 : 12), 0xFFFFE080, Z_FRONT + 0.003f);
            x0 += 10;
        }
        w = text_w(nm, ROW_SC);
        sc = w > lim - x0 - 6 ? ROW_SC * (lim - x0 - 6) / w : ROW_SC;   /* a long name: narrower */
        text(x0, y + (ROW_SC - sc) * 14, nm, sc, col);
    }
    if (n + g > pick_rows()) {   /* the scroll bar: the page's share of the list, where it is */
        float y0 = pick_y0() - 2, h = pick_rows() * PICK_H - 1, th = h * pick_rows() / (n + g), ty;
        if (th < 12) th = 12;
        ty = y0 + (h - th) * (lb.top + g) / (pick_max_top() + g);
        pc_menu_moved(0, 0, 0);
        rect(PICK_BAR_X, y0, PICK_BAR_X + 5, y0 + h, 0x40FFFFFF, Z_FRONT);
        pc_menu_moved((h - th) * (ptop - lb.top) / (pick_max_top() + g), y0, y0 + h);
        rect(PICK_BAR_X, ty, PICK_BAR_X + 5, ty + th, 0xC0FFFFFF, Z_FRONT + 0.001f);
    }
    pc_menu_moved(0, 0, 0);
    if (pick_nl()) return;   /* (no BACK row: Cancel) */
    if (lb.pick >= n) rect(pick_x() - 8, PICK_BACK_Y - 2, 634, PICK_BACK_Y + PICK_H - 3, 0x50FFFFFF, Z_FRONT);
    text(pick_x(), PICK_BACK_Y, "BACK", ROW_SC, lb.pick >= n ? 0xFFFFFFFF : 0xFFB0B0B0);
}

/* 0 stay, else activate()'s result */
static int lobby_input(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    unsigned int ok = AdvGetOkButton() | BTN_START, cancel = AdvGetCancelButton();
    int hit;
    menu_mouse_take(&mt);
    if (press || rept || mt.left || mt.right || mt.wheel || mt.moved || g_lobby_io.head != g_lobby_io.tail) StopAdvScreenSaver(0);
    if (lb.edit) {
        if (mt.left && row_at(mt.x, mt.y) != lb.row) edit_end(1);   /* a click elsewhere takes the text */
        else if (mt.right) edit_end(0);
        else edit_input(press, rept, ok, cancel);
        return 0;
    }
    if (lb.step == 6) { pick_input(press, rept, ok, cancel); return 0; }
    if (lb.step == 8) { if (cast_list_input(&mt, press, rept, ok, cancel)) { lb.step = 7; lb.row = lb.list ? R_CASTECUSTOM : R_CASTCUSTOM; } return 0; }
    if (lb.step == 9) { if (rate_list_input(&mt, press, rept, ok, cancel)) { lb.step = 4; lb.row = R_RATES; } return 0; }
    g_lobby_io.tail = g_lobby_io.head;
    if (!row_selectable(lb.row)) {   /* the row went (hosting started or stopped): its successor */
        lb.row = lb.row == R_HOST || lb.row == R_KICK ? R_GO : lb.row == R_GO || lb.row == R_STOP || lb.row == R_COPY || lb.row == R_RCOPY ? R_HOST : lb.row;
        if (!row_selectable(lb.row)) lb.row = first_row();
    }
    hit = row_at(mt.x, mt.y);
    if (hit >= 0 && !row_selectable(hit)) hit = -1;
    if (hit >= 0 && (mt.moved || mt.left || mt.wheel) && hit != lb.row) { lb.row = hit; CallSystemSe(0, 2); }
    if (mt.wheel && hit >= 0 && has_value(hit)) change(hit, mt.wheel > 0 ? -1 : 1);
    if (mt.left && hit >= 0) {
        if (!has_value(hit)) return activate(hit);
        change(hit, mt.x < VAL_X + 14 ? -1 : 1);   /* the "<" arrow: back */
    }
    if (mt.right) return back();
    if (rept & BTN_UP) row_move(-1);
    else if (rept & BTN_DOWN) row_move(1);
    else if ((rept & BTN_LEFT) && has_value(lb.row)) change(lb.row, -1);
    else if ((rept & BTN_RIGHT) && has_value(lb.row)) change(lb.row, 1);
    else if (press & ok) return activate(lb.row);
    else if (press & cancel) return back();
    return 0;
}

/* the field being typed shows stars: a password, or with Hide IP addresses the join address and a numeric server address (coop_shown) */
static int edit_hidden(void) { return lb.edit == F_PW || (g_coop.hide_ip && (lb.edit == F_ADDR || (lb.edit == F_SERVER && net_numeric_host(lb.buf)))); }

static void draw_rows(void)
{
    int r;
    char label[64], val[128];
    text(ROW_X - 4, HEAD_Y, heading(), 0.5f, 0xFFFFE080);
    for (r = 0; r < R_N; r++) {
        int sel = r == lb.row, locked = row_locked(r);
        float y = row_y(r);
        unsigned int col = locked ? 0xFF707070 : sel ? 0xFFFFFFFF : 0xFFB0B0B0;
        if (!row_visible(r)) continue;
        row_text(r, label, val, sizeof(val));
        if (sel && edit_hidden()) memset(val, '*', strlen(val));
        if (sel) rect(ROW_X - 8, y - 2, 634, y + row_h() - 4, lb.edit ? 0x60406080 : 0x50FFFFFF, Z_FRONT);
        {   /* a long label next to a value: narrower (EXTRA ENEMIES); a long one alone: to the panel's edge */
            float lw = text_w(label, ROW_SC), room = (has_value(r) || val[0]) ? VAL_X - ROW_X - 8 : 634 - ROW_X - 4,
                  ls = lw > room ? ROW_SC * room / lw : ROW_SC;
            text(ROW_X, y + (ROW_SC - ls) * 14, label, ls, col);
            if (!val[0] && (r == R_ENEMYPG || r == R_EVENTPG || r == R_CASTPG)) arrow(ROW_X + lw * ls / ROW_SC + 16, y + 9, 1, col);   /* a page, no summary: the arrow after its name */
        }
        if (has_value(r)) {
            float w = text_w(val, ROW_SC), sc = w > 190 ? ROW_SC * 190 / w : ROW_SC;   /* long model names: narrower */
            if (sc < ROW_SC) w = 190;
            if (!locked) { arrow(VAL_X, y + 9, -1, col); arrow(VAL_X + 14 + w + 12, y + 9, 1, col); }
            text(VAL_X + 12, y + (ROW_SC - sc) * 14, val, sc, col);
        } else if (val[0] || lb.edit) {
            int page = r == R_ENEMYPG || r == R_EVENTPG || r == R_CASTPG || r == R_CHAR || r == R_CHAR2 || r == R_CASTCUSTOM || r == R_CASTECUSTOM || r == R_RATES;   /* opens a page: an arrow after it */
            float lim = page ? 196.0f : 220.0f, w = text_w(val, ROW_SC), sc = w > lim ? ROW_SC * lim / w : ROW_SC;   /* a long address: narrower */
            text(VAL_X, y + (ROW_SC - sc) * 14, val, sc, col);
            if (page) arrow(VAL_X + (sc < ROW_SC ? lim : w) + 16, y + 9, 1, col);
            if (sel && lb.edit && (lb.spin & 16)) {   /* caret */
                char pre[128];
                snprintf(pre, sizeof(pre), "%.*s", lb.caret, lb.buf);
                if (edit_hidden()) memset(pre, '*', strlen(pre));
                rect(VAL_X + text_w(pre, sc), y, VAL_X + text_w(pre, sc) + 2, y + 18, 0xFFFFFFFF, Z_FRONT + 0.01f);
            }
        }
    }
}

/* under the rows: a message or the help line, the status, and while hosting what the partner needs */
static void draw_info(void)
{
    PortmapStatus pm;
    char line[200];
    float y = 390;
    unsigned int col = 0xFFC8C8C8;
    rect(0, 384, 640, 480, 0x60000000, Z_FRONT);
    if (lb.msg_t > 0) { lb.msg_t--; text(24, y, lb.msg, 0.55f, 0xFFFFE080); y += 17; }
    else y += 15 * text_wrap(24, y, 584, lb.step == 8 ? cast_list_help() : lb.step == 9 ? rate_list_help() : row_help(lb.row), 0.5f, 0xFFA0D0FF, 2);
    /* without a session a status is why (busy port, the host left): highlighted. A guest's may say what to do (a BioRand
       pack from a PC): the rest of the panel */
    y += 16 * text_wrap(24, y, 592, g_coop.status[0] ? coop_shown(g_coop.status) : "Not connected", 0.52f, !session_on() && g_coop.status[0] ? 0xFFFFC060 : col,
                        hosting() ? 2 : (int)((480 - y) / 16));
    if (!hosting()) return;
    if (g_coop.room[0]) {
        snprintf(line, sizeof(line), tr("ROOM CODE %.4s-%.4s (via server)"), g_coop.room, g_coop.room + 4);
        text(24, y, line, 0.52f, 0xFFFFFFFF); y += 16;
    }
    portmap_status(&pm);
    if (lb.mode || !(pm.local_ip[0] || pm.msg[0])) return;
    /* the address COPY JOIN ADDRESS gives (the router's port mapping runs as before; its status is only in the log) */
    if (pm.public_ip[0]) snprintf(line, sizeof(line), tr("ADDRESS %s:%d"), pm.public_ip, pm.public_port);
    else snprintf(line, sizeof(line), tr("ADDRESS %s:%d"), pm.local_ip[0] ? pm.local_ip : "?", g_coop.port);
    if (g_coop.code[0]) snprintf(line + strlen(line), sizeof(line) - strlen(line), tr("   CODE %.4s-%.4s"), g_coop.code, g_coop.code + 4);
    text(24, y, coop_shown(line), 0.52f, col); y += 16;
    if (!pm.public_ip[0] && pm.state != PM_BUSY && g_coop.state != COOP_CONNECTED && y < 470)   /* no internet address: direct joins likely fail */
        text(24, y, "If your partner cannot connect, set CONNECT to Via server.", 0.48f, 0xFFA0A0A0);
}

/* our model and, at the title with us, the partner's, with their names */
static int lobby_look;   /* nm_draw: the new lobby's layout (mockup 06): the two models side by side, names and state above */
static void draw_previews(void)
{
    int partner = !mp_set && g_coop.state == COOP_CONNECTED && !g_coop.peer_in_game, k;   /* (the BioRand screen's page: ours alone) */
    float sx[2] = { partner ? 92.0f : 120.0f, 222.0f };
    if (lobby_look) { sx[0] = partner ? 74.0f : 118.0f; sx[1] = 168.0f; }
    int played = !mp_set && g_coop.start >= 3 && lb.role == 0 && start_valid(g_coop.start) ? saves[save_at(g_coop.start - 3)].ply_id : 0;   /* (BioRand: a new game) */
    /* the chosen model (on the model page the one under the cursor) loads once it has stayed for a
       few frames (scrolling through the list) */
    int chr;
    if (g_appear_per && (lb.step == 6 || lb.row == R_CHAR || lb.row == R_CHAR2)) played = lb.step == 6 ? lb.pick_c : lb.row == R_CHAR2;   /* Claire's or Chris's being chosen: as that one */
    chr = mp_list ? pick_chr(lb.pick) : lb.step == 6 && lb.pick >= 0 && lb.pick < appear_count() ? appear_at(lb.pick) : appear_choice(g_coop.chr, played);   /* (a game's row: the look in use) */
    if (lb.step != 6 && !mp_set && joining() && pc_biorand_appear(played) >= 0) chr = pc_biorand_appear(played);   /* a guest's random look (D19): the host's seed + its slot */
    if (chr != lb.want_chr || played != lb.want_ply) { lb.want_chr = chr; lb.want_ply = played; lb.chr_stable = 0; }
    if (mp_list && lb.want_chr < 0) pv_set(pv_hub, -1, 0);   /* (no model: Random, one that is not imported) */
    else if (++lb.chr_stable >= 8 || pv[pv_hub].chr < 0) pv_set(pv_hub, appear_played(lb.want_chr, lb.want_ply), lb.want_ply);   /* ("As played (cutscene)": that character's cutscene model) */
    if (pv_hub) sx[1] = sx[0];   /* (the hub's locker: ours in slot 1, where ours stands at the title) */
    else {   /* (an import: only one we have too, coop_glue.c coop_partner_look) */
        int c = g_coop.peer_lchr;
        pv_set(1, partner && c >= 0 && (c <= COOP_CHR_MAX || (c >= COOP_CHR_IMPORT && c - COOP_CHR_IMPORT < __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE))) ? c : -1, 0);
    }
    lb.spin += 1;
    {
        float h = pv_top(0) > pv_top(1) ? pv_top(0) : pv_top(1), want = 500.0f / 1.0f * (h + 3.0f) / 260.0f;
        if (want < 30) want = 30;
        if (want > 90) want = 90;
        cam_z = h > 0 ? cam_z + (want - cam_z) * 0.25f : 34.0f;
    }
    scene_begin();
    for (k = 0; k < 2; k++) {
        pv_pose(k, screen_to_world_x(sx[k]), (lb.spin * 160) & 0xFFFF);
        pv_draw(k);
    }
    for (k = 0; k < 2; k++) {
        NJS_POINT2 h;
        const char* nm = k ? (g_coop.peer_name[0] ? coop_peer_label() : "PARTNER") : g_coop.name;   /* ("Ann (Android)") */
        if (pv[k].file < 0 || mp_set) continue;   /* (the co-op names: not on the BioRand screen) */
        h = pv_head(k);
        if (lobby_look) {   /* (mockup 06: the names in a row above the models, each one's state under it) */
            char st[64];
            int ready = lb.role || mp_note_ready(g_coop.peer_note);
            text_c(sx[k], 80, nm, 0.55f, 0xFFFFFFFF);
            if (!k) text_c(sx[k], 96, lb.role ? "Guest" : "Host", 0.42f, 0xFFD6B668);
            else if (g_coop.peer_lobby) {
                snprintf(st, sizeof(st), "%s  %d ms", tr(lb.role ? "Host" : ready ? "Ready" : "Not ready"), g_coop.ping_ms);
                text_c(sx[k], 96, st, 0.42f, ready ? 0xFF60D060 : 0xFFA0A0A0);
            }
            if (k && lb.role == 0 && g_coop.peer_note[0] && g_coop.peer_lobby && !mp_note_ready(g_coop.peer_note)) text_c(h.x, 354, g_coop.peer_note, 0.42f, 0xFFC0C0C0);
            continue;
        }
        text_c(h.x, h.y - 22, nm, 0.62f, k ? 0xFFFFE0A0 : 0xFFFFFFFF);
        if (k && g_coop.peer_note[0] && g_coop.peer_lobby) text_c(h.x, 354, g_coop.peer_note, 0.45f, 0xFFC0C0C0);
    }
    scene_end();
    if (mp_set) return;
    if (lobby_look) {   /* (the partner's place, mockup 06) */
        if (g_coop.state == COOP_CONNECTED && g_coop.peer_in_game) {
            char t[64];
            snprintf(t, sizeof(t), tr("%s is playing"), g_coop.peer_name[0] ? g_coop.peer_name : tr("Your partner"));
            text_c(168, 210, t, 0.45f, 0xFFFFE0A0);
        } else if (!partner) text_c(168, 210, joining() ? "Waiting for the host" : hosting() ? "Waiting for a partner" : "", 0.45f, 0xFFA0A0A0);
        else if (!g_coop.peer_lobby) text_c(168, 372, "(in the title menu)", 0.42f, 0xFFA0A0A0);
        return;
    }
    if (g_coop.state == COOP_CONNECTED && g_coop.peer_in_game) {
        char t[64];
        snprintf(t, sizeof(t), tr("%s is playing"), g_coop.peer_name[0] ? g_coop.peer_name : tr("Your partner"));
        text_c(232, 210, t, 0.5f, 0xFFFFE0A0);
    } else if (!partner) text_c(232, 210, joining() ? "Waiting for the host" : hosting() ? "Waiting for a partner" : "", 0.5f, 0xFFA0A0A0);
    else if (!g_coop.peer_lobby) text_c(222, 372, "(in the title menu)", 0.45f, 0xFFA0A0A0);
}

static void nm_open(void);   /* the new MULTIPLAYER screens (below) */
static void nm_shut(void);
static void lobby_open(void)
{
    memset(&lb, 0, sizeof(lb));
    lb.open = 1;
    lb.want_chr = -1;
    lb.items_sent = -2;
    lb.role = joining() ? 1 : 0;
    /* Automatic without a server is direct (docs/COOP.md "Connection modes") */
    lb.mode = !(g_coop.conn == COOP_CONN_DIRECT || (g_coop.conn == COOP_CONN_AUTO && !g_coop.server[0]));
    lb.step = session_on() ? 2 : 1;   /* a session hosted or joined through F3: its options */
    lb.row = first_row();
    scan_saves();
    font_load();
    if (!start_valid(g_coop.start)) g_coop.start = 0;
    if (!items_valid(g_coop.items)) g_coop.items = COOP_ITEMS_HOST;
    g_coop.lobby = 1;
    if (g_new_menu) nm_open();
    host_log("lobby: open\n");
}

/* keep: the game starts from the lobby (ours, or the host's joined from it); anything else (BACK,
   cancel, right click, a soft reset) closes the session too: hosting stops, the partner hears it */
static void mp_close(void);
static void lobby_close(int keep)
{
    int k;
    if (mp_set) mp_close();
    if (!lb.open) { font_release(); return; }   /* the title's (title_version) */
    if (!keep && (session_on() || g_coop.request)) {
        g_coop.request = COOP_REQ_STOP;
        host_log("lobby: left, the session closes\n");
    }
    if (lb.edit) edit_end(0);
    if (g_new_menu) nm_shut();
    for (k = 0; k < 2; k++) pv_release(&pv[k], k);
    font_release();
    lb.open = 0;
    g_lobby_io.list_on = 0;
    g_coop.lobby = 0;
    g_coop.note[0] = 0;
    host_log("lobby: closed\n");
}

void pc_lobby_close(void)
{
    if (br_screen) pc_biorand_menu_close();
    if (gs_screen) pc_game_setup_close();
    if (im_screen) pc_import_menu_close();
    if (nb_screen) pc_brn_menu_close();
    if (up_screen) pc_update_menu_close();
    if (iu_screen) pc_import_update_close();
    if (cv_screen) pc_chd_menu_close();
    if (wn_screen) pc_whatsnew_close();
    if (bm_screen) pc_bench_menu_close();
    br_screen = gs_screen = im_screen = nb_screen = up_screen = iu_screen = cv_screen = qt_screen = wn_screen = bm_screen = 0;
    lobby_close(0);
}

/* The lobby's model page (step 6, its list and preview) for a model row of the BioRand screen's EXTRA OPTIONS (Character
   Model, Claire's or Chris's Model; c 1: Chris's): drawn in its place until confirm (settings_set) or BACK, then the
   screen again; the lobby's state is kept and comes back (the screen may be up over the lobby). */
void pc_lobby_models(const Setting* s, int c)
{
    mp_keep = lb;
    mp_set = s;
    mp_end = 0;
    lb.edit = 0;
    lb.row = c ? R_CHAR2 : R_CHAR;
    lb.want_chr = -1;
    pick_open(c);
}

/* ... and with a list of the caller's own (lobby_pick.h), over the native BIORAND screen */
void pc_lobby_pick(PickList* p)
{
    static const Setting any;
    mp_list = p;
    pc_lobby_models(&any, 0);
}

static void mp_close(void)
{
    for (int k = pv_hub; k < 2; k++) pv_release(&pv[k], k);   /* (the lobby's loads its own again; the hub's: slot 1 alone) */
    lb = mp_keep;
    mp_set = NULL;
    mp_list = NULL;
    g_lobby_io.list_on = 0;
    host_log("lobby: model page for the BioRand screen closed\n");
}

/* a frame of it: as the lobby's, the BioRand screen's word at the top, the help line below */
/* the voice and the animations look chr gets (the look picker's preview) */
static void look_preview(int chr, float x, float y)
{
    static const char* const who[4] = { "Claire", "Chris", "Steve", "Wesker" };
    int v = appear_voice(chr), a;
    char t[96];
    if (chr >= COOP_CHR_ACTOR && chr <= COOP_CHR_MAX) a = actor_models[chr - COOP_CHR_ACTOR].anim;
    else if (appear_file(chr) >= 0) a = appear_part_anim(appear_file(chr));
    else if (chr > COOP_CHR_MAX && chr - COOP_CHR_IMPORT < ACTOR_IMPORT_MAX && chr != COOP_CHR_CINE) a = actor_imports[chr - COOP_CHR_IMPORT].anim;
    else a = ANIM_PLAYED;
    text(x, y, tr("VOICE"), 0.5f, 0xFFD6B668);
    text(x, y + 16, v >= 0 ? tr(who[v]) : tr("The character played"), 0.48f, 0xFFC8C8C2);
    snprintf(t, sizeof(t), tr("Animations: %s"), tr(a == ANIM_MALE ? "a man's (Chris's)" : a == ANIM_FEMALE ? "a woman's (Claire's)" : a == ANIM_IDLE ? "its own" : "the character played"));
    text(x, y + 32, t, 0.44f, 0xFFC8C8C2);
}

static void mp_page(int bands);
/* the new menu's look picker (mockup 09): the look under the cursor left with its name, the list right of it, help with
   the look's voice and animations below, the button bar; on the screen's title plate */
static void mp_frame_new(void)
{
    const char* head = !g_appear_per ? "YOUR LOOK" : lb.pick_c ? "CHRIS'S LOOK" : "CLAIRE'S LOOK";
    float x;
    const char* from = mp_list ? "BIORAND" : gs_screen ? "GAME SETUP" : "MULTIPLAYER";
    const char* tab = mp_list ? mp_list->tab : "CHARACTERS";
    if (mp_list) { head = mp_list->head; pc_title_word_br(320.0f, 6.0f, 0xFFFFFFFF, 192); }
    else if (gs_screen) pc_title_word_newgame(320.0f, 6.0f, 0xFFFFFFFF, 192);
    else mp_word(320.0f, 6.0f, 0xFFFFFFFF, 192, 1.0f);
    rect(0, 62, 640, 480, 0x90000000, Z_DIM + 0.0005f);
    rect(20, 60, 620, 61, 0x80FFFFFF, Z_FRONT);
    rect(214, 66, 215, 374, 0x60FFFFFF, Z_FRONT);
    x = 20 + text_w(tr(from), 0.45f);   /* the breadcrumb */
    text(20, 44, from, 0.45f, 0xFFA0A09B);
    arrow(x + 12, 51, 1, 0xFFA0A09B);
    x += 20;
    text(x, 44, tab, 0.45f, 0xFFA0A09B);
    x += text_w(tr(tab), 0.45f);
    arrow(x + 12, 51, 1, 0xFFA0A09B);
    text(x + 20, 44, head, 0.45f, 0xFFA0A09B);
    mp_page(0);
}

/* the page under the heading: the model and its name, the list, the help, the button bar (bands: its dark band and lines
   first, as the hub's locker draws it under the hub page's own heading) */
static void mp_page(int bands)
{
    int n = pick_n(), chr = lb.pick >= 0 && lb.pick < n ? pick_chr(lb.pick) : -1;
    const PickRow* pr = mp_list ? &mp_list->row[lb.pick] : NULL;
    char g[40];
    float x;
    if (bands) {
        rect(0, 62, 640, 480, 0x90000000, Z_DIM + 0.0005f);
        rect(20, 60, 620, 61, 0x80FFFFFF, Z_FRONT);
        rect(214, 66, 215, 374, 0x60FFFFFF, Z_FRONT);
    }
    draw_previews();
    if (chr >= 0) {
        float w = text_w(pick_name(lb.pick), 0.5f);
        text_c(112, 70, pick_name(lb.pick), mp_list && w > 200 ? 0.5f * 200 / w : 0.5f, 0xFFFFFFFF);   /* (the game's name begins next to it) */
    }
    draw_models();
    rect(20, 386, 620, 387, 0x80FFFFFF, Z_FRONT);
    if (chr >= 0 || pr) {
        float w = text_w(pick_name(lb.pick), 0.55f);
        text(20, 390, pick_name(lb.pick), w > 380 ? 0.55f * 380 / w : 0.55f, 0xFFFFFFFF);
        if (pr && pr->away) {
            text(412, 390, "Not Imported", 0.5f, 0xFFFFB060);
            text_wrap(412, 406, 208, "The original appears instead.", 0.44f, 0xFFC8C8C2, 3);
        } else if (chr >= 0 && (!pr || mp_list->look)) look_preview(chr, 412, 390);
    }
    text_wrap(20, 408, 380, pr ? mp_list->help : lb.pick < 0 ? cast_list_game_help()
                            : pv_hub ? "Your look here and in your next games. Other players see it when their game has it (an import of yours they lack shows as Claire)."
                            : "Your look in play and in cutscenes; your partner sees it too. Confirm: use this look. Cancel: keep the one you have.",
              0.42f, 0xFFC8C8C2, 3);
    rect(20, 452, 620, 453, 0x80FFFFFF, Z_FRONT);
    x = ui_hint(20, 458, ui_glyph(UG_OK, g, sizeof(g)), mp_list ? mp_list->ok : "Use This Look", 0);
    x = ui_hint(x, 458, ui_glyph(UG_BACK, g, sizeof(g)), "Back", 0);
    pick_bar[0] = x;
    pick_bar[1] = pick_bar[2] = x = ui_hint(x, 458, ui_glyph(UG_CAT, g, sizeof(g)), mp_list ? "Game" : "Page", 0);
    if (!mp_list && actor_import_sources()) pick_bar[2] = ui_hint(x, 458, ui_glyph(UG_TRI, g, sizeof(g)), pick_hides() ? "Hide Imported Models" : "Show Imported Models", 0);
    AdvEasySetTextureList(0);
}

static void mp_frame(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    menu_mouse_take(&mt);
    if (press || rept || mt.left || mt.right || mt.wheel || mt.moved || g_lobby_io.head != g_lobby_io.tail) StopAdvScreenSaver(0);
    g_lobby_io.list_on = 1;
    pick_input(press, rept, AdvGetOkButton() | BTN_START, AdvGetCancelButton());
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);
    rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    if (pick_nl()) { mp_frame_new(); return; }
    rect(304, 64, 640, 384, 0x70000000, Z_DIM + 0.0005f);
    if (gs_screen) pc_title_word_newgame(320.0f, 6.0f, 0xFFFFFFFF, 192);   /* (GAME SETUP's look rows) */
    else if (g_new_menu && !br_screen) mp_word(320.0f, 6.0f, 0xFFFFFFFF, 192, 1.0f);   /* (the new lobby's) */
    else plate_word(W_BR, 320.0f, 16.0f, 0xFFFFFFFF, 192, 1.0f);
    draw_previews();
    draw_models();
    rect(0, 384, 640, 480, 0x60000000, Z_FRONT);
    text_wrap(24, 390, gs_screen || g_new_menu ? 400 : 584, row_help(lb.row), 0.5f, 0xFFA0D0FF, 3);
    if ((gs_screen || g_new_menu) && lb.pick >= 0 && lb.pick < appear_count()) look_preview(appear_at(lb.pick), 440, 388);   /* (the voice and animations) */
    AdvEasySetTextureList(0);
}

/* ---------------------------------------------------------------- the co-op hub's locker (docs/HUB.md 5.14)
   The locker's CHARACTER MODEL page (hub_menu.c HP_LOOK) is this picker, run inside the hub's game as a page of PAUSE
   (OPTION's task: the game's font, its darkened picture behind, the room's textures pushed): the list, its games' check
   boxes, the imports shown or hidden, the pages, the mouse, touch and keys as at the title. The preview is slot 1's: the
   co-op partner's display actor and buffers (pv[1], pvb[1]; co-op is off in the hub); slot 0 is our own player's look and
   is never touched. Its scene's state is put back (scene_end), and it is released the moment the page ends (before OPTION
   puts the room's textures back). Browsing shows a look here only: confirm sets the Character Model setting (Claire's
   Model with separate looks) once, so the hub hears our look once (hub_glue.c own_look); cancel changes nothing. */
void pc_hub_look_open(const Setting* s)
{
    if (!s) return;
    pv_hub = 1;
    pc_lobby_models(s, 0);
}

int pc_hub_look_up(void) { return pv_hub && mp_set; }

void pc_hub_look_close(void)
{
    if (!pv_hub) return;
    if (mp_set) mp_close();
    pv_hub = 0;
    host_log("hub: the locker's preview released\n");
}

/* a frame's input (hub_menu.c: PAUSE's buttons, Escape and the mouse as the hub's page took it, touch taps among them):
   1 the picker ended (confirmed: the setting set; or cancelled), its preview released */
int pc_hub_look_input(int port, int esc, unsigned int ok, unsigned int cancel, const MouseTake* m)
{
    if (!pc_hub_look_up()) return 1;
    mt = *m;
    g_lobby_io.list_on = 1;
    if (esc) back();
    else pick_input(Pad[port].press, Pad[port].Rept, ok, cancel);
    if (!mp_end) return 0;
    pc_hub_look_close();
    return 1;
}

void pc_hub_look_draw(void)
{
    if (!pc_hub_look_up()) return;
    font_ok = (sys->ss_flg & 0x40) != 0;
    mp_page(1);
}

/* ---------------------------------------------------------------- the new MULTIPLAYER screens
   docs/MENUS.md "MULTIPLAYER" and docs/COOP.md "Lobby", the proposal's §2.3: MULTIPLAYER (HOST GAME, JOIN GAME, Co-op
   Settings, BACK); HOST GAME opens the lobby at once (the session is hosted, its room code shown); JOIN is one page (Room
   Code or Address, Password, Player Name, Connection, Your Character, Starting Items, Follow Host, JOIN); the LOBBY: the
   host's START GAME, Edit Game Setup, Start From, Room Password, Your Character, COPY, REMOVE PARTNER, CLOSE LOBBY; the
   guest's READY, Game Setup (read-only), Your Character, Starting Items, the host's BioRand game, LEAVE. GAME SETUP and
   the co-op settings are ui_rows.c's screen hosted here while the lobby stays open (lb.open and g_coop.lobby stay, no
   COOP_REQ_STOP: the session never drops); text fields use the character grid (text_grid.c). Requests, the session and
   the wire are the old lobby's (protocol unchanged); READY is the guest's note (MP_READY). */
enum { NP_MENU, NP_JOIN, NP_LOBBY };
enum { NS_NONE, NS_SETTINGS, NS_SETUP, NS_TEXT, NS_FLOW, NS_GEN, NS_ASK, NS_HUB, NS_REQ, NS_RUN, NS_WAIT };   /* what is over the page (NS_HUB: connecting to the hub;
                                                                                          NS_REQ: a join request from the hub, HUB.md 5.8) */
enum { NR_HUB, NR_HOST, NR_JOINPG, NR_COOPSET, NR_BACK,
       NR_CODE, NR_PW, NR_NAME, NR_CONN, NR_CHAR, NR_ITEMS, NR_FOLLOW, NR_JOIN,
       NR_START, NR_SETUP, NR_FROM, NR_ROOMPW, NR_COPY, NR_SHOWADDR, NR_KICK, NR_CLOSE,
       NR_READY, NR_GSETUP, NR_GEN, NR_LEAVE, NR_COPYSEED, NR_LISTING, NR_REQ, NR_COPYRUN, NR_PASTERUN };
static struct {
    int page, sub, text;                /* NP_*; NS_*; the row typed on the grid */
    int sel[3];                         /* per page: the row chosen (NR_*) */
    int off;                            /* frames the lobby has been without a session: it ended, back to the page before */
    int ready, asked, show_addr, ask_yes, ask_leave, offered;   /* ask_leave: NS_ASK is a guest's LEAVE */
    int wait, wait_r;                   /* NS_WAIT: frames left for the partner's game to name our native run too; START GAME's result */
    int pasting;                        /* PASTE RUN CODE asked the clipboard (lobby_io.c) */
    int esc, esc_edge;                  /* Esc held (SDL scancode 41), pressed this frame (tracked under the screens over the page too) */
    /* the co-op hub (HUB.md 5.7, 5.8): the join's code came from it (shown "From the hub"; the typed one kept in join_keep, put
       back once the join took it: a handed code is not saved); the lobby ends into the hub (hub_back); the request dialog's
       proposal and button; test aids' frame count */
    int from_hub, keep_join, to_hub, req_sel, test_f;
    uint32_t req_pid;
    char join_keep[sizeof(g_coop.join)];
} nm;
int pc_newgame_difficulty(int set);     /* host.c */

static int srv_room(void) { return g_coop.conn != COOP_CONN_DIRECT && g_coop.server[0]; }   /* hosting makes a room on the co-op server */
static int partner_in(void) { return g_coop.state == COOP_CONNECTED || g_coop.state == COOP_LOST; }

/* Start From (GAME SETUP > OVERVIEW in the lobby, setup_glue.c; the old lobby's START): New Game (the Difficulty), then the saves */
int pc_lobby_start_step(int dir)
{
    int d = pc_newgame_difficulty(-1);
    if (!n_saves) { CallSystemSe(0, 1); return g_coop.start; }
    g_coop.start = step_choice(g_coop.start < 3 ? d : g_coop.start, dir, d, 1, 3);
    lobby_settings_changed();
    return g_coop.start;
}
const char* pc_lobby_start_label(int v, char* buf, int n) { start_label(buf, n, v); return buf; }

void ui_no_gt(char* t);   /* ui_rows.c */

static int nm_rows(int* r)
{
    int n = 0;
    switch (nm.page) {
    case NP_MENU: r[n++] = NR_HUB; r[n++] = NR_HOST; r[n++] = NR_JOINPG; r[n++] = NR_COOPSET; r[n++] = NR_BACK; break;   /* (HUB first: HUB.md 5.1) */
    case NP_JOIN:
        r[n++] = NR_CODE; r[n++] = NR_PW; r[n++] = NR_NAME; r[n++] = NR_CONN; r[n++] = NR_CHAR; r[n++] = NR_ITEMS; r[n++] = NR_FOLLOW; r[n++] = NR_JOIN;
        break;
    default:
        if (lb.role == 0) {
            if (hub_request_waiting(NULL, 0, NULL)) r[n++] = NR_REQ;   /* (a join request from the co-op hub: above START GAME, HUB.md 5.8) */
            r[n++] = NR_START; r[n++] = NR_SETUP;   /* (Start From: in Edit Game Setup's OVERVIEW, as mockup 06) */
            if (srv_room()) r[n++] = NR_ROOMPW;
            r[n++] = NR_LISTING;   /* (Public / Private: HUB.md 5.9) */
            r[n++] = NR_CHAR; r[n++] = NR_COPY;
            if (brn_playing()) r[n++] = NR_COPYRUN;   /* (a native BioRand run: START GAME generated it, or a save's) */
            if (g_coop.hide_ip && !srv_room()) r[n++] = NR_SHOWADDR;
            if (partner_in()) r[n++] = NR_KICK;
            r[n++] = NR_CLOSE;
        } else {
            r[n++] = NR_READY; r[n++] = NR_GSETUP; r[n++] = NR_CHAR; r[n++] = NR_ITEMS;
            if (coop_biorand_offer(NULL)) r[n++] = NR_GEN;
            if (coop_run_missing(NULL)) r[n++] = NR_PASTERUN;
            else if (coop_biorand_need_pc(NULL)) r[n++] = NR_COPYSEED;   /* (protocol 63: we cannot generate it, Android) */
            r[n++] = NR_LEAVE;
        }
    }
    return n;
}

static int nm_value_row(int r) { return r == NR_FROM || r == NR_ITEMS || r == NR_FOLLOW || r == NR_READY || r == NR_SHOWADDR || r == NR_LISTING; }   /* left / right change it */
static int nm_opens(int r) { return r == NR_JOINPG || r == NR_COOPSET || r == NR_CONN || r == NR_CHAR || r == NR_SETUP || r == NR_GSETUP; }

static const char* nm_label(int r)
{
    static const char* const l[] = { "HUB", "HOST GAME", "JOIN GAME", "Co-op Settings", "BACK",
                                     "Room Code or Address", "Password", "Player Name", "Connection", "Your Character", "Starting Items", "Follow Host", "JOIN",
                                     "START GAME", "Edit Game Setup", "Start From", "Room Password", "", "Show Addresses", "REMOVE PARTNER", "CLOSE LOBBY",
                                     "READY", "Game Setup", "GENERATE THE HOST'S BIORAND GAME", "LEAVE", "COPY THE HOST'S SEED", "Listing", "REQUESTS", "COPY RUN CODE", "PASTE RUN CODE" };
    if (r == NR_COPY) return srv_room() ? "COPY ROOM CODE" : "COPY JOIN ADDRESS";
    return l[r];
}

static const MenuRow* your_character(void)   /* GAME SETUP's shortcut row (its value: the look) */
{
    for (int i = 0; i < menu_rows_n; i++) if (menu_rows[i].kind == ML_SHORTCUT && menu_rows[i].cat == MC_OVERVIEW) return &menu_rows[i];
    return NULL;
}

static const char* nm_value(int r, char* buf, int n)
{
    static const char* const conn[] = { "Automatic", "Direct (IP Address)", "Always Relay" };
    int k;
    buf[0] = 0;
    switch (r) {
    case NR_CODE:
        if (nm.from_hub) snprintf(buf, n, "%s", tr("From the hub"));   /* (the host's room, handed over: not shown, HUB.md 5.7) */
        else snprintf(buf, n, "%.*s", n - 1, g_coop.join[0] ? coop_shown(g_coop.join) : "-");
        break;
    case NR_PW: case NR_ROOMPW:
        k = (int)strlen(g_coop.password);
        if (!k) snprintf(buf, n, "%s", tr("None"));
        else { memset(buf, '*', (size_t)(k < n - 1 ? k : n - 1)); buf[k < n - 1 ? k : n - 1] = 0; }
        break;
    case NR_NAME: snprintf(buf, n, "%s", g_coop.name); break;
    case NR_CONN: snprintf(buf, n, "%s", tr(conn[(unsigned)g_coop.conn < 3 ? g_coop.conn : 0])); break;
    case NR_CHAR: if (your_character()) ui_rows_value(your_character(), buf, n); break;
    case NR_ITEMS: items_label(buf, n, g_coop.items); break;
    case NR_FOLLOW: case NR_SHOWADDR: snprintf(buf, n, "%s", tr((r == NR_FOLLOW ? g_coop.follow : nm.show_addr) ? "On" : "Off")); break;
    case NR_SETUP: case NR_GSETUP: setup_lobby_lines(NULL, 0, r == NR_GSETUP, buf, n); break;   /* (only the brief: no lines) */
    case NR_FROM: snprintf(buf, n, "%s", g_coop.start >= 3 ? "" : tr("New Game")); if (g_coop.start >= 3) save_label(buf, n, g_coop.start - 3); break;
    case NR_READY: snprintf(buf, n, "%s", tr(nm.ready ? "Yes" : "No")); break;
    case NR_LISTING: snprintf(buf, n, "%s", tr(hub_listing(-1) ? "Public" : "Private")); break;
    case NR_REQ: hub_request_waiting(buf, n, NULL); break;
    }
    return buf;
}

static const char* nm_help(int r)
{
    switch (r) {
    case NR_HUB: return "Meet other players, find and create games.";
    case NR_REQ: return "Players who ask to join your game from the co-op hub: accept or decline.";
    case NR_LISTING: return "Public: listed in the co-op hub for anyone to ask to join (needs a co-op server, no password). Private: only with the room code.";
    case NR_HOST: return "Open a lobby at once: your partner joins with the room code shown there while you set up the game.";
    case NR_JOINPG: return "Join your partner's lobby with a room code or an address.";
    case NR_COOPSET: return "Player name, name tag, connection, co-op server and hosting options. Shortcut: OPTION > SETTINGS > CO-OP.";
    case NR_BACK: return "Back to the title screen.";
    case NR_CODE: return "The host's room code (case and dash do not matter), or its copied join address (with a dot or colon: direct).";
    case NR_PW: return "The host's room password, or none. Not saved.";
    case NR_NAME: return "Your name, as your partner sees it.";
    case NR_CONN: return "How to connect: Automatic, Direct (IP Address) or Always Relay; the co-op server. Shortcut: SETTINGS > CO-OP.";
    case NR_CHAR: return "Your look; your partner sees it. Shortcut: GAME SETUP > CHARACTERS.";
    case NR_ITEMS: return "Join with the items saved by the host, a new inventory, or the items of one of your saves.";
    case NR_FOLLOW: return eset(&g_coop.follow)->help;
    case NR_JOIN: return "Join the host's lobby. The host starts the game.";
    case NR_START: return mp_note_ready(g_coop.peer_note) ? "Both players are ready. Start the game with this setup."
                        : partner_in() ? "Start the game with this setup. Your partner has not said READY yet." : "Start the game with this setup; your partner can join later.";
    case NR_SETUP: return "What this game is: difficulty, BioRand, rules, enemies, characters and co-op rules. The lobby stays open.";
    case NR_FROM: return "A new game, or one of your saves: you both go on from there.";
    case NR_ROOMPW: return "A password your partner types to join through the server. Changing it opens the room again (a new room code).";
    case NR_COPY: return srv_room() ? "Copy the room code for your partner." : "Copy the join address for your partner: your public address if known, else the local one.";
    case NR_SHOWADDR: return "Hide IP Addresses is on: show the join address here until you leave the lobby.";
    case NR_KICK: return "Remove your partner and reopen their place. They can rejoin with the same code.";
    case NR_CLOSE: return "Close the lobby. A partner in it leaves too.";
    case NR_READY: return "Tell the host you are ready to start.";
    case NR_GSETUP: return "The host's game setup, read-only. Your look (YOU) stays yours.";
    case NR_GEN: return "The host plays a BioRand game you do not have: generate it (it replaces your installed BioRand game), then you join.";
    case NR_LEAVE: return "Leave the host's lobby.";
    case NR_COPYRUN: return "The seed and options of this BioRand game as one line: your partner pastes it to make the same game.";
    case NR_PASTERUN: case NR_COPYSEED: return coop_biorand_need_pc(NULL) ? coop_biorand_need_pc(NULL) : "";   /* (translated there) */
    }
    return "";
}

static const char* nm_lock(int r)
{
    if (r == NR_ROOMPW && partner_in()) return "Not while a partner is in the lobby.";
    if (r == NR_LISTING && !srv_room()) return "Public games need a co-op server.";
    if (r == NR_COPY && srv_room() && !g_coop.room[0]) return "Waiting for the room code.";
    if ((r == NR_READY || r == NR_GSETUP) && g_coop.state != COOP_CONNECTED) return "Once you are in the host's lobby.";
    return NULL;
}

static void nm_page(int p)
{
    int list[16];
    nm.page = p;
    nm.sub = NS_NONE;
    nm.off = nm.asked = 0;
    if (p != NP_LOBBY) nm.ready = nm.show_addr = 0;
    nm_rows(list);
    nm.sel[p] = list[0];
    host_log("lobby: %s\n", p == NP_MENU ? "MULTIPLAYER" : p == NP_JOIN ? "JOIN" : lb.role ? "the lobby (guest)" : "the lobby (host)");
}

static void nm_text_open(int r)
{
    nm.text = r;
    nm.sub = NS_TEXT;
    switch (r) {
    case NR_CODE: tg_open("Room Code or Address", "", 79, TGK_JOIN, g_coop.hide_ip); break;   /* (empty: left empty or cancelled, the old one stays) */
    case NR_PW: case NR_ROOMPW: tg_open(r == NR_PW ? "Password" : "Room Password", g_coop.password, (int)sizeof(g_coop.password) - 1, TGK_PW, 1); break;
    default: tg_open("Player Name", g_coop.name, COOP_NAME_MAX - 1, TGK_NAME, 0); break;
    }
}

/* Room Password typed (also the test aid RECVX_HUB_LOBBY "pw"): a password makes the game Private (HUB.md 5.9), the room
   opens again with it */
static void nm_room_pw(const char* t)
{
    if (!strcmp(t, g_coop.password)) return;
    snprintf(g_coop.password, sizeof(g_coop.password), "%.63s", t);
    if (t[0] && hub_listing(-1)) { hub_listing(0); host_log("lobby: a room password: Private\n"); }
    if (hosting()) { g_coop.request = COOP_REQ_HOST; say("The room opens again with the new password: a new room code."); host_log("lobby: room password changed, the room opens again\n"); }
}

static void nm_text_take(void)
{
    const char* t = tg_text();
    switch (nm.text) {
    case NR_CODE: if (t[0]) snprintf(g_coop.join, sizeof(g_coop.join), "%s", t); break;   /* (left empty: the old one stays) */
    case NR_PW: snprintf(g_coop.password, sizeof(g_coop.password), "%.63s", t); break;
    case NR_ROOMPW: nm_room_pw(t); break;
    default:
        while (*t == ' ') t++;
        if (*t) snprintf(g_coop.name, sizeof(g_coop.name), "%.*s", (int)sizeof(g_coop.name) - 1, t);
    }
    lobby_settings_changed();
}

/* the co-op settings (SETTINGS > CO-OP alone) over the page, at row ref (NULL: the first) */
static void nm_settings(const char* ref)
{
    const MenuRow* m = NULL;
    for (int i = 0; ref && i < menu_rows_n; i++) if (menu_rows[i].cat == MC_COOP && menu_rows[i].ref && !strcmp(menu_rows[i].ref, ref)) m = &menu_rows[i];
    ui_rows_open(MS_SETTINGS, "MULTIPLAYER");
    ui_rows_only(MC_COOP);
    ui_rows_goto(MC_COOP, m);
    nm.sub = NS_SETTINGS;
}

static void nm_leave_lobby(void)
{
    g_coop.request = COOP_REQ_STOP;
    CallSystemSe(0, 0);
    host_log("lobby: LEAVE\n");
    nm_page(NP_JOIN);
    nm.to_hub = hub_back(NULL);   /* (a lobby from the co-op hub: back into the hub, D6) */
}

static void nm_close_lobby(void)
{
    g_coop.request = COOP_REQ_STOP;
    setup_lobby_type(0);
    CallSystemSe(0, 0);
    host_log("lobby: CLOSE LOBBY\n");
    nm_page(NP_MENU);
    nm.to_hub = hub_back(NULL);
}

/* START GAME (result r) with a native BioRand run, this game's just now: the partner's game has two seconds to find it too
   and tell (NS_WAIT), then r. Without it both stay in the lobby until it has it (PASTE RUN CODE) and START GAME again starts */
static int run_wait(int r)
{
    if (!coop_run_missing(NULL)) return r;
    if (nm.sub != NS_WAIT) { nm.sub = NS_WAIT; nm.wait = 120; nm.wait_r = r; }
    if (nm.wait-- > 0) return 0;
    nm.sub = NS_NONE;
    say(coop_biorand_need_pc(NULL));
    nm.sel[NP_LOBBY] = NR_COPYRUN;
    CallSystemSe(0, 1);
    host_log("lobby: START GAME waits: the partner does not have our BioRand run\n");
    return 0;
}

/* START GAME: 0 not now, 2 a new game, 3 the chosen save */
static int nm_start(void)
{
    int r;
    const char* pc = brn_playing() ? NULL : coop_biorand_need_pc(NULL);   /* (a native run: once it is made or found, run_wait) */
    if (pc) {   /* (protocol 63) an Android partner without our BioRand pack: it cannot generate it, it would stall */
        say(pc);
        CallSystemSe(0, 1);
        host_log("lobby: START GAME refused: the partner cannot generate our BioRand pack\n");
        return 0;
    }
    if (g_coop.state == COOP_CONNECTED && !mp_note_ready(g_coop.peer_note) && !nm.asked) {
        nm.asked = 1;
        say("Your partner is not ready yet. START GAME again to start anyway.");
        CallSystemSe(0, 1);
        return 0;
    }
    nm.asked = 0;
    if (g_coop.start >= 3) return (r = go_save()) ? run_wait(r) : 0;
    r = setup_lobby_start(g_coop.start);
    if (r == 1) { nm.sub = NS_FLOW; return 0; }
    CallSystemSe(0, 3);
    return 2;
}

static void nm_change(int r, int dir)
{
    switch (r) {
    case NR_FROM: pc_lobby_start_step(dir); break;
    case NR_ITEMS: g_coop.items = step_choice(g_coop.items, dir, COOP_ITEMS_HOST, 2, 0); break;
    case NR_FOLLOW: g_coop.follow ^= 1; break;
    case NR_SHOWADDR: nm.show_addr ^= 1; break;
    case NR_LISTING:   /* (Public: no password; hub_glue.c publishes it while we host, in the lobby and in game) */
        if (nm_lock(r)) { say(nm_lock(r)); CallSystemSe(0, 1); return; }
        hub_listing(!hub_listing(-1));
        if (hub_listing(-1) && g_coop.password[0]) {
            g_coop.password[0] = 0;
            if (hosting()) g_coop.request = COOP_REQ_HOST;   /* (the room opens again without it: a new room code) */
            say("Public games have no password.");
        }
        host_log("lobby: listing %s\n", hub_listing(-1) ? "Public" : "Private");
        break;
    case NR_READY:
        if (nm_lock(r)) { say(nm_lock(r)); CallSystemSe(0, 1); return; }
        nm.ready ^= 1;
        host_log("lobby: %s\n", nm.ready ? "READY" : "not ready");
        break;
    default: return;
    }
    CallSystemSe(0, 2);
    lobby_settings_changed();
}

/* Confirm on row r: 0 stay, 1 back to the title, 2 a new game, 3 the chosen save */
static int nm_activate(int r)
{
    if (nm_lock(r) && r != NR_READY) { say(nm_lock(r)); CallSystemSe(0, 1); return 0; }
    switch (r) {
    case NR_HUB: {   /* the co-op hub: connect (at most 10 s, CANCEL), then the hub's game (hub_glue.c) */
        const char* why = hub_start();
        if (why) { say(why); CallSystemSe(0, 1); return 0; }
        CallSystemSe(0, 3);
        nm.sub = NS_HUB;
        nm.ask_yes = 0;
        host_log("lobby: HUB\n");
        return 0;
    }
    case NR_HOST:
        if (g_coop.conn == COOP_CONN_SERVER && !g_coop.server[0]) { say("Always Relay needs a co-op server: set it in Co-op Settings."); CallSystemSe(0, 1); return 0; }
        if (!nm_hub_host || !hub_game(-1)) setup_lobby_type(biorand_setting() && biorand_pack());   /* (the old lobby rule BIORAND: the
                                                       Game Type it starts with; a game set up in the co-op hub keeps its own) */
        lb.role = 0;
        if (!nm_hub_host) hub_listing(0);   /* (HOST GAME: Private by default, D2; from the hub's CREATE GAME: as chosen there) */
        nm_hub_host = 0;
        g_coop.request = COOP_REQ_HOST;
        CallSystemSe(0, 3);
        nm_page(NP_LOBBY);
        return 0;
    case NR_JOINPG: CallSystemSe(0, 3); nm_page(NP_JOIN); return 0;
    case NR_COOPSET: CallSystemSe(0, 3); nm_settings(NULL); return 0;
    case NR_CONN: CallSystemSe(0, 3); nm_settings("Connection"); return 0;
    case NR_BACK: CallSystemSe(0, 0); hub_back(NULL); return 1;   /* (from the co-op hub, after a failed HOST GAME: into the hub) */
    case NR_CODE: case NR_PW: case NR_ROOMPW: case NR_NAME: nm_text_open(r); return 0;
    case NR_CHAR: CallSystemSe(0, 3); setup_lobby_open(lb.role || nm.page == NP_JOIN, MC_CHARACTERS, 1); nm.sub = NS_SETUP; return 0;   /* (a guest's view: YOU its own) */
    case NR_SETUP: case NR_GSETUP: CallSystemSe(0, 3); setup_lobby_open(r == NR_GSETUP, -1, 0); nm.sub = NS_SETUP; return 0;
    case NR_JOIN:
        if (!g_coop.join[0]) { say("Enter the host's room code or address first."); CallSystemSe(0, 1); nm.sel[NP_JOIN] = NR_CODE; return 0; }
        lb.role = 1;
        hand_items();
        g_coop.request = COOP_REQ_JOIN;
        CallSystemSe(0, 3);
        nm_page(NP_LOBBY);
        return 0;
    case NR_START: return nm_start();
    case NR_COPY:
        if (srv_room()) snprintf(g_lobby_io.clip, sizeof(g_lobby_io.clip), "%.4s-%.4s", g_coop.room, g_coop.room + 4);
        else join_address(g_lobby_io.clip, sizeof(g_lobby_io.clip));
        __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
        say(srv_room() ? "Room code copied." : "Join address copied.");
        CallSystemSe(0, 3);
        return 0;
    case NR_KICK: g_coop.request = COOP_REQ_KICK; say("Partner removed. They can rejoin with the same code."); CallSystemSe(0, 0); return 0;
    case NR_CLOSE:
        if (partner_in()) { nm.sub = NS_ASK; nm.ask_yes = nm.ask_leave = 0; CallSystemSe(0, 3); return 0; }
        nm_close_lobby();
        return 0;
    case NR_GEN: CallSystemSe(0, 3); pc_biorand_flow_open(3, 0); nm.sub = NS_GEN; return 0;
    case NR_COPYSEED: {
        const char* seed = "";
        coop_biorand_need_pc(&seed);
        if (!seed[0]) { say("The host's seed string has not come yet."); CallSystemSe(0, 1); return 0; }
        snprintf(g_lobby_io.clip, sizeof(g_lobby_io.clip), "%s", seed);
        __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
        say("Seed string copied. On a PC: GAME SETUP, BIORAND, PASTE SEED STRING, then START GAME makes the pack.");
        CallSystemSe(0, 3);
        return 0;
    }
    case NR_COPYRUN: {
        int ok = brn_runs_find(pack_ini()->seed, (unsigned)pack_ini()->id, g_lobby_io.clip, sizeof(g_lobby_io.clip));
        if (ok) __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
        say(ok ? "Run code copied." : "This run has no run code.");
        if (ok) host_log("lobby: copied run code %s\n", g_lobby_io.clip);
        CallSystemSe(0, ok ? 3 : 1);
        return 0;
    }
    case NR_PASTERUN: nm.pasting = 1; __atomic_store_n(&g_lobby_io.paste_req, 1, __ATOMIC_RELEASE); CallSystemSe(0, 3); return 0;   /* (nm_frame) */
    case NR_REQ:   /* a join request from the co-op hub: ACCEPT / DECLINE / MUTE, DECLINE chosen first (HUB.md 5.8) */
        if (!hub_request_waiting(NULL, 0, &nm.req_pid)) return 0;
        nm.sub = NS_REQ;
        nm.req_sel = 1;
        CallSystemSe(0, 3);
        return 0;
    case NR_LEAVE: nm.sub = NS_ASK; nm.ask_yes = 0; nm.ask_leave = 1; CallSystemSe(0, 3); return 0;   /* (asked, as CLOSE LOBBY) */
    default: if (nm_value_row(r)) nm_change(r, 1); return 0;
    }
}

/* Cancel: 1 back to the title */
static int nm_back(void)
{
    if (nm.page == NP_MENU) { CallSystemSe(0, 0); hub_back(NULL); return 1; }   /* (a lobby from the co-op hub: the title enters it again) */
    if (nm.page == NP_JOIN) { CallSystemSe(0, 0); nm_page(NP_MENU); return 0; }
    return nm_activate(lb.role ? NR_LEAVE : NR_CLOSE);
}

/* the rows' place: the page's right half (the models stand on the left) */
static float nm_x(void) { return nm.page == NP_LOBBY ? 244.0f : 312.0f; }   /* the lobby: right of its two models (mockup 06) */
#define NX nm_x()
#define NV 470.0f
#define NX1 628.0f
static float nm_y0(void) { return nm.page == NP_LOBBY ? 220.0f : nm.page == NP_JOIN ? 84.0f : 120.0f; }
/* Arabic (lang_rtl_text): the rows (and the lobby's room code and GAME SETUP box) mirrored in their own place right of the
   models, NX - 10 .. NX1 + 2 (the models stay where they are); the breadcrumb, help and STATUS about the screen's middle */
static int nrtl;
static float rx(float x, float w) { return nrtl ? NX - 10 + NX1 + 2 - x - w : x; }
static float fx(float x, float w) { return nrtl ? 640 - x - w : x; }
static void rtext(float x, float y, const char* s, float sc, unsigned int argb) { text(rx(x, text_w(s, sc)), y, s, sc, argb); }
static void rrect(float x0, float y0, float x1, float y1, unsigned int argb, float z) { rect(rx(x0, x1 - x0), y0, rx(x0, x1 - x0) + x1 - x0, y1, argb, z); }
static void rarrow(float x, float y, int dir, unsigned int argb) { arrow(rx(x, 0), y, nrtl ? -dir : dir, argb); }
static int fwrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int lines)
{
    int n;
    wrap_right = nrtl;
    n = text_wrap(fx(x, w), y, w, s, sc, argb, lines);
    wrap_right = 0;
    return n;
}
static float nm_h(void) { return nm.page == NP_MENU ? 30.0f : 20.0f; }
static float nm_sc(void) { return nm.page == NP_MENU ? 0.7f : 0.55f; }

static int nm_at(const int* list, int n, float x, float y)
{
    if (x < NX - 10 || x > NX1 + 4) return -1;
    for (int i = 0; i < n; i++) if (y >= nm_y0() + i * nm_h() - 2 && y < nm_y0() + (i + 1) * nm_h() - 2) return i;
    return -1;
}

/* the page's input (nothing over it): 0 stay, else what pc_lobby returns */
static int nm_input(const int* list, int n)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept, ok = AdvGetOkButton(), cancel = AdvGetCancelButton();
    int esc = nm.esc_edge, hit, i;
    float x;
    for (i = 0; i < n && list[i] != nm.sel[nm.page]; i++) {}
    if (i >= n) { i = 0; nm.sel[nm.page] = list[0]; }
    menu_mouse_take(&mt);
    x = rx(mt.x, 0);   /* (hit-tested left to right) */
    ui_device(press, mt.moved || mt.left || mt.right || esc);
    if (press || rept || mt.left || mt.right || mt.moved || esc) StopAdvScreenSaver(0);
    hit = nm_at(list, n, x, mt.y);
    if (hit >= 0 && (mt.moved || mt.left) && hit != i) { i = hit; nm.sel[nm.page] = list[i]; CallSystemSe(0, 2); }
    if (mt.left && hit >= 0) {
        if (nm_value_row(list[i]) && x >= NV - 16) { nm_change(list[i], (x < NV + 4) != nrtl ? -1 : 1); return 0; }
        return nm_activate(list[i]);
    }
    if (mt.right || esc || (press & cancel)) return nm_back();
    if ((press & BTN_START) && nm.page == NP_LOBBY && lb.role == 0) { nm.sel[nm.page] = NR_START; return nm_activate(NR_START); }   /* (the screen's main button) */
    if ((press & 0x10) && nm.page == NP_LOBBY && lb.role == 0 && !nm_lock(NR_COPY)) return nm_activate(NR_COPY);   /* (Triangle: COPY ROOM CODE, mockup 06) */
    if (rept & (BTN_UP | BTN_DOWN)) { nm.sel[nm.page] = list[(i + ((rept & BTN_UP) ? n - 1 : 1)) % n]; CallSystemSe(0, 2); }
    else if ((rept & (BTN_LEFT | BTN_RIGHT)) && nm_value_row(list[i])) nm_change(list[i], (rept & BTN_LEFT) ? -1 : 1);
    else if (press & (ok | BTN_START)) return nm_activate(list[i]);
    return 0;
}

static void nm_background(void)
{
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened */
    rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    mp_word(320.0f, 6.0f, 0xFFFFFFFF, 192, 1.0f);
}

/* the lobby's top right: the room code (host) or the host (guest), then the GAME SETUP box */
static void nm_lobby_info(void)
{
    char t[160], lines[10][128];
    const char* ch;
    float y = 64;
    int n, i;
    if (lb.role == 0) {
        if (srv_room()) {
            rtext(NX, y, "ROOM CODE", 0.5f, 0xFFD6B668);
            if (g_coop.room[0]) snprintf(t, sizeof(t), "%.4s-%.4s", g_coop.room, g_coop.room + 4);
            else snprintf(t, sizeof(t), "%s", tr("..."));
            rtext(NX, y + 15, t, 0.95f, 0xFFFFFFFF);
            snprintf(t, sizeof(t), tr("via %s"), coop_shown(g_coop.server));
            rtext(NX + text_w("XXXX-XXXX", 0.95f) + 14, y + 26, t, 0.42f, 0xFFA0A0A0);
        } else {
            char* code;
            rtext(NX, y, "JOIN ADDRESS", 0.5f, 0xFFD6B668);
            join_address(t, sizeof(t));
            if ((code = strchr(t, '#'))) *code++ = 0;   /* (the code on a line of its own, as the old lobby) */
            rtext(NX, y + 15, nm.show_addr ? t : coop_shown(t), 0.55f, 0xFFFFFFFF);
            if (code) { char c[32]; snprintf(c, sizeof(c), tr("CODE %.4s-%.4s"), code, code + 4); rtext(NX, y + 31, c, 0.45f, 0xFFFFFFFF); }
            rtext(NX + 150, y + 32, "COPY JOIN ADDRESS: both", 0.38f, 0xFFA0A0A0);
        }
    } else {
        rtext(NX, y, "HOST", 0.5f, 0xFFD6B668);
        rtext(NX, y + 15, g_coop.state == COOP_CONNECTED && g_coop.peer_name[0] ? coop_peer_label() : tr("Joining..."), 0.8f, 0xFFFFFFFF);
    }
    y = 112;
    rrect(NX - 8, y - 2, NX1 + 2, 214, 0x30FFFFFF, Z_FRONT - 0.001f);
    rtext(NX, y, "GAME SETUP", 0.5f, 0xFFD6B668);
    y += 16;
    if (lb.role && (ch = setup_host_changed())) {   /* what the host just changed */
        snprintf(t, sizeof(t), tr("Host changed: %s"), ch);
        wrap_right = nrtl;
        text_wrap(rx(NX, NX1 - NX - 4), y, NX1 - NX - 4, t, 0.42f, 0xFFFFE080, 1);
        wrap_right = 0;
        y += 13;
    }
    n = setup_lobby_lines(lines, 10, lb.role, NULL, 0);
    for (i = 0; i < n && y < 204; i++, y += 13) {
        float w = text_w(lines[i], 0.42f), sc = w > NX1 - NX - 4 ? 0.42f * (NX1 - NX - 4) / w : 0.42f;
        rtext(NX, y, lines[i], sc, i ? 0xFFC8C8C2 : 0xFFFFFFFF);
    }
}

static void nm_draw(const int* list, int n)
{
    char v[160], g[40];
    float x, h = nm_h(), sc = nm_sc();
    int i;
    nrtl = lang_rtl_text();
    nm_background();
    {   /* the breadcrumb (the font has no '>': an arrow) */
        const char* p2 = nm.page == NP_JOIN ? "JOIN GAME" : "LOBBY";
        x = 20 + text_w("MULTIPLAYER", 0.45f);
        text(fx(20, text_w("MULTIPLAYER", 0.45f)), 44, "MULTIPLAYER", 0.45f, 0xFFA0A09B);
        if (nm.page != NP_MENU) { arrow(fx(x + 12, 0), 51, nrtl ? -1 : 1, 0xFFA0A09B); text(fx(x + 20, text_w(p2, 0.45f)), 44, p2, 0.45f, 0xFFA0A09B); }
        rect(20, 60, 620, 61, 0x80FFFFFF, Z_FRONT);
    }
    lobby_look = nm.page == NP_LOBBY;   /* (the names, READY and the ping above the models: draw_previews) */
    draw_previews();
    lobby_look = 0;
    if (nm.page == NP_LOBBY) nm_lobby_info();
    for (i = 0; i < n; i++) {
        float y = nm_y0() + i * h;
        int r = list[i], sel = r == nm.sel[nm.page];
        const char* lock = nm_lock(r);
        unsigned int col = lock ? (sel ? 0xFF9A9A9A : 0xFF686868) : sel ? 0xFFFFFFFF : 0xFFA0A09B;
        float lw, room, ls;
        if (sel) { rrect(NX - 10, y - 2, NX1 + 2, y + h - 3, 0x40FFFFFF, Z_FRONT); rrect(NX - 10, y - 2, NX - 7, y + h - 3, 0xFFD6B668, Z_FRONT + 0.001f); }
        nm_value(r, v, sizeof(v));
        lw = text_w(nm_label(r), sc);
        room = v[0] ? NV - NX - 12 : NX1 - NX - 16;   /* (a long label: narrower) */
        ls = lw > room ? sc * room / lw : sc;
        rtext(NX, y + (sc - ls) * 14, nm_label(r), ls, col);
        if (v[0]) {
            float w = text_w(v, sc), lim = NX1 - NV - (nm_value_row(r) || nm_opens(r) ? 26 : 4), s2 = w > lim ? sc * lim / w : sc;
            rtext(NV + (nm_value_row(r) ? 12 : 0), y + (sc - s2) * 14, v, s2, col);
            if (nm_value_row(r)) { rarrow(NV, y + 9, -1, col); rarrow(NV + 12 + (w > lim ? lim : w) + 12, y + 9, 1, col); }
        }
        if (nm_opens(r)) rarrow(NX1 - 4, y + (nm.page == NP_MENU ? 14 : 9), 1, col);
    }
    /* help and status, the button bar */
    rect(0, 384, 640, 480, 0x60000000, Z_FRONT);
    rect(20, 386, 620, 387, 0x80FFFFFF, Z_FRONT + 0.001f);
    text(fx(20, text_w(nm_label(nm.sel[nm.page]), 0.55f)), 390, nm_label(nm.sel[nm.page]), 0.55f, 0xFFFFFFFF);
    if (lb.msg_t > 0) { lb.msg_t--; fwrap(20, 408, 380, lb.msg, 0.45f, 0xFFFFE080, 3); }
    else {   /* (a help's " > " drawn as ", ": the font's '>' is a picture) */
        char h[400];
        snprintf(h, sizeof(h), "%s", tr(nm_lock(nm.sel[nm.page]) ? nm_lock(nm.sel[nm.page]) : nm_help(nm.sel[nm.page])));
        ui_no_gt(h);
        fwrap(20, 408, 380, h, 0.45f, nm_lock(nm.sel[nm.page]) ? 0xFFFFB050 : 0xFFC8C8C2, 3);
    }
    text(fx(412, text_w("STATUS", 0.5f)), 390, "STATUS", 0.5f, 0xFFD6B668);
    fwrap(412, 408, 210, g_coop.status[0] ? coop_shown(g_coop.status) : session_on() ? (hosting() ? "Waiting for a partner" : "Joining...") : "Not connected",
          0.42f, !session_on() && g_coop.status[0] ? 0xFFFFC060 : 0xFFC8C8C2, 3);
    rect(20, 452, 620, 453, 0x80FFFFFF, Z_FRONT + 0.001f);
    x = ui_hint(20, 458, ui_glyph(UG_OK, g, sizeof(g)), "Select", 0);
    x = ui_hint(x, 458, ui_glyph(UG_BACK, g, sizeof(g)), nm.page == NP_LOBBY ? (lb.role ? "Leave" : "Close Lobby") : "Back", 0);
    if (nm.page == NP_LOBBY && lb.role == 0 && ui_pad()) {
        x = ui_hint(x, 458, ui_glyph(UG_START, g, sizeof(g)), "Start Game", 0);
        x = ui_hint(x, 458, ui_glyph(UG_DEFAULT, g, sizeof(g)), srv_room() ? "Copy Code" : "Copy Address", 0);   /* (Triangle) */
    }
    if (nm_value_row(nm.sel[nm.page])) ui_hint(x, 458, ui_glyph(UG_CHANGE, g, sizeof(g)), "Change", 0);
}

static void nm_open(void)
{
    memset(&nm, 0, sizeof(nm));
    nm.esc = 1;   /* (an Esc still down from the title menu) */
    ui_device(1, 0);   /* (the button bar: the device that opened it) */
    if (hosting()) setup_lobby_type(biorand_setting() && biorand_pack());   /* (hosted through F3: the Game Type its rule says) */
    nm_page(session_on() ? NP_LOBBY : NP_MENU);
    if (nm_hub_host == 1 && nm.page == NP_MENU) { host_log("lobby: hosting for the hub\n"); nm_activate(NR_HOST); }   /* (hub_pending) */
    else if (nm_hub_host == 2 && nm.page == NP_MENU) { host_log("lobby: joining from the hub\n"); nm_page(NP_JOIN); }   /* (nm_frame: hub_join_take) */
    nm_hub_host = 0;
}

/* the lobby closes (the game starts, BACK, a soft reset): what is over the page goes with it */
static void nm_shut(void)
{
    switch (nm.sub) {
    case NS_SETTINGS: ui_rows_close(); ui_rows_only(-1); break;
    case NS_SETUP: setup_lobby_close(); break;
    case NS_TEXT: tg_close(); break;
    case NS_FLOW: case NS_GEN: pc_biorand_menu_close(); pc_brn_flow_close(); break;
    case NS_RUN: pc_brn_flow_close(); break;
    }
    nm.sub = NS_NONE;
    setup_lobby_type(0);   /* (NEW GAME's Game Type starts Standard) */
}

/* the lobby's frame: 0 stay, 1 back to the title menu, 2 a new game, 3 the chosen save */
static int nm_frame(void)
{
    int list[16], n, r = 0;
    char note[64];
    if (mp_set && mp_end) mp_close();   /* (a look row's 3D picker: the frame after, the press that ended it is not ours) */
    if (mp_set) { mp_frame(); return 0; }
    {
        const bool* k = bind_keys();
        int down = k && k[41];
        nm.esc_edge = down && !nm.esc && pad_game_input_enabled();
        nm.esc = down;
    }
    font_ok = font_ready();
    if (session_on()) lb.role = !g_coop.host;   /* (F3 may host or join meanwhile) */
    {   /* the co-op hub (HUB.md 5.7): the host's game handed its room over: we join it, as typed into JOIN GAME (again with a
           newer one: a re-handoff after the host's room was lost). The code is not saved: the typed one comes back once
           the join took it (coop_glue.c start copies it) */
        char code[9], pw[sizeof(g_coop.password)];
        if (!hosting() && hub_join_take(code, pw, sizeof(pw))) {
            if (!nm.keep_join) { memcpy(nm.join_keep, g_coop.join, sizeof(nm.join_keep)); nm.keep_join = 1; }
            snprintf(g_coop.join, sizeof(g_coop.join), "%s", code);
            snprintf(g_coop.password, sizeof(g_coop.password), "%s", pw);
            memset(pw, 0, sizeof(pw));
            if (nm.sub) nm_shut();
            nm.from_hub = 1;
            lb.role = 1;
            hand_items();
            g_coop.request = COOP_REQ_JOIN;
            nm_page(NP_LOBBY);
        } else if (nm.keep_join && !g_coop.request) {
            memcpy(g_coop.join, nm.join_keep, sizeof(g_coop.join));
            nm.keep_join = 0;
        }
    }
    if (nm.page != NP_LOBBY && session_on() && !g_coop.request && !nm.sub) nm_page(NP_LOBBY);   /* (joined through F3 or --coop-join: its lobby) */
    if (nm.page == NP_LOBBY && !session_on() && !g_coop.request) {   /* the session ended (closed, refused, the host left): the page before */
        if (++nm.off > 2) {
            nm_shut();   /* (any page over the lobby: BioRand's dialogs too) */
            if (g_coop.status[0]) say(coop_shown(g_coop.status));
            nm_page(lb.role ? NP_JOIN : NP_MENU);
            /* a guest from the co-op hub: back there, with why. The host stays: its session ends here only when hosting
               failed (its own CLOSE LOBBY left this page already), e.g. "Port 7141 is in use" with a co-op server on the
               same machine; bounced into the hub the reason went by unseen. MULTIPLAYER shows it, HOST GAME tries again
               (an accepted guest still waits for the room), BACK goes into the hub (nm_back) */
            if (lb.role) nm.to_hub = hub_back(g_coop.status[0] ? coop_shown(g_coop.status) : NULL);
            else if (hub_return_shown()) host_log("lobby: hosting for the hub failed: %s\n", g_coop.status);
        }
    } else nm.off = 0;
    /* what we chose, for the partner's screen (the old lobby's notes; READY in front of a guest's) */
    if (lb.role == 0) { start_label(note, sizeof(note), g_coop.start); snprintf(g_coop.note, sizeof(g_coop.note), "Starts: %.*s", (int)sizeof(g_coop.note) - 9, note); }
    else {
        if (g_coop.items == COOP_ITEMS_HOST) snprintf(note, sizeof(note), "Items saved by host");
        else if (g_coop.items < 0) snprintf(note, sizeof(note), "New inventory");
        else { char it[48]; items_label(it, sizeof(it), g_coop.items); snprintf(note, sizeof(note), "Items: %.40s", it); }
        snprintf(g_coop.note, sizeof(g_coop.note), "%s%.*s", nm.ready ? MP_READY : "", (int)sizeof(g_coop.note) - 8, note);
    }
    if (joining() && lb.items_sent != g_coop.items) hand_items();
    if (hosting()) {   /* the host's Game Type: the installed BioRand game is this setup's, the guest is told (biorand_next) */
        int want = setup_lobby_bio() && setup_lobby_bio_ready();
        if (want != biorand_setting() && !biorand_locked()) biorand_toggle();
        if (nm.sub != NS_FLOW && g_coop.start < 3 && !setup_lobby_run()) brn_stop();   /* (Game Type changed: a run made for START GAME is not the next game's) */
    }
    if (joining()) {
        setup_track();
        if (coop_biorand_offer(NULL) && !nm.offered) {   /* the host's BioRand game is not ours: its row, chosen */
            nm.offered = 1;
            nm.sel[NP_LOBBY] = NR_GEN;
            say("The host plays a BioRand game you do not have. Generate it to play.");
        } else if (coop_biorand_need_pc(NULL) && !nm.offered) {   /* (protocol 63) we cannot generate it: what to do, its row chosen */
            nm.offered = 1;
            nm.sel[NP_LOBBY] = coop_run_missing(NULL) ? NR_PASTERUN : NR_COPYSEED;
            say(coop_biorand_need_pc(NULL));
        } else if (!coop_biorand_offer(NULL) && !coop_biorand_need_pc(NULL)) nm.offered = 0;
    }
    if (nm.pasting && __atomic_load_n(&g_lobby_io.paste_req, __ATOMIC_ACQUIRE) == 2) {   /* a guest: the host's run, made from its code */
        char ver[24];
        unsigned seed;
        nm.pasting = 0;
        __atomic_store_n(&g_lobby_io.paste_req, 0, __ATOMIC_RELEASE);
        if (coop_run_missing(&seed) && nm.sub == NS_NONE) {
            const char* why = !pc_brn_regen(g_lobby_io.paste, 0, ver, sizeof(ver)) ? ver[0] ? "This run code is another version's: both players need the same version." : "The clipboard has no run code." :
                              strtoul(g_lobby_io.paste + strspn(g_lobby_io.paste, " \t\r\n"), NULL, 10) != seed ? "That run code is not the host's game." :
                              pc_brn_code_locks(g_lobby_io.paste) ? "This run code uses locked doors, which this version does not offer yet." : NULL;
            if (why) { say(why); CallSystemSe(0, 1); }
            else if (pc_brn_regen(g_lobby_io.paste, 1, ver, sizeof(ver))) nm.sub = NS_RUN;
        }
    }
    n = nm_rows(list);
    switch (nm.sub) {
    case NS_SETTINGS:   /* SETTINGS > CO-OP alone */
        nm_background();
        if (ui_rows_run(AdvWork.PortId, 1) == UR_BACK) { ui_rows_close(); ui_rows_only(-1); nm.sub = NS_NONE; }
        break;
    case NS_SETUP:   /* GAME SETUP in the lobby (setup_glue.c) */
        nm_background();
        switch (pc_setup_lobby()) {
        case 1: nm.sub = NS_NONE; break;
        case 2: nm.sub = NS_NONE; nm.sel[NP_LOBBY] = NR_START; r = nm_start(); break;
        case 3: r = 2; break;   /* (BioRand generated: the game starts) */
        }
        break;
    case NS_TEXT: {   /* the character grid */
        int k;
        nm_background();
        if ((k = tg_run(AdvWork.PortId))) { if (k > 0) nm_text_take(); tg_close(); nm.sub = NS_NONE; }
        break;
    }
    case NS_FLOW:   /* START GAME's BioRand dialogs (generate, then start) */
        nm_background();
        if ((r = setup_flow_frame()) == 1) { nm.sub = NS_NONE; r = 0; }
        else if (r == 2) r = run_wait(r);
        break;
    case NS_WAIT:
        nm_background();
        r = run_wait(nm.wait_r);
        break;
    case NS_GEN:   /* a guest: the host's BioRand game generated (biorand_menu.c answers the host when it closes) */
        nm_background();
        if (pc_biorand_flow()) nm.sub = NS_NONE;
        break;
    case NS_RUN:   /* a guest: the host's native run is made from its code (biorand_from_host compares it) */
        nm_background();
        if ((r = pc_brn_flow()) == 2 && coop_run_missing(NULL) && !coop_run_is_host()) {   /* (the host's seed with other options: biorand_from_host drops it) */
            say("That run code is not the host's game.");
            CallSystemSe(0, 1);
        }
        if (r) nm.sub = NS_NONE;
        r = 0;
        break;
    case NS_HUB: {   /* "Connecting to the hub..." with CANCEL: connected, the hub's game starts (a new game, Normal: hub_new_game) */
        unsigned int press = Pad[AdvWork.PortId].press;
        const char* q = "Connecting to the hub...";
        float y0, y1;
        int st = hub_ready(), hit;
        menu_mouse_take(&mt);
        pc_ui_dialog_place(q, NULL, 0.5f, 1, 0, &y0, &y1);
        hit = pc_ui_dialog_hit(y1, "CANCEL", NULL, 0, mt.x, mt.y);
        if (st > 0) {
            nm.sub = NS_NONE;
            host_log("lobby: the hub is connected: its game starts\n");
            sys->gm_mode = 0;
            r = 2;
        } else if (st < 0) {
            char t[TR_TEXT_MAX];
            uint32_t d = 0;
            int code = hubc_error(&d);   /* (first: d is its detail) */
            hub_error_text(code, d, t, sizeof(t));
            hub_cancel();
            nm.sub = NS_NONE;
            say(t);
            CallSystemSe(0, 1);
        } else if ((mt.left && hit == 0) || mt.right || nm.esc_edge || (press & (AdvGetOkButton() | AdvGetCancelButton()))) {
            hub_cancel();
            nm.sub = NS_NONE;
            CallSystemSe(0, 0);
            host_log("lobby: HUB cancelled\n");
        }
        nm_background();
        if (nm.sub == NS_HUB) pc_ui_dialog(y0, y1, 0.303f, q, NULL, 0.5f, 0xFFC8C8C2, 1, "CANCEL", NULL, 0, 0);
        break;
    }
    case NS_REQ: {   /* a join request from the co-op hub (HUB.md 5.8): ACCEPT / DECLINE / MUTE, DECLINE chosen first */
        static const char* const b[3] = { "ACCEPT", "DECLINE", "MUTE" };
        unsigned int press = Pad[AdvWork.PortId].press;
        char who[40], q[TR_TEXT_MAX];
        float y0, y1;
        int hit;
        uint32_t pid = 0;
        nm_background();
        if (!hub_request_waiting(who, sizeof(who), &pid) || pid != nm.req_pid) { nm.sub = NS_NONE; break; }   /* (timed out, cancelled) */
        tr_snprintf(q, sizeof(q), tr("%s asks to join your game."), who);
        menu_mouse_take(&mt);
        pc_ui_tight_apos(1);
        pc_ui_dialog_place(q, NULL, 0.5f, 1, 0, &y0, &y1);
        hit = pc_ui_dialog_btns_hit(y1, b, 3, mt.x, mt.y);
        if (hit >= 0 && (mt.moved || mt.left) && hit != nm.req_sel) { nm.req_sel = hit; CallSystemSe(0, 2); }
        if (press & BTN_LEFT) { nm.req_sel = (nm.req_sel + 2) % 3; CallSystemSe(0, 2); }
        else if (press & BTN_RIGHT) { nm.req_sel = (nm.req_sel + 1) % 3; CallSystemSe(0, 2); }
        else if ((mt.left && hit >= 0) || (press & (AdvGetOkButton() | BTN_START))) {
            nm.sub = NS_NONE;
            CallSystemSe(0, nm.req_sel == 0 ? 3 : 0);
            hub_ask_answer(pid, nm.req_sel == 0 ? HUB_ANS_ACCEPT : nm.req_sel == 2 ? HUB_ANS_MUTE : HUB_ANS_DECLINE);
        } else if (mt.right || (press & AdvGetCancelButton()) || nm.esc_edge) { nm.sub = NS_NONE; CallSystemSe(0, 0); }   /* (it stays: its row) */
        if (nm.sub == NS_REQ) pc_ui_dialog_btns(y0, y1, 0.303f, q, NULL, 0.5f, 0xFFC8C8C2, 1, b, 3, nm.req_sel);
        pc_ui_tight_apos(0);
        break;
    }
    case NS_ASK: {   /* CLOSE LOBBY with a partner in it, a guest's LEAVE */
        const char* q = nm.ask_leave ? "Leave the lobby?" : "Close the lobby?";
        const char* q2 = nm.ask_leave ? "The host's lobby stays open." : "Your partner leaves too.";
        unsigned int press = Pad[AdvWork.PortId].press;
        float y0, y1;
        int hit;
        menu_mouse_take(&mt);
        pc_ui_dialog_place(q, q2, 0.5f, 1, 0, &y0, &y1);
        hit = pc_ui_dialog_hit(y1, "YES", "NO", 0, mt.x, mt.y);
        if (hit >= 0) hit = !hit;
        if (hit >= 0 && (mt.moved || mt.left) && hit != nm.ask_yes) { nm.ask_yes = hit; CallSystemSe(0, 2); }
        if (press & (BTN_LEFT | BTN_RIGHT)) { nm.ask_yes ^= 1; CallSystemSe(0, 2); }
        else if ((mt.left && hit >= 0) || (press & (AdvGetOkButton() | BTN_START))) { nm.sub = NS_NONE; if (!nm.ask_yes) CallSystemSe(0, 0); else if (nm.ask_leave) nm_leave_lobby(); else nm_close_lobby(); }
        else if (mt.right || (press & AdvGetCancelButton()) || nm.esc_edge) { nm.sub = NS_NONE; CallSystemSe(0, 0); }   /* (Esc: as it asked) */
        nm_background();
        if (nm.sub == NS_ASK) pc_ui_dialog(y0, y1, 0.303f, q, q2, 0.5f, 0xFFC8C8C2, 1, "YES", "NO", !nm.ask_yes, 0);
        break;
    }
    default:
        r = nm_input(list, n);
        n = nm_rows(list);
        if (nm.sub == NS_NONE) nm_draw(list, n);
        else nm_background();   /* (opened this frame: its own drawing starts next frame) */
    }
    if (!r && hub_test() && nm.page == NP_LOBBY && !nm.sub) {   /* test aid (RECVX_HUB_TEST=1, hub_check.sh): RECVX_HUB_LOBBY=
                                                       "start:F" the host starts F frames after a partner came in, "solo:F" F frames
                                                       after the lobby opened (with or without one), "close:F" it
                                                       closes the lobby F frames after it opened, "pw:F" it sets a room password
                                                       F frames after it opened, "leave:F" a guest leaves F frames after it was in */
        const char* a = getenv("RECVX_HUB_LOBBY");
        int in = !strncmp(a ? a : "", "close", 5) || !strncmp(a ? a : "", "pw", 2) || !strncmp(a ? a : "", "solo", 4) || (lb.role ? g_coop.state == COOP_CONNECTED : partner_in());
        nm.test_f = in ? nm.test_f + 1 : 0;
        if (a && strchr(a, ':') && nm.test_f == atoi(strchr(a, ':') + 1)) {
            printf("test: lobby %.5s\n", a);
            fflush(stdout);
            if ((!strncmp(a, "start", 5) || !strncmp(a, "solo", 4)) && !lb.role) { nm.asked = 1; r = nm_start(); }
            else if (!strncmp(a, "close", 5) && !lb.role) nm_close_lobby();
            else if (!strncmp(a, "pw", 2) && !lb.role) nm_room_pw("secret");
            else if (!strncmp(a, "leave", 5) && lb.role) nm_leave_lobby();
        }
    }
    if (!r && nm.to_hub) { nm.to_hub = 0; r = 1; }   /* (a lobby from the co-op hub ended: the title enters the hub, hub_back) */
    AdvEasySetTextureList(0);   /* the title's texture list again (the font and the models set theirs) */
    if (r) lobby_close(r != 1);
    return r;
}

/* Adv_BioCvTitle mode 30, once per frame */
int pc_lobby(void)
{
    int r;
    char note[64];
    if (lb.open && !br_screen && !g_new_menu && coop_biorand_offer(NULL)) br_screen = 1;   /* a guest: the host's BioRand seed, offered there
                                                                                              (the new lobby offers it itself) */
    if (hb_screen) {   /* the co-op hub's game (hub_glue.c): a new game, Normal (hub_new_game makes it the hub's) */
        hb_screen = 0;
        sys->gm_mode = 0;
        return 2;
    }
    if (wn_screen) {   /* WHAT'S NEW (whatsnew_menu.c): 1 back to the menu */
        title_font();
        if ((r = pc_whatsnew())) wn_screen = 0;
        return r;
    }
    if (qt_screen) {   /* EXIT's question: 1 back to the menu */
        title_font();
        if ((r = quit_menu())) qt_screen = 0;
        return r;
    }
    if (up_screen) {   /* the update dialog (update_menu.c): 1 back to the menu */
        title_font();
        if ((r = pc_update_menu())) up_screen = 0;
        return r;
    }
    if (bm_screen) {   /* the benchmark's screens, Recommended Settings (bench_glue.c): 1 back to the menu, 2 the benchmark's new game */
        title_font();
        if (!(r = pc_bench_menu())) return 0;
        bm_screen = 0;
        if (r == 2) sys->gm_mode = 0;   /* (Normal, as the hub's game) */
        return r;
    }
    if (cv_screen) {   /* the CHD question and its conversion (chd_menu.c): 1 back to the menu */
        title_font();
        if ((r = pc_chd_menu())) cv_screen = 0;
        return r;
    }
    if (iu_screen) {   /* the question about older imports (import_menu.c): 1 back to the menu, 2 the IMPORT screen */
        title_font();
        if (!(r = pc_import_update())) return 0;
        iu_screen = 0;
        if (r == 1) return 1;
        im_screen = 1;   /* (in place, as EXTRA > IMPORT: back from it to the title menu) */
        return 0;
    }
    if (im_screen) {   /* the IMPORT screen (import_menu.c): 1 back to the menu */
        title_font();
        if ((r = pc_import_menu())) im_screen = 0;
        return r;
    }
    if (nb_screen) {   /* the native BIORAND screen (brn_menu.c): 1 back to the menu */
        title_font();
        if (mp_set && mp_end) mp_close();
        if (mp_set) { mp_frame(); return 0; }   /* (a model row's page, pc_lobby_pick) */
        if ((r = pc_brn_menu())) nb_screen = 0;
        return r;
    }
    if (gs_screen) {   /* GAME SETUP (setup_glue.c): 1 back to the menu, 2 its new game; a look row's model page over it */
        title_font();
        if (mp_set && mp_end) mp_close();   /* (the frame after: the press that ended it is not the screen's) */
        if (mp_set) { mp_frame(); return 0; }
        if ((r = pc_game_setup())) gs_screen = 0;
        return r;
    }
    if (br_screen) {   /* the BioRand screen (biorand_menu.c): 1 back to the menu, or to the lobby it was offered from */
        title_font();
        if (mp_set && mp_end) mp_close();   /* (the frame after: the press that ended it is not the screen's) */
        if (mp_set) { mp_frame(); return 0; }   /* its model page (pc_lobby_models) */
        if ((r = pc_biorand_menu())) br_screen = 0;
        return lb.open ? 0 : r;
    }
    if (!lb.open) lobby_open();
    if (g_new_menu) return nm_frame();   /* the new MULTIPLAYER screens */
    if (session_on()) lb.role = !g_coop.host;   /* F3 may host or join meanwhile */
    font_ok = font_ready();
    r = lobby_input();
    g_lobby_io.list_on = lb.step == 6 || lb.step == 8 || lb.step == 9;
    /* what we chose, for the partner's screen; the joining items as they change */
    if (lb.role == 0) { start_label(note, sizeof(note), g_coop.start); snprintf(g_coop.note, sizeof(g_coop.note), "Starts: %.*s", (int)sizeof(g_coop.note) - 9, note); }
    else if (g_coop.items == COOP_ITEMS_HOST) snprintf(g_coop.note, sizeof(g_coop.note), "Items saved by host");
    else if (g_coop.items < 0) snprintf(g_coop.note, sizeof(g_coop.note), "New inventory");
    else { items_label(note, sizeof(note), g_coop.items); snprintf(g_coop.note, sizeof(g_coop.note), "Items: %.*s", (int)sizeof(g_coop.note) - 8, note); }
    if (joining() && lb.items_sent != g_coop.items) hand_items();

    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened */
    rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    rect(304, 64, 640, 384, 0x70000000, Z_DIM + 0.0005f);
    mp_word(320.0f, 16.0f, 0xFFFFFFFF, 192, 1.0f);
    draw_previews();
    if (lb.step == 6) draw_models();
    else if (lb.step == 8) { text(ROW_X - 4, HEAD_Y, heading(), 0.5f, 0xFFFFE080); cast_list_draw(); }
    else if (lb.step == 9) { text(ROW_X - 4, HEAD_Y, heading(), 0.5f, 0xFFFFE080); rate_list_draw(); }
    else draw_rows();
    draw_info();
    AdvEasySetTextureList(0);   /* the title's texture list again (the font and the models set theirs) */
    if (r) lobby_close(r != 1);
    return r;
}

/* bhSysCallFirstmovie, return code 8: the save chosen in the lobby, as LOAD GAME reads it */
void pc_lobby_load_save(void)
{
    memcpy(&sys->version, save_buf, (char*)&sys->save_end - (char*)&sys->version);
}

/* coop_glue.c: the host's game is joined from the title (its menu or the lobby). What the
   title does when it ends (Adv_BioCvTitle mode -1), before the game state is loaded. */
void pc_title_leave(void)
{
    ADV_WORK* ap = &AdvWork;
    lobby_close(1);
    StopVibrationEx();
    AdvEasyReleaseTexture();
    StopAdx(0);
    ap->DepthLevel = 0;
    ap->Mode = 0;
    ap->Active = 0;
    sys->ss_flg &= ~0x20000;
    g_menu_mouse.active = 0;
}

/* coop_glue.c: the guest starts the host's game (from the title, the lobby, the attract demo, a rejoin).
   The title's own game choices set AppMode 1; left at the title's 0, the in-game OPTION screen (Select)
   ended the title's way - AdvEasyReleaseAllTexture, no AdvPopRoomTexture - and the room was drawn
   without its textures (a crash on leaving it). */
void pc_adv_in_game(void) { AdvWork.AppMode = 1; }

/* Test aid (frame hand-off, pc/src/ps2/libgraph.c): RECVX_TEST_SAVE="gameframe:slot[,...]" writes the
   game in progress to memory card save slot `slot` (lobby.h: 0..14 card 1, 15..29 card 2; native number - 1) as a typewriter save holds it (the
   player's live position, angle, health, weapon and status first, as coop_glue.c send_blob does),
   at that frame of the game task. */
void lobby_frame(void)
{
    static const char* env = (const char*)-1;
    static int clock, prev = -1;
    static unsigned char keep[LOBBY_SAVE_BYTES];
    int f, slot, n = (int)((char*)&sys->save_end - (char*)&sys->version);
    static const char* join = (const char*)-1, *stop = (const char*)-1, *title = (const char*)-1;
    static unsigned int hand;
    hand++;
    { extern void crash_test(unsigned); crash_test(hand); }   /* RECVX_TEST_CRASH (log.c) */
    if (join == (const char*)-1) join = getenv("RECVX_TEST_JOIN");
    if (join && *join && hand >= (unsigned)atoi(join)) {   /* RECVX_TEST_JOIN="n": F3's Join at the n-th frame hand-off */
        host_log("test: join (F3) at hand-off %u\n", hand);
        g_coop.request = COOP_REQ_JOIN;
        join = strchr(join, ',') ? strchr(join, ',') + 1 : NULL;   /* "n,n,..." */
    }
    if (stop == (const char*)-1) stop = getenv("RECVX_TEST_STOP");
    if (stop && *stop && hand >= (unsigned)atoi(stop)) {   /* RECVX_TEST_STOP="n": F3's Disconnect at the n-th hand-off */
        host_log("test: disconnect (F3) at hand-off %u\n", hand);
        g_coop.request = COOP_REQ_STOP;
        stop = strchr(stop, ',') ? strchr(stop, ',') + 1 : NULL;
    }
    if (title == (const char*)-1) title = getenv("RECVX_TEST_TITLE");
    if (title && *title && hand >= (unsigned)atoi(title) && sys && (sys->tk_flg & 0x80)) {   /* RECVX_TEST_TITLE="n": as game over "No" */
        host_log("test: back to the title at hand-off %u\n", hand);
        bhReturnTitle();
        title = NULL;
    }
    if (env == (const char*)-1) env = getenv("RECVX_TEST_SAVE");
    if (!env || !sys || !plp || !(sys->tk_flg & 0x80) || (sys->ss_flg & 0x400000)) return;
    if (sys->gfrm_ct != prev) { prev = sys->gfrm_ct; clock++; }
    if (sscanf(env, "%d:%d", &f, &slot) != 2 || clock < f) return;
    memcpy(keep, &sys->version, n);
    sys->version = 10;
    sys->save_ct++;   /* as a typewriter's save counts itself (the load screen shows a save with count 0 as "No data") */
    sys->flr_no = plp->flr_no;
    sys->ply_stflg[(int)sys->ply_id] = plp->stflg & 0x78280000;
    sys->ply_pos.x = plp->px; sys->ply_pos.y = plp->py; sys->ply_pos.z = plp->pz;
    sys->ply_ang = plp->ay;
    sys->ply_wno[(int)sys->ply_id] = plp->wpnr_no;
    sys->ply_hp[(int)sys->ply_id] = plp->hp;
    coop_save_written(slot);   /* as the memory card's save: the host's partner items go with it */
    host_log("test: %s save file %d (stage %d room %d, items %08x %08x %08x)\n", lobby_write_save(slot, &sys->version, n) ? "wrote" : "cannot write",
             slot + 1, sys->stg_no, sys->rom_no, sys->itm[sys->ply_id * 16 + 2], sys->itm[sys->ply_id * 16 + 3], sys->itm[sys->ply_id * 16 + 4]);
    memcpy(&sys->version, keep, n);
    env = strchr(env, ',') ? strchr(env, ',') + 1 : NULL;   /* "f:slot,f:slot,..." */
}

/* the lobby's drawing helpers for the ENHANCED SETTINGS pages of the OPTION menu (pc/glue/options_glue.c) */
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb) { font_ok = (sys->ss_flg & 0x40) != 0; text(x, y, s, sc, argb); }
float pc_ui_text_w(const char* s, float sc) { return text_w(s, sc); }
void pc_ui_text_flat(float x, float y, const char* s, float sc, unsigned int argb) { text_flat = 1; pc_ui_text(x, y, s, sc, argb); text_flat = 0; }
void pc_ui_raw(int on) { text_raw = on; }
int pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines)
{
    font_ok = (sys->ss_flg & 0x40) != 0;
    return text_wrap(x, y, w, s, sc, argb, max_lines);
}
/* the lines pc_ui_text_wrap draws s in (shrunk to fit max_lines, else cut at it) */
int pc_ui_text_lines(float w, const char* s, float sc, int max_lines)
{
    int raw = text_raw, n;
    float k;
    if (!raw) s = tr(s);
    text_raw = 1;
    n = wrap_fit(w, s, sc, max_lines, &k);
    text_raw = raw;
    return n < max_lines ? n : max_lines;
}
/* RECVX_HELP_CHECK (ui_rows.c ui_rows_help_check): a composed help text s (translated) in a box w wide, max_lines at sc:
   logged when it is drawn smaller, or cut even at WRAP_MIN (1) */
int pc_ui_help_check(const char* where, const char* s, float w, float sc, int max_lines)
{
    int raw = text_raw, n;
    float k;
    text_raw = 1;
    n = wrap_fit(w, s, sc, max_lines, &k);
    text_raw = raw;
    if (n > max_lines) host_log("help check: %s: CUT (more than %d lines at %.2f): %s\n", where, max_lines, k, s);
    else if (k < sc) host_log("help check: %s: smaller, %.2f instead of %.2f (%d lines)\n", where, k, sc, n);
    return n > max_lines;
}
int pc_ui_text_wrap_r(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines)
{
    int n;
    wrap_right = 1;
    n = pc_ui_text_wrap(x, y, w, s, sc, argb, max_lines);
    wrap_right = 0;
    return n;
}
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z) { rect(x0, y0, x1, y1, argb, z); }
void pc_ui_arrow(float x, float y, int dir, unsigned int argb) { arrow(x, y, dir, argb); }
