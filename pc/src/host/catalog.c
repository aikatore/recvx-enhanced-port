/* The model catalog's table and lookups (catalog.h). */
#include "catalog.h"
#include "actors.h"
#include <stdio.h>
#include <string.h>

#define D(num, id, character, costume, tags, chr, key, same) { num, chr, id, character, costume, key, tags, same },
#define M(num, id, character, costume, tags, chr, key) D(num, id, character, costume, tags, chr, key, 0)
#define C(id, name, person)
const CatalogModel catalog_models[] = {
#include "catalog_models.inc"
};
#undef D
#undef M
#undef C
#define D(num, id, character, costume, tags, chr, key, same)
#define M(num, id, character, costume, tags, chr, key)
#define C(id, name, person) { id, name, person },
const CatalogCharacter catalog_characters[] = {
#include "catalog_models.inc"
};
#undef D
#undef M
#undef C
const int catalog_model_n = (int)(sizeof(catalog_models) / sizeof(catalog_models[0]));
const int catalog_character_n = (int)(sizeof(catalog_characters) / sizeof(catalog_characters[0]));

/* ponytail: plain scans (some 500 rows, and as many imports): for a choice, not for every frame */
const CatalogModel* catalog_find(const char* id)
{
    for (int i = 0; i < catalog_model_n; i++) if (!strcmp(catalog_models[i].id, id)) return &catalog_models[i];
    return NULL;
}

const CatalogModel* catalog_by_num(int num) { return num >= 1 && num <= catalog_model_n ? &catalog_models[num - 1] : NULL; }

const CatalogCharacter* catalog_character(const char* id)
{
    for (int i = 0; i < catalog_character_n; i++) if (!strcmp(catalog_characters[i].id, id)) return &catalog_characters[i];
    return NULL;
}

static int dc_part(void) { return __atomic_load_n(&actor_dc_part, __ATOMIC_ACQUIRE) != 0; }

/* import k is the model of this key: actor_import_key's without the file's ending (a model in the game's own format keeps its .rdx) */
static int is_key(int k, const char* key)
{
    char b[128];
    size_t l = strlen(key);
    return !strncmp(actor_import_key(k, 0, b, sizeof(b)), key, l) && (!b[l] || b[l] == '.');
}

int catalog_chr(const CatalogModel* m)
{
    if (!m) return -1;
    if (m->chr == COOP_CHR_DC) return dc_part() ? COOP_CHR_DC : -1;
    if (m->chr >= 0) return m->chr;
    for (int k = 0, n = __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE); k < n; k++) if (is_key(k, m->key)) return COOP_CHR_IMPORT + k;
    return -1;
}

const CatalogModel* catalog_of_chr(int chr)
{
    int k = chr - COOP_CHR_IMPORT, own = chr <= COOP_CHR_MAX || chr == COOP_CHR_DC;
    if (chr == COOP_CHR_DC && !dc_part()) return NULL;
    if (!own && k >= __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE)) return NULL;
    for (int i = 0; i < catalog_model_n; i++) {
        const CatalogModel* m = &catalog_models[i];
        if (own ? chr >= 0 && m->chr == chr : m->chr < 0 && is_key(k, m->key)) return m;
    }
    return NULL;
}

const char* catalog_name(const CatalogModel* m, char* buf, int n)
{
    const CatalogCharacter* c = catalog_character(m->character);
    if (c && c->person == 2) snprintf(buf, (size_t)n, "%s", m->costume);
    else snprintf(buf, (size_t)n, m->costume[0] ? "%s (%s)" : "%s", c ? c->name : m->character, m->costume);
    return buf;
}
