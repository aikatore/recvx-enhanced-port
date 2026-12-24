/* The model catalog (docs/MODEL_CATALOG.md): one permanent ID for every character model, the game's own and those of every
   importer, the same for every player whatever is imported and in whatever order. The game's own numbers ("You appear as"
   chr, actors.h) move with the imports; the catalog translates. A native BioRand run
   selects by it (its looks/ options: biorand/core/brn_looks.h, brn.h brn_look). */
#ifndef RECVX_CATALOG_H
#define RECVX_CATALOG_H
#ifdef __cplusplus
extern "C" {
#endif

#define CATALOG_VERSION 1     /* + 1 with the first new row after a release (docs/MODEL_CATALOG.md) */
#define CATALOG_ID_MAX 43     /* an ID's longest length (the co-op hub's model keys hold 43 bytes, HUB_KEY_LEN) */

enum { CT_HUMAN = 1, CT_ZOMBIE = 2, CT_MONSTER = 4,   /* exactly one of these */
       CT_VOICE = 8,       /* speaks with voice lines of its own character (voices.c voice_model_chr) */
       CT_OWNMOTION = 16,  /* no human skeleton: plays its own motion, cannot act a person's part (ANIM_IDLE) */
       CT_NORANDOM = 32,   /* never drawn at random, only when chosen (the fish, the ant) */
       CT_HIDDEN = 64 };   /* unusable (a test figure, a broken one, only an arm): not listed for a choice either. Always with CT_NORANDOM */

typedef struct CatalogModel {
    short num;                 /* permanent too: for places that need a small number (a save's word); 1.. in the table's order */
    short chr;                 /* the game's own: its chr; COOP_CHR_DC; -1 an import, found by key */
    const char* id;            /* "umbrella/jill-stars": <source>/<name>, a-z 0-9 - */
    const char* character;     /* CatalogCharacter.id */
    const char* costume;       /* "" when there is only one */
    const char* key;           /* "<source>/<id on the disc>" (actor_import_key), NULL the game's own */
    unsigned char tags;        /* CT_* */
    short same;                /* the number of the model it looks the same as: valid, but not listed and never drawn, so that the two count once; else 0 */
} CatalogModel;
typedef struct CatalogCharacter { const char *id, *name; unsigned char person; } CatalogCharacter;   /* person 1: one being (Chris); 0: a kind (zombies); 2: a group of unnamed people, the costume is a model's whole name */

extern const CatalogModel catalog_models[];
extern const int catalog_model_n;
extern const CatalogCharacter catalog_characters[];
extern const int catalog_character_n;

const CatalogModel* catalog_find(const char* id);      /* NULL: no such ID */
const CatalogModel* catalog_by_num(int num);
const CatalogCharacter* catalog_character(const char* id);
int catalog_chr(const CatalogModel* m);                /* its chr in this game now, -1: not imported */
const CatalogModel* catalog_of_chr(int chr);           /* the model chr is now; NULL: none (0 as played, COOP_CHR_CINE, an unknown import) */
const char* catalog_name(const CatalogModel* m, char* buf, int n);   /* "Chris Redfield (S.T.A.R.S.)" */

#ifdef __cplusplus
}
#endif
#endif
