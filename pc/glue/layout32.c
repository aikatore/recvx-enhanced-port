/* The game's byte formats as the 32-bit build lays them out (docs/BUILDING.md "64-bit configuration"): the disc's
 * models, motions, texture lists and room files are read and relocated in place (binfunc.c, room.c bhSetRoom), the
 * saves copy SYS_WORK's save region as it is. Only compile-time checks, no code or data. On a 64-bit build the ones
 * with pointer fields fail: each is a format that still needs its 32-bit slots (or a conversion on load) there;
 * co-op's BH_PWORK and FW_WORK runs are checked in coop_own.c. */
#include "../../decomp/include/ps2/veronica/prog/types.h"

#define PIN(c, what) _Static_assert(c, what)

/* Ninja chunk models, objects, motions and texture lists (MLB/MNB, .cvxm: binfunc.c bhMlbBinRealize & co.) */
PIN(sizeof(NJS_CNK_MODEL) == 0x18 && offsetof(NJS_CNK_MODEL, vlist) == 0 && offsetof(NJS_CNK_MODEL, plist) == 4, "NJS_CNK_MODEL");
PIN(sizeof(NJS_CNK_OBJECT) == 0x34 && offsetof(NJS_CNK_OBJECT, model) == 4 && offsetof(NJS_CNK_OBJECT, child) == 0x2C
    && offsetof(NJS_CNK_OBJECT, sibling) == 0x30, "NJS_CNK_OBJECT: the MLB's object stride (placer_glue.c, dc.c read it so)");
PIN(sizeof(NJS_MODEL) == 0x28 && offsetof(NJS_MODEL, meshsets) == 12 && offsetof(NJS_MODEL, mats) == 16, "NJS_MODEL (bhBscBinRealize)");
PIN(sizeof(NJS_MESHSET) == 0x18 && offsetof(NJS_MESHSET, meshes) == 4 && offsetof(NJS_MESHSET, vertuv) == 0x14, "NJS_MESHSET");
PIN(sizeof(NJS_MOTION) == 12 && offsetof(NJS_MOTION, mdata) == 0, "NJS_MOTION (bhMnbBinRealize)");
PIN(sizeof(NJS_MDATA2_MOD) == 8, "NJS_MDATA2_MOD: a motion's key pointers");
PIN(sizeof(NJS_TEXLIST) == 8 && sizeof(NJS_TEXNAME) == 12 && offsetof(NJS_TEXNAME, texaddr) == 8, "NJS_TEXLIST / NJS_TEXNAME");

/* the room file's header (room.c bhSetRoom: 1004 bytes copied, every word below dmp00 relocated) */
PIN(sizeof(ROM_WORK) == 1004 && offsetof(ROM_WORK, dmp00) == 0x40 && offsetof(ROM_WORK, mdl) == 0x1A0, "ROM_WORK");
PIN(sizeof(CUT_WORK) == 0x2A8 && offsetof(CUT_WORK, cuttp) == 4, "CUT_WORK (room.c relocates cuttp in place)");
PIN(sizeof(EVT_WORK) == 12, "EVT_WORK (event.c indexes the event table as words)");

/* saves (SAVEFILE is the card's and the native file's data, CONFIGFILE the system file) */
PIN(sizeof(SAVEFILE) == 0x838 && sizeof(CONFIGFILE) == 0x34, "SAVEFILE / CONFIGFILE");
PIN(offsetof(SYS_WORK, save_end) - offsetof(SYS_WORK, version) == 0x834, "SYS_WORK's save region");
#ifdef PC_ILP32
/* the sizes the original wrote as literals, which system.c and objitm.c take from sizeof now */
PIN(sizeof(SYS_WORK) - offsetof(SYS_WORK, tk_flg) == 175260, "system.c clears SYS_WORK from tk_flg (175260 on the PS2)");
PIN(sizeof(O_WRK) * 32 == 39936, "objitm.c bhInitObjItm clears the object and item works (39936 on the PS2)");
#endif
