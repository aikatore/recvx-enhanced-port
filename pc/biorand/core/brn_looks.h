/* Native BioRand: who looks like whom (docs/BIORAND_NATIVE.md "Looks"). The text value of a looks/ option, the group of
   models it means, and the seeded draw. Models are named by the catalog's permanent IDs and numbers (docs/MODEL_CATALOG.md)
   only, never by what is imported here, so a run gives everybody the same IDs. Used by the generator and by the game (a run
   whose looks change per cutscene draws again per room). Plain C99, no state, no allocation; the text is untrusted.
   A value is one of
     default | original | random
     <source>/<name>                       exactly this model
   or a list, separated by spaces, of what to draw from (their union; "-" in front takes away, wherever it stands):
     <source>/<name>  @<character>  #human #zombie #monster #voice #own-motion  <beginning of an ID>*
   Whatever is not known is left out of a list; a value with nothing known in it is "default". */
#ifndef BRN_LOOKS_H
#define BRN_LOOKS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BRN_LOOK_MODELS 512     /* the catalog's numbers fit (checked when compiling) */
#define BRN_LOOK_GROUPS 16      /* @, # and * entries of a list; one with more is written out as its models */
#define BRN_LOOK_IN 32768       /* a value's text as given, at most; a longer one is "default" */
#define BRN_LOOK_TEXT 16384     /* a value's canonical text fits, with its NUL (every model named: about 12000) */
#define BRN_LOOK_PACK 256       /* a value in a run code, at most (every model named: 62 bytes) */

typedef struct BrnSet { uint32_t w[BRN_LOOK_MODELS / 32]; } BrnSet;   /* a set of models: bit = permanent number */
static inline int  brn_set_has(const BrnSet* s, int n) { return n > 0 && n < BRN_LOOK_MODELS && (s->w[n / 32] >> (n % 32) & 1); }
static inline void brn_set_add(BrnSet* s, int n) { if (n > 0 && n < BRN_LOOK_MODELS) s->w[n / 32] |= (uint32_t)1 << (n % 32); }
static inline void brn_set_del(BrnSet* s, int n) { if (n > 0 && n < BRN_LOOK_MODELS) s->w[n / 32] &= ~((uint32_t)1 << (n % 32)); }
int brn_set_count(const BrnSet* s);

enum { BRN_LOOK_DEFAULT, BRN_LOOK_ORIGINAL, BRN_LOOK_RANDOM, BRN_LOOK_MODEL, BRN_LOOK_LIST };
typedef struct BrnGroup { unsigned char neg, type; short a, b; } BrnGroup;
typedef struct BrnLook {
    int kind;                   /* BRN_LOOK_* */
    int num;                    /* MODEL: its number */
    int groups;                 /* LIST: @, # and * entries, sorted (what they mean does not depend on the order) */
    BrnGroup group[BRN_LOOK_GROUPS];
    BrnSet in, out;             /* LIST: the models named one by one, and those taken away */
} BrnLook;

void brn_look_parse(const char* text, size_t len, BrnLook* l);      /* never fails */
int  brn_look_text(const BrnLook* l, char* out, size_t cap);        /* the canonical text: its length, or -1 */
int  brn_look_pack(const BrnLook* l, unsigned char* p, int cap);    /* the run code's bytes: how many, or -1 */
int  brn_look_unpack(const unsigned char* p, int n, int* i, BrnLook* l);   /* 0, or -1: not a value */
void brn_look_set(const BrnLook* l, BrnSet* s);                     /* the models a MODEL or LIST means */
/* the catalog as far as a menu needs it (num 1..brn_look_models()) */
int  brn_look_models(void);
const char* brn_look_id(int num);                                   /* NULL: no such model */
int  brn_look_num(const char* id);                                  /* 0: none */
int  brn_look_listed(int num);                                      /* offered for a choice: neither hidden nor a double */
const char* brn_look_name(int num, char* buf, size_t n);            /* "Jill Valentine (S.T.A.R.S.)", English */

int  brn_look_acts(int num);                                        /* shaped like a person: can stand in for one (not CT_OWNMOTION) */

/* ---- the roles and their draw: the persons, then the enemies fought (enemymdl.h EM_*, in that order) and the monsters
   only cutscenes show */
enum { BRN_ROLE_PLAYER /* (runs made before a character had one row) */, BRN_ROLE_CLAIRE, BRN_ROLE_CHRIS, BRN_ROLE_STEVE, BRN_ROLE_WESKER,
       BRN_ROLE_ALFRED, BRN_ROLE_ALEXIA, BRN_ROLE_RODRIGO, BRN_PERSONS, BRN_ROLE_ENEMY = BRN_PERSONS, BRN_ROLE_MONSTERS = BRN_ROLE_ENEMY + 6, BRN_ROLES };
extern const char* const brn_role_name[BRN_ROLES];                  /* "claire", ..., "zombie", ...: looks/<name>, looks/enemy/<name>, mod.ini look_<name> */
enum { BRN_GAME_UMBRELLA, BRN_GAME_DARKSIDE, BRN_GAME_DREAMCAST, BRN_GAME_OUTBREAK2, BRN_GAMES };
extern const char* const brn_game_name[BRN_GAMES];                  /* "umbrella", ...: the IDs' source */
#define BRN_ROOM_LOOKS 3        /* the enemies of one kind in a room are drawn from this many models (enemymdl.h EM_ROOM_PICKS) */
int  brn_look_game(int num);                                        /* BRN_GAME_* the model comes from, or -1: this game */
#define BRN_DRAW_DEFAULT 0      /* a role's number: as without the option */
#define BRN_DRAW_ORIGINAL (-1)  /* the game's own look */
#define BRN_DRAW_POOL (-2)      /* BrnLooks only: drawn from its pool */
typedef struct BrnLooks {
    unsigned seed;
    int unique;                 /* a drawn role is nobody another role is */
    struct { short num; BrnSet pool; } role[BRN_ROLES];
} BrnLooks;
/* the options' values to roles with their pools: "random" draws from pool[0] (looks/pool), the enemies and monsters from
   pool[1] (looks/enemy/pool). A pool with nothing left makes the role DEFAULT; the bits returned say which */
unsigned brn_looks_make(BrnLooks* o, const BrnLook role[BRN_ROLES], const BrnLook* const pool[2], int unique, unsigned seed);
/* an enemy's model number (r BRN_ROLE_ENEMY + EM_*, or BRN_ROLE_MONSTERS), or BRN_DRAW_DEFAULT / _ORIGINAL: drawn from the
   seed, the room and the slot alone */
int  brn_looks_enemy(const BrnLooks* o, int r, unsigned room, unsigned slot);
/* everybody's model number (or BRN_DRAW_DEFAULT / _ORIGINAL) in one scene (0: the whole game). The looks of
   those who are played (PLAYER, CLAIRE, CHRIS) are the same in every scene */
void brn_looks_draw(const BrnLooks* o, unsigned scene, short num[BRN_ROLES]);
int  brn_looks_any(const BrnLooks* o);                              /* a role is not DEFAULT */
/* a run's mod.ini [run] lines ("look_wesker = darkside/krauser" as drawn for the whole game; each: what is drawn again in every
   room as "pool_wesker = <hex, a bit per permanent number>") and one of them read back into *o and *each: 1, 0 not one of
   these keys, -1 a bad value (an ID this game does not know: the role stays DEFAULT) */
int  brn_looks_ini(const BrnLooks* o, int each, char* out, size_t cap);   /* its length, or -1 */
int  brn_looks_line(BrnLooks* o, int* each, const char* key, const char* val);

#ifdef __cplusplus
}
#endif
#endif
