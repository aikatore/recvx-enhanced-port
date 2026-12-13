/* Per-frame timing (exclusive time per category), for --profile and the F1 overlay. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* game thread: logic (default), vu0, vu1, gif recording, queue (waiting for the render
   thread), wait (vblank pacing); render thread: exec (GS emulation + GL), interp (replays),
   present (swap/vsync), idle (waiting for a frame, default) */
enum { PROF_LOGIC, PROF_VU0, PROF_VU1, PROF_GIF, PROF_QUEUE, PROF_WAIT,
       PROF_EXEC, PROF_INTERP, PROF_PRESENT, PROF_RIDLE, PROF_COUNT,
       /* game thread, the --profile CSV only (not the overlay): the game's per-frame steps, wrapped at link time
          (Linux and Android, game_prof.c): the scene (bhMainSequence; what its steps below leave is the room's and the player's
          draw), enemy / player / effect / item AI, camera, cut check, lights, event scripts, and the enemy,
          enemy-object, effect, item and water draws. VU0 / VU1 / GIF inside them stay theirs (innermost). */
       PROF_SCENE = PROF_COUNT, PROF_ENEMY, PROF_PLAYER, PROF_EFFECT, PROF_OBJITM, PROF_CAMERA, PROF_CUT, PROF_LIGHT,
       PROF_EVENT, PROF_D_ENEMY, PROF_D_ENEOBJ, PROF_D_EFFECT, PROF_D_OBJITM, PROF_D_WATER, PROF_ALL };
extern const char* const prof_names[PROF_ALL];
/* --profile CSV: the last executed frame's render-side counts (gs_gl.c, render thread; read as they are): GL draws,
   GS-path sprites, other GS-path primitives, native triangles, render-thread ms, GPU ms (timestamps, with
   RECVX_PERF_LOG or RECVX_GPU_TIME), texture uploads and their MB (the census: RECVX_PERF_LOG); then the last
   presented image's GPU ms (an in-between image or the frame's own) and the images presented since the last
   game frame (reset by the CSV line) */
enum { GSP_DRAWS, GSP_SPRITES, GSP_PRIMS, GSP_TRIS, GSP_CPU_MS, GSP_GPU_MS, GSP_TEXUP, GSP_TEXUP_MB, GSP_GPU_IMG_MS, GSP_IMAGES, GSP_N };
extern float gs_prof_stat[GSP_N];
/* --profile CSV: the game's state columns (game_prof.c): header or the values */
void prof_game_columns(char* buf, int size, int header);

typedef struct { float ms[PROF_COUNT]; float total; } ProfFrame;
extern void (*prof_tap)(const ProfFrame* f);   /* game thread, each measured frame before the CSV line (the in-game benchmark,
                                                  bench_glue.c: also gs_prof_stat's counts of that frame); NULL none */

extern int prof_enabled;          /* off: push/pop cost one branch */
extern int g_perf_graph;          /* the new menu's Performance Graph: the panel on screen (overlay.cpp) */
void prof_thread(int base_cat);   /* category for time outside any push on this thread */
void prof_push(int cat);          /* time is charged to the innermost category */
void prof_pop(void);
void prof_frame_end(void);        /* game thread: a game frame was submitted */
void prof_open_csv(const char* path);
int  prof_history(ProfFrame* out, int n);   /* last n frames, oldest first */

#ifdef __cplusplus
}
#endif
