/* The "Case File" screen: see ui_case.h. Its own part is the layout and the input; it draws with the row screen's
 * functions (ui_rows.c's button bar and shapes, lobby_glue.c's text, trade_glue.c's item icons).
 *
 * Input: Up/Down always leave the row; Left/Right change what is marked (a number repeats while held, first in single
 * steps, then faster); Confirm switches, runs, or marks a range's other end; L1/R1 (Q/W) another tab; Triangle held
 * (Delete) the default; Select on a gamepad (Tab) the owner's mode (L2 has no button by default: the left trigger aims); Start on a gamepad (G) the big button; Cancel, Esc, a right click back.
 * The mouse drags the knob nearest to it; a finger too, sideways, with bigger rows; up and down it moves the list (touch.c).
 * Right to left (Arabic) the places are mirrored, but a track keeps its small end on the left: Left is always less. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../../decomp/include/ps2/veronica/prog/item.h"
#include "ui_case.h"
#include "../src/host/menu_layout.h"
#include "../src/host/bindings.h"
#include "../src/host/lang.h"
#include "../src/host/touch.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
int  pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
int  pc_ui_text_wrap_r(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
int  pc_ui_text_lines(float w, const char* s, float sc, int max_lines);
void pc_ui_raw(int on);
void pc_ui_poly(const float* p, int n, unsigned int col, float z);
void pc_ui_bar(float x0, float y0, float x1, float y1, float w, unsigned int col, float z);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);
void pc_ui_dialog(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                  const char* b0, const char* b1, int sel, int glyphs);
int  pc_ui_dialog_btns_hit(float y1, const char* const* b, int n, float x, float y);
void pc_ui_dialog_btns(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                       const char* const* b, int n, int sel);
int  pc_ui_dialog_hit(float y1, const char* b0, const char* b1, int glyphs, float x, float y);
void pc_item_icon(unsigned int w, float x, float y, float sc, unsigned int argb, float z);
int  pad_last_pad(void);
int  pad_game_input_enabled(void);
void pc_ui_arrow(float x, float y, int dir, unsigned int argb);
void ui_dot(float x, float y);   /* ui_rows.c */
uint64_t SDL_GetTicks(void);
uint64_t stream_game_frames(void);
int  pc_menu_moves(void);   /* view_glue.c */
void pc_menu_moved(float dy, float y0, float y1);

enum { P_UP = 0x1000, P_RIGHT = 0x2000, P_DOWN = 0x4000, P_LEFT = 0x8000, P_START = 0x800, P_SELECT = 0x100, P_L1 = 0x4, P_R1 = 0x8, P_TRI = 0x10 };
enum { SC_G = 10, SC_ESC = 41, SC_TAB = 43, SC_HOME = 74, SC_PGUP, SC_DEL, SC_END, SC_PGDN };

#define X0 18.0f          /* the list */
#define X1 428.0f
#define Y0 75.0f
#define Y1 449.0f
#define BAR_X 431.0f      /* its scroll bar */
#define PX0 456.0f        /* the panel */
#define PX1 622.0f
#define TAB_Y0 42.0f
#define TAB_Y1 65.0f
#define GO_Y0 421.0f
#define GO_Y1 446.0f
#define Y_BAR 458.0f
#define TR0 228.0f        /* a number's track */
#define TR1 316.0f
#define CELL 52.0f        /* a range's two numbers */
#define CELL0 322.0f
#define COL0 262.0f       /* the check boxes' columns */
#define COL_W 81.0f

#define Z_BG 0.02f
#define N_(s) s   /* (translated where it is shown; ctest menu_tr) */
#define Z_HI 0.3f
#define C_TEXT 0xFFFFFFFFu
#define C_ROW 0xFFB4B4AEu
#define C_GOLD 0xFFD6B668u
#define C_HELP 0xFFC8C8C2u
#define C_LOCK 0xFFFFB050u
#define C_DIM 0xFF7A7A76u
#define C_LINE 0xFF6E5C30u

static int rtl;
static float mx(float x, float w) { return rtl ? 640.0f - x - w : x; }
static void rect(float x0, float y0, float x1, float y1, unsigned int c, float z) { float x = mx(x0, x1 - x0); pc_ui_rect(x, y0, x + x1 - x0, y1, c, z); }
static void frame(float x0, float y0, float x1, float y1, float w, unsigned int c, float z)
{
    rect(x0, y0, x1, y0 + w, c, z);
    rect(x0, y1 - w, x1, y1, c, z);
    rect(x0, y0 + w, x0 + w, y1 - w, c, z);
    rect(x1 - w, y0 + w, x1, y1 - w, c, z);
}
/* s in w at most (smaller when it is wider); align 0 at x, 1 ending at x, 2 around x. Its width */
static float text(float x, float y, const char* s, float sc, float w, int align, unsigned int c)
{
    float tw = pc_ui_text_w(s, sc), k = tw > w ? w / tw : 1;
    tw *= k;
    if (align) x -= align == 1 ? tw : tw / 2;
    pc_ui_text(mx(x, tw), y + (1 - k) * sc * 17, s, sc * k, c);
    return tw;
}
static float wrap(float x, float y, float w, const char* s, float sc, unsigned int c, int lines)   /* the y under it */
{
    int n = rtl ? pc_ui_text_wrap_r(640.0f - x - w, y, w, s, sc, c, lines) : pc_ui_text_wrap(x, y, w, s, sc, c, lines);
    return y + (n < 1 ? 1 : n) * sc * 28 * 1.05f;
}
static void tri(float x, float y, float r, int dir, unsigned int c)   /* 0 down, 1 right, -1 left (on the screen, not mirrored) */
{
    float p[6] = { x + dir * r, y, x - dir * r * 0.7f, y - r, x - dir * r * 0.7f, y + r };
    if (!dir) { p[0] = x - r; p[1] = y - r * 0.6f; p[2] = x + r; p[3] = p[1]; p[4] = x; p[5] = y + r * 0.8f; }
    pc_ui_poly(p, 3, c, Z_HI + 0.04f);
}

/* ---------------------------------------------------------------- places */
static float row_h(void) { return touch_available() ? 28.0f : 22.0f; }
static int vis(void) { return (int)((Y1 - Y0) / row_h()); }
static float row_y(const CaseUi* c, int i) { return Y0 + (i - c->top) * row_h(); }
static int stop(const CaseRow* r) { return r->kind != CK_HEAD && r->kind != CK_COLS; }
/* a track's and a pair of cells' place on the screen (its small end on the left, also right to left) */
static float track_x(void) { return mx(TR0, TR1 - TR0); }
static float cell_x(int end) { return mx(CELL0, 2 * CELL) + end * CELL; }

static float tab_places(const CaseUi* c, float* x)   /* x[0..tabs]: the edges; the text's scale */
{
    float w[CASE_TABS], sum = 0, sc = 0.5f, room = 604.0f, pad = 20;
    for (int i = 0; i < c->tabs; i++) sum += w[i] = pc_ui_text_w(c->tab[i], sc);
    if (sum + pad * c->tabs > room) pad = 16;
    if (sum + pad * c->tabs > room) { float k = (room - pad * c->tabs) / sum; sc *= k; sum *= k; for (int i = 0; i < c->tabs; i++) w[i] *= k; }
    pad = c->tabs ? (room - sum) / c->tabs : 0;
    x[0] = X0;
    for (int i = 0; i < c->tabs; i++) x[i + 1] = x[i] + w[i] + pad;
    return sc;
}

/* ---------------------------------------------------------------- the rows */
void case_open(CaseUi* c) { memset(c, 0, sizeof(*c)); memset(c->keys, 1, sizeof(c->keys)); for (int i = 0; i < CASE_PAGES; i++) c->mem[i].id = -1; }
void case_rows(CaseUi* c)
{
    if (c->n) { c->mem[c->page].id = c->row[c->sel].id; c->mem[c->page].off = c->sel - c->top; }
    c->n = 0;
}
void case_page(CaseUi* c, int page)
{
    case_rows(c);
    c->page = page;
    c->drag = 0;
    c->msg_t = 0;
}
CaseRow* case_row(CaseUi* c, int kind, int id, const char* label)
{
    CaseRow* r = &c->row[c->n < CASE_ROWS - 1 ? c->n++ : CASE_ROWS - 1];
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    r->id = id;
    r->def[0] = r->def[1] = -1;
    for (int k = 0; k < CASE_COLS; k++) r->on[k] = -1;
    tr_snprintf(r->label, sizeof(r->label), "%s", label ? label : "");
    return r;
}
void case_goto(CaseUi* c, int id) { c->n = 0; c->mem[c->page].id = id; c->mem[c->page].off = 4; }

static void view(CaseUi* c)   /* the cursor's row in view, its heading too when it is the first under it */
{
    int v = vis(), first = c->sel;
    while (first > 0 && !stop(&c->row[first - 1])) first--;
    if (c->sel >= c->top + v) c->top = c->sel - v + 1;
    if (first < c->top) c->top = first;
    if (c->top > c->n - v) c->top = c->n - v;
    if (c->top < 0) c->top = 0;
}
/* the list from row top on, the cursor kept in view (and its heading: view) */
static void scroll(CaseUi* c, int top)
{
    int v = vis(), hi;
    if (top > c->n - v) top = c->n - v;
    c->top = top = top < 0 ? 0 : top;
    hi = top + v < c->n ? top + v - 1 : c->n - 1;
    while (c->sel < hi && (c->sel < top || !stop(&c->row[c->sel]) || (c->sel == top && top > 0 && !stop(&c->row[top - 1])))) c->sel++;
    while (c->sel > top && (c->sel > hi || !stop(&c->row[c->sel]))) c->sel--;
}
void case_done(CaseUi* c)
{
    int id = c->mem[c->page].id, off = c->mem[c->page].off, k = -1;
    if (!c->n) case_row(c, CK_HEAD, -1, "");
    for (int i = 0; i < c->n; i++) if (stop(&c->row[i]) && (k < 0 || c->row[i].id == id)) { if (k >= 0 && c->row[k].id == id) break; k = i; }
    if (k >= 0 && c->row[k].id != id && c->sel > 0 && c->sel < c->n && id >= 0)   /* (its row is gone: the one in its place) */
        for (k = c->sel; k > 0 && !stop(&c->row[k]); k--) ;
    if (k < 0 || !stop(&c->row[k])) for (k = 0; k < c->n - 1 && !stop(&c->row[k]); k++) ;
    c->sel = k;
    c->top = k - off;
    view(c);
    c->mem[c->page].id = c->row[k].id;
    c->mem[c->page].off = k - c->top;
}
const CaseRow* case_at(const CaseUi* c) { return &c->row[c->sel]; }
void case_say(CaseUi* c, const char* text) { tr_snprintf(c->msg, sizeof(c->msg), "%s", text); c->msg_t = 180; }
void case_ask(CaseUi* c, int id, const char* q1, const char* q2, const char* b0, const char* b1, int yes)
{
    c->ask = id;
    c->yes = yes;
    tr_snprintf(c->q1, sizeof(c->q1), "%s", q1);
    tr_snprintf(c->q2, sizeof(c->q2), "%s", q2);
    tr_snprintf(c->b0, sizeof(c->b0), "%s", b0);
    tr_snprintf(c->b1, sizeof(c->b1), "%s", b1);
}

/* the question's answers: at pc_ui_dialog's places (its room beside the middle: 136), longer ones (DON'T SHOW AGAIN) spread as the
   three-answer dialogs' */
static int long_answers(const CaseUi* c) { return pc_ui_text_w(c->b0, 0.95f) > 136 || pc_ui_text_w(c->b1, 0.95f) > 136; }

/* ---------------------------------------------------------------- input */
static int key_edge(CaseUi* c, int sc)
{
    const bool* k = bind_keys();
    int down = k && k[sc], was = c->keys[sc];
    c->keys[sc] = (unsigned char)down;
    return down && !was && pad_game_input_enabled();
}
static int move(CaseUi* c, int d, int wrap_round)
{
    int k = c->sel;
    for (int i = 0; i < c->n; i++) {
        k += d;
        if (k < 0 || k >= c->n) { if (!wrap_round) return 0; k = (k + c->n) % c->n; }
        if (stop(&c->row[k])) { if (k == c->sel) return 0; c->sel = k; view(c); return 1; }
    }
    return 0;
}
static int row_at(const CaseUi* c, float x, float y)   /* x: left to right */
{
    int i = (int)floorf((y - Y0) / row_h()) + c->top;
    return x < X0 || x > X1 || y < Y0 || i >= c->top + vis() || i >= c->n || !stop(&c->row[i]) ? -1 : i;
}
static struct { float x0, x1; int what; } hints[8];
static int nhints;

/* what a press at (x left to right, sx on the screen, y) on row r does: 1 the event is set */
static int press_row(CaseUi* c, const CaseRow* r, float x, float sx, CaseEvent* e)
{
    float t = track_x(), w = TR1 - TR0;
    c->drag = 0;
    if (r->kind == CK_RANGE || r->kind == CK_SLIDER) {
        if (sx >= t - 16 && sx < t - 5) { e->what = CE_CHANGE; e->dir = -1; return 1; }
        if (sx > t + w + 5 && (r->kind == CK_RANGE ? sx < t + w + 6 : sx <= t + w + 16)) { e->what = CE_CHANGE; e->dir = 1; return 1; }
        if (sx >= t - 5 && sx <= t + w + 5) {
            float f = (sx - t) / w;
            if (r->kind == CK_RANGE) {   /* the nearer end; on one spot the side of the press says which */
                float d0 = fabsf(f - r->f[0]), d1 = fabsf(f - r->f[1]);
                c->end = d0 == d1 ? f > r->f[0] || (f == r->f[0] && r->f[0] == 0) : d1 < d0;
            }
            e->what = CE_SET; e->end = c->end; e->frac = f < 0 ? 0 : f > 1 ? 1 : f;
            c->drag = 1;
            return 1;
        }
        if (r->kind == CK_RANGE) for (int k = 0; k < 2; k++) if (sx >= cell_x(k) && sx < cell_x(k) + CELL && c->end != k) { c->end = k; CallSystemSe(0, 2); }
        return 0;
    }
    if (r->kind == CK_CHECKS) {
        for (int k = 0; k < CASE_COLS; k++) if (x >= COL0 + k * COL_W && x < COL0 + (k + 1) * COL_W && r->on[k] >= 0) { c->col = k; e->what = CE_OK; return 1; }
        return 0;
    }
    if (r->no_ok) return 0;
    e->what = CE_OK;
    return 1;
}
static int in_go(float x, float y) { return x >= PX0 && x <= PX1 && y >= GO_Y0 - 2 && y <= GO_Y1 + 2; }

int case_input(CaseUi* c, int port, CaseEvent* e)
{
    unsigned int press = Pad[port].press, rept = Pad[port].Rept, on = Pad[port].on;
    unsigned int ok = (sys->keytype & 3) < 3 ? AdvGetOkButton() : 0xC0, cancel = ((sys->keytype & 3) < 3 ? AdvGetCancelButton() : 0x20);
    int esc = key_edge(c, SC_ESC), del = key_edge(c, SC_DEL), tab = key_edge(c, SC_TAB), g = key_edge(c, SC_G), hit, go, dir, step;
    int pgup = key_edge(c, SC_PGUP), pgdn = key_edge(c, SC_PGDN), home = key_edge(c, SC_HOME), end = key_edge(c, SC_END), was = c->sel, held = g_menu_mouse.held & 1;
    int touch = touch_available();
    float x, y;
    MouseTake* m = &c->mt;
    const CaseRow* r;
    memset(e, 0, sizeof(*e));
    rtl = lang_rtl_text();
    m->row_h = row_h();
    m->hdrag = !c->ask;
    m->grab[0] = mx(BAR_X - 6, 20); m->grab[1] = Y0; m->grab[2] = c->ask || c->n <= vis() ? m->grab[0] : m->grab[0] + 20; m->grab[3] = Y1;   /* (the scroll bar) */
    menu_mouse_take(m);
    x = mx(m->x, 0);
    y = m->y;
    ui_device(press, m->moved || m->left || m->right || m->wheel || esc || del || tab || g || pgup || pgdn || home || end);
    if (!pad_last_pad()) cancel |= P_SELECT;   /* (Backspace) */
    go = g || ((press & P_START) && pad_last_pad());
    if (!go || c->ask) ok |= P_START;
    if (c->ask) {
        float y0, y1;
        c->drag = 0;
        pc_ui_raw(1);
        pc_ui_dialog_place(c->q1, c->q2, 0.5f, 6, 0, &y0, &y1);
        hit = long_answers(c) ? pc_ui_dialog_btns_hit(y1, (const char*[]){ c->b0, c->b1 }, 2, m->x, m->y)
                              : pc_ui_dialog_hit(y1, c->b0, c->b1, 0, m->x, m->y);
        pc_ui_raw(0);
        if (hit >= 0 && (m->moved || m->left) && (!hit) != c->yes) { c->yes = !hit; CallSystemSe(0, 2); }
        if (press & (P_LEFT | P_RIGHT)) { c->yes ^= 1; CallSystemSe(0, 2); }
        else if ((m->left && hit >= 0) || (press & ok)) { e->what = CE_ANSWER; e->yes = c->yes; CallSystemSe(0, c->yes ? 3 : 0); }
        else if (m->right || esc || (press & cancel)) { e->what = CE_ANSWER; e->out = 1; CallSystemSe(0, 0); }
        return e->what;
    }
    r = case_at(c);
    /* Triangle held for half a second */
    if (press & P_TRI) { c->hold = SDL_GetTicks() | 1; c->held_done = 0; }
    if (!(on & P_TRI)) c->hold = 0;
    if ((c->hold && !c->held_done && SDL_GetTicks() - c->hold >= 500) || del) { c->held_done = 1; return e->what = CE_DEFAULT; }

    /* what is held goes on: a knob, the scroll bar */
    if (c->drag == 1 && !held && !m->left) { c->drag = 0; return CE_NONE; }
    if (c->drag == 1) {
        float f = (m->x - track_x()) / (TR1 - TR0);
        e->what = CE_SET; e->end = c->end; e->frac = f < 0 ? 0 : f > 1 ? 1 : f;
        return e->what;
    }
    if (c->drag == 3) {
        scroll(c, c->dtop + (int)floorf((y - c->dy) * c->n / (Y1 - Y0) + 0.5f));
        if (!held && !m->left) c->drag = 0;   /* (after it moved: a short click on the bar counts) */
        return CE_NONE;
    }
    if (c->drag == 2) { if (!held && !m->left) c->drag = 0; return CE_NONE; }   /* (a finger moved sideways off any knob: nothing) */
    if (m->rows) { scroll(c, c->top - m->rows); return CE_NONE; }   /* (a finger) */

    hit = row_at(c, x, y);
    if (m->drag && (hit < 0 || (c->row[hit].kind != CK_RANGE && c->row[hit].kind != CK_SLIDER))) { c->drag = 2; return CE_NONE; }
    if (hit >= 0 && (m->moved || m->left) && hit != c->sel) { c->sel = hit; if (!m->left) CallSystemSe(0, 2); }
    if (hit >= 0 && m->moved && case_at(c)->kind == CK_CHECKS) for (int k = 0; k < CASE_COLS; k++) if (x >= COL0 + k * COL_W && x < COL0 + (k + 1) * COL_W) c->col = k;
    r = case_at(c);
    if (m->wheel && move(c, m->wheel > 0 ? -1 : 1, 1)) CallSystemSe(0, 2);
    if (m->left) {
        float tx[CASE_TABS + 1];
        c->dy = y; c->dtop = c->top;
        pc_ui_raw(1);
        tab_places(c, tx);
        pc_ui_raw(0);
        if (y >= TAB_Y0 - 3 && y <= TAB_Y1 + 2)
            for (int i = 0; i < c->tabs; i++) if (x >= tx[i] && x < tx[i + 1]) { e->tab = i; return e->what = i == c->cur ? CE_NONE : CE_TAB; }
        if (in_go(x, y)) return e->what = CE_GO;
        if (y >= Y_BAR - 3 && y <= Y_BAR + 20)
            for (int i = 0; i < nhints; i++) if (x >= hints[i].x0 && x < hints[i].x1) {
                if (hints[i].what == CE_CHANGE) e->dir = 1;
                if (hints[i].what == CE_TAB) e->tab = (c->cur + 1) % c->tabs;
                if (hints[i].what == CE_OK) { press = ok; break; }
                return e->what = hints[i].what;
            }
        if (c->n > vis() && x >= BAR_X - (touch ? 6 : 3) && x < BAR_X + (touch ? 14 : 9) && y >= Y0 && y <= Y1) {
            float h = (Y1 - Y0) * vis() / c->n, t = Y0 + (Y1 - Y0) * c->top / c->n;
            if (y < t || y > t + h) c->dtop = (int)((y - h / 2 - Y0) / (Y1 - Y0) * c->n);
            c->drag = 3;
            return CE_NONE;
        }
        if (hit >= 0) {
            if (!press_row(c, r, x, m->x, e)) return CE_NONE;
            if (m->drag && !c->drag) { c->drag = 2; e->what = CE_NONE; }   /* (from beside the track: nothing) */
            return e->what;
        }
        if (!(press & ok)) return CE_NONE;
    }
    if (m->right || esc || (press & cancel)) return e->what = CE_BACK;
    if (go) return e->what = CE_GO;
    if (tab || (press & P_SELECT && pad_last_pad())) return e->what = CE_MODE;
    if (press & (P_L1 | P_R1)) { e->tab = (c->cur + (press & P_R1 ? 1 : c->tabs - 1)) % c->tabs; return e->what = CE_TAB; }

    dir = rept & P_LEFT ? -1 : rept & P_RIGHT ? 1 : 0;
    if (!(on & (P_LEFT | P_RIGHT)) || press & (P_LEFT | P_RIGHT)) c->reps = 0;
    if (rept & P_UP) move(c, -1, 1);
    else if (rept & P_DOWN) move(c, 1, 1);
    else if (pgup || home) for (int k = home ? c->n : vis() - 1; k > 0 && move(c, -1, 0); k--) ;
    else if (pgdn || end) for (int k = end ? c->n : vis() - 1; k > 0 && move(c, 1, 0); k--) ;
    if (c->sel != was) { if (press | rept || pgup || pgdn || home || end) CallSystemSe(0, 2); c->reps = 0; return CE_NONE; }
    if (dir && r->kind == CK_CHECKS) {   /* (mirrored: Left is the column on the left) */
        int k = c->col;
        for (int i = 0; i < CASE_COLS; i++) if ((k = k + (rtl ? -dir : dir)) < 0 || k >= CASE_COLS) break; else if (r->on[k] >= 0) { c->col = k; CallSystemSe(0, 2); break; }
        return CE_NONE;
    }
    if (dir) {   /* the first dozen repeats go in single steps, then in the owner's bigger ones */
        step = ++c->reps > 12 ? 2 : 1;
        if (r->kind != CK_SLIDER && r->kind != CK_RANGE && (r->kind != CK_CHOICE || step > 1)) return CE_NONE;
        e->dir = dir * step;
        e->end = c->end;
        return e->what = CE_CHANGE;
    }
    if (press & ok) {
        if (r->kind == CK_RANGE) { c->end ^= 1; CallSystemSe(0, 2); return CE_NONE; }
        if (r->no_ok || !stop(r)) { CallSystemSe(0, 1); return CE_NONE; }
        return e->what = CE_OK;
    }
    return CE_NONE;
}

/* ---------------------------------------------------------------- drawing */
static void knob(float x, float y, int marked, int sel, unsigned int c)
{
    float w = marked ? 4 : 2.5f, h = marked ? 7 : 5;
    pc_ui_rect(x - w - 1, y - h - 1, x + w + 1, y + h + 1, 0xFF000000, Z_HI + 0.02f);
    pc_ui_rect(x - w, y - h, x + w, y + h, c, Z_HI + 0.03f);
    if (marked && sel) tri(x, y - h - 3.5f, 3.5f, 0, C_GOLD);
}
static void track(const CaseUi* c, const CaseRow* r, int sel, float y)
{
    float t = track_x(), w = TR1 - TR0, a = r->kind == CK_RANGE ? r->f[0] : 0, b = r->kind == CK_RANGE ? r->f[1] : r->f[0];
    unsigned int body = r->locked ? 0xFF4A4A46u : 0xFF9C7F35u, kc = r->locked ? C_DIM : sel ? C_TEXT : 0xFFB9B9AEu;
    pc_ui_rect(t - 1, y - 4, t + w + 1, y + 4, C_LINE, Z_HI + 0.005f);
    pc_ui_rect(t, y - 3, t + w, y + 3, 0xFF17150F, Z_HI + 0.007f);
    if (b > a) pc_ui_rect(t + w * a, y - 3, t + w * b, y + 3, body, Z_HI + 0.01f);
    for (int k = 0; k < 2; k++) if (r->def[k] >= 0) pc_ui_rect(t + w * r->def[k] - 0.7f, y + 4, t + w * r->def[k] + 0.7f, y + 8, C_GOLD, Z_HI + 0.01f);   /* the default */
    if (r->kind == CK_RANGE) {
        knob(t + w * a, y, sel && c->end == 0, sel, sel && c->end ? 0xFFB9B9AEu : kc);
        knob(t + w * b, y, sel && c->end == 1, sel, sel && !c->end ? 0xFFB9B9AEu : kc);
    } else knob(t + w * b, y, sel, 0, kc);
    if (sel && !r->locked) { pc_ui_arrow(t - 7, y, -1, C_GOLD); if (r->kind == CK_SLIDER) pc_ui_arrow(t + w + 14, y, 1, C_GOLD); }
}
static void check(float x, float y, int on, int marked, int locked)   /* (x, y) the middle, on the screen */
{
    unsigned int c = locked ? C_DIM : marked ? C_TEXT : C_ROW;
    if (marked) { pc_ui_rect(x - 11, y - 9.5f, x + 11, y + 9.5f, C_GOLD, Z_HI + 0.01f); pc_ui_rect(x - 9.5f, y - 8, x + 9.5f, y + 8, 0xFF2A2414, Z_HI + 0.015f); }
    pc_ui_rect(x - 6, y - 6, x + 6, y + 6, c, Z_HI + 0.02f);
    pc_ui_rect(x - 5, y - 5, x + 5, y + 5, 0xFF0C0B08, Z_HI + 0.025f);
    if (!on) return;
    pc_ui_bar(x - 4, y - 0.5f, x - 1, y + 3, 2, locked ? C_DIM : C_GOLD, Z_HI + 0.03f);
    pc_ui_bar(x - 1.4f, y + 3, x + 4, y - 4, 2, locked ? C_DIM : C_GOLD, Z_HI + 0.03f);
}

static void draw_row(const CaseUi* c, int i)
{
    const CaseRow* r = &c->row[i];
    float h = row_h(), y0 = row_y(c, i), y = y0 + h / 2, ty = y - 9, x = X0 + 16, end = X1 - 6;
    int sel = i == c->sel;
    unsigned int col;
    int all = 1;   /* a table row is grey when every box it has is */
    if (r->kind == CK_CHECKS) { for (int k = 0; k < CASE_COLS; k++) if (r->on[k] >= 0 && !(r->locked >> k & 1)) all = 0; } else all = r->locked != 0;
    col = all ? sel ? 0xFF9A9A94u : C_DIM : sel ? C_TEXT : C_ROW;
    if (r->kind == CK_HEAD || r->kind == CK_COLS) {
        text(X0 + 6, ty + 1, r->label, 0.5f, r->kind == CK_COLS ? COL0 - X0 - 12 : end - X0 - 110, 0, C_GOLD);
        if (r->value[0]) text(end, ty + 2, r->value, 0.42f, 104, 1, C_GOLD);
        for (int k = 0; k < CASE_COLS && r->kind == CK_COLS; k++) {   /* two short lines when it has two words */
            char t[48], *s;
            snprintf(t, sizeof(t), "%s", r->col[k]);
            s = pc_ui_text_w(t, 0.4f) > COL_W - 4 ? rtl ? strrchr(t, ' ') : strchr(t, ' ') : NULL;
            if (s) *s = 0;
            /* (a right to left text is stored as it is seen: its first word is the last one) */
            text(COL0 + (k + 0.5f) * COL_W, s ? y - 11.5f : y - 6, s && rtl ? s + 1 : t, 0.4f, COL_W - 3, 2, C_HELP);
            if (s) text(COL0 + (k + 0.5f) * COL_W, y - 0.5f, rtl ? t : s + 1, 0.4f, COL_W - 3, 2, C_HELP);
        }
        return;
    }
    if (r->changed) ui_dot(X0 + 8, y);
    if (r->icon) {
        int two = (itemdata[r->icon].type & 0x100) != 0;
        float sc = two ? 0.28f : 0.4f, w = (two ? 136 : 68) * sc;
        pc_item_icon((unsigned int)r->icon << 16, mx(x + (32 - w) / 2, w), y - 24 * sc, sc, all ? 0xFF606060 : 0xFFFFFFFF, 0.45f);
        x += 38;
    }
    if (r->kind == CK_DIFF) {
        /* the values take what the label leaves (a model's name is long), at least 160 of the 370 */
        float w = text(x, ty, r->label, 0.5f, end - x - 18 - 160, 0, col), room, t = pc_ui_text_w(r->value, 0.5f), o = pc_ui_text_w(r->old, 0.5f);
        room = end - x - w - 18 - 8;
        if (r->suffix[0]) {
            float s = pc_ui_text_w(r->suffix, 0.42f), left = room - 5 - (t + o < 150 ? t + o : 150);
            if (left > 24) room -= text(x + w + 5, ty + 1.5f, r->suffix, 0.42f, s < left ? s : left, 0, sel ? C_HELP : C_DIM) + 5;
        }
        if (t + o > room) { float k = room / (t + o); t *= k; o *= k; }
        text(end, ty, r->value, 0.5f, t, 1, col);
        tri(mx(end - t - 9, 0), y, 4, rtl ? -1 : 1, C_GOLD);
        text(end - t - 18, ty, r->old, 0.5f, o, 1, C_HELP);
        return;
    }
    float lw = text(x, ty, r->label, 0.5f, (r->kind == CK_ACTION ? r->wide ? end : 300 : r->kind == CK_CHOICE ? 280 : r->kind == CK_CHECKS ? COL0 - 4 : TR0 - 16) - x, 0, col);
    if (r->kind == CK_CHECKS) {
        for (int k = 0; k < CASE_COLS; k++)
            if (r->on[k] >= 0) check(mx(COL0 + (k + 0.5f) * COL_W, 0), y, r->on[k], sel && k == c->col, r->locked >> k & 1);
        return;
    }
    if (r->kind == CK_RANGE || r->kind == CK_SLIDER) track(c, r, sel, y);
    if (r->kind == CK_RANGE) {
        for (int k = 0; k < 2; k++) {   /* "Min 1", "Max 15", the marked one in a box */
            float cx = cell_x(k);
            int m = sel && c->end == k;
            char t[64];
            float tw, sc = 0.44f;
            tr_snprintf(t, sizeof(t), "%s %s", tr_ctx(k ? "Max" : "Min", "range"), r->end[k]);
            if (m) { pc_ui_rect(cx, y - 9, cx + CELL - 2, y + 9, r->locked ? C_DIM : C_GOLD, Z_HI + 0.01f); pc_ui_rect(cx + 1.4f, y - 7.6f, cx + CELL - 3.4f, y + 7.6f, 0xFF2A2414, Z_HI + 0.015f); }
            tw = pc_ui_text_w(t, sc);
            if (tw > CELL - 7) { sc *= (CELL - 7) / tw; tw = CELL - 7; }
            pc_ui_text(cx + (CELL - 2 - tw) / 2, y - sc * 17.5f, t, sc, r->locked ? C_DIM : m ? C_TEXT : C_HELP);
        }
        return;
    }
    if (r->kind == CK_SLIDER) {
        text(r->share[0] ? 380 : end, ty, r->value, 0.5f, 48, 1, col);
        if (r->share[0]) text(end, ty + 1, r->share, 0.46f, 36, 1, r->locked ? C_DIM : C_GOLD);
        return;
    }
    if (r->value[0]) {
        float a = r->kind == CK_CHOICE && sel && !r->locked ? 12 : 0, w = text(end - a, ty, r->value, 0.5f, end - 36 - x - lw, 1, col);
        if (a) { pc_ui_arrow(mx(rtl ? end - 2 : end - a - w - 12, 0) , y, -1, C_GOLD); pc_ui_arrow(mx(rtl ? end - a - w - 12 : end - 2, 0), y, 1, C_GOLD); }
    }
}

/* the rows, the light bar and the scroll bar. In the in-between images (Smooth Motion) the rows move as one after a scroll,
   with those that left the list, and the light bar goes from row to row; another list, or a longer one, is there at once */
static void draw_list(CaseUi* c, int smooth)
{
    int v = vis(), ptop = c->top, psel = c->sel, i0 = c->top, i1;
    float h = row_h(), y = row_y(c, c->sel);
    if (smooth && c->was.frame + 1 == stream_game_frames() && c->was.page == c->page && c->was.n == c->n && abs(c->was.top - c->top) < v) {
        ptop = c->was.top; psel = c->was.sel;
        if (ptop < i0) i0 = ptop;
    }
    i1 = (ptop > c->top ? ptop : c->top) + v;
    if (c->sel < c->n && stop(&c->row[c->sel])) {
        pc_menu_moved((psel - ptop - c->sel + c->top) * h, Y0, Y1);
        rect(X0, y, X1, y + h, 0x38E8D9A8, Z_BG + 0.01f);
        frame(X0, y, X1, y + h, 1.4f, C_GOLD, Z_HI);
    }
    pc_menu_moved((c->top - ptop) * h, Y0, Y1);
    for (int i = i0; i < c->n && i < i1; i++) draw_row(c, i);
    if (c->n > v) {
        h = Y1 - Y0;
        pc_menu_moved(0, 0, 0);
        rect(BAR_X, Y0, BAR_X + 5, Y1, 0x40FFFFFF, Z_HI);
        pc_menu_moved(h * (ptop - c->top) / c->n, Y0, Y1);
        rect(BAR_X, Y0 + h * c->top / c->n, BAR_X + 5, Y0 + h * (c->top + v) / c->n, C_GOLD, Z_HI + 0.01f);
    }
    pc_menu_moved(0, 0, 0);
    c->was.frame = stream_game_frames(); c->was.page = c->page; c->was.n = c->n; c->was.top = c->top; c->was.sel = c->sel;
}

static void draw_bar(const CaseUi* c, const CasePanel* p)
{
    char g[6][40];
    struct { const char *glyph, *word; int what; } h[6];
    int n = 0;
    float x = 20, w = 0;
    if (p->ok[0]) { h[n].glyph = ui_glyph(UG_OK, g[n], 40); h[n].word = p->ok; h[n++].what = CE_OK; }
    if (p->change[0]) { h[n].glyph = ui_glyph(UG_CHANGE, g[n], 40); h[n].word = p->change; h[n++].what = CE_CHANGE; }
    h[n].glyph = ui_glyph(UG_BACK, g[n], 40); h[n].word = N_("Back"); h[n++].what = CE_BACK;
    if (p->def) { h[n].glyph = ui_glyph(UG_DEFAULT, g[n], 40); h[n].word = ui_pad() ? N_("Hold: Default") : N_("Default"); h[n++].what = CE_DEFAULT; }
    h[n].glyph = ui_glyph(UG_CAT, g[n], 40); h[n].word = N_("Page"); h[n++].what = CE_TAB;
    if (p->mode[0]) { h[n].glyph = ui_glyph(UG_MODE, g[n], 40); h[n].word = p->mode; h[n++].what = CE_MODE; }
    nhints = 0;
    for (int i = 0; i < n; i++) {
        w = ui_hint_w(h[i].glyph, h[i].word);
        if (x + w > 626) break;   /* (a long language: the last ones: the panel and the RUN tab have the mode too) */
        hints[nhints].x0 = x;
        x = ui_hint(x, Y_BAR, h[i].glyph, h[i].word, h[i].what == CE_DEFAULT && c->hold && !c->held_done ? (float)(SDL_GetTicks() - c->hold) / 500.0f : 0);
        hints[nhints].x1 = x - 4;
        hints[nhints++].what = h[i].what;
    }
}

static void draw_panel(CaseUi* c, const CasePanel* p)
{
    float y = Y0 + 2, w = PX1 - PX0, foot = GO_Y0 - 20;
    int lines;
    char g[40];
    if (p->icon) {
        int two = (itemdata[p->icon].type & 0x100) != 0;
        float iw = (two ? 136 : 68) * 0.8f;
        pc_item_icon((unsigned int)p->icon << 16, mx(PX0 + (w - iw) / 2, iw), y, 0.8f, 0xFFFFFFFF, 0.45f);
        y += 42;
    }
    y = wrap(PX0, y, w, p->title, 0.58f, C_TEXT, 2) + 1;
    if (p->sub[0]) { text(PX0, y, p->sub, 0.45f, w, 0, C_GOLD); y += 14; }
    rect(PX0, y + 2, PX1, y + 3, C_LINE, Z_HI);
    y += 8;
    if (p->note[0]) foot -= 15 * 0.42f / 0.5f * pc_ui_text_lines(w, p->note, 0.42f, 5) + 4;
    if (p->seed[0]) text(PX0, GO_Y0 - 18, p->seed, 0.45f, w, 0, C_HELP);
    if (p->note[0]) wrap(PX0, foot + 2, w, p->note, 0.42f, C_GOLD, 5);
    if (c->msg_t > 0) { c->msg_t--; wrap(PX0, y, w, c->msg, 0.5f, 0xFFFFE080, (int)((foot - y) / 14.7f)); }
    else {
        float rest = 0;
        for (int i = 0; i < 4; i++) if (p->line[i][0]) rest += 15;
        if (p->why[0]) rest += 13 * pc_ui_text_lines(w, p->why, 0.45f, 4) + 6;
        lines = (int)((foot - y - rest - 4) / 14.7f);
        if (p->text[0]) y = wrap(PX0, y, w, p->text, 0.5f, C_HELP, lines < 2 ? 2 : lines) + 4;
        for (int i = 0; i < 4; i++) {
            if (!p->line[i][0]) continue;
            if (p->mark == i) tri(mx(PX0 + 4, 0), y + 8, 4, rtl ? -1 : 1, C_GOLD);
            text(PX0 + (p->mark >= 0 && i < 2 ? 13 : 0), y, p->line[i], 0.47f, w - (p->mark >= 0 && i < 2 ? 13 : 0), 0, p->mark == i ? C_TEXT : C_HELP);
            y += 15;
        }
        if (p->why[0]) wrap(PX0, y + 4, w, p->why, 0.45f, C_LOCK, 4);
    }
    if (p->go[0]) {   /* the big button */
        const char* gl = ui_glyph(UG_GO, g, sizeof(g));
        float gw = ui_hint_w(gl, ""), tw = pc_ui_text_w(p->go, 0.55f), k = tw > w - gw - 18 ? (w - gw - 18) / tw : 1, gx;
        int hot = in_go(mx(c->mt.x, 0), c->mt.y);
        tw *= k;
        gx = PX0 + (w - gw - 4 - tw) / 2;
        rect(PX0, GO_Y0, PX1, GO_Y1, hot ? 0xFF8A2420 : 0xFF5E1512, Z_HI);
        frame(PX0, GO_Y0, PX1, GO_Y1, 1.2f, hot ? C_GOLD : 0xFFA0473A, Z_HI + 0.01f);
        ui_hint(gx, GO_Y0 + 4.5f, gl, "", 0);
        text(gx + gw + 4, GO_Y0 + 3 + (1 - k) * 4, p->go, 0.55f * k, w, 0, C_TEXT);
    }
}

void case_draw(CaseUi* c, const CasePanel* p)
{
    float tx[CASE_TABS + 1], sc;
    int smooth = pc_menu_moves();   /* (also what is drawn over it: a dialog, the character grid) */
    rtl = lang_rtl_text();
    pc_ui_raw(1);
    pc_ui_rect(0, TAB_Y0 - 4, 640, 480, 0xB8000000, Z_BG);
    sc = tab_places(c, tx);
    for (int i = 0; i < c->tabs; i++) {
        int on = i == c->cur;
        if (on) { rect(tx[i], TAB_Y0, tx[i + 1], TAB_Y1, 0xFF33280F, Z_BG + 0.005f); frame(tx[i], TAB_Y0, tx[i + 1], TAB_Y1 + 1, 1.2f, C_GOLD, Z_HI); }
        text((tx[i] + tx[i + 1]) / 2 + (on ? 4 : 0), TAB_Y0 + 11.5f - sc * 18, c->tab[i], sc, tx[i + 1] - tx[i], 2, on ? C_TEXT : C_HELP);
        if (on) tri(mx((tx[i] + tx[i + 1]) / 2 - pc_ui_text_w(c->tab[i], sc) / 2 - 3, 0), TAB_Y0 + 11, 3.2f, 0, C_GOLD);
    }
    rect(X0, TAB_Y1, PX1, TAB_Y1 + 1.2f, C_GOLD, Z_HI);
    rect(X0, Y_BAR - 6, PX1, Y_BAR - 5, 0x80FFFFFF, Z_BG + 0.01f);
    if (c->ask) {
        float y0, y1;
        pc_ui_dialog_place(c->q1, c->q2, 0.5f, 6, 0, &y0, &y1);
        if (long_answers(c)) pc_ui_dialog_btns(y0, y1, 0.4f, c->q1, c->q2, 0.5f, C_HELP, 6, (const char*[]){ c->b0, c->b1 }, 2, !c->yes);
        else pc_ui_dialog(y0, y1, 0.4f, c->q1, c->q2, 0.5f, C_HELP, 6, c->b0, c->b1, !c->yes, 0);
    } else if (p) {
        rect(444, Y0, 445, GO_Y1, C_LINE, Z_HI);
        draw_list(c, smooth);
        draw_panel(c, p);
        draw_bar(c, p);
    } else memset(c->keys, 1, sizeof(c->keys));   /* (what is pressed in the dialog over it is no press here) */
    pc_ui_raw(0);
    AdvEasySetTextureList(0);   /* the host's textures again (the font set its own) */
}
