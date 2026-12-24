/* Mod packs (docs/modding/README.md "Mod packs"): a folder that is a mod of its own - room files RM_*.RDX, archive
   entries (SYSTEM.AFS/10, ...), plain disc files - plus an optional mod.ini that says which of the port's game patches
   it needs. While a game plays the pack its folder comes before <mods>/ in every lookup (audio/adx.c mod_open_path,
   teleport.c room_files); otherwise it is never read. Nothing here knows what made the pack: the game state that picks
   it (pack_select) does. Today that is the BioRand pack in <mods>/biorand (biorand.c biorand_scan), whose legacy
   packs have no mod.ini and get all behaviours through pack_select's defaults.

   mod.ini (INI: "[section]", "key = value", ';' starts a comment anywhere, '#' at a line's start; names any case):
     [mod]         name, kind (informational), disc (the disc it was made from; read, not checked yet),
                   ignore = NAME[, NAME...] (files of the folder never served, e.g. ADV.AFS/2)
     [behaviours]  rifle_ammo_stack, nosferatu_cure, box_key_items, script_weapon_skip, start_kit = 0 or 1 (default 0)
     [run]         a generated mod's generator (version), seed (decimal), id (hex), config (file name); the run's seeds of the
                   port's own randomizers appearance_seed, cast_seed, enemies_seed, voices_seed (decimal) and their options
                   enemies, cast, voices, appearance (0/1), enemies_selection (wild, mild, custom), enemies_extra (0..8),
                   enemy_rates (the "Custom" rates as recvx.ini's: "1:5 5.0:2 v1:1"), cast_monsters (0/1; given at all: the run also says
                   how the enemies look, below)
                   (brn.c brn_seed, brn_opt; docs/BIORAND_INGAME.md "M9");
                   looks_seed, looks_unique, looks_each, look_<role> = <model ID> | original, pool_<role> = <hex>: who looks like
                   whom (brn_looks.h brn_looks_line; the game's: brn.c brn_look);
                   gold_lugers (the Gold Lugers' rounds at their pickup, a native run's: biorand_glue.c pc_pickup_rounds)
     [locks]       door locks the game enforces (pc/glue/doorlock_glue.c), one line per door trigger of a room file:
                   "<rdt>:<trigger> = blocked | side F | unlock F | key ITEM F HOLD" (rdt: the map's 4 hex digits, stage + 1,
                   room, case; F, HOLD: ev_flg bits 1..1023; HOLD 0 none): blocked never opens, side opens once F is set,
                   unlock sets F when used, key sets F when used with ITEM in the bag (HOLD: see doorlock_glue.c)
   Unknown sections and keys are skipped (newer mods); a line that is none of these is counted as malformed and skipped. */
#ifndef RECVX_MODPACK_H
#define RECVX_MODPACK_H
#include <stddef.h>
#include <stdint.h>
#include "../../biorand/core/brn_looks.h"
#ifdef __cplusplus
extern "C" {
#endif

enum {
    BH_RIFLE_STACK = 1,    /* rifle_ammo_stack: rifle and assault rifle bullets stack (biorand_glue.c biorand_frame) */
    BH_NOSFERATU = 2,      /* nosferatu_cure: Claire's poison ends with Nosferatu */
    BH_BOX_KEYS = 4,       /* box_key_items: every key item may go in the item box (sub1.c ItemBoxChange) */
    BH_ARMS_SKIP = 8,      /* script_weapon_skip: a weapon the script hands over that the bag lacks is not put in the hand */
    BH_START_KIT = 16,     /* start_kit: a co-op guest gets the pack's start inventory (room 0/0's entry block) */
};

enum { LK_BLOCKED = 1, LK_SIDE, LK_UNLOCK, LK_KEY };
typedef struct PackLock {
    uint16_t rdt;                         /* the map's room id: (stage + 1) << 12 | room << 4 | case */
    uint8_t trig, kind;                   /* the door's trigger (rom->etcp index), LK_* */
    uint16_t flag, hold;                  /* ev_flg bits (0: none) */
    uint8_t item, pad;
} PackLock;
#define PACK_LOCKS 1024

enum { RUN_APPEARANCE, RUN_CAST, RUN_ENEMIES, RUN_VOICES, RUN_SEEDS };   /* ModIni.seed_of, opt (opt also:) */
enum { RUN_SELECTION = RUN_SEEDS, RUN_EXTRA, RUN_MONSTERS, RUN_OPTS };     /* ModIni.opt only */

typedef struct ModIni {
    unsigned behaviours;                  /* BH_* */
    char name[64], kind[32], disc[96], ignore[160];
    char generator[48], config[64];       /* [run] */
    uint32_t seed;
    uint64_t id;
    uint64_t rooms_size;                  /* [run] rooms_size: the bytes of its room files (brn.c rooms_whole), 0 not given */
    int run;                              /* [run] has a seed or an id */
    int gold_lugers;                      /* [run] gold_lugers: the Gold Lugers' rounds at their pickup (1..255), 0 none */
    uint32_t seed_of[RUN_SEEDS];          /* [run] <what>_seed (RUN_APPEARANCE ...) */
    unsigned have_seed;                   /* ... a bit per seed given */
    signed char opt[RUN_OPTS];            /* [run] enemies, cast, voices, appearance (0/1), enemies_selection (EnemyOpts.variety: 0
                                             mild, 1 wild, 2 custom), enemies_extra (0..8), cast_monsters (0/1); -1 not given (an older run) */
    char enemy_rates[160];                /* [run] enemy_rates, "" not given (the user's own count) */
    BrnLooks looks;                       /* [run] looks_..., look_<role>, pool_<role> */
    int looks_each;                       /* the story characters' drawn again in every room */
    short look[BRN_ROLES];                /* ... as drawn for the whole game: model numbers, BRN_DRAW_DEFAULT, _ORIGINAL */
    int nlocks;                           /* [locks] */
    PackLock locks[PACK_LOCKS];
} ModIni;

/* text (n bytes, no NUL needed) into *m (zeroed first); the count of malformed lines, 0 all well */
int modini_parse(const char* text, size_t n, ModIni* m);

/* the pack this install plays when a game asks for it: its folder (NULL none), the mod.ini text used when the folder
   has none (NULL: no behaviours), playing: whether the game plays it now (called on any thread). Reads dir/mod.ini. */
void pack_select(const char* dir, const char* defaults, int (*playing)(void));
const char* pack_path(void);              /* the selected pack's folder, played now or not; NULL none */
const char* pack_dir(void);               /* the folder while the game plays it, else NULL */
int pack_behaviour(unsigned bh);          /* the game plays a pack whose mod.ini switches bh on */
int pack_serves(const char* name);        /* name (an archive entry or file) is not on the pack's ignore list */
const ModIni* pack_ini(void);             /* the selected pack's mod.ini as read (or its defaults) */

#ifdef __cplusplus
}
#endif
#endif
