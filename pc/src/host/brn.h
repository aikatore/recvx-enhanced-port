/* Native BioRand in the game (docs/BIORAND_INGAME.md "Native BioRand"): the generator module (pc/biorand/capi.h,
   loaded with SDL_LoadObject only while it generates, so it never sits in the i686 image's window), a run generated on
   a thread of its own from the game's disc image, and the run a game plays: its folder <mods>/biorand-runs/<id>/ is
   the active mod pack (modpack.h) while this game plays it. EXTRA > BIORAND's GENERATE and GAME SETUP's START GAME
   with Game Type BioRand start it (glue/brn_menu.c). Game thread, except where said. */
#ifndef RECVX_BRN_H
#define RECVX_BRN_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BRN_KEEP_RUNS 1   /* generated runs kept in <mods>/biorand-runs: the current one (the user: no switching between seeds; a run is
                             ~360-400 MB) and every one a save still needs (brn.c keep_list): it regenerates byte-identical from its
                             seed, but only with the generator version that made it, and the next update may bring another. The
                             rest is deleted after a GENERATE succeeds, so a failed one keeps the old run. */

extern int g_brn_notice_off;   /* ini biorand_notice_off: EXTRA > BIORAND's "experimental" notice answered DON'T SHOW AGAIN (config.c) */

enum { BRN_IDLE, BRN_BUSY, BRN_DONE, BRN_FAILED, BRN_STOPPED };
/* starts generating seed + config (JSON: the screen's canonical configuration): 1 started, 0 not (why: brn_gen_poll's
   msg; the module missing or of another version) */
int  brn_gen_start(unsigned seed, const char* config);
/* BRN_BUSY (stage: capi.h BRN_ST_*), BRN_DONE (msg: the run's folder), BRN_FAILED (msg: why, English, and where the
   log is), BRN_STOPPED (cancelled); once it is no longer busy the module is unloaded and the state goes back to idle
   at the next brn_gen_start */
int  brn_gen_poll(int* stage, char* msg, int n);
void brn_gen_cancel(void);   /* (any thread) */
int  brn_quit(void);         /* the program ends (host.c quit): cancelled; 1 while the thread still runs */
/* this game plays the run in dir (its mod.ini's behaviours; nothing of the legacy BioRand); a title menu ends it
   (brn_game(0), and biorand_scan selects the legacy pack again) */
void brn_play(const char* dir);
void brn_game(int on);
int  brn_playing(void);      /* (any thread) */
void brn_stop(void);         /* no native run is selected any more: the legacy pack counts again (nothing when none is) */
/* what the run decides besides its room files (mod.ini [run]; modpack.h RUN_*), any thread: the seed of what (RUN_CAST ...;
   a stream of its own each, so no option moves another's picks), an option (RUN_ENEMIES, RUN_EXTRA ...). fallback: no
   native run plays, or its mod.ini has none (the user's own setting counts) */
unsigned brn_seed(int what, unsigned fallback);
int      brn_opt(int what, int fallback);
/* who looks like whom in the run (its looks/ options; docs/BIORAND_NATIVE.md "Looks"): the one answer for the player, the
   cutscenes and co-op. The look of character c (0 Claire, 1 Chris, 2 Steve, 3 Wesker, 4 Alfred, 5 Alexia, 6 Rodrigo) in room
   file room (it counts only for 2..6 of a run with "New Each Scene", game thread then; -1: none): -1 the run says nothing (as
   without the options), 0 the game's own look, also in place of a model not imported here, else its chr (actors.h) */
int      brn_look(int c, int room);
int      brn_look_own(int c);     /* Claire's (0) or Chris's (1) own setting is given, not only the player's */
/* the enemies' of category c (enemymdl.h EM_*; EM_CATS: the monsters only cutscenes show): -1 the run says nothing (the user's
   own Enemy Models count), 0 they stay themselves, 1 it has a model for them: brn_enemy_look, the one of slot `slot` in room
   (any thing's number), as brn_look */
int      brn_enemy_looks(int c);
int      brn_enemy_look(int c, unsigned room, unsigned slot);
unsigned brn_looks_key(void);     /* changes with the run's looks; 0: it has none */

/* a native run's save: two words of its card bytes (sys->itm[288..289], biorand_glue.c), BRN_SAVE_TAG | BRN_SHORT(id) and the seed */
#define BRN_SAVE_OFS (0x1F4 + 4 * 288)
#define BRN_SAVE_TAG 0x4E000000u
/* a save (biorand_glue.c) and a co-op host (coop_glue.c) name a run by its seed and the low bits of its id: shown and
   compared as BRN_SHORT(id), 6 hex digits */
#define BRN_SHORT(id) ((unsigned)(id) & 0xFFFFFFu)
int  brn_play_named(unsigned seed, unsigned id);   /* 1: that run is in <mods>/biorand-runs and this game plays it; 0: not there (no run plays) */
/* <save_dir>/biorand/runs.ini: every run this install made or played, "<id> = <run code>" (brn_config.h brn_code_write),
   newest last, so a save whose run is gone can have it made again. note: the run played now, under its code */
void brn_runs_note(const char* code);
int  brn_runs_find(unsigned seed, unsigned id, char* code, size_t n);   /* its code; 0 none */
/* the RUN page's EXPORT HINT SHEET: the hints.html of the run with this code copied into the save folder; path: the
   copy, whole. 0: that run is not here */
int  brn_export_hints(const char* code, char* path, size_t n);

#ifdef __cplusplus
}
#endif
#endif
