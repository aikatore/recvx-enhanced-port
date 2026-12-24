/* The native BIORAND screen's logic (pc/src/host/brn_ui.c): every option of the definition stands on exactly one tab (also
   options and pages nobody foresaw), what the Simple view hides, the pairs' ends, the item shares against the map, and the
   profile files (names, broken, huge and odd files); and that no way options come in gives a run the lock randomizer's locks
   without --dev.   test_brn_ui cvx_options.json cvx_map.json <temp dir> */
#include "../src/host/brn_ui.h"
#include "../biorand/capi.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char* slurp(const char* p, size_t* n)
{
    FILE* f = fopen(p, "rb");
    char* t;
    if (!f) { printf("no %s\n", p); exit(1); }
    fseek(f, 0, SEEK_END), *n = (size_t)ftell(f), rewind(f);
    t = calloc(1, *n + 1);
    if (fread(t, 1, *n, f) != *n) exit(1);
    fclose(f);
    return t;
}

static BuRow row[BU_ROWS];
static unsigned char seen[BRN_ITEMS];
static int count(const BrnDef* d, int all, const int* v, const unsigned char* keep, int* hidden)   /* the options shown; seen */
{
    int n = 0;
    memset(seen, 0, sizeof(seen));
    *hidden = 0;
    for (int t = 0; t < BT_COUNT; t++) {
        int h, r = bu_layout(d, t, all, v, keep, row, &h);
        *hidden += h;
        for (int i = 0; i < r; i++) {
            if (row[i].kind == BU_HEAD || row[i].kind == BU_TABLE_HEAD) { CHECK(i + 1 < r && row[i + 1].kind != BU_HEAD); continue; }
            for (int c = 0; c < BU_COLS; c++) {
                int it = row[i].item[c];
                if (it < 0) continue;
                if (seen[it]++) printf("twice: %s\n", d->item[it].id), fails++;
                else n++;
                CHECK(bu_tab_of(d, it) == t);
            }
        }
    }
    return n;
}

static void put_file(const char* dir, const char* name, const char* text, size_t n)
{
    char p[1400];
    FILE* f;
    snprintf(p, sizeof(p), "%s/%s", dir, name);
    if ((f = fopen(p, "wb"))) { fwrite(text, 1, n, f); fclose(f); }
}

/* a definition of tomorrow: a new page, a new group on a known page, a new kind of item, a pair, a lone "min" */
static const char tomorrow[] = "{\"pages\":[{\"label\":\"Items\",\"groups\":[{\"label\":\"New\",\"items\":["
    "{\"id\":\"items/new/min/a\",\"label\":\"A\",\"type\":\"range\",\"min\":0,\"max\":4,\"step\":1,\"default\":1},"
    "{\"id\":\"items/new/max/a\",\"label\":\"A\",\"type\":\"range\",\"min\":0,\"max\":4,\"step\":1,\"default\":3},"
    "{\"id\":\"items/lone/min\",\"label\":\"B\",\"type\":\"range\",\"min\":0,\"max\":4,\"step\":1,\"default\":1},"
    "{\"id\":\"items/distribution/new/thing\",\"label\":\"C\",\"type\":\"range\",\"min\":0,\"max\":1,\"step\":0.1,\"default\":1}]}]},"
    "{\"label\":\"Characters\",\"groups\":[{\"label\":\"Models\",\"items\":[{\"id\":\"cast/model/claire\",\"label\":\"D\",\"type\":\"dropdown\",\"options\":[\"x\",\"y\"],\"default\":\"x\"}]}]},"
    "{\"label\":\"Weather\",\"groups\":[{\"label\":\"Rain\",\"items\":[{\"id\":\"rain\",\"label\":\"E\",\"type\":\"switch\",\"default\":false}]}]}]}";

static BrnDef d, odd;
static int v[BRN_ITEMS], w[BRN_ITEMS], t[BRN_ITEMS];
static unsigned char keep[BRN_ITEMS];
static char names[PROF_MAX][PROF_NAME], err[200];

static void tabs(void)
{
    int h, k, r;
    for (bu_dev = 1; bu_dev >= 0; bu_dev--) {   /* the lock randomizer's two: with --dev on DOORS, else nowhere */
        int gated = 0;
        k = count(&d, 1, v, NULL, &h);
        CHECK(h == 0);
        for (int i = 0; i < d.n; i++) {
            int lock = !strncmp(d.item[i].id, "locks/", 6), want = bu_dev || !lock;
            gated += !want;
            if (seen[i] != want) printf("%s: %s\n", want ? "on no tab" : "shown without --dev", d.item[i].id), fails++;
            CHECK(!lock || bu_tab_of(&d, i) == BT_DOORS);
        }
        CHECK(k == d.n - gated && gated == (bu_dev ? 0 : 2));
    }
    bu_dev = 0;
    k = brn_def_find(&d, "locks/random");
    CHECK(!bu_gate(&d, v));
    v[k] = 1;
    CHECK(bu_gate(&d, v) && !v[k] && !bu_gate(&d, v));
    v[k] = bu_dev = 1;
    CHECK(!bu_gate(&d, v) && v[k]);
    v[k] = 0;
    r = brn_def_load(&odd, tomorrow, sizeof(tomorrow) - 1, err, sizeof(err));
    if (r) printf("%s\n", err), fails++;
    else {
        brn_cfg_defaults(&odd, w);
        CHECK(count(&odd, 1, w, NULL, &h) == odd.n && h == 0);
        CHECK(count(&odd, 0, w, NULL, &h) == odd.n && h == 0);   /* what no rule names is never hidden */
        CHECK(bu_tab_of(&odd, brn_def_find(&odd, "rain")) == BT_OTHER && bu_tab_of(&odd, 0) == BT_ITEMS);
        CHECK(bu_partner(&odd, 0) == 1 && bu_partner(&odd, 1) == 0 && bu_partner(&odd, 2) == -1);
        brn_def_free(&odd);
    }
    /* the Simple view: only these are left out, and none that is changed or kept */
    count(&d, 0, v, NULL, &h);
    printf("Simple hides %d rows:", h);
    for (int i = 0; i < d.n; i++) {
        const char* id = d.item[i].id;
        int detail = !strncmp(id, "items/stack/", 12) || !strncmp(id, "inventory/health/", 17)
                  || !strncmp(id, "inventory/ink/", 14) || strstr(id, "weapons/ammo/");
        if (!seen[i]) printf(" %s", id);
        CHECK(seen[i] == !detail);
    }
    printf("\n");
    CHECK(bu_layout(&d, BT_DOORS, 0, v, NULL, row, &h) >= 5 && h == 0);
    bu_dev = 0;
    CHECK(count(&d, 0, v, NULL, &r) > 0 && r == 20 && bu_layout(&d, BT_DOORS, 0, v, NULL, row, &h) >= 3 && h == 0);   /* (nor counted as hidden) */
    bu_dev = 1;
    k = brn_def_find(&d, "items/stack/max/ammo/handgun");
    CHECK(k >= 0);
    if (k < 0) return;
    keep[k] = 1;
    count(&d, 0, v, keep, &h);
    CHECK(seen[k] && seen[bu_partner(&d, k)]);
    v[k]--;
    count(&d, 0, v, NULL, &h);
    CHECK(seen[k]);
    v[k]++;
}

static void start_weapons(void)   /* what has no effect with 0, and too few ticks */
{
    int n = brn_def_find(&d, "inventory/weapons/count"), pool = 0, idle = 0, h, r;
    CHECK(d.item[n].count == 4 && v[n] == 0 && !bu_few(&d, v));
    for (int i = 0; i < d.n; i++) {
        int mine = !strncmp(d.item[i].id, "inventory/weapons/", 18) && i != n;
        for (v[n] = 0; v[n] < 4; v[n]++) if (mine || !strncmp(d.item[i].id, "items/", 6)) CHECK((bu_idle(&d, v, i) != NULL) == (mine && v[n] == 1));   /* (0 is its second option) */
        v[n] = 0;
        idle += mine;
    }
    CHECK(idle == 14);
    for (int i = 0; i < d.n; i++) if (!strncmp(d.item[i].id, "inventory/weapons/pool/", 23)) { v[i] = pool++ < 1; CHECK(bu_icon(&d, i) > 0); }
    CHECK(pool == 12);
    for (v[n] = 0; v[n] < 4; v[n]++) CHECK(bu_few(&d, v) == (v[n] == 3));   /* one ticked: too few for 2 only */
    for (int i = 0; i < d.n; i++) if (!strncmp(d.item[i].id, "inventory/weapons/pool/", 23)) v[i] = 0;
    for (v[n] = 0; v[n] < 4; v[n]++) CHECK(bu_few(&d, v) == (v[n] >= 2));
    brn_cfg_defaults(&d, v);
    r = bu_layout(&d, BT_GEAR, 0, v, NULL, row, &h);
    CHECK(r > 4 && row[2].item[0] == n);   /* always shown, below the number of items */
    for (int i = 0, k = 0; i < r; i++) if (row[i].kind == BU_TABLE) { CHECK(row[i].item[0] >= 0 && row[i].item[1] >= 0); CHECK(++k <= 12); }
}

static void looks(void)   /* the model rows: what has no effect, the pools' round trip; the enemies' rates */
{
    int pool = brn_def_find(&d, "looks/pool"), foes = brn_def_find(&d, "looks/enemy/pool"),
        sel = brn_def_find(&d, "enemies/selection"), on = brn_def_find(&d, "enemies/random"),
        rate = brn_def_find(&d, "enemies/rate/hunter"), persons = 0, enemies = 0, n, sum = 0, t[BRN_ITEMS];
    BrnSet s, u;
    for (int i = 0; i < d.n; i++) { persons += bu_group(&d, i) == 1; enemies += bu_group(&d, i) == 2; if (bu_is_pool(&d, i)) CHECK(!bu_group(&d, i) && d.item[i].type == BRN_MODEL); }
    CHECK(persons == 7 && enemies == 6);
    brn_cfg_defaults(&d, v);
    for (int p = 0; p < 2; p++) {   /* picked by hand, the default again, nobody, everybody */
        int it = p ? foes : pool, def = d.item[it].def;
        n = bu_pool(&d, it, def, &s);
        CHECK(n > 10 && bu_pool_value(&d, it, &s) == def);
        for (int m = 1, k = 0; m <= brn_look_models(); m++) if (brn_set_has(&s, m) && k++ % 3) brn_set_del(&s, m), n--;
        CHECK(bu_pool(&d, it, bu_pool_value(&d, it, &s), &u) == n && !memcmp(&s, &u, sizeof(s)) && bu_pool_value(&d, it, &s) != def);
        memset(&s, 0, sizeof(s));
        CHECK(bu_pool(&d, it, bu_pool_value(&d, it, &s), &u) == 0);
        n = 0;
        for (int m = 1; m <= brn_look_models(); m++) if (bu_offered(m)) brn_set_add(&s, m), n++;
        CHECK(n > 300 && bu_pool(&d, it, bu_pool_value(&d, it, &s), &u) == n && !memcmp(&s, &u, sizeof(s)));
    }
    v[on] = 0;
    CHECK(bu_idle(&d, v, rate) && !strcmp(d.item[sel].opt[2], "Custom"));
    v[sel] = 2;
    CHECK(!bu_idle(&d, v, rate));
    bu_shares(&d, v, t);
    CHECK(t[rate] == -1);
    v[on] = 1;
    bu_shares(&d, v, t);
    for (int i = 0; i < d.n; i++) if (!strncmp(d.item[i].id, "enemies/rate/", 13)) { CHECK(t[i] >= 0); sum += t[i]; v[i] = i == rate ? 3 : 0; }
    CHECK(sum > 990 && sum < 1010);
    bu_shares(&d, v, t);
    CHECK(t[rate] == 1000);
    v[rate] = 0;
    bu_shares(&d, v, t);
    CHECK(t[rate] == -1);
    brn_cfg_defaults(&d, v);
}

/* the selectors "Other Characters" and "Enemy Models": the rows below them and what they do to the values */
static int below(int tab, int g, int choice)   /* seen: the options shown; how many rows, headings too */
{
    int h, at = 0, r = bu_shown(&d, v, g, choice, row, bu_layout(&d, tab, 1, v, NULL, row, &h));
    memset(seen, 0, sizeof(seen));
    for (int i = 0; i < r; i++) {
        if (row[i].kind == BU_HEAD) CHECK(i + 1 < r && row[i + 1].kind != BU_HEAD);   /* no heading without rows */
        else if (row[i].kind == BU_SELECT) CHECK(!at++ && i == (g == 1 ? 4 : 0));   /* one, below Claire and Chris; the enemies' first */
        else CHECK(!seen[row[i].item[0]]++);
    }
    CHECK(at == 1);
    if (g == 1) CHECK(row[0].kind == BU_HEAD && seen[brn_def_find(&d, "looks/claire")] && seen[brn_def_find(&d, "looks/chris")] && row[3].kind == BU_HEAD && strcasecmp(row[0].text, row[3].text));
    return r;
}
static void selectors(void)
{
    static BuModels m[2];
    int pool = brn_def_find(&d, "looks/pool"), uni = brn_def_find(&d, "looks/unique"), keeps = brn_def_find(&d, "looks/change"), foes = brn_def_find(&d, "looks/enemy/pool"),
        mon = brn_def_find(&d, "cast/monsters"), claire = brn_def_find(&d, "looks/claire"), chris = brn_def_find(&d, "looks/chris"), steve = brn_def_find(&d, "looks/steve"), foe = brn_def_find(&d, "looks/enemy/tyrant"), voice = brn_def_find(&d, "voices/random"),
        rate = brn_def_find(&d, "enemies/rate/hunter"), old[BRN_ITEMS];
    brn_cfg_defaults(&d, v);
    CHECK(d.item[voice].def == 1);   /* (the voices follow the models unless switched off) */
    for (int g = 1; g <= 2; g++) {
        BuModels* q = &m[g - 1];
        int tab = g == 1 ? BT_CAST : BT_ENEMIES, one = g == 1 ? steve : foe, set = g == 1 ? pool : foes, all = 0;
        CHECK(bu_choice(&d, v, q, g) == BU_ORIGINAL);
        below(tab, g, BU_ORIGINAL);
        for (int i = 0; i < d.n; i++) CHECK(seen[i] == (g == 2 ? !strncmp(d.item[i].id, "enemies/", 8) : i == claire || i == chris));   /* no model, no draw, no voice; the randomizer's and who is played stay */
        bu_choose(&d, v, q, g, BU_RANDOM);
        CHECK(bu_kind(&d, v, g) == BU_RANDOM && bu_choice(&d, v, q, g) == BU_RANDOM);
        below(tab, g, BU_RANDOM);
        CHECK(row[g == 1 ? 5 : 1].kind == BU_HEAD && !strcasecmp(row[g == 1 ? 5 : 1].text, "Random Models") && row[g == 1 ? 6 : 2].item[0] == set);
        for (int i = 0; i < d.n; i++) if (bu_models_of(&d, i, g)) { CHECK(!seen[i]); all++; }
        CHECK(all == 6 && seen[set] && (g == 1 ? seen[uni] && seen[keeps] && seen[voice] : seen[rate]));
        bu_choose(&d, v, q, g, BU_ORIGINAL);
        CHECK(bu_kind(&d, v, g) == BU_ORIGINAL);
        /* one by one: from the values there are, and it stays though all of them are the same */
        bu_choose(&d, v, q, g, BU_SINGLY);
        CHECK(bu_kind(&d, v, g) == BU_ORIGINAL && bu_choice(&d, v, q, g) == BU_SINGLY);
        below(tab, g, BU_SINGLY);
        for (int i = 0; i < d.n; i++) if (bu_tab_of(&d, i) == tab) CHECK(seen[i] == (i != set && (g == 2 || (i != uni && i != keeps && i != voice))));
        CHECK(bu_models_of(&d, row[g == 1 ? 5 : 1].item[0], g));   /* the models right below it */
        v[one] = brn_cfg_model(&d.item[one], "random");
        below(tab, g, BU_SINGLY);
        for (int i = 0; i < d.n; i++) CHECK(seen[i] == (bu_tab_of(&d, i) == tab));   /* somebody draws: every option of the tab */
        v[one] = brn_cfg_model(&d.item[one], "cvx/wesker-cutscene");
        CHECK(bu_kind(&d, v, g) == BU_SINGLY);
        below(tab, g, BU_SINGLY);
        CHECK(!seen[set] && seen[one]);
        /* there and back: the choices are back; other values loaded (m cleared): the choice they are */
        memcpy(old, v, sizeof(old));
        bu_choose(&d, v, q, g, BU_RANDOM), bu_choose(&d, v, q, g, BU_ORIGINAL);
        CHECK(bu_kind(&d, v, g) == BU_ORIGINAL);
        bu_choose(&d, v, q, g, BU_SINGLY);
        CHECK(!memcmp(old, v, sizeof(old)));
        memset(m, 0, sizeof(m));
        CHECK(bu_choice(&d, v, q, g) == BU_SINGLY);
        brn_cfg_defaults(&d, v);
        memset(m, 0, sizeof(m));
    }
    /* who is played: no selector writes or reads them, but the draw and the voices show for them too */
    v[claire] = brn_cfg_model(&d.item[claire], "random"), v[chris] = brn_cfg_model(&d.item[chris], "cvx/wesker-cutscene");
    memcpy(old, v, sizeof(old));
    CHECK(bu_kind(&d, v, 1) == BU_ORIGINAL);
    for (int to = BU_RANDOM; to >= 0; to--) {
        bu_choose(&d, v, &m[0], 1, to);
        CHECK(v[claire] == old[claire] && v[chris] == old[chris] && bu_choice(&d, v, &m[0], 1) == to);
        below(BT_CAST, 1, to);
        CHECK(seen[pool] && seen[uni] && seen[keeps] && seen[voice] && !seen[steve]);
    }
    v[claire] = d.item[claire].def;
    below(BT_CAST, 1, BU_ORIGINAL);
    CHECK(!seen[pool] && seen[voice]);
    brn_cfg_defaults(&d, v);
    memset(m, 0, sizeof(m));
    v[mon] = 1;   /* the cutscenes' monsters: a character's row, drawn from the enemies' models */
    CHECK(bu_kind(&d, v, 1) == BU_SINGLY && bu_kind(&d, v, 2) == BU_ORIGINAL);
    below(BT_CAST, 1, BU_SINGLY);
    CHECK(!seen[pool] && seen[mon]);
    below(BT_ENEMIES, 2, BU_SINGLY);
    CHECK(seen[foes]);
    brn_cfg_defaults(&d, v);
}

static void pairs(void)   /* neither end passes the other */
{
    int k = 0;
    for (int i = 0; i < d.n; i++) {
        BuRow b;
        int m = bu_partner(&d, i);
        if (strstr(d.item[i].id, "/min") && m < 0) printf("no pair: %s\n", d.item[i].id), fails++;
        if (m < 0 || bu_describe(&d, i, &b)) continue;
        k++;
        CHECK(b.kind == BU_PAIR && b.item[0] == i && b.item[1] == m && bu_partner(&d, m) == i);
        v[i] = v[m] = 1;
        CHECK(!bu_set(&d, v, i, 2) && v[i] == 1 && v[m] == 1);
        CHECK(!bu_set(&d, v, m, 0) && v[i] == 1 && v[m] == 1);
        bu_set(&d, v, m, 9999);
        CHECK(v[m] == d.item[m].count - 1 && v[i] == 1);
        CHECK(bu_set(&d, v, i, -5) && v[i] == 0);
        v[i] = 1, v[m] = 0;
        bu_order(&d, v);
        CHECK(v[i] == 1 && v[m] == 1);
    }
    printf("%d pairs\n", k);
    brn_cfg_defaults(&d, v);
}

static void shares(const char* map_file)   /* their table is the map's, and they add up */
{
    size_t n;
    int k = 0, r = 0;
    char* text = slurp(map_file, &n);
    BjNode* map = bj_parse(text, n, err, sizeof(err));
    const BjNode* it;
    free(text);
    CHECK(map != NULL);
    for (it = map ? bj_get(map, "items")->kid : NULL; it; it = it->next) {
        char id[96];
        const char* kind = bj_str(bj_get(it, "kind"));
        const BjNode* am = bj_get(it, "ammo");
        int e = 0, na = 0;
        snprintf(id, sizeof(id), "items/distribution/%s", kind);
        if (brn_def_find(&d, id) < 0) {
            snprintf(id, sizeof(id), "items/weapon/enabled/%s", kind);
            if (brn_def_find(&d, id) < 0) continue;
        }
        while (e < bu_kinds_n && bu_kinds[e].id != atoi(it->key)) e++;
        if (e == bu_kinds_n || strcmp(bu_kinds[e].kind, kind)) {
            if (!strncmp(kind, "ammo/", 5)) {   /* ammunition no weapon lists is never placed: no need for it there */
                int listed = 0;
                for (const BjNode* g = bj_get(map, "items")->kid; g; g = g->next)
                    for (int a = 0; bj_get(g, "ammo") && a < bj_get(g, "ammo")->n; a++) listed |= !strcmp(bj_at(bj_get(g, "ammo"), a)->s, it->key);
                if (!listed) continue;
            }
            printf("missing in bu_kinds: %s %s\n", it->key, kind), fails++;
            continue;
        }
        k++;
        for (int a = 0; am && a < am->n; a++) {
            int x = atoi(bj_at(am, a)->s), in = 0;
            snprintf(id, sizeof(id), "%d", x);
            snprintf(id, sizeof(id), "items/distribution/%s", bj_str(bj_get(bj_get(bj_get(map, "items"), id), "kind")));
            if (brn_def_find(&d, id) < 0) continue;
            for (int c = 0; c < 4; c++) in |= bu_kinds[e].ammo[c] == x;
            CHECK(in);
            na++;
        }
        for (int c = 0; c < 4; c++) na -= bu_kinds[e].ammo[c] != 0;
        CHECK(na == 0);
    }
    CHECK(k + 1 == bu_kinds_n);   /* (and the knife, for its icon) */
    for (int e = 1; e < bu_kinds_n; e++) CHECK(bu_kinds[e - 1].id < bu_kinds[e].id);
    bj_free(map);
    for (int i = 0; i < d.n; i++) if (!strncmp(d.item[i].id, "items/distribution/", 19)) CHECK(bu_icon(&d, i) > 0);
    bu_shares(&d, v, t);
    for (int i = 0; i < d.n; i++) if (t[i] > 0) { r += t[i]; printf("  %s %d.%d\n", d.item[i].id + 19, t[i] / 10, t[i] % 10); }
    CHECK(r > 990 && r < 1010);
    for (int i = 0; i < d.n; i++) if (!strncmp(d.item[i].id, "items/distribution/", 19)) v[i] = 0;
    k = brn_def_find(&d, "items/distribution/ink");
    v[k] = 1;
    bu_shares(&d, v, t);
    CHECK(t[k] == 1000);   /* the only one there is */
    k = brn_def_find(&d, "items/distribution/ammo/magnum");
    v[k] = 5;
    v[brn_def_find(&d, "items/weapon/enabled/weapon/magnum")] = 0;
    bu_shares(&d, v, t);
    CHECK(t[k] == 0);      /* no weapon for it */
    v[brn_def_find(&d, "items/random")] = 0;
    bu_shares(&d, v, t);
    CHECK(t[k] == -1);
    brn_cfg_defaults(&d, v);
}

static void profile_names(void)
{
    static const char* const bad[][2] = {
        { "", "Profile" }, { "   ", "Profile" }, { "...", "Profile" }, { "..", "Profile" }, { "../../etc/passwd", "_.._etc_passwd" }, { "a/b\\c", "a_b_c" },
        { "C:\\x", "C__x" }, { "con", "_con" }, { "NUL.txt", "_NUL.txt" }, { "Com1", "_Com1" }, { "COM1 .x", "_COM1 .x" }, { "lpt9.", "_lpt9" },
        { "Console", "Console" }, { "COM", "COM" }, { "a\nb\x7f", "a_b_" }, { " hard mode. ", "hard mode" }, { "x\xff\xfe", "x__" },
        { "\xc3\xa4\xe6\x97\xa5", "\xc3\xa4\xe6\x97\xa5" }, { "\xc0\xaf", "__" }, { "\xed\xa0\x80", "___" },
    };
    char lng[400] = "", s[PROF_NAME];
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        prof_clean(s, sizeof(s), bad[i][0]);
        if (strcmp(s, bad[i][1])) printf("name \"%s\": \"%s\", not \"%s\"\n", bad[i][0], s, bad[i][1]), fails++;
    }
    for (int i = 0; i < 90; i++) strcat(lng, "\xe6\x97\xa5");   /* cut between letters */
    prof_clean(s, sizeof(s), lng);
    CHECK(strlen(s) < PROF_NAME_NEW && strlen(s) % 3 == 0 && strlen(s) > 40);
}

#define PUTS(name, t) put_file(dir, name, t, sizeof(t) - 1)
static void profile_files(const char* tmp)
{
    static const char* const no[] = { "broken", "empty", "list", "other", "binary", "deep", "gone" };
    char dir[1200], p[1400], s[PROF_NAME], *text;
    size_t n;
    int r, left, seg = brn_def_find(&d, "doors/segments"), rooms = brn_def_find(&d, "doors/rooms"), items = brn_def_find(&d, "items/random");
    snprintf(dir, sizeof(dir), "%s/biorand/profiles", tmp);
    for (int i = prof_list(dir, names, PROF_MAX); i-- > 0;) prof_delete(dir, names[i]);   /* (an earlier run's) */
    for (int i = 0; i < d.n; i++) w[i] = d.item[i].count - 1;   /* everything at its end */
    w[brn_def_find(&d, "looks/wesker")] = brn_cfg_model(&d.item[brn_def_find(&d, "looks/wesker")], "darkside/krauser");
    w[brn_def_find(&d, "looks/pool")] = brn_cfg_model(&d.item[brn_def_find(&d, "looks/pool")], "#human -@leon");
    CHECK(!prof_save(dir, "One", &d, w));
    CHECK(!prof_load(dir, "One", &d, v, &left, err, sizeof(err)) && !memcmp(v, w, sizeof(int) * (size_t)d.n));
    CHECK(!prof_save(dir, "\xc3\x84rger", &d, w));
    CHECK(prof_save(dir, "../out", &d, w) && prof_save(dir, "", &d, w) && prof_load(dir, "../out", &d, v, &left, err, sizeof(err)) == -1);
    CHECK(prof_find(dir, "oNE", s) && !strcmp(s, "One") && !prof_find(dir, "Two", s));
    snprintf(p, sizeof(p), "%s/One.json", dir);
    text = slurp(p, &n);
    CHECK(!strstr(text, "seed"));
    free(text);
    CHECK(prof_rename(dir, "One", "\xc3\x84rger") == 1 && prof_rename(dir, "One", "a/b") == -1 && prof_rename(dir, "Gone", "Two") == -1);
    CHECK(prof_rename(dir, "One", "ONE") == 0 && prof_rename(dir, "ONE", "Two") == 0);
    CHECK(prof_list(dir, names, PROF_MAX) == 2 && !strcmp(names[0], "Two"));
    CHECK(prof_delete(dir, "\xc3\x84rger") == 0 && !prof_find(dir, "\xc3\x84rger", s));
    /* what does not read changes nothing */
    PUTS("broken.json", "{\"config\":{\"doors/random\":fal");
    PUTS("empty.json", "");
    PUTS("list.json", "[1,2,3]");
    PUTS("other.json", "{\"hello\":\"world\"}");
    PUTS("binary.json", "\0\1\2\xff\xfe{}");
    text = malloc(BRN_PROFILE_IN + 1);
    put_file(dir, "deep.json", memset(text, '[', 60000), 60000);
    put_file(dir, "huge.json", memset(text, ' ', BRN_PROFILE_IN + 1), BRN_PROFILE_IN + 1);
    free(text);
    PUTS("odd.json", "\xef\xbb\xbf{\"seed\":5,\"config\":{\"nobody/knows\":3,\"doors/segments\":99,\"doors/rooms\":\"many\",\"inventory/min\":7,\"inventory/max\":2,}}");
    PUTS("old.json", "{\"config\":{\"items/hidden/keys\":false,\"inventory/primary/none\":false,\"inventory/secondary/none\":false,\"inventory/primary/weapon/smg\":false}}");
    PUTS("bare.json", "{\"doors/random\":false}");
#ifndef _WIN32
    PUTS("con\ntrol.json", "{}");
    PUTS("bad\xff.json", "{}");
#endif
    memcpy(v, w, sizeof(v));
    for (int i = 0; i < 7; i++) {
        r = prof_load(dir, no[i], &d, v, &left, err, sizeof(err));
        if (r != (i == 6 ? -1 : -3) || memcmp(v, w, sizeof(v))) printf("%s: %d\n", no[i], r), fails++;
    }
    CHECK(prof_load(dir, "huge", &d, v, &left, err, sizeof(err)) == -2 && !memcmp(v, w, sizeof(v)));
    CHECK(!prof_load(dir, "odd", &d, v, &left, err, sizeof(err)));
    CHECK(left == 2);                               /* nobody/knows, and rooms' text */
    CHECK(v[seg] == d.item[seg].count - 1);         /* clamped */
    CHECK(v[rooms] == d.item[rooms].def);           /* no number: the default */
    CHECK(v[brn_def_find(&d, "inventory/min")] == v[brn_def_find(&d, "inventory/max")]);   /* never crossed */
    CHECK(v[items] == d.item[items].def);           /* missing */
    CHECK(!prof_load(dir, "bare", &d, v, &left, err, sizeof(err)) && v[brn_def_find(&d, "doors/random")] == 0);
    r = brn_def_find(&d, "inventory/weapons/count");
    CHECK(!prof_load(dir, "old", &d, v, &left, err, sizeof(err)) && left == 0 && v[r] == 3);   /* nothing "not known here" */
    memcpy(w, v, sizeof(w));
    CHECK(!prof_save(dir, "old", &d, v) && !prof_load(dir, "old", &d, v, &left, err, sizeof(err)) && left == 0 && !memcmp(v, w, sizeof(int) * (size_t)d.n));
    r = prof_list(dir, names, PROF_MAX);
    CHECK(r == 11);
    for (int i = 0; i < r; i++) CHECK(!strchr(names[i], '\n') && !strchr(names[i], '\xff'));
    CHECK(prof_list(dir, names, 3) == 3);
}

static void presets(const char* file)   /* the ready-made profiles: whole, known and only with what everybody has */
{
    size_t n;
    char *text = slurp(file, &n), a[BRN_NAME_MAX], s[1200], *out = malloc(BRN_PROFILE_MAX);
    BjNode* all = bj_parse(text, n, err, sizeof(err));
    int lock = brn_def_find(&d, "locks/random"), dev = bu_dev;
    CHECK(all && all->type == BJ_ARR && all->n >= 3);
    brn_cfg_defaults(&d, w);
    bu_dev = 1;   /* (a lock option in one must show, not be gated off) */
    for (int i = 0; all && i < all->n; i++) {
        const BjNode* p = bj_at(all, i);
        const char *name = bj_str(bj_get(p, "name")), *desc = bj_str(bj_get(p, "description"));
        BrnCounts c;
        CHECK(name && *name && desc && *desc && bj_get(p, "config"));
        if (!name || !desc) continue;
        CHECK(!prof_preset(p, &d, v) && memcmp(v, w, sizeof(int) * (size_t)d.n) && !v[lock]);
        for (int k = 0; k < i; k++) CHECK(strcmp(name, bj_str(bj_get(bj_at(all, k), "name"))));
        for (const BjNode* k = bj_get(p, "config")->kid; k; k = k->next) {   /* no value twice, turned round or out of its range; nobody's imports */
            int x = brn_def_find(&d, k->key), o[BRN_ITEMS];
            const BjNode one = { .type = BJ_OBJ, .kid = &(BjNode){ .type = k->type, .b = k->b, .s = k->s, .key = k->key }, .n = 1 };
            CHECK(x >= 0 && bj_get(bj_get(p, "config"), k->key) == k);
            if (x < 0) continue;
            brn_cfg_read(&d, &one, o);
            if (o[x] != v[x]) printf("%s: %s is put right\n", name, k->key), fails++;
            if (d.item[x].type == BRN_MODEL) CHECK(!strcmp(k->s, "original") || !strcmp(k->s, "random"));
        }
        /* saved as the player's own it is a profile like any other */
        CHECK(brn_profile_write(&d, v, name, desc, out, BRN_PROFILE_MAX) > 0);
        CHECK(!brn_profile_read(&d, out, strlen(out), t, a, sizeof(a), s, sizeof(s), &c, err, sizeof(err)) && !c.ignored && !c.missing &&
              !strcmp(a, name) && !strcmp(s, desc) && !memcmp(t, v, sizeof(int) * (size_t)d.n));
    }
    bu_dev = dev;
    bj_free(all);
    free(text);
    free(out);
}

static int run_locks(const int* x)   /* the lock randomizer's locks in the run of these options (run.json's locks/<pair>), -1 no run */
{
    static char cfg[BRN_CFG_MAX], out[1 << 18];
    const BjNode* dec;
    BjNode* r;
    int n = brn_cfg_write(&d, x, cfg, sizeof(cfg)) < 0 ? -1 : brn_decisions(7, cfg, out, sizeof(out)), k = 0;
    if (n < 0 || !(r = bj_parse(out, (size_t)n, err, sizeof(err)))) return -1;
    dec = bj_get(r, "decisions");
    if (!bj_get(dec, "locks")) k = -1;
    else for (const BjNode* e = dec->kid; e; e = e->next) k += !strncmp(e->key, "locks/", 6);
    bj_free(r);
    return k;
}

/* the options of a run made without --dev, by every way they come in: never a lock of the lock randomizer's */
static void no_locks(const char* tmp, const char* file)
{
    BjNode on = { .type = BJ_BOOL, .b = 1, .key = "locks/random" }, cfg = { .type = BJ_OBJ, .key = "config", .kid = &on, .n = 1 };
    const BjNode with = { .type = BJ_OBJ, .kid = &cfg, .n = 1 };
    char dir[1200], code[BRN_CODE_MAX];
    int lock = brn_def_find(&d, "locks/random"), dev = bu_dev, left;
    unsigned seed;
    size_t n;
    char* text = slurp(file, &n);
    BjNode* all = bj_parse(text, n, err, sizeof(err));
    snprintf(dir, sizeof(dir), "%s/biorand/profiles", tmp);
    bu_dev = 0;
    brn_cfg_defaults(&d, w);
    CHECK(run_locks(w) == 0);                       /* the defaults */
    for (int i = 0; all && i < all->n; i++) {       /* the ready-made profiles */
        prof_preset(bj_at(all, i), &d, v);
        CHECK(run_locks(v) == 0);
    }
    prof_preset(&with, &d, v);                      /* ... one with locks in it */
    CHECK(run_locks(v) == 0);
    w[lock] = 1;
    CHECK(run_locks(w) > 0);                        /* (the generator makes them, and this check sees them) */
    CHECK(!prof_save(dir, "locks", &d, w) && !prof_load(dir, "locks", &d, v, &left, err, sizeof(err)));   /* a profile file */
    CHECK(run_locks(v) == 0);
    prof_delete(dir, "locks");
    CHECK(brn_code_write(&d, 7, w, BRN_GENERATOR_VERSION, code, sizeof(code)) > 0 && !brn_code_read(&d, code, BRN_GENERATOR_VERSION, &seed, v, NULL, 0));
    CHECK(bu_gate(&d, v));                          /* a run code: refused by this (brn_menu.c code_locks) */
    CHECK(run_locks(v) == 0);                       /* biorand-native.json, and GENERATE itself (brn_menu.c load, flow_begin) */
    bu_dev = dev;
    bj_free(all);
    free(text);
}

int main(int argc, char** argv)
{
    char* text;
    size_t n;
    if (argc < 5) return 2;
    text = slurp(argv[1], &n);
    if (brn_def_load(&d, text, n, err, sizeof(err))) { printf("%s\n", err); return 1; }
    free(text);
    brn_cfg_defaults(&d, v);
    tabs();
    start_weapons();
    pairs();
    looks();
    selectors();
    shares(argv[2]);
    profile_names();
    profile_files(argv[3]);
    presets(argv[4]);
    no_locks(argv[3], argv[4]);
    brn_def_free(&d);
    if (fails) printf("FAILED %d\n", fails); else printf("ok\n");
    return fails != 0;
}
