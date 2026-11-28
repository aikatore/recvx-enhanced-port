/* The game's byte formats (docs/ARCHITECTURE.md "64-bit: pointers in the game's data"). Only compile-time checks, no
 * code or data.
 * - The disc's formats with pointer fields in their 32-bit layout (pc_disc32.h): Ninja models, motions and texture
 *   lists (MLB/MNB, .cvxm: binfunc.c bhMlbBinRealize & co.), the room file's header and its cut table. Every build:
 *   the 32-bit build relocates them in place, so its native structs must be these layouts; a 64-bit build converts
 *   them on load (disc64.c), and the glue reads room files through them.
 * - The tables the game reads in place on every build (their pointer fields keep 32 bits: types.h), the saves (the
 *   card's and the native file's data, SYS_WORK's save region), and the sizes the original wrote as literals.
 * Co-op's BH_PWORK and FW_WORK runs are checked in coop_own.c. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../include/pc_disc32.h"

#define PIN(c, what) _Static_assert(c, what)

/* the disc's layouts (pc_disc32.h) */
PIN(sizeof(NJS_CNK_OBJECT32) == 0x34 && offsetof(NJS_CNK_OBJECT32, model) == 4 && offsetof(NJS_CNK_OBJECT32, child) == 0x2C
    && offsetof(NJS_CNK_OBJECT32, sibling) == 0x30, "NJS_CNK_OBJECT32: the MLB's object stride (placer_glue.c, dc.c read it so)");
PIN(sizeof(NJS_CNK_MODEL32) == 0x18 && offsetof(NJS_CNK_MODEL32, r) == 0x14, "NJS_CNK_MODEL32");
PIN(sizeof(NJS_MODEL32) == 0x28 && offsetof(NJS_MODEL32, meshsets) == 12 && offsetof(NJS_MODEL32, mats) == 16
    && offsetof(NJS_MODEL32, nbMeshset) == 20, "NJS_MODEL32 (bhBscBinRealize)");
PIN(sizeof(NJS_MESHSET32) == 0x18 && offsetof(NJS_MESHSET32, meshes) == 4 && offsetof(NJS_MESHSET32, vertuv) == 0x14, "NJS_MESHSET32");
PIN(sizeof(NJS_MOTION32) == 12 && offsetof(NJS_MOTION32, mdata) == 0 && sizeof(NJS_MDATA2_MOD32) == 8, "NJS_MOTION32, NJS_MDATA2_MOD32 (bhMnbBinRealize)");
PIN(sizeof(NJS_TEXLIST32) == 8 && sizeof(NJS_TEXNAME32) == 12 && offsetof(NJS_TEXNAME32, texaddr) == 8, "NJS_TEXLIST32 / NJS_TEXNAME32");
PIN(sizeof(ROM_WORK32) == 1004 && offsetof(ROM_WORK32, dmp) == 0x40 && offsetof(ROM_WORK32, cut_n) == 0x80
    && offsetof(ROM_WORK32, flg) == 0x100 && offsetof(ROM_WORK32, mdl) == 0x1A0 && offsetof(ROM_WORK32, fog) == 0x1B8
    && offsetof(ROM_WORK32, amb_r) == 0x3BC, "ROM_WORK32: the room file's header (room.c bhSetRoom)");
#ifdef PC_ILP32
/* ... which the 32-bit build's native structs are */
PIN(sizeof(NJS_CNK_MODEL) == sizeof(NJS_CNK_MODEL32) && offsetof(NJS_CNK_MODEL, plist) == offsetof(NJS_CNK_MODEL32, plist), "NJS_CNK_MODEL");
PIN(sizeof(NJS_CNK_OBJECT) == sizeof(NJS_CNK_OBJECT32) && offsetof(NJS_CNK_OBJECT, model) == offsetof(NJS_CNK_OBJECT32, model)
    && offsetof(NJS_CNK_OBJECT, child) == offsetof(NJS_CNK_OBJECT32, child) && offsetof(NJS_CNK_OBJECT, sibling) == offsetof(NJS_CNK_OBJECT32, sibling), "NJS_CNK_OBJECT");
PIN(sizeof(NJS_MODEL) == sizeof(NJS_MODEL32) && offsetof(NJS_MODEL, meshsets) == offsetof(NJS_MODEL32, meshsets)
    && offsetof(NJS_MODEL, mats) == offsetof(NJS_MODEL32, mats), "NJS_MODEL (bhBscBinRealize)");
PIN(sizeof(NJS_MESHSET) == sizeof(NJS_MESHSET32) && offsetof(NJS_MESHSET, meshes) == offsetof(NJS_MESHSET32, meshes)
    && offsetof(NJS_MESHSET, vertuv) == offsetof(NJS_MESHSET32, vertuv), "NJS_MESHSET");
PIN(sizeof(NJS_MOTION) == sizeof(NJS_MOTION32) && offsetof(NJS_MOTION, mdata) == 0, "NJS_MOTION (bhMnbBinRealize)");
PIN(sizeof(NJS_MDATA2_MOD) == sizeof(NJS_MDATA2_MOD32), "NJS_MDATA2_MOD: a motion's key pointers");
PIN(sizeof(NJS_TEXLIST) == sizeof(NJS_TEXLIST32) && sizeof(NJS_TEXNAME) == sizeof(NJS_TEXNAME32)
    && offsetof(NJS_TEXNAME, texaddr) == offsetof(NJS_TEXNAME32, texaddr), "NJS_TEXLIST / NJS_TEXNAME");
PIN(sizeof(ROM_WORK) == sizeof(ROM_WORK32) && offsetof(ROM_WORK, dmp00) == offsetof(ROM_WORK32, dmp)
    && offsetof(ROM_WORK, cut_n) == offsetof(ROM_WORK32, cut_n) && offsetof(ROM_WORK, mdl) == offsetof(ROM_WORK32, mdl)
    && offsetof(ROM_WORK, fog) == offsetof(ROM_WORK32, fog), "ROM_WORK (bhSetRoom copies 1004 bytes, relocates the words below dmp00)");
PIN(sizeof(CUT_WORK) == CUT_WORK32_SIZE && offsetof(CUT_WORK, cuttp) == CUT_WORK32_CUTTP, "CUT_WORK (room.c relocates cuttp in place)");
#endif

/* read in place on every build */
PIN(sizeof(EVT_WORK) == 12, "EVT_WORK (event.c indexes the event table as words)");
PIN(sizeof(LGT_WORK) == LGT_WORK32_SIZE && sizeof(CAM_KEYF_WORK) == 0x80 && sizeof(EVC_WORK) == 0x808, "the room's lights and event cameras");
PIN(sizeof(ADMIN) == 0x18 && offsetof(TIM2_PICTUREHEADER_EX, admin) == 0xB0 && offsetof(TIM2_PICTUREHEADER_EX, TpFlag) == 0xC8,
    "a texture's TIM2 header (ps2_NaTextureFunction.c: the heap's list in it)");

/* saves (SAVEFILE is the card's and the native file's data, CONFIGFILE the system file) */
PIN(sizeof(SAVEFILE) == 0x838 && sizeof(CONFIGFILE) == 0x34, "SAVEFILE / CONFIGFILE");
PIN(offsetof(SYS_WORK, save_end) - offsetof(SYS_WORK, version) == 0x834, "SYS_WORK's save region");
#ifdef PC_ILP32
/* the sizes the original wrote as literals, which system.c and objitm.c take from sizeof now */
PIN(sizeof(SYS_WORK) - offsetof(SYS_WORK, tk_flg) == 175260, "system.c clears SYS_WORK from tk_flg (175260 on the PS2)");
PIN(sizeof(O_WRK) * 32 == 39936, "objitm.c bhInitObjItm clears the object and item works (39936 on the PS2)");
#endif
#ifdef PC_ILP32
/* the words an effect slot's signature reads as lkono and lkwkp when the slot holds an OR_WORK (view_glue.c fx_link) */
#include "../../decomp/include/ps2/veronica/prog/effsub3.h"
#define FREE4(T, f) (offsetof(OR_WORK, free4) + offsetof(T, f))
PIN(offsetof(O_WRK, lkwkp) == offsetof(O_WRK, lkono) + 4 && offsetof(OR_WORK, func) == offsetof(O_WRK, func)
    && offsetof(O_WRK, lkono) == FREE4(R07_WORK, VtxBufS) + 14 * sizeof(NJS_POINT3)
    && offsetof(O_WRK, lkono) == FREE4(R08_WORK, VtxBuf) + 0x88
    && offsetof(O_WRK, lkono) == FREE4(R09_WORK, RapTex) + 3 * sizeof(rap_tex_typ) + offsetof(rap_tex_typ, dsp_wrk) + 0x2C
    && offsetof(O_WRK, lkono) == FREE4(R49_WORK, free) + 0x250
    && offsetof(OR_WORK, free4) + sizeof(R0A_WORK) <= offsetof(O_WRK, lkono) && offsetof(OR_WORK, free4) + sizeof(R0B_WORK) <= offsetof(O_WRK, lkono)
    && offsetof(OR_WORK, free4) + sizeof(R0_WK) <= offsetof(O_WRK, lkono), "an OR_WORK's words at lkono, lkwkp");
#undef FREE4
#endif
