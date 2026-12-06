/* HD texture census (hdcensus.c, docs/HD_PACK.md "Census"): the PCSX2 keys of the textures in the room files and the
   global files, computed from the files, so replacements can be loaded before the game draws them. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct HdcKey { uint64_t tex, clut; uint32_t bits; } HdcKey;
int hdc_key_cmp(const HdcKey* a, const HdcKey* b);

/* The key of the TIM2 picture at d + t (a TIM2_PICTUREHEADER_EX, as the texture lists hold it) as the game uploads and
   draws it (bhSetMemPvpTexture, Ps2CheckTextureAlpha, Set_GsTex, Clut_Load_Func) and hdpack.c make_key hashes it; orig
   (*w x *h texels, may be NULL): its texels as gs_decode_texture gives them. 0: not a picture the game keys this way (one of
   the shared palette banks, another format, damaged) */
int hdc_tim2_key(const uint8_t* d, size_t n, size_t t, HdcKey* k, uint32_t* orig, uint32_t* w, uint32_t* h);
/* each picture of the expanded room file's texture table (hed04: the room model, enemies, objects, items, effects):
   fn(ud, entry, the entry's offset in the file, the picture's offset); 0 if the table is damaged */
int hdc_room_walk(const uint8_t* d, size_t n, void (*fn)(void* ud, int ent, uint32_t ofs, size_t t), void* ud);

/* The census in the game: a thread computes it once for the room files of the active set (teleport.c) and the global
   files, or reads <save>/hd_census.bin when that is for the same files; the results are read-only once published.
   hdcensus_start: (any thread) a pack is there, the census is wanted. Render thread: */
void hdcensus_start(void);
/* room (stage << 8 | room): its keys, the room model's first (*nhold of them), then the enemies', objects', items' and
   effects' (texture table order); NULL while there is no census or no such room */
const HdcKey* hdcensus_room(int room, int* n, int* nhold);
const HdcKey* hdcensus_global(int* n);          /* the textures any room may draw: SYSTEM.AFS (player, weapons), SYSEFF.ALD */
const HdcKey* hdcensus_spawned(int* n);         /* the keys of what was brought in (hdcensus_spawn, _afs), one by one; NULL: none left */
/* the original texels of census pictures with the keys want[0..n): a worker reads their files and calls done(key, texels
   (malloc'd, the callee's), w, h) on its thread for each it finds; 0 if there is no census */
int hdcensus_originals(const HdcKey* want, int n, void (*done)(const HdcKey* k, uint32_t* px, uint32_t w, uint32_t h));

/* game thread */
void hdcensus_frame(void);                      /* (libgraph.c) the census once wanted, again when BioRand's pack or choice changes */
void hdcensus_spawn(int file, uint32_t ofs);    /* spawn_glue.c: an enemy's textures from RM_<file>'s texture table entry at ofs */
void hdcensus_afs(const char* afs, int entry);  /* adx.c: the game opens entry of AFS archive afs (SYSTEM.AFS: a player model, weapon) */
