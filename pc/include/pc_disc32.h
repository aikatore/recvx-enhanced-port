/* The disc's 32-bit layouts of the game's formats with pointer fields (docs/ARCHITECTURE.md "64-bit: pointers in the
   game's data"): Ninja models, motions and texture lists (MLB/MNB: binfunc.c; .cvxm and the imports write MLBs too),
   the room file's header (ROM_WORK) and its camera cuts and lights. The 32-bit build relocates them in place; a 64-bit
   build converts them into the native structs on load (pc/glue/disc64.c). Glue that reads a room or model file as it
   is on the disc uses these on every build. A pointer field is a uint32_t offset (-1: none). Fixed-width, the same on
   every build (pc/glue/layout32.c pins them). */
#pragma once
#include <stdint.h>

typedef struct { uint32_t evalflags, model; float pos[3]; int32_t ang[3]; float scl[3]; uint32_t child, sibling; } NJS_CNK_OBJECT32;
typedef struct { uint32_t vlist, plist; float center[3], r; } NJS_CNK_MODEL32;   /* r < 0: not relocated yet */
typedef struct { uint32_t points, normals; int32_t nbPoint; uint32_t meshsets, mats; uint16_t nbMeshset, nbMat; float center[3], r; } NJS_MODEL32;
typedef struct { uint16_t type_matId, nbMesh; uint32_t meshes, attrs, normals, vertcolor, vertuv; } NJS_MESHSET32;
typedef struct { uint32_t textures, nbTexture; } NJS_TEXLIST32;
typedef struct { uint32_t filename, attr, texaddr; } NJS_TEXNAME32;
typedef struct { uint32_t mdata, nbFrame; uint16_t type, inp_fn; } NJS_MOTION32;
typedef struct { uint32_t p[2]; } NJS_MDATA2_MOD32;

/* the room file's header (RDT_WORK hed00: bhSetRoom copies 1004 bytes; the first 16 words are offsets) */
typedef struct {
    uint32_t cutp, lgtp, enep, objp, itmp, effp, walp, etcp, flrp, posp, rutp, ruttp, evtp, evcp, mesp, evlp;
    uint32_t dmp[16];
    int32_t cut_n, lgt_n, ene_n, obj_n, itm_n, eff_n, wal_n, etc_n, flr_n, pos_n, rut_n, evc_n, mes_n, evl_n;
    int32_t dmy[18];
    uint32_t flg, bak_col, fog_col;
    float fog_nr, fog_fr, w, h, d, grand[32];
    uint32_t mdl[6];   /* ML_WORK: cleared and set by bhSetRoom */
    float fog[128];
    char amb_rom, amb_chr, amb_obj, amb_itm;
    float amb_r[4], amb_g[4], amb_b[4];
} ROM_WORK32;
#define CUT_WORK32_SIZE 0x2A8   /* CUT_WORK: 4 bytes, the offset cuttp, then from cx on as the native struct */
#define CUT_WORK32_CUTTP 4
#define LGT_WORK32_SIZE 0xE0    /* LGT_WORK, read in place (its lkwkp, exp, light: 32 bits on every build) */
