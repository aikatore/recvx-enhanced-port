/*
 * --profile CSV (host/prof.c): the game's state per game frame, and its per-frame steps timed.
 *
 * Columns: the room file (stage, room, case), the fixed camera cut, third person's camera active, the
 * player's position, the enemy slots whose step runs (eneset.c bhControlEnemy's test: the room's records, their
 * children and the extra enemies), how many of them are within 60 units (6 m), the live effects, the room's lights and enemy objects. They let a performance
 * catalogue (per room and camera) say what each frame had in it.
 *
 * The steps: on Linux and Android the link wraps the game's per-frame functions (pc/CMakeLists.txt, -Wl,--wrap=...;
 * the calls from game.c are in another file, so they go through __wrap_X), each charged to its own
 * profiler category (prof.h). With measuring off a wrap costs prof_push/prof_pop's one branch each;
 * nothing the game computes changes.
 */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../src/host/prof.h"
#include <stdio.h>

extern int tps_cam_active;   /* tps_glue.c */

void prof_game_columns(char* buf, int size, int header)
{
    int en = 0, near = 0, ef = 0;
    if (header) { snprintf(buf, (size_t)size, ",room,cut,tps,px,py,pz,enemies,enemies_near,effects,lights,en_objs"); return; }
    if (!sys || !plp || !rom) { snprintf(buf, (size_t)size, ",,,,,,,,,,,"); return; }
    for (int i = 0; i < sys->ewk_n && i < PC_ENE_SLOTS; i++) {
        const BH_PWORK* ep = &ene[i];
        float dx, dz;
        if (!(ep->flg & 0x1) || (ep->stflg & 0x41000000)) continue;
        en++;
        dx = ep->px - plp->px; dz = ep->pz - plp->pz;
        near += dx * dx + dz * dz < 60.0f * 60.0f;   /* (about 6 m: 10 units a metre) */
    }
    for (int i = 0; i < 512; i++) ef += (eff[i].flg & 1) && eff[i].id != 0;
    snprintf(buf, (size_t)size, ",%d%02d%d,%d,%d,%.0f,%.0f,%.0f,%d,%d,%d,%d,%d", sys->stg_no, sys->rom_no, sys->rcase, cam.ncut,
             tps_cam_active, plp->px, plp->py, plp->pz, en, near, ef, rom->lgt_n, sys->en_objn);
}

#ifdef RECVX_PROF_WRAP
#define WRAP(fn, cat) void __real_##fn(void); void __wrap_##fn(void) { prof_push(cat); __real_##fn(); prof_pop(); }
WRAP(bhMainSequence, PROF_SCENE)
WRAP(bhControlEnemy, PROF_ENEMY)
WRAP(bhControlPlayer, PROF_PLAYER)
WRAP(bhControlEffect, PROF_EFFECT)
WRAP(bhControlObjItm, PROF_OBJITM)
WRAP(bhControlCamera, PROF_CAMERA)
WRAP(bhControlLight, PROF_LIGHT)
WRAP(bhControlEvent, PROF_EVENT)
WRAP(bhDrawEnemy, PROF_D_ENEMY)
WRAP(bhDrawEneObject, PROF_D_ENEOBJ)
WRAP(bhDrawEffect, PROF_D_EFFECT)
WRAP(bhDrawObjItm, PROF_D_OBJITM)
WRAP(bhDrawGeneralPurposeWater, PROF_D_WATER)
/* (bhCheckCut takes an int) */
void __real_bhCheckCut(int); void __wrap_bhCheckCut(int m) { prof_push(PROF_CUT); __real_bhCheckCut(m); prof_pop(); }
#endif
