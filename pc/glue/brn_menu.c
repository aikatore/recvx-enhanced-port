/* EXTRA > BIORAND: the native randomizer's screen (docs/BIORAND_INGAME.md "Native BioRand"). A GAME SETUP-style
 * row screen (ui_rows.c, screen MS_RANDO) in title mode 30 (lobby_glue.c nb_screen), in both menu styles:
 *  - RUN (menu_layout.c): the seed (0..2^31-1, Confirm types it), RANDOM SEED, and GENERATE, shown but locked until the
 *    generator exists;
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
 * The definition, values and rows live on the heap while the screen is open. Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/adv.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
#include "../src/host/menu_layout.h"
#include "../src/host/lang.h"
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
    char path[1100], cfg[4096], out[4200];
    if (!b || brn_cfg_write(&b->def, b->v, cfg, sizeof(cfg)) < 0) return;
    snprintf(out, sizeof(out), "{\"seed\":%d,\"config\":%s}\n", b->seed, cfg);
    voices_cache_path(path, sizeof(path), CFG_FILE);
    if (pc_save_file(path, "wb", fill, out)) host_log("biorand: cannot write %s\n", path);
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

/* ---------------------------------------------------------------- the screen */
void pc_brn_menu_close(void);
void pc_brn_menu_open(void)
{
    char err[160];
    int i;
    pc_brn_menu_close();
    if (!(b = calloc(1, sizeof(*b)))) return;
    if (brn_def_load(&b->def, definition, sizeof(definition) - 1, err, sizeof(err))) {   /* (ctest brn_config loads the same file) */
        host_log("biorand: the option definition does not load: %s\n", err);
        b->def.n = 0;
    }
    load();
    for (i = 0; i < b->def.npages; i++) menu_cats[MC_RANDO_P1 + i].name = upper(b->page[i], b->def.page[i]);
    for (i = 0; i < b->def.n; i++) {
        const BrnItem* it = &b->def.item[i];
        b->rows[i] = (MenuRow){ MC_RANDO_P1 + it->page, it->first ? upper(b->group[i], it->group) : NULL, ML_RANDO, it->id, 0, it->label, NULL, it->desc, 0 };
    }
    g_brn_rows = b->rows;
    g_brn_rows_n = b->def.n;
    ui_rows_open(MS_RANDO, "EXTRA>BIORAND");
    {
        char cfg[4096];
        brn_cfg_write(&b->def, b->v, cfg, sizeof(cfg));
        host_log("biorand: native screen open: %d pages, %d options; seed %d, config %s\n", b->def.npages, b->def.n, b->seed, cfg);
    }
}

void pc_brn_menu_close(void)
{
    if (!b) return;
    ui_rows_close();
    g_brn_rows = NULL;
    g_brn_rows_n = 0;
    for (int i = 0; i < BRN_PAGES; i++) menu_cats[MC_RANDO_P1 + i].name = "";
    brn_def_free(&b->def);
    free(b);
    b = NULL;
    host_log("biorand: native screen closed\n");
}

/* once per frame: 0 stay, 1 back to the title menu */
int pc_brn_menu(void)
{
    int r = 0;
    if (!b) return 1;
    StopAdvScreenSaver(0);   /* (a setup screen is no idle screen) */
    AdvEasySetTextureList(0);
    AdvDwawOnePictureEx(0, 0xFFFFFFFF);   /* the title picture, darkened, under BIORAND's plate (as GAME SETUP under NEW GAME's) */
    pc_ui_rect(0, 0, 640, 480, 0x90000000, 0.012f);
    pc_title_word_br(320.0f, 6.0f, 0xFFFFFFFF, 192);
    if (ui_rows_run(AdvWork.PortId, 1) == UR_BACK) r = 1;
    if (r) pc_brn_menu_close();
    return r;
}

/* ---------------------------------------------------------------- the rows (setup_glue.c asks for an ML_RANDO row) */
int brn_row_get(const MenuRow* m)
{
    int i = item_of(m);
    if (is_seed(m)) return b ? b->seed : 0;
    return i >= 0 ? b->v[i] : 0;
}

void brn_row_set(const MenuRow* m, int v)
{
    int i = item_of(m), lo, hi;
    if (!b) return;
    brn_row_range(m, &lo, &hi);
    v = v < lo ? lo : v > hi ? hi : v;
    if (is_seed(m)) b->seed = v;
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
    *n = b->def.item[i].count;
    return 1;
}

void brn_row_range(const MenuRow* m, int* lo, int* hi)
{
    int i = item_of(m);
    *lo = 0;
    *hi = is_seed(m) ? SEED_MAX : i >= 0 ? b->def.item[i].count - 1 : 0;
}

const char* brn_row_name(const MenuRow* m, int v, char* buf, int n)
{
    int i = item_of(m);
    char t[64];
    if (i < 0) { snprintf(buf, n, "%d", v); return buf; }   /* (the seed) */
    brn_cfg_text(&b->def.item[i], v, t, sizeof(t));
    tr_snprintf(buf, n, "%s", b->def.item[i].type == BRN_SWITCH || b->def.item[i].type == BRN_DROPDOWN ? tr(t) : t);
    return buf;
}

int brn_row_default(const MenuRow* m, int* d)
{
    int i = item_of(m);
    if (i < 0) return 0;   /* (the seed has none) */
    *d = b->def.item[i].def;
    return 1;
}

/* why a row cannot change now (English: ui_rows.c translates), else NULL */
const char* brn_row_lock(const MenuRow* m)
{
    static char why[160];
    int i;
    if (m->kind == ML_ACTION && m->arg == SA_BRN_GENERATE) return "Not ready yet: the native generator is still being built.";
    if ((i = item_of(m)) < 0 || !b->def.item[i].requires) return NULL;
    {
        int k = brn_def_find(&b->def, b->def.item[i].requires);
        if (k < 0 || b->v[k]) return NULL;
        tr_snprintf(why, sizeof(why), tr("Turn on %s first."), tr(b->def.item[k].label));
        return why;
    }
}

int brn_action(const MenuRow* m)
{
    char t[96];
    if (!b || m->arg != SA_BRN_RANDOM) return UR_STAY;   /* (GENERATE: locked above) */
    b->seed = new_seed();
    save();
    tr_snprintf(t, sizeof(t), tr("New seed: %d"), b->seed);
    ui_rows_say(t);
    host_log("biorand: new seed %d\n", b->seed);
    CallSystemSe(0, 3);
    return UR_STAY;
}
