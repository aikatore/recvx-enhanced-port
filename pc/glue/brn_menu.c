/* EXTRA > BIORAND: the native randomizer's screen (docs/MENUS.md, docs/BIORAND_INGAME.md "Native BioRand"), title mode 30
 * (lobby_glue.c nb_screen), the same in both menu styles. The widget is ui_case.c (tabs, a list, a panel); which option
 * stands where, the shares and the profile files are src/host/brn_ui.c; here is what it shows and does:
 *  - RUN: the seed (0..2^31-1, typed), RANDOM SEED, the difficulty (GAME SETUP's), GENERATE (also the button of every tab):
 *    the generator module runs on a thread of its own (host/brn.c) under a dialog with its step and CANCEL; the run it
 *    made (or found already made) becomes this game's mod pack and the game starts. A failure says why and where its
 *    log is. GAME SETUP's START GAME with Game Type BioRand runs the same dialog (pc_brn_flow_open, setup_glue.c).
 *    Then Simple / Everything, the profiles, the run code;
 *  - DOORS .. CHARACTERS: the options of pc/biorand/data/cvx_options.json (common's RandomizerConfigurationDefinition;
 *    embedded at build time); CHANGES: what is not at its default.
 * The definition's texts are English keys in tr_table.inc (ctest menu_tr reads the definition): labels, descriptions and
 * options as written; page and group labels are headings, shown in capitals, so their rows are keyed by the English in
 * capitals ("DOOR LOCKS").
 * The seed and the configuration (the flat slash-path JSON object, canonical: sorted, every option) are kept in
 * <save_dir>/biorand-native.json, {"seed":n,"config":{...}}, with "everything":true for the full view, written after each
 * change; a file that does not read keeps the defaults. Profiles: <save_dir>/biorand/profiles/<name>.json, the options
 * alone. Nothing here touches the legacy BioRand (BIORAND LEGACY, biorand_menu.c, recvx.ini biorand_seed).
 * Every time the screen opens, a notice says that it is experimental and where the classic BioRand is (ASK_NOTICE): OK (or
 * back), or DON'T SHOW AGAIN (recvx.ini biorand_notice_off). Test aid: RECVX_BIORAND_NOTICE=0 never, 1 also in a scripted run
 * (RECVX_INPUT, which otherwise skips it, as the title's question about older imports).
 * The definition, the values and the widget live on the heap while the screen is open (or GAME SETUP's dialog runs). Game
 * thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../../decomp/include/ps2/veronica/prog/padman.h"
#include "../src/host/menu_mouse.h"
#include "../src/host/brn.h"
#include "../biorand/capi.h"
#include "../src/host/menu_layout.h"
#include "../src/host/lang.h"
#include "../src/host/lobby.h"
#include "../src/host/fileio.h"
#include "../src/host/bindings.h"
#include "../src/host/textgrid.h"
#include "../src/host/brn_ui.h"
#include "ui_case.h"
#include "lobby_pick.h"
#include "../src/host/catalog.h"
#include "../src/host/actors.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <stdint.h>

extern ADV_WORK AdvWork;
void host_log(const char* fmt, ...);
void pc_ui_rect(float x0, float y0, float x1, float y1, unsigned int argb, float z);
void pc_title_word_br(float cx, float y, unsigned int col, unsigned int shadow);   /* lobby_glue.c: BIORAND in plate letters */
void voices_cache_path(char* p, size_t n, const char* name);                       /* teleport.c: <save_dir>/name */
uint64_t SDL_GetTicks(void);
_Bool SDL_CreateDirectory(const char* path);
int  pc_ui_text_wrap(float x, float y, float w, const char* s, float sc, unsigned int argb, int max_lines);
int  pc_item_icons(int user, int on);      /* trade_glue.c */
void rec_open_folder(const char* path);   /* gs/gpu_probe.c: a file or folder in the system's program for it */
void settings_save_later(void);
int  pc_newgame_difficulty(int set);   /* host.c: GAME SETUP's difficulty (-1: read) */
void pc_ui_dialog(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                  const char* b0, const char* b1, int sel, int glyphs);   /* options_glue.c */
int  pc_ui_dialog_hit(float y1, const char* b0, const char* b1, int glyphs, float x, float y);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);

static const char definition[] = {
#include "brn_options.inc"
};
static const char preset_text[] = {
#include "brn_presets.inc"
};

#define SEED_MAX 0x7FFFFFFF
#define CFG_FILE "biorand-native.json"
#define HEAD_MAX 48

#define ICON_USER 32     /* pc_item_icons (1 trade .. 16 menu_glue.c) */

#define N_(s) s   /* (translated where it is shown; ctest menu_tr reads them) */

static struct Brn {
    BrnDef def;
    int v[BRN_ITEMS];
    int seed;
    int all;         /* Everything is shown, not the Simple view */
    int dirty;       /* frames until the file is written (a slider dragged or held changes every frame) */
    int pasting;     /* PASTE RUN CODE asked the clipboard (lobby_io.c) */
    char msg[700];   /* the generator's dialog: why it failed */
    char got[1400];  /* ... what the generator said: the run's folder, or why not */
    /* the screen */
    CaseUi ui;
    BuRow lay[BU_ROWS];
    unsigned char keep[BRN_ITEMS];   /* changed on this visit of the tab: its row stays in the Simple view */
    int tab[BT_COUNT];               /* the tabs shown: BT_* */
    int view;                        /* VW_* */
    int typing;                      /* TY_*: the character grid is up */
    int need;                        /* the option the "needs" question is about */
    char dir[1100];                  /* the profiles' folder */
    char names[PROF_MAX][PROF_NAME], prof[PROF_NAME], as[PROF_NAME];   /* prof: the one opened; as: the name to save under */
    int nprof, w[BRN_ITEMS], bad, left;   /* w: the opened profile's options; bad, left: prof_load's answer */
    BjNode* presets;                 /* the ready-made profiles (cvx_presets.json) */
    int preset;                      /* the opened profile is this one of them (+ 1), 0: one of the player's files */
    uint64_t listed;                 /* when the folder was read */
    BuModels models[2];              /* the characters', the enemies' selector */
    PickList page;                   /* the model page (lobby_pick.h): of option picking */
    PickRow entry[BRN_LOOK_MODELS + 16];
    int picking;
    BrnSet pool;
} *b;

/* ---------------------------------------------------------------- the file */
static int fill(FILE* f, void* ud) { return fputs((const char*)ud, f) < 0 ? -1 : 0; }
static void save(void)
{
    char path[1100], *out;
    int n;
    if (!b || !(out = malloc(BRN_CFG_MAX + 80))) return;   /* (too large for a stack) */
    b->dirty = 0;
    n = snprintf(out, 72, "{\"seed\":%d,%s\"config\":", b->seed, b->all ? "\"everything\":true," : "");
    if (brn_cfg_write(&b->def, b->v, out + n, BRN_CFG_MAX) >= 0) {
        strcat(out + n, "}\n");
        voices_cache_path(path, sizeof(path), CFG_FILE);
        if (pc_save_file(path, "wb", fill, out)) host_log("biorand: cannot write %s\n", path);
    }
    free(out);
}
static int new_seed(void)
{
    static uint32_t x;
    x = x * 1664525u + 1013904223u + (uint32_t)time(NULL) * 2654435761u + (uint32_t)SDL_GetTicks();
    return (int)((x ^ x >> 15) & SEED_MAX);
}
static void load(void)
{
    char path[1100], err[96];
    char* text = NULL;
    long n = 0;
    FILE* f;
    BjNode* root = NULL;
    int seed;
    brn_cfg_defaults(&b->def, b->v);
    b->seed = new_seed();
    voices_cache_path(path, sizeof(path), CFG_FILE);
    if ((f = pc_fopen(path, "rb"))) {
        if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && n < (1 << 20) && !fseek(f, 0, SEEK_SET) && (text = malloc((size_t)n))
            && fread(text, 1, (size_t)n, f) == (size_t)n)
            root = bj_parse(text, (size_t)n, err, sizeof(err));
        else n = 0;
        fclose(f);
        free(text);
        if (!root) host_log("biorand: %s not read (%s), the defaults\n", path, n ? err : "unreadable");
    }
    if (root) {
        const BjNode* all = bj_get(root, "everything");
        brn_cfg_read(&b->def, bj_get(root, "config"), b->v);
        bu_order(&b->def, b->v);
        bu_gate(&b->def, b->v);
        b->all = all && all->type == BJ_BOOL && all->b;
        if (!bj_fixed(bj_get(root, "seed"), 1, &seed) && seed >= 0) b->seed = seed;
        bj_free(root);
    } else save();
}

/* ---------------------------------------------------------------- the definition and the values (the screen's, or GAME
   SETUP's dialog alone) */
static int state_open(void)
{
    char err[160];
    if (!(b = calloc(1, sizeof(*b)))) return 0;
    if (brn_def_load(&b->def, definition, sizeof(definition) - 1, err, sizeof(err))) {   /* (ctest brn_config loads the same file) */
        host_log("biorand: the option definition does not load: %s\n", err);
        b->def.n = 0;
    }
    if (!(b->presets = bj_parse(preset_text, sizeof(preset_text) - 1, err, sizeof(err)))) host_log("biorand: the ready-made profiles do not load: %s\n", err);   /* (ctest brn_ui reads them) */
    bu_dev = g_dev_tools;
    load();
    return 1;
}
static void state_close(void)
{
    brn_def_free(&b->def);
    bj_free(b->presets);
    free(b);
    b = NULL;
}

/* ---------------------------------------------------------------- GENERATE: the generator's dialog
   (host/brn.c runs it; the dialog shows its step, CANCEL stops it, a failure says why) */
#define BOX_X0 112.0f   /* RETURN TO TITLE's box (options_glue.c pc_ui_dialog) */
#define BOX_X1 528.0f
#define Z_BOX 0.303f
#define Z_BAR 0.32f
#define Z_FILL 0.33f
static struct {
    int on, d, own, cancelling, failed;   /* own: b is the dialog's (GAME SETUP), not the screen's */
    unsigned seed;
    char code[BRN_CODE_MAX];     /* the run being made (runs.ini) */
    MouseTake mt;
} fl;

static void flow_begin(int d)
{
    char* cfg = malloc(BRN_CFG_MAX);
    if (d >= 0) bu_gate(&b->def, b->v);   /* (every new run passes here; a save's, d < 0, is made as it was) */
    fl.on = 1, fl.d = d, fl.cancelling = fl.failed = 0;
    fl.seed = (unsigned)b->seed;
    if (brn_code_write(&b->def, fl.seed, b->v, BRN_GENERATOR_VERSION, fl.code, sizeof(fl.code)) < 0) fl.code[0] = 0;
    if (!cfg || brn_cfg_write(&b->def, b->v, cfg, BRN_CFG_MAX) < 0 || !brn_gen_start(fl.seed, cfg)) {
        brn_gen_poll(NULL, b->got, sizeof(b->got));
        tr_snprintf(b->msg, sizeof(b->msg), tr("The BioRand generator could not be loaded (%s). Reinstall the game."), b->got);
        fl.failed = 1;
    }
    free(cfg);
    CallSystemSe(0, 3);
}

/* once per frame while it is up: 0 on, 1 over (back), 2 the game starts (sys->gm_mode set, the run is this game's) */
static int flow_frame(void)
{
    ADV_WORK* ap = &AdvWork;
    unsigned int press = Pad[ap->PortId].press, ok = AdvGetOkButton() | 0x800 /* START */, cancel = AdvGetCancelButton();
    char head[64], line[192], *m = b->got;
    float y0, y1, f;
    int stage = 0, st = fl.failed ? BRN_FAILED : brn_gen_poll(&stage, m, sizeof(b->got)), hit;
    const char* btn = st == BRN_BUSY ? "CANCEL" : "OK";
    menu_mouse_take(&fl.mt);
    StopAdvScreenSaver(0);   /* (generating is no idle screen) */
    if (st == BRN_DONE && !fl.cancelling) {
        fl.on = 0;
        brn_play(m);
        brn_runs_note(fl.code);
        if (fl.d < 0) {   /* a save's run (pc_brn_regen): the save loads now */
            host_log("biorand: the run of a run code: %s\n", m);
            return 2;
        }
        sys->gm_mode = fl.d;
        host_log("biorand: the game starts with run %s, difficulty %d\n", m, fl.d);
        return 2;
    }
    if (st == BRN_STOPPED || st == BRN_IDLE || st == BRN_DONE) { fl.on = 0; return 1; }   /* (done: cancelled at its last moment) */
    if (st == BRN_FAILED && !fl.failed) {
        tr_snprintf(b->msg, sizeof(b->msg), tr("BioRand could not generate this game: %s"), m);
        fl.failed = 1;
    }
    if (st == BRN_BUSY) {
        snprintf(head, sizeof(head), "%s", tr("BIORAND - GENERATING SEED"));   /* (the seed on a line of its own: it overran) */
        /* the step's name (capi.h BRN_ST_*) and dots that cycle . .. ... so a long step (the room files: ~10 s on a
           tablet) visibly still runs */
        static const char* const names[BRN_ST_COUNT] = { "Preparing", "Reading the disc", "Start inventory", "Doors", "Locks",
                                                         "Key items", "Items", "Enemies and characters", "Writing room files" };
        char step[64];
        snprintf(step, sizeof(step), tr("Step %d of %d"), stage + 1, BRN_ST_COUNT);
        int dots = (int)(SDL_GetTicks() / 400 % 3) + 1;
        if (fl.cancelling) snprintf(line, sizeof(line), "%u\n%s", (unsigned)fl.seed, tr("Cancelling..."));
        else snprintf(line, sizeof(line), "%u\n%s - %s%.*s%.*s", (unsigned)fl.seed, step,
                      tr(names[stage >= 0 && stage < BRN_ST_COUNT ? stage : 0]), dots, "...", 3 - dots, "   ");   /* (padded: the centred line keeps its place) */
        pc_ui_dialog_place(head, line, 0.55f, 3, 30, &y0, &y1);
        pc_ui_dialog(y0, y1, Z_BOX, head, line, 0.55f, 0xFFC0C0C0, 3, btn, NULL, 0, 0);
        f = (float)stage / BRN_ST_COUNT;   /* the done part and the rest (as the legacy screen's bar) */
        {
            float x = BOX_X0 + 20 + (BOX_X1 - BOX_X0 - 40) * f, yb = y1 - 73.5f;   /* (under the text however many lines it took) */
            if (f > 0) pc_ui_rect(BOX_X0 + 20, yb, x, yb + 12, 0xFFFFE080, Z_FILL);
            if (f < 1) pc_ui_rect(x, yb, BOX_X1 - 20, yb + 12, 0xFF303038, Z_BAR);
        }
    } else {
        pc_ui_dialog_place(NULL, b->msg, 0.55f, 8, 0, &y0, &y1);   /* (the reason and where its log is: a long path) */
        pc_ui_dialog(y0, y1, Z_BOX, NULL, b->msg, 0.55f, 0xFFFFC060, 8, btn, NULL, 0, 0);
    }
    hit = pc_ui_dialog_hit(y1, btn, NULL, 0, fl.mt.x, fl.mt.y);
    if ((press & (ok | cancel)) || (fl.mt.left && hit >= 0) || fl.mt.right) {
        if (st != BRN_BUSY) { CallSystemSe(0, 3); fl.on = 0; return 1; }
        if (!fl.cancelling) { brn_gen_cancel(); fl.cancelling = 1; CallSystemSe(0, 0); }
    }
    return 0;
}

/* GAME SETUP's START GAME with Game Type BioRand (setup_glue.c): the dialog alone over its screen, with the seed and the
   options EXTRA > BIORAND keeps; then pc_brn_flow once per frame (as flow_frame) */
void pc_brn_flow_open(int d)
{
    if (!b && !state_open()) return;
    fl.own = 1;
    flow_begin(d);
}
void pc_brn_flow_close(void)   /* GAME SETUP closes under it (a soft reset): the generation stops */
{
    if (fl.on) brn_gen_cancel();
    fl.on = 0;
    if (fl.own) { fl.own = 0; state_close(); }
}
int pc_brn_flow(void)
{
    int r = fl.on ? flow_frame() : 1;
    if (r && fl.own) { fl.own = 0; state_close(); }
    return r;
}

/* a save's run that is gone (biorand_glue.c pc_biorand_save_accept): made again from its run code under the same dialog
   (pc_brn_flow: 2, this game plays it). go 0: only whether this version can. 0: it cannot (ver: the generator version
   that made it, "" the code does not read) */
int pc_brn_regen(const char* code, int go, char* ver, int vern)
{
    unsigned seed = 0;
    int r;
    ver[0] = 0;
    if (b || !state_open()) return 0;   /* (the title's screens are closed when a save is loaded) */
    r = brn_code_read(&b->def, code, BRN_GENERATOR_VERSION, &seed, b->v, ver, (size_t)vern);
    if (r || !go) { state_close(); return !r; }
    b->seed = (int)seed;   /* (this dialog's only: the user's biorand-native.json stays) */
    fl.own = 1;
    flow_begin(-1);
    return 1;
}

/* a run code with the lock randomizer on, which this game does not offer (bu_dev): not to be pasted, a game without the
   locks would be another one than its owner's */
static int code_locks(const char* code)
{
    int v[BRN_ITEMS];
    unsigned seed;
    return !brn_code_read(&b->def, code, BRN_GENERATOR_VERSION, &seed, v, NULL, 0) && bu_gate(&b->def, v);
}
int pc_brn_code_locks(const char* code)   /* (the lobby's guest, lobby_glue.c) */
{
    int r;
    if (b || !state_open()) return 0;
    r = code_locks(code);
    state_close();
    return r;
}

/* ---------------------------------------------------------------- the screen */
enum { VW_TAB, VW_PROF /* one profile */, VW_LOAD /* what loading it changes */ };
enum { TY_NONE, TY_SEED, TY_SAVE, TY_RENAME };
enum { ASK_NEED = 1, ASK_RESET, ASK_SAVE /* over a profile of that name */, ASK_DELETE, ASK_NOTICE };
enum { ID_SEED = 1, ID_NEWSEED, ID_DIFF, ID_GO, ID_SHOWN, ID_RESET, ID_SAVE, ID_FOLDER, ID_COPY, ID_PASTE, ID_HINTS,
       ID_MORE, ID_LOAD, ID_OVER, ID_RENAME, ID_DELETE, ID_USE, ID_ALLCAST, ID_ALLFOES, ID_PROF = 100 /* + the profile */,
       ID_PRESET = 200 /* + the ready-made one */, ID_OPT = 1000 /* + the option */ };
static const char* const tab_name[BT_COUNT] = { N_("RUN"), N_("DOORS"), N_("ITEMS"), N_("STARTING GEAR"), N_("ENEMIES"), N_("CHARACTERS"), N_("OTHER"), N_("CHANGES") };
static const char* const diff_name[3] = { N_("Normal"), N_("Easy"), N_("Very Easy") };

static int icons;    /* the item icons are loaded */
static int tab(void) { return b->tab[b->ui.cur]; }
static int difficulty(void) { int d = pc_newgame_difficulty(-1); return d >= 0 && d < 3 ? d : 0; }

static const char* upper(char* out, size_t n, const char* s)   /* ASCII capitals (the keys are English) */
{
    size_t i;
    for (i = 0; s[i] && i < n - 1; i++) out[i] = (char)toupper((unsigned char)s[i]);
    out[i] = 0;
    return out;
}

/* ---- values
   A looks/ option (a model) is chosen on the model page (pick_open), a list of models from a profile reads "%d models".
   Original: the game's own look, whatever GAME SETUP says ("default" is no value of these rows: brn_config.c pool_add) */
static const char* const look_name[] = { N_("Original"), N_("Original"), N_("Random") };   /* (BRN_LOOK_DEFAULT ..) */
static const char* model_val(int item, int v, char* buf, int n)
{
    BrnSet s;
    const BrnLook* l = brn_cfg_look(&b->def.item[item], v);
    if (!bu_is_pool(&b->def, item)) {
        if (l->kind == BRN_LOOK_MODEL) return brn_look_name(l->num, buf, (size_t)n);
        if (l->kind <= BRN_LOOK_RANDOM) { tr_snprintf(buf, (size_t)n, "%s", tr(look_name[l->kind])); return buf; }
    }
    tr_snprintf(buf, (size_t)n, tr("%d models"), bu_pool(&b->def, item, v, &s));
    return buf;
}
static int is_monsters(int item) { return !strcmp(b->def.item[item].id, "cast/monsters"); }   /* a switch that reads as the others there */
static const char* val(int item, int v, char* buf, int n)
{
    char t[64];
    const BrnItem* it = &b->def.item[item];
    if (it->type == BRN_MODEL) return model_val(item, v, buf, n);
    if (is_monsters(item)) { tr_snprintf(buf, (size_t)n, "%s", tr(look_name[v ? BRN_LOOK_RANDOM : 0])); return buf; }
    brn_cfg_text(it, v, t, sizeof(t));
    tr_snprintf(buf, (size_t)n, "%s", it->type == BRN_SWITCH || it->type == BRN_DROPDOWN ? tr(t) : t);
    return buf;
}
static const char* def_val(int item, char* buf, int n)   /* "Default 4" */
{
    char t[72];
    val(item, b->def.item[item].def, t, sizeof(t));
    tr_snprintf(buf, (size_t)n, tr("Default %s"), t);
    return buf;
}
static const char* row_val(const BuRow* r, const int* v, char* buf, int n)   /* a pair: "1 - 15" */
{
    char x[2][64];
    if (r->kind != BU_PAIR) return val(r->item[0], v[r->item[0]], buf, n);
    tr_snprintf(buf, (size_t)n, "%s - %s", val(r->item[0], v[r->item[0]], x[0], 64), val(r->item[1], v[r->item[1]], x[1], 64));
    return buf;
}
/* the switch an option needs and that is off (the first one up its chain: the doors, the items), -1 none */
static int need_of(int i)
{
    for (int n = 0; n < 4 && i >= 0 && b->def.item[i].needs; n++)
        if ((i = brn_def_find(&b->def, b->def.item[i].needs)) >= 0 && !b->v[i]) return i;
    return -1;
}
static int differs(const BuRow* r, const int* x, const int* y)   /* y NULL: the defaults */
{
    for (int c = 0; c < BU_COLS; c++) if (r->item[c] >= 0 && x[r->item[c]] != (y ? y[r->item[c]] : b->def.item[r->item[c]].def)) return 1;
    return 0;
}
static void touched(int item)
{
    b->keep[item] = 1;
    b->dirty = 20;
    if (b->ui.drag != 1) host_log("biorand: %s = %d\n", b->def.item[item].id, b->v[item]);
}
static int put(int item, int v)   /* 1 it changed */
{
    if (!bu_set(&b->def, b->v, item, v)) return 0;
    touched(item);
    return 1;
}

/* ---- the rows */
static void head(const char* key, const char* value)
{
    char t[96];
    CaseRow* r = case_row(&b->ui, CK_HEAD, -1, tr(upper(t, sizeof(t), key)));
    if (value) tr_snprintf(r->value, sizeof(r->value), "%s", value);
}
/* "Other Characters", "Enemy Models" (brn_ui.h BuModels): what stands below them */
static const char* const choice_name[] = { N_("Original"), N_("Random"), N_("Choose Individually") };   /* (BU_ORIGINAL ..) */
static int group_of(int id) { return id == ID_ALLCAST ? 1 : id == ID_ALLFOES ? 2 : 0; }
static const char* group_name(int group) { return tr(group == 1 ? N_("Other Characters") : N_("Enemy Models")); }
static int choice(int group) { return bu_choice(&b->def, b->v, &b->models[group - 1], group); }
static void choose(int group, int to)
{
    bu_choose(&b->def, b->v, &b->models[group - 1], group, to);
    b->dirty = 20;
    host_log("biorand: %s: %s\n", group == 1 ? "other characters" : "enemy models", choice_name[to]);
}
static void loaded(void) { memset(b->models, 0, sizeof(b->models)); }   /* other values: the selectors follow them */
static void choice_row(int group)
{
    CaseRow* r = case_row(&b->ui, CK_CHOICE, group == 1 ? ID_ALLCAST : ID_ALLFOES, group_name(group));
    int k = choice(group);
    tr_snprintf(r->value, sizeof(r->value), "%s", tr(choice_name[k]));
    r->changed = k != BU_ORIGINAL;
}
static float frac(int item, int v) { int n = b->def.item[item].count; return n > 1 ? (float)v / (n - 1) : 0; }

static void option_row(const BuRow* r, const int* share)
{
    int i = r->item[0], num;
    CaseRow* c;
    if (r->kind == BU_HEAD) {   /* the item rates': what they come to together */
        char t[72] = "";
        int sum = 0, rates = 0;
        for (const BuRow* k = r + 1; k < b->lay + BU_ROWS && k->kind == BU_OPT && tab() == BT_ITEMS; k++) if (share[k->item[0]] >= 0) { sum += share[k->item[0]]; rates = 1; }
        if (rates) tr_snprintf(t, sizeof(t), tr("%d of 100 pickups"), (sum + 5) / 10);
        head(r->text, t);
        return;
    }
    if (r->kind == BU_TABLE_HEAD) {
        char t[96];
        c = case_row(&b->ui, CK_COLS, -1, tr(upper(t, sizeof(t), r->text)));
        for (int k = 0; k < BU_COLS; k++) tr_snprintf(c->col[k], sizeof(c->col[k]), "%s", tr(bu_columns[k]));
        return;
    }
    if (r->kind == BU_TABLE) {
        for (i = -1, num = 0; num < BU_COLS; num++) if (i < 0) i = r->item[num];
        c = case_row(&b->ui, CK_CHECKS, ID_OPT + i, tr(r->text));
        for (int k = 0; k < BU_COLS; k++) if (r->item[k] >= 0) {
            c->on[k] = b->v[r->item[k]];
            if (need_of(r->item[k]) >= 0 || bu_idle(&b->def, b->v, r->item[k]) != NULL) c->locked |= 1 << k;
        }
        c->icon = icons ? bu_icon(&b->def, i) : 0;
        c->changed = differs(r, b->v, NULL);
        return;
    }
    num = b->def.item[i].type == BRN_RANGE || b->def.item[i].type == BRN_PERCENT;
    c = case_row(&b->ui, r->kind == BU_PAIR ? CK_RANGE : num ? CK_SLIDER : b->def.item[i].type == BRN_MODEL ? CK_ACTION : CK_CHOICE, ID_OPT + i, tr(r->text));
    c->locked = need_of(i) >= 0 || bu_idle(&b->def, b->v, i) != NULL;
    c->changed = differs(r, b->v, NULL);
    c->icon = icons && tab() == BT_ITEMS ? bu_icon(&b->def, i) : 0;
    c->no_ok = c->kind == CK_SLIDER;
    val(i, b->v[i], c->value, sizeof(c->value));
    for (int k = 0; num && k < 2 && r->item[k] >= 0; k++) {
        c->f[k] = frac(r->item[k], b->v[r->item[k]]);
        c->def[k] = frac(r->item[k], b->def.item[r->item[k]].def);
        val(r->item[k], b->v[r->item[k]], c->end[k], sizeof(c->end[k]));
    }
    if (r->kind == BU_OPT && share[i] >= 0) snprintf(c->share, sizeof(c->share), "%d.%d%%", share[i] / 10, share[i] % 10);
}

static CaseRow* action(int id, const char* label)
{
    CaseRow* r = case_row(&b->ui, CK_ACTION, id, label);
    r->wide = 1;
    return r;
}

/* the options x and y (NULL: the defaults) have differently, a row for each: "y -> x"; add 0 only counts them. A
   group of models that is all Original or all Random in x is one row, its selector's */
static int diff_rows(const int* x, const int* y, int add)
{
    static int def[BRN_ITEMS];
    int n = 0, one[2] = { bu_kind(&b->def, x, 1) != BU_SINGLY, bu_kind(&b->def, x, 2) != BU_SINGLY };   /* (2: its row is there) */
    if (!y) { brn_cfg_defaults(&b->def, def); y = def; }
    for (int t = BT_DOORS; t < BT_CHANGES; t++)
        for (int i = 0, first = 1; i < b->def.n; i++) {
            BuRow r;
            CaseRow* c;
            int g = bu_models_of(&b->def, i, 1) ? 1 : bu_models_of(&b->def, i, 2) ? 2 : 0;
            if (bu_tab_of(&b->def, i) != t || bu_gated(&b->def, i) || bu_describe(&b->def, i, &r) || !differs(&r, x, y)) continue;
            if (g && one[g - 1] && one[g - 1]++ > 1) continue;
            n++;
            if (!add) continue;
            if (first) head(tab_name[t], NULL);
            first = 0;
            if (g && one[g - 1]) {
                c = case_row(&b->ui, CK_DIFF, g == 1 ? ID_ALLCAST : ID_ALLFOES, group_name(g));
                tr_snprintf(c->old, sizeof(c->old), "%s", tr(choice_name[bu_kind(&b->def, y, g)]));
                tr_snprintf(c->value, sizeof(c->value), "%s", tr(choice_name[bu_kind(&b->def, x, g)]));
                c->no_ok = b->view == VW_LOAD;
                continue;
            }
            c = case_row(&b->ui, CK_DIFF, ID_OPT + i, tr(r.text));
            if (r.suffix) tr_snprintf(c->suffix, sizeof(c->suffix), "%s", tr(r.suffix));
            row_val(&r, y, c->old, sizeof(c->old));
            row_val(&r, x, c->value, sizeof(c->value));
            c->no_ok = b->view == VW_LOAD;
        }
    return n;
}

static const char* preset(int i, const char* key) { const char* s = bj_str(bj_get(bj_at(b->presets, i), key)); return s ? tr(s) : ""; }   /* its "name", its "description" (ctest menu_tr reads the file) */

static int hidden;   /* the rows the Simple view leaves out of this tab */
static int nlay;     /* the option rows (b->lay) */
static void build(void)
{
    CaseUi* c = &b->ui;
    int page = b->view ? BT_COUNT + b->view - 1 : tab(), share[BRN_ITEMS], n;
    char t[96];
    CaseRow* r;
    if (c->page != page) { case_page(c, page); memset(b->keep, 0, sizeof(b->keep)); }
    for (int i = 0; i < c->tabs; i++) {
        tr_snprintf(c->tab[i], sizeof(c->tab[i]), "%s", tr(tab_name[b->tab[i]]));
        if (b->tab[i] == BT_CHANGES && (n = diff_rows(b->v, NULL, 0))) tr_snprintf(c->tab[i], sizeof(c->tab[i]), "%s (%d)", tr(tab_name[BT_CHANGES]), n);
    }
    hidden = nlay = 0;
    case_rows(c);
    if (b->view == VW_PROF) {
        tr_snprintf(case_row(c, CK_HEAD, -1, b->prof)->value, sizeof(r->value), "%s", tr("Profile"));
        action(ID_LOAD, tr("LOAD"))->locked = b->bad != 0;
        action(ID_OVER, tr("OVERWRITE"));
        action(ID_RENAME, tr("RENAME"));
        action(ID_DELETE, tr("DELETE"));
    } else if (b->view == VW_LOAD) {
        action(ID_USE, tr("USE THESE OPTIONS"));
        diff_rows(b->w, b->v, 1);
    } else if (page == BT_RUN) {
        head("SEED", NULL);
        r = case_row(c, CK_ACTION, ID_SEED, tr("Seed"));
        snprintf(r->value, sizeof(r->value), "%d", b->seed);
        action(ID_NEWSEED, tr("RANDOM SEED"));
        r = case_row(c, CK_CHOICE, ID_DIFF, tr("Difficulty"));
        tr_snprintf(r->value, sizeof(r->value), "%s", tr(diff_name[difficulty()]));
        action(ID_GO, tr("GENERATE"));
        head(N_("OPTIONS"), NULL);
        r = case_row(c, CK_CHOICE, ID_SHOWN, tr("Options Shown"));
        tr_snprintf(r->value, sizeof(r->value), "%s", tr(b->all ? N_("Everything") : N_("Simple")));
        action(ID_RESET, tr("RESET ALL OPTIONS"));
        head(N_("READY-MADE PROFILES"), NULL);
        for (int i = 0; b->presets && i < b->presets->n; i++) action(ID_PRESET + i, preset(i, "name"));
        head(N_("PROFILES"), NULL);
        action(ID_SAVE, tr("SAVE OPTIONS AS..."));
        for (int i = 0; i < b->nprof; i++) action(ID_PROF + i, b->names[i]);
#ifndef RECVX_MOBILE
        action(ID_FOLDER, tr("OPEN PROFILE FOLDER"));
#endif
        head("RUN CODE AND HINTS", NULL);
        action(ID_COPY, tr("COPY RUN CODE"));
        action(ID_PASTE, tr("PASTE RUN CODE"));
        action(ID_HINTS, tr("EXPORT HINT SHEET"));
    } else if (page == BT_CHANGES) {
        if (diff_rows(b->v, NULL, 0)) action(ID_RESET, tr("RESET ALL OPTIONS"));
        diff_rows(b->v, NULL, 1);
    } else {
        nlay = bu_layout(&b->def, page, b->all, b->v, b->keep, b->lay, &hidden);
        if (page == BT_CAST || page == BT_ENEMIES) {
            int g = page == BT_CAST ? 1 : 2;
            nlay = bu_shown(&b->def, b->v, g, choice(g), b->lay, nlay);
        }
        bu_shares(&b->def, b->v, share);
        if (nlay < BU_ROWS) b->lay[nlay].kind = BU_HEAD;   /* (option_row's sums end here) */
        for (int i = 0; i < nlay; i++)
            if (b->lay[i].kind == BU_SELECT) choice_row(page == BT_CAST ? 1 : 2);
            else option_row(&b->lay[i], share);
        if (hidden) {
            tr_snprintf(t, sizeof(t), tr("SHOW %d MORE OPTIONS"), hidden);
            action(ID_MORE, t);
        }
    }
    case_done(c);
}

/* the option under the cursor: its row, and the one of its items the marked end or column is; NULL no option */
static const BuRow* option_at(int* item)
{
    static BuRow d;
    const CaseRow* c = case_at(&b->ui);
    const BuRow* r = &d;
    if (c->id < ID_OPT || c->id - ID_OPT >= b->def.n) return NULL;
    bu_describe(&b->def, c->id - ID_OPT, &d);
    for (int i = 0; i < nlay && c->kind != CK_DIFF; i++)   /* (a table's row goes by its first box) */
        for (int k = 0; k < BU_COLS && b->lay[i].kind != BU_HEAD && b->lay[i].kind != BU_TABLE_HEAD; k++)
            if (b->lay[i].item[k] >= 0) { if (b->lay[i].item[k] == c->id - ID_OPT) r = &b->lay[i]; break; }
    if (r->kind == BU_TABLE) {
        for (int k = 0; k < BU_COLS && r->item[b->ui.col] < 0; k++) b->ui.col = (b->ui.col + 1) % BU_COLS;
        *item = r->item[b->ui.col];
    } else *item = r->item[r->kind == BU_PAIR ? b->ui.end : 0];
    return r;
}

/* ---- the panel */
static void run_panel(CasePanel* p, int id)
{
    static const struct { int id; const char* text; } help[] = {
        { ID_SEED, N_("The same seed with the same options makes the same game. Confirm: type a number.") },
        { ID_NEWSEED, N_("Pick a new seed.") },
        { ID_DIFF, N_("The difficulty of the game GENERATE starts (GAME SETUP's).") },
        { ID_GO, N_("Build the randomized game from your game disc with this seed and these options, then start it.") },
        { ID_SHOWN, N_("Simple leaves out the options you rarely need. One you have changed is always shown.") },
        { ID_RESET, N_("Set every option back to its default. The seed stays.") },
        { ID_SAVE, N_("Keep the options you have now under a name, to load them again later. The seed is not part of a profile.") },
        { ID_FOLDER, N_("Open the folder with your profiles. A profile somebody gave you goes in there.") },
        { ID_COPY, N_("Copy this seed and these options as one line. A co-op partner pastes it to make the same game.") },
        { ID_PASTE, N_("Take the seed and the options from a copied run code.") },
        { ID_HINTS, N_("A page with hints for the game generated with this seed and these options, saved in the save folder. What it gives away stays folded until you open it.") },
        { ID_MORE, N_("Show the options that Simple leaves out.") },
        { ID_LOAD, N_("Use this profile's options. You see first what they change.") },
        { ID_OVER, N_("Replace this profile's options with the ones you have now.") },
        { ID_RENAME, N_("Give this profile another name.") },
        { ID_DELETE, N_("Delete this profile's file.") },
        { ID_USE, N_("Your options become the profile's. The seed stays.") },
        { ID_ALLCAST, N_("Everyone you do not play as, and the monsters of the cutscenes. Original: as in the original game. Random: each gets a random model. Choose Individually: a row for each.") },
        { ID_ALLFOES, N_("Original, random models, or a row for each enemy. Only the look changes; moves, hits and sounds stay. Creatures not shaped like a person (dogs, spiders, bats) cannot be changed.") },
    };
    int n;
    tr_snprintf(p->title, sizeof(p->title), "%s", case_at(&b->ui)->label);
    for (size_t k = 0; k < sizeof(help) / sizeof(help[0]); k++) if (help[k].id == id) tr_snprintf(p->text, sizeof(p->text), "%s", tr(help[k].text));
    if (id >= ID_PROF && id < ID_PROF + PROF_MAX) tr_snprintf(p->text, sizeof(p->text), "%s", tr("A saved profile: load, overwrite, rename or delete it."));
    if (id >= ID_PRESET && id < ID_OPT) {
        const char *d = preset(id - ID_PRESET, "description"), *t = tr("Change what you like afterwards and save it under your own name.");
        int rtl = lang_rtl(d);   /* (Arabic is in display order: what is read first stands last) */
        tr_snprintf(p->text, sizeof(p->text), "%s %s", rtl ? t : d, rtl ? d : t);
    }
    if (id == ID_USE) {
        n = diff_rows(b->w, b->v, 0);
        tr_snprintf(p->line[0], sizeof(p->line[0]), tr("Options changed: %d"), n);
        if (b->left) tr_snprintf(p->line[1], sizeof(p->line[1]), tr("Not known here, left out: %d"), b->left);
    }
    if ((n = group_of(id))) {
        int k = bu_kind(&b->def, b->v, n), diff = case_at(&b->ui)->kind == CK_DIFF;
        if (diff) tr_snprintf(p->line[0], sizeof(p->line[0]), tr("Now: %s"), tr(choice_name[k]));
        if (diff && b->view == VW_LOAD) tr_snprintf(p->line[1], sizeof(p->line[1]), tr("Profile: %s"), tr(choice_name[bu_kind(&b->def, b->w, n)]));
        else tr_snprintf(p->line[diff], sizeof(p->line[diff]), tr("Default %s"), tr(choice_name[BU_ORIGINAL]));
        if (diff && !b->view) snprintf(p->ok, sizeof(p->ok), "%s", N_("Reset"));
        p->def = !diff;
    }
    if (id == ID_LOAD && b->bad) tr_snprintf(p->why, sizeof(p->why), "%s", tr(b->bad == -1 ? N_("This file cannot be read.") : b->bad == -2 ? N_("This file is too large for a profile.") :
                                                                             N_("This file is damaged or no profile.")));
    if (id == -1 && tab() == BT_CHANGES) {   /* no row at all */
        tr_snprintf(p->title, sizeof(p->title), "%s", tr("CHANGES"));
        tr_snprintf(p->text, sizeof(p->text), "%s", tr("Every option is at its default. What you change is listed here."));
    }
    if (case_at(&b->ui)->kind == CK_ACTION && !(id == ID_LOAD && b->bad)) snprintf(p->ok, sizeof(p->ok), "%s", N_("Select"));
}

static void option_panel(CasePanel* p, const BuRow* r, int item)
{
    static const char* const word[2] = { N_("Min"), N_("Max") };
    const BrnItem* it = &b->def.item[item];
    const CaseRow* c = case_at(&b->ui);
    char x[160];
    BrnSet pool;
    int share[BRN_ITEMS], need = need_of(item), diff = c->kind == CK_DIFF;
    const char* sub = r->kind == BU_TABLE ? bu_columns[b->ui.col] : r->suffix;
    tr_snprintf(p->title, sizeof(p->title), "%s", tr(r->text));
    if (sub) tr_snprintf(p->sub, sizeof(p->sub), "%s", tr(sub));
    tr_snprintf(p->text, sizeof(p->text), "%s", tr(it->desc));
    p->icon = icons ? bu_icon(&b->def, item) : 0;
    if (diff) {
        if (b->view == VW_LOAD) {
            tr_snprintf(p->line[0], sizeof(p->line[0]), tr("Now: %s"), row_val(r, b->v, x, sizeof(x)));
            tr_snprintf(p->line[1], sizeof(p->line[1]), tr("Profile: %s"), row_val(r, b->w, x, sizeof(x)));
        } else {
            tr_snprintf(p->line[0], sizeof(p->line[0]), tr("Now: %s"), row_val(r, b->v, x, sizeof(x)));
            if (r->kind == BU_PAIR) {
                int def[BRN_ITEMS];
                brn_cfg_defaults(&b->def, def);
                tr_snprintf(p->line[1], sizeof(p->line[1]), tr("Default %s"), row_val(r, def, x, sizeof(x)));
            } else def_val(item, p->line[1], sizeof(p->line[1]));
            snprintf(p->ok, sizeof(p->ok), "%s", N_("Reset"));
        }
        return;
    }
    p->def = 1;
    if (r->kind == BU_PAIR) {
        p->mark = b->ui.end;
        for (int k = 0; k < 2; k++) {
            tr_snprintf(p->line[k], sizeof(p->line[k]), "%s %s (%s)", tr_ctx(word[k], "range"), c->end[k], def_val(r->item[k], x, sizeof(x)));
        }
        snprintf(p->ok, sizeof(p->ok), "%s", b->ui.end ? N_("Switch to Min") : N_("Switch to Max"));
        snprintf(p->change, sizeof(p->change), "%s", b->ui.end ? N_("Change Max") : N_("Change Min"));
    } else {
        def_val(item, p->line[0], sizeof(p->line[0]));
        if (c->kind == CK_SLIDER) snprintf(p->change, sizeof(p->change), "%s", N_("Change"));
        else snprintf(p->ok, sizeof(p->ok), "%s", N_("Change"));
        if (c->kind == CK_CHECKS) snprintf(p->change, sizeof(p->change), "%s", N_("Column"));
    }
    if (need >= 0) tr_snprintf(p->why, sizeof(p->why), tr("Turn on %s first."), tr(b->def.item[need].label));
    if (it->type == BRN_MODEL) snprintf(p->ok, sizeof(p->ok), "%s", N_("Choose"));
    if (bu_idle(&b->def, b->v, item)) tr_snprintf(p->why, sizeof(p->why), "%s", tr(bu_idle(&b->def, b->v, item)));
    else if (bu_is_pool(&b->def, item) && !bu_pool(&b->def, item, b->v[item], &pool)) tr_snprintf(p->why, sizeof(p->why), "%s", tr("No model is ticked: whoever is on Random keeps the original look."));
    else if (bu_few(&b->def, b->v) && (!strcmp(it->id, "inventory/weapons/count") || !strncmp(it->id, "inventory/weapons/pool/", 23)))
        tr_snprintf(p->why, sizeof(p->why), "%s", tr("Too few weapons are ticked under Can Start With: you start with fewer."));
    bu_shares(&b->def, b->v, share);
    if (share[item] > 0) tr_snprintf(p->line[2], sizeof(p->line[2]), tr(tab() == BT_ENEMIES ? N_("About %d.%d of 100 enemies") : N_("About %d.%d of 100 pickups")), share[item] / 10, share[item] % 10);
    else if (!share[item] && b->v[item]) tr_snprintf(p->why, sizeof(p->why), "%s", tr("Only placed if you start with a weapon that uses it."));
}

static void panel(CasePanel* p)
{
    const BuRow* r;
    int item;
    memset(p, 0, sizeof(*p));
    p->mark = -1;
    if ((r = option_at(&item))) option_panel(p, r, item); else run_panel(p, case_at(&b->ui)->id);
    if (case_at(&b->ui)->kind == CK_CHOICE) snprintf(p->ok, sizeof(p->ok), "%s", N_("Change"));
    if (hidden) tr_snprintf(p->note, sizeof(p->note), tr("%d more options are hidden on this page. The last row shows them."), hidden);
    if (!b->view) snprintf(p->mode, sizeof(p->mode), "%s", b->all ? N_("Show Simple") : N_("Show Everything"));
    tr_snprintf(p->seed, sizeof(p->seed), "%s %d - %s", tr("Seed"), b->seed, tr(diff_name[difficulty()]));
    tr_snprintf(p->go, sizeof(p->go), "%s", tr("GENERATE"));
}

/* ---- what the player did */
static void say(const char* m) { case_say(&b->ui, m); }
static void go_view(int view, int id) { b->view = view; build(); if (id) case_goto(&b->ui, id); }
static void refresh(void) { b->nprof = prof_list(b->dir, b->names, PROF_MAX); b->listed = SDL_GetTicks(); }
static int prof_id(const char* name) { if (b->preset) return ID_PRESET + b->preset - 1; for (int i = 0; i < b->nprof; i++) if (!strcmp(b->names[i], name)) return ID_PROF + i; return ID_SAVE; }

static void open_profile(const char* name)
{
    char err[96] = "";
    if (name != b->prof) snprintf(b->prof, sizeof(b->prof), "%s", name);
    b->preset = 0;
    b->bad = prof_load(b->dir, name, &b->def, b->w, &b->left, err, sizeof(err));
    if (b->bad) host_log("biorand: the profile \"%s\" is not read (%d) %s\n", name, b->bad, err);
}
static void preview(int id)   /* what loading the opened profile changes; id: its row when that is nothing */
{
    if (diff_rows(b->w, b->v, 0)) go_view(VW_LOAD, ID_USE);
    else { case_goto(&b->ui, id); say(tr("You already have this profile's options.")); }
}
/* a ready-made profile is only read: no page with OVERWRITE, RENAME and DELETE, straight to what it changes. Taken over, its
   options are the player's own as any profile's are (biorand-native.json), to change and to save under a name */
static void open_preset(int i)
{
    b->preset = i + 1;
    b->bad = 0;
    b->left = prof_preset(bj_at(b->presets, i), &b->def, b->w);
    snprintf(b->prof, sizeof(b->prof), "%s", preset(i, "name"));
    preview(ID_PRESET + i);
}
static void save_as(const char* name)
{
    char t[200];
    int bad = prof_save(b->dir, name, &b->def, b->v);
    tr_snprintf(t, sizeof(t), tr(bad ? N_("The profile \"%s\" could not be saved.") : N_("Saved as \"%s\".")), name);
    if (bad) CallSystemSe(0, 1);
    host_log("biorand: profile \"%s\" %s\n", name, bad ? "not saved" : "saved");
    refresh();
    b->preset = 0;
    if (b->view) open_profile(name); else case_goto(&b->ui, prof_id(name));
    say(t);
}
static void typed(int kind, const char* text)
{
    char name[PROF_NAME], t[200];
    int r;
    if (kind == TY_SEED) {
        int64_t v = strtoll(text, NULL, 10);   /* (empty keeps the old one; ten digits: past the highest clamped, not wrapped) */
        if (text[0]) { b->seed = v > SEED_MAX ? SEED_MAX : (int)v; save(); host_log("biorand: seed = %d\n", b->seed); }
        return;
    }
    prof_clean(name, sizeof(name), text);
    if (kind == TY_SAVE) {
        if (!prof_find(b->dir, name, b->as)) { save_as(name); return; }
        tr_snprintf(t, sizeof(t), tr("There is already a profile \"%s\"."), b->as);
        case_ask(&b->ui, ASK_SAVE, t, tr("Overwrite it with the options you have now?"), tr("YES"), tr("NO"), 0);
        return;
    }
    r = prof_rename(b->dir, b->prof, name);
    if (!r) { refresh(); open_profile(name); tr_snprintf(t, sizeof(t), tr("Renamed to \"%s\"."), name); }
    else if (r == 1) tr_snprintf(t, sizeof(t), tr("There is already a profile \"%s\"."), name);
    else tr_snprintf(t, sizeof(t), "%s", tr("The profile could not be renamed."));
    if (r) CallSystemSe(0, 1);
    say(t);
}

static void reset_all(void)
{
    brn_cfg_defaults(&b->def, b->v);
    loaded();
    save();
    say(tr("Every option is at its default."));
    host_log("biorand: all options reset\n");
}

static void answer(int ask, int yes)
{
    char t[200];
    if (!yes) return;
    if (ask == ASK_NEED) {
        for (int i; (i = need_of(b->need)) >= 0;) { b->v[i] = 1; touched(i); }
    } else if (ask == ASK_RESET) reset_all();
    else if (ask == ASK_SAVE) save_as(b->as);
    else if (ask == ASK_DELETE) {
        int bad = prof_delete(b->dir, b->prof);
        tr_snprintf(t, sizeof(t), tr(bad ? N_("The profile \"%s\" could not be deleted.") : N_("\"%s\" deleted.")), b->prof);
        host_log("biorand: profile \"%s\" %s\n", b->prof, bad ? "not deleted" : "deleted");
        refresh();
        if (!bad) go_view(VW_TAB, ID_SAVE);
        say(t);
    }
}

static void notice(void)   /* (the head of this file) */
{
    const char* e = getenv("RECVX_BIORAND_NOTICE");
    if (g_brn_notice_off || (e && *e == '0') || (!e && getenv("RECVX_INPUT"))) return;
    case_ask(&b->ui, ASK_NOTICE, tr("EXPERIMENTAL"),
             tr("The built-in BioRand is still experimental and will change in future versions. The classic BioRand is available under EXTRA > BIORAND LEGACY."),
             tr("OK"), tr("DON'T SHOW AGAIN"), 1);
    host_log("biorand: notice shown\n");
}
static void notice_end(int ok)
{
    host_log("biorand: notice: %s\n", ok ? "OK" : "DON'T SHOW AGAIN");
    if (!ok) { g_brn_notice_off = 1; settings_save_later(); }
}

static void set_all(int on) { b->all = on; save(); }

static void run_code(int id)   /* COPY RUN CODE, EXPORT HINT SHEET */
{
    static char code[BRN_CODE_MAX];
    char t[1300], path[1200];
    int ok = brn_code_write(&b->def, (unsigned)b->seed, b->v, BRN_GENERATOR_VERSION, code, sizeof(code)) > 0;
    if (ok && id == ID_COPY) {
        snprintf(g_lobby_io.clip, sizeof(g_lobby_io.clip), "%s", code);
        __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
        tr_snprintf(t, sizeof(t), "%s", tr("Run code copied."));
        host_log("biorand: copied run code %s\n", code);
    } else if (ok && (ok = brn_export_hints(code, path, sizeof(path)))) {
        tr_snprintf(t, sizeof(t), tr("Hint sheet: %s"), path);
#ifndef RECVX_MOBILE
        rec_open_folder(path);
#endif
    } else tr_snprintf(t, sizeof(t), "%s", tr("GENERATE this game first."));
    say(t);
    CallSystemSe(0, ok ? 3 : 1);
}
static void paste_end(const char* text)
{
    char t[200], ver[24] = "";
    unsigned seed;
    int r = code_locks(text) ? 1 : brn_code_read(&b->def, text, BRN_GENERATOR_VERSION, &seed, b->v, ver, sizeof(ver));
    if (r) {
        if (r == -2) tr_snprintf(t, sizeof(t), tr("This run code is for generator %s; this version has %s."), ver, BRN_GENERATOR_VERSION);
        else tr_snprintf(t, sizeof(t), "%s", tr(r == 1 ? N_("This run code uses locked doors, which this version does not offer yet.") : N_("The clipboard has no run code.")));
        say(t);
        CallSystemSe(0, 1);
        host_log("biorand: run code not taken (%d)\n", r);
        return;
    }
    bu_order(&b->def, b->v);
    loaded();
    b->seed = (int)(seed & SEED_MAX);
    save();
    tr_snprintf(t, sizeof(t), tr("Seed %d and options pasted."), b->seed);
    say(t);
    host_log("biorand: pasted run code, seed %d\n", b->seed);
}

/* ---- the model page: one character's or enemy's model, or the models of a pool with check boxes. The games in this order,
   each with its heading in a pool (Confirm: all of it) */
enum { PK_ORIGINAL = -1, PK_RANDOM = -2, PK_ALL = -3, PK_NONE = -4, PK_DEFAULT = -5, PK_GAME = -100 /* - the game */ };
static const char* const pick_game[BRN_GAMES + 1] = { "Code: Veronica", N_("Umbrella Chronicles"), N_("Darkside Chronicles"), N_("Code: Veronica (Dreamcast)"), N_("Outbreak File 2") };
static PickRow* pick_row(int num, const char* name, const char* group)
{
    PickRow* r = &b->entry[b->page.n++];
    memset(r, 0, sizeof(*r));
    r->num = (short)num, r->group = group, r->on = -1, r->chr = -1;
    snprintf(r->name, sizeof(r->name), "%s", name);
    return r;
}
static void pick_ticks(void)   /* the check boxes and counts from b->pool */
{
    int n = 0;
    for (int g = -1; g < BRN_GAMES; g++) {
        int all = 0, on = 0;
        PickRow* h = NULL;
        for (int i = 0; i < b->page.n; i++) {
            PickRow* r = &b->entry[i];
            if (r->num == PK_GAME - 1 - g) h = r;
            if (r->num <= 0 || brn_look_game(r->num) != g) continue;
            all++;
            on += r->on = (signed char)brn_set_has(&b->pool, r->num);
        }
        n += on;
        if (!h) continue;
        h->on = !on ? 0 : on == all ? 1 : 2;
        snprintf(h->right, sizeof(h->right), "%d / %d", on, all);
    }
    tr_snprintf(b->page.count, sizeof(b->page.count), tr("%d models"), n);
}
static int pick_take(int i)
{
    int num = b->entry[i].num, on, pool = bu_is_pool(&b->def, b->picking);
    if (!pool) b->v[b->picking] = brn_cfg_model(&b->def.item[b->picking], num == PK_ORIGINAL ? "original" : num == PK_RANDOM ? "random" : brn_look_id(num));
    else {
        on = num == PK_ALL || (num <= PK_GAME && b->entry[i].on != 1);
        if (num == PK_DEFAULT) bu_pool(&b->def, b->picking, b->def.item[b->picking].def, &b->pool);
        else if (num > 0) { if (brn_set_has(&b->pool, num)) brn_set_del(&b->pool, num); else brn_set_add(&b->pool, num); }
        else for (int m = 1; m <= brn_look_models(); m++)
            if (bu_offered(m) && (num > PK_GAME || brn_look_game(m) == PK_GAME - 1 - num)) { if (on) brn_set_add(&b->pool, m); else brn_set_del(&b->pool, m); }
        pick_ticks();
        b->v[b->picking] = bu_pool_value(&b->def, b->picking, &b->pool);
    }
    touched(b->picking);
    return !pool;
}
static void pick_open(int item)
{
    /* the look an "Original" row shows: the game's own model of it */
    static const char* const own[][2] = { { "looks/claire", "cvx/claire" }, { "looks/chris", "cvx/chris" }, { "looks/steve", "cvx/steve-cutscene" }, { "looks/wesker", "cvx/wesker-cutscene" },
        { "looks/alfred", "cvx/alfred" }, { "looks/alexia", "cvx/alexia" }, { "looks/rodrigo", "cvx/rodrigo" }, { "looks/enemy/zombie", "cvx/zombie-prisoner-1" },
        { "looks/enemy/anatomist", "cvx/anatomist" }, { "looks/enemy/hunter", "cvx/hunter" }, { "looks/enemy/sweeper", "cvx/hunter-sweeper" },
        { "looks/enemy/bandersnatch", "cvx/bandersnatch" }, { "looks/enemy/tyrant", "cvx/tyrant" } };
    const BrnItem* it = &b->def.item[item];
    const BrnLook* l = brn_cfg_look(it, b->v[item]);
    PickList* p = &b->page;
    char name[96];
    int pool = bu_is_pool(&b->def, item), foes = !strncmp(it->id, "looks/enemy/", 12);
    memset(p, 0, sizeof(*p));
    b->picking = item;
    p->row = b->entry, p->take = pick_take, p->look = !foes, p->cur = -1;
    p->tab = foes ? "ENEMIES" : "CHARACTERS", p->head = it->label;
    p->ok = pool ? N_("Switch") : N_("Use This Model");
    p->help = pool ? foes ? N_("Enemies and Monsters on Random are drawn from the ticked models. On a game's name: all of its models at once.")
                          : N_("Characters on Random are drawn from the ticked models. On a game's name: all of its models at once.")
            : foes ? N_("Only the look changes: moves, hits and sounds stay.")
            : !strcmp(it->id, "looks/claire") || !strcmp(it->id, "looks/chris") ? N_("The look in the whole game, also in cutscenes. Original: the game's own. A look chosen in GAME SETUP during the game replaces it.")
            : N_("The look in cutscenes. Original: the game's own.");
    if (pool) {
        pick_row(PK_ALL, "Select All", ""), pick_row(PK_NONE, "Deselect All", ""), pick_row(PK_DEFAULT, "Default", "");
        bu_pool(&b->def, item, b->v[item], &b->pool);
    } else {
        PickRow* r = pick_row(PK_ORIGINAL, look_name[0], "");
        for (size_t k = 0; k < sizeof(own) / sizeof(own[0]); k++) if (!strcmp(own[k][0], it->id)) r->chr = catalog_chr(catalog_find(own[k][1]));
        pick_row(PK_RANDOM, look_name[BRN_LOOK_RANDOM], "");
        if (l->kind <= BRN_LOOK_RANDOM) p->cur = l->kind == BRN_LOOK_RANDOM;
    }
    for (int g = -1; g < BRN_GAMES; g++) {
        if (pool) pick_row(PK_GAME - 1 - g, tr(pick_game[g + 1]), pick_game[g + 1]);
        for (int k = 0; k < 2 * brn_look_models(); k++) {   /* (the enemies' lists: a game's zombies and monsters, then its people) */
            int m = k % brn_look_models() + 1, late = k >= brn_look_models();
            PickRow* r;
            if (!bu_offered(m) || brn_look_game(m) != g || late != (foes && catalog_by_num(m)->tags & CT_HUMAN)) continue;
            if (l->kind == BRN_LOOK_MODEL && l->num == m) p->cur = p->n;
            r = pick_row(m, brn_look_name(m, name, sizeof(name)), pick_game[g + 1]);
            r->chr = catalog_chr(catalog_by_num(m));
            r->away = r->chr < 0;
        }
    }
    if (pool) pick_ticks();
    host_log("biorand: the model page of %s (%d rows)\n", it->id, p->n);
    pc_lobby_pick(p);   /* (its sound) */
}

static void change(const CaseEvent* e)
{
    int item, d = e->dir < 0 ? -1 : 1, i, g;
    const CaseRow* c = case_at(&b->ui);
    const BuRow* r = option_at(&item);
    char t[200];
    if (c->kind == CK_DIFF) return;
    if (!r) {
        if (c->id == ID_DIFF) pc_newgame_difficulty((difficulty() + d + 3) % 3);
        else if (c->id == ID_SHOWN) set_all(!b->all);
        else if ((g = group_of(c->id))) choose(g, (choice(g) + d + 3) % 3);
        else return;
        CallSystemSe(0, 2);
        return;
    }
    if (need_of(item) >= 0) {   /* locked: what it needs, offered */
        b->ui.drag = 0;
        b->need = item;
        i = need_of(item);
        tr_snprintf(t, sizeof(t), tr("This needs %s. Turn it on now?"), tr(b->def.item[i].label));
        case_ask(&b->ui, ASK_NEED, tr(r->text), t, tr("YES"), tr("NO"), 1);
        CallSystemSe(0, 1);
        return;
    }
    if (bu_idle(&b->def, b->v, item)) { b->ui.drag = 0; CallSystemSe(0, 1); return; }   /* (the panel says why) */
    if (b->def.item[item].type == BRN_MODEL) { pick_open(item); return; }
    if (c->kind == CK_CHECKS || c->kind == CK_CHOICE) {
        int n = b->def.item[item].count;
        if (put(item, (b->v[item] + d + n) % n)) CallSystemSe(0, 2);
        return;
    }
    if (e->what == CE_SET) { put(item, (int)(e->frac * (b->def.item[item].count - 1) + 0.5f)); return; }
    i = b->v[item] + e->dir * (abs(e->dir) < 2 ? 1 : 0) + d * (abs(e->dir) < 2 ? 0 : 1 + b->def.item[item].count / 40);   /* held long: bigger steps */
    if (put(item, i)) CallSystemSe(0, 2);
    else if (r->kind == BU_PAIR && b->v[r->item[0]] == b->v[r->item[1]] && d == (b->ui.end ? -1 : 1)) say(tr("Min cannot be higher than Max."));
}

static void to_default(void)
{
    int item, g = group_of(case_at(&b->ui)->id);
    const BuRow* r = option_at(&item);
    if ((!r && !g) || b->view) return;
    if (g) choose(g, BU_ORIGINAL);
    else if (r->kind == BU_PAIR) for (int k = 0; k < 2; k++) { b->v[r->item[k]] = b->def.item[r->item[k]].def; touched(r->item[k]); }
    else { b->v[item] = b->def.item[item].def; touched(item); }   /* (a table: the marked box) */
    CallSystemSe(0, 3);
}

static int chosen(void)   /* Confirm on the row; 1: out of the screen's rows (the generator) */
{
    const CaseRow* c = case_at(&b->ui);
    char t[200];
    int id = c->id, n;
    CaseEvent e = { CE_CHANGE, 1, 0, 0, 0, 0 };
    if (c->kind == CK_DIFF) { to_default(); return 0; }
    if (id >= ID_OPT || id == ID_DIFF || id == ID_SHOWN || group_of(id)) { change(&e); return 0; }
    if (id == ID_COPY || id == ID_HINTS) { run_code(id); return 0; }
    if (id == ID_LOAD && b->bad) { CallSystemSe(0, 1); return 0; }
    CallSystemSe(0, 3);
    if (id >= ID_PROF && id < ID_PROF + b->nprof) { open_profile(b->names[id - ID_PROF]); go_view(VW_PROF, ID_LOAD); return 0; }
    if (id >= ID_PRESET && id < ID_OPT) { open_preset(id - ID_PRESET); return 0; }
    switch (id) {
    case ID_GO: return 1;
    case ID_SEED: tg_open("Seed", "", 10, TGK_DIGITS, 0); b->typing = TY_SEED; break;
    case ID_NEWSEED:
        b->seed = new_seed();
        save();
        tr_snprintf(t, sizeof(t), tr("New seed: %d"), b->seed);
        say(t);
        host_log("biorand: new seed %d\n", b->seed);
        break;
    case ID_RESET: case_ask(&b->ui, ASK_RESET, tr("RESET ALL OPTIONS"), tr("Set every option back to its default?"), tr("YES"), tr("NO"), 0); break;
    case ID_MORE: set_all(1); break;
    case ID_PASTE: b->pasting = 1; __atomic_store_n(&g_lobby_io.paste_req, 1, __ATOMIC_RELEASE); break;
    case ID_SAVE:   /* a name that is free, to be taken as it is with one button */
        for (n = 1; n < 999; n++) { snprintf(t, sizeof(t), "Profile %d", n); if (!prof_find(b->dir, t, NULL)) break; }
        tg_open(N_("Profile Name"), t, PROF_NAME_NEW - 1, TGK_NAME, 0);
        b->typing = TY_SAVE;
        break;
    case ID_RENAME: tg_open(N_("Profile Name"), b->prof, PROF_NAME_NEW - 1, TGK_NAME, 0); b->typing = TY_RENAME; break;
    case ID_FOLDER: SDL_CreateDirectory(b->dir); rec_open_folder(b->dir); break;
    case ID_LOAD:
        open_profile(b->prof);   /* (the file as it is now) */
        if (!b->bad) preview(ID_LOAD);
        break;
    case ID_USE:
        memcpy(b->v, b->w, sizeof(b->v));
        loaded();
        save();
        go_view(VW_TAB, prof_id(b->prof));
        tr_snprintf(t, sizeof(t), tr("Options of \"%s\" loaded."), b->prof);
        say(t);
        host_log("biorand: profile \"%s\" loaded\n", b->prof);
        break;
    case ID_OVER: snprintf(b->as, sizeof(b->as), "%s", b->prof); /* fall through */
    case ID_DELETE:
        case_ask(&b->ui, id == ID_OVER ? ASK_SAVE : ASK_DELETE, b->prof,
                 tr(id == ID_OVER ? N_("Overwrite it with the options you have now?") : N_("Delete this profile? It cannot be brought back.")), tr("YES"), tr("NO"), 0);
        break;
    default: break;
    }
    return 0;
}

static int back(void)   /* 1: the screen is left */
{
    CallSystemSe(0, 0);
    if (b->view == VW_LOAD && !b->preset) go_view(VW_PROF, ID_LOAD);
    else if (b->view) go_view(VW_TAB, prof_id(b->prof));
    else return 1;
    return 0;
}

/* once per frame: 1 back, 2 GENERATE */
static int frame(void)
{
    CaseUi* c = &b->ui;
    CaseEvent e;
    CasePanel p;
    int r = 0, ask;
    if (b->typing) {
        int k;
        case_draw(c, NULL);
#ifdef RECVX_MOBILE
        pc_ui_text_wrap(20, 424, 600, tr("Type with the keyboard; a direction button: the grid. Enter: OK; Back: leave it as it was."), 0.45f, 0xFFC8C8C2u, 2);
#else
        pc_ui_text_wrap(20, 424, 600, tr("Choose characters on the grid, or type them. Start or Enter: OK; Cancel or Esc: leave it as it was."), 0.45f, 0xFFC8C8C2u, 2);
#endif
        if ((k = tg_run(AdvWork.PortId))) {
            int kind = b->typing;
            b->typing = TY_NONE;
            build();
            if (k > 0) { char t[PROF_NAME]; snprintf(t, sizeof(t), "%s", tg_text()); typed(kind, t); }
            tg_close();
        }
        return 0;
    }
    if (!b->view && tab() == BT_RUN && SDL_GetTicks() - b->listed > 2000) refresh();   /* (a file put there meanwhile) */
    build();
    ask = c->ask;
    switch (case_input(c, AdvWork.PortId, &e)) {
    case CE_ANSWER:
        c->ask = 0;
        if (ask == ASK_NOTICE) notice_end(e.yes || e.out);
        else answer(ask, e.yes);
        break;
    case CE_CHANGE: case CE_SET: change(&e); break;
    case CE_OK: r = chosen() ? 2 : 0; break;
    case CE_DEFAULT: to_default(); break;
    case CE_TAB: c->cur = e.tab; b->view = VW_TAB; CallSystemSe(0, 2); if (tab() == BT_RUN) refresh(); break;
    case CE_GO: r = 2; break;
    case CE_MODE: if (!b->view) { set_all(!b->all); CallSystemSe(0, 3); } break;
    case CE_BACK: r = back(); break;
    default: break;
    }
    if (b->dirty && c->drag != 1 && !--b->dirty) save();
    if (r) return r;
    build();
    panel(&p);
    case_draw(c, &p);
    return 0;
}

void pc_brn_menu_close(void);
void pc_brn_menu_open(void)
{
    char* cfg = malloc(BRN_CFG_MAX);
    int used[BT_COUNT] = { [BT_RUN] = 1, [BT_CHANGES] = 1 };
    pc_brn_menu_close();
    if (!state_open()) { free(cfg); return; }
    voices_cache_path(b->dir, sizeof(b->dir), "biorand/profiles");
    refresh();
    case_open(&b->ui);
    for (int i = 0; i < b->def.n; i++) used[bu_tab_of(&b->def, i)] = 1;
    for (int t = 0; t < BT_COUNT; t++) if (used[t]) b->tab[b->ui.tabs++] = t;
    icons = pc_item_icons(ICON_USER, 1);
    notice();
    if (cfg && brn_cfg_write(&b->def, b->v, cfg, BRN_CFG_MAX) >= 0)   /* (its start: a list of models can be long) */
        host_log("biorand: native screen open: %d pages, %d options; seed %d, config %.4000s\n", b->def.npages, b->def.n, b->seed, cfg);
    free(cfg);
}

void pc_brn_menu_close(void)
{
    if (!b) return;
    if (b->dirty) save();
    if (b->typing) tg_close();
    pc_item_icons(ICON_USER, 0);
    if (fl.on) brn_gen_cancel();   /* (the title ends: a soft reset) */
    fl.on = 0;
    state_close();
    host_log("biorand: native screen closed\n");
}

/* once per frame: 0 stay, 1 back to the title menu, 2 GENERATE's new game (sys->gm_mode set, the run this game's) */
int pc_brn_menu(void)
{
    int r = 0;
    if (!b) return 1;
    StopAdvScreenSaver(0);   /* (a setup screen is no idle screen) */
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, under BIORAND's plate (as GAME SETUP under NEW GAME's) */
    pc_ui_rect(0, 0, 640, 480, 0x90000000, 0.012f);
    pc_title_word_br(320.0f, 6.0f, 0xFFFFFFFF, 192);
    if (b->pasting && __atomic_load_n(&g_lobby_io.paste_req, __ATOMIC_ACQUIRE) == 2) {
        b->pasting = 0;
        __atomic_store_n(&g_lobby_io.paste_req, 0, __ATOMIC_RELEASE);
        paste_end(g_lobby_io.paste);
    }
    if (fl.on) {   /* the generator's dialog over the darkened picture (no rows: their text would show through its box) */
        if ((r = flow_frame()) == 1) r = 0;
    } else if ((r = frame()) == 2) {
        r = 0;
        if (b->dirty) save();
        flow_begin(difficulty());   /* (its dialog: from the next frame) */
    }
    if (r) pc_brn_menu_close();
    return r;
}
