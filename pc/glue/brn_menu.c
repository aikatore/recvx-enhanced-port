/* EXTRA > BIORAND: the native randomizer's screen (docs/BIORAND_INGAME.md "Native BioRand"). A GAME SETUP-style
 * row screen (ui_rows.c, screen MS_RANDO) in title mode 30 (lobby_glue.c nb_screen), in both menu styles:
 *  - RUN (menu_layout.c): the seed (0..2^31-1, Confirm types it), RANDOM SEED, the difficulty (GAME SETUP's) and GENERATE:
 *    the generator module runs on a thread of its own (host/brn.c) under a dialog with its step and CANCEL; the run it
 *    made (or found already made) becomes this game's mod pack and the game starts. A failure says why and where its
 *    log is. GAME SETUP's START GAME with Game Type BioRand runs the same dialog (pc_brn_flow_open, setup_glue.c);
 *  - then one category per page of the option definition (pc/biorand/data/cvx_options.json, common's
 *    RandomizerConfigurationDefinition; embedded at build time), its groups as headings, one ML_RANDO row per item:
 *    switch On/Off, dropdown its options, range and percent left/right by its step. The rows are made at the
 *    screen's open (g_brn_rows) and the page names set into menu_cats; both go at its close.
 * The definition's texts are English keys in tr_table.inc (ctest menu_tr reads the definition): labels, descriptions and
 * options as written; page and group labels are headings, shown in capitals as every heading of the row screen, so
 * their rows are keyed by the English in capitals ("DOOR LOCKS").
 * The seed and the configuration (the flat slash-path JSON object, canonical: sorted, every option) are kept in
 * <save_dir>/biorand-native.json, {"seed":n,"config":{...}}, written after each change; a file that does not read
 * keeps the defaults. Nothing here touches the legacy BioRand (BIORAND LEGACY, biorand_menu.c, recvx.ini biorand_seed).
 * The definition, values and rows live on the heap while the screen is open (or GAME SETUP's dialog runs). Game thread. */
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
#include "../biorand/core/brn_config.h"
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
static void paste_end(const char* text);
void rec_open_folder(const char* path);   /* gs/gpu_probe.c: a file or folder in the system's program for it */
int  pc_newgame_difficulty(int set);   /* host.c: GAME SETUP's difficulty (-1: read) */
void pc_ui_dialog(float y0, float y1, float z, const char* l1, const char* l2, float sc2, unsigned int col2, int lines,
                  const char* b0, const char* b1, int sel, int glyphs);   /* options_glue.c */
int  pc_ui_dialog_hit(float y1, const char* b0, const char* b1, int glyphs, float x, float y);
void pc_ui_dialog_place(const char* l1, const char* l2, float sc2, int lines, float extra, float* y0, float* y1);

static const char definition[] = {
#include "brn_options.inc"
};

#define SEED_MAX 0x7FFFFFFF
#define CFG_FILE "biorand-native.json"
#define HEAD_MAX 48

const MenuRow* g_brn_rows;
int g_brn_rows_n;

static struct Brn {
    BrnDef def;
    int v[BRN_ITEMS];
    int seed;
    MenuRow rows[BRN_ITEMS];
    char page[BRN_PAGES][HEAD_MAX], group[BRN_ITEMS][HEAD_MAX];   /* the headings in capitals */
    int pasting;     /* PASTE RUN CODE asked the clipboard (lobby_io.c) */
    char msg[700];   /* the generator's dialog: why it failed */
    char got[1400];  /* ... what the generator said: the run's folder, or why not */
} *b;

static const char* upper(char* out, const char* s)   /* ASCII capitals (the keys are English) */
{
    int i;
    for (i = 0; s[i] && i < HEAD_MAX - 1; i++) out[i] = (char)toupper((unsigned char)s[i]);
    out[i] = 0;
    return out;
}

static int item_of(const MenuRow* m) { return b && m->ref ? brn_def_find(&b->def, m->ref) : -1; }
static int is_seed(const MenuRow* m) { return m->ref && !strcmp(m->ref, BRN_SEED_ID); }

/* ---------------------------------------------------------------- the file */
static int fill(FILE* f, void* ud) { return fputs((const char*)ud, f) < 0 ? -1 : 0; }
static void save(void)
{
    char path[1100], *out;
    int n;
    if (!b || !(out = malloc(BRN_CFG_MAX + 64))) return;
    n = snprintf(out, 64, "{\"seed\":%d,\"config\":", b->seed);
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
        brn_cfg_read(&b->def, bj_get(root, "config"), b->v);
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
    load();
    return 1;
}
static void state_close(void)
{
    brn_def_free(&b->def);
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

/* ---------------------------------------------------------------- the screen */
void pc_brn_menu_close(void);
void pc_brn_menu_open(void)
{
    int i;
    pc_brn_menu_close();
    if (!state_open()) return;
    for (i = 0; i < b->def.npages; i++) menu_cats[MC_RANDO_P1 + i].name = upper(b->page[i], b->def.page[i]);
    for (i = 0; i < b->def.n; i++) {
        const BrnItem* it = &b->def.item[i];
        b->rows[i] = (MenuRow){ MC_RANDO_P1 + it->page, it->first ? upper(b->group[i], it->group) : NULL, ML_RANDO, it->id, 0, it->label, NULL, it->desc, 0 };
    }
    g_brn_rows = b->rows;
    g_brn_rows_n = b->def.n;
    ui_rows_open(MS_RANDO, "EXTRA>BIORAND");
    {
        char* cfg = malloc(BRN_CFG_MAX);
        if (cfg && brn_cfg_write(&b->def, b->v, cfg, BRN_CFG_MAX) >= 0)   /* (its start: a list of models can be long) */
            host_log("biorand: native screen open: %d pages, %d options; seed %d, config %.4000s\n", b->def.npages, b->def.n, b->seed, cfg);
        free(cfg);
    }
}

void pc_brn_menu_close(void)
{
    if (!b) return;
    ui_rows_close();
    g_brn_rows = NULL;
    g_brn_rows_n = 0;
    for (int i = 0; i < BRN_PAGES; i++) menu_cats[MC_RANDO_P1 + i].name = "";
    if (fl.on) brn_gen_cancel();   /* (the title ends: a soft reset) */
    fl.on = 0;
    state_close();
    host_log("biorand: native screen closed\n");
}

static void paste_end(const char* text)
{
    char t[160], ver[24] = "";
    unsigned seed;
    int r = brn_code_read(&b->def, text, BRN_GENERATOR_VERSION, &seed, b->v, ver, sizeof(ver));
    if (r) {
        if (r == -2) tr_snprintf(t, sizeof(t), tr("This run code is for generator %s; this version has %s."), ver, BRN_GENERATOR_VERSION);
        else tr_snprintf(t, sizeof(t), "%s", tr("The clipboard has no run code."));
        ui_rows_say(t);
        CallSystemSe(0, 1);
        return;
    }
    b->seed = (int)(seed & SEED_MAX);
    save();
    tr_snprintf(t, sizeof(t), tr("Seed %d and options pasted."), b->seed);
    ui_rows_say(t);
    host_log("biorand: pasted run code, seed %d\n", b->seed);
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
    } else if (ui_rows_run(AdvWork.PortId, 1) == UR_BACK) r = 1;
    if (r) pc_brn_menu_close();
    return r;
}

/* ---------------------------------------------------------------- the rows (setup_glue.c asks for an ML_RANDO row) */
/* A looks/ row (a model option) steps through what one press can choose: a character Default, Original, Random and the
   listed models of this game and of the imported games ticked; the random looks the groups below. Another value (a list
   from a profile or a run code) is one more step at the end, Custom, until the row is changed. */
static const char* const pool_name[] = { "Named People", "All People", "People and Zombies", "People, Zombies and Monsters" };
static const char* const pool_text[] = { "#human -@outbreak-npc", "#human", "#human #zombie", "#human #zombie #monster" };
#define POOLS ((int)(sizeof(pool_name) / sizeof(pool_name[0])))
static const char* const look_text[] = { "default", "original", "random" };
#define LOOKS 3
static int model_offered(int num)
{
    char id[32];
    int g, i;
    if (!brn_look_listed(num)) return 0;
    if ((g = brn_look_game(num)) < 0) return 1;
    snprintf(id, sizeof(id), "looks/%s", brn_game_name[g]);
    return (i = brn_def_find(&b->def, id)) >= 0 && b->v[i];
}
/* the row's steps without Custom; num: which one is this model (-1: none), or at >= 0: *num the model there */
static int model_steps(int i, int at, int* num)
{
    int k = LOOKS, want = *num;
    if (!strcmp(b->def.item[i].id, "looks/pool")) { *num = -1; return POOLS; }
    *num = -1;
    for (int m = 1; m <= brn_look_models(); m++) {
        if (!model_offered(m)) continue;
        if (at >= 0 ? k == at : m == want) *num = at >= 0 ? m : k;
        k++;
    }
    return k;
}
static int model_get(int i, int* n)   /* the value's step; n: the steps with it */
{
    const BrnItem* it = &b->def.item[i];
    const BrnLook* l = brn_cfg_look(it, b->v[i]);
    int at = l->kind == BRN_LOOK_MODEL ? l->num : -1;
    *n = model_steps(i, -1, &at);
    if (!strcmp(it->id, "looks/pool")) {
        for (int k = 0; k < POOLS; k++) if (brn_cfg_model(it, pool_text[k]) == b->v[i]) at = k;
    } else if (l->kind <= BRN_LOOK_RANDOM) at = l->kind;
    if (at < 0) at = (*n)++;
    return at;
}
static void model_set(int i, int k)
{
    const BrnItem* it = &b->def.item[i];
    int n, num = -1, at = model_get(i, &n);
    const char* t;
    if (k == at) return;   /* (Custom stays what it is) */
    if (!strcmp(it->id, "looks/pool")) t = k >= 0 && k < POOLS ? pool_text[k] : NULL;
    else if (k < LOOKS) t = look_text[k < 0 ? 0 : k];
    else { model_steps(i, k, &num); t = num > 0 ? brn_look_id(num) : NULL; }
    if (t) b->v[i] = brn_cfg_model(it, t);
}
static const char* model_name(int i, int k, char* buf, int n)
{
    static const char* const look_name[] = { "Default", "Original", "Random" };
    const BrnItem* it = &b->def.item[i];
    char t[128];
    int steps, num = -1, at = model_get(i, &steps);
    BrnSet s;
    if (!strcmp(it->id, "looks/pool")) {
        if (k >= 0 && k < POOLS) { tr_snprintf(buf, n, "%s", tr(pool_name[k])); return buf; }
    } else if (k >= 0 && k < LOOKS) { tr_snprintf(buf, n, "%s", tr(look_name[k])); return buf; }
    else {
        model_steps(i, k, &num);
        if (num < 0 && k == at && brn_cfg_look(it, b->v[i])->kind == BRN_LOOK_MODEL) num = brn_cfg_look(it, b->v[i])->num;   /* (one of a game not ticked) */
        if (num > 0) { tr_snprintf(buf, n, "%s", brn_look_name(num, t, sizeof(t))); return buf; }
    }
    brn_look_set(brn_cfg_look(it, b->v[i]), &s);
    tr_snprintf(buf, n, tr("Custom (%d models)"), brn_set_count(&s));
    return buf;
}

int brn_row_get(const MenuRow* m)
{
    int i = item_of(m);
    if (is_seed(m)) return b ? b->seed : 0;
    if (i >= 0 && b->def.item[i].type == BRN_MODEL) return model_get(i, &(int){ 0 });
    return i >= 0 ? b->v[i] : 0;
}

void brn_row_set(const MenuRow* m, int v)
{
    int i = item_of(m), lo, hi;
    if (!b) return;
    brn_row_range(m, &lo, &hi);
    v = v < lo ? lo : v > hi ? hi : v;
    if (is_seed(m)) b->seed = v;
    else if (i >= 0 && b->def.item[i].type == BRN_MODEL) model_set(i, v);
    else if (i >= 0) b->v[i] = v;
    else return;
    save();
    host_log("biorand: %s = %d\n", m->ref, v);
}

int brn_row_choice(const MenuRow* m, int* n)
{
    int i = item_of(m);
    *n = 0;
    if (i < 0 || b->def.item[i].type == BRN_RANGE || b->def.item[i].type == BRN_PERCENT) return 0;
    if (b->def.item[i].type == BRN_MODEL) model_get(i, n);
    else *n = b->def.item[i].count;
    return 1;
}

void brn_row_range(const MenuRow* m, int* lo, int* hi)
{
    int i = item_of(m), n;
    *lo = 0;
    if (i >= 0 && b->def.item[i].type == BRN_MODEL) { model_get(i, &n); *hi = n - 1; return; }
    *hi = is_seed(m) ? SEED_MAX : i >= 0 ? b->def.item[i].count - 1 : 0;
}

const char* brn_row_name(const MenuRow* m, int v, char* buf, int n)
{
    int i = item_of(m);
    char t[64];
    if (i < 0) { snprintf(buf, n, "%d", v); return buf; }   /* (the seed) */
    if (b->def.item[i].type == BRN_MODEL) return model_name(i, v, buf, n);
    brn_cfg_text(&b->def.item[i], v, t, sizeof(t));
    tr_snprintf(buf, n, "%s", b->def.item[i].type == BRN_SWITCH || b->def.item[i].type == BRN_DROPDOWN ? tr(t) : t);
    return buf;
}

int brn_row_default(const MenuRow* m, int* d)
{
    int i = item_of(m);
    if (i < 0) return 0;   /* (the seed has none) */
    *d = b->def.item[i].def;   /* (a model row's default is its first step, too) */
    return 1;
}

/* why a row cannot change now (English: ui_rows.c translates), else NULL */
const char* brn_row_lock(const MenuRow* m)
{
    static char why[160];
    int i;
    if ((i = item_of(m)) < 0) return NULL;
    for (int n = 0; n < 4 && i >= 0 && b->def.item[i].needs; n++) {   /* (up the chain: the door settings, the doors, the items) */
        if ((i = brn_def_find(&b->def, b->def.item[i].needs)) < 0 || b->v[i]) continue;
        tr_snprintf(why, sizeof(why), tr("Turn on %s first."), tr(b->def.item[i].label));
        return why;
    }
    return NULL;
}

int brn_action(const MenuRow* m)
{
    static char code[BRN_CODE_MAX];
    char t[1300], path[1200];
    if (b && m->arg == SA_BRN_GENERATE) { flow_begin(pc_newgame_difficulty(-1)); return UR_STAY; }   /* (the dialog: pc_brn_menu) */
    if (b && m->arg == SA_BRN_PASTE) { b->pasting = 1; __atomic_store_n(&g_lobby_io.paste_req, 1, __ATOMIC_RELEASE); CallSystemSe(0, 3); return UR_STAY; }
    if (b && (m->arg == SA_BRN_COPY || m->arg == SA_BRN_HINTS) && brn_code_write(&b->def, (unsigned)b->seed, b->v, BRN_GENERATOR_VERSION, code, sizeof(code)) > 0) {
        int ok = 1;
        if (m->arg == SA_BRN_COPY) {
            snprintf(g_lobby_io.clip, sizeof(g_lobby_io.clip), "%s", code);
            __atomic_store_n(&g_lobby_io.clip_req, 1, __ATOMIC_RELEASE);
            tr_snprintf(t, sizeof(t), "%s", tr("Run code copied."));
            host_log("biorand: copied run code %s\n", code);
        } else if ((ok = brn_export_hints(code, path, sizeof(path)))) {
            tr_snprintf(t, sizeof(t), tr("Hint sheet: %s"), path);
#ifndef __ANDROID__
            rec_open_folder(path);
#endif
        } else tr_snprintf(t, sizeof(t), "%s", tr("GENERATE this game first."));
        ui_rows_say(t);
        CallSystemSe(0, ok ? 3 : 1);
        return UR_STAY;
    }
    if (!b || m->arg != SA_BRN_RANDOM) return UR_STAY;
    b->seed = new_seed();
    save();
    tr_snprintf(t, sizeof(t), tr("New seed: %d"), b->seed);
    ui_rows_say(t);
    host_log("biorand: new seed %d\n", b->seed);
    CallSystemSe(0, 3);
    return UR_STAY;
}
