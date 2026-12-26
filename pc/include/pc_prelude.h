/*
 * Force-included (-include) into every decomp translation unit of the PC build.
 *
 * The decomp targets MWCC/ee-gcc for the PS2 EE, where:
 *   - long is 64 bits (GS/GIF packet code relies on it; see override_katana.h)
 *   - 128-bit integer types exist
 * Host system headers are pulled in first, then 'long' is widened so the
 * decomp sees the same data model it was written for.
 */
#pragma once
#ifndef TARGET_PC
#define TARGET_PC 1
#endif

#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <limits.h>
#include <ctype.h>
#include <errno.h>
#include <assert.h>
#ifdef __ANDROID__   /* (bionic's time.h, which glue code includes later, uses long: before the macro below) */
#include <time.h>
#endif
#include "pc_math.h"   /* non-x86: the libm's float functions with the reference build's results */

/* CRI xpt: pre-empt the EE-only mode(TI) typedefs. */
#define _TYPEDEF_Uint64
#define _TYPEDEF_Sint64
#define _TYPEDEF_Uint128
#define _TYPEDEF_Sint128
typedef uint64_t Uint64;
typedef int64_t  Sint64;
typedef struct { uint32_t w[4]; } __attribute__((aligned(16))) Uint128;
typedef Uint128 Sint128;

/* EE 128-bit ints only appear in movie/DMA structs.
   ponytail: keyword macro, revisit if a 64-bit target needs real __int128 */
#define __int128 Uint128

/* the 16 KB scratchpad's host address (pc/src/ps2/memory.c): its EE address 0x70000000, or a free one when
   another program holds that; WORKBASE and SPR_ADDR read it (a host address: pointer-wide; below 2 GB on every build) */
extern uintptr_t ps2_spr_base;

/* 64-bit preparation (docs/ARCHITECTURE.md "64-bit: pointers in the game's data"): forms that compile to the same
   code on i686 and keep a pointer whole on a 64-bit build. PC_ILP32: pointers are 32-bit (i686 Linux and Windows). */
#if UINTPTR_MAX == 0xFFFFFFFFu
#define PC_ILP32 1
#endif
/* PC_SLOT(T, base, off): the pointer of type T that an untyped work area keeps at byte offset off (an enemy's
   exp0..exp3 work, ...), as an lvalue. i686: the 4-byte slot itself, as on the PS2. 64-bit: the slot's
   pointer-wide cell in a side table keyed by the slot's address (pc/src/ps2/memory.c pc_slot_cell); the area's
   other bytes keep their 32-bit layout, so its ints and floats and the co-op wire image of it stay where they are.
   Every access to such a slot goes through PC_SLOT (a NULL test too), and whatever allocates or clears such an area
   clears its cells (pc_slot_clear). */
#ifdef PC_ILP32
#define PC_SLOT(T, base, off) (*(T*)((char*)(base) + (off)))
#define pc_slot_clear(p, n) ((void)0)
#define pc_slot_tidy() ((void)0)
#else
void** pc_slot_cell(const void* slot);
void   pc_slot_clear(const void* p, size_t n);
void   pc_slot_compact(void);   /* at a room change (disc64.c): the cleared cells' places free again */
void   pc_slot_tidy(void);      /* at a game frame's start (main.c): compacts once a quarter is tombstones or new cells */
#define PC_SLOT(T, base, off) (*(T*)pc_slot_cell((const char*)(base) + (off)))
#endif
/* PC_PTR_ID(p): a pointer as a 32-bit identity (the frame stream's mesh and strip tags, which pair a mesh with itself
   between frames: view_glue.c). i686: the pointer; 64-bit: its halves folded, the low 4 bits (alignment, the
   effect tag's bit 0) as they are. */
#ifdef PC_ILP32
#define PC_PTR_ID(p) ((uint32_t)(uintptr_t)(p))
#else
#define PC_PTR_ID(p) ((uint32_t)(uintptr_t)(p) ^ ((uint32_t)((uint64_t)(uintptr_t)(p) >> 32) & ~15u))
#endif
/* PS2_DMA_ADDR(p): a host pointer as a DMA address (MADR/TADR, a DMA tag's ADDR: 32 bits) for the emulated
   DMA/VIF/GIF path (RECVX_NATIVE3D=0 and what still goes through it); ps2_dma_ptr is the way back. i686: the
   pointer itself (all game memory lies in the window 0x30000000..0x40000000). 64-bit: a 32-bit handle into the
   regions memory.c registers (ps2_dma_addr). EE addresses as constants (the scratchpad 0x70000000, the SPR bit
   0x80000000, 0xF0000000) are DMA addresses already: they go as they are. */
void* ps2_dma_ptr(uint32_t addr);
#ifdef PC_ILP32
#define PS2_DMA_ADDR(p) ((uint32_t)(uintptr_t)(p))
#else
uint32_t ps2_dma_addr(const void* p);
#define PS2_DMA_ADDR(p) ps2_dma_addr(p)
#endif
/* the GIF (pc/src/gs/gs.c): what the DMA delivers to channel 2, for chains the game sends without the DMA */
void ps2_gif_transfer(int path, const uint32_t* data, uint32_t qwc);
void pc_send_end(const void* tags);   /* a chain of one END tag (ps2_loadtim2.c) */
void pc_send_regs(const void* tags);  /* ... on the native path: its register writes, no DMA, no GIF */
void pc_gif_regs(const void* gif, unsigned int qwc);

#ifdef __APPLE__   /* the EE's section names (.vutext, .vudata) stand on declarations only; Mach-O refuses such names */
#define section(name) unused
#endif

/* the game's own exit(0)s (a full texture heap, a bad texture list) are errors, and on the game thread: a message with the
   place, and an exit that does not take the graphics driver from the main thread (host.c host_exit) */
void pc_game_exit(const char* file, int line);
#define exit(code) pc_game_exit(__FILE__, __LINE__)

/* decomp function names that collide with libc symbols */
#define index recvx_index
#if defined(_WIN32) || !defined(__GLIBC__)
/* The game assumes RAND_MAX 0x7fffffff (macros.h: njRandom() = -rand() / 2^31); UCRT's is
   0x7fff. Use glibc's generator instead: same range and the same sequence as the Linux build
   (also for the other C libraries: Android's, Apple's have generators of their own). */
int recvx_rand(void);
void recvx_srand(unsigned seed);
#define rand recvx_rand
#define srand recvx_srand
#endif

/* MWCC cast-as-lvalue idioms (see macros.h) */
static inline void* ps2_postinc(void** pp, size_t n) { void* p = *pp; *pp = (char*)p + n; return p; }
#define PS2_POSTINC(T, X) (*(T*)ps2_postinc((void**)&(X), sizeof(T)))
#define PS2_PTRADD(X, n) ((X) = (void*)((char*)(X) + (n)))

/* hor+ widescreen: horizontal extent of the view relative to 4:3 (1.0 = original) */
float pc_hor_scale(void);
float pc_clip_guard(void);
int   pc_is_room_object(const void* obj);   /* part of the current room's model */
int   pc_margin_part(const void* obj);      /* hor+, fixed camera: a room part its cut hides is drawn (view_glue.c) */
int   pc_margin_children(const void* obj);   /* before a node's children: a part left out takes what it holds along */
void  pc_margin_children_end(int n);       /* after them: pc_margin_children's result */
int   pc_model_clip(const void* center, float r);   /* third person, hor+: model sphere test (view_glue.c) */
/* rendering rework: chunk-model strips drawn natively (pc/glue/native_glue.c) */
int   pc_native_3d(void);
struct VU1_STRIP_BUF;
struct VU1_PRIM_BUF;
unsigned int pc_native_prim3d(unsigned int prim, const struct VU1_PRIM_BUF* in, int n, int deferred, float* zavg);
unsigned int pc_native_prim(unsigned int prim, const unsigned int* dp, int n, int clip_3d_on, int deferred, float* last_sz);
unsigned int pc_native_prim_raw(unsigned int prim, const unsigned int* dp, int n, int clip_3d_on, int deferred, float* last_sz);
void  Ps2AddPrim3DExNative(unsigned long long prim, void* dp, unsigned int num, int mode);   /* 0 Ex, 1 Ex1P, 2 ExI */
void  native_emit(uint32_t h);   /* a deferred record (pc_native_prim*) into the frame stream here (gs/native.h) */
unsigned int pc_native_prim_gs(unsigned int prim, const unsigned int* q, int n);   /* Ps2AddPrim3D's vertices as a record (native_glue.c) */
void  native_tag_last(uint32_t h, uint64_t tag);
void  gs_write_reg(int reg, uint64_t value);   /* a GS register write into the frame stream (gs/gs.h) */
#define NATIVE_MARKER_REG 0x7F
#define STREAM_TAG_REG 0x7E   /* gs/native.h */
/* native textures (pc/glue/texture_glue.c) */
int   pc_native_tex(void);
unsigned int pc_tex_begin(const void* tim2, const void* phead, unsigned int image_adr, unsigned int clut_adr, int* is_new);
void  pc_tex_end(unsigned int id, unsigned int image_adr, unsigned int clut_adr, int is_new);
int   pc_native_rtex(void);   /* StoreRenderTex on the GPU (RECVX_NATIVE_RTEX, default on) */
void  pc_rtex_capture(void* tim2, void* image, unsigned int w, unsigned int h);
extern int pc_rtex_wide;      /* set before StoreRenderTex: capture the hor+ widened view (the full-screen render texture) */
int   pc_rtex_bind(const void* image, unsigned int image_adr, unsigned int clut_adr);
void  pc_native_strip(const unsigned short* idx_uv, int n, const struct VU1_STRIP_BUF* vbuf, unsigned int prim,
                      int color_mode, int single, float uv_scale);   /* enhanced mode: clip volume enlarged into the GS guard band */
/* an imported model's strips drawn from the front only (native_glue.c): njCnkCsUvh sets pc_front_only for its chunk */
extern int pc_front_only;
int   pc_front_side(const void* cnk, const float* m);
void  pc_front_cull(struct VU1_PRIM_BUF* p, int n);
int   pc_screen_filter_mode(void);
int   pc_skip_door_demo(void);       /* "Skip door animations" Instant: the load screen, no demo */
int   pc_door_skip_pressed(int start);   /* Skippable: a press since the demo began (start: it begins now) */
int   pc_intro_pressed(int start);       /* boot logos, intro movie, ending and credits: a press since the screen began (start: it begins now) */
int   pc_movie_vblanks_left(int frames); /* the playing movie of that many pictures: vblanks until it would end by itself */
int   pc_movie_frame(void);          /* the playing movie's frame on screen (29.97 a second), -1 none (or RECVX_SKIP_MOVIES) */
int   pc_fast_loading(void);         /* "Fast loading": room sound packs and texture lists at once */
/* mods folder (pc/src/audio/adx.c, docs/modding/README.md "The mods folder"): size of <mods>/name or -1; ADXF handle or NULL */
int   pc_mod_file_size(const char* name);
void* pc_mod_open(const char* name);
/* languages (pc/glue/lang_glue.c, docs/LANGUAGES.md): the language font's width of a glyph (< 0: the game's own);
   bhSetRoom's message table in the language */
float pc_font_width(unsigned short code);
int   pc_mes_tim(int tim);      /* bhControlMessage: a message page's wait, a European subtitle's over a movie in our frames */
float pc_font_space(void);      /* a space's (0xFF01) advance at scale 1 */
int   pc_font_glyph(int code, void** texlist, float* dx);   /* bhDispFont: the cell to draw (-1 none); *texlist another font's; *dx its shift */
const unsigned short* pc_lang_mes(int which, const unsigned short* us);   /* the executable's short texts (lang.h LM_*) */
float pc_lang_mes_x(int which, float us);   /* ... their x where the language's executable puts them elsewhere (lang.h) */
int   pc_lang_file_page(float x, float y, int file, int page);   /* a file page as the language's picture (1 drawn) */
int   pc_lang_page_end(int us);   /* PlayPageCheck: the playing manual's hidden pages in the language's layout */
unsigned int* pc_lang_room_mes(unsigned int* mesp);
unsigned int* pc_lang_sys_mes(unsigned int* sp);   /* the system messages read (SYSMES.ALD): whole, the US ones where not */
int   lang_picture(int adv);    /* the language of the ADV.AFS picture read last (0: English) */
int   lang_eu_picture(int adv); /* ... is a European one (its title layout) */
int   pc_model_cull(void);      /* actors/objects off-screen are skipped (bhCheckClipModel/Point) */
int   pc_frame_blend(void);     /* PS2_swap blends the new frame 75% over the previous one (motion trail) */
unsigned int pc_noclip(void);   /* F2 cheat: player flags whose enemy/wall push bhControlPlayer skips */
/* plp's frame and blend count as its bhSetMotion in bhControlPlayer takes them (it then advances and
   decrements them), -1 none this tick, and the motion and set they belong to: the gender-matched copy and
   the co-op partner play these (actor_glue.c) */
extern int pc_plp_frm, pc_plp_hokan;
extern unsigned int pc_plp_mtn;
extern void* pc_plp_set;
int   pc_inf_ammo(void);      /* F2 cheat (pc/glue/cheat_glue.c): bhCheckBullet/bhCountBullet as for an unlimited weapon */
int   pc_auto_stairs(void);   /* option (pc/glue/stairs_glue.c): bhControlPlayer without an action press: 1 = examine as for one (walked into stairs) */
/* third-person option "Precise hits" (pc/glue/tps_glue.c): weapon.c bhCheckGunAtari tests the player's hitscan shot (on: 1)
   against the enemies' bodies (shot c1 -> c2: the joint hit or -1, hp the point), each gun hit tells the enemy's damage
   (d0 before it) whether it was precise; en01.c bhEne01_CheckExpHead: 1 = the zombie's hit was precise */
struct BH_PWORK;
int   pc_precise_hits(void);
int   pc_precise_hit(struct BH_PWORK* pp, int wpn, const float* c1, const float* c2, float* hp);
void  pc_precise_dam(struct BH_PWORK* pp, int jnt, int d0, int precise, int wpn);
int   pc_precise_head(struct BH_PWORK* pp);
/* third person (pc/glue/tps_glue.c): "Headshots & Piercing": bhCheckGunAtari: 1 = the player's shot with weapon wpn goes
   through the enemies as the magnum's; en01.c bhEne01_DmgCheck: 1 = the zombie's killing head hit bursts its head.
   A precise hit's blood (zonzon.c bhEne_SetBlood, en01.c bhEne01_SetBlood): the joint it hit and, in ofs, the hit point
   in that joint's frame; -1 = the game's place */
int   pc_pierce(int wpn);
int   pc_head_burst(struct BH_PWORK* pp);
int   pc_blood_at_hit(struct BH_PWORK* pp, float* ofs);
int   pc_hit_react_fx(int on);   /* effect.c bhControlEffect, bhDrawEffect: "Locational Hit Reactions", the linked effects follow the flinch;
                                  0 returns 1 when turns were on (weapon.c's hit tests take them off and put them back) */
/* F2 cheat "Unlock all" (pc/glue/cheat_glue.c): bhPlItemCheck passes for a key at its lock; bhControlPlayer's examine
   press in a key's use spot (1: taken) and bhControlEvent around scd1 (0 before, 1 after) use the key there;
   bhUseItemCheck / bhCmpB found the key used tested; bhInitEvent: a room's entry script is about to run */
int   pc_unlock_held(int item);
int   pc_unlock_examine(void);
void  pc_unlock_scd1(int after);
void  pc_unlock_item_tested(void);
void  pc_unlock_room(void);
void  cheat_game_exit(void);   /* system.c bhExitGame: the game ends (continue, title, load); cheat state of that game goes */
float pc_fog_scale(void);              /* option: njCalcFogPower's fog density x this (ps2_NaFog.c), 1 = original */
int   pc_movie_zoom(void);               /* option: movies zoomed until their letterbox bars leave the screen */
int   pc_skip_intro(void);               /* option: boot straight to the title menu */
int   pc_skip_intro_press_start(void);   /* ... and past "press start", once */     /* option: room transitions without the door/stairs animation */   /* camera filter/vignette: 0 original, 1 stretched, 2 off */
/* full-screen 2D overlays (cinematic bars, fades, screen effects) in hor+ widescreen:
   begin returns 0 if the overlay is switched off; inside, 2D polygon x is stretched if set */
enum { PC_OVL_CINEMA, PC_OVL_FADE, PC_OVL_EFFECT };
int   pc_overlay_begin(int kind);
void  pc_overlay_end(void);
void  pc_screen_fade(unsigned int argb);   /* screen.c bhDrawScreenFade: its colour (view_glue.c pc_frame_covered) */
float pc_overlay_x(float x);
int   pc_overlay_wide(void);   /* inside a stretched overlay */
/* hor+ widescreen: while on, 2D (Ps2AddPrim with clip_3d_on 0) is clipped to the 4:3 screen,
   except stretched overlays and full-width fills (native_glue.c) */
void  pc_menu_clip(int on);
/* main.c njUserMain, after every task: our 2D over theirs (touch_glue.c: the on-screen pad) */
void  pc_frame_2d(void);
/* "Smooth menus" on and a menu task up (view_glue.c): ps2_NaSystem.c Ps2SwapDBuff hands the finished
   frame over before its wait for the second VBLANK */
int   pc_menu_smooth(void);
/* enhanced frame interpolation: GS output between begin and end belongs to this mesh */
void  pc_mesh_begin(const void* model);
void  pc_mesh_end(void);
void  pc_mesh_strip(const void* strip);   /* within a mesh: the following output is this strip */
void  pc_margin_next(int mode);   /* the next mesh is drawn only outside the 4:3 screen (native 3D, hor+); mode: view_glue.c pc_margin_mesh */
int   pc_margin_reaches_43(const struct VU1_STRIP_BUF* v, int n);   /* such a mesh would cover the view (native_glue.c): left out */
void  pc_effect_tag(const void* op);      /* effect.c: the following output is this effect (O_WRK*, NULL: none) */
void  pc_effect_part(unsigned int n);     /* ... part n of it (a list it draws: particle stages, trail slots) */
uint64_t pc_effect_poly(void); /* ps2_dummy.c Ps2AddOT: STREAM_TAG_REG value for an effect polygon (0: none) */
/* online co-op (pc/glue/coop_glue.c, docs/COOP.md): the hooks are only called while coop_on */
extern int coop_on;
void  coop_control_remote(void);
void  coop_draw_remote(void);
void  coop_textures_released(void);
void  coop_player_unload(void);                /* system.c bhSysCallMonitor: the player's textures go, another character loads (story switch, Battle Game rooms) */
struct BH_PWORK;
int   coop_enemy_begin(struct BH_PWORK* ep);   /* 1 = step done (client puppet) */
int   coop_enemies_run(void);                  /* eneset.c bhControlEnemy: the host's enemies run although our examine paused them */
void  coop_enemy_end(struct BH_PWORK* ep);
int   coop_partner_step(void);                 /* 1 while an enemy's step runs against the partner's stand-in (plp) */
void  coop_scd1(void);                         /* event.c bhControlEvent: runs the room's per-frame script */
void  coop_fx_player(void);                    /* game.c, before bhControlPlayer: our step's effects to the partner */
int   coop_fx_step(int i, int after);          /* effect.c bhControlEffect, around effect i's step (1 before: call after) */
void  coop_item_granted(int item);            /* sub1.c GetItem: an event gave us this item without asking */
void  coop_item_taken(int bit, int etc);      /* event.c bhItmCk: we took the item of trigger etc, its it_flg bit */
void  coop_item_late(int bit);                /* event.c bhItmCk: we took an item whose it_flg bit was set already (the partner was first) */
int   coop_examine(int etc);                  /* hitchk.c bhCheckExmAtari: we examine trigger etc; 1: the partner is using it (not now) */
int   coop_replayed_event(void);              /* event.c bhEvtComSet: the running event is one of the partner's, replayed (no terminal) */
int   pc_entry_no(int no);                    /* room.c, event.c: an entry number as an index into the room's posp[], inside the room's data (coop_glue.c) */
void  coop_scd0(int after);                   /* event.c bhInitEvent: before (0) and after (1) the room's entry script (a solved flag kept) */
void  coop_retry_point(void);                 /* room.c bhPushGameData: our continue point moved (the host keeps the guest's items with it) */
int   pc_no_ink_ribbon(void);                 /* typewriters save without an ink ribbon (setting; in co-op the host's rule) */
int   pc_cheat_save(void);                    /* the open save screen is the F2 cheat's (pc/glue/cheat_glue.c): saving uses no ink ribbon */
int   pc_cheat_load(void);                    /* bup_00.c TypewriterInit/Main: the F2 Load Game's load screen is open in the game */
int   pc_cheat_load_exit(void);               /* bup_00.c TypewriterMain: its screen closed; 1 when it took the exit (loaded or back) */
int   pc_detector_skipped(void);              /* co-op rule "Metal detector: Skipped" (pc/glue/detector_glue.c): event.c bhPlItemCheck in 0/9 finds no metal */
void  pc_dev_event_start(int level, unsigned int id);   /* --dev cutscene log (pc/glue/devcine_glue.c): event.c Event_init, task level runs event id */
void  pc_dev_event_op(int movie);             /* ... event.c bhCamSet, bhCineSet (0), bhMovieStart (1): the running task's event shows a scene */
/* a scene's cast shot (pc/glue/biorand_glue.c): its weapon's arms bank when the room sets no weapon (BioRand's RM_0030) */
void  pc_cast_shot_event(int level, const unsigned char* p);   /* event.c Event_init: task level runs the event at p */
int   pc_cast_shot_se(int w);                 /* event.c bhWeaponSeCall 1: the SE of the cast's shot with weapon w */
int   pc_biorand_arms_skip(int w);            /* event.c bhArmsItemChange: 1 = with BioRand, weapon w is not in the bag: not put in the hand */
/* "Randomize Voice Lines" (pc/glue/cast_glue.c, docs/ACTORS.md "Voice lines") */
int   pc_voice_on(int vid, int kind, int rec, const unsigned char* next, int* ptid);   /* event.c bhVoiceOn: the file to play (*ptid its partition), -1 none (an enemy's sounds instead); next: the script after it */
void  pc_voice_lip(struct BH_PWORK* pp, int rec);   /* event.c bhLipSet, after bhSetLip: the inserted line's lips */
int   pc_voice_playing(int flag);             /* sdfunc.c CheckPlayEndAdx(1): AdxPlayFlag[1] as the script sees it (the line's own length) */
void  pc_voice_stop(void);                    /* sdfunc.c StopVoice */
void  pc_extras_scd1(void);                   /* "Extra Item Boxes and Herbs" (pc/glue/extras_glue.c): event.c bhControlEvent before scd1 */
void  pc_detector_scd1(void);                 /* ... event.c bhControlEvent before scd1: the empty security boxes rest */
void  pc_quick_start(void);                   /* co-op rule "Quick start" (pc/glue/coop_glue.c): system.c bhSysCallMonitor after a new game's AllItemInit */
int   pc_manual_in_bag(void);                 /* ... fileview.c FileExit01: our playing manual still in our bag (not read, whatever the shared flag says) */
int   pc_biorand_save_differs(const void* save);   /* BioRand (pc/glue/biorand_glue.c): ps2_LoadScreen.c, a save made with another pack asks (2: only says so, no YES) */
int   pc_biorand_save_accept(void* save);          /* ... loaded anyway; 0: a native run is generated first: */
int   pc_biorand_mend(void);                       /* ... its dialog once per frame: 0 none, 1 it runs, 2 load now, 3 back to the list */
int   pc_biorand_load_text(void);                  /* ... the question's lines; 1: with YES / NO */
int   pc_biorand_box_any(void);                /* ... sub1.c ItemBoxChange: in a BioRand game Claire may box the Security Card/File and Crystal, and take key items out in 9/26 */
void  pc_itemmdl_fade(void* op);               /* ... objitm.c bhSetAlphaFadeObject: a swapped item spot gets its own model back first (itemmdl_glue.c) */
int   pc_pickup_rounds(int item);              /* ... sub1.c GetItem: a native BioRand run's Gold Lugers rounds, 0 otherwise (biorand_glue.c) */
void  pc_script_item_rounds(int n);              /* ... event.c bhSv, sb_id: a native run's script-given item, how many (0: the game's); nothing in any other game */
int   pc_script_item_amount(void);               /* ... sub1.c GetItem: 1 = an event's item keeps that amount (a native run) */
unsigned int pc_script_swap_rounds(int item, int n);   /* ... event.c bhPlItemChangeM (3/10's skipped swap): the same for the item it puts in the bag; 0 in any other game */
int   pc_door_lock(int trig);                  /* ... hitchk.c bhCheckExmAtari: a native run's lock keeps door trigger trig shut (its message shown): 1 (doorlock_glue.c) */
int   pc_keep_item(int item);                  /* ... event.c bhPlItemLost: 1 = a native run's lock still needs the key: kept in the bag (doorlock_glue.c) */
int   pc_battle_unlocked(void);               /* host.c: setting "Battle Game unlocked" (event.c bhCk: every Battle Game character) */
int   pc_difficulty_select(void);             /* host.c: setting "Difficulty select" (adv.c CheckButton: NEW GAME opens the difficulty menu) */
void  coop_fx_particle(struct BH_PWORK* ewP, int lnk, const void* offP, const void* dirP, unsigned int col, unsigned int dst, int typ, int mk2);   /* effsub3.c bhSetEffParticle(Mk2) */
void  coop_fx_pool(struct BH_PWORK* ewP, const void* posP, int ay, const void* tabP, int bank);   /* effsub3.c bhSetBloodPoolLnk (protocol 57) */
/* (protocol 58) effect starters that take a node's matrix or a work, sent as the call (EV_FX FX_CALL; coop_proto.h FXN_*, the same
   numbers): effsub3.c rySetEffBlood(2) (a: its type and mode bits), effsub4.c bhEff_SetPtcl (a: tex_id) / SetPtcl2 / SetPtcl2V
   (a: wcnt), en19.c bhEne19_SetClawPlane (a: colour, b: time, v: src_x dst_x) and its camera shakes (a: the row) */
#define FXN_BLOOD 0
#define FXN_BLOOD2 1
#define FXN_PTCL 2
#define FXN_PTCL2 3
#define FXN_PTCL2V 4
#define FXN_CLAW 5
#define FXN_SHAKE 6
void  coop_fx_call(int fn, struct BH_PWORK* ewP, const void* mtxP, int a, int b, const void* v0, const void* v1);
/* "You appear as" (pc/glue/actor_glue.c): another model drawn in place of the player / of the
   played character's cutscene double; appear_on: in use without co-op (coop_control_remote runs) */
extern int actor_on, appear_on;
int   actor_put_player(void);                 /* 1 = drawn */
int   actor_put_enemy(struct BH_PWORK* ep);   /* 1 = drawn */
extern int cast_n;                            /* the cutscene cast (pc/glue/cast_glue.c): records drawn as other models in this room */
int   cast_draw(struct BH_PWORK* ep);         /* eneset.c bhDrawEnemy, a morphing record (Nosferatu's face, 6040): 1 = drawn as its model */
/* enemy variants (pc/glue/variant_glue.c, docs/ENEMIES.md "Enemy variants"): pc_variant_n variant enemies in
   this room (0: none of these is called) */
extern int pc_variant_n;
int   pc_variant_pre(struct BH_PWORK* ep, int slot);    /* eneset.c bhControlEnemy, before ep's step: how many steps (speed) */
void  pc_variant_post(struct BH_PWORK* ep, int slot);   /* after them (also for a co-op puppet) */
int   pc_variant_is(struct BH_PWORK* ep);               /* ep is (part of) an enemy variant (en17.c: Mutated Steve) */
int   pc_variant_draw(struct BH_PWORK* ep);             /* eneset.c bhDrawEnemy, in place of bhPutModel(ep): 1 = drawn */
int   pc_variant_sound(int enemy_no, int se, signed char* bank);   /* sdfunc.c RequestEnemySeBasic: the sound to request */
void  actor_hands_back(void);                 /* game.c, before bhControlPlayer: the source's own head and hands back */
/* "Break Free Pushes Enemies" (pc/glue/shove_glue.c): breaking free from a grab knocks the enemies around back and no
   enemy starts a grab on that player for a moment */
void  pc_shove_frame(void);                   /* eneset.c bhControlEnemy, before the enemies' steps */
void  pc_shove_release(void);                 /* the grab code of en01, en01b, en03, en04, en09, en26: the grabber lets go of plp alive */
/* PS2 budgets raised on the PC (docs/ENEMIES.md "Budgets on the PC"): the texture heap (the EE copies of the
   TIM2s the GS loads from; 10 MB on the PS2) and its entry table (256). Vanilla rooms use the same
   first entries and bytes as before; only what used to exit(0) now fits. */
#define PC_TEX_HEAP_SIZE (64 << 20)
#define PC_TEX_ENTRIES 1024
/* Enemy slots (ene[], 128 on the PS2; docs/ENEMIES.md "Budgets on the PC"): slots 0..254, so a slot
   still fits the byte-sized fields that keep one (ETTY_WORK.wrk_no, ATR_WORK.prm3, the co-op packets),
   255 being "none". bhSetEnemy takes the first free one, so vanilla rooms use the same slots. Enemy
   sound requests of an effect (zonzon1.c, 127 on the PS2) use index PC_ENE_SLOTS. */
#define PC_ENE_SLOTS 255
/* The room arena (freemem: persistent player data, then the room file and what it allocates;
   12.25 MB block on the PS2, ~11.7 MB of it arena) grows by this much (docs/modding/ROOM_FORMAT.md "Limits and budgets"). The
   buffers above it (njplus, vertex buffers) keep their sizes and move up; allocations from the
   bottom keep their offsets, so vanilla rooms are laid out as before and only the packed room
   file is read higher up. Costs address space only (bss, pages never touched stay free), but
   inside the PS2 address window: the whole image must end below 0x40000000 (ps2/memory.c). */
#define PC_ARENA_EXTRA (64 << 20)
/* The vertex work buffer above it (vwbmemp, njInit3D: 64-byte entries, one per vertex of the node
   being drawn): 5120 entries fit on the PS2 although njInit3D is told 8192; the PC adds the rest and
   takes 12288 (imported models of up to 12288 vertices: impmodel.h CVXM_VERTS; the game's own stay below 8192). */
#define PC_VERTEX_ENTRIES 12288
#define PC_VERTEX_EXTRA ((PC_VERTEX_ENTRIES - 5120) * 64)
/* Ordering table of translucent/sorted primitives per frame (ps2_dummy.c Ps2AddOT): 8192 entries
   and a 1.75 MB packet buffer on the PS2 (a native-path entry takes 128 bytes of it), unchecked. */
#define PC_OT_ENTRIES 32768
#define PC_PBUFF_SIZE (4608 << 10)
/* ROM_WORK.flg bit that rdxbuild sets in "budget": "pc" rooms (retail rooms use bits 0..1): the
   player (and every actor through bhCheckWallEx) stands on type-6 slope walls, its y read from
   the slope at its x/z (hitchk.c pc_slope_ground); the camera and the co-op partner follow that
   y. Retail rooms never have it: unchanged. docs/modding/ROOM_FORMAT.md "Floors and heights". */
#define PC_ROOM_SLOPES 0x100
struct BH_PWORK;
int   pc_slope_ground(struct BH_PWORK* pw, void* pos, float ah);   /* hitchk.c: 1 = on a slope, pos y + floor set */
void  host_fatal(const char* fmt, ...);
int   pc_prs_decode(const unsigned char* s, uint32_t n, unsigned char* d, uint32_t cap);   /* pc_parse.h: bounded Expand */
int   pc_room_from_disc(const char* name, unsigned char* memp, unsigned char* endp, int err);   /* actor_glue.c */
int   pc_room_checked(const char* name, unsigned char* memp, unsigned char* endp, int r);
int   pc_test_read_hold(void);   /* cheat_glue.c: test aid RECVX_TEST_READ_HOLD, 1 = the room file is still being read */
void  host_log(const char* fmt, ...);
/* the sound driver, called directly (pc/src/ps2/sif.c, pc/src/audio/snd_iop.c; on the PS2 over SIF): its memory
   by IOP address (an offset its protocol hands back and forth), a command buffer (server 0: commands, 1: state
   queries) */
int   iop_alloc(uint32_t size);
void  iop_write(uint32_t iop_addr, const void* src, uint32_t size);
void  iop_read(void* dst, uint32_t iop_addr, uint32_t size);
int   iop_rpc_dispatch(unsigned int server, unsigned int fno, void* send, int ssize, void* receive, int rsize);
void  pc_et_lp_clear(void);   /* room.c: sys->et_lp rows of model versions >= 16 */
/* F2 enemy spawner (pc/glue/spawn_glue.c): its textures go with the room's / with everything */
void  spawn_release(void);
void  spawn_textures_released(void);
void  spawn_room_setup(void);      /* room.c bhSetRoom: the spawned types' data go with the room */
extern int pc_enemy_added;         /* eneset.c: the room got enemies its file does not have (helper code per type) */
void  pc_enemy_mark_added(void);   /* eneset.c: sets it, the shared helper functions as they are then kept for the room's earlier children */
extern int pc_enemy_refused;       /* eneset.c: the enemy's code runs on a player another enemy holds (its changes are undone) */
void  enemy_room_finished(void);   /* room.c bhFinishRoom: enemy options (pc/glue/enemyopt_glue.c) */

/* title menu MULTIPLAYER entry and the co-op lobby screen (pc/glue/lobby_glue.c) */
void  pc_title_menu_init(void);                  /* Adv_BioCvTitle mode 0: the MULTIPLAYER row (--dev: and BIORAND) */
void  pc_title_plates(int cursor, int n, float fade, int flag);   /* DisplayGameModePlate */
int   pc_newgame_plates(int cursor, float fade, int flag);   /* DisplayNewGamePlate with the BIORAND row (1: drawn) */
void  pc_title_mouse(int level, int flag);       /* CheckButton: hover moves the cursor, a click confirms */
void  pc_title_mouse_active(int on);             /* a title menu or the lobby is up: the OS cursor is shown */
int   pc_lobby(void);                            /* Adv_BioCvTitle mode 30 (or the BIORAND screen, biorand_menu.c): 1 back, 2 new game, 3 load the chosen save */
void  pc_lobby_close(void);                      /* the title ends */
void  pc_lobby_load_save(void);                  /* bhSysCallFirstmovie return code 8 */
void  pc_lobby_textures_released(void);          /* njReleaseTextureAll */
void  pc_title_leave(void);                      /* co-op: the host's game is joined from the title */
void  pc_adv_in_game(void);                      /* co-op: the guest is in a game now (AdvWork.AppMode 1) */

/* ENHANCED SETTINGS in the OPTION menu (pc/glue/options_glue.c): option level 4 */
void  pc_options_frame(void);                    /* Adv_GameOptionScreen, every frame */
void  pc_options_close(void);                    /* Adv_GameOptionScreen ends */
void  pc_options_rows0(void);                    /* DisplayOptionPlateLevel0: ENHANCED SETTINGS, RETURN TO TITLE, EXIT, the question */
int   pc_options_move(int idx, int dir, int vib);/* DisplayOptionPlateLevel0: the cursor's next row (dir 0 up, 1 down, 2 left, 3 right) */
int   pc_options_quit(int port);                 /* DisplayOptionPlateLevel0: RETURN TO TITLE's question (0 not up, 1 up, -1 YES) */
void  pc_options_quit_open(void);                /* DisplayOptionPlateLevel0: RETURN TO TITLE confirmed: ask */
int   pc_options_quit_title(void);               /* bhSysCallOption: YES was chosen (once) */
void  pc_options_mouse0(int port);               /* DisplayOptionPlateLevel0: hover, click */
void  pc_options_mouse_back(int port, int level);/* levels 1-3: right click goes back */
int   pc_options_pc(int port, int flag);         /* DisplayOptionPlate level 4 */
/* the new menu (pc/glue/pause_glue.c, docs/MENUS.md): SETTINGS at the title, the PAUSE menu in a game */
int   pc_new_menu_on(void);                      /* DisplayOptionBg: no image bands (the picture stays) */
int   pc_new_menu_entry(void);                   /* Adv_GameOptionScreen, after ResetOptionMenuParam(0): the level to start at (0 as before) */
int   pc_pause(int port, int flag);              /* DisplayOptionPlateLevel0 in a game: the pause menu; the next level */
int   pc_in_game(void);                          /* a game runs (options_glue.c) */
int   pc_options_back_level(void);               /* levels 1-3 going back: 4 (SETTINGS) under the new menu, else 0 */

/* native saves (pc/glue/save_glue.c, docs/ARCHITECTURE.md "Save system"): the save and load
   screens list save files instead of memory card slots and skip the card screens */
struct SELECTFILEWINDOW;
struct MEMORYCARDSTATE;
struct SYSLOAD_SCREEN;
struct SYSSAVE_SCREEN;
int   pc_saves_native(int state);                /* the open save/load screen uses native saves; its state 0 takes the setting, -1 asks */
int   pc_save_card(struct MEMORYCARDSTATE* mc);  /* native, instead of ExecuteMemoryCard: its queued read or write done with the save files; 100 */
void  pc_save_list(struct SELECTFILEWINDOW* win, struct MEMORYCARDSTATE* mc, int saving);   /* the window's rows: the saves (+ a new one) */
void  pc_save_move(struct SELECTFILEWINDOW* win, short* cursor, int dir);   /* the cursor up/down through any number of rows */
int   pc_save_header(void);                      /* mcDisplayFileSelectWindow: native, "Load Game" / "Save Game" drawn as its header; 0 memory card */
struct SELECTFILEINFO;
struct SAVEFILE;
void  pc_save_row_note(struct SELECTFILEWINDOW* win, int row, const struct SAVEFILE* f);   /* mcGetPortSelectDirInfo: the row's save, for its location text */
int   pc_save_text_len(const struct SELECTFILEINFO* p);   /* letters of the row's location text (a placed typewriter's; a room without a save-menu name: message 215), -1 the room's name */
int   pc_save_text_draw(const struct SELECTFILEINFO* p, float y, unsigned int col, int count);   /* the row's location text, else its room's name, drawn narrower when longer than the window (count letters, 0 all); 1 */
float pc_mes_fit_x(float x, const unsigned short* dp);   /* bhDispMessage: the memory card screens' x of a message, moved left to end inside the screen */
void  pc_mes_keep_in(float right);                       /* the right edge pc_mes_fit_x keeps to (0: none) */
void  pc_save_mouse(int saving, unsigned int state, int cg, short* cur_x, short* cur_y, short* sel,
                    struct SELECTFILEWINDOW* win, struct MEMORYCARDSTATE* mc);   /* both save systems: the mouse as the screen's cursor and pad bits */
int   pc_sysload_native(struct SYSLOAD_SCREEN* p);   /* the system file: 0 memory card, else the screen's result (1 none, 2 read) */
int   pc_syssave_native(struct SYSSAVE_SCREEN* p);   /* 0 memory card, else the screen's result (1 failed, 2 written) */

/* the --dev spoiler log (pc/glue/spoiler_menu.c, F8): its screen is a pause of the game's own (system.c) */
int   pc_spoiler_want(void);                /* bhSysCallEvent, the game could pause: F8 asks for it (taken once) */
int   pc_spoiler_up(void);                  /* the pause is the spoiler screen's */
int   pc_spoiler_done(void);                /* bhSysCallEvent, paused by it: 1 the screen closed, the pause ends */
int   pc_spoiler_frame(void);               /* bhSysCallScreenSaver, paused: its input and drawing; 1 it is up (no PAUSE) */

/* mouse in the inventory screens (pc/glue/menu_glue.c) */
unsigned int menu_pad(unsigned int pad);
/* the co-op trade screen (pc/glue/trade_glue.c, docs/COOP.md "Trade screen") */
unsigned int trade_pad(unsigned int pad);   /* pad.c bhSetPad, after menu_pad: the screen's input, the player stands still */
void  trade_draw(void);                     /* game.c bhMainSequence, after the frame's drawing */
int   pc_trade_screen(void);                /* the screen is open (menu_pad leaves the mouse to it) */
void  trade_textures_released(void);        /* njReleaseTextureAll */
/* weapon shortcuts (pc/glue/weapon_glue.c) */
unsigned int wpn_pad(unsigned int pad);   /* pad.c bhSetPad, after trade_pad: keys, the wheel, the screen's input */
void  wpn_draw(void);                     /* game.c bhMainSequence, after trade_draw: the wheel */
void  wpn_menu_draw(void);                /* system.c bhSysCallItemselect, after StatusMain: the screen, the inventory's marks */
void  wpn_game_exit(void);                /* cheat_game_exit (bhExitGame) */
int   pc_wpn_screen(void);                /* their screen is open (StatusMain waits, menu_pad leaves the mouse to it) */
/* quick knife (pc/glue/knife_glue.c) */
unsigned int knife_pad(unsigned int pad);
void knife_game_exit(void);   /* cheat_game_exit (bhExitGame): the knife's state of that game goes */
void tps_game_exit(void);     /* cheat_game_exit (bhExitGame): the third-person camera of that game goes (tps_glue.c) */
/* modern controls for the fixed cameras (pc/glue/modern_glue.c): nothing while they are off */
unsigned int modern_pad(unsigned int pad);   /* pad.c bhSetPad, before knife_pad */
unsigned int push_pad(unsigned int pad);     /* ... after modern_pad, any controls: no run against the turning statue */
extern int push_touch;                       /* objitm.c bhObj007: the player stands against the turning statue */
void  modern_player(void);                    /* player.c bhControlPlayer, after the mode handler */
/* reload button (pc/glue/reload_glue.c) */
void  reload_player(void);                    /* player.c bhControlPlayer, after modern_player */
struct STCAM_WRK;
void  menu_examine(struct STCAM_WRK* sc);

/* third-person mode (pc/glue/tps_glue.c, docs/THIRDPERSON.md): hooks only called while tps_on */
extern int tps_on;
extern int tps_cam_active;   /* the third-person camera is the current view */
void  tps_camera(void);
void  tps_after_draw(void);
void  tps_after_cut(void);
void  tps_atmos(void);
struct O_WRK;
int   tps_filter(struct O_WRK* op);
int   tps_own_view(void);   /* our camera is this frame's view (before tps_camera too) */
unsigned int tps_pad(unsigned int pad);
int   pc_input_active(void);   /* any PC-side input this frame (bhSysCallScreenSaver) */
void  tps_player_mode(void);   /* before the player's mode handler: the straight aim height back (free aim) */
void  tps_player(void);
void  tps_calc_model(void);
int   tps_fp_hide(int on);   /* first person, around our player's draw: 1 = not drawn (on = 1 before, 0 after; tps_glue.c) */
void  tps_fp_objects(int on); /* first person, around the objects' draw: what our head wears (and our lowered weapon without the body) not drawn */
struct BH_PWORK;
void  tps_bend(struct BH_PWORK* p, float pitch);   /* the free-aim bend by pitch (radians) on a display copy (actor_glue.c), the partner */
float tps_aim_pitch(void);   /* the pitch of our free-aim bend this tick (radians, 0: none) */
struct MN_WORK;
struct TpsLegs;   /* (tps.h) */
extern struct TpsLegs tps_legs_me, tps_legs_p2;   /* "Move While Aiming": our legs, the co-op partner's as its pose sent them */
void  tps_legs(struct BH_PWORK* p, struct MN_WORK* set, const struct TpsLegs* l);   /* the legs walking under p's motion */
struct GA_WORK;
void  pc_scoped_aim(struct GA_WORK* gap);   /* the normal aim's shot of a scoped weapon to the enemy locked on (tps_glue.c) */
void  pc_shot_ray(struct GA_WORK* gap);         /* free aim at a wall: bhCheckGunAtari's shot to the crosshair's point (tps_glue.c) */
void  pc_shot_wall(const float* g, float* wps);   /* free aim: its wall hit wps at the crosshair's point unless blocked (tps_glue.c) */
void  pc_impact_trace(const struct GA_WORK* gap, const float* wps, int fx);   /* test aid RECVX_IMPACT_TRACE (tps_glue.c) */
int   pc_scoped(int wpn);   /* the weapon aims through its scope (not with "Aim Scoped Weapons Normally", tps_glue.c) */
#include "ps2sdk_shim.h"
#include "ps2_hw.h"
#define u_long ps2_u_long
#ifdef __SSE2__
#include <emmintrin.h>   /* for vu_simd.h (vu0.h), which game files include after the define below */
#elif defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#endif

/* EE data model: long is 64-bit. Must come after every host header. */
#define long long long
