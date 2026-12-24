/* Native BioRand (the plan's §4, core/config): the option definition and a configuration's values.
   The definition is common's RandomizerConfigurationDefinition serialized camelCase (pc/biorand/data/cvx_options.json):
   pages[{label, groups[{label, warning?, items[{id, label, description, type, min, max, step, options, default}]}]}],
   types switch, range, percent, dropdown and model (a text naming catalog models, brn_looks.h); plus an "internal" object the site ignores ("requires": an item greyed while
   a switch is off). A configuration is a flat object {"doors/random": true, "locks/ratio": 0.25, ...}.
   Values are held as a step index per item (no float anywhere):
     switch: 0 off, 1 on;  dropdown: the option's index;
     range, percent: (value - min) / step, the value read as fixed point (percent and a fractional range at 1/10000);
     model: 0 the default, else a number brn_cfg_model gave out for the value (the definition remembers them; it means nothing
     without it, and equal values have equal numbers).
   So a menu steps left and right by one, and a value off the step snaps to the nearest one. Plain C99. */
#ifndef BRN_CONFIG_H
#define BRN_CONFIG_H
#include <stddef.h>
#include "brn_json.h"
#include "brn_looks.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { BRN_SWITCH, BRN_RANGE, BRN_PERCENT, BRN_DROPDOWN, BRN_MODEL };
#define BRN_PAGES 6     /* at most (the menu's categories) */
#define BRN_ITEMS 160
#define BRN_CFG_MAX (224 << 10)   /* a canonical configuration's text fits, with its NUL (every model named in each of the 15
                                     looks: about 195000). Not for a stack: Windows' and Android's are small */

struct BrnPool;   /* the model values given out so far */
typedef struct BrnItem {
    const char* id;
    const char* label;
    const char* desc;
    const char* group;       /* its group's label (the first item of a group carries the heading) */
    const char* needs;       /* internal.requires: greyed while this switch is off, NULL none */
    int page, first;         /* page index; the first item of its group */
    int type;                /* BRN_* */
    int scale;               /* 1, or 10000 (percent, a fractional range) */
    int min, step;           /* fixed point at scale */
    int count;               /* the values: switch 2, dropdown the options, range (max - min) / step + 1 */
    int def;                 /* the default's index */
    const char* opt[16];     /* dropdown: the options' text */
    BrnLook look;            /* model: the default */
    struct BrnPool* pool;    /* model: the definition's */
} BrnItem;

typedef struct BrnDef {
    BjNode* root;            /* the parsed definition (the texts point into it) */
    int npages;
    const char* page[BRN_PAGES];
    int n;
    BrnItem item[BRN_ITEMS];
    struct BrnPool* pool;
} BrnDef;

/* 0, or -1 and err: malformed JSON, too many pages or items, an unknown type, a duplicate id, a bad default */
int  brn_def_load(BrnDef* d, const char* json, size_t len, char* err, size_t errn);
void brn_def_free(BrnDef* d);
int  brn_def_find(const BrnDef* d, const char* id);   /* the item's index, -1 none */

void brn_cfg_defaults(const BrnDef* d, int* v);   /* v[d->n] */
/* a configuration object's values over the defaults: unknown keys dropped, a missing or mistyped one kept at its
   default, a number clamped to min..max and snapped to the step */
typedef struct BrnCounts { int ignored, missing; } BrnCounts;   /* members that are no option here or whose value has the wrong type
                                                               or is no such choice; options the object lacks */
BrnCounts brn_cfg_read(const BrnDef* d, const BjNode* cfg, int* v);
/* the canonical form: every item, keys sorted (byte order), no spaces, numbers from the fixed point ("0.25"), dropdowns
   as their option text. Its length, or -1 when cap is too small */
int  brn_cfg_write(const BrnDef* d, const int* v, char* out, size_t cap);
/* an item's value as text for the menu: "On"/"Off", the option, "25%", "0.5", "4" (English: the caller translates) */
const char* brn_cfg_text(const BrnItem* it, int v, char* buf, size_t n);
/* a model item (type BRN_MODEL): a value for a text ("original", "umbrella/jill-stars", "#human -@leon"; never fails: what is
   no value is the default), what a value means (until the next new value), and its canonical text (its length, or -1) */
int  brn_cfg_model(const BrnItem* it, const char* text);
const BrnLook* brn_cfg_look(const BrnItem* it, int v);
int  brn_cfg_model_text(const BrnItem* it, int v, char* out, size_t cap);
/* the looks/ options of a configuration as roles to draw (brn_looks_draw): seed the run's looks_seed; *each: a new draw per
   room (looks/change); the return as brn_looks_make's, -1: the definition has no such options */
int  brn_cfg_looks(const BrnDef* d, const int* v, unsigned seed, BrnLooks* o, int* each);

/* A profile: a named configuration to share, {"name": "...", "description": "...", "config": {...}}. Reading also takes any
   other object with a "config" (the website's answers: "profileName", "profileDescription" and members of its own, skipped)
   and a configuration alone (no name then); the text is untrusted. Options it lacks are at their defaults, unknown ones and wrong values are ignored (*r: how many, may be NULL), the names
   cut to their buffers (valid UTF-8, one line). 0, or -1 and err: no JSON object or too long; nothing is set then */
#define BRN_PROFILE_MAX (BRN_CFG_MAX + (16 << 10))   /* a written one fits, with its NUL */
#define BRN_PROFILE_IN (1 << 20)                     /* a text to read, at most */
#define BRN_NAME_MAX 128                             /* its name with its NUL, */
#define BRN_DESC_MAX 1024                            /* its description */
int  brn_profile_read(const BrnDef* d, const char* json, size_t len, int* v, char* name, size_t namen, char* desc, size_t descn,
                      BrnCounts* r, char* err, size_t errn);
/* one option per line, sorted; its length, or -1 when cap is too small */
int  brn_profile_write(const BrnDef* d, const int* v, const char* name, const char* desc, char* out, size_t cap);

/* A run code: a whole run in one line to copy (a co-op partner's, the save folder's biorand/runs.ini):
   "<seed>-<generator version>-<base32>", the base32 (Crockford's letters, either case, O I L read as 0 1 1) of the
   options that are not at their default (as varints: how many items after the last one, the step index; a model's value
   as brn_look_pack: a list of models is one bit per permanent number) and 16 bits that check it all. The items are counted in the definition's order: a code reads only in its own version. */
#define BRN_CODE_MAX 4096   /* every configuration's fits, with its NUL (ctest brn_config prints the longest) */
int  brn_code_write(const BrnDef* d, unsigned seed, const int* v, const char* version, char* out, size_t cap);   /* its length, or -1 */
/* 0: *seed and v[d->n] set; -1: no run code (or a mistyped one); -2: another version's (ver: its name, may be NULL).
   Blanks around it are skipped; nothing is set unless it is 0 */
int  brn_code_read(const BrnDef* d, const char* code, const char* version, unsigned* seed, int* v, char* ver, size_t vern);

#ifdef __cplusplus
}
#endif
#endif
