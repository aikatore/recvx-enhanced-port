/* The co-op hub's screens (docs/HUB.md 5.6, 5.8; the API in pc/src/host/hub.h): the HUB TERMINAL (CREATE GAME, PUBLIC
 * GAMES, INVITES, HALLS, PLAYERS, SETTINGS), the locker's CHARACTER MODEL, a ghost's menu (its player's page: INVITE,
 * MUTE, HIDE) and the prompts of proposals (ACCEPT / DECLINE / MUTE; the joining side's "Do you really want to join ...'s
 * lobby?"). They are pages of the PAUSE menu (pause_glue.c: the game's OPTION task in a game, drawn in level 0's place in
 * its look), so the gamepad, the keyboard, the mouse and the touch pad (a virtual gamepad plus taps as the mouse) drive
 * them as they drive PAUSE. The pause does not stop the hub: hub_frame (hub_glue.c) runs the network at every hand-off,
 * and our pose goes on "in a menu".
 *
 * What needs the title flow (GAME SETUP, BIORAND, a game started) leaves the hub through CREATE GAME (hub_leave_for HOST,
 * the title opens the host's lobby: lobby_glue.c). Answers and requests are the hub client's calls (hub_glue.c hub_ask_*,
 * hub_invite_player, hubc_enter for a hall switch); what happens after an acceptance (the room code's handoff, the join)
 * is M4's (TODO(M4) in hub_glue.c). Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../src/host/settings.h"
#include "../src/host/menu_layout.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/lang.h"
#include "../src/host/actors.h"
#include "../src/host/coop.h"
#include "../src/host/hub.h"
#include "../src/net/hub_client.h"
#include "../src/net/coop_proto.h"
#include <stdio.h>
#include <string.h>

extern ADV_WORK AdvWork;
void host_log(const char* fmt, ...);
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
void pc_ui_raw(int on);
void pc_ui_tight_apos(int on);   /* lobby_glue.c: the apostrophe's narrow advance ("Ann's", not "Ann' s") */
int pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
int pc_ui_text_wrap_r(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_ui_arrow(float x, float y, int dir, unsigned int argb);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);   /* options_glue.c */
void pc_ui_dialog_btns(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                       const char* const* b, int n, int sel);
int pc_ui_dialog_btns_hit(float y1, const char* const* b, int n, float x, float y);
int coop_hub_caps(void);                /* coop_glue.c: COOP_CAP_BIORAND_GEN when this build generates BioRand games */
int pad_kb_start(void);
void ui_no_gt(char* t);                /* ui_rows.c: a menu path's " > " as ", " */

enum { P_UP = 0x1000, P_RIGHT = 0x2000, P_DOWN = 0x4000, P_LEFT = 0x8000, P_START = 0x800, P_SELECT = 0x100, P_L1 = 0x4, P_R1 = 0x8 };   /* Pad[] bits */
/* the pause menu's layout (pause_glue.c) */
#define PX 38.0f
#define PY0 96.0f
#define PDY 27.0f
#define PSC 0.72f
#define PANEL_X0 314.0f
#define PANEL_X1 616.0f
#define LX1 616.0f                      /* a list page's rows: the whole width */
#define LDY 22.0f
#define LSC 0.52f
#define LVIS 13                         /* rows a list page shows (96 + 13 x 22 < the help line at 420) */
#define C_ROW 0xFFA0A09Bu
#define C_GOLD 0xFFD6B668u
#define C_HELP 0xFFC8C8C2u
#define C_LOCK 0xFFFFB050u
#define C_DIM 0xFF686868u

enum { HP_MAIN, HP_CREATE, HP_GAMES, HP_INVITES, HP_HALLS, HP_PLAYERS, HP_PLAYER, HP_SETTINGS, HP_MARKS, HP_LOOK, HP_N };
static const char* const page_name[HP_N] = { "HUB TERMINAL", "CREATE GAME", "PUBLIC GAMES", "INVITES", "HALLS", "PLAYERS", "PLAYERS",
                                             "SETTINGS", "Muted and hidden players", "CHARACTER MODEL" };
enum { R_BACK, R_GO, R_LISTING, R_CREATE, R_GPAGE, R_GAME, R_ASK, R_OUT, R_HALL, R_PLAYER, R_INVITE, R_MUTE, R_HIDE,
       R_COOPSET, R_DRAWN, R_TAGS, R_SETUP, R_MARK, R_INFO, R_UNCREATE, R_LOBBY };
enum { D_NONE, D_PROMPT, D_JOIN };      /* a dialog over the page */

typedef struct Row {
    int id, arg;
    const char* label;                  /* English (translated when drawn), or NULL: text */
    char text[48];                      /* a name, a hall: drawn as it is */
    char value[256];                    /* translated (an Arabic line's presentation forms: 3 bytes a letter) */
    const char* help;                   /* English */
    const char* lock;                   /* English: greyed, the reason */
    int opens, steps;                   /* an arrow (another page), left / right change it */
} Row;

#define ROWS_MAX 40
static Row rows[ROWS_MAX];
static int n_rows;
static struct {
    int up, page, root, from_pause, sel[HP_N], top, rtl;
    uint8_t who[16];                    /* HP_PLAYER's player */
    char who_name[16];
    int ghost;                          /* HP_PLAYER opened from the ghost: BACK says CANCEL and closes */
    int dlg, dsel;                      /* D_*, its button */
    uint32_t dpid, dgame;               /* D_PROMPT's proposal, D_JOIN's game (0: the prompt's invite) */
    uint8_t dhost[16];
    char dname[16];
    int gpage, gpages;                  /* PUBLIC GAMES: the page shown, the hub's pages */
    int setup;                          /* the next game's GAME SETUP is up at level 4 (setup_hub_close when back here) */
    unsigned int frames;                /* since the page opened (the refreshes) */
    MouseTake mt;
} hm;

int hub_menu_up(void) { return hm.up; }

static float mx(float x, float w) { return hm.rtl ? 640 - x - w : x; }
static void text_m(float x, float y, const char* s, float sc, unsigned int col) { pc_ui_text(mx(x, pc_ui_text_w(s, sc)), y, s, sc, col); }
static void text_raw(float x, float y, const char* s, float sc, unsigned int col)   /* (formatted or a name: not looked up) */
{
    pc_ui_raw(1);
    text_m(x, y, s, sc, col);
    pc_ui_raw(0);
}
static float text_w_raw(const char* s, float sc) { float w; pc_ui_raw(1); w = pc_ui_text_w(s, sc); pc_ui_raw(0); return w; }
static int wrap(float x, float y, float w, const char* s, float sc, unsigned int col, int lines)
{
    int n;
    pc_ui_raw(1);
    n = (hm.rtl ? pc_ui_text_wrap_r : pc_ui_text_wrap)(x, y, w, s, sc, col, lines);
    pc_ui_raw(0);
    return n;
}

static int list_page(void) { return hm.page == HP_GAMES || hm.page == HP_INVITES || hm.page == HP_HALLS || hm.page == HP_PLAYERS || hm.page == HP_MARKS; }
static int has_panel(void) { return hm.page == HP_MAIN || hm.page == HP_PLAYER; }   /* (the others: rows over the whole width) */
static float row_h(void) { return list_page() ? LDY : PDY; }
static float row_sc(void) { return list_page() ? LSC : PSC; }
static float row_x1(void) { return has_panel() ? PANEL_X0 - 50 : LX1; }
static int vis(void) { return list_page() ? LVIS : 11; }

/* ---------------------------------------------------------------- texts of the hub's records */
/* o and p as a list ("a, b"; Arabic right to left: lang_join), o empty: p alone */
static void part(char* o, int n, const char* sep, const char* p)
{
    char t[TR_TEXT_MAX];
    if (!p[0]) return;
    if (!o[0]) { tr_snprintf(o, (size_t)n, "%s", p); return; }
    lang_join(t, sizeof(t), o, sep, p);
    tr_snprintf(o, (size_t)n, "%s", t);
}
/* a game's setup in a line ("Normal, BioRand, 3 changes, Extra Enemies 2"), its enumerations checked ("?" unknown, HUB.md 3.11) */
static void setup_text(const HubSetup* s, char* o, int n)
{
    static const char* const diff[] = { "Normal", "Easy", "Very Easy" };
    static const char* const rnd[] = { "Mild", "Wild", "Custom" };
    char t[64];
    tr_snprintf(o, (size_t)n, "%s", s->difficulty < 3 ? tr(diff[s->difficulty]) : "?");
    if (s->game_type == 1) part(o, n, ", ", "BioRand");
    else if (s->game_type > 1) part(o, n, ", ", "?");
    if (s->start == 1) part(o, n, ", ", tr("From a save"));
    if (s->changes) { tr_snprintf(t, sizeof(t), tr(s->changes == 1 ? "%d change" : "%d changes"), s->changes); part(o, n, ", ", t); }
    if (s->extra) { tr_snprintf(t, sizeof(t), "%s %d", tr("Extra Enemies"), s->extra); part(o, n, ", ", t); }
    if (s->rando >= 1 && s->rando <= 3) { lang_join(t, sizeof(t), tr("Enemy Randomizer"), ": ", tr(rnd[s->rando - 1])); part(o, n, ", ", t); }
}

static const char* plat_text(int plat)   /* the host's system (names: not translated) */
{
    static const char* const os[] = { "?", "Windows", "Linux", "Android", "macOS/iOS" };
    return os[(plat & 15) < 5 ? plat & 15 : 0];
}

static void look_text(const HubModel* m, char* o, int n)
{
    if (m->kind == 1) snprintf(o, (size_t)n, "%s", tr(appear_name(m->num == 6 ? COOP_CHR_DC : m->num)));
    else if (m->kind >= 2 && m->key[0]) snprintf(o, (size_t)n, "%s", m->key[0] == 'i' && strchr(m->key, ':') ? strchr(m->key, ':') + 1 : m->key);
    else snprintf(o, (size_t)n, "%s", "Claire");
}

/* ---------------------------------------------------------------- the pages' rows */
/* (hm_row and hm_lock: their English texts are found by ctest menu_tr, which checks they have their translations) */
static const char* hm_lock(const char* s) { return s; }
static Row* hm_row(int id, int arg, const char* label, const char* help)
{
    Row* r;
    if (n_rows >= ROWS_MAX) return &rows[ROWS_MAX - 1];
    r = &rows[n_rows++];
    memset(r, 0, sizeof(*r));
    r->id = id; r->arg = arg; r->label = label; r->help = help;
    return r;
}

static HubRosterView roster[32];
static int n_roster;
static HubGameView games[HUB_LIST_MAX];
static int n_games;
static int me(const uint8_t id[16]) { uint8_t m[16]; return hub_my_id(m) && !memcmp(m, id, 16); }

static const Setting* look_setting(void)   /* "Character Model" (Claire's Model with separate looks): the hub plays Claire */
{
    int k = menu_setting(g_appear_per ? "Claire's Model" : "Character Model");
    return k >= 0 ? &g_settings[k] : NULL;
}
/* the locker (HP_LOOK) is the title's 3D look picker (lobby_glue.c pc_hub_look_*): its list and preview over PAUSE; confirm
   sets look_setting() once (the hub hears it once: hub_glue.c own_look), cancel leaves it */
void pc_hub_look_open(const Setting* s);
int  pc_hub_look_input(int port, int esc, unsigned int ok, unsigned int cancel, const MouseTake* m);   /* 1: ended (and released) */
void pc_hub_look_draw(void);
void pc_hub_look_close(void);

static void build(void)
{
    Row* r;
    char t[TR_TEXT_MAX], who[56];
    int i;
    n_rows = 0;
    switch (hm.page) {
    case HP_MAIN:
        r = hm_row(R_GO, HP_CREATE, "CREATE GAME", "Host a game: set it up and list it, and stay in the hub until you accept a request."); r->opens = 1;
        if (hub_game(-1)) tr_snprintf(r->value, sizeof(r->value), "%s", tr(hub_game_listed() ? "Listed" : "Open"));
        r = hm_row(R_GO, HP_GAMES, "PUBLIC GAMES", "Games other players host for anyone: ask to join one."); r->opens = 1;
        r = hm_row(R_GO, HP_INVITES, "INVITES", "Invites and join requests to you, and your own request."); r->opens = 1;
        {   const HubAsk* a; int k = hub_asks(&a); if (k) tr_snprintf(r->value, sizeof(r->value), "%d", k); }
        r = hm_row(R_GO, HP_HALLS, "HALLS", "The hub's halls and their players: change to another hall."); r->opens = 1;
        if (hubc_hall()) tr_snprintf(r->value, sizeof(r->value), tr("Hall %d"), hubc_hall());
        r = hm_row(R_GO, HP_PLAYERS, "PLAYERS", "The players in this hall: invite, mute or hide one."); r->opens = 1;
        r = hm_row(R_GO, HP_SETTINGS, "SETTINGS", "Co-op settings, how many players are drawn, name tags, muted and hidden players."); r->opens = 1;
        hm_row(R_BACK, 0, hm.from_pause ? "BACK" : "CLOSE", hm.from_pause ? "Back to the pause menu." : "Back to the hub.");
        break;
    case HP_CREATE:
        r = hm_row(R_LISTING, 0, "Listing", "Public: listed under PUBLIC GAMES for anyone to ask to join. Private: only players you invite or who have the room code.");
        r->steps = 1;
        tr_snprintf(r->value, sizeof(r->value), "%s", tr(hub_listing(-1) ? "Public" : "Private"));
        /* M6: the next game's setup, edited here as in the host's lobby (setup_glue.c SC_HUB); a Public game is listed with it */
        r = hm_row(R_SETUP, -1, "GAME SETUP", "The game you host next: difficulty, start, rules, enemies, characters. Listed with your game; your lobby starts with it.");
        r->opens = 1;
        setup_lobby_lines(NULL, 0, 0, r->value, sizeof(r->value));
        r = hm_row(R_SETUP, MC_BIORAND, "BIORAND", "BioRand's options for your next game (Game Type BioRand Legacy in GAME SETUP). The game is generated in your lobby, at START GAME.");
        r->opens = 1;
        tr_snprintf(r->value, sizeof(r->value), "%s", tr(!setup_lobby_bio() ? "Off" : setup_lobby_bio_ready() ? "Ready" : "Generates in your lobby"));
        if (!hub_game(-1))
            hm_row(R_CREATE, 0, "CREATE", "Open your game and stay in the hub. Public: listed under PUBLIC GAMES with this setup. Private: for the players you invite. "
                                          "When you accept a request (or a player accepts your invite), your lobby opens and they join.");
        else {
            r = hm_row(R_INFO, 0, hub_game_listed() ? "Listed: waiting for requests." : hub_listing(-1) ? "Connecting to the hub..." : "Open: invite players under PLAYERS.", "");
            hm_row(R_UNCREATE, 0, "CANCEL GAME", "Close your game: it is no longer listed, and requests to it end.");
        }
        hm_row(R_LOBBY, 0, "OPEN LOBBY", "Leave the hub for your lobby now (to generate BioRand, start alone or share the room code). After the game you come back to the hub.");
        hm_row(R_BACK, 0, "BACK", "Back to the hub terminal.");
        break;
    case HP_GAMES: {
        int caps = coop_hub_caps();
        r = hm_row(R_GPAGE, 0, NULL, "Left/right: the previous or next page. The list refreshes by itself.");
        r->steps = 1;
        tr_snprintf(r->text, sizeof(r->text), tr("Page %d/%d"), hm.gpage + 1, hm.gpages > 0 ? hm.gpages : 1);
        n_games = hubc_games(games, HUB_LIST_MAX, &hm.gpages);
        for (i = 0; i < n_games; i++) {
            if (hub_marks(games[i].host)) continue;   /* (muted or hidden hosts' games: not listed, HUB.md 3.10) */
            r = hm_row(R_GAME, i, NULL, "Ask the host to join this game.");
            hub_who(games[i].name, games[i].host, r->text, sizeof(r->text));
            setup_text(&games[i].setup, r->value, sizeof(r->value));
            if (games[i].setup.game_type == 1 && !(caps & COOP_CAP_BIORAND_GEN)) r->lock = hm_lock("Needs a PC to generate this BioRand game.");
            if (games[i].coop_ver != COOP_VERSION) r->lock = hm_lock("other game version");
        }
        if (n_rows == 1) hm_row(R_INFO, 0, hubc_state() == HUBC_IN_HALL ? "No public games right now." : "Connecting to the hub...", "");
        hm_row(R_BACK, 0, "BACK", "Back to the hub terminal.");
        break;
    }
    case HP_INVITES: {
        const HubAsk* a;
        int k = hub_asks(&a), st = hub_out(who, sizeof(who));
        uint64_t now = net_ms();
        for (i = 0; i < k; i++) {
            r = hm_row(R_ASK, i, NULL, a[i].kind == HUB_K_JOIN ? "Asks to join your game: accept or decline." : "Invites you to a game: accept or decline.");
            hub_who(a[i].name, a[i].id, r->text, sizeof(r->text));
            if (a[i].has_setup) setup_text(&a[i].setup, t, sizeof(t)); else t[0] = 0;
            tr_snprintf(r->value, sizeof(r->value), tr(a[i].kind == HUB_K_JOIN ? "Join request, %d s left" : "Invite, %d s left"),
                        a[i].until > now ? (int)((a[i].until - now) / 1000) : 0);
        }
        if (st) {
            r = hm_row(R_OUT, 0, NULL, st == HUB_OUT_WAIT ? "Your request: cancel it." : "Accepted: the game is being set up.");
            tr_snprintf(r->text, sizeof(r->text), "%s", who);
            tr_snprintf(r->value, sizeof(r->value), tr(st == HUB_OUT_WAIT ? "Waiting for %s..." : "Waiting for %s's game..."), who);
        }
        if (!n_rows) hm_row(R_INFO, 0, "No invites or requests.", "");
        hm_row(R_BACK, 0, "BACK", "Back.");
        break;
    }
    case HP_HALLS: {
        HubHallView h[HUB_HALLS_MAX];
        int cap = hubc_halls_cap(NULL), k = hubc_halls(h, HUB_HALLS_MAX), here = hubc_hall();
        for (i = 0; i < k && n_rows < ROWS_MAX - 3; i++) {
            r = hm_row(R_HALL, h[i].hall, NULL, h[i].hall == here ? "The hall you are in." : "Change to this hall: you appear at its entrance.");
            tr_snprintf(r->text, sizeof(r->text), tr("Hall %d: %d/%d"), h[i].hall, h[i].count, cap);
            if (h[i].hall == here) tr_snprintf(r->value, sizeof(r->value), "%s", tr("You are here"));
            else if (h[i].full || h[i].closing) { tr_snprintf(r->value, sizeof(r->value), "%s", tr("Full")); r->lock = hm_lock("This hall is full."); }
        }
        if (!k) hm_row(R_INFO, 0, "Connecting to the hub...", "");
        hm_row(R_BACK, 0, "BACK", "Back to the hub terminal.");
        break;
    }
    case HP_PLAYERS:
        n_roster = hubc_roster(roster, 32);
        for (i = 0; i < n_roster; i++) {
            int mk = roster[i].marks;
            if (me(roster[i].id)) continue;
            r = hm_row(R_PLAYER, i, NULL, "Invite, mute or hide this player.");
            hub_who(roster[i].name, roster[i].id, r->text, sizeof(r->text));
            r->opens = 1;
            look_text(&roster[i].model, r->value, sizeof(r->value));
            if (roster[i].flags & HUB_RF_HOSTING) part(r->value, sizeof(r->value), ", ", tr_ctx("Game", "name tag"));
            if (roster[i].coop_ver != COOP_VERSION) part(r->value, sizeof(r->value), ", ", tr("other game version"));
            if (mk) part(r->value, sizeof(r->value), ", ", tr(mk & HUB_MARK_HIDE ? "Hidden" : "Muted"));
        }
        if (!n_rows) hm_row(R_INFO, 0, "Nobody else is in this hall.", "");
        hm_row(R_BACK, 0, "BACK", "Back to the hub terminal.");
        break;
    case HP_PLAYER: {
        int mk = hub_marks(hm.who);
        n_roster = hubc_roster(roster, 32);
        hm_row(R_INVITE, 0, "INVITE", "Invite this player to a game you host. When they accept, your lobby opens.");
        hm_row(R_MUTE, 0, mk & HUB_MARK_MUTE ? "UNMUTE" : "MUTE", "Muted: no invites or requests from this player, and its games are not listed. Only on this device.");
        hm_row(R_HIDE, 0, mk & HUB_MARK_HIDE ? "UNHIDE" : "HIDE", "Hidden: muted, and neither the player nor its name is shown to you. Only on this device.");
        hm_row(R_BACK, 0, hm.ghost ? "CANCEL" : "BACK", hm.ghost ? "Back to the hub." : "Back to the players.");
        break;
    }
    case HP_SETTINGS:
        r = hm_row(R_COOPSET, 0, "CO-OP", "Player name, name tag, connection, co-op server and hosting options (as SETTINGS, CO-OP)."); r->opens = 1;
        r = hm_row(R_DRAWN, 0, "Players Drawn", "How many other players are drawn at most, the nearest first. Fewer: faster on weak devices.");
        r->steps = 1;
        tr_snprintf(r->value, sizeof(r->value), "%d", g_hub.drawn > 0 ? g_hub.drawn : 16);
        r = hm_row(R_TAGS, 0, "Name Tags", "Names above the other players: all, only the nearest four, or none.");
        r->steps = 1;
        tr_snprintf(r->value, sizeof(r->value), "%s", tr(g_hub.nametags == HUB_TAGS_NEARBY ? "Nearby" : g_hub.nametags == HUB_TAGS_OFF ? "Off" : "On"));
        r = hm_row(R_GO, HP_MARKS, "Muted and hidden players", "The players you muted or hid: unmute or unhide them."); r->opens = 1;
        tr_snprintf(r->value, sizeof(r->value), "%d", g_hub.n_mute + g_hub.n_hide);
        r = hm_row(R_SETUP, -1, "GAME SETUP", "The game you host next (as CREATE GAME, GAME SETUP)."); r->opens = 1;
        r = hm_row(R_SETUP, MC_BIORAND, "BIORAND", "BioRand's options for your next game (as CREATE GAME, BIORAND)."); r->opens = 1;
        {   /* ours as the others' prompts show it: read out to a friend, compared there */
            uint8_t me_id[16];
            if (hub_my_id(me_id)) { r = hm_row(R_INFO, 0, "Your ID", ""); hub_who_long(g_coop.name, me_id, r->value, sizeof(r->value)); }
        }
        hm_row(R_BACK, 0, "BACK", "Back to the hub terminal.");
        break;
    case HP_MARKS:
        n_roster = hubc_roster(roster, 32);
        for (i = 0; i < g_hub.n_mute + g_hub.n_hide && n_rows < ROWS_MAX - 2; i++) {
            const uint8_t* id = i < g_hub.n_mute ? g_hub.mute[i] : g_hub.hide[i - g_hub.n_mute];
            const char* nm = "";
            int j, dup = 0;
            for (j = 0; j < i && j < g_hub.n_mute; j++) dup |= i >= g_hub.n_mute && !memcmp(g_hub.mute[j], id, 16);
            if (dup) continue;   /* (muted and hidden: one row) */
            for (j = 0; j < n_roster; j++) if (!memcmp(roster[j].id, id, 16)) nm = roster[j].name;
            r = hm_row(R_MARK, i, NULL, "Unmute and unhide this player.");
            hub_who(nm[0] ? nm : "?", id, r->text, sizeof(r->text));
            tr_snprintf(r->value, sizeof(r->value), "%s", tr(hub_marks(id) & HUB_MARK_HIDE ? "Hidden" : "Muted"));
        }
        if (!n_rows) hm_row(R_INFO, 0, "Nobody is muted or hidden.", "");
        hm_row(R_BACK, 0, "BACK", "Back to the settings.");
        break;
    }
    if (hm.sel[hm.page] >= n_rows) hm.sel[hm.page] = n_rows - 1;
    if (hm.sel[hm.page] < 0) hm.sel[hm.page] = 0;
}

/* ---------------------------------------------------------------- open, close, pages */
static void go(int page)
{
    hm.page = page;
    hm.frames = 0;
    hm.top = 0;
    if (page == HP_GAMES) { hm.gpage = 0; hubc_list(0); }
    if (page == HP_HALLS) hubc_halls_req();
    if (page == HP_LOOK) {   /* (a locked setting: no picker, the page closes at its first input) */
        const Setting* s = look_setting();
        pc_hub_look_open(s && !settings_locked(s) ? s : NULL);
    }
    build();
    host_log("hub menu: %s\n", page_name[page]);
}

void hub_menu_open(int what, const uint8_t id[16], int from_pause)
{
    int keep = hm.up && hm.from_pause;
    pc_hub_look_close();   /* (a prompt over the locker: its page goes, so does its preview) */
    memset(&hm, 0, sizeof(hm));
    hm.up = 1;
    hm.from_pause = from_pause || keep;
    hm.root = what == HM_LOCKER ? HP_LOOK : what == HM_PLAYER ? HP_PLAYER : what == HM_INVITES ? HP_INVITES : HP_MAIN;
    if (what == HM_PLAYER && id) {   /* a ghost's menu: its player (the roster's name) */
        memcpy(hm.who, id, 16);
        hm.ghost = 1;
        n_roster = hubc_roster(roster, 32);
        for (int i = 0; i < n_roster; i++) if (!memcmp(roster[i].id, id, 16)) snprintf(hm.who_name, sizeof(hm.who_name), "%s", roster[i].name);
    }
    menu_mouse_take(&hm.mt);   /* (the press that opened it is not ours) */
    go(hm.root);
    if (what == HM_INVITES) {   /* a proposal came: its prompt at once */
        const HubAsk* a;
        if (hub_asks(&a)) { hm.dlg = D_PROMPT; hm.dpid = a[0].pid; hm.dsel = 1; }
    }
}

void hub_menu_close(void)
{
    pc_hub_look_close();   /* (the locker's preview: released before OPTION puts the room's textures back) */
    if (hm.up) host_log("hub menu: closed\n");
    hm.up = 0;
    hm.setup = 0;
    setup_hub_close();
}

/* BACK: the page before, or out of the hub's pages (the pause's own page, or the game) */
static int back(void)
{
    CallSystemSe(0, 0);
    if (hm.page != hm.root) { go(hm.page == HP_PLAYER ? HP_PLAYERS : hm.page == HP_MARKS ? HP_SETTINGS : HP_MAIN); return 0; }
    hub_menu_close();
    if (hm.from_pause) return 0;
    AdvWork.OptFadeType = 0;
    return -1;
}

static const char* const prompt_btn[3] = { "ACCEPT", "DECLINE", "MUTE" };
static const char* const yes_no[2] = { "YES", "NO" };
static const char* btn_tr[3];           /* the dialog's buttons translated (it draws them raw, with the names) */
static const char* const* buttons(const char* const* b, int n) { for (int i = 0; i < n; i++) btn_tr[i] = tr(b[i]); return btn_tr; }

static void change(Row* r, int dir)
{
    static const int drawn[] = { 4, 8, 16, 32 };
    int i;
    switch (r->id) {
    case R_LISTING:
        if (!hub_listing(-1) && (g_coop.conn == COOP_CONN_DIRECT || !g_coop.server[0])) { hub_note_set(tr("Public games need a co-op server.")); CallSystemSe(0, 1); return; }
        hub_listing(!hub_listing(-1));   /* (our game open: listed or unlisted at the next hand-off, hub_glue.c) */
        if (hub_listing(-1) && g_coop.password[0]) { g_coop.password[0] = 0; hub_note_set(tr("Public games have no password.")); }
        break;
    case R_GPAGE:
        if (hm.gpages <= 1) { CallSystemSe(0, 1); return; }
        hm.gpage = (hm.gpage + dir + hm.gpages) % hm.gpages;
        hubc_list(hm.gpage);
        hm.frames = 0;
        break;
    case R_DRAWN:
        for (i = 0; i < 3 && drawn[i] < g_hub.drawn; i++) {}
        g_hub.drawn = drawn[(i + dir + 4) % 4];
        settings_save_later();
        break;
    case R_TAGS: g_hub.nametags = (g_hub.nametags + dir + 3) % 3; settings_save_later(); break;
    default: return;
    }
    CallSystemSe(0, 2);
}

/* Confirm on a row: the next OPTION level (0 stay) */
static int activate(Row* r)
{
    if (r->lock && r->id != R_HALL) { hub_note_set(tr(r->lock)); CallSystemSe(0, 1); return 0; }
    switch (r->id) {
    case R_BACK: return back();
    case R_GO: CallSystemSe(0, 3); go(r->arg); return 0;
    case R_CREATE:   /* M6: our game opens, we stay in the hub (hub_glue.c hub_game: listed, or for our invites) */
        host_log("hub menu: CREATE GAME (%s)\n", hub_listing(-1) ? "Public" : "Private");
        CallSystemSe(0, hub_game(1) ? 3 : 1);
        return 0;
    case R_UNCREATE: hub_game(0); CallSystemSe(0, 0); return 0;
    case R_SETUP:   /* the next game's GAME SETUP, the row screen at level 4 (back here: setup_hub_close in hub_menu_input) */
        CallSystemSe(0, 3);
        if (r->arg == MC_BIORAND && !setup_lobby_bio()) hub_note_set(tr("Set Game Type to BioRand first (OVERVIEW)."));
        setup_hub_open(r->arg == MC_BIORAND && setup_lobby_bio() ? MC_BIORAND : -1);
        hm.setup = 1;
        AdvWork.OptFadeType = 0;
        return 4;
    case R_LOBBY:   /* to the title's lobby as its host now (hub_glue.c; the title opens it: lobby_glue.c), as CREATE did before M6 */
        CallSystemSe(0, 3);
        host_log("hub menu: OPEN LOBBY (%s)\n", hub_listing(-1) ? "Public" : "Private");
        hub_menu_close();
        hub_leave_later(HUB_LEAVE_HOST);
        AdvWork.OptFadeType = 0;
        return -1;
    case R_GAME:
        hm.dlg = D_JOIN; hm.dsel = 1;   /* (NO first) */
        hm.dgame = games[r->arg].game_id;
        memcpy(hm.dhost, games[r->arg].host, 16);
        snprintf(hm.dname, sizeof(hm.dname), "%s", games[r->arg].name);
        CallSystemSe(0, 3);
        return 0;
    case R_ASK: {
        const HubAsk* a;
        if (r->arg < hub_asks(&a)) { hm.dlg = D_PROMPT; hm.dpid = a[r->arg].pid; hm.dsel = 1; CallSystemSe(0, 3); }
        return 0;
    }
    case R_OUT: hub_out_cancel(); CallSystemSe(0, 0); return 0;
    case R_HALL:
        if (r->arg == hubc_hall()) { CallSystemSe(0, 1); return 0; }
        if (r->lock) { hub_note_set(tr(r->lock)); CallSystemSe(0, 1); return 0; }
        hub_switch_hall(r->arg);
        CallSystemSe(0, 3);
        return 0;
    case R_PLAYER:
        memcpy(hm.who, roster[r->arg].id, 16);
        snprintf(hm.who_name, sizeof(hm.who_name), "%s", roster[r->arg].name);
        CallSystemSe(0, 3);
        go(HP_PLAYER);
        return 0;
    case R_INVITE: if (hub_invite_player(hm.who, hm.who_name)) CallSystemSe(0, 3); else CallSystemSe(0, 1); return 0;
    case R_MUTE: case R_HIDE: {
        int m = r->id == R_MUTE ? HUB_MARK_MUTE : HUB_MARK_HIDE, on = !(hub_marks(hm.who) & m);
        hub_set_mark(hm.who, m, on);
        if (m == HUB_MARK_HIDE && on) hub_set_mark(hm.who, HUB_MARK_MUTE, 1);   /* (hidden is muted too, HUB.md 3.10) */
        host_log("hub menu: %s a player\n", on ? (m == HUB_MARK_MUTE ? "muted" : "hid") : (m == HUB_MARK_MUTE ? "unmuted" : "unhid"));
        CallSystemSe(0, 2);
        return 0;
    }
    case R_MARK: {
        const uint8_t* id = r->arg < g_hub.n_mute ? g_hub.mute[r->arg] : g_hub.hide[r->arg - g_hub.n_mute];
        uint8_t k[16];
        memcpy(k, id, 16);   /* (the list moves under it) */
        hub_set_mark(k, HUB_MARK_MUTE, 0);
        hub_set_mark(k, HUB_MARK_HIDE, 0);
        CallSystemSe(0, 2);
        return 0;
    }
    case R_COOPSET:   /* SETTINGS > CO-OP alone, the row screen at level 4 (back here: pause_glue.c pc_new_menu_level4) */
        CallSystemSe(0, 3);
        ui_rows_open(MS_SETTINGS, "HUB");
        ui_rows_only(MC_COOP);
        ui_rows_goto(MC_COOP, NULL);
        AdvWork.OptFadeType = 0;
        return 4;
    case R_LISTING: case R_GPAGE: case R_DRAWN: case R_TAGS: change(r, 1); return 0;
    }
    return 0;
}

/* a dialog's answer (b: its button; -1 cancelled: closed, a proposal stays under INVITES until it times out) */
static void dialog_done(int b)
{
    const HubAsk* a;
    int i, k = hub_asks(&a);
    char who[40];
    if (b < 0) { hm.dlg = D_NONE; return; }
    if (hm.dlg == D_PROMPT) {
        for (i = 0; i < k && a[i].pid != hm.dpid; i++) {}
        hm.dlg = D_NONE;
        if (i == k) return;   /* (it ended meanwhile) */
        if (b == 0 && a[i].kind == HUB_K_INVITE) {   /* joining: asked once more (HUB.md 5.8, softly) */
            hm.dlg = D_JOIN; hm.dsel = 1; hm.dgame = 0;
            memcpy(hm.dhost, a[i].id, 16);
            snprintf(hm.dname, sizeof(hm.dname), "%s", a[i].name);
            return;
        }
        hub_ask_answer(hm.dpid, b == 0 ? HUB_ANS_ACCEPT : b == 2 ? HUB_ANS_MUTE : HUB_ANS_DECLINE);
    } else if (hm.dlg == D_JOIN) {
        hm.dlg = D_NONE;
        if (b != 0) { if (!hm.dgame) hub_ask_answer(hm.dpid, HUB_ANS_DECLINE); return; }   /* (NO on an invite: declined) */
        if (hm.dgame) hub_ask_join(hm.dgame, hm.dhost, hm.dname);
        else hub_ask_answer(hm.dpid, HUB_ANS_ACCEPT);
        hub_who(hm.dname, hm.dhost, who, sizeof(who));
        host_log("hub menu: joining %s's lobby: asked\n", who);
    }
}

/* the dialog's texts (l1, l2) and buttons */
static int dialog_texts(char* l1, char* l2, int n, const char* const** b)
{
    const HubAsk* a;
    int i, k = hub_asks(&a);
    char who[56], t[TR_TEXT_MAX];
    if (hm.dlg == D_JOIN) {
        tr_snprintf(l1, (size_t)n, tr("Do you really want to join %s's lobby?"), hub_who_long(hm.dname, hm.dhost, who, sizeof(who)));
        l2[0] = 0;
        *b = buttons(yes_no, 2);
        return 2;
    }
    for (i = 0; i < k && a[i].pid != hm.dpid; i++) {}
    if (i == k) { hm.dlg = D_NONE; return 0; }
    hub_who_long(a[i].name, a[i].id, who, sizeof(who));
    tr_snprintf(l1, (size_t)n, tr(a[i].kind == HUB_K_JOIN ? "%s asks to join your game." : "%s invites you to a game."), who);
    l2[0] = 0;
    if (a[i].has_setup) setup_text(&a[i].setup, l2, n);
    tr_snprintf(t, sizeof(t), tr("%d s left"), a[i].until > net_ms() ? (int)((a[i].until - net_ms()) / 1000) : 0);
    part(l2, n, ". ", t);
    if (k > 1) { tr_snprintf(t, sizeof(t), tr("+%d more"), k - 1); part(l2, n, "  ", t); }
    part(l1, n, " ", l2);   /* (one text, wrapped: the dialog's l2; a long name or translation does not fit its fixed title line) */
    *b = buttons(prompt_btn, 3);
    return 3;
}

/* ---------------------------------------------------------------- input */
static int row_at(float x, float y)
{
    if (x < PX - 10 || x > row_x1() + 4) return -1;
    for (int i = hm.top; i < n_rows && i < hm.top + vis(); i++)
        if (y >= PY0 + (i - hm.top) * row_h() - 3 && y < PY0 + (i - hm.top + 1) * row_h() - 3) return i;
    return -1;
}

static void move(int dir)
{
    int s = hm.sel[hm.page], n = 0;
    do { s = (s + dir + n_rows) % n_rows; n++; } while (rows[s].id == R_INFO && n < n_rows);
    hm.sel[hm.page] = s;
    CallSystemSe(0, 2);
}

int hub_menu_input(int port, int esc)
{
    unsigned int press = Pad[port].press, rept = Pad[port].Rept;
    unsigned int ok = (sys->keytype & 3) < 3 ? AdvGetOkButton() : 0xC0, cancel = (sys->keytype & 3) < 3 ? AdvGetCancelButton() : 0x20;
    MouseTake* m = &hm.mt;
    int hit, s;
    float x;
    hm.rtl = lang_rtl_text();
    menu_mouse_take(m);
    ui_device(press, m->moved || m->left || m->right || esc);
    x = hm.rtl ? 640 - m->x : m->x;
    hm.frames++;
    if (hm.setup) { hm.setup = 0; setup_hub_close(); }   /* (back from the next game's GAME SETUP: its context ends) */
    if (!hm.dlg && hub_test_menu_frames() && hm.frames >= hub_test_menu_frames()) {   /* test aid (hub_check.sh): the
                                                    terminal or the locker closed after F frames */
        host_log("hub menu: closed by the test\n");
        hub_menu_close();
        if (hm.from_pause) return 0;
        AdvWork.OptFadeType = 0;
        return -1;
    }
    if (hub_leaving()) {   /* (leaving the hub: CREATE GAME, an accepted invite, a handoff; it waits for OPTION to close) */
        hub_menu_close();
        AdvWork.OptFadeType = 0;
        return -1;
    }
    if (hm.page == HP_LOOK) {   /* the locker: the picker takes the input; confirmed or cancelled, the page closes (its
                                   sound was the picker's) */
        if (!pc_hub_look_input(port, esc, ok | P_START, cancel | P_SELECT, m)) return 0;
        hub_menu_close();
        if (hm.from_pause) return 0;
        AdvWork.OptFadeType = 0;
        return -1;
    }
    if (hm.page == HP_GAMES && hm.frames % 300 == 0) hubc_list(hm.gpage);   /* (every 10 s; the hub allows 30 a minute) */
    if (hm.page == HP_HALLS && hm.frames % 60 == 0) hubc_halls_req();   /* (every 2 s, HUB.md 5.6) */
    build();
    if (hm.dlg) {   /* a dialog takes the input */
        char l1[TR_TEXT_MAX], l2[TR_TEXT_MAX];
        const char* const* b;
        const HubAsk* a;
        float y0, y1;
        int nb = dialog_texts(l1, l2, sizeof(l1), &b);
        if (!nb) {   /* (its proposal ended meanwhile: timed out, cancelled, answered elsewhere) */
            if (hm.root == HP_INVITES && !hm.from_pause && !hub_asks(&a) && !hub_out(NULL, 0)) { hub_menu_close(); AdvWork.OptFadeType = 0; return -1; }
            return 0;
        }
        pc_ui_raw(1);
        pc_ui_tight_apos(1);
        pc_ui_dialog_place(NULL, l1, 0.55f, 4, 0, &y0, &y1);
        pc_ui_tight_apos(0);
        pc_ui_raw(0);
        hit = pc_ui_dialog_btns_hit(y1, b, nb, m->x, m->y);
        if (hit >= 0 && (m->moved || m->left) && hit != hm.dsel) { hm.dsel = hit; CallSystemSe(0, 2); }
        if (rept & P_LEFT) { hm.dsel = (hm.dsel + nb - 1) % nb; CallSystemSe(0, 2); }
        else if (rept & P_RIGHT) { hm.dsel = (hm.dsel + 1) % nb; CallSystemSe(0, 2); }
        else if ((m->left && hit >= 0) || (press & (ok | P_START))) { CallSystemSe(0, hm.dsel == 0 ? 3 : 0); dialog_done(hm.dsel); }
        else if (m->right || esc || (press & cancel)) { CallSystemSe(0, 0); dialog_done(-1); }
        if (!hm.dlg && hm.root == HP_INVITES && !hm.from_pause && !hub_asks(&a) && !hub_out(NULL, 0)) {   /* (the prompt opened it: answered, back to the hub) */
            hub_menu_close();
            AdvWork.OptFadeType = 0;
            return -1;
        }
        return 0;
    }
    if (!n_rows) return 0;
    if (rows[hm.sel[hm.page]].id == R_INFO) move(1);
    hit = row_at(x, m->y);
    if (hit >= 0 && rows[hit].id != R_INFO && (m->moved || m->left) && hit != hm.sel[hm.page]) { hm.sel[hm.page] = hit; CallSystemSe(0, 2); }
    if ((m->wheel || m->rows) && n_rows > vis()) {
        menu_drag_list(m->wheel + m->rows, &hm.top, &hm.sel[hm.page], n_rows, vis());
        if (rows[hm.sel[hm.page]].id == R_INFO) move(1);
    }
    s = hm.sel[hm.page];
    if (m->left && hit >= 0 && rows[hit].id != R_INFO) {
        if (rows[hit].steps && x >= row_x1() - 150) { change(&rows[hit], x < row_x1() - 75 ? -1 : 1); return 0; }   /* (its arrows) */
        return activate(&rows[hit]);
    }
    if (m->right || esc || (press & (cancel | P_SELECT)) || ((press & P_START) && !pad_kb_start() && !list_page())) return back();
    if (rept & P_UP) move(-1);
    else if (rept & P_DOWN) move(1);
    else if ((rept & (P_LEFT | P_RIGHT)) && rows[s].steps) change(&rows[s], (rept & P_LEFT) ? -1 : 1);
    else if ((press & (P_L1 | P_R1)) && hm.page == HP_GAMES) { for (int i = 0; i < n_rows; i++) if (rows[i].id == R_GPAGE) change(&rows[i], (press & P_L1) ? -1 : 1); }
    else if (press & (ok | P_START)) return activate(&rows[s]);
    s = hm.sel[hm.page];
    if (s < hm.top) hm.top = s;
    if (s >= hm.top + vis()) hm.top = s - vis() + 1;
    if (hm.top > n_rows - vis()) hm.top = n_rows - vis();
    if (hm.top < 0) hm.top = 0;
    return 0;
}

/* ---------------------------------------------------------------- drawing */
static void panel(void)   /* the right panel of the main page (what the hub knows) and a player's page */
{
    char t[TR_TEXT_MAX], who[56];
    float y = 98, x = PANEL_X0 + 16, w = PANEL_X1 - PANEL_X0 - 26;
    const HubAsk* a;
    int st;
    pc_ui_rect(mx(PANEL_X0, PANEL_X1 - PANEL_X0), 92, mx(PANEL_X0, PANEL_X1 - PANEL_X0) + PANEL_X1 - PANEL_X0, 330, 0x90000000, 0.02f);
    if (hm.page == HP_PLAYER) {   /* the player: name, look, version, marks */
        int i, mk = hub_marks(hm.who);
        text_raw(PANEL_X0 + 10, y, hub_who_long(hm.who_name, hm.who, who, sizeof(who)), 0.55f, C_GOLD); y += 22;
        for (i = 0; i < n_roster && memcmp(roster[i].id, hm.who, 16); i++) {}
        if (i < n_roster) {
            char lk[64];
            look_text(&roster[i].model, lk, sizeof(lk));
            lang_join(t, sizeof(t), tr("Look"), ": ", lk); text_raw(x, y, t, 0.48f, 0xFFFFFFFF); y += 16;
            if (roster[i].flags & HUB_RF_HOSTING) { text_m(x, y, "Hosts a public game.", 0.46f, C_HELP); y += 16; }
            if (roster[i].coop_ver != COOP_VERSION) { text_m(x, y, "other game version", 0.46f, C_LOCK); y += 16; }
        } else { text_m(x, y, "Not in this hall now.", 0.46f, C_HELP); y += 16; }
        if (mk) { text_m(x, y, mk & HUB_MARK_HIDE ? "Hidden" : "Muted", 0.46f, C_LOCK); y += 16; }
        return;
    }
    text_m(PANEL_X0 + 10, y, "HUB", 0.55f, C_GOLD); y += 20;
    if (hubc_state() == HUBC_IN_HALL && hubc_hall()) {
        HubRosterView r[32];
        tr_snprintf(t, sizeof(t), tr("Hall %d"), hubc_hall());
        text_raw(x, y, t, 0.48f, 0xFFFFFFFF); y += 16;
        tr_snprintf(t, sizeof(t), tr("Players here: %d"), hubc_roster(r, 32));
        text_raw(x, y, t, 0.48f, 0xFFFFFFFF); y += 16;
    } else { text_m(x, y, hubc_state() == HUBC_FAILED ? "No reply from the hub server." : "Connecting to the hub...", 0.48f, C_HELP); y += 16; }
    if (hub_game(-1)) { y += 2 + wrap(x, y, w, tr(hub_game_listed() ? "Your game is listed: waiting for requests." : "Your game is open: invite players."), 0.46f, C_GOLD, 2) * 14; }
    if ((st = hub_asks(&a))) { tr_snprintf(t, sizeof(t), tr("Invites and requests: %d"), st); text_raw(x, y, t, 0.48f, C_GOLD); y += 16; }
    if ((st = hub_out(who, sizeof(who)))) {
        tr_snprintf(t, sizeof(t), tr(st == HUB_OUT_WAIT ? "Waiting for %s..." : "Waiting for %s's game..."), who);
        y += 2 + wrap(x, y, w, t, 0.46f, C_HELP, 2) * 14;
    }
}

void hub_menu_draw(void)
{
    char t[TR_TEXT_MAX], g[40];
    float x, y, h = row_h(), sc = row_sc(), x1 = row_x1();
    int i, s;
    if (!hm.up) return;
    hm.rtl = lang_rtl_text();
    if (!n_rows) build();
    if (hm.page == HP_LOOK) {   /* the locker: the 3D picker under the page's heading */
        text_m(PX - 4, 24, "CHARACTER MODEL", 1.0f, 0xFFFFFFFF);
        pc_hub_look_draw();
        return;
    }
    pc_ui_tight_apos(1);
    s = hm.sel[hm.page];
    text_m(PX - 4, 24, "HUB TERMINAL", 1.0f, 0xFFFFFFFF);
    text_m(PX, 64, "The hub keeps running.", 0.48f, C_LOCK);
    if (hm.page != HP_MAIN) {   /* the breadcrumb (the font has no '>': an arrow) */
        float bx = PX + pc_ui_text_w("HUB TERMINAL", 0.45f) + 20;
        text_m(PX, 80, "HUB TERMINAL", 0.45f, C_ROW);
        pc_ui_arrow(mx(bx - 8, 0), 87, hm.rtl ? -1 : 1, C_ROW);
        if (hm.page == HP_PLAYER) text_raw(bx, 80, hub_who(hm.who_name, hm.who, g, sizeof(g)), 0.45f, C_ROW);
        else text_m(bx, 80, page_name[hm.page], 0.45f, C_ROW);
    }
    for (i = hm.top; i < n_rows && i < hm.top + vis(); i++) {
        const Row* r = &rows[i];
        int sel = i == s && !hm.dlg;
        unsigned int col = r->id == R_INFO ? C_HELP : r->lock ? (sel ? 0xFF9A9A9A : C_DIM) : sel ? 0xFFFFFFFF : C_ROW;
        y = PY0 + (i - hm.top) * h + (r->id == R_BACK && !list_page() ? 14 : 0);
        if (sel) {
            pc_ui_rect(mx(PX - 10, x1 - PX + 10), y - 3, mx(PX - 10, x1 - PX + 10) + x1 - PX + 10, y + h - 5, 0x40FFFFFF, 0.3f);
            pc_ui_rect(mx(PX - 10, 3), y - 3, mx(PX - 10, 3) + 3, y + h - 5, C_GOLD, 0.31f);
        }
        if (r->label) text_m(PX, y, r->label, sc, col);
        else text_raw(PX + (r->steps ? 14 : 0), y, r->text, sc, col);
        if (r->value[0]) {   /* the value: right of the label, fitted */
            float vx = list_page() ? PX + 200 : has_panel() ? PX + 150 : PX + 330, lim, vs = list_page() ? 0.44f : 0.55f, vw = text_w_raw(r->value, vs), k;
            if (r->label && !list_page()) { float lw = pc_ui_text_w(r->label, sc); if (vx < PX + lw + 12) vx = PX + lw + 12; }
            lim = x1 - vx - (r->steps ? 30 : r->opens ? 24 : 4);
            if (lim < 24) lim = 24;
            k = vw > lim ? vs * lim / vw : vs;
            text_raw(vx + (r->steps ? 12 : 0), y + (sc - k) * 14 + 2, r->value, k, col);
            if (r->steps) { pc_ui_arrow(mx(vx, 0), y + 9, hm.rtl ? 1 : -1, col); pc_ui_arrow(mx(vx + 12 + (vw > lim ? lim : vw) + 12, 0), y + 9, hm.rtl ? -1 : 1, col); }
        } else if (r->steps && r->text[0]) { float vw = text_w_raw(r->text, sc); pc_ui_arrow(mx(PX + 2, 0), y + 8, hm.rtl ? 1 : -1, col); pc_ui_arrow(mx(PX + vw + 26, 0), y + 8, hm.rtl ? -1 : 1, col); }
        if (r->opens) pc_ui_arrow(mx(x1 - 10, 0), y + h / 2 - 3, hm.rtl ? -1 : 1, col);
    }
    if (n_rows > vis()) {   /* the scroll bar */
        float y0 = PY0, hh = vis() * h - 4, th = hh * vis() / n_rows, ty = y0 + (hh - th) * hm.top / (n_rows - vis());
        pc_ui_rect(mx(LX1 + 6, 5), y0, mx(LX1 + 6, 5) + 5, y0 + hh, 0x40FFFFFF, 0.3f);
        pc_ui_rect(mx(LX1 + 6, 5), ty, mx(LX1 + 6, 5) + 5, ty + th, 0xC0FFFFFF, 0.31f);
    }
    if (has_panel()) panel();
    /* the note (a refusal, an answer), the help, the button bar */
    pc_ui_rect(20, 420, 620, 421, 0x80FFFFFF, 0.021f);
    {
        int age;
        const char* nt = hub_note(&age);
        const Row* r = &rows[s];
        if (nt[0] && age < 150) { wrap(20, 400, 600, nt, 0.45f, C_GOLD, 1); }
        if (r->lock) tr_snprintf(t, sizeof(t), "%s", tr(r->lock));
        else if (hm.page == HP_GAMES && r->id == R_GAME) {   /* the game's details: its host's system and version, its players */
            const HubGameView* gv = &games[r->arg];
            tr_snprintf(t, sizeof(t), tr("Host: %s %s. Players: %d/%d. %s."), plat_text(gv->plat), gv->build, gv->used, gv->max,
                        tr(gv->state ? "In game" : "In lobby"));
        } else tr_snprintf(t, sizeof(t), "%s", r->help ? tr(r->help) : "");
        wrap(20, 426, 600, t, 0.45f, r->lock ? C_LOCK : C_HELP, 2);
    }
    x = 20;
    x = ui_hint(x, 456, ui_glyph(UG_OK, g, sizeof(g)), "Select", 0);
    x = ui_hint(x, 456, ui_glyph(UG_BACK, g, sizeof(g)), "Back", 0);
    if (rows[s].steps) x = ui_hint(x, 456, ui_glyph(UG_CHANGE, g, sizeof(g)), "Change", 0);
    if (hm.page == HP_GAMES) ui_hint(x, 456, ui_glyph(UG_CAT, g, sizeof(g)), "Page", 0);
    if (hm.dlg) {   /* over it all */
        char l1[TR_TEXT_MAX], l2[TR_TEXT_MAX];
        const char* const* b;
        float y0, y1;
        int nb = dialog_texts(l1, l2, sizeof(l1), &b);
        if (nb) {
            pc_ui_raw(1);
            pc_ui_dialog_place(NULL, l1, 0.55f, 4, 0, &y0, &y1);
            pc_ui_raw(0);
            pc_ui_rect(0, 0, 640, 480, 0x80000000, 0.1f);
            pc_ui_raw(1);
            pc_ui_dialog_btns(y0, y1, 0.303f, NULL, l1, 0.55f, 0xFFFFFFFF, 4, b, nb, hm.dsel);
            pc_ui_raw(0);
        }
    }
    pc_ui_tight_apos(0);
}

/* in play in the hub (weapon_glue.c wpn_draw, after the name tags): the last note at the top for 5 s (a proposal came, an
   answer, a refusal), so a player walking sees it without a screen */
void hub_prompt_draw(void)
{
    int age;
    const char* nt = hub_note(&age);
    float w;
    if (!nt[0] || age >= 150 || hm.up || (!pc_hub_on() && !hubc_state())) return;
    pc_ui_raw(1);
    pc_ui_tight_apos(1);
    w = pc_ui_text_w(nt, 0.5f);
    if (w > 560) w = 560;
    pc_ui_rect(320 - w / 2 - 12, 18, 320 + w / 2 + 12, 46, 0xA0000000, 0.5f);
    pc_ui_text(320 - w / 2, 22, nt, w >= 560 ? 0.5f * 560 / pc_ui_text_w(nt, 0.5f) : 0.5f, age > 120 ? ((unsigned)(255 * (150 - age) / 30) << 24) | 0xD6B668 : C_GOLD);
    if (!pc_hub_on() && hub_request_waiting(NULL, 0, NULL)) {   /* a toast outside the hub: where to answer (HUB.md 5.8),
                                                    "PAUSE, CO-OP, REQUESTS" as the helps write a menu path (ui_no_gt: the
                                                    font has no '>'; in game its arrows draw as specks) */
        char t[TR_TEXT_MAX];
        float pw;
        tr_snprintf(t, sizeof(t), "%s > %s > %s", tr(lang_rtl_text() ? "REQUESTS" : "PAUSE"), tr("CO-OP"), tr(lang_rtl_text() ? "PAUSE" : "REQUESTS"));
        ui_no_gt(t);
        pw = pc_ui_text_w(t, 0.42f);
        pc_ui_rect(320 - pw / 2 - 12, 46, 320 + pw / 2 + 12, 66, 0xA0000000, 0.5f);
        pc_ui_text(320 - pw / 2, 49, t, 0.42f, 0xFFC8C8C2);
    }
    pc_ui_tight_apos(0);
    pc_ui_raw(0);
}
