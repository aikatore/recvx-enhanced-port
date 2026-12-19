/* Native BioRand in the game (docs/BIORAND_INGAME.md "Native BioRand"): the generator module (pc/biorand/capi.h,
   loaded with SDL_LoadObject only while it generates, so it never sits in the i686 image's window), a run generated on
   a thread of its own from the game's disc image, and the run a game plays: its folder <mods>/biorand-runs/<id>/ is
   the active mod pack (modpack.h) while this game plays it. EXTRA > BIORAND's GENERATE and GAME SETUP's START GAME
   with Game Type BioRand start it (glue/brn_menu.c). Game thread, except where said. */
#ifndef RECVX_BRN_H
#define RECVX_BRN_H
#ifdef __cplusplus
extern "C" {
#endif

#define BRN_KEEP_RUNS 1   /* generated runs kept in <mods>/biorand-runs: only the current one (the user: no switching between seeds; a run
                             is ~316 MB and regenerates byte-identical from its seed). Deleted after a GENERATE succeeds, so a
                             failed one keeps the old run. */

enum { BRN_IDLE, BRN_BUSY, BRN_DONE, BRN_FAILED, BRN_STOPPED };
/* starts generating seed + config (JSON: the screen's canonical configuration): 1 started, 0 not (why: brn_gen_poll's
   msg; the module missing or of another version) */
int  brn_gen_start(unsigned seed, const char* config);
/* BRN_BUSY (stage: capi.h BRN_ST_*), BRN_DONE (msg: the run's folder), BRN_FAILED (msg: why, English, and where the
   log is), BRN_STOPPED (cancelled); once it is no longer busy the module is unloaded and the state goes back to idle
   at the next brn_gen_start */
int  brn_gen_poll(int* stage, char* msg, int n);
void brn_gen_cancel(void);   /* (any thread) */
/* this game plays the run in dir (its mod.ini's behaviours; nothing of the legacy BioRand); a title menu ends it
   (brn_game(0), and biorand_scan selects the legacy pack again) */
void brn_play(const char* dir);
void brn_game(int on);
int  brn_playing(void);      /* (any thread) */

#ifdef __cplusplus
}
#endif
#endif
