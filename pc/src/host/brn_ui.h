/* The native BIORAND screen's logic without the drawing (pc/glue/brn_menu.c shows it, ctest brn_ui tests it):
   - which option stands on which tab, under which heading, a min and a max on one row, the weapons as a table; what the
     Simple view leaves out. An option no rule names stands under its own group's heading and is never left out;
   - the share of the pickups an item rate comes to, by the generator's own arithmetic (core/items.cpp Items);
   - profiles: the options under a name, one <name>.json each in <save folder>/biorand/profiles. Names come from the
     player and files from anybody: names are cleaned, sizes bounded, what does not read changes nothing. */
#ifndef RECVX_BRN_UI_H
#define RECVX_BRN_UI_H
#include <stddef.h>
#include "../../biorand/core/brn_config.h"
#include "../../biorand/core/brn_json.h"

/* the model rows (BRN_MODEL): "looks/<person>", "looks/enemy/<one>" and their two pools; bu_group: 1 one of the persons'
   rows, 2 the enemies', 0 neither (a pool, cast/monsters, any other option) */
int  bu_is_pool(const BrnDef* d, int item);
int  bu_group(const BrnDef* d, int item);
/* the pool as the game draws from it: the models offered for a choice that can stand in for a person */
int  bu_offered(int num);
int  bu_pool(const BrnDef* d, int item, int v, BrnSet* s);    /* how many */
int  bu_pool_value(const BrnDef* d, int item, const BrnSet* s);   /* the value for s: the default's when it is that, else the models one by one */

/* "Other Characters" (group 1: cast/monsters and the persons but Claire and Chris, who are played and only have rows of
   their own) and "Enemy Models" (group 2), the selector over a group's rows. It is no option: bu_kind reads it from the values. BuModels keeps, for a visit of the screen, that Choose
   Individually was picked (it stays then, whatever the rows are on), and the rows' values while another choice is on */
enum { BU_ORIGINAL, BU_RANDOM, BU_SINGLY };
typedef struct BuModels { int singly, have, old[BRN_ITEMS]; } BuModels;   /* (all zero: a new visit, other values loaded) */
int  bu_models_of(const BrnDef* d, int item, int group);
int  bu_kind(const BrnDef* d, const int* v, int group);
int  bu_choice(const BrnDef* d, const int* v, BuModels* m, int group);
void bu_choose(const BrnDef* d, int* v, BuModels* m, int group, int to);

/* the tabs; BT_OTHER: pages of the definition this version has no tab for (none today, then the tab is not shown) */
enum { BT_RUN, BT_DOORS, BT_ITEMS, BT_GEAR, BT_ENEMIES, BT_CAST, BT_OTHER, BT_CHANGES, BT_COUNT };

enum { BU_HEAD, BU_OPT, BU_PAIR, BU_TABLE_HEAD, BU_TABLE, BU_SELECT /* a group's selector, only from bu_shown */ };
#define BU_COLS 2
typedef struct BuRow {
    int kind;
    const char* text;      /* a heading; a row's label (English) */
    const char* suffix;    /* what of the item it is ("How Often"), NULL none */
    int item[BU_COLS];     /* BU_OPT: [0]; BU_PAIR: min, max; BU_TABLE: per column, -1 none there */
} BuRow;
#define BU_ROWS (BRN_ITEMS * 2)
extern const char* const bu_columns[BU_COLS];                       /* the weapon table's headings */

/* The lock randomizer (locks/...) is not ready: only a game run with --dev shows its options and has it on. bu_dev: set at
   the screen's open; bu_gated: item is one of them and not for this game; bu_gate: values from a file with it off then.
   (The definition and the files keep the options, a save's run is made again with what it had) */
extern int bu_dev;
int  bu_gated(const BrnDef* d, int item);
int  bu_gate(const BrnDef* d, int* v);                        /* 1: it was on */

int  bu_tab_of(const BrnDef* d, int item);
int  bu_partner(const BrnDef* d, int item);                   /* a min's max and a max's min, -1: no pair */
int  bu_describe(const BrnDef* d, int item, BuRow* r);        /* the row an option stands on (a table's cell: a row of its own); 1: it is the max */
/* tab's rows; all 0: the Simple view, which leaves out the detail options but those v has changed and those keep names
   (keep may be NULL); *hidden: the rows left out */
int  bu_layout(const BrnDef* d, int tab, int all, const int* v, const unsigned char* keep, BuRow* out, int* hidden);

/* those rows as a group's selector (its tab: ENEMIES, CHARACTERS) leaves them, with the selector's; how many there are. The
   group's models only with BU_SINGLY, the draw's while somebody is on Random (the enemies': not with BU_ORIGINAL), the
   voices' while anybody is not Original, Claire and Chris always */
int  bu_shown(const BrnDef* d, const int* v, int group, int choice, BuRow* r, int n);

/* A pair's ends never pass each other, everywhere by the same rule: an end stops at the other one. bu_set: v[item] set to
   idx as far as that and its range go, 1 when it changed. bu_order: values from a file or a run code whose max is below
   the min get the min for their max (what the generator makes of them too, so the game stays the same) */
int  bu_set(const BrnDef* d, int* v, int item, int idx);
void bu_order(const BrnDef* d, int* v);

/* why an option has no effect as the others stand (English), NULL it has one. bu_few: fewer weapons ticked than Starting Weapons asks for */
const char* bu_idle(const BrnDef* d, const int* v, int item);
int  bu_few(const BrnDef* d, const int* v);

/* about how many of 100 pickups each item rate comes to, in tenths, or of 100 enemies each enemy rate; -1: no rate, or one that does not count now */
void bu_shares(const BrnDef* d, const int* v, int* tenths);
typedef struct { short id; const char* kind; short ammo[4]; } BuKind;   /* the item table's copy (ctest brn_ui: cvx_map.json has the same) */
extern const BuKind bu_kinds[];
extern const int bu_kinds_n;
int  bu_icon(const BrnDef* d, int item);                      /* the game's item id of an option's item, 0 none */

#define PROF_NAME 128                                         /* a name's room, with its NUL */
#define PROF_NAME_NEW 48                                      /* ... of one made here */
#define PROF_MAX 60
void prof_clean(char* out, size_t n, const char* name);       /* a file name every system takes, never empty */
int  prof_list(const char* dir, char (*names)[PROF_NAME], int cap);   /* sorted; what is no usable name is left out */
int  prof_find(const char* dir, const char* name, char* found);       /* 1: a profile of that name is there (any case); its own spelling */
/* v set from the file (a missing option: its default; *left: how many of its values this version does not know); 0, -1 not readable, -2 too large, -3 no profile (err: where) */
int  prof_load(const char* dir, const char* name, const BrnDef* d, int* v, int* left, char* err, size_t errn);
int  prof_save(const char* dir, const char* name, const BrnDef* d, const int* v);   /* 0; the folder is made */
int  prof_rename(const char* dir, const char* from, const char* to);  /* 0, 1 another one has that name, -1 failed */
int  prof_delete(const char* dir, const char* name);          /* 0, -1 failed */
/* a ready-made profile, an element of biorand/data/cvx_presets.json (profiles as brn_profile_write writes them; a new one is
   one more element, its name and description a row each in tr_table.inc): v as prof_load sets it; how many of its
   values this version does not know (ctest brn_ui: none) */
int  prof_preset(const BjNode* p, const BrnDef* d, int* v);

#endif
