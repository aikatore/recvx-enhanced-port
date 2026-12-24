/* ctest "brn_config": native BioRand's JSON reader and configuration (pc/biorand/core): what a user's file may hold
   (BOM, comments, trailing commas), malformed texts refused, numbers read into fixed point without float, the
   canonical form (sorted, defaults filled, clamped and snapped), and the shipped definition (pc/biorand/data/
   cvx_options.json) loads: at most 6 pages, unique ids, the five types, valid defaults, rules naming switches. Then who looks
   like whom (brn_looks.h): the value parser with garbage, the draw (golden, no double person, nothing local in it), profiles,
   and every model named in every option through the configuration, the profile, the run code and mod.ini.
     test_brn_config <cvx_options.json> */
#include "../core/brn_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define GOLDEN_DRAWS 0xf4054c0093382290ull
#define GOLDEN_ENEMIES 0xb94d78439bffe480ull
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static BjNode* parse(const char* s) { char err[96]; return bj_parse(s, strlen(s), err, sizeof(err)); }
static int fixed(const char* s, int scale)
{
    BjNode* n = parse(s);
    int v = -12345;
    if (!n || bj_fixed(n, scale, &v)) v = -99999;
    bj_free(n);
    return v;
}

static void json_tests(void)
{
    char err[96];
    BjNode* n = parse("\xEF\xBB\xBF// a comment\n{ \"a\": [1, 2, 3,], /* more */ \"b\": \"x\\u00e9\\ud83d\\ude00\\n\", \"c\": true, \"d\": null, \"a\": false, }\n");
    CHECK(n && n->type == BJ_OBJ && n->n == 5);
    CHECK(bj_get(n, "a") && bj_get(n, "a")->type == BJ_BOOL && !bj_get(n, "a")->b);   /* (the last duplicate) */
    CHECK(bj_str(bj_get(n, "b")) && !strcmp(bj_str(bj_get(n, "b")), "x\xC3\xA9\xF0\x9F\x98\x80\n"));
    CHECK(bj_get(n, "c")->b == 1 && bj_get(n, "d")->type == BJ_NULL && !bj_get(n, "e"));
    CHECK(bj_at(n->kid, 2) && !strcmp(bj_at(n->kid, 2)->s, "3") && !bj_at(n->kid, 3));
    bj_free(n);
    {   /* refused, each with its line */
        static const char* const bad[] = { "", "{", "[1 2]", "{\"a\" 1}", "{a: 1}", "\"open", "[1,,]", "tru", "01x", "1.", "-", "{} {}", "[\"a\nb\"]",
                                           "\"\\q\"", "/* open", "[1e]", "\"\\u12\"" };
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            n = bj_parse(bad[i], strlen(bad[i]), err, sizeof(err));
            if (n || strncmp(err, "line ", 5)) { printf("FAIL: \"%s\" was not refused (%s)\n", bad[i], err); fails++; }
            bj_free(n);
        }
        char deep[200];
        memset(deep, '[', 100); deep[100] = 0;
        CHECK(!bj_parse(deep, 100, err, sizeof(err)) && strstr(err, "deep"));
    }
    /* fixed point, no float: rounding half away from zero, exponents and overflow refused */
    CHECK(fixed("0.25", 10000) == 2500 && fixed("0.6", 10000) == 6000 && fixed("1", 10000) == 10000);
    CHECK(fixed("0.123456", 10000) == 1235 && fixed("0.12344", 10000) == 1234 && fixed("-1.5", 1) == -2 && fixed("7", 1) == 7);
    CHECK(fixed("1e3", 1) == -99999 && fixed("3000000000", 1) == -99999 && fixed("300000", 10000) == -99999 && fixed("\"1\"", 1) == -99999);
    {
        char b[24];
        CHECK(!strcmp(bj_fixed_text(2500, 10000, b, sizeof(b)), "0.25") && !strcmp(bj_fixed_text(6000, 10000, b, sizeof(b)), "0.6"));
        CHECK(!strcmp(bj_fixed_text(10000, 10000, b, sizeof(b)), "1") && !strcmp(bj_fixed_text(-500, 10000, b, sizeof(b)), "-0.05"));
        CHECK(!strcmp(bj_fixed_text(4, 1, b, sizeof(b)), "4") && !strcmp(bj_fixed_text(1250, 100, b, sizeof(b)), "12.5"));
    }
    {
        char out[32];
        size_t len = 0;
        CHECK(!bj_put_str(out, sizeof(out), &len, "a\"b\\c\n\x01") && !strcmp(out, "\"a\\\"b\\\\c\\n\\u0001\""));
        len = 0;
        CHECK(bj_put_str(out, 6, &len, "toolong") == -1 && len == 0);
    }
}

static const char* const DEF =
    "{ \"pages\": [ { \"label\": \"P\", \"groups\": [ { \"label\": \"G\", \"items\": ["
    "  { \"id\": \"z/on\", \"type\": \"switch\", \"default\": true },"
    "  { \"id\": \"a/pick\", \"type\": \"dropdown\", \"options\": [\"One\", \"Two\", \"Thr\\\"ee\"], \"default\": \"Two\" },"
    "  { \"id\": \"m/pct\", \"type\": \"percent\", \"min\": 0, \"max\": 1, \"step\": 0.05, \"default\": 0.25 },"
    "  { \"id\": \"m/n\", \"type\": \"range\", \"min\": 1, \"max\": 4, \"default\": 4 },"
    "  { \"id\": \"m/frac\", \"type\": \"range\", \"min\": 0, \"max\": 1, \"step\": 0.1, \"default\": 0.5 } ] } ] } ],"
    "  \"internal\": { \"requires\": { \"m/n\": \"z/on\" } } }";

static void config_tests(void)
{
    BrnDef* d = calloc(1, sizeof(*d));
    char err[128], out[512];
    int v[BRN_ITEMS];
    BjNode* c;
    CHECK(!brn_def_load(d, DEF, strlen(DEF), err, sizeof(err)));
    CHECK(d->n == 5 && d->npages == 1 && d->item[2].scale == 10000 && d->item[2].count == 21 && d->item[3].scale == 1 && d->item[4].scale == 10000);
    CHECK(d->item[3].needs && !strcmp(d->item[3].needs, "z/on") && d->item[0].first && !d->item[1].first);
    brn_cfg_defaults(d, v);
    CHECK(brn_cfg_write(d, v, out, sizeof(out)) > 0);
    CHECK(!strcmp(out, "{\"a/pick\":\"Two\",\"m/frac\":0.5,\"m/n\":4,\"m/pct\":0.25,\"z/on\":true}"));
    CHECK(brn_cfg_write(d, v, out, 20) == -1);
    {   /* a run code of a definition with another option in the same place is none here */
        char* other = strdup(DEF), code[BRN_CODE_MAX];
        BrnDef* o = calloc(1, sizeof(*o));
        unsigned seed;
        strstr(other, "a/pick")[0] = 'b';
        CHECK(!brn_def_load(o, other, strlen(other), err, sizeof(err)) && brn_code_write(o, 3, v, "0.7.0", code, sizeof(code)) > 0);
        CHECK(!brn_code_read(o, code, "0.7.0", &seed, v, NULL, 0) && brn_code_read(d, code, "0.7.0", &seed, v, NULL, 0) == -1);
        brn_def_free(o);
        free(o);
        free(other);
    }
    /* unknown keys dropped, wrong types kept at the default, numbers clamped and snapped (half up) */
    c = parse("{ \"z/on\": false, \"a/pick\": \"Thr\\\"ee\", \"m/pct\": 0.33, \"m/n\": 9, \"m/frac\": \"0.2\", \"other\": 1, }");
    brn_cfg_read(d, c, v);
    bj_free(c);
    CHECK(brn_cfg_write(d, v, out, sizeof(out)) > 0);
    CHECK(!strcmp(out, "{\"a/pick\":\"Thr\\\"ee\",\"m/frac\":0.5,\"m/n\":4,\"m/pct\":0.35,\"z/on\":false}"));
    c = parse("{ \"m/pct\": -3, \"m/n\": 0, \"a/pick\": \"none\", \"m/frac\": 0.249 }");
    brn_cfg_read(d, c, v);
    bj_free(c);
    brn_cfg_write(d, v, out, sizeof(out));
    CHECK(!strcmp(out, "{\"a/pick\":\"Two\",\"m/frac\":0.2,\"m/n\":1,\"m/pct\":0,\"z/on\":true}"));
    {
        char t[32];
        CHECK(!strcmp(brn_cfg_text(&d->item[2], 5, t, sizeof(t)), "25%") && !strcmp(brn_cfg_text(&d->item[0], 1, t, sizeof(t)), "On"));
        CHECK(!strcmp(brn_cfg_text(&d->item[4], 3, t, sizeof(t)), "0.3") && !strcmp(brn_cfg_text(&d->item[1], 2, t, sizeof(t)), "Thr\"ee"));
    }
    brn_def_free(d);
    {   /* broken definitions are refused */
        static const char* const bad[] = {
            "{ \"pages\": [] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"knob\", \"default\": 1 } ] } ] } ] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"switch\", \"default\": 1 } ] } ] } ] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"switch\", \"default\": true }, { \"id\": \"a\", \"type\": \"switch\", \"default\": true } ] } ] } ] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"range\", \"min\": 0, \"max\": 1, \"step\": 0.3, \"default\": 0 } ] } ] } ] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"range\", \"min\": 0, \"max\": 4, \"default\": 5 } ] } ] } ] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"dropdown\", \"options\": [\"x\"], \"default\": \"y\" } ] } ] } ] }",
            "{ \"pages\": [ { \"groups\": [ { \"items\": [ { \"id\": \"a\", \"type\": \"range\", \"min\": 0, \"max\": 4, \"default\": 1 } ] } ] } ], \"internal\": { \"requires\": { \"a\": \"a\" } } }",
            "{ \"pages\": [ {}, {}, {}, {}, {}, {}, {} ] }",
        };
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
            if (!brn_def_load(d, bad[i], strlen(bad[i]), err, sizeof(err))) { printf("FAIL: definition %d was not refused\n", (int)i); fails++; brn_def_free(d); }
    }
    free(d);
}

/* run codes: every option off its default by some steps, written and read back; mistyped, cut and foreign ones refused */
static void codes(const BrnDef* d)
{
    int v[BRN_ITEMS], w[BRN_ITEMS];
    char c[BRN_CODE_MAX], t[BRN_CODE_MAX + 4], ver[24];
    unsigned seed = 0;
    int n;
    brn_cfg_defaults(d, v);
    CHECK((n = brn_code_write(d, 1u, v, "0.6.0", c, sizeof(c))) > 0 && n < 16 && !strncmp(c, "1-0.6.0-", 8));
    CHECK(brn_code_read(d, c, "0.6.0", &seed, w, NULL, 0) == 0 && seed == 1 && !memcmp(v, w, sizeof(int) * (size_t)d->n));
    for (int k = 1; k < 40; k++) {
        for (int i = 0; i < d->n; i++) v[i] = i % k ? d->item[i].def : (d->item[i].def + k) % d->item[i].count;
        n = brn_code_write(d, 0xFFFFFFFFu - (unsigned)k, v, "0.6.0", c, sizeof(c));
        snprintf(t, sizeof(t), " %s\r\n", c);
        for (char* p = t; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;   /* (either case, blanks around it) */
        CHECK(n > 0 && brn_code_read(d, t, "0.6.0", &seed, w, NULL, 0) == 0 && seed == 0xFFFFFFFFu - (unsigned)k && !memcmp(v, w, sizeof(int) * (size_t)d->n));
    }
    printf("run code with every option changed: %d letters\n", brn_code_write(d, 5, (memset(v, 0, sizeof(v)), v), "0.6.0", c, sizeof(c)));
    n = brn_code_write(d, 77u, v, "0.6.0", c, sizeof(c));
    memset(w, 0x55, sizeof(w));
    seed = 9;
    CHECK(brn_code_read(d, c, "0.7.0", &seed, w, ver, sizeof(ver)) == -2 && !strcmp(ver, "0.6.0"));
    for (int i = 0; i < n; i++) {   /* one letter wrong, or cut there */
        strcpy(t, c);
        t[i] = t[i] == '7' ? '8' : '7';
        CHECK(brn_code_read(d, t, "0.6.0", &seed, w, NULL, 0) != 0);
        t[i] = 0;
        CHECK(brn_code_read(d, t, "0.6.0", &seed, w, NULL, 0) != 0);
    }
    CHECK(brn_code_read(d, "", "0.6.0", &seed, w, NULL, 0) == -1 && brn_code_read(d, "99999999999-0.6.0-00", "0.6.0", &seed, w, NULL, 0) == -1);
    CHECK(seed == 9 && w[0] == 0x55555555 && brn_code_write(d, 77u, v, "0.6.0", c, 12) == -1);
}

/* ---- brn_looks.h */
static const char* canon(const char* text)   /* a value's canonical text, and that it stays the same read again and packed */
{
    static char a[BRN_LOOK_TEXT], b[BRN_LOOK_TEXT];
    unsigned char p[BRN_LOOK_PACK + 1];
    BrnLook l, m;
    BrnSet s, t;
    int n, i = 0;
    brn_look_parse(text, strlen(text), &l);
    CHECK(brn_look_text(&l, a, sizeof(a)) > 0);
    brn_look_parse(a, strlen(a), &m);
    CHECK(brn_look_text(&m, b, sizeof(b)) > 0 && !strcmp(a, b));
    brn_look_set(&l, &s);
    brn_look_set(&m, &t);
    CHECK(!memcmp(&s, &t, sizeof(s)));
    n = brn_look_pack(&l, p, BRN_LOOK_PACK);
    CHECK(n > 0 && !brn_look_unpack(p, n, &i, &m) && i == n && brn_look_text(&m, b, sizeof(b)) > 0 && !strcmp(a, b));
    for (int k = 0; k < n; k++) { i = 0; CHECK(brn_look_unpack(p, k, &i, &m) == -1); }   /* (cut short) */
    return a;
}
static int size_of(const char* text)
{
    BrnLook l;
    BrnSet s;
    brn_look_parse(text, strlen(text), &l);
    brn_look_set(&l, &s);
    return brn_set_count(&s);
}
static char* every(int step, int from)   /* every step-th model a random draw may take, one by one, to free */
{
    char* t = calloc(1, BRN_LOOK_IN);
    BrnLook l;
    BrnSet s;
    brn_look_parse("#human #zombie #monster", 23, &l);
    brn_look_set(&l, &s);
    for (int m = 1, k = 0; m <= brn_look_models(); m++)
        if (brn_set_has(&s, m) && k++ % step == from) { strcat(t, brn_look_id(m)); strcat(t, " "); }
    return t;
}

static void values(void)
{
    unsigned x = 12345;
    char *t, *big;
    int hidden = 0, same = 0;
    CHECK(!strcmp(canon("default"), "default") && !strcmp(canon("original"), "original") && !strcmp(canon("random"), "random"));
    CHECK(!strcmp(canon("darkside/krauser-re4"), "darkside/krauser-re4") && !strcmp(canon("  darkside/krauser-re4\t"), "darkside/krauser-re4"));
    CHECK(!strcmp(canon("#human -@outbreak-npc"), "#human -@outbreak-npc") && !strcmp(canon("-@outbreak-npc #human #human"), "#human -@outbreak-npc"));
    CHECK(size_of("#human -@outbreak-npc") > 100 && size_of("#human") > size_of("#human -@outbreak-npc") && size_of("darkside/*") > 50);
    CHECK(size_of("#human #zombie #monster") == 388 && size_of("darkside/krauser-re4") == 1);
    /* nothing known: the default; unknown words left out of a list */
    CHECK(!strcmp(canon(""), "default") && !strcmp(canon("nobody/nothing"), "default") && !strcmp(canon("-"), "default") && !strcmp(canon("#"), "default"));
    CHECK(!strcmp(canon("** @ #nope -#nope @nobody"), "default") && !strcmp(canon("-#human"), "default") && !strcmp(canon("Default"), "default"));
    CHECK(!strcmp(canon("nobody/nothing #zombie default random @@ --#human"), "#zombie"));
    CHECK(size_of("#human -#human") == 0 && size_of("*") == 388);
    CHECK(!strcmp(canon("cvx/steve-event,CVX/STEVE  darkside/krauser-re4"), "cvx/steve darkside/krauser-re4"));   /* (a double in a list is the model it doubles) */
    /* a double chosen by itself stays that one, a hidden one is nothing */
    for (int m = 1; m <= brn_look_models(); m++) {
        char id[128];
        BrnLook l;
        snprintf(id, sizeof(id), "%s", brn_look_id(m));
        CHECK(brn_look_num(id) == m && brn_look_name(m, id, sizeof(id))[0]);
        snprintf(id, sizeof(id), "%s", brn_look_id(m));
        if (brn_look_listed(m)) { CHECK(!strcmp(canon(id), id)); continue; }
        brn_look_parse(id, strlen(id), &l);
        if (l.kind == BRN_LOOK_MODEL) { CHECK(l.num == m && !strcmp(canon(id), id)); same++; }
        else { CHECK(l.kind == BRN_LOOK_DEFAULT); hidden++; }
    }
    CHECK(same > 0 && hidden > 0);
    /* every model named; the same shuffled; too long a text; many groups */
    t = every(1, 0);
    big = calloc(1, 2 * BRN_LOOK_IN);
    CHECK(size_of(t) == 388 && strlen(canon(t)) == strlen(t) - 1);
    for (int m = brn_look_models(); m > 0; m--) if (strstr(t, brn_look_id(m))) { strcat(big, brn_look_id(m)); strcat(big, "  "); }
    { char* c = strdup(canon(t)); CHECK(!strcmp(canon(big), c)); free(c); }
    printf("every model named: %d letters\n", (int)strlen(canon(t)));
    memset(big, 'a', 2 * BRN_LOOK_IN - 1);
    CHECK(!strcmp(canon(big), "default"));
    big[0] = 0;
    for (int m = 1; m <= brn_look_models() && strlen(big) < BRN_LOOK_IN - 200; m++) { strcat(big, brn_look_id(m)); strcat(big, "* "); }
    CHECK(size_of(big) == 388 && !strchr(canon(big), '*'));   /* (written out) */
    /* garbage: never a crash, always a value that stays itself */
    for (int k = 0; k < 20000; k++) {
        static const char* const part[] = { "#human", "-", "@", "#", "*", " ", "cvx/", "darkside/*", "random", "@claire", "umbrella/", "-#voice", "\xFF", "\n", "#own-motion", "a" };
        big[0] = 0;
        for (int i = (x = x * 1664525u + 1013904223u) >> 28; i >= 0; i--) strcat(big, part[(x = x * 1664525u + 1013904223u) >> 28]);
        canon(big);
        for (int i = 0; i < 24; i++) big[i] = (char)((x = x * 1664525u + 1013904223u) >> 24);
        big[24] = 0;
        canon(big);
        {   /* and as a run code's bytes */
            BrnLook l;
            BrnSet s;
            int i = 0;
            if (!brn_look_unpack((const unsigned char*)big, 24, &i, &l)) { CHECK(i > 0 && i <= 24); brn_look_set(&l, &s); }
        }
    }
    free(t);
    free(big);
}

static BrnLook look(const char* t) { BrnLook l; brn_look_parse(t, strlen(t), &l); return l; }
#define OWN_GAME(t) t " -umbrella/* -darkside/* -dreamcast/* -outbreak2/*"
static void draws(void)
{
    BrnLook role[BRN_ROLES], pool = look("#human -@outbreak-npc"), beasts = look("#zombie #monster"), own = look(OWN_GAME("#human"));
    const BrnLook *const pools[2] = { &pool, &beasts }, *const mine[2] = { &own, &beasts };
    BrnLooks o, q;
    short a[BRN_ROLES], b[BRN_ROLES], c[BRN_ROLES];
    char ini[4096], *l, *e;
    uint64_t sum = 0;
    int each = 9, repeats = 0;
    memset(role, 0, sizeof(role));
    for (int r = 0; r < BRN_PERSONS; r++) role[r] = look("random");
    /* golden: the same IDs on every platform and with whatever is imported (the draw knows no imports). A change of these
       is a change of every run: BRN_GENERATOR_VERSION */
    CHECK(!brn_looks_make(&o, role, pools, 1, 1234));
    brn_looks_draw(&o, 0, a);
    printf("draw 1234:");
    for (int r = 0; r < BRN_PERSONS; r++) printf(" %s", brn_look_id(a[r]));
    printf("\n");
    for (unsigned s = 0; s < 3000; s++) {
        CHECK(!brn_looks_make(&o, role, pools, 1, s));
        brn_looks_draw(&o, s % 7, a);
        for (int r = 0; r < BRN_PERSONS; r++) {
            sum = (sum ^ (uint64_t)a[r]) * 1099511628211ull;
            CHECK(a[r] > 0 && brn_look_listed(a[r]));
            for (int k = 0; k < r; k++) {   /* nobody twice: neither the model nor the person */
                char x[128], y[128];
                brn_look_name(a[k], x, sizeof(x)); brn_look_name(a[r], y, sizeof(y));
                x[strcspn(x, "(")] = y[strcspn(y, "(")] = 0;
                CHECK(a[k] != a[r] && strcmp(x, y));
            }
        }
    }
    printf("draws: %016llx\n", (unsigned long long)sum);
    CHECK(sum == GOLDEN_DRAWS);
    /* those who are played keep their look in every scene, the others do not */
    brn_looks_make(&o, role, pools, 1, 5);
    brn_looks_draw(&o, 1, a);
    brn_looks_draw(&o, 2, b);
    CHECK(!memcmp(a, b, (BRN_ROLE_CHRIS + 1) * sizeof(a[0])) && memcmp(a, b, sizeof(a)));
    /* a role's own setting does not move the others (their person aside), a pool without a game draws none of it */
    CHECK(!brn_looks_make(&o, role, mine, 1, 5));
    brn_looks_draw(&o, 0, a);
    for (int r = 0; r < BRN_PERSONS; r++) CHECK(brn_look_game(a[r]) < 0);
    role[BRN_ROLE_WESKER] = look("darkside/krauser-re4");
    role[BRN_ROLE_ALEXIA] = look("original");
    role[BRN_ROLE_RODRIGO] = look("default");
    CHECK(!brn_looks_make(&o, role, mine, 1, 5));   /* (a model chosen by itself need not be in the pool) */
    brn_looks_draw(&o, 0, a);
    CHECK(a[BRN_ROLE_WESKER] == brn_look_num("darkside/krauser-re4") && a[BRN_ROLE_ALEXIA] == BRN_DRAW_ORIGINAL && a[BRN_ROLE_RODRIGO] == BRN_DRAW_DEFAULT);
    /* who the player chose to be is nobody else, neither the model nor another of that person: the whole game, and per room as
       the game draws it from mod.ini */
    for (unsigned s = 0; s < 3000; s++) {
        static const char* const me[] = { "cvx/wesker-cutscene", "cvx/steve-cutscene", "umbrella/jill-stars", "darkside/krauser-re4" };
        for (int r = 0; r < BRN_PERSONS; r++) role[r] = look("random");
        role[BRN_ROLE_PLAYER] = look("default");
        role[BRN_ROLE_CLAIRE] = look(me[s % 4]);
        role[BRN_ROLE_CHRIS] = look(me[(s + 1 + s / 4 % 3) % 4]);
        CHECK(!brn_looks_make(&o, role, s & 1 ? pools : mine, 1, s));
        CHECK(brn_looks_ini(&o, 1, ini, sizeof(ini)) > 0);
        memset(&q, 0, sizeof(q));
        for (l = ini; *l; l = e + 1) {
            char* eq = strstr(l, " = ");
            if (!(e = strchr(l, '\n')) || !eq) break;
            *e = *eq = 0;
            CHECK(brn_looks_line(&q, &each, l, eq + 3) == 1);
        }
        brn_looks_draw(&o, 0, a);
        brn_looks_draw(&q, s % 97, b);
        for (int k = BRN_ROLE_CLAIRE; k <= BRN_ROLE_CHRIS; k++) for (int r = BRN_ROLE_CHRIS + 1; r < BRN_PERSONS; r++) {
            char x[128], y[128];
            CHECK(a[k] == role[k].num && b[k] == a[k] && a[r] > 0 && b[r] > 0);
            for (int w = 0; w < 2; w++) {
                brn_look_name(a[k], x, sizeof(x)); brn_look_name(w ? b[r] : a[r], y, sizeof(y));
                x[strcspn(x, "(")] = y[strcspn(y, "(")] = 0;
                CHECK(strcmp(x, y));
            }
        }
    }
    for (int r = 0; r < BRN_PERSONS; r++) role[r] = look("random");
    /* a pool with nothing left: the default, and it says so; too small a pool repeats */
    role[BRN_ROLE_STEVE] = look("darkside/* -#human -#zombie -#monster");
    CHECK(brn_looks_make(&o, role, mine, 1, 5) == 1u << BRN_ROLE_STEVE);
    brn_looks_draw(&o, 0, a);
    CHECK(a[BRN_ROLE_STEVE] == BRN_DRAW_DEFAULT);
    for (int r = 0; r < BRN_PERSONS; r++) role[r] = look("random");
    pool = look("umbrella/jill-stars darkside/krauser-re4");
    CHECK(!brn_looks_make(&o, role, pools, 1, 5));
    brn_looks_draw(&o, 0, a);
    for (int r = 0; r < BRN_PERSONS; r++) { CHECK(a[r] > 0); for (int k = 0; k < r; k++) repeats += a[k] == a[r]; }
    CHECK(repeats && a[0] != a[1]);
    /* mod.ini's lines: read back they draw the same, for the whole game and per room */
    pool = look("#human #monster -@leon");
    for (int m = 0; m < 2; m++) {
        role[BRN_ROLE_CLAIRE] = look("original");
        CHECK(!brn_looks_make(&o, role, pools, m, 777));
        CHECK(brn_looks_ini(&o, m, ini, sizeof(ini)) > 0 && brn_looks_ini(&o, m, ini, 40) == -1 && brn_looks_ini(&o, m, ini, sizeof(ini)) > 0);
        memset(&q, 0, sizeof(q));
        for (l = ini; *l; l = e + 1) {
            char* eq = strstr(l, " = ");
            e = strchr(l, '\n');
            *e = *eq = 0;
            CHECK(brn_looks_line(&q, &each, l, eq + 3) == 1);
        }
        CHECK(each == m && q.seed == 777 && q.unique == m);
        for (unsigned s = 0; s < 50; s += m ? 1 : 50) {
            brn_looks_draw(&o, s, a);
            brn_looks_draw(&q, s, c);
            CHECK(!memcmp(a, c, sizeof(a)));
        }
    }
    /* the enemies: the same for the same room and slot, a few models a room, others in the next room and for another enemy;
       their lines read back; what cannot stand in for a person is never drawn */
    {
        unsigned total = 0, differ = 0;
        memset(role, 0, sizeof(role));
        role[BRN_ROLE_ENEMY] = role[BRN_ROLE_ENEMY + 1] = role[BRN_ROLE_MONSTERS] = look("random");
        role[BRN_ROLE_ENEMY + 2] = look("umbrella/jill-stars");
        CHECK(!brn_looks_make(&o, role, pools, 1, 99) && brn_looks_ini(&o, 0, ini, sizeof(ini)) > 0);
        memset(&q, 0, sizeof(q));
        for (l = ini; *l; l = e + 1) {
            char* eq = strstr(l, " = ");
            e = strchr(l, '\n');
            *e = *eq = 0;
            CHECK(brn_looks_line(&q, &each, l, eq + 3) == 1);
        }
        sum = 0;
        for (unsigned room = 0; room < 400; room++) {
            int seen[BRN_ROOM_LOOKS] = { 0 }, n = 0;
            for (unsigned i = 0; i < 40; i++) {
                int m = brn_looks_enemy(&o, BRN_ROLE_ENEMY, room, i), k;
                CHECK(m > 0 && brn_look_acts(m) && brn_look_listed(m) && m == brn_looks_enemy(&q, BRN_ROLE_ENEMY, room, i));
                for (k = 0; k < n && seen[k] != m; k++) {}
                if (k == n) { CHECK(n < BRN_ROOM_LOOKS); if (n < BRN_ROOM_LOOKS) seen[n++] = m; }
                sum = (sum ^ (uint64_t)m) * 1099511628211ull;
                differ += m != brn_looks_enemy(&o, BRN_ROLE_ENEMY + 1, room, i);
            }
            CHECK(n == BRN_ROOM_LOOKS && brn_looks_enemy(&o, BRN_ROLE_ENEMY, room, 0) != brn_looks_enemy(&o, BRN_ROLE_ENEMY, room, 1));
            total += seen[0] != brn_looks_enemy(&o, BRN_ROLE_ENEMY, room + 1, 0);
        }
        printf("enemies: %016llx\n", (unsigned long long)sum);
        CHECK(total > 350 && differ > 14000 && sum == GOLDEN_ENEMIES);
        CHECK(brn_looks_enemy(&o, BRN_ROLE_ENEMY + 2, 5, 5) == brn_look_num("umbrella/jill-stars") && brn_looks_enemy(&o, BRN_ROLE_ENEMY + 3, 5, 5) == BRN_DRAW_DEFAULT
              && brn_looks_enemy(&o, BRN_ROLE_MONSTERS, 0, 0) > 0 && brn_looks_enemy(&o, BRN_ROLE_WESKER, 0, 0) == BRN_DRAW_DEFAULT && brn_looks_enemy(&o, BRN_ROLES, 0, 0) == BRN_DRAW_DEFAULT);
        brn_looks_draw(&o, 0, a);
        for (int r = 0; r < BRN_PERSONS; r++) CHECK(!a[r]);
        beasts = look("cvx/cerberus cvx/bat");
        CHECK(brn_looks_make(&o, role, pools, 1, 99) == (1u << BRN_ROLE_ENEMY | 1u << (BRN_ROLE_ENEMY + 1) | 1u << BRN_ROLE_MONSTERS));
    }
    CHECK(brn_looks_line(&q, &each, "seed", "1") == 0 && brn_looks_line(&q, &each, "look_nobody", "original") == 0);
    CHECK(brn_looks_line(&q, &each, "look_claire", "no/such") == -1 && brn_looks_line(&q, &each, "pool_claire", "xyz") == -1
          && brn_looks_line(&q, &each, "pool_claire", "") == -1 && brn_looks_line(&q, &each, "looks_seed", "-1") == -1 && brn_looks_line(&q, &each, "looks_each", "2") == -1);
    memset(ini, 'f', sizeof(ini)); ini[sizeof(ini) - 1] = 0;
    CHECK(brn_looks_line(&q, &each, "pool_claire", ini) == -1);
}

static void profiles(const BrnDef* d)
{
    char *t = malloc(BRN_PROFILE_MAX), *u = malloc(BRN_PROFILE_MAX), *cfg = malloc(BRN_CFG_MAX), code[BRN_CODE_MAX];
    char name[BRN_NAME_MAX], desc[BRN_DESC_MAX], err[160];
    int v[BRN_ITEMS], w[BRN_ITEMS], def[BRN_ITEMS], n;
    unsigned seed;
    BrnCounts got;
    char* half[2] = { every(2, 0), every(2, 1) };
#define READ(s) brn_profile_read(d, s, strlen(s), w, name, sizeof(name), desc, sizeof(desc), &got, err, sizeof(err))
    brn_cfg_defaults(d, def);
    /* one without the new keys (today's), a bare configuration, the site's names: the defaults for the rest */
    CHECK(!READ("{\"name\": \"Old\", \"config\": {\"doors/random\": false, \"cast/random\": true, \"gone/key\": [1, {}]}}") && !strcmp(name, "Old") && got.ignored == 1 && got.missing == d->n - 7);
    CHECK(!w[brn_def_find(d, "doors/random")] && w[brn_def_find(d, "cast/monsters")]);
#define LOOK(id) brn_cfg_look(&d->item[brn_def_find(d, id)], w[brn_def_find(d, id)])->kind
    CHECK(LOOK("looks/claire") == BRN_LOOK_ORIGINAL && LOOK("looks/steve") == BRN_LOOK_RANDOM && LOOK("looks/rodrigo") == BRN_LOOK_RANDOM && LOOK("looks/enemy/zombie") == BRN_LOOK_ORIGINAL);
    CHECK(!READ("{\"config\": {\"appearance/random\": true, \"cast/random\": false, \"looks/chris\": \"cvx/steve\"}}") && got.ignored == 0 && got.missing == d->n - 8);
    CHECK(LOOK("looks/claire") == BRN_LOOK_RANDOM && LOOK("looks/chris") == BRN_LOOK_MODEL && LOOK("looks/steve") == BRN_LOOK_ORIGINAL && !w[brn_def_find(d, "cast/monsters")]);
#undef LOOK
    {   /* a standard run: every character written as original (else each PC would show its own GAME SETUP look or Dreamcast Steve), no enemy */
        BrnLooks o;
        char ini[BRN_LOOK_TEXT];
        int each, k = 0;
        CHECK(!brn_cfg_looks(d, def, 7, &o, &each) && brn_looks_ini(&o, each, ini, sizeof(ini)) > 0);
        for (char* p = ini; (p = strstr(p, "look_")); p++) k += strstr(p, "= original") == strchr(p, '=');
        CHECK(k == 7 && strstr(ini, "look_claire = original\n") && strstr(ini, "look_steve = original\n") && !strstr(ini, "look_zombie"));
        k = brn_cfg_model(&d->item[brn_def_find(d, "looks/claire")], "cvx/cerberus cvx/bat");   /* (a list of nobody who can act: Original too) */
        def[brn_def_find(d, "looks/claire")] = k;
        CHECK(brn_cfg_looks(d, def, 7, &o, &each) == 1 << BRN_ROLE_CLAIRE && o.role[BRN_ROLE_CLAIRE].num == BRN_DRAW_ORIGINAL);
        def[brn_def_find(d, "looks/claire")] = 0;
        CHECK(brn_cfg_model(&d->item[brn_def_find(d, "looks/claire")], "default") == 0);   /* (a profile's "default": Original) */
    }
    {   /* the pools' defaults: this game's persons, its zombies and monsters */
        BrnSet p, q;
        BrnLook all = look("#human -@outbreak-npc"), en = look("#zombie #monster");
        brn_look_set(&all, &p); brn_look_set(brn_cfg_look(&d->item[brn_def_find(d, "looks/pool")], def[brn_def_find(d, "looks/pool")]), &q);
        for (int m = 1; m <= brn_look_models(); m++) CHECK(brn_set_has(&q, m) == (brn_set_has(&p, m) && brn_look_game(m) < 0));
        brn_look_set(&en, &p); brn_look_set(brn_cfg_look(&d->item[brn_def_find(d, "looks/enemy/pool")], def[brn_def_find(d, "looks/enemy/pool")]), &q);
        for (int m = 1; m <= brn_look_models(); m++) CHECK(brn_set_has(&q, m) == (brn_set_has(&p, m) && brn_look_game(m) < 0));
    }
    CHECK(!READ("{\"doors/random\": false}") && !name[0] && !w[brn_def_find(d, "doors/random")] && got.ignored == 0 && got.missing == d->n - 1);
    CHECK(!READ("{\"profileId\": 7, \"profileName\": \"A\\nB\", \"profileDescription\": \"C\", \"seed\": 5, \"tags\": [{\"config\": 1}], \"config\": {\"doors/random\": false}, \"version\": null}")
          && !strcmp(name, "A B") && !strcmp(desc, "C") && !w[brn_def_find(d, "doors/random")] && got.ignored == 0 && got.missing == d->n - 1);
    CHECK(!READ("{\"config\": {\"doors/random\": 1, \"enemies/selection\": \"none\", \"a\": 1, \"b\": 2}}") && got.ignored == 4 && got.missing == d->n - 2);
    CHECK(READ("{\"config\": \"text\"}") == -1 && READ("{\"config\": [1]}") == -1);
    {   /* the options of 0.6 for the starting weapons: read as the new ones, never "not known here"; a new one wins */
        int n = brn_def_find(d, "inventory/weapons/count"), smg = brn_def_find(d, "inventory/weapons/pool/smg"), gun = brn_def_find(d, "inventory/weapons/pool/handgun"),
            lo = brn_def_find(d, "inventory/weapons/ammo/min"), hi = brn_def_find(d, "inventory/weapons/ammo/max");
#define OLD(s, none, m) CHECK(!READ("{\"config\": {" s "}}") && got.ignored == 0 && got.missing == d->n - (m) && !strcmp(d->item[n].opt[w[n]], none))
        OLD("\"items/hidden/keys\": true", "Random", 0);
        OLD("\"inventory/primary/none\": false, \"inventory/secondary/none\": false", "2", 1);
        OLD("\"inventory/primary/none\": true, \"inventory/secondary/none\": false", "Random", 1);
        OLD("\"inventory/primary/none\": false, \"inventory/secondary/none\": true", "Random", 1);
        OLD("\"inventory/secondary/none\": false", "Random", 1);   /* (the other one was on by default) */
        OLD("\"inventory/primary/none\": false, \"inventory/secondary/none\": false, \"inventory/weapons/count\": \"1\"", "1", 1);
        OLD("\"inventory/primary/weapon/smg\": false, \"inventory/secondary/weapon/smg\": false, \"inventory/primary/weapon/handgun\": false, \"inventory/secondary/weapon/handgun\": true", "Random", 2);
        CHECK(!w[smg] && w[gun]);
        OLD("\"inventory/primary/weapon/smg\": false, \"inventory/secondary/weapon/smg\": false, \"inventory/weapons/pool/smg\": true", "Random", 1);
        CHECK(w[smg]);
        OLD("\"inventory/primary/ammo/min\": 0.5, \"inventory/primary/ammo/max\": 3, \"inventory/secondary/ammo/min\": 0.1, \"inventory/secondary/ammo/max\": 0.2", "Random", 2);
        CHECK(w[lo] == 5 && w[hi] == 30);
        OLD("\"inventory/primary/ammo/max\": 3, \"inventory/weapons/ammo/max\": 4", "Random", 1);
        CHECK(w[hi] == 40);
        CHECK(!READ("{\"config\": {\"inventory/primary/nothing\": 1, \"inventory/weapons/pool/knife\": true}}") && got.ignored == 2);
#undef OLD
    }
    /* wrong types and garbage: the default; refused as a whole: nothing is set */
    CHECK(!READ("{\"name\": 5, \"config\": {\"looks/claire\": 7, \"looks/pool\": [\"a\"], \"looks/chris\": \"zzz\", \"looks/unique\": \"x\"}}") && !memcmp(w, def, sizeof(int) * (size_t)d->n));
    memset(w, 0x55, sizeof(w));
    CHECK(READ("[1]") == -1 && err[0] && READ("{\"config\"") == -1 && READ("") == -1 && w[0] == 0x55555555);
    /* the longest there is: every option its own full list (of two halves in turn, so nothing is shared) */
    memcpy(v, def, sizeof(v));
    for (int i = 0; i < d->n; i++) {
        const BrnItem* it = &d->item[i];
        char id[2 * BRN_LOOK_IN];
        if (it->type == BRN_MODEL) { snprintf(id, sizeof(id), "%s%s", half[0], half[1]); v[i] = brn_cfg_model(it, id); }
        else v[i] = it->def ? 0 : it->count - 1;
    }
    n = brn_cfg_write(d, v, cfg, BRN_CFG_MAX);
    printf("every option changed and every look a list of all models: configuration %d letters", n);
    CHECK(n > 0);
    n = brn_profile_write(d, v, "Worst", "x", t, BRN_PROFILE_MAX);
    printf(", profile %d", n);
    CHECK(n > 0 && n < BRN_PROFILE_IN && !READ(t) && !memcmp(v, w, sizeof(int) * (size_t)d->n));
    CHECK(brn_profile_write(d, w, name, desc, u, BRN_PROFILE_MAX) == n && !strcmp(t, u) && brn_profile_write(d, v, "", "", u, 5000) == -1);
    n = brn_code_write(d, 0xFFFFFFFFu, v, "0.10.10", code, sizeof(code));
    printf(", run code %d\n", n);
    CHECK(n > 0 && !brn_code_read(d, code, "0.10.10", &seed, w, NULL, 0) && !memcmp(v, w, sizeof(int) * (size_t)d->n));
    for (int i = 0; i < d->n; i++) v[i] = d->item[i].type == BRN_MODEL ? brn_cfg_model(&d->item[i], strchr(d->item[i].id, 'p') ? half[0] : "darkside/krauser-re4") : def[i];
    n = brn_code_write(d, 7, v, "0.7.0", code, sizeof(code));
    CHECK(n > 0 && !brn_code_read(d, code, "0.7.0", &seed, w, NULL, 0) && !memcmp(v, w, sizeof(int) * (size_t)d->n));
    {   /* long names are cut at a whole letter */
        char* p = malloc(8000);
        strcpy(p, "{\"name\":\"");
        for (int i = 0; i < 1000; i++) strcat(p, "\xE3\x82\xAF");
        strcat(p, "\",\"config\":{}}");
        CHECK(!READ(p) && strlen(name) == (BRN_NAME_MAX - 1) / 3 * 3);
        free(p);
    }
#undef READ
    free(t); free(u); free(cfg); free(half[0]); free(half[1]);
}

/* the shipped definition */
static void shipped(const char* path)
{
    FILE* f = fopen(path, "rb");
    char *s, err[128], *out = malloc(BRN_CFG_MAX);
    long len;
    BrnDef* d = calloc(1, sizeof(*d));
    int v[BRN_ITEMS], w[BRN_ITEMS];
    BjNode* c;
    if (!f) { printf("FAIL: cannot open %s\n", path); fails++; free(d); return; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    s = malloc((size_t)len + 1);
    CHECK(fread(s, 1, (size_t)len, f) == (size_t)len);
    fclose(f);
    if (brn_def_load(d, s, (size_t)len, err, sizeof(err))) { printf("FAIL: %s: %s\n", path, err); fails++; free(s); free(d); return; }
    CHECK(d->n > 0 && d->npages >= 1 && d->npages <= BRN_PAGES);
    for (int i = 0; i < d->n; i++) {
        const BrnItem* it = &d->item[i];
        if (!it->label[0] || !it->desc[0] || !it->group[0] || strchr(it->desc, '\n')) { printf("FAIL: %s: a label, description or group missing (or a line break)\n", it->id); fails++; }
    }
    /* canonical form round trip: written, read back, written again: the same */
    brn_cfg_defaults(d, v);
    CHECK(brn_cfg_write(d, v, out, BRN_CFG_MAX) > 0);
    c = parse(out);
    brn_cfg_read(d, c, w);
    bj_free(c);
    CHECK(!memcmp(v, w, sizeof(int) * (size_t)d->n));
    codes(d);
    values();
    draws();
    profiles(d);
    printf("%s: %d pages, %d options; defaults %s\n", path, d->npages, d->n, out);
    brn_def_free(d);
    free(d);
    free(s);
    free(out);
}

int main(int argc, char** argv)
{
    json_tests();
    config_tests();
    if (argc > 1) shipped(argv[1]);
    if (fails) { printf("%d failures\n", fails); return 1; }
    printf("brn_config: all passed\n");
    return 0;
}
