/* See brn_ui.h. */
#include "brn_ui.h"
#include "fileio.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- where the options stand */
#define N_(s) s   /* (a text of the screen: ctest menu_tr looks for them) */
const char* const bu_columns[BU_COLS] = { N_("Can Start With"), N_("Can Be Found") };

/* in the order of their rows; an id ending in '/' is every option under it, the first rule that fits counts. detail: the
   Simple view leaves it out. col: a column (1..) of the weapon table */
static const struct Place { const char* id; int tab; const char* head; const char* label; const char* suffix; int detail, col; } places[] = {
    { "doors/", BT_DOORS, NULL, NULL, NULL, 0, 0 },
    { "locks/", BT_DOORS, N_("DOOR LOCKS (EXPERIMENTAL)"), NULL, N_("Experimental"), 0, 0 },   /* (bu_gated) */
    { "items/random", BT_ITEMS, NULL, NULL, NULL, 0, 0 },
    { "items/distribution/health/", BT_ITEMS, N_("HEALING"), NULL, N_("How Often"), 0, 0 },
    { "items/distribution/ammo/", BT_ITEMS, N_("AMMUNITION"), NULL, N_("How Often"), 0, 0 },
    { "items/distribution/", BT_ITEMS, N_("OTHER ITEMS"), NULL, N_("How Often"), 0, 0 },
    { "items/stack/", BT_ITEMS, N_("AMOUNT PER PICKUP"), NULL, N_("Amount per Pickup"), 1, 0 },
    { "inventory/weapon/knife", BT_GEAR, NULL, NULL, NULL, 0, 0 },
    { "inventory/min", BT_GEAR, NULL, N_("Number of Starting Items"), NULL, 0, 0 },
    { "inventory/weapons/count", BT_GEAR, NULL, NULL, NULL, 0, 0 },
    { "inventory/weapons/ammo/min", BT_GEAR, NULL, N_("Starting Ammo"), NULL, 1, 0 },
    { "inventory/weapons/pool/", BT_GEAR, N_("WEAPONS"), NULL, N_("Can Start With"), 0, 1 },
    { "items/weapon/enabled/weapon/", BT_GEAR, N_("WEAPONS"), NULL, N_("Can Be Found"), 0, 2 },
    { "inventory/health/", BT_GEAR, N_("STARTING ITEMS"), NULL, N_("At the Start"), 1, 0 },
    { "inventory/ink/", BT_GEAR, N_("STARTING ITEMS"), NULL, N_("At the Start"), 1, 0 },
};
#define PLACES (int)(sizeof(places) / sizeof(places[0]))

int bu_dev;
int bu_gated(const BrnDef* d, int item) { return !bu_dev && !strncmp(d->item[item].id, "locks/", 6); }
int bu_gate(const BrnDef* d, int* v)
{
    int i = brn_def_find(d, "locks/random");
    if (i < 0 || !bu_gated(d, i) || !v[i]) return 0;
    v[i] = 0;
    return 1;
}

static int place_of(const BrnDef* d, int item)
{
    const char* id = d->item[item].id;
    for (int k = 0; k < PLACES; k++) {
        size_t n = strlen(places[k].id);
        if (places[k].id[n - 1] == '/' ? !strncmp(id, places[k].id, n) : !strcmp(id, places[k].id)) return k;
    }
    return -1;
}

/* "a/min/b" for "a/max/b" and back, when both are there, count alike and are one thing's: the same label, or a rule's */
static int partner(const BrnDef* d, int item, int* is_max)
{
    static const char* const w[2] = { "/min", "/max" };
    char id[128];
    const char* s = d->item[item].id;
    const BrnItem *a = &d->item[item], *b;
    *is_max = 0;
    if (strlen(s) >= sizeof(id) || (a->type != BRN_RANGE && a->type != BRN_PERCENT)) return -1;
    for (int k = 0; k < 2; k++)
        for (const char* p = s; (p = strstr(p, w[k])); p++) {
            int m, rule;
            if (p[4] && p[4] != '/') continue;
            strcpy(id, s);
            memcpy(id + (p - s), w[!k], 4);
            if ((m = brn_def_find(d, id)) < 0) continue;
            b = &d->item[m];
            if (a->count != b->count || a->min != b->min || a->step != b->step || a->type != b->type || a->page != b->page) continue;
            rule = place_of(d, k ? m : item);
            if (strcmp(a->label, b->label) && (rule < 0 || !places[rule].label)) continue;
            *is_max = k;
            return m;
        }
    return -1;
}
int bu_partner(const BrnDef* d, int item) { int x; return partner(d, item, &x); }

static int rule_of(const BrnDef* d, int item)   /* a pair's max: its min's */
{
    int is_max, m = partner(d, item, &is_max);
    return place_of(d, m >= 0 && is_max ? m : item);
}
int bu_tab_of(const BrnDef* d, int item)
{
    static const char* const page[5] = { "Doors", "Items", "Inventory", "Enemies", "Characters" };   /* (BT_DOORS..) */
    int k = rule_of(d, item);
    if (k >= 0) return places[k].tab;
    for (k = 0; k < 5; k++) if (!strcmp(d->page[d->item[item].page], page[k])) return BT_DOORS + k;
    return BT_OTHER;
}

int bu_describe(const BrnDef* d, int item, BuRow* r)
{
    int is_max, m = partner(d, item, &is_max), k = rule_of(d, item);
    r->kind = m >= 0 ? BU_PAIR : BU_OPT;
    r->item[0] = m >= 0 && is_max ? m : item;
    r->item[1] = m < 0 ? -1 : is_max ? item : m;
    r->text = k >= 0 && places[k].label ? places[k].label : d->item[item].label;
    r->suffix = k >= 0 ? places[k].suffix : NULL;
    /* (an enemy's name alone does not say which of its rows it is in the list of changes) */
    if (k < 0) r->suffix = !strncmp(d->item[item].id, "enemies/rate/", 13) ? N_("How Often") : bu_group(d, item) == 2 ? N_("Model") : NULL;
    return m >= 0 && is_max;
}

static const char* tail(const char* id) { const char* p = strrchr(id, '/'); return p ? p + 1 : id; }

typedef struct { BuRow* out; int n; const char* head; } Put;
static void put(Put* p, int head_kind, const char* head, const BuRow* r)
{
    if (head && (!p->head || strcmp(head, p->head))) {
        if (p->n < BU_ROWS) p->out[p->n++] = (BuRow){ head_kind, head, NULL, { -1, -1 } };
        p->head = head;
    }
    if (p->n < BU_ROWS) p->out[p->n++] = *r;
}

int bu_layout(const BrnDef* d, int tab, int all, const int* v, const unsigned char* keep, BuRow* out, int* hidden)
{
    Put o = { out, 0, NULL };
    BuRow r;
    *hidden = 0;
    for (int k = 0; k < PLACES; k++) {
        const struct Place* p = &places[k];
        if (p->tab != tab || p->col > 1) continue;
        for (int i = 0; i < d->n; i++) {
            if (bu_gated(d, i)) continue;
            if (p->col) {   /* the weapon table: a row per weapon any of its columns has */
                int first = -1;
                int c0 = place_of(d, i);
                if (c0 < 0 || !places[c0].col) continue;
                r = (BuRow){ BU_TABLE, d->item[i].label, NULL, { -1, -1 } };
                for (int j = 0; j < d->n; j++) {
                    int c = place_of(d, j);
                    if (c < 0 || !places[c].col || strcmp(tail(d->item[j].id), tail(d->item[i].id))) continue;
                    r.item[places[c].col - 1] = j;
                    if (first < 0) first = j;
                }
                if (first == i) put(&o, BU_TABLE_HEAD, p->head, &r);
                continue;
            }
            if (rule_of(d, i) != k || bu_describe(d, i, &r)) continue;   /* (a max: on its min's row) */
            if (p->detail && !all) {
                int show = 0;
                for (int c = 0; c < 2; c++) if (r.item[c] >= 0) show |= v[r.item[c]] != d->item[r.item[c]].def || (keep && keep[r.item[c]]);
                if (!show) { ++*hidden; continue; }
            }
            put(&o, BU_HEAD, p->head, &r);
        }
    }
    o.head = NULL;
    for (int i = 0; i < d->n; i++)   /* the options no rule names: as the definition groups them */
        if (rule_of(d, i) < 0 && !bu_gated(d, i) && bu_tab_of(d, i) == tab && !bu_describe(d, i, &r)) put(&o, BU_HEAD, d->item[i].group, &r);
    return o.n;
}

static int on_random(const BrnDef* d, const int* v, int group);
/* who the player is: rows of their own, no selector writes them */
static int played(const BrnDef* d, int item) { const char* id = d->item[item].id; return !strcmp(id, "looks/claire") || !strcmp(id, "looks/chris"); }
static int kind_of(const BrnDef* d, const int* v, int i)   /* one row of models: BU_*, BU_SINGLY a model */
{
    if (d->item[i].type != BRN_MODEL) return v[i] ? BU_RANDOM : BU_ORIGINAL;
    switch (brn_cfg_look(&d->item[i], v[i])->kind) {
        case BRN_LOOK_DEFAULT: case BRN_LOOK_ORIGINAL: return BU_ORIGINAL;
        case BRN_LOOK_RANDOM: return BU_RANDOM;
        default: return BU_SINGLY;
    }
}
int bu_shown(const BrnDef* d, const int* v, int group, int choice, BuRow* r, int n)
{
    BuRow t[BU_ROWS];
    int out = 0, sel = 0, voices = 0, draw = on_random(d, v, group) && (group == 1 || choice != BU_ORIGINAL);
    for (int i = 0; i < d->n; i++) voices |= (played(d, i) || bu_models_of(d, i, 1)) && kind_of(d, v, i) != BU_ORIGINAL;
    memcpy(t, r, sizeof(*r) * (size_t)n);
    for (int first = 1; first >= 0; first--) {
        const char *head = NULL, *at = NULL;   /* a row's heading, and the one the row before it stands under */
        for (int i = 0; i < n; i++) {
            const char* id;
            int model, rnd, pick;
            if (t[i].kind == BU_HEAD) { head = t[i].text; continue; }
            id = d->item[t[i].item[0]].id;
            model = bu_models_of(d, t[i].item[0], group);
            rnd = !strcmp(id, group == 2 ? "looks/enemy/pool" : "looks/pool") || !strcmp(id, "looks/unique") || !strcmp(id, "looks/change");
            if ((model || rnd || (group == 1 && played(d, t[i].item[0]))) != first) continue;
            pick = model && !sel++;   /* (the selector stands over the group's first row, also when that one is not shown) */
            if ((model && !pick && choice != BU_SINGLY) || (rnd && !draw) || (!strcmp(id, "voices/random") && !voices)) continue;
            if (group == 2 && first) head = rnd ? N_("RANDOM MODELS") : NULL;   /* (the selector is the heading of the enemies') */
            if (head && head != at && out < BU_ROWS) r[out++] = (BuRow){ BU_HEAD, head, NULL, { -1, -1 } };
            at = head;
            if (pick && out < BU_ROWS) r[out++] = (BuRow){ BU_SELECT, NULL, NULL, { -1, -1 } };
            if ((!model || choice == BU_SINGLY) && out < BU_ROWS) r[out++] = t[i];
        }
    }
    return out;
}

/* ---------------------------------------------------------------- a pair's ends */
int bu_set(const BrnDef* d, int* v, int item, int idx)
{
    int is_max, m = partner(d, item, &is_max), lo = 0, hi = d->item[item].count - 1;
    if (m >= 0 && is_max) lo = v[m]; else if (m >= 0) hi = v[m];
    idx = idx > hi ? hi : idx < lo ? lo : idx;
    if (v[item] == idx) return 0;
    v[item] = idx;
    return 1;
}
void bu_order(const BrnDef* d, int* v)
{
    for (int i = 0; i < d->n; i++) {
        int is_max, m = partner(d, i, &is_max);
        if (m >= 0 && is_max && v[i] < v[m]) v[i] = v[m];
    }
}

static int start_weapons(const BrnDef* d, const int* v)   /* 0..2, -1 Random */
{
    int i = brn_def_find(d, "inventory/weapons/count");
    const char* s = i < 0 || d->item[i].type != BRN_DROPDOWN ? "" : d->item[i].opt[v[i]];
    return *s >= '0' && *s <= '9' ? atoi(s) : -1;
}
int bu_is_pool(const BrnDef* d, int item) { const char* id = d->item[item].id; return !strcmp(id, "looks/pool") || !strcmp(id, "looks/enemy/pool"); }
int bu_group(const BrnDef* d, int item)
{
    if (d->item[item].type != BRN_MODEL || bu_is_pool(d, item)) return 0;
    return strncmp(d->item[item].id, "looks/enemy/", 12) ? 1 : 2;
}
int bu_models_of(const BrnDef* d, int item, int group)
{
    if (!strcmp(d->item[item].id, "cast/monsters")) return group == 1;
    return bu_group(d, item) == group && !played(d, item);
}
int bu_kind(const BrnDef* d, const int* v, int group)
{
    int k = -1;
    for (int i = 0; i < d->n; i++) {
        int one;
        if (!bu_models_of(d, i, group)) continue;
        one = kind_of(d, v, i);
        if (one == BU_SINGLY || (k >= 0 && k != one)) return BU_SINGLY;
        k = one;
    }
    return k < 0 ? BU_ORIGINAL : k;
}
int bu_choice(const BrnDef* d, const int* v, BuModels* m, int group)
{
    int k = bu_kind(d, v, group);
    if (k == BU_SINGLY) m->singly = 1;
    return m->singly ? BU_SINGLY : k;
}
void bu_choose(const BrnDef* d, int* v, BuModels* m, int group, int to)
{
    if (bu_choice(d, v, m, group) == to) return;
    if (m->singly) memcpy(m->old, v, sizeof(m->old)), m->have = 1;
    m->singly = to == BU_SINGLY;
    for (int i = 0; i < d->n; i++) {
        if (!bu_models_of(d, i, group)) continue;
        if (to == BU_SINGLY) { if (m->have) v[i] = m->old[i]; }
        else v[i] = d->item[i].type != BRN_MODEL ? to == BU_RANDOM : brn_cfg_model(&d->item[i], to == BU_RANDOM ? "random" : "original");
    }
}
static int custom_rates(const BrnDef* d, const int* v)
{
    int i = brn_def_find(d, "enemies/selection");
    return i >= 0 && d->item[i].type == BRN_DROPDOWN && !strcmp(d->item[i].opt[v[i]], "Custom");
}
static int on_random(const BrnDef* d, const int* v, int group)   /* somebody who draws from its pool is (the cutscenes' monsters: from the enemies') */
{
    int m = brn_def_find(d, "cast/monsters");
    if (group == 2 && m >= 0 && v[m]) return 1;
    for (int i = 0; i < d->n; i++) if (bu_group(d, i) == group && brn_cfg_look(&d->item[i], v[i])->kind == BRN_LOOK_RANDOM) return 1;
    return 0;
}
const char* bu_idle(const BrnDef* d, const int* v, int item)
{
    const char* id = d->item[item].id;
    if (!strncmp(id, "inventory/weapons/pool/", 23) || !strncmp(id, "inventory/weapons/ammo/", 23))
        return start_weapons(d, v) == 0 ? N_("No effect while Starting Weapons is 0.") : NULL;
    if (!strncmp(id, "enemies/rate/", 13)) return custom_rates(d, v) ? NULL : N_("No effect unless Enemy Selection is Custom.");
    return NULL;
}

int bu_offered(int num) { return brn_look_listed(num) && brn_look_acts(num); }
int bu_pool(const BrnDef* d, int item, int v, BrnSet* s)
{
    int n = 0;
    brn_look_set(brn_cfg_look(&d->item[item], v), s);
    for (int m = 1; m <= brn_look_models(); m++) if (!bu_offered(m)) brn_set_del(s, m); else n += brn_set_has(s, m);
    return n;
}
int bu_pool_value(const BrnDef* d, int item, const BrnSet* s)
{
    static char text[BRN_LOOK_TEXT];
    size_t n = 0;
    BrnSet def;
    bu_pool(d, item, d->item[item].def, &def);
    if (!memcmp(&def, s, sizeof(def))) return d->item[item].def;
    snprintf(text, sizeof(text), "original");   /* (nobody ticked: nothing to draw, everybody keeps the original look) */
    for (int m = 1; m <= brn_look_models(); m++) if (brn_set_has(s, m) && n < sizeof(text) - 64) n += (size_t)snprintf(text + n, sizeof(text) - n, "%s%s", n ? " " : "", brn_look_id(m));
    return brn_cfg_model(&d->item[item], text);
}
int bu_few(const BrnDef* d, const int* v)   /* (every weapon is a group of its own: as many as are ticked can be drawn) */
{
    int n = 0;
    for (int i = 0; i < d->n; i++) n += !strncmp(d->item[i].id, "inventory/weapons/pool/", 23) && v[i];
    return n < start_weapons(d, v);
}

/* ---------------------------------------------------------------- the pickups' shares */
/* the items the distribution places and the weapons with their ammunition (pc/biorand/data/cvx_map.json, by id: ties) */
const BuKind bu_kinds[] = {
    { 1, "weapon/rocketlauncher", { 0 } }, { 2, "weapon/assaultrifle", { 42 } }, { 3, "weapon/sniperrifle", { 40 } }, { 4, "weapon/shotgun", { 14 } },
    { 5, "weapon/glock17", { 12 } }, { 6, "weapon/grenadelauncher", { 15, 16, 17, 37 } }, { 7, "weapon/bowgun", { 18 } }, { 8, "weapon/knife", { 0 } },
    { 9, "weapon/handgun", { 12 } }, { 11, "weapon/linearlauncher", { 0 } }, { 12, "ammo/handgun", { 0 } }, { 13, "ammo/magnum", { 0 } },
    { 14, "ammo/shotgun", { 0 } }, { 15, "ammo/grenadelauncher", { 0 } }, { 16, "ammo/grenadelauncher", { 0 } }, { 17, "ammo/grenadelauncher", { 0 } },
    { 18, "ammo/bowgun", { 0 } }, { 20, "health/fas", { 0 } }, { 21, "health/g", { 0 } }, { 22, "health/r", { 0 } }, { 23, "health/b", { 0 } },
    { 24, "health/gg", { 0 } }, { 25, "health/gr", { 0 } }, { 26, "health/gb", { 0 } }, { 27, "health/ggb", { 0 } }, { 28, "health/ggg", { 0 } },
    { 29, "health/grb", { 0 } }, { 31, "ink", { 0 } }, { 32, "weapon/magnum", { 13 } }, { 34, "weapon/smg", { 0 } }, { 37, "ammo/grenadelauncher", { 0 } },
    { 40, "ammo/sniperrifle", { 0 } }, { 42, "ammo/assaultrifle", { 0 } }, { 142, "weapon/m1p", { 0 } },
};
const int bu_kinds_n = sizeof(bu_kinds) / sizeof(bu_kinds[0]);

int bu_icon(const BrnDef* d, int item)
{
    const char *id = d->item[item].id, *pool = strncmp(id, "inventory/weapons/pool/", 23) ? "" : id + 23;
    for (int k = 0; k < bu_kinds_n; k++) {
        if (!strncmp(bu_kinds[k].kind, "weapon/", 7) && !strcmp(bu_kinds[k].kind + 7, pool)) return bu_kinds[k].id;
        size_t n = strlen(bu_kinds[k].kind);
        const char* p = strstr(id, bu_kinds[k].kind);
        if (p && p > id && p[-1] == '/' && (!p[n] || p[n] == '/')) return bu_kinds[k].id;
    }
    return 0;
}

/* Items' arithmetic: each kind ceil(weight / total * slots), the fewest first, each what is left of the slots. How many slots
   there are depends on the game's doors (140..240, measured): the average over them. The weapons that can be found count as
   placed (the generator places one of each while there are free slots) */
#define SLOTS_LO 140
#define SLOTS_HI 240
void bu_shares(const BrnDef* d, const int* v, int* tenths)
{
    struct { int item, w; } k[40];
    int n = 0, on = brn_def_find(d, "items/random"), foes = brn_def_find(d, "enemies/random"), all = 0;
    long long total = 0;
    double sum[BRN_ITEMS] = { 0 };
    for (int i = 0; i < d->n; i++) tenths[i] = strncmp(d->item[i].id, "items/distribution/", 19) || on < 0 || !v[on] ? -1 : 0;
    #define RATE(i) (!strncmp(d->item[i].id, "enemies/rate/", 13) ? d->item[i].min + v[i] * d->item[i].step : 0)
    if (foes >= 0 && v[foes] && custom_rates(d, v)) {
        for (int i = 0; i < d->n; i++) all += RATE(i);
        for (int i = 0; i < d->n && all; i++) if (!strncmp(d->item[i].id, "enemies/rate/", 13)) tenths[i] = (RATE(i) * 1000 + all / 2) / all;
    }
    #undef RATE
    if (on < 0 || !v[on]) return;
    for (int a = 0; a < bu_kinds_n; a++) {
        char id[96];
        int i, w, no_gun = !strncmp(bu_kinds[a].kind, "ammo/", 5);
        snprintf(id, sizeof(id), "items/distribution/%s", bu_kinds[a].kind);
        if ((i = brn_def_find(d, id)) < 0 || (w = d->item[i].min + v[i] * d->item[i].step) <= 0) continue;
        for (int g = 0; no_gun && g < bu_kinds_n; g++)   /* a weapon for it can be found? */
            for (int s = 0; s < 4; s++)
                if (bu_kinds[g].ammo[s] == bu_kinds[a].id) {
                    int e;
                    snprintf(id, sizeof(id), "items/weapon/enabled/%s", bu_kinds[g].kind);
                    if ((e = brn_def_find(d, id)) >= 0 && v[e]) no_gun = 0;
                }
        if (no_gun) continue;
        k[n].item = i, k[n++].w = w;
        total += w;
    }
    for (int slots = SLOTS_LO; n && slots <= SLOTS_HI; slots++) {
        int order[40], count[40], left = slots;
        for (int a = 0; a < n; a++) {
            int c = (int)((k[a].w * (long long)slots + total - 1) / total), j = a;
            while (j > 0 && count[order[j - 1]] > c) order[j] = order[j - 1], j--;   /* (stable) */
            order[j] = a, count[a] = c;
        }
        for (int a = 0; a < n; a++) {
            int c = count[order[a]] < left ? count[order[a]] : left;
            sum[k[order[a]].item] += (double)c / slots;
            left -= c;
        }
    }
    for (int i = 0; i < d->n; i++) if (tenths[i] >= 0 && strncmp(d->item[i].id, "enemies/", 8)) tenths[i] = (int)(sum[i] * 1000 / (SLOTS_HI - SLOTS_LO + 1) + 0.5);
}

/* ---------------------------------------------------------------- profiles */
static int letter(const unsigned char* s)   /* the bytes of the UTF-8 letter at s, 0 malformed */
{
    int n = s[0] < 0x80 ? 1 : s[0] >= 0xC2 && s[0] < 0xE0 ? 2 : (s[0] & 0xF0) == 0xE0 ? 3 : s[0] >= 0xF0 && s[0] < 0xF5 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if ((s[0] == 0xE0 && s[1] < 0xA0) || (s[0] == 0xED && s[1] > 0x9F) || (s[0] == 0xF0 && s[1] < 0x90) || (s[0] == 0xF4 && s[1] > 0x8F)) return 0;
    return n;
}
static int bad_char(unsigned char c) { return c < 32 || c == 127 || strchr("<>:\"/\\|?*", c) != NULL; }

static int reserved(const char* s)   /* a Windows device's name, also with an extension ("con", "Com1.x") */
{
    static const char* const dev[] = { "CON", "PRN", "AUX", "NUL", "COM", "LPT" };
    size_t n = strcspn(s, ".");
    while (n && s[n - 1] == ' ') n--;
    for (int k = 0; k < 6; k++)
        if (n >= 3 && !SDL_strncasecmp(s, dev[k], 3) && (k < 4 ? n == 3 : n == 4 && s[3] >= '0' && s[3] <= '9')) return 1;
    return 0;
}

void prof_clean(char* out, size_t n, const char* name)
{
    char t[PROF_NAME_NEW];
    size_t k = 0;
    const unsigned char* s = (const unsigned char*)name;
    while (*s == ' ' || *s == '.') s++;
    while (*s) {
        int l = letter(s);
        if (k + (size_t)(l ? l : 1) >= sizeof(t)) break;
        if (!l || bad_char(*s)) t[k++] = '_', s++;
        else while (l--) t[k++] = (char)*s++;
    }
    while (k && (t[k - 1] == ' ' || t[k - 1] == '.')) k--;
    t[k] = 0;
    snprintf(out, n, "%s%s", reserved(t) ? "_" : "", k ? t : "Profile");
}

/* a file's name as it may stand in the list and in a path: no folder, no control character, whole UTF-8 */
static int usable(const char* s)
{
    if (!s[0] || s[0] == '.') return 0;
    for (const unsigned char* p = (const unsigned char*)s; *p;) {
        int l = letter(p);
        if (!l || bad_char(*p)) return 0;
        p += l;
    }
    return 1;
}
static int path_of(char* p, size_t n, const char* dir, const char* name)
{
    return usable(name) && (size_t)snprintf(p, n, "%s/%s.json", dir, name) < n;
}
static int by_name(const void* a, const void* b) { int c = SDL_strcasecmp(a, b); return c ? c : strcmp(a, b); }

int prof_list(const char* dir, char (*names)[PROF_NAME], int cap)
{
    int n = 0, count = 0;
    char** f = SDL_GlobDirectory(dir, "*.json", 0, &count);
    for (int i = 0; f && i < count && n < cap; i++) {
        char p[1400];
        size_t l = strlen(f[i]);
        SDL_PathInfo info;
        if (l < 6 || l - 5 >= PROF_NAME) continue;
        memcpy(names[n], f[i], l - 5);
        names[n][l - 5] = 0;
        if (path_of(p, sizeof(p), dir, names[n]) && SDL_GetPathInfo(p, &info) && info.type == SDL_PATHTYPE_FILE) n++;
    }
    SDL_free(f);
    qsort(names, (size_t)n, sizeof(names[0]), by_name);
    return n;
}

int prof_find(const char* dir, const char* name, char* found)
{
    enum { ALL = 1000 };   /* (more than the list shows: nothing may be overwritten unasked) */
    char (*names)[PROF_NAME] = malloc(sizeof(*names) * ALL);
    int n = names ? prof_list(dir, names, ALL) : 0, hit = 0;
    for (int i = 0; i < n && !hit; i++)
        if (!SDL_strcasecmp(names[i], name)) { hit = 1; if (found) memcpy(found, names[i], PROF_NAME); }
    free(names);
    return hit;
}

int prof_load(const char* dir, const char* name, const BrnDef* d, int* v, int* left, char* err, size_t errn)
{
    char p[1400], *text;
    FILE* f = path_of(p, sizeof(p), dir, name) ? pc_fopen(p, "rb") : NULL;
    size_t n;
    int bad, got[BRN_ITEMS];
    BrnCounts c = { 0, 0 };
    *left = 0;
    if (errn) err[0] = 0;
    if (!f) return -1;
    if (!(text = malloc(BRN_PROFILE_IN + 1))) { fclose(f); return -1; }
    n = fread(text, 1, BRN_PROFILE_IN + 1, f);
    bad = ferror(f) ? -1 : n > BRN_PROFILE_IN ? -2 : 0;
    fclose(f);
    if (!bad && (brn_profile_read(d, text, n, got, NULL, 0, NULL, 0, &c, err, errn) || c.missing == d->n)) bad = -3;   /* (none of the options: some other file, not "all at their default") */
    free(text);
    if (bad) return bad;
    bu_order(d, got);
    bu_gate(d, got);
    *left = c.ignored;
    memcpy(v, got, sizeof(int) * (size_t)d->n);
    return 0;
}

static int fill(FILE* f, void* ud) { return fputs((const char*)ud, f) < 0 ? -1 : 0; }
int prof_save(const char* dir, const char* name, const BrnDef* d, const int* v)
{
    char p[1400], *t = malloc(BRN_PROFILE_MAX);
    int r = -1;
    if (t && path_of(p, sizeof(p), dir, name) && SDL_CreateDirectory(dir) && brn_profile_write(d, v, name, "", t, BRN_PROFILE_MAX) >= 0)
        r = pc_save_file(p, "wb", fill, t);
    free(t);
    return r;
}

/* (the file's own "name" stays the old one: the list goes by file names) */
int prof_rename(const char* dir, const char* from, const char* to)
{
    char a[1400], b[1400], other[PROF_NAME];
    if (!path_of(a, sizeof(a), dir, from) || !path_of(b, sizeof(b), dir, to)) return -1;
    if (prof_find(dir, to, other) && strcmp(other, from)) return 1;   /* (its own name in other letters is fine) */
    return SDL_RenamePath(a, b) ? 0 : -1;
}
int prof_delete(const char* dir, const char* name)
{
    char p[1400];
    return path_of(p, sizeof(p), dir, name) && SDL_RemovePath(p) ? 0 : -1;
}
