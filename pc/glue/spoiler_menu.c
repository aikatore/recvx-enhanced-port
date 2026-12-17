/* The BioRand spoiler log screen (--dev, F8; docs/BIORAND_INGAME.md "Spoiler log"): the pack's log_pl0.txt
 * (biorand_spoiler, pc/src/host/spoiler.c) as a list in the game's style - each room by area with its item spots,
 * the original item's icon and name, then what BioRand put there; or by the door randomizer's segments (their rooms,
 * the keys their locked doors need), or without doors by the parts BioRand placed the key items in. Key items only on
 * a toggle; the room the player is in is marked and shown first. With doors a third view, DOOR MAP: a room (the
 * player's at first) with each of its doors and where it leads, a door chosen steps into that room (L1 back), and a
 * route: the fewest doors from the room shown to a room chosen from the list (spoiler_route, breadth first).
 *
 * It is a pause: F8 asks bhSysCallEvent for the game's own pause (system.c, as its PAUSE: ss_flg 0x80000000, every
 * control stopped by sp_flg 0, the world drawn as it stands, the music playing on), this screen is drawn in PAUSE's
 * place (bhSysCallScreenSaver mode 10) and the pause ends when it closes (bhSysCallEvent restores the pad and the
 * controls). The play time stands still too. Not in co-op (the partner's game runs on).
 *
 * Nothing is read per open: the log is read once per pack (biorand.c), the item icons are the trade screen's
 * textures (trade_glue.c pc_item_icons: loaded while a user wants them, released after; user ICON_USER), the rows are
 * one heap array (made at the first open, kept) rebuilt in place. Game thread, except spoiler_key (main thread: F8, Escape). */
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

enum { R_AREA, R_ROOM, R_ITEM, R_SEG, R_NEED, R_PART, R_OTHER, R_INVHEAD, R_INV, R_TEXT,
       R_MROOM, R_MTARGET, R_MHEAD, R_MDOOR, R_MSTEP, R_MPICK };   /* the door map's: R_MHEAD idx M_* below */
enum { M_DOORS, M_ROUTE, M_PICK_ROOM, M_PICK_TARGET };
#define V_MAP 2                         /* the door map's view */
#define MAX_PATH 64
#define HIST 16
typedef struct { unsigned char kind; unsigned char sub; short idx; } Row;   /* sub: R_NEED / R_INV the first icon */
#define MAX_ROWS (SP_ITEMS * 2 + SP_ROOMS + 3 * SP_SEGS + 32)   /* (the map's fewer: rooms + areas, doors + path) */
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
    /* the door map: the room shown, the route's target (0 none, kept while the pack is), the rooms stepped from (L1),
       the chosen row, 0 the room's doors or choosing M_PICK_ROOM / M_PICK_TARGET, the route */
    unsigned short cur, target, hist[HIST];
    int nhist, sel, pick, npath;
    short path[MAX_PATH];
} sm;
static int keys_req, req_age;           /* spoiler_key's, the frames an F8 waited for a pause */
static void set_view(int v);
static void toggle_keys(void);
static void build_map(void);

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
    if (sm.view == V_MAP) { build_map(); return; }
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

static void build_map(void)
{
    const Spoiler* sp = sm.sp;
    int r, d, k, stage = -99;
    if (sm.pick) {   /* every room with doors, by area */
        add(R_MHEAD, sm.pick, 0);
        for (r = 0; r < sp->nroom; r++) {
            if (!ndoors(sp->room[r].code)) continue;
            if (spoiler_room_stage(sp->room[r].code) != stage) add(R_AREA, stage = spoiler_room_stage(sp->room[r].code), 0);
            add(R_MPICK, r, 0);
        }
        return;
    }
    add(R_MROOM, 0, 0);
    add(R_MTARGET, 0, 0);
    add(R_MHEAD, M_DOORS, 0);
    for (d = 0; d < sp->ndoor; d++)
        if (sp->door[d].from == sm.cur) add(R_MDOOR, d, 0);
    if (!ndoors(sm.cur)) add(R_TEXT, 102, 0);
    if (!sm.target) return;
    sm.npath = spoiler_route(sp, sm.cur, sm.target, sm.path, MAX_PATH);
    add(R_MHEAD, M_ROUTE, 0);
    for (k = 0; k < sm.npath; k++) add(R_MSTEP, sm.path[k], k + 1);
}

static int selectable(int i) { return i >= 0 && i < sm.n && rows[i].kind >= R_MROOM && rows[i].kind != R_MHEAD; }

static int max_top(void) { return sm.n > VIS - 1 ? sm.n - (VIS - 1) : 0; }   /* (VIS - 1: a pinned heading takes a row) */
static void scroll_to(int t) { sm.top = t < 0 ? 0 : t > max_top() ? max_top() : t; }
static int head(int k) { return k == R_AREA || k == R_SEG || k == R_PART || k == R_OTHER || k == R_INVHEAD || k == R_MHEAD; }
static int nviews(void) { return sm.state == SPOILER_OK && spoiler_has_doors(sm.sp) ? 3 : 2; }

/* the map's chosen row in view: below the pinned heading, above the list's end */
static void show_sel(void)
{
    if (sm.sel - 1 < sm.top) scroll_to(sm.sel - 1);
    else if (sm.sel > sm.top + VIS - 2) scroll_to(sm.sel - (VIS - 2));
}

/* the map rebuilt, the chosen row the first of kind (with idx, -1 any) or else the first that can be chosen */
static void map_rebuild(int kind, int idx)
{
    int i;
    build();
    sm.sel = -1;
    for (i = 0; i < sm.n && sm.sel < 0; i++)
        if (rows[i].kind == kind && (idx < 0 || rows[i].idx == idx)) sm.sel = i;
    for (i = 0; i < sm.n && sm.sel < 0; i++)
        if (rows[i].kind == R_MDOOR) sm.sel = i;
    for (i = 0; i < sm.n && sm.sel < 0; i++)
        if (selectable(i)) sm.sel = i;
    sm.top = 0;
    if (sm.sel >= 0) show_sel();
}

static int room_index(unsigned short code) { const SpRoom* r = spoiler_room(sm.sp, code); return r ? (int)(r - sm.sp->room) : -1; }

/* the map steps into room code (the room before onto the back list); the row chosen there: the first of kind (a
   route's step: its next one, so Confirm follows the route), else the first door */
static void map_go(unsigned short code, int kind)
{
    if (!code || code == sm.cur) return;
    if (sm.nhist == HIST) memmove(sm.hist, sm.hist + 1, sizeof(sm.hist[0]) * --sm.nhist);
    sm.hist[sm.nhist++] = sm.cur;
    sm.cur = code;
    sm.pick = 0;
    map_rebuild(kind, -1);
    CallSystemSe(0, 2);
}

static void map_pick(int p)   /* p: M_PICK_*, 0 back to the room */
{
    sm.pick = p;
    if (p) map_rebuild(R_MPICK, room_index(p == M_PICK_TARGET && sm.target ? sm.target : sm.cur));
    else map_rebuild(R_MROOM, -1);
    CallSystemSe(0, p ? 2 : 0);
}

static void map_confirm(int i)
{
    const Row* r;
    if (!selectable(i)) return;
    r = &rows[i];
    if (r->kind == R_MROOM) map_pick(M_PICK_ROOM);
    else if (r->kind == R_MTARGET) map_pick(M_PICK_TARGET);
    else if (r->kind == R_MDOOR || r->kind == R_MSTEP) map_go(sm.sp->door[r->idx].to, r->kind);
    else if (sm.pick == M_PICK_ROOM) map_go(sm.sp->room[r->idx].code, R_MDOOR);
    else { sm.target = sm.sp->room[r->idx].code; sm.pick = 0; map_rebuild(R_MSTEP, -1); CallSystemSe(0, 1); }
}

static void map_back(void)
{
    if (!sm.nhist) return;
    sm.cur = sm.hist[--sm.nhist];
    map_rebuild(R_MDOOR, -1);
    CallSystemSe(0, 0);
}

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
    if (sm.view == V_MAP && sm.state == SPOILER_OK) { map_rebuild(R_MDOOR, -1); return; }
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
    sm.pick = sm.nhist = 0;
    if (nviews() == 3 && !(sm.cur = map_room(sm.here))) sm.cur = map_room(sm.sp->nseg ? sm.sp->seg[0].from : 0x1000);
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

static void set_view(int v) { if (v != sm.view) { sm.view = v; sm.top = 0; sm.pick = 0; rebuild(sm.view == 0); CallSystemSe(0, 2); } }
static void toggle_keys(void) { sm.keys = !sm.keys; sm.top = 0; rebuild(sm.view == 0); CallSystemSe(0, 2); }

static void input(void)
{
    unsigned int press = Pad[CurrentPortId].press, rept = Pad[CurrentPortId].Rept;
    unsigned int cancel = sys->keytype < 3 ? AdvGetCancelButton() : 0x40, ok = sys->keytype < 3 ? AdvGetOkButton() : 0x20;
    MouseTake* m = &sm.mt;
    int k = __atomic_exchange_n(&keys_req, 0, __ATOMIC_ACQ_REL), map = sm.view == V_MAP && sm.state == SPOILER_OK, i;
    g_menu_mouse.active = 1;   /* the cursor shows (pc_in_play is off in a pause) */
    g_lobby_io.list_on = 1;    /* Page Up / Down, Home, End (lobby_io.c) */
    menu_mouse_take(m);
    if (map && sm.pick && !(k & K_F8) && (k || m->right || (press & cancel))) { map_pick(0); return; }   /* choosing a room: back */
    if (k || m->right || (press & (cancel | BTN_START))) { close_screen(); return; }
    while (g_lobby_io.tail != __atomic_load_n(&g_lobby_io.head, __ATOMIC_ACQUIRE)) {
        int key = g_lobby_io.keys[g_lobby_io.tail & 63];
        lobby_key_done();
        if (key == LK_PGUP) scroll_to(sm.top - VIS);
        else if (key == LK_PGDN) scroll_to(sm.top + VIS);
        else if (key == LK_HOME) scroll_to(0);
        else if (key == LK_END) scroll_to(max_top());
    }
    if (m->wheel) scroll_to(sm.top - 3 * m->wheel);
    i = m->y >= LIST_Y && m->x >= LX - 6 && m->x < RX ? row_at((int)((m->y - LIST_Y) / RH)) : -1;
    if (map && m->moved && selectable(i)) sm.sel = i;   /* the map: the row under the pointer is chosen */
    if (m->left) {
        int t;
        for (t = 0; t < nviews() && !in(m->x, m->y, tab_x(t) - 6, TAB_Y - 4, tab_x(t) + tab_w() - 10, TAB_Y + 18); t++) {}
        if (t < nviews()) set_view(t);
        else if (map && selectable(i)) map_confirm(i);
        else if (!map && in(m->x, m->y, keys_x() - 4, TAB_Y - 4, RX + 6, TAB_Y + 18)) toggle_keys();
        else if (in(m->x, m->y, close_x() - 6, HELP_Y - 4, RX + 10, HELP_Y + 18)) close_screen();
        else if (sm.n > VIS && in(m->x, m->y, RX + 6, LIST_Y, RX + 20, LIST_Y + VIS * RH))   /* the scroll bar: there */
            scroll_to((int)((m->y - LIST_Y) / (VIS * RH) * sm.n) - VIS / 2);
    }
    if (map) {
        int d = rept & BTN_UP ? -1 : rept & BTN_DOWN ? 1 : rept & (BTN_LEFT | BTN_L2) ? -(VIS - 2) : rept & (BTN_RIGHT | BTN_R2) ? VIS - 2 : 0;
        if (d) {   /* the next row that can be chosen that way (a page: about a page on) */
            int j = sm.sel + d;
            if (j < 0) j = 0;
            if (j >= sm.n) j = sm.n - 1;
            while (j >= 0 && j < sm.n && !selectable(j)) j += d > 0 ? 1 : -1;
            if (!selectable(j)) for (j = sm.sel + (d > 0 ? 1 : -1); j >= 0 && j < sm.n && !selectable(j); j += d > 0 ? 1 : -1) {}
            if (selectable(j) && j != sm.sel) { sm.sel = j; show_sel(); CallSystemSe(0, 2); }
            else if (d < 0) scroll_to(0);   /* (the headings above the first) */
        } else if (press & ok) map_confirm(sm.sel);
        else if (press & (BTN_L1 | BTN_R1) && sm.pick) {   /* the room list: the previous / next area, its first room chosen */
            group(press & BTN_L1 ? -1 : 1);
            for (sm.sel = sm.top; sm.sel < sm.n - 1 && !selectable(sm.sel); sm.sel++) {}
        } else if (press & BTN_L1) map_back();
        else if (press & BTN_R1) map_pick(M_PICK_TARGET);   /* (Square is OK or cancel in a key type) */
        else if (press & BTN_TRI) set_view((sm.view + 1) % nviews());
        else if (press & BTN_SELECT) {
            unsigned short h = map_room(sm.here);
            if (!sm.pick) map_go(h, R_MDOOR);
            else if (h) { map_rebuild(R_MPICK, room_index(h)); CallSystemSe(0, 2); }
        }
        return;
    }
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

static float icon_w(int id) { return id > 0 && id < CHEAT_ITEMS && (itemdata[id].type & 0x100) ? 68.0f : 34.0f; }

/* a door of the map (step: its number on the route, 0 the room's list): "Door 3", an arrow, the room it leads to (green
   the player's, yellow the route's target), a note when the way back is not the same, the keys it asks for */
static void door_line(const SpDoor* d, int step, float y)
{
    char b[TR_TEXT_MAX], nb[96];
    const char* note = d->flags & SPD_SELF ? "(leads back into this room)" : d->flags & SPD_OTHER_SIDE ? "(opens from the other side)" :
                       one_way(d) ? "(one-way)" : NULL;
    unsigned int col = d->to == map_room(sm.here) ? 0xFF80FF80 : d->to == sm.target ? 0xFFFFE060 : 0xFFFFFFFF;
    float x = LX + 8, kw = 0, nx, avail, nw, ow = 0;
    int k;
    if (step) { snprintf(b, sizeof(b), "%d.", step); pc_ui_text(LX + 2, y + 7, b, 0.45f, 0xFF8090A0); x = LX + 30; }
    if (d->door == 255) snprintf(b, sizeof(b), "%s", "Passage");
    else tr_snprintf(b, sizeof(b), tr("Door %d"), d->door);
    text_fit(x, y + 7, b, 0.42f, 66, 0xFFA0A0A0);
    pc_ui_rect(x + 72, y + 11.5f, x + 82, y + 13.5f, col, Z_UI);
    pc_ui_arrow(x + 86, y + 12.5f, 1, col);
    for (k = 0; k < d->nneed; k++) kw += icon_w(d->need[k]);
    nx = x + 98;
    avail = RX - nx - kw - 6;
    if (note) { ow = pc_ui_text_w(note, 0.4f); if (ow > avail * 0.45f) ow = avail * 0.45f; }
    room_name(d->to, 0, nb, sizeof(nb));
    nw = pc_ui_text_w(nb, 0.5f);
    if (nw > avail - ow - 8) nw = avail - ow - 8;
    text_fit(nx, y + 5, nb, 0.5f, nw, col);
    if (note) text_fit(nx + nw + 8, y + 8, note, 0.4f, ow, 0xFFE0A060);
    for (x = RX - kw, k = 0; k < d->nneed; k++) x += icon(d->need[k], x, y);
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
    case R_MPICK: room_line(&sp->room[r->idx], sp->room[r->idx].code == map_room(sm.here), 1, LX + 6, y); break;
    case R_MROOM: case R_MTARGET: {   /* "ROOM" the room shown, "ROUTE TO" the target */
        const SpRoom* rm = spoiler_room(sp, r->kind == R_MROOM ? sm.cur : sm.target);
        pc_ui_rect(LX - 6, y + 1, RX, y + RH - 2, 0x40304868, Z_UI);
        text_fit(LX, y + 7, r->kind == R_MROOM ? "ROOM" : "ROUTE TO", 0.42f, 76, 0xFF90D0FF);
        if (rm) room_line(rm, rm->code == map_room(sm.here), 0, LX + 82, y);
        else text_fit(LX + 82, y + 5, "Choose a room (R1)", 0.5f, RX - LX - 90, 0xFF909090);
        break;
    }
    case R_MHEAD: {
        pc_ui_rect(LX - 6, y + 1, RX, y + RH - 2, 0x70304868, Z_UI);
        if (r->idx == M_ROUTE && sm.npath > 1) tr_snprintf(b, sizeof(b), tr("ROUTE: %d doors"), sm.npath);
        else snprintf(b, sizeof(b), "%s", r->idx == M_DOORS ? "DOORS" : r->idx == M_PICK_ROOM ? "CHOOSE THE ROOM TO SHOW" :
                      r->idx == M_PICK_TARGET ? "CHOOSE WHERE TO GO" : sm.npath == 1 ? "ROUTE: 1 door" : sm.npath == 0 ? "ROUTE: you are there" :
                      "ROUTE: no way through the doors in the log");
        text_fit(LX, y + 4, b, 0.55f, RX - LX - 8, r->idx == M_ROUTE && sm.npath < 0 ? 0xFFF0C060 : 0xFF90D0FF);
        break;
    }
    case R_MDOOR: case R_MSTEP: door_line(&sp->door[r->idx], r->kind == R_MSTEP ? r->sub : 0, y); break;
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
    }
    pc_ui_rect(LX - 6, LIST_Y - 6, RX + 14, LIST_Y - 5, 0x80FFFFFF, Z_UI);
    {   /* the list; scrolled into a group, its heading stays pinned at the top */
        int h = sm.top, slot = 0;
        while (h >= 0 && !head(rows[h].kind)) h--;
        if (h >= 0 && h != sm.top && sm.n) { draw_row(h, LIST_Y); slot = 1; }
        for (i = sm.top; i < sm.n && slot < VIS; i++, slot++) {
            if (sm.view == V_MAP && i == sm.sel) {   /* the map's chosen row */
                pc_ui_rect(LX - 6, LIST_Y + slot * RH + 1, RX, LIST_Y + slot * RH + RH - 2, 0x38FFE080, Z_UI);
                pc_ui_arrow(LX - 16, LIST_Y + slot * RH + 12.5f, 1, 0xFFFFE080);
            }
            draw_row(i, LIST_Y + slot * RH);
        }
    }
    if (sm.n > VIS) {   /* the scroll bar: the page's share of the list, where it is */
        float y0 = LIST_Y, h = VIS * RH - 2, th = h * VIS / sm.n, ty;
        if (th < 12) th = 12;
        ty = y0 + (h - th) * sm.top / max_top();
        pc_ui_rect(RX + 8, y0, RX + 13, y0 + h, 0x40FFFFFF, Z_UI);
        pc_ui_rect(RX + 8, ty, RX + 13, ty + th, 0xC0FFFFFF, Z_UI);
    }
    pc_ui_rect(LX - 6, HELP_Y - 8, RX + 14, HELP_Y - 7, 0x80FFFFFF, Z_UI);
    text_fit(LX, HELP_Y, sm.view != V_MAP ? "Up/Down: scroll  L1/R1: groups  Triangle: view  Square: key items  Select: this room" :
             sm.pick ? "Up/Down: choose  Confirm: pick  L1/R1: areas  Select: this room  Cancel: back" :
             "Up/Down: choose  Confirm: go there  L1: back  R1: route to  Select: this room  Triangle: view", 0.4f, close_x() - LX - 16, 0xFFA0A0A0);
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
