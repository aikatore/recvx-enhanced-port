/* ctest "brn_config": native BioRand's JSON reader and configuration (pc/biorand/core): what a user's file may hold
   (BOM, comments, trailing commas), malformed texts refused, numbers read into fixed point without float, the
   canonical form (sorted, defaults filled, clamped and snapped), and the shipped definition (pc/biorand/data/
   cvx_options.json) loads: at most 6 pages, unique ids, the four types, valid defaults, rules naming switches.
     test_brn_config <cvx_options.json> */
#include "../core/brn_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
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

/* the shipped definition */
static void shipped(const char* path)
{
    FILE* f = fopen(path, "rb");
    char* s, err[128], out[8192];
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
    CHECK(brn_cfg_write(d, v, out, sizeof(out)) > 0);
    c = parse(out);
    brn_cfg_read(d, c, w);
    bj_free(c);
    CHECK(!memcmp(v, w, sizeof(int) * (size_t)d->n));
    codes(d);
    printf("%s: %d pages, %d options; defaults %s\n", path, d->npages, d->n, out);
    brn_def_free(d);
    free(d);
    free(s);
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
