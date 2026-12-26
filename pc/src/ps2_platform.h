/* Internal interfaces of the PC platform layer (not seen by decomp code). */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ps2sdk_shim.h"
#include "ps2_hw.h"
#include "host/fileio.h"

#ifdef __cplusplus
extern "C" {
#endif

/* host (pc/src/host) */
enum { ASPECT_4_3, ASPECT_STRETCH, ASPECT_WIDE };
typedef struct {
    char iso_path[1024];
    char save_dir[1024];
    int  window_w, window_h;
    int  fullscreen;         /* F11 flips it; the kind: fullscreen_exclusive */
    int  fullscreen_exclusive;   /* 0 borderless (the desktop's size), 1 exclusive (a display mode, settings.c) */
    int  fullscreen_w, fullscreen_h, fullscreen_hz;   /* exclusive: the mode (Hz rounded); 0 = the desktop's */
    int  borderless_extra;   /* Windows borderless: pixels the window reaches past the monitor (settings.c), 0 = exactly it */
    int  vsync;
    int  fps_limit;          /* presents per second: 0 display rate, else index into render.c fps_limits (30/60/90/120/144) */
    int  log_level;
    /* user settings (F1 overlay, saved in <save_dir>/recvx.ini) */
    int  scale;              /* internal resolution multiplier, 0 = auto */
    int  aspect;             /* ASPECT_* */
    int  show_fps;
    int  show_ping;                 /* co-op: the ping next to the frame rate while connected (ini show_ping) */
    int  music_volume;       /* 0-100 */
    int  sfx_volume;         /* 0-100 */
    int  rumble;             /* gamepad vibration strength 0-100 % (input/pad.c scePadSetActDirect) */
    int  interpolate;        /* enhanced mode: display-rate in-between frames of the 30 FPS game */
    int  interp_rate;        /* Smoother Motion Rate: 0 a new image every round(refresh / 60)-th refresh (60 FPS, the default), 1 every refresh (render.c) */
    int  interp_adaptive;    /* Adaptive Smoother Motion: fewer in-between images while the GPU cannot make them in time (render.c smo_*) */
    int  menu_smooth;        /* menus' 2D tagged for in-between frames too (view_glue.c pc_menu_tag) */
    int  frame_blend;        /* PS2_swap's 25% previous-frame blend (motion trail): 1 on, 0 off, -1 auto (off in enhanced) */
    int  screen_filter;      /* camera filter (vignette): 0 original 4:3, 1 stretched to the view, 2 off */
    int  cinema_bars;        /* cutscene letterbox bars: same modes */
    int  fog_intensity;      /* fog at this % of the original, 0..100 (pc_fog_scale); 100 original, 0 none */
    int  movie_zoom;         /* movies scaled evenly until the letterbox bars leave the screen (movie_glue.c vbrank_draw) */
    int  screen_effects;     /* full-screen effect overlays (noise/scanline layers): same modes */
    int  brightness;         /* picture calibration in the present pass (gs_gl.c draw_display): -50..50, 0 neutral */
    int  contrast;           /* 50..150 %, 100 neutral */
    int  gamma;              /* tenths, 5..20, 10 neutral */
    int  anti_aliasing;      /* the 3D scene, mid-frame (gs/aa.c, stream.c aa_split): 0 off, 1 FXAA, 2 SMAA */
    int  dyn_res;            /* Internal Resolution Auto lowered while the GPU cannot keep up (gs_gl.c drs_update): 0 off, 1 on */
    int  perf_log;           /* the perf log's period in seconds, 0 off (render.c; ini only, RECVX_PERF_LOG wins) */
    int  gl_debug;           /* the driver's KHR_debug messages in the log: 1, 2 also notifications (gs_gl.c; ini only, RECVX_GL_DEBUG wins) */
    int  dithering;          /* the 3D scene kept finer than 8 bits and dithered at present (gs_gl.c gs_scene_begin): 0 off, 1 on */
    int  skip_doors;         /* door/stairs/ladder animations: 0 played, 1 instant (load screen), 2 played, a press skips */
    int  fast_loading;       /* room loads: sound packs and texture lists at once instead of spread over frames (pc_fast_loading) */
    int  quick_knife;        /* holding the quick-knife key draws the knife (pc/glue/knife_glue.c) */
    int  weapon_shortcuts;   /* weapon shortcut keys and the d-pad wheel (pc/glue/weapon_glue.c) */
    int  auto_stairs;        /* walking into stairs climbs them without the action button (pc/glue/stairs_glue.c) */
    int  head_blowoff;       /* a zombie whose head the game destroyed is drawn without it (pc/glue/variant_glue.c pc_zombie_head) */
    int  model_cull;         /* skip actors/objects whose test points are off-screen (as the PS2) */
    int  skip_intro;         /* boot straight into the title menu */
    int  battle_unlocked;    /* the title menu offers BATTLE GAME without a cleared game (pc/glue/lobby_glue.c) */
    int  difficulty_select;  /* NEW GAME asks for the difficulty as the PAL/JP versions (adv.c CheckButton) */
    int  newgame_difficulty; /* the new menu's GAME SETUP > OVERVIEW Difficulty (sys->gm_mode 0 Normal, 1 Easy, 2 Very Easy) */
    int  biorand;            /* BioRand: the pack in <mods>/biorand is served (pc/glue/biorand_glue.c); changed at the title only */
    int  rifle_stack;        /* rifle and assault rifle bullets stack as the other ammo (always while BioRand is on) */
    int  no_ink_ribbon;      /* typewriters save without an ink ribbon and use none (in co-op the host's; pc_no_ink_ribbon) */
    int  extra_objects;      /* "Extra Item Boxes and Herbs" (in co-op the host's; pc/glue/extras_glue.c, pc_extra_objects) */
    int  item_models;        /* "Show Randomized Item Models": BioRand item spots show the new item's ground model (pc/glue/itemmdl_glue.c) */
    int  item_glint;         /* "Item Glint": 1 Brighter (pickups glint twice as often), 0 Original (pc/glue/itemmdl_glue.c itemmdl_glint) */
    int  break_free;         /* "Break Free Pushes Enemies": 0 Off, 1 Auto (with the Enemy Randomizer or Extra Enemies), 2 On
                                (in co-op the host's; pc/glue/shove_glue.c) */
    int  save_system;        /* 0 native save files (<save_dir>/saves, default), 1 the memory card (<save_dir>/card0) */
    int  native_3d;
    int  native_tex;         /* rendering rework: TIM2 textures uploaded once, bound afterwards (pc/glue/texture_glue.c) */          /* rendering rework: chunk models drawn by the GPU (pc/glue/native_glue.c) */         /* room transitions (doors, stairs, ladders) without their animation */
    int  hd_textures;        /* PCSX2 HD texture pack from mods/textures or hd_textures_dir (pc/src/gs/hdpack.c) */
    int  hd_textures_font;   /* the pack may replace the game's font pages too (default 0: the original font) */
    int  hd_textures_ui;     /* the pack's replacements that differ from the original (redesigned menus) are used too (default 1) */
    char hd_textures_dir[1024];   /* ini hd_textures_dir, --hd-textures DIR: the pack folder instead of mods/textures */
    int  update_check;       /* the newest version at start: 0 off, 1 and the title asks to install it, 2 only shown (pc/src/net/update.h) */
} HostConfig;
extern HostConfig g_config;
void config_load(void);
void config_save(void);
extern int g_config_readonly;   /* 1: config_save writes nothing (recvx --voice-plan) */

/* overlay (host/overlay.cpp) */
void overlay_init(void* window, void* gl_context);
int  overlay_event(const void* sdl_event);   /* 1 if the overlay consumed it */
void overlay_render(void);
void overlay_render_again(void);   /* the overlay as overlay_render last drew it (gs_present_again) */
void overlay_point(int flags, float x, float y);   /* render thread, before overlay_render: the shown frame's stream_point */
struct TpsHud;
void overlay_hud(const struct TpsHud* hud, float t);   /* ... and its HUD (stream_hud), the image at t (1: the frame's own) */
void overlay_gl_lost(void);       /* gs_gl_context_lost / _restored: the ImGui renderer's GL objects */
void overlay_gl_restored(void);

/* gs_gl.c */
float gs_wanted_scale(void);
void  gs_set_scale(float scale);
void  gs_update_widescreen(void);   /* apply g_config.aspect / window aspect (between frames) */
float gs_picture(float c);          /* a 0..1 grey through brightness/contrast/gamma, as the present shader */
/* OpenGL ES 3 (docs/ARCHITECTURE.md "OpenGL ES"): the context to create is ES (RECVX_GLES=1 / --gles, default
   the build's RECVX_GLES); g_gles is what gs_renderer_init found (the context's GL_VERSION) */
int   gs_gl_es_wanted(void);
int   gs_gl_debug_wanted(void);   /* recvx.ini gl_debug / RECVX_GL_DEBUG: a debug context, the driver's messages logged */
extern int g_gles;
int   gs_gl_has_ext(const char* name);   /* SDL_GL_ExtensionSupported, minus RECVX_GLES_NOEXT (test aid) */
/* the GL context was lost (Android: the app went to the background): every GL object is gone. lost: forget them
   (no GL call; call it with no context, the old one, or a new one in which nothing was made yet); restored (the
   new context current): make what the renderer needs again. GS memory is on the CPU and stays; render targets
   are reloaded from it, textures decoded again, HD pack files read again, render-texture captures come back
   black until the game captures them again. */
void  gs_gl_context_lost(void);
void  gs_gl_context_restored(void);
void  gs_context_reset(void);   /* both, as Android needs them (host/android.c: SDL made a new context, it is current) */
void host_pump_events(void);
void host_present(void);
void host_fatal(const char* fmt, ...);
void host_exit(int code);   /* exit() for any thread (host.c) */
void host_log(const char* fmt, ...);
void crash_thread_init(void);   /* log.c: first thing in a thread that may crash (the crash report's signal stack) */

/* kernel.c */
void ps2_poll_interrupts(void);
void ps2_wait_vblank(void);
uint64_t ps2_vblank_count(void);

/* memory.c */
#define PS2_SPR_EE   0x70000000u   /* the scratchpad's EE address: mapped there unless that is taken */
#define PS2_SPR_SIZE 0x4000u
extern uintptr_t ps2_spr_base;    /* where it is mapped (16 KB aligned; docs/ARCHITECTURE.md "Data model and memory") */
void  ps2_memory_init(void);
void  ps2_memory_report(void);   /* logs a moved scratchpad (after the log is open) */
void* ps2_dma_ptr(uint32_t addr);
void* ps2_dma_alloc(int slot, uint32_t len);   /* host memory DMA reads, above the window (slot 0..15, replaces its last; 0: none) */
#if UINTPTR_MAX > 0xFFFFFFFFu
uint32_t ps2_dma_addr(const void* p);           /* a host pointer's DMA address (pc_prelude.h PS2_DMA_ADDR) */
int   ps2_dma_region(const void* p, uint32_t len);   /* memory the DMA reads gets DMA addresses (0: none left) */
void  ps2_dma_thread_stack(void);                    /* ... the calling thread's stack (the game thread's) */
#endif

/* dma.c / vif.c / gs */
void ps2_vif1_transfer(const uint32_t* data, uint32_t qwc);
void ps2_gif_transfer(int path, const uint32_t* data, uint32_t qwc);

/* cdvd.c */
int  cdvd_open_image(const char* path);
int  cdvd_is_chd(void);   /* 1: the game disc open is a CHD (its reads decode; glue/chd_menu.c offers an ISO) */
const char* cdvd_path(void);   /* the game disc's image (as cdvd_open_image was given it) */
int  cdvd_read_sectors(uint32_t lsn, uint32_t count, void* dst);
int  cdvd_find_file(const char* path, uint32_t* lsn, uint32_t* size);

#ifdef __cplusplus
}
#endif
void ps2_vif1_transfer_words(const uint32_t* w, uint32_t n);
