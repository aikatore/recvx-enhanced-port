/* recvx-model-catalog: the model catalog (src/host/catalog.h, docs/MODEL_CATALOG.md) for the website.
     recvx-model-catalog > model_catalog.json     the catalog as JSON
     recvx-model-catalog --list                   version and count, then "number ID disc key" per model: tests/model_catalog.txt
   Names and IDs only, no game data. */
#include "../src/host/catalog.h"
#include <stdio.h>
#include <string.h>

static const struct { const char *id, *name; } sources[] = {
    { "cvx", "Resident Evil Code: Veronica X" }, { "umbrella", "Resident Evil: The Umbrella Chronicles" },
    { "darkside", "Resident Evil: The Darkside Chronicles" }, { "dreamcast", "Resident Evil Code: Veronica (Dreamcast)" },
    { "outbreak2", "Resident Evil Outbreak File #2" },
};
static const char* const tags[] = { "human", "zombie", "monster", "voice", "own-motion", "no-random", "hidden" };   /* CT_*'s bits */

/* the table's texts are plain ASCII without quotes, backslashes or control characters (ctest "catalog"): printed as they are */
int main(int argc, char** argv)
{
    char b[128];
    if (argc == 2 && !strcmp(argv[1], "--list")) {
        printf("version %d models %d\n", CATALOG_VERSION, catalog_model_n);
        for (int i = 0; i < catalog_model_n; i++) {
            const CatalogModel* m = &catalog_models[i];
            if (m->key) printf("%d %s %s\n", m->num, m->id, m->key);
            else printf("%d %s chr:%d\n", m->num, m->id, m->chr);
        }
        return 0;
    }
    if (argc != 1) { fprintf(stderr, "usage: recvx-model-catalog [--list]\n"); return 2; }
    printf("{\n  \"catalogVersion\": %d,\n  \"game\": \"recv\",\n  \"sources\": [", CATALOG_VERSION);
    for (int i = 0; i < (int)(sizeof(sources) / sizeof(sources[0])); i++)
        printf("%s\n    { \"id\": \"%s\", \"name\": \"%s\", \"import\": %s }", i ? "," : "", sources[i].id, sources[i].name, i ? "true" : "false");
    printf("\n  ],\n  \"characters\": [");
    for (int c = 0; c < catalog_character_n; c++) {
        const CatalogCharacter* ch = &catalog_characters[c];
        printf("%s\n    { \"id\": \"%s\", \"name\": \"%s\", \"person\": %s }", c ? "," : "", ch->id, ch->name, ch->person == 1 ? "true" : "false");
    }
    printf("\n  ],\n  \"models\": [");
    for (int i = 0; i < catalog_model_n; i++) {
        const CatalogModel* m = &catalog_models[i];
        const char* sep = "";
        printf("%s\n    { \"id\": \"%s\", \"number\": %d, \"name\": \"%s\", \"source\": \"%.*s\", \"character\": \"%s\", \"costume\": \"%s\", \"tags\": [", i ? "," : "",
               m->id, m->num, catalog_name(m, b, sizeof(b)), (int)strcspn(m->id, "/"), m->id, m->character, m->costume);
        for (int t = 0; t < (int)(sizeof(tags) / sizeof(tags[0])); t++) if (m->tags >> t & 1) { printf("%s\"%s\"", sep, tags[t]); sep = ", "; }
        printf("]");
        if (m->same) printf(", \"sameAs\": \"%s\"", catalog_by_num(m->same)->id);
        printf(" }");
    }
    printf("\n  ]\n}\n");
    return ferror(stdout) != 0;
}
