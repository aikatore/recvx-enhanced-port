/* ctest "catalog": the model catalog (src/host/catalog.h): numbers, IDs and texts valid and unique, every model of the game's
   own once, the tags as the game's code has them, and ID <-> chr with any imports in any order. */
#include "../src/host/catalog.h"
#include "../src/host/actors.h"
#include "../src/host/cast.h"
#include "../src/import/import.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
#define CHECK_M(c, m) do { if (!(c)) { printf("FAIL %s:%d: %s: %s\n", __FILE__, __LINE__, (m)->id, #c); fails++; } } while (0)

static int source(const char* key)
{
    static const struct { const char* key; int src; } s[] = { { "umbrella/", IMPORT_UMBRELLA }, { "darkside/", IMPORT_DARKSIDE },
        { "dreamcast/", IMPORT_DREAMCAST }, { "outbreak2/", IMPORT_OUTBREAK2 } };
    for (int i = 0; i < 4; i++) if (!strncmp(key, s[i].key, strlen(s[i].key))) return s[i].src;
    return -1;
}

static void add(const char* key)   /* as import_registry_load lists it */
{
    static char file[ACTOR_IMPORT_MAX][96];
    int k = actor_import_n, src = source(key);
    snprintf(file[k], sizeof(file[k]), "C:\\x/mods/import/%s/%s.%s", key, strchr(key, '/') + 1, src == IMPORT_DREAMCAST ? "rdx" : "cvxm");
    actor_import_file[k] = file[k];
    actor_import_src[k] = (unsigned char)src;
    actor_import_group[k] = IMPORT_GROUP_PLAYERS;
    actor_imports[k].name = key;
    actor_imports[k].id = src == IMPORT_DREAMCAST ? 93 : 0;
    actor_import_n = k + 1;
}

static int plain(const char* s) { for (; *s; s++) if (*s < 32 || *s > 126 || *s == '"' || *s == '\\') return 0; return 1; }

int main(void)
{
    static int seen[COOP_CHR_MAX + 1], order[1024];
    unsigned rnd = 1;
    int n = 0;
    CHECK(catalog_model_n <= 1024);
    for (int i = 0; i < catalog_model_n; i++) {
        const CatalogModel* m = &catalog_models[i];
        const char* s = strchr(m->id, '/');
        CHECK_M(m->num == i + 1 && catalog_by_num(m->num) == m, m);
        CHECK_M(strlen(m->id) <= CATALOG_ID_MAX && strspn(m->id, "abcdefghijklmnopqrstuvwxyz0123456789-/") == strlen(m->id), m);
        CHECK_M(s && s > m->id && s[1] && !strchr(s + 1, '/') && s[1] != '-' && m->id[strlen(m->id) - 1] != '-' && !strstr(m->id, "--"), m);
        CHECK_M(plain(m->costume) && catalog_character(m->character), m);
        CHECK_M((m->tags & 7) == CT_HUMAN || (m->tags & 7) == CT_ZOMBIE || (m->tags & 7) == CT_MONSTER, m);
        if (m->key) CHECK_M(source(m->key) >= 0 && s && !strncmp(m->id, m->key, (size_t)(s - m->id) + 1) && (m->chr == -1 || m->chr == COOP_CHR_DC), m);
        else CHECK_M(!strncmp(m->id, "cvx/", 4) && m->chr >= 1 && m->chr <= COOP_CHR_MAX, m);
        CHECK_M(!(m->tags & CT_HIDDEN) || m->tags & CT_NORANDOM, m);
        CHECK_M(m->same >= 0 && m->same <= catalog_model_n, m);
        if (m->same > 0 && m->same <= catalog_model_n) {   /* a double: of a model that is none itself, the same person and the same tags */
            const CatalogModel* o = &catalog_models[m->same - 1];
            CHECK_M(o != m && !o->same && !strcmp(m->character, o->character) && m->tags == o->tags, m);
        }
        for (int j = 0; j < i; j++) {
            const CatalogModel* o = &catalog_models[j];
            CHECK_M(strcmp(m->id, o->id) && (!m->key || !o->key || strcmp(m->key, o->key)), m);
            CHECK_M(strcmp(m->character, o->character) || strcmp(m->costume, o->costume) || strncmp(m->id, o->id, (size_t)(s - m->id) + 1), m);   /* (told apart by name) */
        }
        if (!m->key && m->chr >= 0 && m->chr <= COOP_CHR_MAX) {   /* the game's own */
            int a = appear_actor(m->chr);
            seen[m->chr]++;
            CHECK_M(catalog_chr(m) == m->chr && catalog_of_chr(m->chr) == m, m);
            CHECK_M(!(m->tags & CT_VOICE) == (voice_model_chr(a >= 0 ? a : ACTOR_PART + appear_file(m->chr)) < 0), m);
            CHECK_M(!(m->tags & CT_OWNMOTION) == !(a >= 0 && actor_models[a].anim == ANIM_IDLE), m);
            if (m->same) CHECK_M(appear_canon(m->chr) != m->chr && appear_canon(m->chr) == appear_canon(catalog_models[m->same - 1].chr), m);   /* (the game's list leaves it out too) */
        }
    }
    for (int c = 1; c <= COOP_CHR_MAX; c++) CHECK(seen[c] == 1);
    for (int i = 0; i < catalog_character_n; i++) {
        int used = 0;
        CHECK(plain(catalog_characters[i].name) && plain(catalog_characters[i].id) && catalog_character(catalog_characters[i].id) == &catalog_characters[i]);
        for (int j = 0; j < catalog_model_n; j++) used += !strcmp(catalog_models[j].character, catalog_characters[i].id);
        CHECK(used);
    }
    CHECK(!catalog_find("cvx/nobody") && !catalog_find("") && !catalog_by_num(0) && !catalog_by_num(catalog_model_n + 1) && catalog_chr(NULL) == -1);
    CHECK(!catalog_of_chr(0) && !catalog_of_chr(-1) && !catalog_of_chr(COOP_CHR_CINE) && !catalog_of_chr(COOP_CHR_DC) && !catalog_of_chr(COOP_CHR_IMPORT));

    /* imports: subsets in random orders (each player's own), every ID the same model */
    for (int i = 0; i < catalog_model_n; i++) if (catalog_models[i].key && catalog_models[i].chr < 0) order[n++] = i;
    CHECK(n < ACTOR_IMPORT_MAX);
    for (int round = 0; round < 6; round++) {
        int use = round ? n * round / 5 : 0;
        for (int i = n - 1; i > 0; i--) { int j = (int)((rnd = rnd * 1103515245u + 12345u) >> 8) % (i + 1), t = order[i]; order[i] = order[j]; order[j] = t; }
        actor_import_n = 0;
        actor_dc_part = round & 1 ? IMPORT_DREAMCAST + 1 : 0;
        for (int i = 0; i < use; i++) add(catalog_models[order[i]].key);
        for (int i = 0; i < n; i++) {
            const CatalogModel* m = &catalog_models[order[i]];
            CHECK_M(catalog_chr(m) == (i < use ? COOP_CHR_IMPORT + i : -1), m);
            if (i < use) CHECK_M(catalog_of_chr(COOP_CHR_IMPORT + i) == m, m);
        }
        CHECK(catalog_chr(catalog_find("dreamcast/steve")) == (round & 1 ? COOP_CHR_DC : -1));
        CHECK(!catalog_of_chr(COOP_CHR_DC) == !(round & 1));
        CHECK(catalog_chr(catalog_find("cvx/hunter")) == COOP_CHR_ACTOR + 20);
    }
    actor_import_n = 0;   /* a file of an importer newer than the catalog: no ID, and no other model's */
    add("umbrella/PCR19");
    CHECK(!catalog_of_chr(COOP_CHR_IMPORT) && catalog_chr(catalog_find("umbrella/chris-stars")) == -1);

    {   /* the voice tag of the Wii games' models, with every line imported (voice_model_chr counts them) */
        static char text[4096];
        int l = 0;
        for (int c = CAST_CHARACTERS; c < VOICE_CHARACTERS; c++) l += snprintf(text + l, sizeof(text) - (size_t)l, "%d | V%d | %s | sure | 1000 | line | 1\n", c, c, voice_name(c));
        voice_import_load(VOICE_DISC_UC, text);
        for (int i = 0; i < catalog_model_n; i++) {
            const CatalogModel* m = &catalog_models[i];
            if (!m->key || m->chr >= 0) continue;
            actor_import_n = 0;
            add(m->key);
            CHECK_M(!(m->tags & CT_VOICE) == (voice_model_chr(ACTOR_MODELS) < 0), m);
        }
    }
    printf(fails ? "catalog: %d failures\n" : "catalog: ok, %d models\n", fails ? fails : catalog_model_n);
    return fails != 0;
}
