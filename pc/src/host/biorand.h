/* BioRand (https://github.com/biorand/classic, MIT): a randomizer that reads the player's disc image and
   writes a pack for this port into <mods>/biorand/ - room files RM_*.RDX, SYSTEM.AFS/10 and /11 (player
   models), ADV.AFS/2 (title background), log_pl0.txt (the spoiler log with the seed). The folder is
   BioRand's: it deletes and writes it whole. It is a mod pack (modpack.h; biorand_scan selects it): the mods loader
   serves its files over <mods>/ only while the game plays BioRand (biorand_active); off, the folder is ignored. Its
   game patches come from its mod.ini, or without one (BioRand Classic writes none) all of them (biorand.c legacy_ini).
   BioRand is a state of the game, not a setting: START on the BIORAND screen begins a BioRand game, a save
   keeps it (its words, biorand_glue.c), a co-op host's lobby rule BIORAND gives it to the lobby's new game;
   NEW GAME and BATTLE GAME from the title are always without it (biorand_game(0) at each title menu).
   docs/modding/README.md "Randomizer (BioRand)", pc/glue/biorand_glue.c. */
#ifndef RECVX_BIORAND_H
#define RECVX_BIORAND_H
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

/* BioRand's seed number from its seed string "R840-0KR3-T4HH..." (RandoConfig.ToString: 'R', three digits, '-', the
   20-bit seed as 4 characters of its 32-letter alphabet, low 5 bits first, '-', the options); -1 when it is none */
static inline int pc_biorand_seed(const char* s)
{
    static const char abc[] = "0123456789ABCEFGHJKLMNPQRTUVWXYZ";
    int v = 0, i;
    for (i = 0; i < 10; i++)
        if (!s[i]) return -1;
    if (s[0] != 'R' || s[4] != '-' || s[9] != '-') return -1;
    for (i = 0; i < 4; i++) {
        const char* p = memchr(abc, s[5 + i] >= 'a' && s[5 + i] <= 'z' ? s[5 + i] - 32 : s[5 + i], 32);
        if (!p) return -1;
        v |= (int)(p - abc) << (5 * i);
    }
    return v;
}

void biorand_scan(void);              /* look at <mods>/biorand again (the start, the title menu) */
int  biorand_pack(void);              /* a generated pack is there */
int  biorand_seed(void);              /* its seed number (BioRand's, 0..1048575), -1 unknown */
unsigned int biorand_id(void);        /* the pack: a hash of its seed line (all options), log and room files; 0 none */
const char* biorand_seed_text(void);  /* "seed 123456", "" unknown */
const char* biorand_seed_string(void);   /* the pack's whole seed string (68 characters, decodable), "" unknown */
int  biorand_active(void);            /* the loader serves the pack now: this game's state, a co-op guest the host's choice */
void biorand_game(int on);            /* this game's state: 0 at each title menu, 1 START (BIORAND screen), a save's words,
                                         the co-op host's lobby rule for the lobby's new game */
int  biorand_next(void);              /* what co-op sends and shows: in a game biorand_active; at the title the game about to
                                         start (START's, a loaded save's, else the host's lobby rule BIORAND) */
int  biorand_shown(void);            /* BioRand exists (g_dev_mode) */
const char* biorand_locked(void);     /* why the lobby rule cannot change now (no pack, in game, a co-op guest), or NULL */
int  biorand_setting(void);           /* the co-op host's lobby rule BIORAND (ini biorand), whether or not a pack is there */
int  biorand_toggle(void);            /* the lobby rule's row: flips it; 0 when it is locked (biorand_locked) */
int  biorand_rifle_stack(void);       /* rifle ammo stacks: the setting, or the played pack's rifle_ammo_stack */
void* biorand_room0(int* size);       /* the pack's room 0/0 (RM_0000.RDX) expanded, malloc'd (free it); NULL none */
/* the pack's spoiler log (log_pl0.txt, spoiler.h) as read, NULL when *state is not SPOILER_OK; read at the first call
   and again only after the pack or the file changed (game thread; the --dev spoiler screen, spoiler_menu.c) */
enum { SPOILER_NONE, SPOILER_OK, SPOILER_MISSING, SPOILER_BROKEN };
struct Spoiler;
const struct Spoiler* biorand_spoiler(int* state);
/* Android, iOS: the app can neither download nor run BioRand (x64 desktop programs; no curl or tar; Android 10 and later
   run no downloaded program). Its menus hide what downloads, updates or runs it, show BIORAND_NO_PACK where packs
   would be generated and offer Import BioRand Pack (a pack generated on a PC, zipped). Playing a pack is as on the desktop. */
#ifdef RECVX_MOBILE
#define BIORAND_GENERATES 0
#define BIORAND_NO_PACK "Generate BioRand packs on a PC, then import the pack here."
#else
#define BIORAND_GENERATES 1
#define BIORAND_NO_PACK "Generate a BioRand game first."
#endif
/* importing a pack from a ZIP (biorand_zip.c, built for Android and iOS only: the app cannot download or run BioRand;
   docs/ANDROID.md "BioRand"). check: the ZIP read and its log's seed (game thread), NULL or why not (English);
   import: a thread checks it again and unpacks it in place of <mods>/biorand (0: one runs); status: BZ_*, the bytes */
typedef struct BrZipInfo { int seed, rooms, entries, skipped; uint64_t bytes; } BrZipInfo;   /* (stdint: the glue's long is 64-bit) */
enum { BZ_IDLE, BZ_BUSY, BZ_DONE, BZ_ERROR, BZ_CANCELLED };
const char* brzip_check(const char* zip, BrZipInfo* inf);
int  brzip_import(const char* zip, const char* mods);
int  brzip_status(int64_t* done, int64_t* total, const char** error);   /* error: BZ_ERROR's (English or translated) */
void brzip_cancel(void);
void brzip_recover(const char* mods);   /* the start: an interrupted import's old pack back into <mods>/biorand */
/* generating (docs/BIORAND_INGAME.md S5; the BIORAND screen, game thread) */
int  biorand_mods_free_mb(void);      /* the mods folder (created) has this much free space in MB; -1 unknown */
int  biorand_iso_known(void);         /* the game's disc image path is set */
int  biorand_generate(const char* seed_string);   /* the private settings.json, then the CLI's thread (biorand_cli_generate):
                                                     1 started, 0 a job runs, -1 settings.json not written,
                                                     -2 the disc image is a CHD (the CLI reads an ISO only) */
/* The automatic update check (game thread; docs/USER_GUIDE.md "BioRand"): only where BioRand is used, so a player who
   never opens it is never asked. check: GAME SETUP with Game Type BioRand (NEW GAME, EXTRA > BIORAND, the co-op host's
   lobby; its START GAME too), the legacy BIORAND screen; at most once a run, and then only when the CLI is installed,
   the last answered check is a day old (biorand_check_time) and automatic update checks are allowed (Check For Updates
   not Off, no RECVX_UPDATE_CHECK=0; RecompLauncher does not update BioRand: it runs there too; never on Android). It
   asks in the background (biorand_dl.h biorand_auto_start) and never waits. offer: 1 once a run, when its answer is a
   nightly that is neither the installed CLI nor skipped: the caller asks (A BioRand update is available ...) where
   nothing else is going on. skip: SKIP THIS VERSION (ini biorand_skip; a newer nightly asks again). */
void biorand_auto_check(void);
int  biorand_auto_offer(void);
void biorand_auto_skip(void);
void biorand_frame(void);             /* game thread, every frame: rifle ammo stacking, Nosferatu's poison ending with him (biorand_glue.c) */
/* "Show Randomized Item Models" (GAMEPLAY ini biorand_item_models, default 1; pc/glue/itemmdl_glue.c): an item spot whose
   pickup BioRand changed shows the new item's ground model. Its catalogue: per item id the MLB of its first item record
   in the room files (mmis: that record's offset mod 64, as the copy wants it) and the texture list the room uploads for
   it (tmis likewise; ends with a code -1; NULL untextured), read on a thread of its own at the first want (any thread
   reads it after; it never changes). want: 1 ready, 0 not yet (started now while the setting is on; biorand_frame asks) */
typedef struct BrItemModel { const unsigned char *mlb, *tex; int mlen, tlen, mmis, tmis, room; } BrItemModel;
int biorand_item_models_want(void);
const BrItemModel* biorand_item_model(int id);   /* NULL: no ground model of item id (or not read yet) */
int biorand_item_models_on(void);     /* the setting is on and this game plays a pack (legacy, or a native run: brn.h) */
double biorand_ms(void);              /* a monotonic clock in ms (the room load's cost in the log) */

/* game thread (biorand_glue.c): the save words, a co-op guest's start inventory */
void pc_biorand_stamp(void);                       /* the game state's save words: the current BioRand state */
void pc_biorand_start_kit(void);                   /* the pack's start inventory into ours (room 0/0's entry block) */
int  pc_biorand_save_differs(const void* save);    /* a save region (card bytes) made with another BioRand state: 1; a native run that is not
                                                      here: 2 it cannot be loaded, 3 it can be generated again */
int  pc_biorand_save_accept(void* save);           /* loaded anyway: its words become the current state; 0: its native run is made again first (pc_biorand_mend) */
const char* pc_biorand_ask(int line);              /* the warning's lines 0..2 (after save_differs) */
/* "Randomize Played as" (biorand_glue.c, save words BR_APPEAR, BR_APPEAR2): the looks this game was given, -1 none (the user's own) */
/* a random look ("Randomize Character Model", the new menu's You Look Like = Random), any game since the menu rework (D3):
   picked from the pack's seed in a BioRand game, else from the enemy seed (EnemyOpts.seed) + a fixed offset; a co-op
   guest's from the host's seed + its player slot, not stored (D19) */
void pc_biorand_appear_new(void);                  /* a new game: picked now into the save words, or none */
int  pc_biorand_appear(int ply);                   /* in game: the picked "You appear as" chr of character ply (0 Claire, 1 Chris, 2 Steve, 3 as Chris; -1 the one played now), -1 none */
void pc_biorand_appear_drop(void);                 /* the user chose a look in game: this game's picks go */
int  pc_appear_run_own(int c);                      /* a native run's own setting for Claire (0) or Chris (1) counts now: a look of their own */
int  pc_appear_separate(void);                     /* Claire and Chris have looks of their own: this game's random looks per
                                                      character, else "Character Models" Per Character (the new menu's Separate Looks) */
/* the picks for seed (3: Claire, Chris, Steve's section; Per Character, else one) as the game makes them: 0 none (an empty
   Custom pool); for the menu's preview and tests */
int  pc_appear_pick(unsigned seed, int per, int* chr);
unsigned pc_appear_seed(int br_seed);              /* the seed a random look takes: br_seed (a BioRand game's), or with -1 the
                                                      enemy seed + the offset (any other game) */
/* co-op (coop_glue.c): -1 not a guest in a session (our own setting counts), else the host's choice (0/1) */
int coop_biorand(void);
/* native BioRand runs (docs/COOP.md "BioRand"): 1 a guest whose host plays one (coop_biorand is 0 then); and the run the
   other side lacks (host: the guest; guest: we do), at the title: 1, *seed its seed; else 0 */
int coop_run_host(void);
int coop_run_missing(unsigned* seed);
int coop_run_is_host(void);   /* a guest: the run we play is the host's */
/* a guest whose pack is not the host's, at the title (protocol 30, docs/BIORAND_INGAME.md S5b): the host's seed string
   while the BIORAND screen offers or generates it, else NULL (*dig: the host's CLI digest, first hex digits, "" unknown);
   the reply: 1 generating, 2 generated (compared again), 0 not (the guest leaves) */
const char* coop_biorand_offer(const char** dig);
void coop_biorand_reply(int r);

#ifdef __cplusplus
}
#endif
#endif
