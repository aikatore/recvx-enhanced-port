/* The BioRand spoiler log screen (--dev, F8; docs/BIORAND_INGAME.md "Spoiler log"): the pack's log_pl0.txt
 * (biorand_spoiler, pc/src/host/spoiler.c) as a list in the game's style - each room by area with its item spots,
 * the original item's icon and name, then what BioRand put there; or by the door randomizer's segments (their rooms,
 * the keys their locked doors need), or without doors by the parts BioRand placed the key items in. Key items only on
 * a toggle; the room the player is in is marked and shown first. With doors a third view, DOOR MAP: the door graph
 * (spoiler_layout) - each room a node with its picture (from the save folder: taken by pics_tick in play or by the
 * picture tour, bench_glue.c), a line to each room its doors lead to (an arrow when one-way, the keys at its middle),
 * the segments as groups; moved and zoomed with the sticks, L2/R2, a drag, the wheel or a pinch; the chosen room's
 * doors in a panel, and the route: the fewest doors from the player's room to the room confirmed (spoiler_route).
 *
 * It is a pause: F8 asks bhSysCallEvent for the game's own pause (system.c, as its PAUSE: ss_flg 0x80000000, every
 * control stopped by sp_flg 0, the world drawn as it stands, the music playing on), this screen is drawn in PAUSE's
 * place (bhSysCallScreenSaver mode 10) and the pause ends when it closes (bhSysCallEvent restores the pad and the
 * controls). The play time stands still too. Not in co-op (the partner's game runs on).
 *
 * Nothing is read per open: the log is read once per pack (biorand.c), the item icons are the trade screen's
 * textures (trade_glue.c pc_item_icons: loaded while a user wants them, released after; user ICON_USER), the rows are
 * one heap array (made at the first open, kept) rebuilt in place, the map's layout another (Map). The pictures are GL
 * textures the render thread keeps (gs.h gs_pic_*, one slot a room), drawn as a sprite of the icons' texture with the
 * picture bound in its place. Game thread, except spoiler_key (main thread: F8, Escape). */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/item.h"
#include "../../decomp/include/ps2/veronica/prog/ps2_NaDraw.h"
#include "../src/host/biorand.h"
#include "../src/host/spoiler.h"
#include "../src/host/cheat.h"
#include "../src/host/lang.h"
#include "../src/host/lobby.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/fileio.h"
#include "../src/host/touch.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

void host_log(const char* fmt, ...);
uint64_t gs_frame_count(void);
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_ui_arrow(float x, float y, int dir, unsigned int argb);
void pc_ui_poly(const float* p, int n, unsigned int col, float z);   /* ui_rows.c */
int pc_overlay_begin(int kind);
void pc_overlay_end(void);
int pc_item_icons(int user, int on);
void pc_item_icon(unsigned int w, float x, float y, float sc, unsigned int argb, float z);
unsigned int AdvGetCancelButton(void);
unsigned int AdvGetOkButton(void);
extern int coop_on;

enum { BTN_L2 = 0x1, BTN_R2 = 0x2, BTN_L1 = 0x4, BTN_R1 = 0x8, BTN_TRI = 0x10, BTN_SQUARE = 0x80, BTN_SELECT = 0x100,
       BTN_START = 0x800, BTN_UP = 0x1000, BTN_RIGHT = 0x2000, BTN_DOWN = 0x4000, BTN_LEFT = 0x8000 };   /* Pad[] bits */
enum { K_F8 = 1, K_ESC = 2 };
#define ICON_USER 4                     /* pc_item_icons: 1 the trade screen, 2 the weapon shortcuts */
/* layout (game 2D, 640x480) */
#define LX 28.0f                        /* the list's left and right */
#define RX 600.0f
#define LIST_Y 76.0f
#define RH 25.0f                        /* a row: an icon at half size is 24 high */
#define VIS 15
#define HELP_Y 456.0f
#define ICON_SC 0.5f
#define OLD_X (LX + 40)                 /* an item row: the spot, the original's icon and name, the arrow, the new one's */
#define OLD_NAME_X (OLD_X + 72)
#define ARROW_X 316.0f
#define NEW_X 326.0f
#define NEW_NAME_X (NEW_X + 72)
#define TAB_Y 46.0f
#define Z_DIM 1.25f                     /* as the trade screen: in front of the world */
#define Z_UI 1.3f

enum { R_AREA, R_ROOM, R_ITEM, R_SEG, R_NEED, R_PART, R_OTHER, R_INVHEAD, R_INV, R_TEXT };
#define V_MAP 2                         /* the door map's view (no rows: map_draw) */
#define MAX_PATH 64
typedef struct { unsigned char kind; unsigned char sub; short idx; } Row;   /* sub: R_NEED / R_INV the first icon */
#define MAX_ROWS (SP_ITEMS * 2 + SP_ROOMS + 3 * SP_SEGS + 32)
#define PER_LINE 9                      /* icons on an R_NEED / R_INV row */

static Row* rows;                       /* MAX_ROWS, made at the first open and kept (not in the 0x40000000 window) */
static struct {
    int open, closing;                  /* open: the screen is up; closing: closed, the pause ends at the next bhSysCallEvent */
    int view, keys;                     /* view 0 by area, 1 by segment (or part), V_MAP; keys: key items only */
    int top, n;                         /* the first row shown, the rows */
    int state;                          /* SPOILER_*, or -1 no BioRand game */
    int here;                           /* the player's room (its code), -1 */
    int stv;                            /* the play time at the open */
    unsigned int frames;                /* drawn while open (the log) */
    const Spoiler* sp;
    MouseTake mt;
    /* the door map: the route's target (0 none, kept while the pack is), the route there from the player's room (its
       doors; npath: their count, 0 there, -1 none, -2 no target) */
    unsigned short target;
    int npath;
    short path[MAX_PATH];
} sm;
static int keys_req, req_age;           /* spoiler_key's, the frames an F8 waited for a pause */
static void set_view(int v);
static void toggle_keys(void);
static void map_open(void);
static void map_draw(void);
static void pics_tick(void);
static void map_input(unsigned int press, unsigned int rept, unsigned int ok, MouseTake* m);

/* ---------------------------------------------------------------- texts */
/* the English game's short item names in full (the inventory's width made them short; "{" and "|" are its font's
   alpha and sigma); another language's names are shown as they are */
static const char* const full_items[][2] = {
    { "F. Aid Spray", "First Aid Spray" }, { "M.Gun Bullets", "Machine Gun Bullets" }, { "A.Rifle Bullets", "Assault Rifle Bullets" },
    { "Sp. Alloy Emblem", "Special Alloy Emblem" }, { "Chem.Storage Key", "Chemical Storage Key" }, { "Sq. Valve Handle", "Square Valve Handle" },
    { "Clement {", "Clement Alpha" }, { "Clement |", "Clement Sigma" },
};

/* id's name: the game's in its language (cheat_glue.c read_names; full_items), else BioRand's split at its capitals */
static const char* item_name(int id, const char* br, char* buf, int n)
{
    int k = 0;
    if (id == 0) return tr("(nothing)");
    if (id > 0 && id < CHEAT_ITEMS && g_cheat.names[id][0]) {
        for (k = 0; k < (int)(sizeof(full_items) / sizeof(full_items[0])); k++)
            if (!strcmp(g_cheat.names[id], full_items[k][0])) return full_items[k][1];
        /* the two crest keys, "S" and "G" in the English name: by BioRand's name, as the game's spelling of them is unchecked */
        if (!strncmp(g_cheat.names[id], "Crest Key", 9) && (!strcmp(br, "CrestKeyS") || !strcmp(br, "CrestKeyG")))
            return br[8] == 'S' ? "Crest Key Silver" : "Crest Key Gold";
        return g_cheat.names[id];
    }
    k = 0;
    if (!br[0]) return "?";
    for (const char* s = br; *s && k < n - 2; s++) {
        if (s > br && *s >= 'A' && *s <= 'Z' && s[-1] >= 'a' && s[-1] <= 'z') buf[k++] = ' ';
        buf[k++] = *s;
    }
    buf[k] = 0;
    return buf;
}

/* "Cell block (start)" (area view: without its area's "Prison: "), else "Room 11"; the door map: a name another room
   of the log has too (a room's story cases, 5010 / 5011; Claire's and Chris's 7070 / A070) gets its file, "(RM_4011)" */
static const char* room_name(unsigned short code, int short_name, char* buf, int n)
{
    const char* nm = tp_place_full(spoiler_room_stage(code), spoiler_room_room(code)), *c;
    if (!nm) snprintf(buf, n, tr("Room %d"), spoiler_room_room(code));
    else snprintf(buf, n, "%s", short_name && (c = strstr(nm, ": ")) ? c + 2 : nm);
    for (int i = 0; nm && sm.view == V_MAP && i < sm.sp->nroom; i++) {
        unsigned short o = sm.sp->room[i].code;
        const char* on = o != code ? tp_place_full(spoiler_room_stage(o), spoiler_room_room(o)) : NULL;
        if (on && !strcmp(on, nm)) {
            size_t k = strlen(buf);
            snprintf(buf + k, n - k, " (RM_%d%02d%d)", spoiler_room_stage(code), spoiler_room_room(code), spoiler_room_variant(code));
            break;
        }
    }
    return buf;
}

/* ---------------------------------------------------------------- the rows */
static int shown(const SpItem* it) { return !sm.keys || it->key; }
static void add(int kind, int idx, int sub)
{
    if (sm.n >= MAX_ROWS) return;
    rows[sm.n].kind = (unsigned char)kind;
    rows[sm.n].sub = (unsigned char)sub;
    rows[sm.n++].idx = (short)idx;
}

/* the room's shown items (of part p, -2 any): its row and theirs; 0 none shown */
static int add_room(const Spoiler* sp, int r, int p)
{
    int i, any = 0;
    for (i = 0; i < sp->nitem; i++)
        if (sp->item[i].room == sp->room[r].code && shown(&sp->item[i]) && (p == -2 || (sp->item[i].key && sp->item[i].part == p))) {
            if (!any++) add(R_ROOM, r, 0);
            add(R_ITEM, i, 0);
        }
    return any;
}

static int has(const Spoiler* sp, int r, int p)
{
    for (int i = 0; i < sp->nitem; i++)
        if (sp->item[i].room == sp->room[r].code && shown(&sp->item[i]) && (p == -2 || (sp->item[i].key && sp->item[i].part == p))) return 1;
    return 0;
}

static void build(void)
{
    const Spoiler* sp = sm.sp;
    int r, s, k, stage = -99;
    sm.n = 0;
    if (sm.state != SPOILER_OK) { add(R_TEXT, sm.state, 0); return; }
    if (sm.view == V_MAP) return;   /* (the graph: map_draw) */
    if (!sp->nitem) { add(R_TEXT, 100, 0); return; }
    if (sm.view == 0) {
        if (sp->ninv && !sm.keys) {
            add(R_INVHEAD, 0, 0);
            for (k = 0; k < sp->ninv; k += PER_LINE) add(R_INV, 0, k);
        }
        for (r = 0; r < sp->nroom; r++) {
            if (!has(sp, r, -2)) continue;
            if (spoiler_room_stage(sp->room[r].code) != stage) add(R_AREA, stage = spoiler_room_stage(sp->room[r].code), 0);
            add_room(sp, r, -2);
        }
    } else if (spoiler_has_doors(sp)) {
        for (s = 0; s <= sp->nseg; s++) {   /* (nseg: the rooms of no segment) */
            int head = 0;
            for (r = 0; r < sp->nroom; r++) {
                if ((s < sp->nseg ? sp->room[r].seg != s : sp->room[r].seg >= 0) || !has(sp, r, -2)) continue;
                if (!head++) {
                    add(s < sp->nseg ? R_SEG : R_OTHER, s, 0);
                    for (k = 0; s < sp->nseg && k < sp->seg[s].nneed; k += PER_LINE) add(R_NEED, s, k);
                }
                add_room(sp, r, -2);
            }
        }
    } else {
        add(R_TEXT, 101, 0);
        for (s = 0; s < sp->parts; s++) {
            add(R_PART, s, 0);
            for (r = 0; r < sp->nroom; r++) add_room(sp, r, s);
        }
    }
}

/* ---------------------------------------------------------------- the door map's rows */
static int ndoors(unsigned short code)
{
    int n = 0;
    for (int d = 0; d < sm.sp->ndoor; d++) n += sm.sp->door[d].from == code;
    return n;
}

/* the map's room for a game room: it, else another story case of it with doors, else 0 */
static unsigned short map_room(int code)
{
    const SpRoom* r = spoiler_room(sm.sp, (unsigned short)code);
    if (r && ndoors(r->code)) return r->code;
    for (int i = 0; i < sm.sp->nroom; i++)
        if ((sm.sp->room[i].code & 0xFFF0) == (code & 0xFFF0) && ndoors(sm.sp->room[i].code)) return sm.sp->room[i].code;
    return 0;
}

static int one_way(const SpDoor* d)   /* no door of its target leads back through the door it arrives at */
{
    for (int i = 0; i < sm.sp->ndoor; i++)
        if (sm.sp->door[i].from == d->to && sm.sp->door[i].door == d->entr && sm.sp->door[i].to == d->from) return 0;
    return 1;
}

static int max_top(void) { return sm.n > VIS - 1 ? sm.n - (VIS - 1) : 0; }   /* (VIS - 1: a pinned heading takes a row) */
static void scroll_to(int t) { sm.top = t < 0 ? 0 : t > max_top() ? max_top() : t; }
static int head(int k) { return k == R_AREA || k == R_SEG || k == R_PART || k == R_OTHER || k == R_INVHEAD; }
static int nviews(void) { return sm.state == SPOILER_OK && spoiler_has_doors(sm.sp) ? 3 : 2; }

static int room_index(unsigned short code) { const SpRoom* r = spoiler_room(sm.sp, code); return r ? (int)(r - sm.sp->room) : -1; }

/* the row of the player's room (any of its story cases when not this one), -1 */
static int here_row(void)
{
    int i, near = -1;
    for (i = 0; i < sm.n; i++) {
        unsigned short c;
        if (rows[i].kind != R_ROOM) continue;
        c = sm.sp->room[rows[i].idx].code;
        if (c == sm.here) return i;
        if (near < 0 && (c & 0xFFF0) == (sm.here & 0xFFF0)) near = i;
    }
    return near;
}

static void jump_here(void)
{
    int i = here_row();
    if (i >= 0) scroll_to(i > 0 && head(rows[i - 1].kind) ? i - 1 : i);
}

static void rebuild(int keep_here)
{
    build();
    if (keep_here) jump_here();
    else scroll_to(sm.top);
}

/* ---------------------------------------------------------------- open, close */
static int tex_used(void)   /* the game's texture entries in use (the log: the icons come and go) */
{
    int n = 0;
    for (int i = 0; i < PC_TEX_ENTRIES; i++) n += tbuf[i].count != 0;
    return n;
}

static int open(void)
{
    if (!rows && !(rows = malloc(MAX_ROWS * sizeof(Row)))) { host_log("spoiler: out of memory\n"); return 0; }
    sm.sp = NULL;
    sm.state = -1;
    {
        static const Spoiler* last;   /* the map's route target is kept while the pack is */
        if (biorand_active()) sm.sp = biorand_spoiler(&sm.state);
        if (sm.sp != last) { last = sm.sp; sm.target = 0; }
    }
    sm.here = (sys->stg_no + 1) << 12 | (sys->rom_no & 0xFF) << 4 | (sys->rcase & 0xF);
    if (sm.view >= nviews()) sm.view = 0;
    if (nviews() == 3) map_open();
    sm.stv = sys->stv_tm;
    sm.top = 0;
    sm.open = 1;
    memset(&sm.mt, 0, sizeof(sm.mt));
    rebuild(1);
    pc_item_icons(ICON_USER, 1);
    CallSystemSe(0, 3);
    sm.frames = 0;
    host_log("spoiler: open in %04X (%d rows); play time %d, player at %.1f %.1f motion %u frame %d; %d texture entries in use\n", sm.here, sm.n,
             sys->stv_tm, plp->px, plp->pz, plp->mtn_no, plp->frm_no, tex_used());
    return 1;
}

static void close_screen(void)
{
    if (!sm.open) return;
    sm.open = 0;
    sm.closing = 1;
    host_log("spoiler: closed after %u frames; play time %d, player at %.1f %.1f motion %u frame %d\n", sm.frames, sys->stv_tm, plp->px, plp->pz,
             plp->mtn_no, plp->frm_no);   /* (the play time is put back below: sync.c may have counted this frame) */
    sys->stv_tm = sm.stv;
    pc_item_icons(ICON_USER, 0);
    g_menu_mouse.active = 0;
    g_lobby_io.list_on = 0;
    CallSystemSe(0, 0);
}

void spoiler_key(int k) { __atomic_or_fetch(&keys_req, k == 1 ? K_F8 : K_ESC, __ATOMIC_ACQ_REL); }   /* main thread */

int pc_spoiler_want(void)
{
    if (!(__atomic_load_n(&keys_req, __ATOMIC_ACQUIRE) & K_F8)) return 0;
    __atomic_and_fetch(&keys_req, ~K_F8, __ATOMIC_ACQ_REL);
    if (coop_on) host_log("spoiler: not in co-op (the partner's game runs on)\n");
    if (coop_on || sm.open || sm.closing) return 0;
    return open();
}

int pc_spoiler_up(void) { return sm.open || sm.closing; }
int pc_spoiler_done(void)
{
    if (!sm.closing) return 0;
    sm.closing = 0;
    sys->stv_tm = sm.stv;   /* (the vertical blanks since the close) */
    return 1;
}

/* every frame (biorand_frame): an F8 that found no pause to take is dropped; a pause that ended otherwise (a soft
   reset) takes the screen with it */
void spoiler_tick(void)
{
    static int st_from = -1, st_n, st_t;   /* test aid RECVX_SPOILER_STRESS="f:n": from presented frame f, n opens and closes */
    if (st_from == -1) {
        const char* e = getenv("RECVX_SPOILER_STRESS");
        st_from = e && sscanf(e, "%d:%d", &st_from, &st_n) == 2 ? st_from : -2;
    }
    if (st_n > 0 && st_from >= 0 && gs_frame_count() >= (uint64_t)st_from && ++st_t % 6 == 0) {   /* F8 every 6 frames: open, close */
        if (sm.open) {   /* a bit of each: a scroll, every 5th the other view, every 7th the key items */
            scroll_to(sm.top + st_n % 40);
            if (st_n % 5 == 0) set_view((sm.view + 1) % nviews());
            if (st_n % 7 == 0) toggle_keys();
            if (--st_n == 0) host_log("spoiler: stress done\n");
        }
        spoiler_key(1);
    }
    if (!sm.open && !sm.closing) {
        int k = __atomic_load_n(&keys_req, __ATOMIC_ACQUIRE);
        pics_tick();
        if (k & K_ESC) __atomic_and_fetch(&keys_req, ~K_ESC, __ATOMIC_ACQ_REL);
        if (!(k & K_F8)) req_age = 0;
        else if (++req_age > 3) { __atomic_and_fetch(&keys_req, ~K_F8, __ATOMIC_ACQ_REL); req_age = 0; }
        return;
    }
    if (!(sys->ss_flg & 0x80000000)) {
        close_screen();
        sm.closing = 0;
    }
}

/* ---------------------------------------------------------------- input */
static void group(int dir)
{
    int i = sm.top + dir;
    while (i >= 0 && i < sm.n && !head(rows[i].kind)) i += dir;
    if (i >= 0 && i < sm.n) { scroll_to(i); CallSystemSe(0, 2); }
    else if (dir > 0) scroll_to(max_top());
    else scroll_to(0);
}

static int in(float x, float y, float x0, float y0, float x1, float y1) { return x >= x0 && x < x1 && y >= y0 && y < y1; }

static int pinned(void)   /* the heading drawn pinned in the list's first slot, -1 none (as draw) */
{
    int h = sm.top;
    while (h >= 0 && h < sm.n && !head(rows[h].kind)) h--;
    return h >= 0 && h != sm.top && sm.n ? h : -1;
}

static int row_at(int slot)   /* the row drawn in a slot of the list, -1 */
{
    int i;
    if (slot < 0 || slot >= VIS) return -1;
    i = pinned() >= 0 ? (slot ? sm.top + slot - 1 : pinned()) : sm.top + slot;
    return i < sm.n ? i : -1;
}
static float keys_x(void) { return RX - pc_ui_text_w("KEY ITEMS ONLY", 0.5f) - 20; }
static float tab_w(void) { float w = (keys_x() - LX - 8) / nviews(); return w > 150 ? 150 : w; }   /* (three: left of the toggle) */
static float tab_x(int t) { return LX + t * tab_w(); }
static float close_x(void) { return RX - pc_ui_text_w("CLOSE", 0.5f) - 12; }

static void set_view(int v) { if (v != sm.view) { sm.view = v; sm.top = 0; rebuild(sm.view == 0); CallSystemSe(0, 2); } }
static void toggle_keys(void) { sm.keys = !sm.keys; sm.top = 0; rebuild(sm.view == 0); CallSystemSe(0, 2); }

static void input(void)
{
    unsigned int press = Pad[CurrentPortId].press, rept = Pad[CurrentPortId].Rept;
    unsigned int cancel = sys->keytype < 3 ? AdvGetCancelButton() : 0x40, ok = sys->keytype < 3 ? AdvGetOkButton() : 0x20;
    MouseTake* m = &sm.mt;
    int k = __atomic_exchange_n(&keys_req, 0, __ATOMIC_ACQ_REL), map = sm.view == V_MAP && sm.state == SPOILER_OK;
    g_menu_mouse.active = 1;   /* the cursor shows (pc_in_play is off in a pause) */
    g_lobby_io.list_on = 1;    /* Page Up / Down, Home, End (lobby_io.c) */
    menu_mouse_take(m);
    if (k || m->right || (press & (cancel | BTN_START))) { close_screen(); return; }
    while (g_lobby_io.tail != __atomic_load_n(&g_lobby_io.head, __ATOMIC_ACQUIRE)) {
        int key = g_lobby_io.keys[g_lobby_io.tail & 63];
        lobby_key_done();
        if (key == LK_PGUP) scroll_to(sm.top - VIS);
        else if (key == LK_PGDN) scroll_to(sm.top + VIS);
        else if (key == LK_HOME) scroll_to(0);
        else if (key == LK_END) scroll_to(max_top());
    }
    if (m->left) {
        int t;
        for (t = 0; t < nviews() && !in(m->x, m->y, tab_x(t) - 6, TAB_Y - 4, tab_x(t) + tab_w() - 10, TAB_Y + 18); t++) {}
        if (t < nviews()) { set_view(t); return; }
        if (in(m->x, m->y, close_x() - 6, HELP_Y - 4, RX + 10, HELP_Y + 18)) { close_screen(); return; }
        if (!map && in(m->x, m->y, keys_x() - 4, TAB_Y - 4, RX + 6, TAB_Y + 18)) toggle_keys();
        else if (!map && sm.n > VIS && in(m->x, m->y, RX + 6, LIST_Y, RX + 20, LIST_Y + VIS * RH))   /* the scroll bar: there */
            scroll_to((int)((m->y - LIST_Y) / (VIS * RH) * sm.n) - VIS / 2);
    }
    if (map) { map_input(press, rept, ok, m); return; }
    if (m->wheel) scroll_to(sm.top - 3 * m->wheel);
    if (rept & BTN_UP) scroll_to(sm.top - 1);
    else if (rept & BTN_DOWN) scroll_to(sm.top + 1);
    else if (rept & (BTN_LEFT | BTN_L2)) scroll_to(sm.top - VIS);
    else if (rept & (BTN_RIGHT | BTN_R2)) scroll_to(sm.top + VIS);
    else if (press & BTN_L1) group(-1);
    else if (press & BTN_R1) group(1);
    else if (press & BTN_TRI) set_view((sm.view + 1) % nviews());
    else if (press & BTN_SQUARE) toggle_keys();
    else if (press & BTN_SELECT) { jump_here(); CallSystemSe(0, 2); }
}

/* ---------------------------------------------------------------- drawing */
static void text_fit(float x, float y, const char* s, float sc, float w, unsigned int argb)
{
    float tw = pc_ui_text_w(s, sc);
    if (tw > w && tw > 0) { float s2 = sc * w / tw; pc_ui_text(x, y + (sc - s2) * 12, s, s2, argb); }
    else pc_ui_text(x, y, s, sc, argb);
}

/* item id's icon at x, y (half size), else a frame with "?"; its width */
static float icon(int id, float x, float y)
{
    if (id > 0 && id < CHEAT_ITEMS) {
        pc_item_icon((unsigned int)id << 16, x, y, ICON_SC, 0xFFFFFFFF, 1.0f);
        return itemdata[id].type & 0x100 ? 68.0f : 34.0f;
    }
    pc_ui_rect(x + 4, y + 2, x + 30, y + 22, 0x60404040, Z_UI);
    pc_ui_text(x + 12, y + 5, id ? "?" : "-", 0.45f, 0xFF808080);
    return 34.0f;
}

static void item_text(int id, const char* br, int n, float x, float y, float w, unsigned int col)
{
    char nb[SP_NAME + 8], t[96];
    const char* nm = item_name(id, br, nb, sizeof(nb));
    if (n > 1) snprintf(t, sizeof(t), "%s x%d", nm, n);
    else snprintf(t, sizeof(t), "%s", nm);
    text_fit(x, y + 5, t, 0.48f, w, col);
}

/* room rm's line from x: its name (short under an area heading), "(you are here)" or its enemy, its RM_ file and code */
static void room_line(const SpRoom* rm, int here, int short_name, float x, float y)
{
    char b[160], nb[96];
    float w;
    room_name(rm->code, short_name, nb, sizeof(nb));
    snprintf(b, sizeof(b), "RM_%d%02d%d  %04X", spoiler_room_stage(rm->code), spoiler_room_room(rm->code), spoiler_room_variant(rm->code), rm->code);
    w = pc_ui_text_w(b, 0.4f);
    if (here) pc_ui_rect(LX - 2, y + 2, RX, y + RH - 3, 0x5040C060, Z_UI);
    text_fit(x, y + 5, nb, 0.52f, RX - x - w - 144, here ? 0xFF80FF80 : 0xFFFFFFFF);
    pc_ui_text(RX - w - 4, y + 7, b, 0.4f, 0xFF9090A0);
    if (here) text_fit(RX - w - 140, y + 7, "(you are here)", 0.4f, 130, 0xFF80FF80);
    else if (rm->enemy[0]) { tr_snprintf(b, sizeof(b), tr("Enemy: %s"), rm->enemy); text_fit(RX - w - 140, y + 7, b, 0.4f, 130, 0xFFE09090); }
}

/* a door of the map's panel, x0..x1 (20 high): "Door 3", an arrow, the room it leads to (green the player's, pink the
   route's target), a note when the way back is not the same, the keys it asks for */
/* an arrow head, its tip at x, y, pointing along dx, dy (a unit vector), s long */
static void tri(float x, float y, float dx, float dy, float s, unsigned int col)
{
    float t[6] = { x, y, x - dx * s - dy * s * 0.62f, y - dy * s + dx * s * 0.62f, x - dx * s + dy * s * 0.62f, y - dy * s - dx * s * 0.62f };
    pc_ui_poly(t, 3, col, Z_UI);
}

static void door_line(const SpDoor* d, float x0, float x1, float y)
{
    char b[TR_TEXT_MAX], nb[96];
    const char* note = d->flags & SPD_SELF ? "(leads back into this room)" : d->flags & SPD_OTHER_SIDE ? "(opens from the other side)" :
                       one_way(d) ? "(one-way)" : NULL;
    unsigned int col = d->to == map_room(sm.here) ? 0xFF80FF80 : d->to == sm.target ? 0xFFFF80E0 : 0xFFFFFFFF;
    float x = x0 + 6, kw = 0, nw, ow = 0, avail;
    int k;
    if (d->door == 255) snprintf(b, sizeof(b), "%s", "Passage");
    else tr_snprintf(b, sizeof(b), tr("Door %d"), d->door);
    text_fit(x, y + 5, b, 0.36f, 46, 0xFFA0A0A0);
    pc_ui_rect(x + 48, y + 9, x + 56, y + 11, col, Z_UI);
    tri(x + 62, y + 10, 1, 0, 7, col);
    for (k = 0; k < d->nneed; k++) kw += d->need[k] > 0 && d->need[k] < CHEAT_ITEMS && (itemdata[d->need[k]].type & 0x100) ? 54 : 27;
    x += 64;
    avail = x1 - x - kw - 4;
    if (note) { ow = pc_ui_text_w(note, 0.34f); if (ow > avail * 0.45f) ow = avail * 0.45f; }
    room_name(d->to, 0, nb, sizeof(nb));
    nw = pc_ui_text_w(nb, 0.42f);
    if (nw > avail - ow - 6) nw = avail - ow - 6;
    text_fit(x, y + 3, nb, 0.42f, nw, col);
    if (note) text_fit(x + nw + 6, y + 6, note, 0.34f, ow, 0xFFE0A060);
    for (x = x1 - kw, k = 0; k < d->nneed; k++)
        if (d->need[k] > 0 && d->need[k] < CHEAT_ITEMS) { pc_item_icon((unsigned int)d->need[k] << 16, x, y, 0.4f, 0xFFFFFFFF, 1.0f); x += itemdata[d->need[k]].type & 0x100 ? 54 : 27; }
}

static void draw_row(int i, float y)
{
    const Spoiler* sp = sm.sp;
    const Row* r = &rows[i];
    char b[160], nb[96];
    int k;
    switch (r->kind) {
    case R_TEXT: {
        const char* s = r->idx == -1 ? "No BioRand game: start one from EXTRA, BIORAND." :
                        r->idx == SPOILER_MISSING ? "This BioRand pack has no spoiler log (log_pl0.txt)." :
                        r->idx == SPOILER_BROKEN ? "The spoiler log could not be read: it is not a BioRand log." :
                        r->idx == 100 ? "The spoiler log lists no item spots." :
                        r->idx == 101 ? "Doors not randomized: the key items by the parts BioRand placed them in." :
                        r->idx == 102 ? "No door of this room is in the spoiler log." : "";
        text_fit(LX + (r->idx == 102 ? 8 : 0), y + 5, s, 0.5f, RX - LX, r->idx >= 101 ? 0xFFA0A0A0 : 0xFFF0C060);
        break;
    }
    case R_AREA: case R_SEG: case R_PART: case R_OTHER: case R_INVHEAD: {
        unsigned int col = r->kind == R_AREA ? 0xFFFFE080 : r->kind == R_INVHEAD ? 0xFFA0E0A0 : 0xFF90D0FF;
        pc_ui_rect(LX - 6, y + 1, RX, y + RH - 2, 0x70304868, Z_UI);
        if (r->kind == R_SEG) {   /* "SEGMENT 2", then where it starts and ends */
            char a[64];
            snprintf(b, sizeof(b), tr("SEGMENT %d"), r->idx + 1);
            text_fit(LX, y + 4, b, 0.55f, 124, col);
            snprintf(nb, sizeof(nb), "%s  -  %s", room_name(sp->seg[r->idx].from, 0, a, sizeof(a)), room_name(sp->seg[r->idx].to, 0, b, sizeof(b)));
            text_fit(LX + 130, y + 6, nb, 0.42f, RX - LX - 140, 0xFFB0C8E0);
            break;
        }
        if (r->kind == R_AREA) snprintf(b, sizeof(b), "%s", tp_stage_name(r->idx));
        else if (r->kind == R_PART) snprintf(b, sizeof(b), tr("KEY ITEMS, PART %d"), r->idx + 1);
        else snprintf(b, sizeof(b), "%s", r->kind == R_OTHER ? "OTHER ROOMS" : "START INVENTORY");
        text_fit(LX, y + 4, b, 0.55f, RX - LX - 8, col);   /* (pc_ui_text translates) */
        break;
    }
    case R_NEED: {
        float x = LX + 130;
        if (!r->sub) text_fit(LX + 8, y + 6, "Locks need:", 0.45f, 116, 0xFFB0B0B0);
        for (k = r->sub; k < sp->seg[r->idx].nneed && k < r->sub + PER_LINE; k++) x += icon(sp->seg[r->idx].need[k], x, y) + 4;
        break;
    }
    case R_INV: {
        float x = LX + 8;
        for (k = r->sub; k < sp->ninv && k < r->sub + PER_LINE; k++) {
            x += icon(sp->inv[k].id, x, y);
            if (sp->inv[k].n > 1) { snprintf(b, sizeof(b), "%d", sp->inv[k].n); pc_ui_text(x + 1, y + 8, b, 0.4f, 0xFF60F060); x += pc_ui_text_w(b, 0.4f) + 2; }
            x += 10;
        }
        break;
    }
    case R_ROOM: room_line(&sp->room[r->idx], sp->room[r->idx].code == sm.here || i == here_row(), sm.view == 0, LX + 6, y); break;
    case R_ITEM: {
        const SpItem* it = &sp->item[r->idx];
        unsigned int col = it->key ? 0xFFFFE060 : 0xFFE0E0E0;
        if (it->key) pc_ui_rect(OLD_X - 4, y + 1, RX, y + RH - 2, 0x30FFD040, Z_UI);
        snprintf(b, sizeof(b), "%d", it->spot);
        pc_ui_text(LX + 14, y + 7, b, 0.4f, 0xFF8090A0);
        icon(it->old_id, OLD_X, y);
        item_text(it->old_id, it->old_name, it->old_n, OLD_NAME_X, y, ARROW_X - OLD_NAME_X - 14, 0xFFA8A8A8);
        pc_ui_rect(ARROW_X - 14, y + 11.5f, ARROW_X - 4, y + 13.5f, col, Z_UI);
        pc_ui_arrow(ARROW_X, y + 12.5f, 1, col);
        icon(it->new_id, NEW_X, y);
        item_text(it->new_id, it->new_name, it->new_n, NEW_NAME_X, y, RX - NEW_NAME_X - 4, col);
        break;
    }
    }
}

/* ---------------------------------------------------------------- the door map: a graph */
#define GY0 94.0f                       /* the graph's area: top and bottom (its sides: the whole view, widescreen too) */
#define GY1 338.0f
#define PANEL_Y 342.0f                  /* the chosen room's panel */
#define PIC_H 96                        /* a node: the picture (world units, 4:3), the name under it */
#define ZMAX 3.0f
typedef struct {
    SpLayout l;
    const Spoiler* sp;                  /* the log laid out */
    float cx, cy, z, tx, ty, tz;        /* the view: the world point at the area's centre, 2D px a world unit; t*: where it eases to */
    float hx, hy, lx, ly;               /* the left button: pressed at, last seen */
    int sel, seg, held;                 /* the chosen room (index, -1), the group shown (-1 all), the left button held (2: dragged) */
    int npic, nnode;                    /* rooms with a picture, on the map */
    signed char pic[SP_ROOMS];          /* 0 not looked for, 1 in picture slot <its index>, -1 none */
} Map;
static Map* mp;
extern volatile unsigned char pad_rstick[2];   /* pad.c */
typedef struct { int slot; float r[4], uv[4]; unsigned int col; } PicDraw;   /* gs.h GsPicDraw */
void stream_pic(const void* d, unsigned int len);   /* gs: a room picture over this frame's image */
void gs_pic_put(int slot, void* rgba);
void* gs_pic_load(const char* path);
void gs_pic_capture(const char* path);
void pc_ui_bar(float x0, float y0, float x1, float y1, float w, unsigned int col, float z);       /* ui_rows.c */
int pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
float pc_hor_scale(void);
void voices_cache_path(char* p, size_t n, const char* name);   /* teleport.c: <save folder>/name */
int pc_in_play(const BH_PWORK* p, int scope);
int room_ready(void);
static const unsigned int seg_cols[SP_SEGS + 1] = { 0xFF5C9CFF, 0xFFF0A040, 0xFFC078F0, 0xFF40C8C0, 0xFFF07090, 0xFFB8B840, 0xFF8890F8, 0xFFC08858, 0xFF909090 };

/* room stg/rom's picture file: <save folder>/room-pictures/RM_SRR.png (made by pics_tick and the picture tour, bench_glue.c) */
void spoiler_pic_path(char* b, int n, int stg, int rom)
{
    char nm[40];
    snprintf(nm, sizeof(nm), "room-pictures/RM_%d%02d.png", stg, rom);
    voices_cache_path(b, (size_t)n, nm);
}

/* every frame out of the screen, in a BioRand game: a room without a picture gets one after 3 s of play in it (the image
   the player sees, gs_gl.c pic_grab; nothing of the game changes) */
static void pics_tick(void)
{
    static int room = -1, frames;
    char b[1100];
    FILE* f;
    if (!biorand_active() || !plp || !pc_in_play(plp, 0) || !room_ready()) { frames = 0; return; }
    if (sys->stg_no * 100 + sys->rom_no != room) { room = sys->stg_no * 100 + sys->rom_no; frames = 0; }
    if (++frames != 90) return;
    spoiler_pic_path(b, sizeof(b), sys->stg_no, sys->rom_no);
    if ((f = pc_fopen(b, "rb"))) { fclose(f); return; }
    gs_pic_capture(b);
}

static int grp_of(int r) { int s = sm.sp->room[r].seg; return s >= 0 && s < sm.sp->nseg ? s : sm.sp->nseg; }
static int on_map(int r) { return r >= 0 && mp->l.x[r] != SP_NO_NODE; }
static float ax0, ax1;                  /* the graph's area's sides (map_input sets them: the whole view) */
#define gx0() ax0
#define gx1() ax1
static void area(void) { ax0 = 326.0f - 320.0f * pc_hor_scale(); ax1 = 314.0f + 320.0f * pc_hor_scale(); }
static float scr_x(float x) { return (gx0() + gx1()) / 2 + (x - mp->cx) * mp->z; }
static float scr_y(float y) { return (GY0 + GY1) / 2 + (y - mp->cy) * mp->z; }
static float zclamp(float z) { return z < 0.03f ? 0.03f : z > ZMAX ? ZMAX : z; }
static int shown_grp(int r) { return mp->seg < 0 || grp_of(r) == mp->seg; }

/* the view eases to centre world x, y at zoom z (0: as it is) */
static void look_at(float x, float y, float z)
{
    mp->tx = x; mp->ty = y;
    if (z > 0) mp->tz = zclamp(z);
}

static void fit(const int* b)   /* box x0 y0 x1 y1 in view */
{
    float zx = (gx1() - gx0() - 16) / (float)(b[2] - b[0] + 80), zy = (GY1 - GY0 - 36) / (float)(b[3] - b[1] + 80), z = zclamp(zx < zy ? zx : zy);
    look_at((b[0] + b[2]) / 2.0f, (b[1] + b[3]) / 2.0f - 14 / z, z);   /* (room above for its heading) */
}

static void focus(int r, float z) { if (on_map(r)) look_at(mp->l.x[r] + SP_NODE_W / 2.0f, mp->l.y[r] + SP_NODE_H / 2.0f, z); }

/* the route: from the player's room to the target, again when either changed */
static void route(void)
{
    unsigned short h = map_room(sm.here);
    sm.npath = h && sm.target ? spoiler_route(sm.sp, h, sm.target, sm.path, MAX_PATH) : -2;
}

/* the screen opens on the map (or its view is chosen): laid out once per log, the player's room chosen and in the middle */
static void map_open(void)
{
    int h;
    if (!mp && !(mp = calloc(1, sizeof(Map)))) { host_log("spoiler: out of memory\n"); return; }
    if (mp->sp != sm.sp) {
        spoiler_layout(sm.sp, &mp->l);
        mp->sp = sm.sp;
        memset(mp->pic, 0, sizeof(mp->pic));   /* (the picture slots are the rooms' indexes) */
        mp->cx = mp->l.w / 2.0f; mp->cy = mp->l.h / 2.0f; mp->z = 0.1f;
    }
    for (int r = mp->nnode = 0; r < sm.sp->nroom; r++) {
        if (mp->pic[r] < 0) mp->pic[r] = 0;   /* (looked for again: rooms entered meanwhile have theirs) */
        mp->nnode += on_map(r);
    }
    mp->seg = -1; mp->held = 0;
    area();
    h = room_index(map_room(sm.here));
    if (!on_map(h)) h = room_index(sm.sp->nseg ? sm.sp->seg[0].from : 0);
    mp->sel = on_map(h) ? h : -1;
    focus(mp->sel, 0.85f);
    route();
    host_log("spoiler: door map %d x %d, %d rooms, chosen %d\n", mp->l.w, mp->l.h, mp->nnode, mp->sel);
}

/* a few pictures a frame from the save folder (gs_pic_load: a PNG decoded), each into its room's slot */
static void pics_load(void)
{
    char b[1100];
    for (int r = 0, k = 0; r < sm.sp->nroom && k < 6; r++) {
        unsigned short c = sm.sp->room[r].code;
        void* px;
        if (mp->pic[r] || !on_map(r)) continue;
        spoiler_pic_path(b, sizeof(b), spoiler_room_stage(c), spoiler_room_room(c));
        px = gs_pic_load(b);
        mp->pic[r] = px ? 1 : -1;
        if (px) gs_pic_put(r, px);
        k++;
    }
    for (int r = mp->npic = 0; r < sm.sp->nroom; r++) mp->npic += mp->pic[r] > 0;
}

static void zoom_at(float f, float px, float py)   /* by f about 2D point px, py (the world point there stays) */
{
    float z = zclamp(mp->z * f), wx = mp->cx + (px - (gx0() + gx1()) / 2) / mp->z, wy = mp->cy + (py - (GY0 + GY1) / 2) / mp->z;
    mp->cx = mp->tx = wx - (px - (gx0() + gx1()) / 2) / z;
    mp->cy = mp->ty = wy - (py - (GY0 + GY1) / 2) / z;
    mp->z = mp->tz = z;
}

static void pan(float dx, float dy) { mp->cx = mp->tx -= dx / mp->z; mp->cy = mp->ty -= dy / mp->z; }   /* by 2D px */

static void choose(int r)
{
    if (r == mp->sel || !on_map(r)) return;
    mp->sel = r;
    CallSystemSe(0, 2);
}

/* the node at 2D x, y (or the nearest within 10 px: small far out, a finger), -1 */
static int node_at(float x, float y)
{
    int best = -1;
    float bd = 100;
    for (int r = 0; r < sm.sp->nroom; r++) {
        float dx = 0, dy = 0, x0, y0;
        if (!on_map(r)) continue;
        x0 = scr_x(mp->l.x[r]); y0 = scr_y(mp->l.y[r]);
        if (x < x0) dx = x0 - x; else if (x > scr_x(mp->l.x[r] + SP_NODE_W)) dx = x - scr_x(mp->l.x[r] + SP_NODE_W);
        if (y < y0) dy = y0 - y; else if (y > scr_y(mp->l.y[r] + SP_NODE_H)) dy = y - scr_y(mp->l.y[r] + SP_NODE_H);
        if (dx * dx + dy * dy < bd) { bd = dx * dx + dy * dy; best = r; }
    }
    return best;
}

/* the chosen node's nearest neighbour that way (the d-pad), kept in view */
static void step(int dx, int dy)
{
    int best = -1, s = mp->sel;
    float bs = 1e30f;
    if (s < 0) return;
    for (int r = 0; r < sm.sp->nroom; r++) {
        float ex = (float)(mp->l.x[r] - mp->l.x[s]), ey = (float)(mp->l.y[r] - mp->l.y[s]), along = ex * dx + ey * dy, across = ex * dy - ey * dx;
        if (across < 0) across = -across;
        if (!on_map(r) || r == s || along <= 0 || across > 2 * along || !shown_grp(r)) continue;
        if (along + 2 * across < bs) { bs = along + 2 * across; best = r; }
    }
    if (best < 0) return;
    choose(best);
    if (scr_x(mp->l.x[best]) < gx0() || scr_x(mp->l.x[best] + SP_NODE_W) > gx1() || scr_y(mp->l.y[best]) < GY0 || scr_y(mp->l.y[best] + SP_NODE_H) > GY1)
        focus(best, 0);
}

/* Confirm on a room: the route there (from the player's room), again: none */
static void target(int r)
{
    if (!on_map(r)) return;
    sm.target = sm.target == sm.sp->room[r].code ? 0 : sm.sp->room[r].code;
    route();
    CallSystemSe(0, sm.target ? 1 : 0);
}

static void seg_step(int d)   /* L1 / R1: all, each group with rooms */
{
    int n = sm.sp->nseg + 1, g = mp->seg;
    do g = (g + 1 + d + n + 1) % (n + 1) - 1; while (g >= 0 && mp->l.box[g][0] > mp->l.box[g][2]);
    mp->seg = g;
    if (g < 0) { int b[4] = { 0, 0, mp->l.w, mp->l.h }; fit(b); }
    else {
        int r = room_index(g < sm.sp->nseg ? sm.sp->seg[g].from : 0);
        fit(mp->l.box[g]);
        if (mp->sel < 0 || grp_of(mp->sel) != g) mp->sel = on_map(r) && grp_of(r) == g ? r : -1;
        for (r = 0; r < sm.sp->nroom && mp->sel < 0; r++) if (on_map(r) && grp_of(r) == g) mp->sel = r;
    }
    CallSystemSe(0, 2);
}

/* the segment chooser in the tab row: its arrows at x - 14 and the right end */
static const char* seg_label(char* b, int n)
{
    if (mp->seg < 0) return "ALL SEGMENTS";
    if (mp->seg >= sm.sp->nseg) return "OTHER ROOMS";
    tr_snprintf(b, (size_t)n, tr("SEGMENT %d"), mp->seg + 1);
    return b;
}
static float seg_x(void) { char b[64]; return RX - 14 - pc_ui_text_w(seg_label(b, sizeof(b)), 0.5f); }

static int door_at(float x, float y);

static void map_input(unsigned int press, unsigned int rept, unsigned int ok, MouseTake* m)
{
    PAD_WRK* p = &Pad[CurrentPortId];
    int in_area, i;
    area();
    in_area = m->x >= gx0() && m->x < gx1() && m->y >= GY0 && m->y < GY1;
    /* the gamepad: the left stick moves the view, the right one and L2 / R2 zoom, the d-pad chooses */
    if (p->x1 * p->x1 + p->y1 * p->y1 > 40 * 40) pan(-p->x1 / 12.0f, -p->y1 / 12.0f);
    if ((pad_rstick[1] - 128) * (pad_rstick[1] - 128) > 40 * 40) zoom_at(1.0f - (pad_rstick[1] - 128) / 2400.0f, (gx0() + gx1()) / 2, (GY0 + GY1) / 2);
    if (p->on & (BTN_L2 | BTN_R2)) zoom_at(p->on & BTN_R2 ? 1.04f : 1 / 1.04f, (gx0() + gx1()) / 2, (GY0 + GY1) / 2);
    if (rept & BTN_UP) step(0, -1);
    else if (rept & BTN_DOWN) step(0, 1);
    else if (rept & BTN_LEFT) step(-1, 0);
    else if (rept & BTN_RIGHT) step(1, 0);
    else if (press & ok) target(mp->sel);
    else if (press & (BTN_L1 | BTN_R1)) seg_step(press & BTN_L1 ? -1 : 1);
    else if (press & BTN_TRI) set_view((sm.view + 1) % nviews());
    else if (press & BTN_SELECT) { i = room_index(map_room(sm.here)); if (on_map(i)) { mp->sel = i; focus(i, mp->z < 0.85f ? 0.85f : 0); CallSystemSe(0, 2); } }
    /* the mouse and touch: a drag moves the view, a click (a tap) chooses, on the chosen room routes; the wheel and a pinch zoom */
    if (m->wheel && in_area) zoom_at(m->wheel > 0 ? 1.2f : 1 / 1.2f, m->x, m->y);
    if (m->pinch) zoom_at(expf(m->pinch / 1024.0f), m->x, m->y);
    if (m->left && in_area) { mp->held = 1; mp->hx = mp->lx = m->x; mp->hy = mp->ly = m->y; }
    else if (m->left && (i = door_at(m->x, m->y)) >= 0) { i = room_index(sm.sp->door[i].to); choose(i); focus(i, 0); }
    else if (m->left && in(m->x, m->y, seg_x() - 26, TAB_Y - 4, RX + 6, TAB_Y + 18)) seg_step(m->x < seg_x() - 4 ? -1 : 1);
    if (mp->held && (g_menu_mouse.held & 1)) {
        if (mp->held == 1 && (m->x - mp->hx) * (m->x - mp->hx) + (m->y - mp->hy) * (m->y - mp->hy) > 36) mp->held = 2;
        if (mp->held == 2) pan(m->x - mp->lx, m->y - mp->ly);
        mp->lx = m->x; mp->ly = m->y;
    } else if (mp->held) {
        if (mp->held == 1 && (i = node_at(mp->hx, mp->hy)) >= 0) { if (i == mp->sel) target(i); else choose(i); }
        mp->held = 0;
    }
}

/* ---- drawing */
static unsigned int dim(unsigned int c, int on) { return on ? c : (c & 0xFFFFFF) | ((c >> 24) / 4) << 24; }

/* clipped to the graph's area: a rectangle; a line w thick (Liang-Barsky) */
static void crect(float x0, float y0, float x1, float y1, unsigned int col)
{
    if (x0 < gx0()) x0 = gx0();
    if (x1 > gx1()) x1 = gx1();
    if (y0 < GY0) y0 = GY0;
    if (y1 > GY1) y1 = GY1;
    if (x0 < x1 && y0 < y1) pc_ui_rect(x0, y0, x1, y1, col, Z_UI);
}
static void cline(float x0, float y0, float x1, float y1, float w, unsigned int col)
{
    float t0 = 0, t1 = 1, dx = x1 - x0, dy = y1 - y0, pp[4] = { -dx, dx, -dy, dy }, q[4] = { x0 - gx0(), gx1() - x0, y0 - GY0, GY1 - y0 };
    for (int i = 0; i < 4; i++) {
        float t;
        if (pp[i] == 0) { if (q[i] < 0) return; continue; }
        t = q[i] / pp[i];
        if (pp[i] < 0) { if (t > t1) return; if (t > t0) t0 = t; }
        else { if (t < t0) return; if (t < t1) t1 = t; }
    }
    if ((t1 - t0) * (t1 - t0) * (dx * dx + dy * dy) > 0.25f) pc_ui_bar(x0 + t0 * dx, y0 + t0 * dy, x0 + t1 * dx, y0 + t1 * dy, w, col, Z_UI);
}
static int inside(float x0, float y0, float x1, float y1) { return x0 >= gx0() && x1 <= gx1() && y0 >= GY0 && y1 <= GY1; }

/* where the line from node a's picture's centre to node b's leaves b's picture (a little out), 2D */
static void edge_end(int a, int b, float* x, float* y)
{
    float ax = mp->l.x[a] + SP_NODE_W / 2.0f, ay = mp->l.y[a] + PIC_H / 2.0f, bx = mp->l.x[b] + SP_NODE_W / 2.0f, by = mp->l.y[b] + PIC_H / 2.0f;
    float dx = ax - bx, dy = ay - by, tx = dx ? (SP_NODE_W / 2.0f + 6) / (dx < 0 ? -dx : dx) : 1e9f, ty = dy ? (PIC_H / 2.0f + 6) / (dy < 0 ? -dy : dy) : 1e9f, t = tx < ty ? tx : ty;
    if (t > 1) t = 1;
    *x = scr_x(bx + dx * t); *y = scr_y(by + dy * t);
}

static int on_route(int a, int b)   /* rooms a and b next to each other on the route */
{
    for (int k = 0; k < sm.npath; k++) {
        const SpDoor* d = &sm.sp->door[sm.path[k]];
        int f = room_index(d->from), t = room_index(d->to);
        if ((f == a && t == b) || (f == b && t == a)) return 1;
    }
    return 0;
}
static int route_room(int r)
{
    for (int k = 0; k < sm.npath; k++) if (room_index(sm.sp->door[sm.path[k]].to) == r) return 1;
    return 0;
}

static void draw_edges(void)
{
    const Spoiler* sp = sm.sp;
    for (int d = 0; d < sp->ndoor; d++) {
        const SpDoor* e = &sp->door[d];
        int a = room_index(e->from), b = room_index(e->to), back = 0, rt, cross, on, k;
        float x0, y0, x1, y1, w;
        unsigned int col;
        if ((e->flags & SPD_SELF) || !on_map(a) || !on_map(b)) continue;
        for (k = 0; k < sp->ndoor && !back; k++)   /* a pair of rooms: one line (the first door's), an arrow when one-way */
            if (sp->door[k].from == e->to && sp->door[k].to == e->from) back = k < d ? 2 : 1;
        if (back == 2) continue;
        rt = on_route(a, b); cross = grp_of(a) != grp_of(b); on = shown_grp(a) || shown_grp(b);
        col = dim(rt ? 0xFFFFE040 : cross ? 0xFFFF9040 : 0xC0B8C8D8, on);
        w = (rt ? 4.0f : cross ? 2.5f : 1.6f) * (mp->z < 0.5f ? 0.7f : 1.0f);
        edge_end(b, a, &x0, &y0);
        edge_end(a, b, &x1, &y1);
        cline(x0, y0, x1, y1, w, col);
        if (!back || one_way(e)) {   /* the arrow head at b */
            float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy), s = 7 + 9 * (mp->z > 1 ? 1 : mp->z);
            if (l < 1 || !inside(x1 - s, y1 - s, x1 + s, y1 + s)) continue;
            tri(x1, y1, dx / l, dy / l, s, col);
        }
        if (e->nneed && mp->z >= 0.6f && on) {   /* its keys at the middle (the side that asks for them) */
            float sc = 0.3f * mp->z > 0.5f ? 0.5f : 0.3f * mp->z, kx = (x0 + x1) / 2, ky = (y0 + y1) / 2 - 12 * sc;
            kx -= e->nneed * 34 * sc;
            if (!inside(kx, ky, kx + e->nneed * 68 * sc, ky + 48 * sc)) continue;
            for (k = 0; k < e->nneed; k++) {
                pc_ui_rect(kx + 2 * sc, ky, kx + 66 * sc, ky + 48 * sc, 0xC0101418, Z_UI);
                if (e->need[k] > 0 && e->need[k] < CHEAT_ITEMS) pc_item_icon((unsigned int)e->need[k] << 16, kx, ky, sc * 2, 0xFFFFFFFF, 1.0f);
                kx += (e->need[k] > 0 && e->need[k] < CHEAT_ITEMS && (itemdata[e->need[k]].type & 0x100) ? 136 : 68) * sc;
            }
        }
    }
}

/* the on-screen pad (Android) has a control over 2D x0..x1, y0..y1: a picture there would cover it (they are drawn last) */
static int under_pad(float x0, float y0, float x1, float y1)
{
    TouchCtl c[TC_N];
    int m;
    if (!touch_available() || !touch_visible(&m)) return 0;
    touch_layout(c, 320.0f - 320.0f * pc_hor_scale(), 320.0f + 320.0f * pc_hor_scale());
    for (int i = 0; i < TC_LOOK; i++) {
        float hw = c[i].h ? c[i].w / 2 : c[i].w, hh = c[i].h ? c[i].h / 2 : c[i].w;
        if (touch_live(i) && x1 > c[i].x - hw && x0 < c[i].x + hw && y1 > c[i].y - hh && y0 < c[i].y + hh) return 1;
    }
    return 0;
}

static void draw_node(int r)
{
    const Spoiler* sp = sm.sp;
    float x0 = scr_x(mp->l.x[r]), y0 = scr_y(mp->l.y[r]), x1 = scr_x(mp->l.x[r] + SP_NODE_W), y1 = scr_y(mp->l.y[r] + PIC_H), b, wsc;
    int on = shown_grp(r), here = sp->room[r].code == map_room(sm.here), self = 0, k;
    unsigned int fc = here ? 0xFF50F050 : sp->room[r].code == sm.target ? 0xFFFF60D0 : route_room(r) ? 0xFFFFE040 : seg_cols[grp_of(r)];
    char nb[96];
    if (x1 < gx0() || x0 > gx1() || y0 > GY1 || scr_y(mp->l.y[r] + SP_NODE_H) < GY0) return;
    b = r == mp->sel || here || fc != seg_cols[grp_of(r)] ? 3.0f : 1.5f;
    if (here && mp->z < 0.5f) crect(x0 - 9, y0 - 9, x1 + 9, y1 + 9, 0x9050F050);   /* (far out: a halo) */
    if (r == mp->sel) crect(x0 - b - 3, y0 - b - 3, x1 + b + 3, y1 + b + 3, 0xFFFFFFFF);
    crect(x0 - b, y0 - b, x1 + b, y1 + b, dim(fc, on));
    if (mp->pic[r] > 0 && x1 - x0 >= 12 && !under_pad(x0, y0, x1, y1)) {   /* the picture, clipped through its texture coordinates */
        float cx0 = x0 < gx0() ? gx0() : x0, cy0 = y0 < GY0 ? GY0 : y0, cx1 = x1 > gx1() ? gx1() : x1, cy1 = y1 > GY1 ? GY1 : y1;
        PicDraw q = { r, { cx0, cy0, cx1, cy1 }, { (cx0 - x0) / (x1 - x0), (cy0 - y0) / (y1 - y0), (cx1 - x0) / (x1 - x0), (cy1 - y0) / (y1 - y0) },
                      on ? 0xFFFFFF : 0x505050 };
        if (cx0 < cx1 && cy0 < cy1) stream_pic(&q, sizeof(q));
    } else {
        crect(x0, y0, x1, y1, on ? 0xFF1C2028 : 0xFF0C0E12);
    }
    for (k = 0; k < sp->ndoor; k++) self += sp->door[k].from == sp->room[r].code && (sp->door[k].flags & SPD_SELF);
    if (self && mp->z >= 0.12f) {   /* doors that lead back into the room: a mark at its top right */
        float s = 8 * (mp->z > 1 ? 1 : mp->z) + 4, mx = x1 + b + 2;   /* (right of the picture: nothing is drawn over it) */
        if (inside(mx, y0, mx + s, y0 + s)) {
            pc_ui_rect(mx, y0, mx + s, y0 + s, dim(0xFFFF9040, on), Z_UI);
            pc_ui_rect(mx + s * 0.3f, y0 + s * 0.3f, mx + s * 0.7f, y0 + s * 0.7f, 0xFF101010, Z_UI);
        }
    }
    wsc = 0.4f * mp->z;   /* the name under the picture, at the zoom's size (none when too small to read) */
    if (wsc >= 0.25f) {
        float ty = y1 + b + 2, sc = wsc > 0.6f ? 0.6f : wsc;
        if (inside(x0, ty, x1, ty + 2 * 26 * sc))
            pc_ui_text_wrap(x0, ty, x1 - x0, room_name(sp->room[r].code, 0, nb, sizeof(nb)), sc, dim(here ? 0xFF80FF80 : r == mp->sel ? 0xFFFFE080 : 0xFFE0E0E0, on), 2);
    }
}

static void draw_groups(void)   /* each group's area and heading ("SEGMENT 2"), the one shown brighter */
{
    char b[64];
    for (int g = 0; g <= sm.sp->nseg; g++) {
        const int* bx = mp->l.box[g];
        float x0 = scr_x(bx[0] - 40), y0 = scr_y(bx[1] - 40), sc = 0.5f * mp->z / 0.3f;
        int on = mp->seg < 0 || mp->seg == g;
        if (bx[0] > bx[2]) continue;
        crect(x0, y0, scr_x(bx[2] + 40), scr_y(bx[3] + 40), on ? 0x30404858 : 0x18303038);
        if (g < sm.sp->nseg) tr_snprintf(b, sizeof(b), tr("SEGMENT %d"), g + 1);
        else snprintf(b, sizeof(b), "%s", tr("OTHER ROOMS"));
        sc = sc < 0.45f ? 0.45f : sc > 0.8f ? 0.8f : sc;
        if (inside(x0, y0 - 24 * sc - 4, x0 + pc_ui_text_w(b, sc), y0 - 2)) pc_ui_text(x0, y0 - 24 * sc - 4, b, sc, dim(seg_cols[g], on));
    }
}

/* the chosen room's doors in the panel: n of them in columns from y, ROWS rows each */
#define DROWS 4
static float door_col_w(int n) { return (RX - LX + 6) / (float)(n > 2 * DROWS ? 3 : n > DROWS ? 2 : 1); }
static int door_at(float x, float y)   /* the door row of the panel at x, y, -1 */
{
    int k = 0, n = 0, i, d;
    float cw;
    if (!mp || mp->sel < 0 || y < PANEL_Y + 26 || x < LX - 6) return -1;
    for (d = 0; d < sm.sp->ndoor; d++) n += sm.sp->door[d].from == sm.sp->room[mp->sel].code;
    cw = door_col_w(n);
    i = (int)((x - LX + 6) / cw) * DROWS + (int)((y - PANEL_Y - 26) / 20);
    if ((int)((y - PANEL_Y - 26) / 20) >= DROWS) return -1;
    for (d = 0; d < sm.sp->ndoor; d++)
        if (sm.sp->door[d].from == sm.sp->room[mp->sel].code && k++ == i) return sm.sp->door[d].flags & SPD_SELF ? -1 : d;
    return -1;
}

static void map_draw(void)
{
    const Spoiler* sp = sm.sp;
    char b[TR_TEXT_MAX], nb[96];
    float k;
    int r, n = 0, i;
    if (!mp) return;
    pics_load();
    k = 0.3f;   /* the view eases to its target */
    mp->cx += (mp->tx - mp->cx) * k; mp->cy += (mp->ty - mp->cy) * k; mp->z += (mp->tz - mp->z) * k;
    pc_ui_rect(gx0() - 6, GY0 - 22, gx1() + 6, PANEL_Y, 0xF0040508, Z_UI);   /* (the frozen world kept out of the graph) */
    draw_groups();
    draw_edges();
    for (r = 0; r < sp->nroom; r++) if (on_map(r) && r != mp->sel) draw_node(r);
    if (on_map(mp->sel)) draw_node(mp->sel);   /* (on top) */
    /* the strip over the graph: the route, the pictures */
    if (sm.target) {
        const char* t = sm.npath < 0 ? "ROUTE: no way through the doors in the log" : sm.npath == 0 ? "ROUTE: you are there" : sm.npath == 1 ? "ROUTE: 1 door" : "ROUTE: %d doors";
        tr_snprintf(b, sizeof(b), tr(t), sm.npath);
        k = pc_ui_text_w(b, 0.42f);
        pc_ui_text(LX, GY0 - 19, b, 0.42f, sm.npath < 0 ? 0xFFF0C060 : 0xFFFFE040);
        text_fit(LX + k + 10, GY0 - 19, room_name(sm.target, 0, nb, sizeof(nb)), 0.42f, RX - LX - k - 150, 0xFFFF80E0);
    } else text_fit(LX, GY0 - 19, "Confirm on a room: the shortest way there from your room", 0.42f, RX - LX - 150, 0xFFA0A0A0);
    tr_snprintf(b, sizeof(b), tr("Pictures: %d of %d rooms"), mp->npic, mp->nnode);
    text_fit(RX - 140, GY0 - 18, b, 0.4f, 146, 0xFF909090);
    /* the panel: the chosen room, its doors */
    pc_ui_rect(gx0() - 6, PANEL_Y, gx1() + 6, HELP_Y - 8, 0xF0080A10, Z_UI);
    pc_ui_rect(gx0() - 6, PANEL_Y, gx1() + 6, PANEL_Y + 1, 0x80FFFFFF, Z_UI);
    if (mp->sel < 0) return;
    room_line(&sp->room[mp->sel], sp->room[mp->sel].code == map_room(sm.here), 0, LX + 2, PANEL_Y + 1);
    for (i = 0; i < sp->ndoor; i++) n += sp->door[i].from == sp->room[mp->sel].code;
    if (!n) text_fit(LX + 8, PANEL_Y + 30, "No door of this room is in the spoiler log.", 0.45f, RX - LX, 0xFFA0A0A0);
    for (i = 0, r = 0; i < sp->ndoor; i++)
        if (sp->door[i].from == sp->room[mp->sel].code && r < 3 * DROWS) {
            float cw = door_col_w(n);
            door_line(&sp->door[i], LX - 6 + (r / DROWS) * cw, LX - 6 + (r / DROWS + 1) * cw - 8, PANEL_Y + 24 + (r % DROWS) * 20);
            r++;
        }
}

static void draw(void)
{
    char b[160];
    int i;
    njColorBlendingMode(0, 8);
    njColorBlendingMode(1, 6);
    if (pc_overlay_begin(PC_OVL_FADE)) {   /* the whole view, also in widescreen */
        NJS_POLYGON_VTX v[4] = { { 0, 0, Z_DIM, 0xD8000008 }, { 0, 480, Z_DIM, 0xD8000008 }, { 640, 0, Z_DIM, 0xD8000008 }, { 640, 480, Z_DIM, 0xD8000008 } };
        njDrawPolygon(v, 4, 1);
        pc_overlay_end();
    }
    pc_ui_text(LX, 12, "SPOILER LOG", 0.8f, 0xFFFFFFFF);
    if (sm.sp) {
        snprintf(b, sizeof(b), "%s   BioRand %.20s   %s %s", biorand_seed_text(), sm.sp->version, sm.sp->player, sm.sp->scenario);
        text_fit(RX - pc_ui_text_w(b, 0.42f) < 260 ? 260 : RX - pc_ui_text_w(b, 0.42f), 20, b, 0.42f, RX - 260, 0xFF909090);
    }
    for (int t = 0; t < nviews(); t++) {
        const char* s = t == 0 ? "BY AREA" : t == V_MAP ? "DOOR MAP" : sm.sp && !spoiler_has_doors(sm.sp) ? "BY PART" : "BY SEGMENT";
        unsigned int col = sm.view == t ? 0xFFFFFFFF : 0xFF808080;
        float w = pc_ui_text_w(s, 0.55f), max = tab_w() - 14;
        text_fit(tab_x(t), TAB_Y, s, 0.55f, max, col);
        if (sm.view == t) pc_ui_rect(tab_x(t), TAB_Y + 18, tab_x(t) + (w < max ? w : max), TAB_Y + 20, 0xFFFFE080, Z_UI);
    }
    if (sm.view != V_MAP) {   /* the key items toggle: a box, filled when on */
        float x = keys_x();
        pc_ui_rect(x, TAB_Y + 3, x + 12, TAB_Y + 15, sm.keys ? 0xFFFFE060 : 0xFF404850, Z_UI);
        pc_ui_text(x + 18, TAB_Y + 1, "KEY ITEMS ONLY", 0.5f, sm.keys ? 0xFFFFE060 : 0xFFA0A0A0);
    } else if (mp && sm.state == SPOILER_OK) {   /* the segment shown: arrows either side (L1 / R1) */
        float x = seg_x();
        unsigned int col = mp->seg < 0 ? 0xFFFFFFFF : seg_cols[mp->seg];
        tri(x - 22, TAB_Y + 9, -1, 0, 8, 0xFFFFE080);
        pc_ui_text(x, TAB_Y + 1, seg_label(b, sizeof(b)), 0.5f, col);
        tri(RX + 8, TAB_Y + 9, 1, 0, 8, 0xFFFFE080);
    }
    pc_ui_rect(LX - 6, LIST_Y - 6, RX + 14, LIST_Y - 5, 0x80FFFFFF, Z_UI);
    if (sm.view == V_MAP && sm.state == SPOILER_OK) map_draw();
    else {   /* the list; scrolled into a group, its heading stays pinned at the top */
        int h = sm.top, slot = 0;
        while (h >= 0 && !head(rows[h].kind)) h--;
        if (h >= 0 && h != sm.top && sm.n) { draw_row(h, LIST_Y); slot = 1; }
        for (i = sm.top; i < sm.n && slot < VIS; i++, slot++) {
            draw_row(i, LIST_Y + slot * RH);
        }
    }
    if (sm.n > VIS && sm.view != V_MAP) {   /* the scroll bar: the page's share of the list, where it is */
        float y0 = LIST_Y, h = VIS * RH - 2, th = h * VIS / sm.n, ty;
        if (th < 12) th = 12;
        ty = y0 + (h - th) * sm.top / max_top();
        pc_ui_rect(RX + 8, y0, RX + 13, y0 + h, 0x40FFFFFF, Z_UI);
        pc_ui_rect(RX + 8, ty, RX + 13, ty + th, 0xC0FFFFFF, Z_UI);
    }
    pc_ui_rect(LX - 6, HELP_Y - 8, RX + 14, HELP_Y - 7, 0x80FFFFFF, Z_UI);
    text_fit(LX, HELP_Y, sm.view != V_MAP ? "Up/Down: scroll  L1/R1: groups  Triangle: view  Square: key items  Select: this room" :
             "Stick: move  L2/R2: zoom  D-pad: choose  Confirm: route  L1/R1: segment  Select: you  Triangle: view", 0.4f, close_x() - LX - 16, 0xFFA0A0A0);
    pc_ui_text(close_x(), HELP_Y - 2, "CLOSE", 0.5f, 0xFFFFFFFF);
}

int pc_spoiler_frame(void)
{
    if (!sm.open) return sm.closing;
    sys->stv_tm = sm.stv;   /* (sync.c counts it in the vertical blank) */
    input();
    if (sm.open) { draw(); sm.frames++; }
    return 1;
}
