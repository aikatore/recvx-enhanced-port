/* Native BioRand: the looks/ options' values and their draw (brn_looks.h). */
#include "brn_looks.h"
#include "../../src/host/catalog.h"
#include <stdio.h>
#include <string.h>

/* the catalog's rows (docs/MODEL_CATALOG.md) without the game's own numbers: the generator links none of the game */
static const struct { const char *id, *character, *costume; unsigned char tags; short same; } models[] = {
#define C(id, name, person)
#define D(num, id, character, costume, tags, chr, key, same) { id, character, costume, tags, same },
#define M(num, id, character, costume, tags, chr, key) { id, character, costume, tags, 0 },
#include "../../src/host/catalog_models.inc"
#undef C
#undef D
#undef M
};
static const CatalogCharacter people[] = {
#define C(id, name, person) { id, name, person },
#define D(num, id, character, costume, tags, chr, key, same)
#define M(num, id, character, costume, tags, chr, key)
#include "../../src/host/catalog_models.inc"
#undef C
#undef D
#undef M
};
#define MODELS ((int)(sizeof(models) / sizeof(models[0])))
#define PEOPLE ((int)(sizeof(people) / sizeof(people[0])))
typedef char models_fit[sizeof(models) / sizeof(models[0]) < BRN_LOOK_MODELS ? 1 : -1];
static const struct { const char* name; unsigned char tag; } tags[] = {
    { "human", CT_HUMAN }, { "zombie", CT_ZOMBIE }, { "monster", CT_MONSTER }, { "voice", CT_VOICE }, { "own-motion", CT_OWNMOTION } };
#define TAGS ((int)(sizeof(tags) / sizeof(tags[0])))
enum { G_TAG, G_CHARACTER, G_BEGIN };   /* BrnGroup.type; a: the tag, the person, the first model with that beginning (b: how long) */

const char* const brn_role_name[BRN_ROLES] = { "player", "claire", "chris", "steve", "wesker", "alfred", "alexia", "rodrigo",
                                               "zombie", "anatomist", "hunter", "sweeper", "bandersnatch", "tyrant", "monsters" };
const char* const brn_game_name[BRN_GAMES] = { "umbrella", "darkside", "dreamcast", "outbreak2" };

int brn_set_count(const BrnSet* s)
{
    int n = 0;
    for (int i = 1; i < BRN_LOOK_MODELS; i++) n += brn_set_has(s, i);
    return n;
}
static void set_or(BrnSet* a, const BrnSet* b) { for (int i = 0; i < BRN_LOOK_MODELS / 32; i++) a->w[i] |= b->w[i]; }
static void set_not(BrnSet* a, const BrnSet* b) { for (int i = 0; i < BRN_LOOK_MODELS / 32; i++) a->w[i] &= ~b->w[i]; }

int brn_look_models(void) { return MODELS; }
const char* brn_look_id(int num) { return num >= 1 && num <= MODELS ? models[num - 1].id : NULL; }
int brn_look_listed(int num) { return num >= 1 && num <= MODELS && !(models[num - 1].tags & CT_HIDDEN) && !models[num - 1].same; }
static int id_num(const char* s, size_t n)
{
    for (int i = 0; i < MODELS; i++) if (!strncmp(models[i].id, s, n) && !models[i].id[n]) return i + 1;
    return 0;
}
int brn_look_num(const char* id) { return id_num(id, strlen(id)); }
int brn_look_game(int num)
{
    for (int g = 0; g < BRN_GAMES && num >= 1 && num <= MODELS; g++) {
        size_t n = strlen(brn_game_name[g]);
        if (!strncmp(models[num - 1].id, brn_game_name[g], n) && models[num - 1].id[n] == '/') return g;
    }
    return -1;
}
static const CatalogCharacter* person_of(int num)
{
    for (int i = 0; i < PEOPLE; i++) if (!strcmp(people[i].id, models[num - 1].character)) return &people[i];
    return &people[0];   /* (every model has one: ctest catalog) */
}
const char* brn_look_name(int num, char* buf, size_t n)
{
    const char *who, *what;
    buf[0] = 0;
    if (!brn_look_id(num)) return buf;
    who = person_of(num)->name;
    what = models[num - 1].costume;
    if (person_of(num)->person == 2) snprintf(buf, n, "%s", what);
    else if (what[0]) snprintf(buf, n, "%s (%s)", who, what);
    else snprintf(buf, n, "%s", who);
    return buf;
}

/* the models a group means: only those a random draw may take (no double, nothing hidden or chosen-only) */
static void group_set(const BrnGroup* g, BrnSet* s)
{
    memset(s, 0, sizeof(*s));
    for (int i = 0; i < MODELS; i++) {
        if (models[i].same || (models[i].tags & (CT_NORANDOM | CT_HIDDEN))) continue;
        if (g->type == G_TAG ? models[i].tags & tags[g->a].tag
            : g->type == G_CHARACTER ? !strcmp(models[i].character, people[g->a].id)
            : !strncmp(models[i].id, models[g->a - 1].id, (size_t)g->b)) brn_set_add(s, i + 1);
    }
}

static int group_cmp(const BrnGroup* x, const BrnGroup* y)
{
    return x->neg != y->neg ? x->neg - y->neg : x->type != y->type ? x->type - y->type : x->a != y->a ? x->a - y->a : x->b - y->b;
}

/* a list's parts to its one canonical form. pos, neg: what its groups mean, however many there were */
static void settle(BrnLook* l, int over, const BrnSet* pos, const BrnSet* neg)
{
    int plus = 0, n;
    for (int i = 0; i < l->groups; i++) plus |= !l->group[i].neg;
    if (over) {   /* too many groups: the same models, one by one */
        set_or(&l->in, pos);
        plus = 0;
    }
    set_not(&l->in, neg);
    set_not(&l->in, &l->out);
    if (!plus) {   /* (nothing to take away from but the models named) */
        BrnSet in = l->in;
        memset(l, 0, sizeof(*l));
        if (!(n = brn_set_count(&in))) return;   /* BRN_LOOK_DEFAULT */
        if (n == 1) {
            for (n = 1; !brn_set_has(&in, n); n++) {}
            l->kind = BRN_LOOK_MODEL;
            l->num = n;
            return;
        }
        l->in = in;
    }
    for (int i = 1; i < l->groups; i++)   /* (at most 16) */
        for (int k = i; k > 0 && group_cmp(&l->group[k], &l->group[k - 1]) < 0; k--) {
            BrnGroup t = l->group[k];
            l->group[k] = l->group[k - 1];
            l->group[k - 1] = t;
        }
    l->kind = BRN_LOOK_LIST;
}

/* a group into the list: remembered once, and its models counted for settle; 1: no room for it (too many) */
static int group_add(BrnLook* l, int minus, int type, int a, int b, BrnSet* pos, BrnSet* neg)
{
    BrnGroup g = { (unsigned char)minus, (unsigned char)type, (short)a, (short)b };
    BrnSet s;
    group_set(&g, &s);
    set_or(minus ? neg : pos, &s);
    for (int i = 0; i < l->groups; i++) if (!group_cmp(&l->group[i], &g)) return 0;
    if (l->groups == BRN_LOOK_GROUPS) return 1;
    l->group[l->groups++] = g;
    return 0;
}

static int blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ','; }

void brn_look_parse(const char* text, size_t len, BrnLook* l)
{
    BrnSet pos, neg;
    int over = 0, terms = 0, one = 0, k;
    char w[CATALOG_ID_MAX + 4];
    memset(l, 0, sizeof(*l));
    memset(&pos, 0, sizeof(pos));
    memset(&neg, 0, sizeof(neg));
    if (len > BRN_LOOK_IN) return;
    for (size_t i = 0; i < len;) {
        size_t n = 0;
        int minus;
        const char* t = w;
        if (blank(text[i])) { i++; continue; }
        for (; i < len && !blank(text[i]); i++, n++)
            if (n < sizeof(w) - 1) w[n] = (char)(text[i] >= 'A' && text[i] <= 'Z' ? text[i] + 32 : text[i]);
        terms++;
        if (n >= sizeof(w)) continue;   /* (longer than any ID) */
        w[n] = 0;
        if (terms == 1) one = !strcmp(w, "original") ? BRN_LOOK_ORIGINAL : !strcmp(w, "random") ? BRN_LOOK_RANDOM : 0;
        if ((minus = *t == '-')) t++, n--;
        if (!n) continue;
        if (*t == '#') {
            for (k = 0; k < TAGS && strcmp(tags[k].name, t + 1); k++) {}
            if (k < TAGS) over |= group_add(l, minus, G_TAG, k, 0, &pos, &neg);
        } else if (*t == '@') {
            for (k = 0; k < PEOPLE && strcmp(people[k].id, t + 1); k++) {}
            if (k < PEOPLE) over |= group_add(l, minus, G_CHARACTER, k, 0, &pos, &neg);
        } else if (t[n - 1] == '*') {
            for (k = 0; k < MODELS && strncmp(models[k].id, t, n - 1); k++) {}
            if (k < MODELS) over |= group_add(l, minus, G_BEGIN, k + 1, (int)n - 1, &pos, &neg);
        } else if ((k = id_num(t, n)) && !(models[k - 1].tags & CT_HIDDEN)) {
            if (!minus && terms == 1) l->num = k;   /* (a double chosen by itself stays that one) */
            brn_set_add(minus ? &l->out : &l->in, models[k - 1].same ? models[k - 1].same : k);
        }
    }
    if (terms == 1 && (one || l->num)) {
        k = l->num;
        memset(l, 0, sizeof(*l));
        l->kind = one ? one : BRN_LOOK_MODEL;
        l->num = k;
        return;
    }
    l->num = 0;
    settle(l, over, &pos, &neg);
}

int brn_look_text(const BrnLook* l, char* out, size_t cap)
{
    size_t at = 0;
    static const char* const word[] = { "default", "original", "random" };
#define PUT(...) do { int k_ = snprintf(out + at, cap - at, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= cap - at) return -1; at += (size_t)k_; } while (0)
    if (!cap) return -1;
    if (l->kind == BRN_LOOK_MODEL) PUT("%s", brn_look_id(l->num) ? brn_look_id(l->num) : word[0]);
    else if (l->kind != BRN_LOOK_LIST) PUT("%s", word[l->kind == BRN_LOOK_ORIGINAL ? 1 : l->kind == BRN_LOOK_RANDOM ? 2 : 0]);
    else for (int neg = 0; neg < 2; neg++) {
        for (int i = 0; i < l->groups; i++) {
            int a = l->group[i].a;
            if (l->group[i].neg != neg) continue;
            PUT("%s%s", at ? " " : "", neg ? "-" : "");
            if (l->group[i].type == G_TAG) PUT("#%s", tags[a].name);
            else if (l->group[i].type == G_CHARACTER) PUT("@%s", people[a].id);
            else PUT("%.*s*", l->group[i].b, models[a - 1].id);
        }
        for (int i = 1; i <= MODELS; i++) if (brn_set_has(neg ? &l->out : &l->in, i)) PUT("%s%s%s", at ? " " : "", neg ? "-" : "", models[i - 1].id);
    }
#undef PUT
    return (int)at;
}

void brn_look_set(const BrnLook* l, BrnSet* s)
{
    BrnSet g, neg;
    memset(s, 0, sizeof(*s));
    if (l->kind == BRN_LOOK_MODEL) brn_set_add(s, l->num);
    if (l->kind != BRN_LOOK_LIST) return;
    neg = l->out;
    *s = l->in;
    for (int i = 0; i < l->groups; i++) {
        group_set(&l->group[i], &g);
        set_or(l->group[i].neg ? &neg : s, &g);
    }
    set_not(s, &neg);
}

/* ---------------------------------------------------------------- the run code's bytes: the kind (+ 8 * the groups), then a
   model's number, or a list's groups as they were chosen and its two sets of models. A set: how many bytes, and those, with
   one bit per permanent number (every model named: 60 bytes) */
static int put_num(unsigned char* p, int cap, int n, unsigned x)
{
    for (;; x >>= 7) {
        if (n >= cap) return cap + 1;
        p[n++] = (unsigned char)(x >= 0x80 ? x | 0x80 : x);
        if (x < 0x80) return n;
    }
}
static int get_num(const unsigned char* p, int n, int* i, int lim)   /* 0..lim-1, or -1 */
{
    unsigned x = 0;
    for (int s = 0; *i < n && s < 21; s += 7) {
        unsigned c = p[(*i)++];
        x |= (c & 0x7F) << s;
        if (!(c & 0x80)) return x < (unsigned)lim ? (int)x : -1;
    }
    return -1;
}
static int put_set(unsigned char* p, int cap, int n, const BrnSet* s)
{
    int bytes = 0;
    for (int i = 1; i < BRN_LOOK_MODELS; i++) if (brn_set_has(s, i)) bytes = i / 8 + 1;
    n = put_num(p, cap, n, (unsigned)bytes);
    if (n + bytes > cap) return cap + 1;
    for (int i = 0; i < bytes; i++) p[n++] = (unsigned char)(s->w[i / 4] >> i % 4 * 8);
    return n;
}
static int get_set(const unsigned char* p, int n, int* i, BrnSet* s)
{
    int k = get_num(p, n, i, BRN_LOOK_MODELS / 8 + 1);
    if (k < 0 || k > n - *i) return -1;
    for (int b = 0; b < k; b++) s->w[b / 4] |= (uint32_t)p[(*i)++] << b % 4 * 8;
    if (s->w[0] & 1) return -1;   /* (no model 0, and none after the last) */
    for (int m = MODELS + 1; m < BRN_LOOK_MODELS; m++) if (brn_set_has(s, m)) return -1;
    return 0;
}

int brn_look_pack(const BrnLook* l, unsigned char* p, int cap)
{
    int n = put_num(p, cap, 0, (unsigned)(l->kind + 8 * l->groups));
    if (l->kind == BRN_LOOK_MODEL) n = put_num(p, cap, n, (unsigned)l->num);
    if (l->kind == BRN_LOOK_LIST) {
        for (int i = 0; i < l->groups; i++) {
            n = put_num(p, cap, n, (unsigned)(l->group[i].neg + 2 * l->group[i].type));
            n = put_num(p, cap, n, (unsigned)l->group[i].a);
            if (l->group[i].type == G_BEGIN) n = put_num(p, cap, n, (unsigned)l->group[i].b);
        }
        n = put_set(p, cap, n, &l->in);
        n = put_set(p, cap, n, &l->out);
    }
    return n > cap ? -1 : n;
}

int brn_look_unpack(const unsigned char* p, int n, int* i, BrnLook* l)
{
    char t[BRN_LOOK_TEXT];
    int k = get_num(p, n, i, 8 * (BRN_LOOK_GROUPS + 1));
    memset(l, 0, sizeof(*l));
    if (k < 0 || k % 8 > BRN_LOOK_LIST || (k >= 8 && k % 8 != BRN_LOOK_LIST)) return -1;
    l->kind = k % 8;
    l->groups = k / 8;
    if (l->kind == BRN_LOOK_MODEL && (l->num = get_num(p, n, i, MODELS + 1)) < 1) return -1;
    if (l->kind == BRN_LOOK_LIST) {
        for (k = 0; k < l->groups; k++) {
            int f = get_num(p, n, i, 2 * (G_BEGIN + 1)), a, b = 0;
            if (f < 0 || (a = get_num(p, n, i, f / 2 == G_TAG ? TAGS : f / 2 == G_CHARACTER ? PEOPLE : MODELS + 1)) < 0) return -1;
            if (f / 2 == G_BEGIN && (a < 1 || (b = get_num(p, n, i, (int)strlen(models[a - 1].id) + 1)) < 0)) return -1;
            l->group[k].neg = f & 1;
            l->group[k].type = (unsigned char)(f / 2);
            l->group[k].a = (short)a;
            l->group[k].b = (short)b;
        }
        if (get_set(p, n, i, &l->in) || get_set(p, n, i, &l->out)) return -1;
    }
    if ((k = brn_look_text(l, t, sizeof(t))) < 0) return -1;
    brn_look_parse(t, (size_t)k, l);   /* (whatever the bytes said: the canonical form) */
    return 0;
}

/* ---------------------------------------------------------------- the draw */
int brn_look_acts(int num) { return num >= 1 && num <= MODELS && !(models[num - 1].tags & CT_OWNMOTION); }   /* (no human skeleton) */

unsigned brn_looks_make(BrnLooks* o, const BrnLook role[BRN_ROLES], const BrnLook* const pool[2], int unique, unsigned seed)
{
    unsigned empty = 0;
    memset(o, 0, sizeof(*o));
    o->seed = seed;
    o->unique = unique;
    for (int r = 0; r < BRN_ROLES; r++) {
        if (role[r].kind == BRN_LOOK_ORIGINAL) o->role[r].num = BRN_DRAW_ORIGINAL;
        if (role[r].kind == BRN_LOOK_MODEL) o->role[r].num = (short)role[r].num;
        if (role[r].kind != BRN_LOOK_RANDOM && role[r].kind != BRN_LOOK_LIST) continue;
        brn_look_set(role[r].kind == BRN_LOOK_RANDOM ? pool[r >= BRN_PERSONS] : &role[r], &o->role[r].pool);
        for (int m = 1; m <= MODELS; m++) if (!brn_look_acts(m)) brn_set_del(&o->role[r].pool, m);
        if (brn_set_count(&o->role[r].pool)) o->role[r].num = BRN_DRAW_POOL;
        else empty |= 1u << r;
    }
    return empty;
}

int brn_looks_any(const BrnLooks* o)
{
    for (int r = 0; r < BRN_ROLES; r++) if (o->role[r].num != BRN_DRAW_DEFAULT) return 1;
    return 0;
}

static uint64_t mix(uint64_t x)   /* splitmix64 */
{
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return x ^ x >> 31;
}

/* Every model of a role's pool gets a number from the seed, the role, the scene and its own permanent number, and the highest
   wins: neither what is imported nor any order changes a pick, and a model more or less in the pool only the picks that
   are that model. unique: the models and persons of the fixed roles, and the characters who stay themselves, are
   taken first, then each drawn role's in turn, the player's first; with nobody left in the pool, repeats. */
void brn_looks_draw(const BrnLooks* o, unsigned scene, short num[BRN_ROLES])
{
    int model[BRN_ROLES], n = 0;
    const char* person[BRN_ROLES];
    for (int r = 0; r < BRN_ROLES; r++) {
        int m = o->role[r].num;
        if (m > MODELS || m < BRN_DRAW_POOL) m = BRN_DRAW_DEFAULT;
        num[r] = (short)m;
        if (r >= BRN_PERSONS) continue;   /* (an enemy takes nobody's look away) */
        if (m == BRN_DRAW_POOL || (m <= 0 && r == BRN_ROLE_PLAYER)) continue;
        model[n] = m > 0 ? m : 0;
        person[n++] = m <= 0 ? brn_role_name[r] : person_of(m)->person == 1 ? models[m - 1].character : NULL;
    }
    for (int r = 0; r < BRN_PERSONS; r++) {
        uint64_t h = mix(mix(mix(o->seed) + (uint64_t)r) + (r <= BRN_ROLE_CHRIS ? 0 : scene)), best[2] = { 0, 0 };
        int got[2] = { 0, 0 };   /* 0: the best still free, 1: of all */
        if (num[r] != BRN_DRAW_POOL) continue;
        for (int m = 1; m <= MODELS; m++) {
            uint64_t p = mix(h + (uint64_t)m);
            int taken = 0;
            if (!brn_set_has(&o->role[r].pool, m)) continue;
            for (int k = 0; o->unique && k < n && !taken; k++) taken = model[k] == m || (person[k] && !strcmp(person[k], models[m - 1].character));
            for (int t = taken; t < 2; t++) if (!got[t] || p > best[t]) { best[t] = p; got[t] = m; }
        }
        num[r] = (short)(got[0] ? got[0] : got[1]);   /* (an empty pool: 0, DEFAULT) */
        if (!num[r]) continue;
        model[n] = num[r];
        person[n++] = person_of(num[r])->person == 1 ? models[num[r] - 1].character : NULL;
    }
}

/* an enemy: the room draws a few models as above, and its slots take them in turn (enemymdl.h emodel_pick's way: a room does
   not load a model per enemy, and neighbours differ) */
int brn_looks_enemy(const BrnLooks* o, int r, unsigned room, unsigned slot)
{
    uint64_t h, best[BRN_ROOM_LOOKS];
    int got[BRN_ROOM_LOOKS], n = 0;
    if (r < BRN_PERSONS || r >= BRN_ROLES) return BRN_DRAW_DEFAULT;
    if (o->role[r].num != BRN_DRAW_POOL) return o->role[r].num > MODELS || o->role[r].num < BRN_DRAW_POOL ? BRN_DRAW_DEFAULT : o->role[r].num;
    h = mix(mix(mix(o->seed) + (uint64_t)r) + room);
    for (int m = 1; m <= MODELS; m++) {
        uint64_t p = mix(h + (uint64_t)m);
        int k = n;
        if (!brn_set_has(&o->role[r].pool, m)) continue;
        while (k > 0 && p > best[k - 1]) k--;
        if (k >= BRN_ROOM_LOOKS) continue;
        n += n < BRN_ROOM_LOOKS;
        for (int j = n - 1; j > k; j--) { best[j] = best[j - 1]; got[j] = got[j - 1]; }
        best[k] = p;
        got[k] = m;
    }
    return n ? got[(h % (unsigned)n + slot % (unsigned)n) % (unsigned)n] : BRN_DRAW_DEFAULT;
}

int brn_looks_ini(const BrnLooks* o, int each, char* out, size_t cap)
{
    short num[BRN_ROLES];
    size_t at = 0;
    if (!cap) return -1;
    out[0] = 0;
    if (!brn_looks_any(o)) return 0;
    brn_looks_draw(o, 0, num);
#define PUT(...) do { int k_ = snprintf(out + at, cap - at, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= cap - at) return -1; at += (size_t)k_; } while (0)
    PUT("looks_seed = %u\nlooks_unique = %d\nlooks_each = %d\n", o->seed, !!o->unique, !!each);
    for (int r = 0; r < BRN_ROLES; r++) {
        if ((r >= BRN_PERSONS || (each && r > BRN_ROLE_CHRIS)) && o->role[r].num == BRN_DRAW_POOL) {
            PUT("pool_%s = ", brn_role_name[r]);
            for (int b = 0; b <= MODELS / 8; b++) PUT("%02x", (unsigned)(o->role[r].pool.w[b / 4] >> b % 4 * 8 & 0xFF));
            PUT("\n");
        } else if (num[r]) PUT("look_%s = %s\n", brn_role_name[r], num[r] > 0 ? brn_look_id(num[r]) : "original");
    }
#undef PUT
    return (int)at;
}

int brn_looks_line(BrnLooks* o, int* each, const char* key, const char* val)
{
    static const char hex[] = "0123456789abcdef";
    int pool = !strncmp(key, "pool_", 5), r, k;
    if (!strcmp(key, "looks_seed")) {
        unsigned long long x = 0;
        for (k = 0; val[k] >= '0' && val[k] <= '9' && k < 10; k++) x = x * 10 + (unsigned)(val[k] - '0');
        if (!k || val[k] || x > 0xFFFFFFFFu) return -1;
        o->seed = (unsigned)x;
        return 1;
    }
    if (!strcmp(key, "looks_unique") || !strcmp(key, "looks_each")) {
        if ((val[0] != '0' && val[0] != '1') || val[1]) return -1;
        *(key[6] == 'u' ? &o->unique : each) = val[0] == '1';
        return 1;
    }
    if (!pool && strncmp(key, "look_", 5)) return 0;
    for (r = 0; r < BRN_ROLES && strcmp(brn_role_name[r], key + 5); r++) {}
    if (r == BRN_ROLES) return 0;
    if (!pool) {
        if (!(k = strcmp(val, "original") ? brn_look_num(val) : BRN_DRAW_ORIGINAL)) return -1;
        o->role[r].num = (short)k;
        return 1;
    }
    memset(&o->role[r].pool, 0, sizeof(o->role[r].pool));
    for (k = 0; val[k]; k++) {
        const char* h = strchr(hex, val[k]);
        int v = h ? (int)(h - hex) : -1;
        if (v < 0 || k >= BRN_LOOK_MODELS / 4) return -1;
        for (int b = 0; b < 4; b++) if (v >> b & 1) {   /* (two letters a byte, the high half first) */
            int m = k / 2 * 8 + (k & 1 ? 0 : 4) + b;
            if (brn_look_id(m) && !(models[m - 1].tags & (CT_HIDDEN | CT_OWNMOTION))) brn_set_add(&o->role[r].pool, m);
        }
    }
    if (!brn_set_count(&o->role[r].pool)) return -1;
    o->role[r].num = BRN_DRAW_POOL;
    return 1;
}
