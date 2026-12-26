/* The IMPORT screen (docs/IMPORT_OUTBREAK.md "IMPORT screen"): the title menu's EXTRA > IMPORT (--dev, lobby_glue.c)
 * opens it as Adv_BioCvTitle mode 30, as BIORAND opens its screen. The in-game version of the F9 window
 * (overlay.cpp import_window), drawn as the BIORAND screen with the same helpers (pc_ui_*) and dialogs (options_glue.c
 * pc_ui_dialog). Pages, each a list of rows:
 *   P_CATS   what can be imported: CHARACTERS, LANGUAGES (cats[], IMPORT_CAT_*)
 *   P_GAMES  the games a category reads (import_sources[] of that category)
 *   P_OPTS   one game: the groups (characters: Playable Characters, NPCs: the source's offered ones), the disc image (the system's
 *            file dialog, lobby_io.c; ini import_<key>_iso), START IMPORT, DELETE, and what is imported (languages:
 *            lang.h, docs/LANGUAGES.md)
 * States: IS_MENU the page; IS_WORK the extraction's thread (import_start: g_import_progress) with a bar; IS_RESULT a
 * message and OK; IS_ASK DELETE's Yes/No. Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/lobby.h"
#include "../src/host/settings.h"
#include "../src/import/import.h"
#include "../src/host/lang.h"
#include "../src/net/biorand_dl.h"
#include "../src/host/menu_layout.h"
#include "../src/host/bindings.h"
#include "../src/host/actors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
extern ADV_WORK AdvWork;
void pc_ui_text(float x, float y, const char* s, float sc, unsigned int argb);
float pc_ui_text_w(const char* s, float sc);
int  pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
int  pc_ui_text_lines(float w, const char* s, float sc, int max_lines);
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_ui_arrow(float x, float y, int dir, unsigned int argb);
void pc_title_word_import(float cx, float y, unsigned int col, unsigned int shadow);
void pc_ui_dialog(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                  const char* b0, const char* b1, int sel, int glyphs);
int pc_ui_dialog_hit(float y1, const char* b0, const char* b1, int glyphs, float x, float y);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);

enum { BTN_START = 0x800, BTN_UP = 0x1000, BTN_RIGHT = 0x2000, BTN_DOWN = 0x4000, BTN_LEFT = 0x8000, BTN_L1 = 0x4, BTN_R1 = 0x8, BTN_SELECT = 0x100 };
enum { P_CATS, P_GAMES, P_OPTS, P_SAVES };
enum { IS_MENU, IS_ASK, IS_WORK, IS_RESULT };
#define OFFERED (import_sources[im.src].offered)   /* the groups the game offers (ImportSource.offered) */
#define UC_SRC (im.src == IMPORT_UMBRELLA || im.src == IMPORT_DARKSIDE)   /* the Wii games: their second group is their monsters and others */
#define NPCS_NAME (UC_SRC ? "Monsters and Others" : "NPCs")
#define DC_SRC (im.src == IMPORT_DREAMCAST)   /* the Dreamcast release: one model (no groups to choose), Steve in cutscenes */
enum { K_CAT, K_GAME, K_PLAYERS, K_NPCS, K_DISC, K_START, K_DELETE, K_BACK, K_CARD, K_HEAD, K_SHOW, K_VOICES, K_STEVE };   /* K_STEVE: the Dreamcast
    release's "Dreamcast Steve" (import.h g_import.dc_steve); K_SHOW: "Show in Model Lists" (actors.h
    g_import_hidden); K_VOICES: the Wii games' "Voice Lines" (IMPORT_VOICES, uc_voice.c, dsc_voice.c) */
#define TOGGLES(k) ((k) == K_PLAYERS || (k) == K_NPCS || (k) == K_VOICES)   /* (the On / Off rows of what to import) */
#define TOGGLE_BIT(k) ((k) == K_PLAYERS ? IMPORT_PLAYERS : (k) == K_NPCS ? IMPORT_NPCS : IMPORT_VOICES)
typedef struct { int kind, idx; } Row;

/* the categories (IMPORT_CAT_*) */
static const struct { const char* name; const char* help; } cats[] = {
    { "CHARACTERS", "Character models of other games, to play as (Character Model) and for the cutscene cast." },
    { "LANGUAGES", "The game's text in other languages, from your own disc of another release (Language)." },
};
#define N_CATS (int)(sizeof(cats) / sizeof(cats[0]))

/* (the BIORAND screen's layout and depths, biorand_menu.c) */
#define Z_DIM 0.012f
#define Z_RULE 0.02f
#define Z_STRIP 0.025f
#define Z_ROW 0.3f
#define Z_BOX 0.303f
#define Z_BAR 0.32f
#define Z_FILL 0.33f
#define ROW_X 48.0f
#define VAL_X 372.0f
#define PAGE_Y 70.0f
#define ROW_Y0 102.0f
#define ROW_H 21.0f
#define INFO_Y 314.0f
#define ROW_SC 0.55f
#define SMALL_SC 0.45f
#define BOX_X0 112.0f
#define BOX_X1 528.0f
#define WORK_TEXT 34.0f
#define WORK_BAR 30.0f

static struct {
    int open, state, page, row, sel;    /* sel: IS_ASK 0 Yes 1 No */
    int cat, src, what;                 /* the category, the game (import_sources[]), the groups to extract */
    int picking;                        /* the file dialog is open (lobby_io.c) */
    int players, npcs, have;            /* what the game's manifest lists as playable (its offered groups); a manifest is there */
    int old;                            /* an older import (import_old) */
    unsigned olds;                      /* ... of each game (bit: import_sources[]), as the page was set */
    char when[64];
    char msg[320], say[192];
    int err, say_t, say_err;
    MouseTake mt;
    int nm;                             /* the new menu's look: categories left, rows right, help, a button bar */
    char root[160];                     /* ... its breadcrumb's first words ("EXTRA", "OPTION>LANGUAGE") */
    int esc_was;
} im;

static Row rows[12];
static int nrows;
static ImportItem items[1024];

static void add(int kind, int idx) { if (nrows < (int)(sizeof(rows) / sizeof(rows[0]))) rows[nrows++] = (Row){ kind, idx }; }   /* (11 at most today: one more row kind needs a bigger rows[]) */

/* a language source: how many of its languages are installed (lang.h); -1 a character source */
static int langs(void)
{
    char d[1100], e[1200];
    int n = 0;
    if (import_sources[im.src].cat != IMPORT_CAT_LANGUAGES) return -1;
    import_source_dir(im.src, d, sizeof(d));
    for (int l = 1; l < LANG_COUNT; l++) {
        snprintf(e, sizeof(e), "%s/%s", d, lang_codes[l]);
        n += lang_installed(l) && lang_dir(l) && !strcmp(lang_dir(l), e);
    }
    return n;
}
/* their names, "Fran\xC3\xA7ais, Deutsch"; *old: one is an older import (lang.h lang_old_import) */
static const char* lang_list(char* t, int n, int* old)
{
    char d[1100], e[1200];
    t[0] = 0;
    import_source_dir(im.src, d, sizeof(d));
    for (int l = 1; l < LANG_COUNT; l++) {
        snprintf(e, sizeof(e), "%s/%s", d, lang_codes[l]);
        if (lang_installed(l) && lang_dir(l) && !strcmp(lang_dir(l), e)) {
            snprintf(t + strlen(t), n - strlen(t), "%s%s", t[0] ? ", " : "", lang_names[l]);
            *old |= lang_old_import(l);
        }
    }
    return t;
}

/* "Show in Model Lists": a character source with models (unchecked at first; the lists' and GAME SETUP > CHARACTERS' check box too); without, the page is as before */
static int shown_src(void) { return !((g_import_hidden >> im.src) & 1); }
static int show_row(void) { return langs() < 0 && ((actor_import_sources() >> im.src) & 1); }
static void show_toggle(void)
{
    g_import_hidden ^= 1u << im.src;
    settings_save_later();
    CallSystemSe(0, 2);
    host_log("import menu: %s models %s in the model lists\n", import_sources[im.src].key, shown_src() ? "shown" : "hidden");
}

/* "Dreamcast Steve" (import.h DC_STEVE_*: cast_glue.c own_look from the next room on; played: coop_glue.c self_frame at once) */
static const char* const steve_values[] = { "Off", "Cutscenes", "Cutscenes and Gameplay" };
static void steve_step(int dir)
{
    g_import.dc_steve = (g_import.dc_steve + (dir < 0 ? 2 : 1)) % 3;
    settings_save_later();
    CallSystemSe(0, 2);
    host_log("import menu: Dreamcast Steve: %s\n", steve_values[g_import.dc_steve]);
}
static int is_switch(int k) { return k == K_SHOW || k == K_STEVE; }   /* (a row of settings: On / Off, K_STEVE's three values) */
static void switch_toggle(int k, int dir) { if (k == K_SHOW) show_toggle(); else steve_step(dir); }
static const char* switch_value(int k) { return k == K_SHOW ? (shown_src() ? "On" : "Off") : steve_values[(unsigned)g_import.dc_steve % 3]; }

static void build_rows(void)
{
    nrows = 0;
    if (im.nm) {   /* (the new look: no BACK rows, headings over the groups) */
        if (im.page == P_SAVES) { add(K_HEAD, 3); add(K_CARD, 0); }
        else if (im.page == P_GAMES) {
            add(K_HEAD, im.cat);
            for (int i = 0; i < IMPORT_SOURCES; i++) if (import_sources[i].cat == im.cat) add(K_GAME, i);
        } else {
            if (langs() < 0 && !DC_SRC) add(K_HEAD, 2);   /* (the Dreamcast release: nothing to choose) */
            if (langs() < 0 && (OFFERED & IMPORT_PLAYERS) && !DC_SRC) add(K_PLAYERS, 0);
            if (langs() < 0 && (OFFERED & IMPORT_NPCS)) add(K_NPCS, 0);
            if (langs() < 0 && (OFFERED & IMPORT_VOICES)) add(K_VOICES, 0);
            add(K_HEAD, 4);
            add(K_DISC, 0);
            add(K_START, 0);
            add(K_DELETE, 0);
            if (show_row()) { add(K_HEAD, 5); add(K_SHOW, 0); if (DC_SRC) add(K_STEVE, 0); }
        }
        if (im.row >= nrows) im.row = nrows - 1;
        while (im.row < nrows - 1 && rows[im.row].kind == K_HEAD) im.row++;
        return;
    }
    if (im.page == P_CATS) for (int i = 0; i < N_CATS; i++) add(K_CAT, i);
    else if (im.page == P_GAMES) { for (int i = 0; i < IMPORT_SOURCES; i++) if (import_sources[i].cat == im.cat) add(K_GAME, i); }
    else {
        if (langs() < 0 && (OFFERED & IMPORT_PLAYERS) && !DC_SRC) add(K_PLAYERS, 0);
        if (langs() < 0 && (OFFERED & IMPORT_NPCS)) add(K_NPCS, 0);
        if (langs() < 0 && (OFFERED & IMPORT_VOICES)) add(K_VOICES, 0);
        add(K_DISC, 0);
        add(K_START, 0);
        add(K_DELETE, 0);
        if (show_row()) { add(K_SHOW, 0); if (DC_SRC) add(K_STEVE, 0); }
    }
    add(K_BACK, 0);
    if (im.row >= nrows) im.row = nrows - 1;
}

/* the game's manifest: how many of each group can be played */
static void look(void)
{
    int n = import_results(im.src, items, 1024, im.when, sizeof(im.when));
    im.players = im.npcs = 0;
    for (int i = 0; i < n; i++) {
        if (!items[i].player) continue;
        if (items[i].group == IMPORT_GROUP_PLAYERS && (OFFERED & IMPORT_PLAYERS)) im.players++;
        if (items[i].group == IMPORT_GROUP_NPCS && (OFFERED & IMPORT_NPCS)) im.npcs++;
    }
    im.have = n > 0;
    im.old = import_old(im.src);
}

static void olds(void) { im.olds = 0; for (int s = 0; s < IMPORT_SOURCES; s++) im.olds |= (unsigned)import_old(s) << s; }
#define OLD(s) ((im.olds >> (s)) & 1)

static const char* counts(char* t, int n)
{
    if (DC_SRC) { snprintf(t, n, "%s", tr(im.players ? "Steve (Dreamcast Hair) can be played." : "No models can be played.")); return t; }
    if (im.players && im.npcs) snprintf(t, n, tr(UC_SRC ? "%d playable characters and %d monsters and others can be played." : "%d playable characters and %d NPCs can be played."), im.players, im.npcs);
    else if (im.players || im.npcs) snprintf(t, n, tr("%d %s can be played."), im.players + im.npcs, tr(im.players ? "playable characters" : UC_SRC ? "monsters and others" : "NPCs"));
    else snprintf(t, n, tr("No models can be played."));
    return t;
}

static void say(const char* m, int err) { snprintf(im.say, sizeof(im.say), "%s", m); im.say_t = 240; im.say_err = err; }
static void refuse(const char* why) { CallSystemSe(0, 1); say(why, 1); }
static void result(const char* m, int err)
{
    snprintf(im.msg, sizeof(im.msg), "%s", m);
    im.err = err;
    im.state = IS_RESULT;
}
static int running(void) { return __atomic_load_n(&g_import_progress.running, __ATOMIC_ACQUIRE); }

static const char* title_of(int src) { return import_sources[src].title; }

static const char* disc_name(void)
{
    const char *p = g_import.iso[im.src], *s;
    if (!p[0]) return "Not chosen";
    for (s = p; *s; s++) if (*s == '/' || *s == '\\') p = s + 1;
    return p;
}

/* why a row cannot be used now, or NULL */
static const char* row_why(const Row* r)
{
    switch (r->kind) {
    case K_PLAYERS: case K_NPCS: case K_VOICES: case K_DISC: return running() ? "An import is running." : NULL;
    case K_START:
        if (running()) return "An import is running.";
        if (!g_import.iso[im.src][0]) return "Choose the disc image first.";
        if (langs() < 0 && !(im.what & OFFERED & IMPORT_ALL)) return OFFERED & IMPORT_NPCS ? (UC_SRC ? "Turn on Playable Characters or Monsters and Others first." : "Turn on Playable Characters or NPCs first.") : "Turn on Playable Characters first.";
        return NULL;
    case K_DELETE:
        if (running()) return "An import is running.";
        return import_present(im.src) ? NULL : "Nothing is imported.";
    }
    return NULL;
}

static void set_page(int p)
{
    im.page = p;
    im.row = 0;
    im.say_t = 0;
    olds();
    if (p == P_OPTS) look();
}

/* IMPORT NOW of the title's question (pc_import_update): the IMPORT screen opens on this game's list, on its row; -1 none */
static int im_goto = -1;
static void goto_src(void)
{
    if (im_goto < 0) return;
    im.cat = import_sources[im_goto].cat;
    set_page(P_GAMES);
    build_rows();
    for (int i = 0; i < nrows; i++) if (rows[i].kind == K_GAME && rows[i].idx == im_goto) im.row = i;
    host_log("import menu: on %s (an older import)\n", import_sources[im_goto].key);
    im_goto = -1;
}

static void back(void)
{
    CallSystemSe(0, 0);
    set_page(im.page == P_OPTS ? P_GAMES : P_CATS);
    if (im.page == P_GAMES) for (int i = 0; i < im.src; i++) im.row += import_sources[i].cat == im.cat;   /* (on the game's row) */
    if (im.page == P_CATS) im.row = im.cat;
}

static void toggle(const Row* r)
{
    int bit = TOGGLE_BIT(r->kind);
    if (row_why(r)) { refuse(row_why(r)); return; }
    im.what ^= bit;
    CallSystemSe(0, 2);
}

static void start(void)
{
    if (!import_start(im.src, im.what & OFFERED)) { result("An import is already running.", 1); return; }
    im.state = IS_WORK;
    host_log("import menu: %s, groups %d, from %s\n", import_sources[im.src].key, im.what & OFFERED, g_import.iso[im.src]);
}

/* DELETE's Yes: the game's folder, then the list asked again (it only grows while the game runs: actors.h) */
static void delete_imports(void)
{
    char d[1100];
    import_source_dir(im.src, d, sizeof(d));
    if (!brdl_rm_tree(d)) { result("Some imported files could not be deleted. Check the folder's access rights.", 1); return; }
    host_log("import menu: deleted %s\n", d);
    look();
    olds();
    if (langs() >= 0) {   /* (the main thread lists the languages again: host.c) */
        __atomic_store_n(&g_import_reload, 1, __ATOMIC_RELEASE);
        result("Imported languages deleted. The game's text is English from the next screen.", 0);
        return;
    }
    result("Imported models deleted. They stay in the model lists until you restart the game; choosing one there "
           "shows the character you play instead.", 0);
}

/* IS_WORK: the thread's end */
static void work_end(void)
{
    char t[160];
    if (running()) return;
    look();
    olds();
    __atomic_store_n(&g_import_reload, 1, __ATOMIC_RELEASE);   /* the new models into Character Model (main thread, host.c) */
    host_log("import menu: ended %d: %s\n", g_import_progress.result, g_import_progress.phase);
    if (g_import_progress.result < 0) { result(g_import_progress.phase, 1); return; }
    if (langs() >= 0) {   /* (lang_scan runs on the main thread before the menu reads the list again) */
        snprintf(t, sizeof(t), "%s", g_import_progress.result > 0 ? "Some languages could not be imported (see recvx.log)."
                 : "The languages are installed. Choose one under Language on the GAMEPLAY page of ENHANCED SETTINGS.");
        result(t, g_import_progress.result > 0);
        return;
    }
    counts(t, sizeof(t));
    if (g_import_progress.result > 0) snprintf(t + strlen(t), sizeof(t) - strlen(t), tr(" %d models failed (see recvx.log)."), g_import_progress.result);
    result(t, 0);
}

/* confirm on a row: 1 leave the screen */
static int activate(const Row* r)
{
    const char* why = row_why(r);
    switch (r->kind) {
    case K_CAT: CallSystemSe(0, 3); im.cat = r->idx; set_page(P_GAMES); return 0;   /* (cats[] in IMPORT_CAT_* order) */
    case K_GAME: CallSystemSe(0, 3); im.src = r->idx; set_page(P_OPTS); return 0;
    case K_PLAYERS: case K_NPCS: case K_VOICES: toggle(r); return 0;
    case K_SHOW: case K_STEVE: switch_toggle(r->kind, 1); return 0;
    case K_DISC:
        if (why) { refuse(why); return 0; }
        snprintf(g_lobby_io.file, sizeof(g_lobby_io.file), "%s", g_import.iso[im.src]);
        g_lobby_io.file_src = im.src;   /* (the dialog's filter: that game's disc images) */
        __atomic_store_n(&g_lobby_io.file_req, 1, __ATOMIC_RELEASE);   /* the main thread opens the dialog */
        im.picking = 1;
        CallSystemSe(0, 3);
        return 0;
    case K_START:
        if (why) { refuse(why); return 0; }
        CallSystemSe(0, 3);
        start();
        return 0;
    case K_DELETE:
        if (why) { refuse(why); return 0; }
        CallSystemSe(0, 3);
        im.state = IS_ASK;
        im.sel = 1;   /* No first */
        return 0;
    default:
        if (im.page == P_CATS) { CallSystemSe(0, 0); return 1; }
        back();
        return 0;
    }
}

static float row_y(int i) { return ROW_Y0 + i * ROW_H; }
static int row_at(float x, float y)
{
    if (x < 32 || x >= 608) return -1;
    for (int i = 0; i < nrows; i++)
        if (y >= row_y(i) - 3 && y < row_y(i) + ROW_H - 3) return i;
    return -1;
}

static const char* ask_text(void)
{
    static char t[240];
    char d[1100];
    import_source_dir(im.src, d, sizeof(d));
    snprintf(t, sizeof(t), langs() >= 0 ? tr("Delete the languages imported from %s? This deletes the folder %s. You can import them again from your disc.")
             : tr("Delete the models imported from %s? This deletes the folder %s. You can import them again from your disc."), title_of(im.src), d);
    return t;
}
static const char* result_head(void) { return im.err ? "IMPORT - ERROR" : "IMPORT"; }
static void dlg_box(float* y0, float* y1)
{
    if (im.state == IS_ASK) pc_ui_dialog_place(NULL, ask_text(), 0.55f, 5, 0, y0, y1);
    else if (im.state == IS_RESULT) pc_ui_dialog_place(result_head(), im.msg, 0.55f, 4, 0, y0, y1);
    else pc_ui_dialog_place("", NULL, 0.55f, 0, WORK_TEXT + WORK_BAR, y0, y1);
}

/* 1 leave */
static int input(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    unsigned int ok = AdvGetOkButton() | BTN_START, cancel = AdvGetCancelButton();
    MouseTake* m = &im.mt;
    int hit;
    float y0, y1;
    menu_mouse_take(m);
    if (press || rept || m->left || m->right || m->moved || m->wheel || im.state == IS_WORK) StopAdvScreenSaver(0);
    if (im.state == IS_WORK) return 0;   /* (the extraction cannot be cancelled) */
    if (im.state == IS_MENU) {
        const Row* r;
        hit = row_at(m->x, m->y);
        if (hit >= 0 && (m->moved || m->left) && hit != im.row) { im.row = hit; im.say_t = 0; CallSystemSe(0, 2); }
        if (m->wheel) { im.row = ((im.row - m->wheel) % nrows + nrows) % nrows; CallSystemSe(0, 2); return 0; }
        r = &rows[im.row];
        if (m->left && hit >= 0) {
            if (TOGGLES(r->kind) && m->x >= VAL_X - 10) { toggle(r); return 0; }
            if (is_switch(r->kind)) { switch_toggle(r->kind, 1); return 0; }
            return activate(r);
        }
        if (m->right || (press & cancel)) {
            if (im.page == P_CATS) { CallSystemSe(0, 0); return 1; }
            back();
            return 0;
        }
        if (rept & BTN_UP) { im.row = (im.row + nrows - 1) % nrows; im.say_t = 0; CallSystemSe(0, 2); }
        else if (rept & BTN_DOWN) { im.row = (im.row + 1) % nrows; im.say_t = 0; CallSystemSe(0, 2); }
        else if ((rept & (BTN_LEFT | BTN_RIGHT)) && TOGGLES(r->kind)) toggle(r);
        else if ((rept & (BTN_LEFT | BTN_RIGHT)) && is_switch(r->kind)) switch_toggle(r->kind, (rept & BTN_LEFT) ? -1 : 1);
        else if (press & ok) return activate(r);
        return 0;
    }
    dlg_box(&y0, &y1);
    if (im.state == IS_ASK) {
        hit = pc_ui_dialog_hit(y1, "YES", "NO", 0, m->x, m->y);
        if (hit >= 0 && (m->moved || m->left) && hit != im.sel) { im.sel = hit; CallSystemSe(0, 2); }
        if ((m->left && hit >= 0) || (press & ok)) {
            CallSystemSe(0, im.sel ? 0 : 3);
            if (im.sel) im.state = IS_MENU; else delete_imports();
        } else if (m->right || (press & cancel)) { CallSystemSe(0, 0); im.state = IS_MENU; }
        else if (rept & (BTN_LEFT | BTN_RIGHT | BTN_UP | BTN_DOWN)) { im.sel ^= 1; CallSystemSe(0, 2); }
        return 0;
    }
    hit = pc_ui_dialog_hit(y1, "OK", NULL, 0, m->x, m->y);   /* IS_RESULT */
    if ((m->left && hit >= 0) || m->right || (press & (ok | cancel))) { CallSystemSe(0, 0); im.state = IS_MENU; }
    return 0;
}

/* ---------------------------------------------------------------- drawing */
static const char* row_help(const Row* r)
{
    switch (r->kind) {
    case K_CAT: return cats[r->idx].help;
    case K_GAME: return import_sources[r->idx].help ? import_sources[r->idx].help
                        : import_sources[r->idx].cat == IMPORT_CAT_LANGUAGES ? "Import the languages of your own disc image of this release."
                                                                              : "Import from your own disc image of this game.";
    case K_PLAYERS: return "The playable characters and their costumes.";
    case K_VOICES: return "The characters' lines and shouts, for Randomize Voice Lines: the imported models say them. Who says each line is guessed.";
    case K_NPCS: return im.src == IMPORT_DARKSIDE ? "The zombies, the Hunters, the Lickers, Ivy, the Tyrant, G and Alexia transformed."
                      : UC_SRC ? "The zombies, the Hunter, the Licker, Nemesis, the Tyrants, Lisa Trevor, the Eliminator, Ivy and an office worker." : "The other people of the game. Some have no names; they are listed by their file.";
    case K_DISC: return DC_SRC ? "Choose your disc image (.cue, .gdi or .chd) in a file dialog."
                        : import_sources[im.src].ext ? "Choose your disc image (.rvz, Dolphin's format) in a file dialog." : "Choose your disc image (.iso or .chd) in a file dialog.";
    case K_START: return langs() >= 0 ? "Import every language of the disc image. This takes a few seconds."
                                       : "Import the chosen groups from the disc image. This takes a few seconds to a minute.";
    case K_DELETE: return langs() >= 0 ? "Delete the imported languages from the mods folder." : "Delete the imported models of this game from the mods folder.";
    case K_SHOW: return "Off: this game's models leave every model list and random pool, without deleting them. A look you already use stays until you change it.";
    case K_STEVE: return "Cutscenes: Steve is shown as his Dreamcast models in the cutscenes, his mouth and eyes moving as before, wherever the cutscene cast leaves him as himself. Cutscenes and Gameplay: you also play him as his Dreamcast model, with all his motions and weapons.";
    default: return im.page == P_CATS ? "Back to the title menu (also cancel or a right click)." : "Back (also cancel or a right click).";
    }
}

static void draw_row(int i)
{
    const Row* r = &rows[i];
    int sel = im.state == IS_MENU && i == im.row, live = !row_why(r);
    float y = row_y(i);
    unsigned int col = !live ? (sel ? 0xFF909090 : 0xFF686868) : sel ? 0xFFFFFFFF : 0xFFB0B0B0;
    static const char* const names[] = { "", "", "Playable Characters", "NPCs", "Disc Image", "START IMPORT", "DELETE IMPORTED MODELS", "BACK" };
    const char* label = r->kind == K_DELETE && langs() >= 0 ? "DELETE IMPORTED LANGUAGES" : r->kind == K_NPCS ? NPCS_NAME : r->kind <= K_BACK ? names[r->kind] : "";
    const char* v = NULL;
    if (sel) pc_ui_rect(ROW_X - 8, y - 3, 600, y + ROW_H - 4, 0x50FFFFFF, Z_ROW);
    switch (r->kind) {
    case K_CAT: pc_ui_text(ROW_X, y, cats[r->idx].name, ROW_SC, col); return;
    case K_GAME:
        pc_ui_text(ROW_X, y, title_of(r->idx), ROW_SC, !OLD(r->idx) ? col : sel ? 0xFFFFC060 : 0xFFC09048);   /* (an older import: the title's
            question's IMPORT NOW; the help line says so) */
        return;
    case K_PLAYERS: v = (im.what & IMPORT_PLAYERS) ? "On" : "Off"; break;
    case K_NPCS: v = (im.what & IMPORT_NPCS) ? "On" : "Off"; break;
    case K_VOICES: v = (im.what & IMPORT_VOICES) ? "On" : "Off"; label = "Voice Lines"; break;
    case K_DISC: v = disc_name(); break;
    case K_SHOW: v = shown_src() ? "On" : "Off"; label = "Show in Model Lists"; break;
    case K_STEVE: v = tr(switch_value(K_STEVE)); label = "Dreamcast Steve"; break;
    }
    pc_ui_text(ROW_X, y, tr(label), ROW_SC, col);
    if (r->kind == K_DISC) {   /* the file's name, its end cut when it is long */
        char c[256];
        int n = snprintf(c, sizeof(c), "%s", v);
        while (n > 4 && pc_ui_text_w(c, 0.5f) > 600 - VAL_X) { n--; strcpy(c + n - 3, "..."); c[n] = 0; }
        pc_ui_text(VAL_X, y + 1, c, 0.5f, col);
    } else if (v) {
        float w = pc_ui_text_w(v, ROW_SC);
        if (live) { pc_ui_arrow(VAL_X, y + 9, -1, col); pc_ui_arrow(VAL_X + 14 + w + 12, y + 9, 1, col); }
        pc_ui_text(VAL_X + 12, y, v, ROW_SC, col);
    }
}

/* an info line at SMALL_SC, scaled down to end at the rule's right end (600) when longer */
static void info_line(float y, const char* t, unsigned int col)
{
    float s = SMALL_SC, w = pc_ui_text_w(t, s);
    if (w > 600 - (ROW_X - 4)) s *= (600 - (ROW_X - 4)) / w;
    pc_ui_text(ROW_X - 4, y, t, s, col);
}

static void draw_page(void)
{
    static const char* const heads[] = { "IMPORT FROM OTHER GAMES", NULL, NULL };
    const char* head = im.page == P_GAMES ? tr(cats[im.cat].name) : heads[im.page] ? tr(heads[im.page]) : title_of(im.src);
    char t[320];
    unsigned int col = 0xFFA0D0FF;
    float hs = 0.72f, hw = pc_ui_text_w(head, hs);
    if (hw > 600) { hs *= 600 / hw; hw = 600; }   /* (a long title: scaled down to fit) */
    pc_ui_text(320 - hw / 2, PAGE_Y - 2, head, hs, 0xFFE8E0C0);
    if (im.state != IS_MENU) return;   /* (text is drawn over any box: a dialog shows the heading only) */
    pc_ui_rect(40, 94.5f, 600, 95.5f, 0x60FFFFFF, Z_RULE);
    for (int i = 0; i < nrows; i++) draw_row(i);
    pc_ui_rect(40, INFO_Y - 4.5f, 600, INFO_Y - 3.5f, 0x60FFFFFF, Z_RULE);
    if (im.page == P_OPTS && langs() >= 0) {
        char c[160];
        if (import_sources[im.src].need) snprintf(t, sizeof(t), tr(import_sources[im.src].need), import_sources[im.src].serial);
        else snprintf(t, sizeof(t), tr("Needs a clean European disc image of %s: %s."), "Resident Evil Code: Veronica X", import_sources[im.src].serial);
        pc_ui_text(ROW_X - 4, INFO_Y, tr("DISC"), SMALL_SC, 0xFFFFE080);
        info_line(INFO_Y + 16, t, 0xFFFFFFFF);
        pc_ui_text(ROW_X - 4, INFO_Y + 36, tr("IMPORTED"), SMALL_SC, 0xFFFFE080);
        int old = 0;
        if (langs() > 0) snprintf(t, sizeof(t), tr("Installed: %s."), lang_list(c, sizeof(c), &old));
        else snprintf(t, sizeof(t), "%s", tr("Nothing imported yet."));
        old |= im.old;
        if (old) snprintf(t + strlen(t), sizeof(t) - strlen(t), " %s", tr("An older import: import again."));
        info_line(INFO_Y + 52, t, old ? 0xFFFFC060 : 0xFFFFFFFF);
    } else if (im.page == P_OPTS) {
        if (import_sources[im.src].need) snprintf(t, sizeof(t), tr(import_sources[im.src].need), import_sources[im.src].serial);
        else snprintf(t, sizeof(t), tr("Needs a clean US disc image of %s: %s."), title_of(im.src), import_sources[im.src].serial);
        pc_ui_text(ROW_X - 4, INFO_Y, tr("DISC"), SMALL_SC, 0xFFFFE080);
        info_line(INFO_Y + 16, t, 0xFFFFFFFF);
        pc_ui_text(ROW_X - 4, INFO_Y + 36, tr("IMPORTED"), SMALL_SC, 0xFFFFE080);
        if (im.have) {
            char c[96];
            snprintf(t, sizeof(t), "%s%s%s", counts(c, sizeof(c)), im.when[0] ? tr(" On ") : "", im.when);
            if (im.old) snprintf(t + strlen(t), sizeof(t) - strlen(t), " %s", tr("An older import: import again."));
        } else snprintf(t, sizeof(t), tr("Nothing imported yet."));
        info_line(INFO_Y + 52, t, im.old ? 0xFFFFC060 : 0xFFFFFFFF);
    } else pc_ui_text_wrap(ROW_X - 4, INFO_Y, 552, "Import content from your own discs of other games. It is saved to the mods folder; "
                           "nothing is downloaded.", SMALL_SC, 0xFFC0C0C0, 3);
    if (im.say_t > 0) { snprintf(t, sizeof(t), "%s", im.say); col = im.say_err ? 0xFFFFC060 : 0xFFFFE080; }
    else {
        const char* why = row_why(&rows[im.row]);
        if (!why && rows[im.row].kind == K_GAME && OLD(rows[im.row].idx)) why = "An older import: import again.";
        snprintf(t, sizeof(t), "%s%s%s", why ? tr(why) : "", why ? " " : "", tr(row_help(&rows[im.row])));
        if (why) col = 0xFFFFC060;
    }
    pc_ui_text_wrap(24, 390, 592, t, 0.5f, col, 5);
}

static void draw_work(void)
{
    ImportProgress* pg = &g_import_progress;
    char line[48] = "";
    float y0, y1, f = pg->total > 0 ? (float)pg->done / pg->total : 0, x, yb;
    dlg_box(&y0, &y1);
    pc_ui_dialog(y0, y1, Z_BOX, langs() >= 0 ? "IMPORTING LANGUAGES" : "IMPORTING CHARACTERS", pg->phase[0] ? pg->phase : "Reading the disc...",
                 0.55f, 0xFFC0C0C0, 2, "", NULL, -1, 0);
    if (f > 1) f = 1;
    if (pg->total > 0) snprintf(line, sizeof(line), "%d / %d", pg->done, pg->total);
    x = BOX_X0 + 20 + (BOX_X1 - BOX_X0 - 40) * f;   /* as the BIORAND screen's bar: at half pixels */
    yb = y0 + 54 + WORK_TEXT + 2.5f;
    if (f > 0) pc_ui_rect(BOX_X0 + 20, yb, x, yb + 12, 0xFFFFE080, Z_FILL);
    if (f < 1) pc_ui_rect(x, yb, BOX_X1 - 20, yb + 12, 0xFF303038, Z_BAR);
    pc_ui_text(BOX_X1 - 20 - pc_ui_text_w(line, 0.5f), yb + 15.5f, line, 0.5f, 0xFFC8C8C8);
}

void pc_import_menu_close(void)
{
    if (!im.open) return;
    im.open = 0;
    host_log("import menu: closed\n");   /* (a running extraction goes on; F9 and the next visit show it) */
}

/* ---------------------------------------------------------------- the new menu's IMPORT (docs/MENUS.md): the
   row screen's look (ui_rows.c draws the panel, breadcrumb and category list: CHARACTERS, LANGUAGES, MEMORY CARD SAVES),
   the same pages and dialogs. EXTRA > IMPORT hosts it in title mode 30; SETTINGS > LANGUAGE's Import Languages, GAME SETUP
   > CHARACTERS' Import Characters and GAMEPLAY's Import Memory Card Saves show it in place (ui_rows.c), at the title or in
   a game. Arabic: mirrored as the row screen (labels and headings end at the right edge, the help right-aligned). */
void ui_frame_import(const char* root, const char* const* path, int n, int cur);   /* ui_rows.c */
int  ui_frame_import_cat(float x, float y);
#define N_X0 158.0f                      /* ui_rows.c's layout */
#define N_X1 618.0f
#define N_LABEL 172.0f
#define N_VALUE 500.0f
#define N_Y0 68.0f
#define N_ROW 20.0f
#define N_HELP 392.0f
#define N_PREVIEW 412.0f
#define N_HELP_LINES 4                  /* (as ui_rows.c HELP_LINES) */
#define N_BAR 458.0f
#define C_ROW 0xFFA0A09Bu
#define C_GOLD 0xFFD6B668u
#define C_HELP 0xFFC8C8C2u
#define C_LOCK 0xFFFFB050u
#define C_DIM 0xFF686868u
enum { CAT_SAVES = 2 };                  /* im.cat past IMPORT_CAT_*: MEMORY CARD SAVES (MC_IMPORT_CHARS + im.cat) */
int pc_ui_text_wrap_r(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
static int rtl;                          /* Arabic: right to left (lang_rtl_text), set each frame */
static float nx(float x, float w) { return rtl ? 640 - x - w : x; }   /* a left-to-right x, mirrored */
static void nm_t(float x, float y, const char* s, float sc, unsigned int col) { pc_ui_text(nx(x, pc_ui_text_w(s, sc)), y, s, sc, col); }
static void nm_arrow(float x, float y, int dir, unsigned int col) { pc_ui_arrow(nx(x, 0), y, rtl ? -dir : dir, col); }
static int nm_wrap(float x, float y, float w, const char* s, float sc, unsigned int col, int lines)
{
    return (rtl ? pc_ui_text_wrap_r : pc_ui_text_wrap)(nx(x, w), y, w, s, sc, col, lines);
}

static void nm_cat(int c)   /* (IMPORT_CAT_* or CAT_SAVES) */
{
    im.cat = c;
    set_page(c == CAT_SAVES ? P_SAVES : P_GAMES);
}

void import_menu_open(int mc, const char* root)
{
    memset(&im, 0, sizeof(im));
    im.open = im.nm = 1;
    im.what = IMPORT_ALL | IMPORT_VOICES;   /* (each game's offered groups, OFFERED) */
    snprintf(im.root, sizeof(im.root), "%s", root);
    nm_cat(mc - MC_IMPORT_CHARS);
    goto_src();
    if (running()) { im.page = P_OPTS; im.state = IS_WORK; look(); }
    im.esc_was = 1;   /* (an Esc still down from the screen before) */
    menu_mouse_take(&im.mt);
    host_log("import menu: open (%s)\n", menu_cats[mc].name);
}
void import_menu_shut(void) { pc_import_menu_close(); }

static void nm_move(int dir)
{
    for (int k = 0; k < nrows; k++) {
        im.row = (im.row + dir + nrows) % nrows;
        if (rows[im.row].kind != K_HEAD) break;
    }
    im.say_t = 0;
    CallSystemSe(0, 2);
}
static int nm_back(void)   /* 1 left */
{
    CallSystemSe(0, 0);
    if (im.page != P_OPTS) return 1;
    set_page(P_GAMES);
    build_rows();
    for (int i = 0; i < nrows; i++) if (rows[i].kind == K_GAME && rows[i].idx == im.src) im.row = i;   /* (on the game's row) */
    return 0;
}
static void card(void)   /* MEMORY CARD SAVES' one action, at once */
{
    char t[200];
    int n = save_import_card();
    if (n) snprintf(t, sizeof(t), tr(n == 1 ? "%d memory card save was copied to a separate file. The memory card keeps it."
                                            : "%d memory card saves were copied to separate files. The memory card keeps them."), n);
    else snprintf(t, sizeof(t), "%s", tr("Nothing to copy: every memory card save already has its separate file."));
    result(t, 0);
}

static float nm_y(int i) { return N_Y0 + i * N_ROW; }
static int nm_row_at(float x, float y)
{
    if (x < N_X0 || x > N_X1 + 4) return -1;
    for (int i = 0; i < nrows; i++)
        if (y >= nm_y(i) - 2 && y < nm_y(i) + N_ROW - 2) return rows[i].kind == K_HEAD ? -1 : i;
    return -1;
}

/* 1 leave */
static int nm_input(int port)
{
    unsigned int press = Pad[port].press, rept = Pad[port].Rept;
    unsigned int ok = AdvGetOkButton() | BTN_START, cancel = AdvGetCancelButton() | BTN_SELECT;
    const bool* keys = bind_keys();
    int esc = keys && keys[41], esc_edge = esc && !im.esc_was && pad_game_input_enabled(), hit, c;
    MouseTake* m = &im.mt;
    float mx;
    im.esc_was = esc;
    if (im.state != IS_MENU) return input();   /* (the dialogs: as before) */
    menu_mouse_take(m);
    mx = rtl ? 640 - m->x : m->x;   /* (hit-tested left to right) */
    ui_device(press, m->moved || m->left || m->right || m->wheel || esc_edge);
    if (press || rept || m->left || m->right || m->moved || m->wheel) StopAdvScreenSaver(0);
    hit = nm_row_at(mx, m->y);
    if (hit >= 0 && (m->moved || m->left) && hit != im.row) { im.row = hit; im.say_t = 0; CallSystemSe(0, 2); }
    if (m->wheel || m->rows) { nm_move(m->wheel + m->rows > 0 ? -1 : 1); return 0; }
    if (m->left && (c = ui_frame_import_cat(mx, m->y)) >= 0) {
        if (c - MC_IMPORT_CHARS != im.cat || im.page == P_OPTS) { nm_cat(c - MC_IMPORT_CHARS); CallSystemSe(0, 2); }
        return 0;
    }
    if (m->left && hit >= 0) {
        const Row* r = &rows[hit];
        if (TOGGLES(r->kind) && mx >= N_VALUE - 16) { toggle(r); return 0; }
        if (is_switch(r->kind)) { switch_toggle(r->kind, 1); return 0; }
        return r->kind == K_CARD ? (CallSystemSe(0, 3), card(), 0) : activate(r);
    }
    if (m->right || esc_edge || (press & cancel)) return nm_back();
    if (press & (BTN_L1 | BTN_R1)) { nm_cat((im.cat + ((press & BTN_R1) ? 1 : 2)) % 3); CallSystemSe(0, 2); return 0; }
    if (rept & BTN_UP) nm_move(-1);
    else if (rept & BTN_DOWN) nm_move(1);
    else if ((rept & (BTN_LEFT | BTN_RIGHT)) && TOGGLES(rows[im.row].kind)) toggle(&rows[im.row]);
    else if ((rept & (BTN_LEFT | BTN_RIGHT)) && is_switch(rows[im.row].kind)) switch_toggle(rows[im.row].kind, ((rept & BTN_LEFT) != 0) != (rtl != 0) ? -1 : 1);
    else if (press & ok) {
        if (rows[im.row].kind == K_CARD) { CallSystemSe(0, 3); card(); return 0; }
        return activate(&rows[im.row]);
    }
    return 0;
}

static void nm_text(float x, float y, const char* s, float sc, float w, unsigned int col)   /* scaled down to w */
{
    float tw = pc_ui_text_w(s, sc), k = tw > w ? w / tw : 1.0f;
    pc_ui_text(nx(x, tw * k), y + (1.0f - k) * 9.0f, s, sc * k, col);
}

static void nm_row(int i)
{
    static const char* const heads[] = { "GAMES", "EDITIONS OF THIS GAME", "WHAT TO IMPORT", "MEMORY CARD", "YOUR DISC", "MODEL LISTS" };
    const Row* r = &rows[i];
    int sel = i == im.row, live = !row_why(r);
    float y = nm_y(i);
    unsigned int col = !live ? (sel ? 0xFF9A9A9A : C_DIM) : sel ? 0xFFFFFFFF : C_ROW;
    char v[256];
    if (r->kind == K_HEAD) { nm_t(N_X0 + 4, y + 2, tr(heads[r->idx]), 0.5f, C_GOLD); return; }
    if (sel) pc_ui_rect(nx(N_X0, N_X1 - N_X0), y - 2, nx(N_X0, N_X1 - N_X0) + N_X1 - N_X0, y + N_ROW - 3, 0x40FFFFFF, 0.3f);
    switch (r->kind) {
    case K_GAME:
        nm_text(N_LABEL, y, title_of(r->idx), 0.55f, N_VALUE - N_LABEL - 16, col);
        if (OLD(r->idx)) nm_text(N_VALUE, y, tr("Older import"), 0.55f, 104, sel ? 0xFFFFC060 : 0xFFC09048);   /* (the title's question: IMPORT NOW) */
        else if (import_present(r->idx)) nm_text(N_VALUE, y, tr("Imported"), 0.55f, 104, col);
        nm_arrow(N_X1 - 6, y + 9, 1, col);
        return;
    case K_PLAYERS: case K_NPCS: case K_VOICES: case K_SHOW: case K_STEVE: {
        const char* s = tr(is_switch(r->kind) ? switch_value(r->kind) : im.what & TOGGLE_BIT(r->kind) ? "On" : "Off");
        float w = pc_ui_text_w(s, 0.55f), vx = N_VALUE + w + 26 > N_X1 ? N_X1 - 26 - w : N_VALUE;   /* (a long value: "Cutscenes and Gameplay") */
        nm_text(N_LABEL, y, tr(r->kind == K_STEVE ? "Dreamcast Steve" : r->kind == K_SHOW ? "Show in Model Lists" : r->kind == K_PLAYERS ? "Playable Characters" : r->kind == K_VOICES ? "Voice Lines" : NPCS_NAME), 0.55f, vx - N_LABEL - 16, col);
        if (live) { nm_arrow(vx - 12, y + 9, -1, col); nm_arrow(vx + w + 13, y + 9, 1, col); }
        nm_t(vx, y, s, 0.55f, col);
        return;
    }
    case K_DISC:
        nm_text(N_LABEL, y, tr("Disc Image"), 0.55f, N_VALUE - N_LABEL - 100, col);
        snprintf(v, sizeof(v), "%s", tr(disc_name()));
        nm_text(N_VALUE - 90, y, v, 0.55f, N_X1 - 20 - (N_VALUE - 90), col);
        nm_arrow(N_X1 - 6, y + 9, 1, col);
        return;
    case K_START: nm_text(N_LABEL, y, tr("START IMPORT"), 0.55f, N_X1 - N_LABEL - 8, col); return;
    case K_DELETE: nm_text(N_LABEL, y, tr(langs() >= 0 ? "DELETE IMPORTED LANGUAGES" : "DELETE IMPORTED MODELS"), 0.55f, N_X1 - N_LABEL - 8, col); return;
    case K_CARD: nm_text(N_LABEL, y, tr("IMPORT MEMORY CARD SAVES"), 0.55f, N_X1 - N_LABEL - 8, col); return;
    }
}

static const char* nm_help(const Row* r)
{
    int k;
    if (r->kind == K_CARD) return (k = menu_setting("Import Memory Card Saves")) >= 0 ? g_settings[k].help : "";
    if (r->kind == K_START && langs() < 0) return "Import the chosen groups from your disc image. This takes a few seconds to a minute; you can leave this screen meanwhile.";
    return row_help(r);
}

/* the preview, right of the help: the disc a game needs and what is imported (P_GAMES: of the row chosen) */
static void nm_preview(float x, float y, float w)
{
    char t[320], c[160];
    int src = im.src, old = 0;
    const Row* r = &rows[im.row];
    if (im.page == P_SAVES) {
        int k = menu_setting("Save System");
        nm_t(x, y, tr("SEPARATE FILES"), 0.46f, C_GOLD);
        pc_ui_text_wrap(nx(x, w), y + 16, w, save_native_dir(), 0.4f, C_HELP, 2);   /* (a path: left to right) */
        if (k >= 0) {
            snprintf(t, sizeof(t), tr("Save System: %s"), settings_value(&g_settings[k], c, sizeof(c)));
            nm_t(x, y + 40, t, 0.4f, C_HELP);
        }
        return;
    }
    if (im.page == P_GAMES) { if (r->kind != K_GAME) return; im.src = r->idx; }   /* (that game's lines; set back below) */
    nm_t(x, y, tr("IMPORTED"), 0.46f, C_GOLD);
    if (langs() >= 0) {
        if (langs() > 0) snprintf(t, sizeof(t), tr("Installed: %s."), lang_list(c, sizeof(c), &old));
        else snprintf(t, sizeof(t), "%s", tr("Nothing imported yet."));
        old |= OLD(im.src);
        if (old) snprintf(t + strlen(t), sizeof(t) - strlen(t), " %s", tr("An older import: import again."));
    } else if (im.page == P_OPTS && im.have) snprintf(t, sizeof(t), "%s%s%s", counts(c, sizeof(c)), im.when[0] ? tr(" On ") : "", im.when);
    else snprintf(t, sizeof(t), "%s", tr(import_present(im.src) ? "Imported. Open it for what can be played." : "Nothing imported yet."));
    if (langs() < 0 && (old = OLD(im.src))) snprintf(t + strlen(t), sizeof(t) - strlen(t), " %s", tr("An older import: import again."));
    nm_wrap(x, y + 16, w, t, 0.4f, old ? 0xFFFFC060 : C_HELP, 3);
    im.src = src;
}
/* the disc a game needs (the help's last sentence on its pages) */
static const char* nm_disc(int src, char* t, int n)
{
    int keep = im.src;
    im.src = src;
    if (langs() >= 0) {
        if (import_sources[src].need) snprintf(t, n, tr(import_sources[src].need), import_sources[src].serial);
        else snprintf(t, n, tr("Needs a clean European disc image of %s: %s."), "Resident Evil Code: Veronica X", import_sources[src].serial);
    } else if (import_sources[src].need) snprintf(t, n, tr(import_sources[src].need), import_sources[src].serial);
    else snprintf(t, n, tr("Needs a clean US disc image of %s: %s."), title_of(src), import_sources[src].serial);
    im.src = keep;
    return t;
}
/* RECVX_HELP_CHECK (ui_rows.c ui_rows_help_check): the help of every game's row, and of a characters game's other rows,
   as nm_draw makes it (no lock), in its box; *n texts, *cut cut */
int pc_ui_help_check(const char* where, const char* s, float w, float sc, int max_lines);
void import_menu_help_check(int* n, int* cut)
{
    static const int kinds[] = { K_GAME, K_PLAYERS, K_VOICES, K_NPCS, K_DISC };
    char t[480], d[200], where[160];
    int keep = im.src;
    for (int src = 0; src < IMPORT_SOURCES; src++)
        for (int k = 0; k < (import_sources[src].cat == IMPORT_CAT_CHARACTERS ? 5 : 1); k++) {
            Row r = { kinds[k], src };
            im.src = src;
            d[0] = 0;
            if ((k == 0 && import_sources[src].cat == IMPORT_CAT_CHARACTERS && !import_sources[src].help) || kinds[k] == K_DISC) nm_disc(src, d, sizeof(d));
            snprintf(t, sizeof(t), "%s%s%s", tr(nm_help(&r)), d[0] ? " " : "", d);
            snprintf(where, sizeof(where), "%s IMPORT %s (%d)", lang_codes[g_lang], import_sources[src].key, kinds[k]);
            *cut += pc_ui_help_check(where, t, N_PREVIEW - 34, 0.42f, N_HELP_LINES);
            ++*n;
        }
    im.src = keep;
}

static void nm_draw(void)
{
    const char* path[3];
    char t[480], a[40], b[40];
    int n = 0;
    float x;
    rtl = lang_rtl_text();
    path[n++] = "IMPORT";
    path[n++] = menu_cats[MC_IMPORT_CHARS + im.cat].name;
    if (im.page == P_OPTS) path[n++] = title_of(im.src);
    ui_frame_import(im.root, path, n, MC_IMPORT_CHARS + im.cat);
    x = 20;
    x = ui_hint(x, N_BAR, ui_glyph(UG_OK, a, sizeof(a)), "Select", 0);
    x = ui_hint(x, N_BAR, ui_glyph(UG_BACK, b, sizeof(b)), "Back", 0);
    if (im.page != P_OPTS) ui_hint(x, N_BAR, ui_glyph(UG_CAT, a, sizeof(a)), "Category", 0);
    if (im.state != IS_MENU) return;   /* (a dialog: the font's text would show through its box) */
    for (int i = 0; i < nrows; i++) nm_row(i);
    {
        const Row* r = &rows[im.row];
        const char* why = row_why(r);
        unsigned int col = C_HELP;
        if (im.say_t > 0) { snprintf(t, sizeof(t), "%s", im.say); col = im.say_err ? C_LOCK : 0xFFFFE080; }
        else {
            char d[200] = "";
            if ((r->kind == K_GAME && import_sources[r->idx].cat == IMPORT_CAT_CHARACTERS && !import_sources[r->idx].help) || r->kind == K_DISC)   /* (a game with its own help names its disc there: the editions, Umbrella, Darkside, Dreamcast) */
                nm_disc(r->kind == K_GAME ? r->idx : im.src, d, sizeof(d));
            snprintf(t, sizeof(t), "%s%s%s%s%s", why ? tr(why) : "", why ? " " : "", tr(nm_help(r)), d[0] ? " " : "", d);
            if (why) col = C_LOCK;
        }
        int four = pc_ui_text_lines(N_PREVIEW - 34, t, 0.42f, N_HELP_LINES) > 3;   /* (as ui_rows.c help_title: the title 2 higher and smaller) */
        float ty = N_HELP - (four ? 4 : 2), ts = four ? 0.5f : 0.55f;
        switch (r->kind) {
        case K_GAME: nm_text(20, ty, title_of(r->idx), ts, N_PREVIEW - 34, 0xFFFFFFFF); break;
        case K_CARD: nm_text(20, ty, tr("Import Memory Card Saves"), ts, N_PREVIEW - 34, 0xFFFFFFFF); break;
        case K_PLAYERS: case K_NPCS: case K_DISC: case K_SHOW: case K_STEVE:
            nm_text(20, ty, tr(r->kind == K_STEVE ? "Dreamcast Steve" : r->kind == K_PLAYERS ? "Playable Characters" : r->kind == K_NPCS ? NPCS_NAME : r->kind == K_SHOW ? "Show in Model Lists" : "Disc Image"), ts, N_PREVIEW - 34, 0xFFFFFFFF); break;
        case K_START: nm_text(20, ty, tr("START IMPORT"), ts, N_PREVIEW - 34, 0xFFFFFFFF); break;
        case K_DELETE: nm_text(20, ty, tr(langs() >= 0 ? "DELETE IMPORTED LANGUAGES" : "DELETE IMPORTED MODELS"), ts, N_PREVIEW - 34, 0xFFFFFFFF); break;
        }
        nm_wrap(20, N_HELP + 16 - (four ? 6 : 0), N_PREVIEW - 34, t, 0.42f, col, N_HELP_LINES);   /* (as ui_rows.c help_y) */
        nm_preview(N_PREVIEW, N_HELP, N_X1 - N_PREVIEW);
    }
}

/* the new look, per frame, on its host's background: 1 left */
int import_menu_run(int port, int flag)
{
    int r = 0;
    if (im.say_t > 0) im.say_t--;
    if (im.picking) {   /* the file dialog's answer (lobby_io.c) */
        int f = __atomic_load_n(&g_lobby_io.file_req, __ATOMIC_ACQUIRE);
        if (f >= 3) {
            if (f == 3) {
                snprintf(g_import.iso[im.src], sizeof(g_import.iso[im.src]), "%s", g_lobby_io.file);
                settings_save_later();
                host_log("import menu: disc image %s\n", g_import.iso[im.src]);
            }
            __atomic_store_n(&g_lobby_io.file_req, 0, __ATOMIC_RELEASE);
            im.picking = 0;
        }
    }
    if (im.state == IS_WORK) work_end();
    build_rows();
    if (flag && !im.picking) r = nm_input(port);
    if (!r) build_rows();
    nm_draw();
    if (im.state == IS_WORK) draw_work();
    else if (im.state != IS_MENU) {
        float y0, y1;
        dlg_box(&y0, &y1);
        if (im.state == IS_ASK) pc_ui_dialog(y0, y1, Z_BOX, NULL, ask_text(), 0.55f, 0xFFFFFFFF, 5, "YES", "NO", im.sel, 0);
        else pc_ui_dialog(y0, y1, Z_BOX, result_head(), im.msg, 0.55f, im.err ? 0xFFFFC060 : 0xFFC0C0C0, 4, "OK", NULL, 0, 0);
    }
    AdvEasySetTextureList(0);
    if (r) pc_import_menu_close();
    return r;
}

/* Adv_BioCvTitle mode 30 while the IMPORT screen is up (lobby_glue.c pc_lobby): 1 back to the title menu */
int pc_import_menu(void)
{
    int r = 0;
    if (g_new_menu) {   /* the new look on the title picture, under the IMPORT plate (EXTRA's word, unchanged) */
        if (!im.open) import_menu_open(MC_IMPORT_CHARS, "EXTRA");
        AdvEasySetTextureList(0);
        AdvDwawOnePictureEx(0, 0xFFFFFFFF);
        pc_ui_rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
        pc_title_word_import(320.0f, 6.0f, 0xFFFFFFFF, 192);
        return import_menu_run(AdvWork.PortId, 1);
    }
    if (!im.open) {
        memset(&im, 0, sizeof(im));
        im.open = 1;
        im.what = IMPORT_ALL | IMPORT_VOICES;   /* (each game's offered groups, OFFERED) */
        olds();
        goto_src();
        if (running()) { im.page = P_OPTS; im.state = IS_WORK; look(); }
        host_log("import menu: open\n");
    }
    if (im.say_t > 0) im.say_t--;
    if (im.picking) {   /* the file dialog's answer (lobby_io.c) */
        int f = __atomic_load_n(&g_lobby_io.file_req, __ATOMIC_ACQUIRE);
        if (f >= 3) {
            if (f == 3) {
                snprintf(g_import.iso[im.src], sizeof(g_import.iso[im.src]), "%s", g_lobby_io.file);
                settings_save_later();
                host_log("import menu: disc image %s\n", g_import.iso[im.src]);
            }
            __atomic_store_n(&g_lobby_io.file_req, 0, __ATOMIC_RELEASE);
            im.picking = 0;
        }
    }
    if (im.state == IS_WORK) work_end();
    build_rows();
    if (!im.picking) r = input();
    build_rows();
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, as the lobby */
    pc_ui_rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    pc_ui_rect(24, 64, 616, 384, 0x70000000, Z_DIM + 0.0005f);
    pc_title_word_import(320.0f, 16.0f, 0xFFFFFFFF, 192);
    pc_ui_rect(0, 384, 640, 480, 0x60000000, Z_STRIP);
    draw_page();
    if (im.state == IS_WORK) draw_work();
    else if (im.state != IS_MENU) {
        float y0, y1;
        dlg_box(&y0, &y1);
        if (im.state == IS_ASK) pc_ui_dialog(y0, y1, Z_BOX, NULL, ask_text(), 0.55f, 0xFFFFFFFF, 5, "YES", "NO", im.sel, 0);
        else pc_ui_dialog(y0, y1, Z_BOX, result_head(), im.msg, 0.55f, im.err ? 0xFFFFC060 : 0xFFC0C0C0, 4, "OK", NULL, 0, 0);
    }
    AdvEasySetTextureList(0);   /* the title's texture list again (the font set its own) */
    if (r) pc_import_menu_close();
    return r;
}

/* ---------------------------------------------------------------- the title's question about older imports
   (docs/ARCHITECTURE.md "Import versions"): once per run at the title menu (lobby_glue.c pc_title_mouse, after the update
   dialog's turn), when an import is older than import_versions (import_old) and DON'T ASK AGAIN was not answered at this
   import_versions_sum: which imports and what an import again brings (import_versions[].why; the ones that only gain the version
   mark on one line), drawn as the update dialog (options_glue.c pc_ui_dialog_btns). IMPORT NOW: the IMPORT screen on the first
   one's game list, the older ones marked (im_goto); LATER (preselected: a Start pressed through the title does not leave):
   asked again at the next start; DON'T ASK AGAIN: ini import_noask, until a source's version is raised. Test aid:
   RECVX_IMPORT_ASK=0 never, 1 also in a scripted run (RECVX_INPUT, which otherwise skips it: its presses are the title's) */
void pc_ui_dialog_btns(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                       const char* const* b, int n, int sel);
int pc_ui_dialog_btns_hit(float y1, const char* const* b, int n, float x, float y);
#define IU_HEAD "OLDER IMPORTS"
#define IU_TEXT "These imports were made by an older version of the game. Import them again for:"
#define IU_SC 0.45f
#define DLG_W 376.0f   /* (the dialog's text width: options_glue.c DLG_X1 - DLG_X0 - 40) */
static struct { int asked, open, sel, esc, n; char list[4][720]; MouseTake mt; } iu;

int pc_import_update_offer(void)
{
    const char* e = getenv("RECVX_IMPORT_ASK");
    if (iu.asked) return 0;
    iu.asked = 1;   /* (once per run) */
    if ((e && *e == '0') || (!e && getenv("RECVX_INPUT"))) return 0;
    return import_ask();
}

/* a game's short name: its title without "Resident Evil: The ", "Resident Evil ", "Biohazard " */
static const char* short_title(int src)
{
    static const char* const pre[] = { "Resident Evil: The ", "Resident Evil ", "Biohazard " };
    const char* t = import_sources[src].title;
    for (int i = 0; i < 3; i++) if (!strncmp(t, pre[i], strlen(pre[i]))) return t + strlen(pre[i]);
    return t;
}

/* the lines: each older import with its own reason, then the ones whose reason is only the version mark together (the languages
   counted) */
static void iu_lines(void)
{
    const char* mark = import_versions[IMPORT_OUTBREAK2].why;   /* (the version mark's words) */
    const char* piece[IMPORT_SOURCES + 1];
    char names[600] = "", langs_n[64];
    int rl = lang_rtl_text(), np = 0, nl = 0;   /* (Arabic: pieces joined in code the other way round) */
    iu.n = 0;
    for (int s = 0; s < IMPORT_SOURCES; s++) {
        if (!import_old(s)) continue;
        if (strcmp(import_versions[s].why, mark) && iu.n < 3) {
            if (rl) snprintf(iu.list[iu.n++], sizeof(iu.list[0]), "%s :%s", tr(import_versions[s].why), short_title(s));
            else snprintf(iu.list[iu.n++], sizeof(iu.list[0]), "%s: %s", short_title(s), tr(import_versions[s].why));
        } else if (import_sources[s].cat == IMPORT_CAT_LANGUAGES) nl++;
        else piece[np++] = short_title(s);
    }
    if (nl) { snprintf(langs_n, sizeof(langs_n), tr("Languages (%d)"), nl); piece[np++] = langs_n; }
    for (int i = 0; i < np; i++)
        snprintf(names + strlen(names), sizeof(names) - strlen(names), "%s%s", i ? ", " : "", piece[rl ? np - 1 - i : i]);
    if (np && rl) snprintf(iu.list[iu.n++], sizeof(iu.list[0]), "%s :%s", tr(mark), names);
    else if (np) snprintf(iu.list[iu.n++], sizeof(iu.list[0]), "%s: %s", names, tr(mark));
}

static float iu_list_h(void)
{
    float h = 0;
    for (int i = 0; i < iu.n; i++) h += pc_ui_text_lines(DLG_W, iu.list[i], IU_SC, 3) * 28 * IU_SC * 1.05f + 4;
    return h;
}

static const char* const* iu_btns(int* n)
{
    static const char* b[3];
    b[0] = tr("IMPORT NOW"); b[1] = tr("LATER"); b[2] = tr("DON'T ASK AGAIN");
    *n = 3;
    return b;
}

/* answer i (-1: cancel, a right click): 1 back to the title menu, 2 to the IMPORT screen */
static int iu_choose(int i)
{
    CallSystemSe(0, i == 0 ? 3 : 0);
    host_log("import update: %s\n", i == 0 ? "IMPORT NOW" : i == 2 ? "DON'T ASK AGAIN" : "LATER");
    if (i == 2) { g_import.noask = import_versions_sum(); settings_save_later(); }
    if (i != 0) return 1;
    for (int pass = 0; pass < 2 && im_goto < 0; pass++)   /* (the first listed: one with its own reason, else the first) */
        for (int s = 0; s < IMPORT_SOURCES && im_goto < 0; s++)
            if (import_old(s) && (pass || strcmp(import_versions[s].why, import_versions[IMPORT_OUTBREAK2].why))) im_goto = s;
    return 2;
}

/* Adv_BioCvTitle mode 30 while the question is up (lobby_glue.c pc_lobby): 1 back to the title menu, 2 open the IMPORT screen */
int pc_import_update(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, rept = Pad[ap->PortId].Rept;
    unsigned int ok = AdvGetOkButton() | BTN_START, cancel = AdvGetCancelButton();
    const bool* k = bind_keys();
    int n, hit, r = 0, esc;
    const char* const* b = iu_btns(&n);
    float y0, y1, y;
    if (!iu.open) {
        iu.open = 1; iu.sel = 1; iu.esc = 1;   /* (LATER first; an Esc still down from the title) */
        iu_lines();
        for (int i = 0; i < iu.n; i++) host_log("import update: open: %s\n", iu.list[i]);
    }
    esc = k && k[41] && !iu.esc && pad_game_input_enabled();   /* (41: SDL's Escape) */
    iu.esc = k && k[41];
    menu_mouse_take(&iu.mt);
    if (press || rept || iu.mt.left || iu.mt.right || iu.mt.moved) StopAdvScreenSaver(0);
    pc_ui_dialog_place(IU_HEAD, IU_TEXT, 0.55f, 5, iu_list_h() + 6, &y0, &y1);
    hit = pc_ui_dialog_btns_hit(y1, b, n, iu.mt.x, iu.mt.y);
    if (hit >= 0 && (iu.mt.moved || iu.mt.left) && hit != iu.sel) { iu.sel = hit; CallSystemSe(0, 2); }
    if (rept & (BTN_LEFT | BTN_UP)) { iu.sel = (iu.sel + n - 1) % n; CallSystemSe(0, 2); }
    else if (rept & (BTN_RIGHT | BTN_DOWN)) { iu.sel = (iu.sel + 1) % n; CallSystemSe(0, 2); }
    else if ((iu.mt.left && hit >= 0) || (press & ok)) r = iu_choose(iu.sel);
    else if (iu.mt.right || (press & cancel) || esc) r = iu_choose(-1);
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, as the lobby */
    pc_ui_rect(0, 0, 640, 480, 0xB0000000, Z_DIM);
    pc_ui_dialog_btns(y0, y1, Z_BOX, IU_HEAD, IU_TEXT, 0.55f, 0xFFFFFFFF, 5, b, n, iu.sel);
    y = y0 + 54 + pc_ui_text_lines(DLG_W, IU_TEXT, 0.55f, 5) * 28 * 0.55f * 1.05f + 6;
    for (int i = 0; i < iu.n; i++) {   /* (from the box's left; Arabic from its right) */
        int l = (lang_rtl_text() ? pc_ui_text_wrap_r : pc_ui_text_wrap)(320 - DLG_W / 2, y, DLG_W, iu.list[i], IU_SC, 0xFFFFC060, 3);
        y += l * 28 * IU_SC * 1.05f + 4;
    }
    AdvEasySetTextureList(0);   /* the title's texture list again (the font set its own) */
    if (r) iu.open = 0;
    return r;
}

void pc_import_update_close(void) { iu.open = 0; }
