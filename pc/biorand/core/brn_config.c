/* Native BioRand: the option definition and configuration values (brn_config.h). */
#include "brn_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* text_of(const BjNode* o, const char* key) { const char* s = bj_str(bj_get(o, key)); return s ? s : ""; }
static int fractional(const BjNode* n) { return n && n->type == BJ_NUM && strchr(n->s, '.'); }

static int fixed_or(const BjNode* o, const char* key, int scale, int dflt, int* v)
{
    const BjNode* n = bj_get(o, key);
    if (!n) { *v = dflt; return 0; }
    return bj_fixed(n, scale, v);
}

/* ---- model values: remembered in the definition, so that a value stays one int */
struct BrnPool { BrnLook* look; int n, cap; };
#define POOL_MAX 8192   /* ponytail: kept until brn_def_free (2 MB); a menu session adds some hundred. Full: a new value is the default */
static const BrnLook* pool_look(const BrnItem* it, int v) { return v > 0 && it->pool && v <= it->pool->n ? &it->pool->look[v - 1] : &it->look; }
static int pool_add(const BrnItem* it, const BrnLook* l)   /* its number; -1: full */
{
    struct BrnPool* p = it->pool;
    if (!memcmp(l, &it->look, sizeof(*l)) || l->kind == BRN_LOOK_DEFAULT) return 0;
    if (it->look.kind == BRN_LOOK_LIST && l->kind == BRN_LOOK_RANDOM) return 0;   /* (the pool itself: from what? "original": nobody to draw) */
    for (int i = 0; i < p->n; i++) if (!memcmp(l, &p->look[i], sizeof(*l))) return i + 1;
    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 64;
        BrnLook* a = cap <= POOL_MAX ? realloc(p->look, (size_t)cap * sizeof(*a)) : NULL;
        if (!a) return -1;
        p->look = a;
        p->cap = cap;
    }
    p->look[p->n] = *l;
    return ++p->n;
}

/* a value (fixed point) to its step index, clamped and snapped (half up) */
static int index_of(const BrnItem* it, int v)
{
    long long d = (long long)v - it->min;
    if (d <= 0) return 0;
    d = (d + it->step / 2) / it->step;
    return d >= it->count ? it->count - 1 : (int)d;
}

static int item_load(BrnItem* it, const BjNode* o, char* err, size_t errn)
{
    const char* t = text_of(o, "type");
    const BjNode* def = bj_get(o, "default");
    it->id = text_of(o, "id");
    it->label = text_of(o, "label");
    it->desc = text_of(o, "description");
    if (!it->id[0]) { snprintf(err, errn, "an item without an id"); return -1; }
    if (!strcmp(t, "switch")) {
        it->type = BRN_SWITCH;
        it->count = 2;
        if (!def || def->type != BJ_BOOL) { snprintf(err, errn, "%s: the default is no true/false", it->id); return -1; }
        it->def = def->b;
    } else if (!strcmp(t, "dropdown")) {
        const BjNode* opts = bj_get(o, "options");
        it->type = BRN_DROPDOWN;
        if (!opts || opts->type != BJ_ARR || opts->n < 1 || opts->n > 16) { snprintf(err, errn, "%s: 1 to 16 options needed", it->id); return -1; }
        for (it->count = 0; it->count < opts->n; it->count++)
            if (!(it->opt[it->count] = bj_str(bj_at(opts, it->count)))) { snprintf(err, errn, "%s: an option is no string", it->id); return -1; }
        for (it->def = 0; it->def < it->count && (!bj_str(def) || strcmp(it->opt[it->def], bj_str(def))); it->def++) {}
        if (it->def == it->count) { snprintf(err, errn, "%s: the default is no option", it->id); return -1; }
    } else if (!strcmp(t, "model")) {
        it->type = BRN_MODEL;
        it->count = 1;   /* (its values are no steps: brn_cfg_model) */
        if (bj_str(def)) brn_look_parse(bj_str(def), strlen(bj_str(def)), &it->look);
        if (!bj_str(def) || (it->look.kind == BRN_LOOK_DEFAULT && strcmp(bj_str(def), "default"))) { snprintf(err, errn, "%s: the default is no model value", it->id); return -1; }
    } else if (!strcmp(t, "range") || !strcmp(t, "percent")) {
        int max, d;
        it->type = t[0] == 'r' ? BRN_RANGE : BRN_PERCENT;
        it->scale = it->type == BRN_PERCENT || fractional(bj_get(o, "min")) || fractional(bj_get(o, "max")) || fractional(bj_get(o, "step"))
                    || fractional(def) ? 10000 : 1;
        if (fixed_or(o, "min", it->scale, 0, &it->min) || fixed_or(o, "max", it->scale, it->scale, &max)
            || fixed_or(o, "step", it->scale, it->type == BRN_PERCENT ? 100 : 1, &it->step) || bj_fixed(def, it->scale, &d)) {
            snprintf(err, errn, "%s: min, max, step or default is no plain number", it->id);
            return -1;
        }
        if (it->step <= 0 || max < it->min || (max - it->min) % it->step) { snprintf(err, errn, "%s: max is not min plus whole steps", it->id); return -1; }
        it->count = (max - it->min) / it->step + 1;
        if (d < it->min || d > max || (d - it->min) % it->step) { snprintf(err, errn, "%s: the default is off the range or step", it->id); return -1; }
        it->def = (d - it->min) / it->step;
    } else {
        snprintf(err, errn, "%s: unknown type \"%s\"", it->id, t);
        return -1;
    }
    if (!it->scale) it->scale = 1;
    return 0;
}

int brn_def_load(BrnDef* d, const char* json, size_t len, char* err, size_t errn)
{
    const BjNode* pages, *req;
    memset(d, 0, sizeof(*d));
    if (!(d->root = bj_parse(json, len, err, errn))) return -1;
    if (!(d->pool = calloc(1, sizeof(*d->pool)))) { snprintf(err, errn, "out of memory"); goto bad; }
    pages = bj_get(d->root, "pages");
    req = bj_get(bj_get(d->root, "internal"), "requires");
    if (!pages || pages->type != BJ_ARR || pages->n < 1 || pages->n > BRN_PAGES) { snprintf(err, errn, "1 to %d pages needed", BRN_PAGES); goto bad; }
    for (const BjNode* p = pages->kid; p; p = p->next, d->npages++) {
        d->page[d->npages] = text_of(p, "label");
        for (const BjNode* g = bj_get(p, "groups") ? bj_get(p, "groups")->kid : NULL; g; g = g->next) {
            int first = 1;
            for (const BjNode* i = bj_get(g, "items") ? bj_get(g, "items")->kid : NULL; i; i = i->next) {
                BrnItem* it = &d->item[d->n];
                if (d->n >= BRN_ITEMS) { snprintf(err, errn, "more than %d items", BRN_ITEMS); goto bad; }
                if (item_load(it, i, err, errn)) goto bad;
                if (brn_def_find(d, it->id) >= 0) { snprintf(err, errn, "%s: the id is there twice", it->id); goto bad; }
                it->pool = d->pool;
                it->page = d->npages;
                it->group = text_of(g, "label");
                it->first = first;
                it->needs = bj_str(bj_get(req, it->id));
                first = 0;
                d->n++;
            }
        }
    }
    for (int i = 0; i < d->n; i++) {   /* (a rule names a switch) */
        int k = d->item[i].needs ? brn_def_find(d, d->item[i].needs) : 0;
        if (k < 0 || (d->item[i].needs && d->item[k].type != BRN_SWITCH)) { snprintf(err, errn, "%s: requires no switch", d->item[i].id); goto bad; }
    }
    return 0;
bad:
    brn_def_free(d);
    return -1;
}

void brn_def_free(BrnDef* d)
{
    bj_free(d->root);
    if (d->pool) free(d->pool->look);
    free(d->pool);
    memset(d, 0, sizeof(*d));
}

int brn_def_find(const BrnDef* d, const char* id)
{
    for (int i = 0; i < d->n; i++) if (!strcmp(d->item[i].id, id)) return i;
    return -1;
}

void brn_cfg_defaults(const BrnDef* d, int* v)
{
    for (int i = 0; i < d->n; i++) v[i] = d->item[i].def;
}

/* Options of 0.6 that others replaced (0.7.0): a file without the new one says it with its old ones. The two starting
   weapons had "may be missing" switches, tick boxes and ammo ranges of their own; the hidden key items never did anything.
   Random looks were one switch for the character played and one for everybody in cutscenes */
static const char* const old_slot[2] = { "inventory/primary/", "inventory/secondary/" };
static int old_key(const char* id)
{
    if (!strcmp(id, "items/hidden/keys") || !strcmp(id, "appearance/random") || !strcmp(id, "cast/random")) return 1;
    for (int s = 0; s < 2; s++) {
        const char* p = id + strlen(old_slot[s]);
        if (!strncmp(id, old_slot[s], strlen(old_slot[s])) && (!strcmp(p, "none") || !strncmp(p, "weapon/", 7) || !strcmp(p, "ammo/min") || !strcmp(p, "ammo/max"))) return 1;
    }
    return 0;
}
static const BjNode* old_value(const BjNode* cfg, const char* id, BjNode* tmp)   /* the new option's value; NULL: nothing old either */
{
    const BjNode* n[2];
    char key[96];
    int pool = !strncmp(id, "inventory/weapons/pool/", 23), off = 0;
    if (!strcmp(id, "cast/monsters")) return bj_get(cfg, "cast/random");
    for (int r = BRN_ROLE_CLAIRE; r < BRN_PERSONS; r++) {
        if (strncmp(id, "looks/", 6) || strcmp(id + 6, brn_role_name[r])) continue;
        n[0] = bj_get(cfg, r <= BRN_ROLE_CHRIS ? "appearance/random" : "cast/random");
        if (!n[0] || n[0]->type != BJ_BOOL) return NULL;
        memset(tmp, 0, sizeof(*tmp));
        tmp->type = BJ_STR;
        tmp->s = n[0]->b ? "random" : "original";
        return tmp;
    }
    if (!strncmp(id, "inventory/weapons/ammo/", 23)) {   /* (the first weapon's) */
        snprintf(key, sizeof(key), "%s%s", old_slot[0], id + 18);
        return bj_get(cfg, key);
    }
    if (!pool && strcmp(id, "inventory/weapons/count")) return NULL;
    for (int s = 0; s < 2; s++) {
        snprintf(key, sizeof(key), "%s%s%s", old_slot[s], pool ? "weapon/" : "none", pool ? id + 23 : "");
        n[s] = bj_get(cfg, key);
        off += n[s] && n[s]->type == BJ_BOOL && !n[s]->b;   /* (they were on by default) */
    }
    if (!n[0] && !n[1]) return NULL;
    memset(tmp, 0, sizeof(*tmp));
    tmp->type = pool ? BJ_BOOL : BJ_STR;
    tmp->b = off < 2;                        /* in the pool: ticked in either column */
    tmp->s = off < 2 ? "Random" : "2";       /* neither may be missing */
    return tmp;
}

BrnCounts brn_cfg_read(const BrnDef* d, const BjNode* cfg, int* v)
{
    BrnCounts r = { cfg && cfg->type == BJ_OBJ ? cfg->n : 0, 0 };
    brn_cfg_defaults(d, v);
    for (const BjNode* k = r.ignored ? cfg->kid : NULL; k; k = k->next) r.ignored -= old_key(k->key);
    for (int i = 0; i < d->n; i++) {
        const BrnItem* it = &d->item[i];
        BjNode tmp;
        const BjNode *n = bj_get(cfg, it->id), *was = n ? NULL : old_value(cfg, it->id, &tmp);
        int x, ok = 0;
        if (was) n = was;
        if (!n) { r.missing++; continue; }
        if (it->type == BRN_SWITCH && n->type == BJ_BOOL) v[i] = n->b, ok = 1;
        else if (it->type == BRN_DROPDOWN && n->type == BJ_STR) {
            for (x = 0; x < it->count; x++) if (!strcmp(it->opt[x], n->s)) v[i] = x, ok = 1;
        } else if (it->type == BRN_MODEL && n->type == BJ_STR) v[i] = brn_cfg_model(it, n->s), ok = 1;
        else if ((it->type == BRN_RANGE || it->type == BRN_PERCENT) && !bj_fixed(n, it->scale, &x)) v[i] = index_of(it, x), ok = 1;
        r.ignored -= ok && !was;
    }
    return r;
}

static int cmp_id(const void* a, const void* b) { return strcmp((*(const BrnItem* const*)a)->id, (*(const BrnItem* const*)b)->id); }

/* the object; nl before each key and end before the brace: both "" the canonical form, else the readable one */
static int cfg_put(const BrnDef* d, const int* v, char* out, size_t cap, const char* nl, const char* end)
{
    const BrnItem* sorted[BRN_ITEMS];
    size_t len = 0;
    char num[24];
    if (cap < 3) return -1;
    for (int i = 0; i < d->n; i++) sorted[i] = &d->item[i];
    qsort(sorted, (size_t)d->n, sizeof(sorted[0]), cmp_id);   /* (ids are unique: the order is total) */
    out[len++] = '{';
    for (int k = 0; k < d->n; k++) {
        const BrnItem* it = sorted[k];
        int x = v[it - d->item];
        const char* val;
        if (k) { if (len + 1 >= cap) return -1; out[len++] = ','; }
        if (len + strlen(nl) >= cap) return -1;
        strcpy(out + len, nl);
        len += strlen(nl);
        if (bj_put_str(out, cap, &len, it->id) || len + 2 >= cap) return -1;
        out[len++] = ':';
        if (nl[0]) out[len++] = ' ';
        out[len] = 0;
        if (it->type == BRN_MODEL) {   /* (an ID needs no escaping) */
            int k_ = len + 2 < cap ? brn_cfg_model_text(it, x, out + len + 1, cap - len - 1) : -1;
            if (k_ < 0 || len + (size_t)k_ + 2 >= cap) return -1;
            out[len] = out[len + (size_t)k_ + 1] = '"';
            len += (size_t)k_ + 2;
            continue;
        }
        if (x < 0) x = 0;
        if (x >= it->count) x = it->count - 1;
        if (it->type == BRN_DROPDOWN) { if (bj_put_str(out, cap, &len, it->opt[x])) return -1; continue; }
        val = it->type == BRN_SWITCH ? (x ? "true" : "false") : bj_fixed_text(it->min + x * it->step, it->scale, num, sizeof(num));
        if (len + strlen(val) >= cap) return -1;
        memcpy(out + len, val, strlen(val));
        len += strlen(val);
    }
    if (len + strlen(end) + 2 > cap) return -1;
    strcpy(out + len, end);
    len += strlen(end);
    out[len++] = '}';
    out[len] = 0;
    return (int)len;
}
int brn_cfg_write(const BrnDef* d, const int* v, char* out, size_t cap) { return cfg_put(d, v, out, cap, "", ""); }

int brn_cfg_model(const BrnItem* it, const char* text)
{
    BrnLook l;
    int k;
    brn_look_parse(text, strlen(text), &l);
    return it->type == BRN_MODEL && (k = pool_add(it, &l)) > 0 ? k : 0;
}
const BrnLook* brn_cfg_look(const BrnItem* it, int v) { return pool_look(it, v); }
int brn_cfg_model_text(const BrnItem* it, int v, char* out, size_t cap) { return brn_look_text(pool_look(it, v), out, cap); }

int brn_cfg_looks(const BrnDef* d, const int* v, unsigned seed, BrnLooks* o, int* each)
{
    static const char* const rest[5] = { "looks/pool", "looks/enemy/pool", "looks/unique", "looks/change", "cast/monsters" };
    BrnLook role[BRN_ROLES];
    char id[40];
    int k, at[5];
    memset(o, 0, sizeof(*o));
    memset(role, 0, sizeof(role));   /* (BRN_LOOK_DEFAULT: BRN_ROLE_PLAYER is no option any more) */
    *each = 0;
    for (int r = BRN_ROLE_CLAIRE; r < BRN_ROLE_MONSTERS; r++) {
        snprintf(id, sizeof(id), "looks/%s%s", r < BRN_PERSONS ? "" : "enemy/", brn_role_name[r]);
        if ((k = brn_def_find(d, id)) < 0) return -1;
        role[r] = *brn_cfg_look(&d->item[k], v[k]);
        if (r >= BRN_PERSONS && role[r].kind == BRN_LOOK_ORIGINAL) role[r].kind = BRN_LOOK_DEFAULT;   /* (no line: cast_monsters says that the run decides; a
            character's is written, else GAME SETUP's look or "Dreamcast Steve" would show, on each PC its own) */
    }
    for (int i = 0; i < 5; i++) if ((at[i] = brn_def_find(d, rest[i])) < 0) return -1;
    if (v[at[4]] == 1) role[BRN_ROLE_MONSTERS].kind = BRN_LOOK_RANDOM;
    *each = v[at[3]] == 1;
    const BrnLook* const pool[2] = { brn_cfg_look(&d->item[at[0]], v[at[0]]), brn_cfg_look(&d->item[at[1]], v[at[1]]) };
    unsigned empty = brn_looks_make(o, role, pool, v[at[2]] == 1, seed);
    for (int r = BRN_ROLE_CLAIRE; r < BRN_PERSONS; r++) if (empty >> r & 1) o->role[r].num = BRN_DRAW_ORIGINAL;   /* (nothing to draw from) */
    return (int)empty;
}

/* ---------------------------------------------------------------- profiles */
/* a stranger's name: one line of valid UTF-8, cut between two letters */
static void name_copy(char* out, size_t cap, const char* s)
{
    size_t at = 0;
    if (!cap) return;
    while (s && *s) {
        const unsigned char* p = (const unsigned char*)s;
        int n = p[0] < 0x80 ? 1 : p[0] >= 0xC2 && p[0] < 0xE0 ? 2 : p[0] >= 0xE0 && p[0] < 0xF0 ? 3 : p[0] >= 0xF0 && p[0] < 0xF5 ? 4 : 0, k = 1;
        while (k < n && (p[k] & 0xC0) == 0x80) k++;
        if (!n || k < n || (p[0] == 0xE0 && p[1] < 0xA0) || (p[0] == 0xED && p[1] >= 0xA0) || (p[0] == 0xF0 && p[1] < 0x90) || (p[0] == 0xF4 && p[1] >= 0x90)) { s++; continue; }
        if (at + (size_t)n >= cap) break;
        if (n == 1 && (p[0] < 0x20 || p[0] == 0x7F)) out[at++] = ' ';
        else { memcpy(out + at, s, (size_t)n); at += (size_t)n; }
        s += n;
    }
    out[at] = 0;
}

int brn_profile_read(const BrnDef* d, const char* json, size_t len, int* v, char* name, size_t namen, char* desc, size_t descn,
                     BrnCounts* r, char* err, size_t errn)
{
    BjNode* root;
    const BjNode* cfg;
    BrnCounts got;
    if (len > BRN_PROFILE_IN) { snprintf(err, errn, "longer than %d bytes", BRN_PROFILE_IN); return -1; }
    if (!(root = bj_parse(json, len, err, errn))) return -1;
    cfg = bj_get(root, "config");
    if (root->type != BJ_OBJ || (cfg && cfg->type != BJ_OBJ)) { snprintf(err, errn, "no profile"); bj_free(root); return -1; }
    got = brn_cfg_read(d, cfg ? cfg : root, v);
    if (r) *r = got;
    if (name) name_copy(name, namen, !cfg ? "" : bj_str(bj_get(root, bj_get(root, "name") ? "name" : "profileName")));
    if (desc) name_copy(desc, descn, !cfg ? "" : bj_str(bj_get(root, bj_get(root, "description") ? "description" : "profileDescription")));
    bj_free(root);
    return 0;
}

int brn_profile_write(const BrnDef* d, const int* v, const char* name, const char* desc, char* out, size_t cap)
{
    char t[BRN_DESC_MAX];
    size_t len = 0;
    int k;
#define PUT(s) do { if (len + strlen(s) >= cap) return -1; strcpy(out + len, s); len += strlen(s); } while (0)
    PUT("{\n  \"name\": ");
    name_copy(t, BRN_NAME_MAX, name);
    if (bj_put_str(out, cap, &len, t)) return -1;
    PUT(",\n  \"description\": ");
    name_copy(t, BRN_DESC_MAX, desc);
    if (bj_put_str(out, cap, &len, t)) return -1;
    PUT(",\n  \"config\": ");
    if ((k = cfg_put(d, v, out + len, cap - len, "\n    ", "\n  ")) < 0) return -1;
    len += (size_t)k;
    PUT("\n}\n");
#undef PUT
    return (int)len;
}

const char* brn_cfg_text(const BrnItem* it, int v, char* buf, size_t n)
{
    char num[24];
    if (it->type == BRN_MODEL) {
        const BrnLook* l = pool_look(it, v);
        BrnSet s;
        if (l->kind == BRN_LOOK_MODEL) return brn_look_name(l->num, buf, n);
        brn_look_set(l, &s);
        if (l->kind == BRN_LOOK_LIST) snprintf(buf, n, "Custom (%d)", brn_set_count(&s));
        else snprintf(buf, n, "%s", l->kind == BRN_LOOK_ORIGINAL ? "Original" : l->kind == BRN_LOOK_RANDOM ? "Random" : "Default");
        return buf;
    }
    if (v < 0) v = 0;
    if (v >= it->count) v = it->count - 1;
    if (it->type == BRN_SWITCH) snprintf(buf, n, "%s", v ? "On" : "Off");
    else if (it->type == BRN_DROPDOWN) snprintf(buf, n, "%s", it->opt[v]);
    else if (it->type == BRN_PERCENT) snprintf(buf, n, "%s%%", bj_fixed_text(it->min + v * it->step, 100, num, sizeof(num)));   /* (permyriad as percent: 2500 is 25) */
    else snprintf(buf, n, "%s", bj_fixed_text(it->min + v * it->step, it->scale, num, sizeof(num)));
    return buf;
}

/* ---------------------------------------------------------------- run codes */
static const char B32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static int b32_of(int c)
{
    const char* p;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    return c && (p = strchr(B32, c)) ? (int)(p - B32) : -1;
}
/* FNV-1a, folded to 16 bits. The options and their defaults are in it: a code counts them and leaves out what is at its
   default, so one of another definition must not read */
static unsigned code_check(const BrnDef* d, unsigned seed, const char* version, const unsigned char* p, int n)
{
    unsigned h = 2166136261u;
    for (int i = 0; i < 4; i++) h = (h ^ (seed >> i * 8 & 0xFF)) * 16777619u;
    for (; *version; version++) h = (h ^ (unsigned char)*version) * 16777619u;
    for (int i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    for (int i = 0; i < d->n; i++) {
        for (const char* s = d->item[i].id; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
        h = (h ^ (unsigned)d->item[i].def) * 16777619u;
    }
    return (h ^ h >> 16) & 0xFFFF;
}
static int put_varint(unsigned char* p, int n, unsigned x)
{
    for (; x >= 0x80; x >>= 7) p[n++] = (unsigned char)(x | 0x80);
    p[n++] = (unsigned char)x;
    return n;
}

int brn_code_write(const BrnDef* d, unsigned seed, const int* v, const char* version, char* out, size_t cap)
{
    unsigned char p[BRN_CODE_MAX];
    unsigned acc = 0, sum;
    int n = 0, last = 0, bits = 0, len;
    for (int i = 0; i < d->n; i++) {
        if (v[i] == d->item[i].def) continue;
        if (n > (int)sizeof(p) - 16) return -1;   /* (an index, a step index and the check need 12) */
        n = put_varint(p, n, (unsigned)(i - last));
        if (d->item[i].type == BRN_MODEL) {
            int k = brn_look_pack(pool_look(&d->item[i], v[i]), p + n, (int)sizeof(p) - 2 - n);
            if (k < 0) return -1;
            n += k;
        } else n = put_varint(p, n, (unsigned)v[i]);
        last = i;
    }
    sum = code_check(d, seed, version, p, n);
    p[n++] = (unsigned char)(sum >> 8);
    p[n++] = (unsigned char)sum;
    len = snprintf(out, cap, "%u-%s-", seed, version);
    if (len < 0 || (size_t)len + ((size_t)n * 8 + 4) / 5 >= cap) return -1;
    for (int i = 0; i < n; i++)
        for (acc = acc << 8 | p[i], bits += 8; bits >= 5; bits -= 5) out[len++] = B32[acc >> (bits - 5) & 31];
    if (bits) out[len++] = B32[acc << (5 - bits) & 31];
    out[len] = 0;
    return len;
}

static int get_varint(const unsigned char* p, int n, int* i, unsigned* x)
{
    *x = 0;
    for (int s = 0; *i < n && s < 28; s += 7) {
        unsigned char c = p[(*i)++];
        *x |= (unsigned)(c & 0x7F) << s;
        if (!(c & 0x80)) return 0;
    }
    return -1;
}

int brn_code_read(const BrnDef* d, const char* code, const char* version, unsigned* seed, int* v, char* ver, size_t vern)
{
    unsigned char p[BRN_CODE_MAX];
    char of[24];
    int out[BRN_ITEMS], n = 0, bits = 0, k = 0, i, at = 0;
    unsigned acc = 0;
    unsigned long long s = 0;
    while (*code == ' ' || *code == '\t' || *code == '\r' || *code == '\n') code++;
    for (i = 0; *code >= '0' && *code <= '9' && i < 10; i++) s = s * 10 + (unsigned)(*code++ - '0');
    if (!i || *code++ != '-' || s > 0xFFFFFFFFu) return -1;
    for (; *code && *code != '-' && k < (int)sizeof(of) - 1; k++) {
        if (!((*code >= '0' && *code <= '9') || *code == '.')) return -1;
        of[k] = *code++;
    }
    of[k] = 0;
    if (!k || *code++ != '-') return -1;
    if (strcmp(of, version)) { if (ver) snprintf(ver, vern, "%s", of); return -2; }
    for (; *code && *code != ' ' && *code != '\t' && *code != '\r' && *code != '\n'; code++) {
        int c = b32_of((unsigned char)*code);
        if (c < 0 || n >= (int)sizeof(p)) return -1;
        acc = acc << 5 | (unsigned)c;
        if ((bits += 5) >= 8) p[n++] = (unsigned char)(acc >> (bits -= 8));
    }
    if (n < 2 || bits >= 5 || (acc & ((1u << bits) - 1)) || (n -= 2, code_check(d, (unsigned)s, version, p, n) != (unsigned)(p[n] << 8 | p[n + 1]))) return -1;
    brn_cfg_defaults(d, out);
    for (i = 0; i < n;) {
        unsigned gap, x;
        const BrnItem* it;
        if (get_varint(p, n, &i, &gap) || gap >= (unsigned)(d->n - at)) return -1;
        it = &d->item[at += (int)gap];
        if (it->type == BRN_MODEL) {
            BrnLook l;
            if (brn_look_unpack(p, n, &i, &l) || (out[at] = pool_add(it, &l)) < 0) return -1;
            continue;
        }
        if (get_varint(p, n, &i, &x) || x >= (unsigned)it->count) return -1;
        out[at] = (int)x;
    }
    memcpy(v, out, sizeof(out[0]) * (size_t)d->n);
    *seed = (unsigned)s;
    return 0;
}
