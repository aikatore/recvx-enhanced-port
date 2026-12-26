/*
 * Host entry point: configuration, SDL window/GL context, event pump, and the
 * hand-off into the original game's main() (renamed recvx_game_main).
 */
#include "ps2_platform.h"
#include "../gs/stream.h"
#include "prof.h"
#include "coop.h"
#include "tps.h"
#include "menu_mouse.h"
#include "lobby.h"
#include "bindings.h"
#include "settings.h"
#include "menu_layout.h"
#include "biorand.h"
#include "brn.h"
#include "enemies.h"
#include "../import/import.h"
#include "../import/chd.h"
#include "lang.h"
#include "cast.h"
#include "touch.h"
extern char g_lang_us_iso[1024];   /* import/lang.c */
#include "../net/update.h"
#include "../net/biorand_dl.h"
#include "../movie/movie.h"
#include "hub.h"
void render_loop(void);
#include <SDL3/SDL.h>
#ifdef RECVX_MOBILE
#include "mobile.h"
#include <SDL3/SDL_main.h>   /* main is SDL_main, which SDL's Java activity or iOS's UIApplicationMain calls (docs/ANDROID.md, docs/BUILDING.md "iOS") */
#endif
#ifdef __ANDROID__
#include <setjmp.h>
#include <unistd.h>
static jmp_buf quit_jmp;   /* main, before render_loop: where quit() returns from SDL_main */
extern void* __dso_handle __attribute__((visibility("hidden")));   /* (libmain.so's, crtbegin_so) */
void __cxa_finalize(void* dso);
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if !defined(_WIN32) && !defined(__ANDROID__)   /* (bionic's backtrace: API 33) */
#include <execinfo.h>
#include <signal.h>
#include <unistd.h>
#endif

#ifdef __APPLE__   /* a Retina display's own pixels (else the system scales a half-size image up) */
#define WINDOW_HIDPI SDL_WINDOW_HIGH_PIXEL_DENSITY
#else
#define WINDOW_HIDPI 0
#endif

int recvx_game_main(int argc, char* argv[]);
void audio_init(void), audio_close(void), audio_retry(void);
void gs_renderer_init(void);

int pc_screen_filter_mode(void) { return g_config.screen_filter; }
/* "Skip door animations" (decomp system.c bhSysCallDoordemo): 0 the animation, 1 instant (the
   load screen), 2 the animation until a key, mouse button or gamepad button is pressed */
int pc_skip_door_demo(void) { return g_config.skip_doors == 1; }
/* "Fast loading" (decomp system.c bhSysCallMonitor/bhSysCallSndMonitor, sdfunc.c pc_load_sound_pack_now) */
int pc_fast_loading(void) { return g_config.fast_loading; }
static SDL_AtomicInt presses;   /* key, mouse and gamepad button presses (host_pump_events) */
int pc_door_skip_pressed(int start)
{
    static int at;   /* game thread */
    int n = SDL_GetAtomicInt(&presses);
    if (start) at = n;   /* the demo begins: the press that opened the door is older */
    return g_config.skip_doors == 2 && n != at;
}
int pc_intro_pressed(int start)
{
    static int at;   /* game thread */
    int n = SDL_GetAtomicInt(&presses);
    if (start) at = n;   /* a screen begins: older presses (and held keys) do not count */
    return n != at;
}
int pc_quick_knife_on(void) { return g_config.quick_knife; }
int pc_weapon_shortcuts_on(void) { return g_config.weapon_shortcuts; }
int pc_head_blowoff_on(void) { return g_config.head_blowoff; }
int pc_auto_stairs_on(void) { return g_config.auto_stairs; }
int pc_item_glint(void) { return g_config.item_glint; }   /* "Item Glint" (pc/glue/itemmdl_glue.c itemmdl_glint) */
int pc_cfg_no_ink_ribbon(void) { return g_config.no_ink_ribbon; }   /* in co-op the host's counts (coop_glue.c pc_no_ink_ribbon) */
int pc_cfg_extra_objects(void) { return g_config.extra_objects; }   /* ... (coop_glue.c pc_extra_objects) */
int pc_cfg_break_free(void) { return g_config.break_free; }         /* ... (coop_glue.c coop_shove_rule) */
/* the game tests a few joints of a model against the screen; with a wide or moving free
   camera that drops models that are partly visible, so third person never culls */
extern int tps_cam_active;
void spoiler_key(int k);                /* pc/glue/spoiler_menu.c: 1 F8, 2 Escape */
int pc_model_cull(void) { return g_config.model_cull && !tps_cam_active; }
int pc_frame_blend(void) { return g_config.frame_blend < 0 ? !g_config.interpolate : g_config.frame_blend; }
int pc_battle_unlocked(void) { return g_config.battle_unlocked; }
int pc_difficulty_select(void) { return g_config.difficulty_select; }
int pc_newgame_difficulty(int set) { if (set >= 0 && set <= 2) g_config.newgame_difficulty = set; return g_config.newgame_difficulty; }   /* GAME SETUP's (setup_glue.c) */
int pc_skip_intro(void) { return g_config.skip_intro; }
int pc_movie_zoom(void) { return g_config.movie_zoom; }
int pc_menu_smooth_on(void) { return g_config.menu_smooth && g_config.interpolate; }   /* view_glue.c pc_menu_tag */
/* fog at i % of the original: the fog density (njCalcFogPower) x 100 / i, so everything's fog is
   that of something i % as far: 50 % = x 2. 0 %: every distance reads the table's nearest
   entry, 254 or 255 of 255 (no fog) */
float pc_fog_scale(void) { int i = g_config.fog_intensity; return i <= 0 ? 1e6f : 100.0f / i; }
int pc_skip_intro_press_start(void)
{
    static int done;
    if (hub_title_waiting()) return 1;   /* the co-op hub's game (or a game from it) starts: no PRESS START, no demo (hub.h) */
    { extern int bench_title_waiting(void); if (bench_title_waiting()) return 1; }   /* the benchmark's start or its result (bench_glue.c) */
    if (!g_config.skip_intro || done) return 0;
    done = 1;
    return 1;
}
int pc_config_native_tex(void) { return g_config.native_tex; }
int pc_native_3d(void)
{
    static int env = -2;
    if (env == -2) env = getenv("RECVX_NATIVE3D") ? atoi(getenv("RECVX_NATIVE3D")) != 0 : -1;
    return env >= 0 ? env : g_config.native_3d;
}

/* full-screen 2D overlays: 0 original 4:3, 1 stretched to the (widened) view, 2 off;
   fades always cover the whole view */
enum { PC_OVL_CINEMA, PC_OVL_FADE, PC_OVL_EFFECT };   /* as in pc_prelude.h */
static int overlay_stretch;
int pc_overlay_begin(int kind)
{
    int mode = kind == PC_OVL_CINEMA ? g_config.cinema_bars : kind == PC_OVL_EFFECT ? g_config.screen_effects : 1;
    overlay_stretch = mode == 1;
    return mode != 2;   /* Off: the caller skips the layer, or (the oil pressure puzzle) draws it 4:3 */
}
void pc_overlay_end(void) { overlay_stretch = 0; }
int pc_overlay_wide(void) { return overlay_stretch; }
float pc_overlay_x(float x)
{
    extern float pc_hor_scale(void);
    return overlay_stretch ? 320.0f + (x - 320.0f) * pc_hor_scale() : x;
}

HostConfig g_config = { .rifle_stack = 1, .window_w = 1280, .window_h = 960, .borderless_extra = 1,.vsync = 1, .log_level = 1, .music_volume = 100, .sfx_volume = 100, .rumble = 100, .interpolate = 1, .menu_smooth = 1, .frame_blend = 0, .aspect = 2, .show_fps = 1, .show_ping = 1,
                       .screen_filter = 1, .cinema_bars = 1, .screen_effects = 1, .native_3d = 1, .model_cull = 1, .native_tex = 1, .hd_textures = 1, .hd_textures_ui = 1, .quick_knife = 1, .weapon_shortcuts = 1, .head_blowoff = 1, .break_free = 0, .item_models = 1, .item_glint = 1,
                       .skip_doors = 1, .fast_loading = 1, .auto_stairs = 1, .skip_intro = 1, .battle_unlocked = 1, .difficulty_select = 1, .contrast = 100, .gamma = 10, .fog_intensity = 100, .update_check = 1 };   /* first-start defaults; recvx.ini overrides */
SDL_Window* g_window;
SDL_GLContext g_gl;

void host_log(const char* fmt, ...)
{
    extern void log_keep(const char* fmt, va_list ap);
    va_list ap;
    va_start(ap, fmt);
    log_keep(fmt, ap);   /* the last messages, for the crash report (log.c) */
    va_end(ap);
    if (g_config.log_level <= 0) return;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void host_fatal(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    fprintf(stderr, "fatal: %s\n", buf);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Code: Veronica X", buf, g_window);
    host_exit(1);
}

/* exit() for any thread. exit() runs the libraries' exit handlers too, and the graphics driver's unmaps its context: called on
   the game thread (host_fatal, the decomp's exit(0) for a full texture heap or a bad texture list) while the main thread
   draws, that thread crashed inside the driver (NVIDIA: nearly every time). So the main thread exits, at its next
   host_pump_events, and the caller stays here; if it does not come (it waits for something of the caller's), the process
   ends after 3 s without any handler */
static int exit_code = -1;   /* asked for by another thread; -1 no */
void host_exit(int code)
{
    if (SDL_IsMainThread()) exit(code);
    __atomic_store_n(&exit_code, code & 0xFF, __ATOMIC_RELEASE);
    SDL_Delay(3000);
    if (__atomic_load_n(&exit_code, __ATOMIC_ACQUIRE) >= 0) _exit(code);
    for (;;) SDL_Delay(1000);   /* (the main thread is in its exit handlers) */
}

/* pc_prelude.h: exit() in the decomp, always an error of the game's own */
void pc_game_exit(const char* file, int line)
{
    const char* s = strrchr(file, '/');
    host_fatal("The game stopped because of an error (%s:%d).", s ? s + 1 : file, line);
}

static int main_argc;           /* main's arguments (UTF-8), for the restart after an update */
static char** main_argv;
static char start_dir[1024];   /* where the program was started: relative image paths are taken from here */

/* the title menu's EXIT (lobby_glue.c, game thread): the main thread closes as for the window's close button */
void host_quit(void)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

/* the main thread's end inside render_loop (quit, host_exit), after audio_close */
static void leave(int code)
{
#ifdef __ANDROID__
    /* exit() would also run the system libraries' destructors while Android's graphics threads (hwui) still use them: an
       abort ("pthread_mutex_lock called on a destroyed mutex"). Only exit()'s handlers of libmain.so (ours, above), then
       SDL_main returns: SDL's activity finishes and RecvxActivity.onDestroy ends the process */
    host_log("quit: the app ends\n");
    __cxa_finalize(&__dso_handle);
    longjmp(quit_jmp, 1);
#endif
    exit(code);
}

/* SDL_EVENT_QUIT (the window's close, the title's EXIT, SIGTERM/SIGINT through SDL, Android's end), one sequence for
   every platform: an update's file swap to its end, the background jobs and their child processes (curl, wget, tar,
   biorand-cli) and native BioRand's generator stopped and reaped, the game thread stopped at its frame hand-off, then the movie and sound threads;
   exit()'s handlers (coop's goodbye, the settings save, the rumble off, the port mapping) then run with no other
   thread of ours left. ponytail: 2 s at most for the jobs and the game thread (a long disc read): after that it exits
   as before */
static void quit(void)
{
    uint64_t until = SDL_GetTicks() + 2000;
    int parked, busy;
    update_quit();   /* (waits for an install's renames: a quit never leaves the game folder half-swapped) */
#ifdef RECVX_MOBILE
    brzip_cancel();   /* (Import BioRand Pack) */
#define BRZIP_BUSY (brzip_status(NULL, NULL, NULL) == BZ_BUSY)
#else
#define BRZIP_BUSY 0
#endif
    biorand_cli_quit();
    brn_quit();
    parked = stream_park(2000);
    while ((busy = update_quit() | biorand_cli_quit() | brn_quit() | BRZIP_BUSY) && SDL_GetTicks() < until) SDL_Delay(10);
    if (parked) movie_close();   /* (the game thread's otherwise) */
    else host_log("quit: the game thread did not stop in time\n");
    if (busy) host_log("quit: a background job did not stop in time\n");
    audio_close();   /* (SDL_CloseAudioDevice ends the sound thread; Android: no exit() under AAudio's threads) */
    update_relaunch(main_argc, main_argv, start_dir);   /* after an update's RESTART NOW (net/update.h) */
    leave(0);
}

void host_pump_events(void)
{
    SDL_Event ev;
    int code = __atomic_exchange_n(&exit_code, -1, __ATOMIC_ACQ_REL);
    if (code >= 0) { audio_close(); leave(code); }   /* (host_exit) */
    bind_test_frame();
    touch_pump();
#ifdef RECVX_IOS
    ios_frame();
#endif
    while (SDL_PollEvent(&ev)) {
#ifdef RECVX_MOBILE
        mobile_event(&ev);
#endif
        if (ev.type == SDL_EVENT_GAMEPAD_ADDED || ev.type == SDL_EVENT_GAMEPAD_REMOVED) { extern void pad_devices_changed(void); pad_devices_changed(); }
        if (touch_event(&ev)) continue;   /* the on-screen pad's (touch.c) */
        if (bind_event(&ev)) continue;   /* a "press a key" of the settings */
        if (overlay_event(&ev)) continue;
        bind_latch_event(&ev);
        if ((ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) || ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
            SDL_AddAtomicInt(&presses, 1);
        tps_input_event(&ev);
        menu_mouse_event(&ev);
        lobby_io_event(&ev);
        switch (ev.type) {
        case SDL_EVENT_QUIT:
            quit();
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            audio_retry();
            break;
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:   /* moved to another monitor: its modes for Fullscreen resolution */
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:   /* the desktop resized: a borderless window covers it again */
            settings_display_modes();
            break;
        case SDL_EVENT_KEY_DOWN:
            if (bind_hotkey(&ev, B_FULLSCREEN)) {
                g_config.fullscreen = !g_config.fullscreen;   /* of the kind chosen last (Display mode) */
                settings_apply_display();
                settings_save_later();
            }
            if (bind_hotkey(&ev, B_SPOILER)) spoiler_key(1);   /* the spoiler log screen (pc/glue/spoiler_menu.c) */
            else if (ev.key.scancode == SDL_SCANCODE_ESCAPE && !ev.key.repeat) spoiler_key(2);   /* (it closes; else nothing) */
            if (bind_hotkey(&ev, B_TPS_TOGGLE) && !g_lobby_io.text_on) {
                tps_set_camera_mode((tps_camera_mode() + 1) % 3);   /* Fixed, Over Shoulder, First Person */
                settings_save_later();
            }
            break;
        }
    }
    settings_poll();
    lobby_io_frame(g_window);
    if (__atomic_exchange_n(&g_import_reload, 0, __ATOMIC_ACQ_REL)) { import_registry_load(); lang_scan(); }   /* (the IMPORT screen's extraction or delete) */
}

#if !defined(_WIN32) && !defined(__ANDROID__)
/* debugging aid: RECVX_WATCHDOG=<seconds> prints a backtrace and exits (headless runs) */
static void watchdog(int sig)
{
    void* frames[64];
    int n = backtrace(frames, 64);
    (void)sig;
    fprintf(stderr, "watchdog: backtrace\n");
    backtrace_symbols_fd(frames, n, 2);
    if (getenv("RECVX_PROFILE")) exit(3);   /* run atexit: profile dump */
    _exit(3);
}
#endif

static void usage(void)
{
    fprintf(stderr,
        "recvx-enhanced-port " RECVX_VERSION "\n"
        "usage: recvx [options] <game disc image (.iso or .chd)>\n"
        "  --game <image>     the game disc image (the same as giving it alone; also --game=<image>)\n"
        "  --save-dir <dir>   settings and memory card directory (default: ./save if it exists,\n"
        "                     else save/ next to the program, which also holds mods/ and logs;\n"
        "                     RECOMPLAUNCHER_DATA set: save/, mods/ and the logs in that folder)\n"
        "  --size WxH         window size (default 1280x960)\n"
        "  --fullscreen       start in fullscreen (borderless, or exclusive if chosen in the settings)\n"
        "  --borderless / --exclusive / --windowed   start in that display mode\n"
        "  --enhanced         Smoother Motion on: display-rate frames (60+ FPS) blended from the 30 FPS game (default)\n"
        "  --vanilla          Smoother Motion off: the original 30 FPS presentation\n"
        "  --skip-doors       room transitions (doors, stairs, ladders) without their animation (default;\n"
        "                     skip_doors in recvx.ini: 0 played, 1 instant, 2 played until a key is pressed)\n"
        "  --skip-intro       boot straight into the title menu (default on)\n"
        "  --hd-textures DIR  PCSX2 HD texture pack folder (default mods/textures)\n"
        "  --third-person     over-the-shoulder camera, mouse/keyboard controls (F5: the next camera)\n"
        "  --first-person     first-person camera, mouse/keyboard controls\n"
        "  --coop-host PORT   online co-op: wait for a partner on this UDP port (F3: co-op window)\n"
        "  --coop-join HOST:PORT#CODE | ROOM  online co-op: join a host, or a room through the co-op server\n"
        "  --coop-server ADDR   co-op server (host or host:port, UDP 7141)  --coop-conn auto|direct|server  --coop-pw PASSWORD\n"
        "  --hub [HOST:PORT]  enter the co-op hub at the title (default: the co-op server's hub, UDP 48400)\n"
        "  --dev              developer tools (the object placer in the F2 window)\n"
        "  --legacy-menu      the previous menus for this run (OPTION, ENHANCED SETTINGS, the old lobby; docs/MENUS.md)\n"
        "  --new-menu         the new menus for this run (the default) even with Menu Style Legacy\n"
        "  --gles             render with OpenGL ES 3.0 instead of OpenGL 3.3 (as on Android; RECVX_GLES=1)\n"
        "  --spoof-version V  report version V (e.g. 0.6.0) to the update check, to test the update offer\n"
        "  --quiet\n"
        "  --version         print the version and exit\n"
        "  --log[=file]       copy all output to a log file (default recvx.log), crash backtraces included\n"
        "  --profile[=file]   per-frame timing CSV (default recvx_profile.csv): logic, vu0, vu1, gs,\n"
        "                     interp, present, wait; also shown live in the F1 overlay\n"
        "  --profile-samples=file  sampling CPU profiler (summarise with pc/tools/profile.py)\n"
        "  --voice-plan SEED --out FILE  write what Randomize Voice Lines says in every cutscene with that seed\n"
        "                     (and recvx.ini's cast options) as JSON, without starting the game, and exit\n"
        "F1 opens the settings overlay; settings are saved in <save dir>/recvx.ini (options set there,\n"
        "e.g. skip_doors = 0 or skip_intro = 0, override the defaults).\n"
        "The image can also be given with the RECVX_ISO environment variable. Without one, a file\n"
        "selector asks for it on the first start and recvx.ini remembers it (key iso).\n");
}

static char log_path[1024], profile_path[1024];
static int iso_given;   /* image from the command line / RECVX_ISO: no file selector */
static int save_given;  /* --save-dir */
static char save_default[1024] = "save";   /* Android: the app folder's, absolute (home_dir) */
static int voice_plan = -1;          /* --voice-plan SEED (cast.h voice_plan_export) */
static char voice_plan_out[1024];    /* --out */
int ADXF_LoadPartitionNw(int ptid, const char* fname, void* dir, void* ptinfo);   /* audio/adx.c */

static void iso_from(const char* s)
{
    int absolute = s[0] == '/' || s[0] == '\\' || (s[0] && s[1] == ':');
    if (absolute || !start_dir[0]) SDL_strlcpy(g_config.iso_path, s, sizeof(g_config.iso_path));
    else SDL_snprintf(g_config.iso_path, sizeof(g_config.iso_path), "%s%s", start_dir, s);
    iso_given = 1;
}

/* Started from somewhere else (a file manager, a shortcut, another directory): the program's own
   folder holds save/, mods/ and the logs, so the release binaries need no start script. A save
   folder in the current directory or an explicit --save-dir keeps the current directory (several
   instances with their own folders, test setups). */
static void home_dir(void)
{
#ifdef RECVX_MOBILE
    if (!save_given) {   /* the app's folder (android.c, ios.m); save/ in it by its full path (SDL takes a relative
                            one from another folder of the app) */
        const char* home = mobile_home();
        if (home) SDL_snprintf(save_default, sizeof(save_default), "%s/save", home);
        SDL_strlcpy(g_config.save_dir, save_default, sizeof(g_config.save_dir));
    } else {   /* (a debug build's recvx_args, RecvxActivity: a test in a folder of its own; the logs beside its save folder, the player's untouched) */
        char d[sizeof(g_config.save_dir) + 4];
        SDL_snprintf(d, sizeof(d), "%s/..", g_config.save_dir);
        pc_chdir(d);
    }
    return;
#endif
    const char* base, *data = SDL_getenv("RECOMPLAUNCHER_DATA");
    if (save_given) return;
#ifdef __APPLE__
    /* in an app bundle (read-only, replaced by an update): ~/Library/Application Support/CVX Enhanced Port, by the same way */
    if ((!data || !*data) && (base = SDL_GetBasePath()) && strstr(base, ".app/")) {
        data = SDL_GetPrefPath(NULL, "CVX Enhanced Port");
        if (!log_path[0]) SDL_strlcpy(log_path, "recvx.log", sizeof(log_path));   /* always: started from the Finder, nobody sees the console */
    }
#endif
    /* started by RecompLauncher: its data folder holds everything the game writes (save/, mods/, the logs; nothing
       beside the program, which its updates replace; docs/USER_GUIDE.md "RecompLauncher") */
    if (data && *data) {
        SDL_CreateDirectory(data);
        if (pc_chdir(data)) {
            /* the variable's later readers (biorand_dl.c set_base) get the folder by its full path: a relative one
               would now resolve a second time from inside it (data/recvx/data/recvx/...) */
            char* cwd = SDL_GetCurrentDirectory();
            if (cwd) { SDL_setenv_unsafe("RECOMPLAUNCHER_DATA", cwd, 1); SDL_free(cwd); }
            return;
        }
        fprintf(stderr, "cannot use RECOMPLAUNCHER_DATA %s: the program's folder instead\n", data);
        SDL_unsetenv_unsafe("RECOMPLAUNCHER_DATA");   /* BioRand's tool there too (biorand_dl.c set_base) */
    }
    if (SDL_GetPathInfo("save", NULL)) return;
    if (!(base = SDL_GetBasePath())) return;
    pc_chdir(base);
}

static void parse_args(int argc, char** argv)
{
    const char* env = SDL_getenv("RECVX_ISO");   /* UTF-8 on Windows too */
    if (env) iso_from(env);
    SDL_strlcpy(g_config.save_dir, save_default, sizeof(g_config.save_dir));
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--save-dir") && i + 1 < argc) { SDL_strlcpy(g_config.save_dir, argv[++i], sizeof(g_config.save_dir)); save_given = 1; }
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) iso_from(argv[++i]);   /* (the image, as launchers pass it) */
        else if (!strncmp(argv[i], "--game=", 7)) iso_from(argv[i] + 7);
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &g_config.window_w, &g_config.window_h);
        else if (!strcmp(argv[i], "--fullscreen")) g_config.fullscreen = 1;   /* the kind of recvx.ini (borderless by default) */
        else if (!strcmp(argv[i], "--borderless")) { g_config.fullscreen = 1; g_config.fullscreen_exclusive = 0; }
        else if (!strcmp(argv[i], "--exclusive")) { g_config.fullscreen = 1; g_config.fullscreen_exclusive = 1; }
        else if (!strcmp(argv[i], "--windowed")) g_config.fullscreen = 0;
        else if (!strcmp(argv[i], "--enhanced")) g_config.interpolate = 1;
        else if (!strcmp(argv[i], "--vanilla")) g_config.interpolate = 0;
        else if (!strcmp(argv[i], "--skip-doors")) g_config.skip_doors = 1;
        else if (!strcmp(argv[i], "--skip-intro")) g_config.skip_intro = 1;
        else if (!strcmp(argv[i], "--spoof-version") && i + 1 < argc) SDL_setenv_unsafe("RECVX_UPDATE_FAKE_VERSION", argv[++i], 1);   /* the updater's test (update.c update_installed) */
        else if (!strcmp(argv[i], "--hd-textures") && i + 1 < argc) { SDL_strlcpy(g_config.hd_textures_dir, argv[++i], sizeof(g_config.hd_textures_dir)); }
        else if (!strcmp(argv[i], "--third-person")) g_tps.on = 1, g_tps.fp = 0;
        else if (!strcmp(argv[i], "--first-person")) g_tps.on = g_tps.fp = 1;
        else if (!strcmp(argv[i], "--dev")) g_dev_tools = 1;     /* developer tools (the F2 object placer); BioRand and the importers are shown without it */
        else if (!strcmp(argv[i], "--new-menu")) g_menu_cli = 1;   /* this run: the new menus (the default) even with Menu Style Legacy (menu_layout.h) */
        else if (!strcmp(argv[i], "--gles")) SDL_setenv_unsafe("RECVX_GLES", "1", 1);   /* (gs_gl_es_wanted) */
        else if (!strcmp(argv[i], "--legacy-menu")) g_menu_cli = 0;   /* this run: the old menus (menu_layout.h, docs/MENUS.md) */
        else if (!strcmp(argv[i], "--quiet")) g_config.log_level = 0;
        else if (!strcmp(argv[i], "--voice-plan") && i + 1 < argc) { voice_plan = atoi(argv[++i]); g_config_readonly = 1; }
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) SDL_strlcpy(voice_plan_out, argv[++i], sizeof(voice_plan_out));
        else if (!strcmp(argv[i], "--coop-host") && i + 1 < argc) { g_coop.port = atoi(argv[++i]); g_coop.request = COOP_REQ_HOST; }
        else if (!strcmp(argv[i], "--coop-join") && i + 1 < argc) { SDL_strlcpy(g_coop.join, argv[++i], sizeof(g_coop.join)); g_coop.request = COOP_REQ_JOIN; }
        else if (!strcmp(argv[i], "--coop-server") && i + 1 < argc) coop_server_set(&g_coop, argv[++i]);   /* (EU, US, none or Custom: as the setting) */
        else if (!strcmp(argv[i], "--coop-pw") && i + 1 < argc) SDL_strlcpy(g_coop.password, argv[++i], sizeof(g_coop.password));
        else if (!strcmp(argv[i], "--hub")) {   /* (docs/HUB.md 5.1) the next argument its server when it is a host:port, not a disc image */
            int addr = i + 1 < argc && strchr(argv[i + 1], ':') && !strpbrk(argv[i + 1], "/\\ ");
            hub_request(addr ? argv[++i] : "");
        }
        else if (!strncmp(argv[i], "--hub=", 6)) hub_request(argv[i] + 6);
        else if (!strcmp(argv[i], "--coop-conn") && i + 1 < argc) { i++; g_coop.conn = !strcmp(argv[i], "direct") ? COOP_CONN_DIRECT : !strcmp(argv[i], "server") ? COOP_CONN_SERVER : COOP_CONN_AUTO; }
        else if (!strncmp(argv[i], "--log", 5) && (argv[i][5] == 0 || argv[i][5] == '='))
            SDL_strlcpy(log_path, argv[i][5] ? argv[i] + 6 : "recvx.log", sizeof(log_path));
        else if (!strncmp(argv[i], "--profile-samples=", 18)) SDL_setenv_unsafe("RECVX_PROFILE", argv[i] + 18, 1);
        else if (!strncmp(argv[i], "--profile", 9) && (argv[i][9] == 0 || argv[i][9] == '='))
            SDL_strlcpy(profile_path, argv[i][9] ? argv[i] + 10 : "recvx_profile.csv", sizeof(profile_path));
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(); exit(0); }
        else if (!strcmp(argv[i], "--version")) { printf("recvx-enhanced-port " RECVX_VERSION "\n"); exit(0); }
        else if (argv[i][0] != '-') iso_from(argv[i]);
        else { usage(); exit(1); }
    }
    if (SDL_getenv("RECVX_TPS")) { g_tps.on = SDL_atoi(SDL_getenv("RECVX_TPS")) != 0; g_tps.fp = 0; }   /* test aid: as --third-person (Android: recvx_env) */
}

/* First start (or the remembered image is gone): ask for the disc image, remember it in recvx.ini. */
static void SDLCALL iso_picked(void* done, const char* const* files, int filter)
{
    (void)filter;
    if (!files) host_log("file selector: %s\n", SDL_GetError());
    else if (files[0]) SDL_strlcpy(g_config.iso_path, files[0], sizeof(g_config.iso_path));
    SDL_SetAtomicInt(done, 1);
}

static void pick_iso(void)
{
    static const SDL_DialogFileFilter filters[] = { { "PS2 disc image (*.iso, *.chd)", "iso;chd" }, { "All files", "*" } };
    static SDL_AtomicInt done;
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetAtomicInt(&done, 0);   /* (Android asks again after a wrong image) */
    g_config.iso_path[0] = 0;
    g_chd_iso.active = 0;   /* (the one chosen now is played as it is) */
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, (void*)filters);
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, SDL_arraysize(filters));
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, "Select the Resident Evil Code: Veronica X disc image (SLUS-20184)");
#ifdef RECVX_IOS
    ios_open_file(iso_picked, &done, 1);
#else
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, iso_picked, &done, props);
#endif
    SDL_DestroyProperties(props);
    while (!SDL_GetAtomicInt(&done)) { SDL_Event ev; SDL_WaitEventTimeout(&ev, 50); }
}

/* The game (the decomp's main loop, VU, GIF recording) runs on its own thread; the main
   thread renders (host/render.c). */
static int SDLCALL game_thread(void* ud)
{
    char* game_argv[] = { "cdrom0:\\SLUS_201.84;1", NULL };
    (void)ud;
    crash_thread_init();
#if UINTPTR_MAX > 0xFFFFFFFFu
    ps2_dma_thread_stack();   /* (packets in the game's locals) */
#endif
    prof_thread(PROF_LOGIC);
    { extern void profile_thread(char); profile_thread('g'); }   /* RECVX_PROFILE */
#ifdef __ANDROID__
    android_big_cores_game();   /* off the little cores (android.c) */
#endif
    host_exit(recvx_game_main(1, game_argv));
    return 0;
}

#ifdef RECVX_MOBILE
/* the disc image the file picker gave (or recvx.ini remembers): readable and the game's disc (its SLUS_201.84) */
static int disc_ok(void)
{
    uint32_t lsn, size;
    return g_config.iso_path[0] && cdvd_open_image(g_config.iso_path) && cdvd_find_file("\\SLUS_201.84;1", &lsn, &size);
}
#ifdef RECVX_IOS
/* a disc image lying in the app's folder (put there with the Files app or from a computer, or copied by the picker before
   the settings were lost): taken without asking */
static int disc_in_folder(void)
{
    int first = !g_config.iso_path[0], n;
    char dir[1024], *home = SDL_GetCurrentDirectory();   /* (mobile_home; with its separator) */
    for (int i = 0; home && i < 4; i++) {
        char** l;
        SDL_snprintf(dir, sizeof(dir), "%s%s", home, i & 1 ? "disc/" : "");
        l = SDL_GlobDirectory(dir, i & 2 ? "*.chd" : "*.iso", SDL_GLOB_CASEINSENSITIVE, &n);
        for (int k = 0; l && k < n; k++) {
            SDL_snprintf(g_config.iso_path, sizeof(g_config.iso_path), "%s%s", dir, l[k]);
            if (disc_ok()) { SDL_free(l); SDL_free(home); host_log("disc: %s found in the app's folder\n", g_config.iso_path); config_save(); return 1; }
        }
        SDL_free(l);
    }
    SDL_free(home);
    if (first) g_config.iso_path[0] = 0;
    return 0;
}
#define PICK_NOTE "\n\nThe app copies it into its own folder (CVX Enhanced > disc in the Files app), which can need as much free space as the file. You can delete the original afterwards."
#else
#define disc_in_folder() 0
#define PICK_NOTE ""
#endif
#endif

int main(int argc, char** argv)
{
    setvbuf(stdout, NULL, _IONBF, 0); /* the game's printf diagnostics */
    ps2_memory_init();   /* first: a DLL loaded later (WinHTTP's, the GPU driver's) moves aside, one loaded before can't */
    argv = pc_utf8_argv(argc, argv);   /* paths are UTF-8 everywhere (fileio.h) */
    main_argc = argc;
    main_argv = argv;
    { char* cwd = SDL_GetCurrentDirectory(); if (cwd) { SDL_strlcpy(start_dir, cwd, sizeof(start_dir)); SDL_free(cwd); } }
#ifdef RECVX_MOBILE
    /* first-start defaults for a phone's or tablet's GPU (desktop's stay): Dynamic Resolution, which lowers Auto's
       internal resolution (at most 2x there, gs_gl.c auto_scale) while the GPU cannot keep up, and a 60 FPS limit, so a
       90/120 Hz display gets one in-between image a game frame (each a replay of the frame's draws), not three */
    g_config.dyn_res = 1;
    g_config.fps_limit = 2;
#endif
    menu_defaults_capture();   /* the settings' defaults, before the command line and recvx.ini (the new menu's Default) */
#ifdef RECVX_MOBILE
    mobile_init();   /* (SDL's hints first) */
#endif
    parse_args(argc, argv);
    home_dir();
    { extern void crash_init(const char*); crash_init(RECVX_VERSION); }   /* recvx-crash.log on a crash, with or without --log */
#ifdef RECVX_MOBILE
    if (!log_path[0]) SDL_strlcpy(log_path, "recvx.log", sizeof(log_path));   /* always: the file in the app's folder, and logcat (log.c) */
#endif
    if (log_path[0]) { extern void log_start(const char*); log_start(log_path); }
    host_log("recvx-enhanced-port " RECVX_VERSION "\n");
    ps2_memory_report();   /* a moved scratchpad: where, and what holds its address */
    /* test aid RECVX_PROFILE_CSV=file: as --profile=file (the Android app has no command line: its intent's recvx_env) */
    if (!profile_path[0] && SDL_getenv("RECVX_PROFILE_CSV")) SDL_strlcpy(profile_path, SDL_getenv("RECVX_PROFILE_CSV"), sizeof(profile_path));
    if (profile_path[0]) { extern void prof_open_csv(const char*); prof_open_csv(profile_path); }
#ifndef _WIN32
#ifndef __ANDROID__
    if (getenv("RECVX_WATCHDOG")) { signal(SIGALRM, watchdog); alarm((unsigned)atoi(getenv("RECVX_WATCHDOG"))); }
#endif
    { extern void profile_start(void); profile_start(); }
#endif
    config_load();
    parse_args(argc, argv);   /* command line overrides the saved settings */
    {   /* a CHD converted to an ISO before (import/chd.h, glue/chd_menu.c): the ISO played while both are as they were (a
           launcher keeps passing the CHD); recvx.ini's iso keeps naming the CHD */
        const char* iso = chd_iso_mapped(g_config.iso_path);
        chd_iso_sweep();   /* (a conversion killed in an earlier run: its multi-GB .part) */
        if (iso) {
            host_log("disc: %s was converted: playing %s\n", g_config.iso_path, iso);
            SDL_strlcpy(g_config.iso_path, iso, sizeof(g_config.iso_path));
            g_chd_iso.active = 1;
        }
    }
#ifdef RECVX_MOBILE
    g_config.fullscreen = 1, g_config.fullscreen_exclusive = 0;   /* the whole screen, immersive (SDL) */
#endif
    menu_choice_apply();   /* the new menus, or the old ones (Menu Style Legacy, --legacy-menu) */
    { extern void variants_load(void); variants_load(); enemy_rates_load(); }   /* mods/enemies.ini: custom enemies (variants.h), then "Custom"'s rates of them (enemies.h) */
#ifdef RECVX_MOBILE
    brzip_recover(SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods");
#endif
    biorand_scan();   /* mods/biorand: BioRand's pack (biorand.h) */
    if (SDL_getenv("RECVX_IMPORT")) {   /* headless import (docs/IMPORT_OUTBREAK.md): RECVX_IMPORT=outbreak2, then exit */
        int src = -1, what = SDL_getenv("RECVX_IMPORT_WHAT") ? atoi(SDL_getenv("RECVX_IMPORT_WHAT")) : IMPORT_PLAYERS;
        for (int i = 0; i < IMPORT_SOURCES; i++) if (!strcmp(SDL_getenv("RECVX_IMPORT"), import_sources[i].key)) src = i;
        if (src < 0) host_fatal("RECVX_IMPORT: unknown source '%s' (outbreak2)", SDL_getenv("RECVX_IMPORT"));
        if (SDL_getenv("RECVX_IMPORT_ISO")) SDL_strlcpy(g_import.iso[src], SDL_getenv("RECVX_IMPORT_ISO"), sizeof(g_import.iso[src]));
        SDL_strlcpy(g_lang_us_iso, g_config.iso_path, sizeof(g_lang_us_iso));   /* (a language import reads the US text) */
        exit(import_run(src, what) == 0 ? 0 : 1);
    }
    if (voice_plan >= 0) {   /* headless (docs/ACTORS.md "Voice plan"): the disc, its room and voice archives, the JSON, then exit */
        if (!voice_plan_out[0] || !g_config.iso_path[0] || !cdvd_open_image(g_config.iso_path)) {
            fprintf(stderr, "recvx --voice-plan SEED --out FILE <disc image>: %s\n", voice_plan_out[0] ? "cannot open the disc image" : "no --out");
            exit(2);
        }
        ADXF_LoadPartitionNw(17, "\\RDX_LNK.AFS", NULL, NULL);   /* (the room files: adxwrap.c's partition) */
        exit(voice_plan_export(voice_plan, voice_plan_out) ? 1 : 0);
    }
    update_start();   /* the newest version for the title, on a thread of its own (net/update.h) */

#if defined(__aarch64__) || defined(__arm__)
    /* SDL's NEON sample conversions truncate where its SSE2 and plain C ones round (float to 16 bits: the sound came
       out 1 off the x86 builds' in a third of the samples): the plain C ones */
    SDL_SetHint(SDL_HINT_CPU_FEATURE_MASK, "-neon");
#endif
#ifdef _WIN32
    /* no Windows.Gaming.Input: SDL's RawInput gamepads start it by default (to match Xbox pads with WGI's readings),
       and with a wired Xbox 360 controller on Windows 10 that start never returned - the game hung in SDL_Init (a
       player's report; SDL_JOYSTICK_WGI=0 fixed it). XInput and RawInput still serve every Xbox pad. The environment
       variable still wins (SDL_JOYSTICK_WGI=1) */
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
#endif
    int headless = 0;
#if defined(__APPLE__) && !defined(RECVX_IOS)   /* the test scripts' SDL_VIDEO_DRIVER=offscreen needs EGL, which macOS has not: a window that is never shown */
    if (SDL_getenv("SDL_VIDEO_DRIVER") && !strcmp(SDL_getenv("SDL_VIDEO_DRIVER"), "offscreen")) {
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "cocoa", SDL_HINT_OVERRIDE);
        SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
        SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1", SDL_HINT_OVERRIDE);   /* (RECVX_VPAD: it never has the focus) */
        headless = 1;
    }
#endif
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))   /* (sound: audio.c open_output) */
        host_fatal("Cannot start the game: %s", SDL_GetError());
    bind_apply_source();   /* Gamepad only: gamepads also in the background */
    touch_init();   /* the on-screen pad (Android, RECVX_TOUCH_SIM) */
#ifdef RECVX_MOBILE
    mobile_start();
    /* first start (docs/ANDROID.md): the player's own disc image through the system's file picker, checked; a wrong one
       asks again, cancelling closes the app */
    if (!disc_ok() && !disc_in_folder()) {
        int first = !g_config.iso_path[0];
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "CVX Enhanced Port", first ?
            "Choose your own disc image of Resident Evil Code: Veronica X (NTSC-U, SLUS-20184, a .iso or .chd file) in the next screen." PICK_NOTE :
            "The disc image chosen before cannot be read. Choose it again in the next screen." PICK_NOTE, NULL);
        for (;;) {
            pick_iso();
            if (!g_config.iso_path[0]) host_fatal("No disc image chosen. Start the app again to choose one.");
            if (disc_ok()) break;
#ifdef RECVX_IOS
            if (ios_file_copied) SDL_RemovePath(g_config.iso_path);   /* (the wrong file's copy) */
#endif
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "CVX Enhanced Port",
                "This file is not the game's disc image (NTSC-U, SLUS-20184) or cannot be read. Choose another one.", NULL);
        }
        config_save();
    }
#else
#ifdef __APPLE__   /* a disc image dropped onto the app's icon (elsewhere it is an argument): played, and remembered */
    {
        SDL_Event ev;
        SDL_PumpEvents();
        if (!iso_given && SDL_PeepEvents(&ev, 1, SDL_GETEVENT, SDL_EVENT_DROP_FILE, SDL_EVENT_DROP_FILE) == 1 && ev.drop.data) {
            SDL_strlcpy(g_config.iso_path, ev.drop.data, sizeof(g_config.iso_path));
            config_save();
        }
    }
#endif
    if (!iso_given && (!g_config.iso_path[0] || !cdvd_open_image(g_config.iso_path))) {
        pick_iso();
        if (!g_config.iso_path[0]) { usage(); host_fatal("Select a game disc image, or start recvx with the disc image path."); }
        if (!cdvd_open_image(g_config.iso_path)) host_fatal("Cannot open game disc image: %s", g_config.iso_path);
        config_save();
    } else {
        if (!g_config.iso_path[0]) { usage(); host_fatal("Select a game disc image first."); }
        if (!cdvd_open_image(g_config.iso_path)) host_fatal("Cannot open game disc image: %s", g_config.iso_path);
    }
#endif
    SDL_strlcpy(g_lang_us_iso, g_config.iso_path, sizeof(g_lang_us_iso));   /* (a language import reads the US text) */
    lang_scan();   /* the installed languages (lang.h) */
    tr_init();

    /* OpenGL ES 3.0 (Android: RECVX_GLES; elsewhere --gles / RECVX_GLES=1) or OpenGL 3.3 core: gs_gl.c gs_gl_es_wanted */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gs_gl_es_wanted() ? 0 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, gs_gl_es_wanted() ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#ifdef RECVX_IOS   /* (the window's depth is never used; elsewhere present_swap says so to the driver) */
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
#endif
    if (gs_gl_debug_wanted()) SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_DEBUG_FLAG);   /* (gs_gl.c gl_debug_setup) */
    int win_w = g_config.window_w, win_h = g_config.window_h;
#if defined(__APPLE__) && !defined(RECVX_IOS)
    {   /* a window bigger than the desktop (the default 1280x960 on a MacBook's 900 points): as big as fits, in the same shape */
        SDL_Rect u;
        if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &u) && (win_w > u.w || win_h > u.h - 32)) {   /* (32: the title bar) */
            float k = SDL_min((float)u.w / win_w, (float)(u.h - 32) / win_h);
            win_w = (int)(win_w * k);
            win_h = (int)(win_h * k);
        }
    }
#endif
    g_window = SDL_CreateWindow("Resident Evil Code: Veronica X", win_w, win_h,
                                SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | (headless ? 0 : WINDOW_HIDPI));
    if (!g_window) host_fatal("Cannot open the game window: %s", SDL_GetError());
    settings_display_modes();
    settings_apply_display();   /* hidden: fullscreen (and its mode) are taken when it is shown */
    if (!headless) SDL_ShowWindow(g_window);
    g_gl = SDL_GL_CreateContext(g_window);
    if (!g_gl) host_fatal("Cannot start graphics: %s", SDL_GetError());
    SDL_GL_SetSwapInterval(g_config.vsync ? 1 : 0);
    gs_renderer_init();
    { extern void recommend_first_start(void); recommend_first_start(); }   /* a fresh install: recommended graphics settings (recommend.h) */
    overlay_init(g_window, g_gl);
    audio_init();

    stream_init();
#ifdef __ANDROID__
    android_big_cores();   /* this thread, which renders, off the little cores (android.c) */
#endif
#if defined(__ANDROID__) || defined(__APPLE__)
    {   /* the game thread's stack as on Linux and Windows (8 MB; bionic's default is 1 MB, macOS's 512 KB): packets in the game's locals */
        SDL_PropertiesID tp = SDL_CreateProperties();
        SDL_SetPointerProperty(tp, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void*)game_thread);
        SDL_SetStringProperty(tp, SDL_PROP_THREAD_CREATE_NAME_STRING, "game");
        SDL_SetNumberProperty(tp, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
        if (!SDL_CreateThreadWithProperties(tp)) host_fatal("Cannot start the game: %s", SDL_GetError());
        SDL_DestroyProperties(tp);
    }
#else
    if (!SDL_CreateThread(game_thread, "game", NULL)) host_fatal("Cannot start the game: %s", SDL_GetError());
#endif
#ifdef __ANDROID__
    if (setjmp(quit_jmp)) return 0;   /* (quit) */
#endif
    render_loop();   /* the main thread renders and presents; never returns */
    return 0;
}
