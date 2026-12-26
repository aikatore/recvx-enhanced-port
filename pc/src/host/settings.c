/* The settings table shared by the new menu (menu_layout.c, SETTINGS), the native OPTION menu (ENHANCED SETTINGS) and
   the F1 overlay.
   docs/ARCHITECTURE.md "Settings": to add a setting, add its variable's ini key in config.c and
   one entry here; both menus show it (F1 on the CO-OP and EXTRAS pages only with SET_F1). Rows
   are in menu order, .group starts a heading. */
#include "../ps2_platform.h"
#include "settings.h"
#include "coop.h"
#include "actors.h"
#include "tps.h"
#include "cheat.h"
#include "hub.h"
#include "menu_mouse.h"
#include "bindings.h"
#include "modern.h"
#include "enemies.h"
#include "cast.h"
#include "lobby.h"
#include "savestore.h"
#include "biorand.h"
#include "brn.h"
#include "modpack.h"
#include "lang.h"
#include "menu_layout.h"
#include "touch.h"
#include "prof.h"
#include "../net/update.h"
#include "../import/chd.h"
#include "../audio/audio.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern SDL_Window* g_window;

const char* const settings_pages[SP_COUNT] = { "DISPLAY", "GAMEPLAY", "LANGUAGE", "CONTROLS", "THIRD PERSON", "AUDIO", "APPEARANCE", "CO-OP", "EXTRAS" };

/* ---------------------------------------------------------------- appliers (main thread) */
/* Display mode, F11, the start. Exclusive: SDL fullscreen with a display mode (that display switches
   to it, and SDL's VIDEO_MINIMIZE_ON_FOCUS_LOSS "auto" minimises it on Alt+Tab, restoring the
   desktop). Borderless under Linux: SDL fullscreen with no mode (the window manager's fullscreen at
   the desktop's size). Borderless under Windows: not SDL's fullscreen, which there is a WS_POPUP
   window exactly covering the monitor, the shape the OpenGL drivers promote to their own
   exclusive-like fullscreen (a black flash on Alt+Tab, nothing shown over the game): it behaved as
   exclusive. Instead a plain borderless window borderless_extra pixels (default 1) bigger than the
   monitor, towards an edge with no other monitor, which the drivers leave to the desktop
   compositor. SDL declares the process per-monitor DPI aware (v2) in SDL_Init, so display bounds
   and window rects are all pixels there. Leaving fullscreen of either kind, the window goes back
   where and how big it was. */
static bool bl_on, bl_max;   /* the borderless window is up; the window was maximised before it */
static SDL_Rect bl_rect;     /* the window before it */

static bool borderless_window(void)   /* the env: Linux tests of the Windows path */
{
    return !SDL_strcmp(SDL_GetCurrentVideoDriver(), "windows") || SDL_getenv("RECVX_BORDERLESS_WINDOW");
}
#ifdef _WIN32
/* dwmapi's DwmSetWindowAttribute without windows.h: Windows 11's rounded corners and window border
   off while borderless, as SDL does for its fullscreen (an error, harmless, before Windows 11) */
__declspec(dllimport) long __stdcall DwmSetWindowAttribute(void* hwnd, unsigned long attr, const void* val, unsigned long size);
static void dwm_square(bool on)
{
    void* hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    unsigned int corner = on ? 1 : 0, border = on ? 0xFFFFFFFEu : 0xFFFFFFFFu;   /* DWMWCP_DONOTROUND / DEFAULT, DWMWA_COLOR_NONE / DEFAULT */
    if (!hwnd) return;
    DwmSetWindowAttribute(hwnd, 33, &corner, sizeof(corner));   /* DWMWA_WINDOW_CORNER_PREFERENCE */
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));   /* DWMWA_BORDER_COLOR */
}
#else
static void dwm_square(bool on) { (void)on; }
#endif
static bool display_at(const SDL_Rect* strip)   /* a display overlaps this strip */
{
    int n = 0;
    bool hit = false;
    SDL_DisplayID* ds = SDL_GetDisplays(&n);
    for (int i = 0; i < n && !hit; i++) {
        SDL_Rect r;
        hit = SDL_GetDisplayBounds(ds[i], &r) && SDL_HasRectIntersection(strip, &r);
    }
    SDL_free(ds);
    return hit;
}
static void borderless_enter(void)
{
    SDL_Rect b;
    int e = g_config.borderless_extra;
    if (!SDL_GetDisplayBounds(SDL_GetDisplayForWindow(g_window), &b)) { host_log("display: %s\n", SDL_GetError()); return; }
    if (!bl_on) {   /* the window to come back to */
        bl_max = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MAXIMIZED) != 0;
        if (bl_max) { SDL_RestoreWindow(g_window); SDL_SyncWindow(g_window); }
        SDL_GetWindowPosition(g_window, &bl_rect.x, &bl_rect.y);
        SDL_GetWindowSize(g_window, &bl_rect.w, &bl_rect.h);
    }
    bl_on = true;
    if (e) {   /* past the bottom, else the right, the top, the left edge; all next to a monitor: the bottom */
        const SDL_Rect strip[4] = { { b.x, b.y + b.h, b.w, e }, { b.x + b.w, b.y, e, b.h }, { b.x, b.y - e, b.w, e }, { b.x - e, b.y, e, b.h } };
        int i = 0;
        while (i < 4 && display_at(&strip[i])) i++;
        if (i == 4) i = 0;
        if (i & 1) b.w += e; else b.h += e;
        if (i == 2) b.y -= e;
        if (i == 3) b.x -= e;
    }
    SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "0");   /* Windows: a plain WS_POPUP, no caption style the taskbar stays above */
    SDL_SetWindowResizable(g_window, false);
    SDL_SetWindowBordered(g_window, false);
    SDL_SetWindowPosition(g_window, b.x, b.y);
    SDL_SetWindowSize(g_window, b.w, b.h);
    SDL_SyncWindow(g_window);
    dwm_square(true);
}
static void borderless_leave(void)
{
    if (!bl_on) return;
    bl_on = false;
    dwm_square(false);
    SDL_SetWindowBordered(g_window, true);
    SDL_SetWindowResizable(g_window, true);
    SDL_SetWindowSize(g_window, bl_rect.w, bl_rect.h);
    SDL_SetWindowPosition(g_window, bl_rect.x, bl_rect.y);
    if (bl_max) SDL_MaximizeWindow(g_window);
    SDL_SyncWindow(g_window);
}

void settings_apply_display(void)
{
    SDL_DisplayID d = SDL_GetDisplayForWindow(g_window);
    SDL_DisplayMode m;
    int excl = g_config.fullscreen_exclusive && g_config.fullscreen;
    bool bl;
    if (excl) {   /* the chosen mode, or the closest this display has; 0: the desktop's */
        const SDL_DisplayMode* desk = SDL_GetDesktopDisplayMode(d);
        int w = g_config.fullscreen_w, h = g_config.fullscreen_h;
        float hz = w ? (float)g_config.fullscreen_hz : 0.0f;   /* 0: the desktop's refresh */
        if (!w && desk) { w = desk->w; h = desk->h; }
        excl = w && SDL_GetClosestFullscreenDisplayMode(d, w, h, hz, false, &m);
        if (!excl) host_log("display: no %dx%d mode for exclusive fullscreen (%s), borderless instead\n", w, h, SDL_GetError());
    }
    bl = g_config.fullscreen && !excl && borderless_window();
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, excl ? "auto" : "0");   /* SDL's "auto" spares borderless already; said outright */
    if (!bl) borderless_leave();   /* first, so exclusive keeps the bordered window as the one to come back to */
    if (g_config.fullscreen && !bl) {
        if (!SDL_SetWindowFullscreenMode(g_window, excl ? &m : NULL)) host_log("display: %s\n", SDL_GetError());
        if (!SDL_SetWindowFullscreen(g_window, true)) host_log("display: fullscreen: %s\n", SDL_GetError());
    } else {   /* out of SDL's fullscreen, then no mode: the display has the desktop's mode back */
        if (!SDL_SetWindowFullscreen(g_window, false)) host_log("display: fullscreen: %s\n", SDL_GetError());
        if (!SDL_SetWindowFullscreenMode(g_window, NULL)) host_log("display: %s\n", SDL_GetError());
        SDL_SyncWindow(g_window);
    }
    if (bl) borderless_enter();
    {
        int x, y, w, h;
        char kind[64];
        SDL_GetWindowPosition(g_window, &x, &y);
        SDL_GetWindowSize(g_window, &w, &h);
        if (excl) snprintf(kind, sizeof(kind), tr("exclusive fullscreen %d x %d @ %.2f Hz"), m.w, m.h, m.refresh_rate);
        else snprintf(kind, sizeof(kind), "%s", !g_config.fullscreen ? "windowed" : bl ? "borderless window" : "borderless fullscreen");
        host_log("display: %s, window %d,%d %d x %d\n", kind, x, y, w, h);
    }
}
void settings_apply_window(void) { if (!g_config.fullscreen) SDL_SetWindowSize(g_window, g_config.window_w, g_config.window_h); }
static void apply_vsync(void) { SDL_GL_SetSwapInterval(g_config.vsync ? 1 : 0); }
/* Performance Graph (the new menu's DISPLAY > INFO; F1 keeps its Performance section): the profiler's panel on screen
   (overlay.cpp), measuring while it is shown. Not saved, as F1's Measure; the old menus do not list it */
static int perf_get(void) { return g_perf_graph; }
static void perf_set(int v) { g_perf_graph = v; prof_enabled = v; }
static int new_menu_only(void) { return g_new_menu; }
/* Menu Style (ini menu_style, and legacy_menu = 1 for Legacy, which old inis keep meaning): the menus switch on the title
   menu (menu_layout.h menu_choice_apply), not under the cursor; choosing it here also ends a --legacy-menu / --new-menu of
   this run. Redesigned (the game screens' mouse overlay, menu_glue.c) is listed and honoured only with --dev */
static int style_get(void)
{
    if (g_menu_cli == 0 || (g_menu_cli < 0 && (g_legacy_menu || g_menu_style == 0))) return 0;
    return g_menu_style == 2 && g_dev_tools ? 2 : 1;
}
static void style_set(int v) { g_menu_style = v; g_legacy_menu = v == 0; g_menu_cli = -1; }
static int style_count(void) { return g_dev_tools ? 3 : 2; }
static void apply_volume(void) { audio_apply_volumes(); }

/* ---------------------------------------------------------------- special values */
static const struct { int w, h; } sizes[] = { { 1280, 960 }, { 1440, 1080 }, { 1920, 1080 }, { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 } };
static int size_get(void)
{
    for (int i = 0; i < (int)SDL_arraysize(sizes); i++)
        if (sizes[i].w == g_config.window_w && sizes[i].h == g_config.window_h) return i;
    return -1;
}
static void size_set(int v) { if (v >= 0 && v < (int)SDL_arraysize(sizes)) { g_config.window_w = sizes[v].w; g_config.window_h = sizes[v].h; } }
static const char* size_name(int v, char* b, int n)
{
    if (v < 0) snprintf(b, n, "%d x %d", g_config.window_w, g_config.window_h);
    else snprintf(b, n, "%d x %d", sizes[v].w, sizes[v].h);
    return b;
}
static const char* interp_off(void) { return g_config.interpolate ? NULL : "Turn on Smoother Motion."; }
static const char* fullscreen_on(void) { return g_config.fullscreen ? "Only in windowed mode." : NULL; }
static const char* scale_set(void) { return g_config.scale ? "Set Internal Resolution to Auto." : NULL; }
/* the benchmark and Recommended Settings (pc/glue/bench_glue.c): screens at the title menu */
void bench_request(int what);
static void bench_run(void) { bench_request(1); }
static void rec_open(void) { bench_request(2); }
static const char* title_only(void) { return pc_in_game() ? "Only at the title screen." : g_coop.state != COOP_OFF ? "Not during a co-op session." : NULL; }
/* Display mode: windowed / borderless / exclusive over fullscreen + fullscreen_exclusive (F11 flips
   only the first, so it returns to the kind chosen last) */
static int dmode_get(void) { return !g_config.fullscreen ? 0 : g_config.fullscreen_exclusive ? 2 : 1; }
static void dmode_set(int v) { g_config.fullscreen = v > 0; if (v > 0) g_config.fullscreen_exclusive = v == 2; }
/* Fullscreen resolution: "Desktop", then the modes of the window's display (filled on the main
   thread, settings_display_modes; SDL's order: largest first, the highest refresh first) */
static struct { int w, h, hz; } fs_modes[128];
static int fs_n;
void settings_display_modes(void)
{
    int n = 0;
    SDL_DisplayMode** m = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(g_window), &n);
    fs_n = 0;   /* ponytail: the game thread's menu may read this while a display change refills it; one odd row name at worst */
    for (int i = 0; m && i < n && fs_n < (int)SDL_arraysize(fs_modes); i++) {
        int hz = (int)(m[i]->refresh_rate + 0.5f), dup = m[i]->pixel_density > 1.0f;
        for (int k = 0; k < fs_n; k++)   /* the same in another pixel format, or 59.94 next to 60 */
            dup |= fs_modes[k].w == m[i]->w && fs_modes[k].h == m[i]->h && fs_modes[k].hz == hz;
        if (dup) continue;
        fs_modes[fs_n].w = m[i]->w; fs_modes[fs_n].h = m[i]->h; fs_modes[fs_n].hz = hz;
        fs_n++;
    }
    SDL_free(m);
    if (bl_on) borderless_enter();   /* the borderless window moved (Win+Shift+arrow) or its desktop resized: cover that display */
}
static int fsres_n(void) { return fs_n + 1; }
static int fsres_get(void)
{
    if (!g_config.fullscreen_w) return 0;
    for (int i = 0; i < fs_n; i++)
        if (fs_modes[i].w == g_config.fullscreen_w && fs_modes[i].h == g_config.fullscreen_h && fs_modes[i].hz == g_config.fullscreen_hz) return i + 1;
    return -1;   /* not a mode of this display: SDL takes the closest */
}
static void fsres_set(int v)
{
    if (v <= 0 || v > fs_n) g_config.fullscreen_w = g_config.fullscreen_h = g_config.fullscreen_hz = 0;
    else { g_config.fullscreen_w = fs_modes[v - 1].w; g_config.fullscreen_h = fs_modes[v - 1].h; g_config.fullscreen_hz = fs_modes[v - 1].hz; }
}
static const char* fsres_name(int v, char* b, int n)
{
    if (v == 0) snprintf(b, n, tr("Desktop"));
    else if (v > 0 && v <= fs_n) snprintf(b, n, tr("%d x %d, %d Hz"), fs_modes[v - 1].w, fs_modes[v - 1].h, fs_modes[v - 1].hz);
    else snprintf(b, n, tr("%d x %d, %d Hz"), g_config.fullscreen_w, g_config.fullscreen_h, g_config.fullscreen_hz);
    return b;
}
static int exclusive_on(void) { return g_config.fullscreen && g_config.fullscreen_exclusive; }
static const char* scale_name(int v, char* b, int n)
{
    if (v) snprintf(b, n, "%dx (%d x %d)", v, 640 * v, 480 * v);   /* the 640 x 480 picture (DISP_HEIGHT), shown at 4:3 */
    else snprintf(b, n, tr("Auto (%gx)"), gs_wanted_scale());
    return b;
}
static const char* tenths(int v, char* b, int n) { snprintf(b, n, "%d.%d", v / 10, v % 10); return b; }
/* picture calibration (applied in gs_gl.c draw_display); the test pattern both menus show
   while a SET_CALIB row is chosen: squares on a black and on a white strip, the faint ones at the ends */
const unsigned char settings_calib[2][CALIB_STEPS] = { { 5, 10, 16, 24, 32 }, { 223, 231, 239, 245, 250 } };
static void picture_reset(void) { g_config.brightness = 0; g_config.contrast = 100; g_config.gamma = 10; settings_save_later(); }
/* Language: English and the installed languages (lang.h), in LANG_* order; Subtitles */
static int lang_n(void) { int n = 0; for (int l = 0; l < LANG_COUNT; l++) n += lang_installed(l); return n; }
static int lang_any(void) { return lang_n() > 1; }   /* the rows only with an imported language */
int settings_page_shown(int page) { return page != SP_LANG || lang_any(); }
static int voices_any(void) { for (int l = 1; l < LANG_COUNT; l++) if (lang_has_voices(l)) return 1; return 0; }   /* ... one with a sound of its own */
static int lang_at(int v) { for (int l = 0; l < LANG_COUNT; l++) if (lang_installed(l) && v-- == 0) return l; return LANG_EN; }
static int lang_get(void) { int v = 0; for (int l = 0; l < g_lang && l < LANG_COUNT; l++) v += lang_installed(l); return lang_installed(g_lang) ? v : 0; }
static void lang_set(int v) { g_lang = lang_at(v); }
static const char* lang_name(int v, char* b, int n) { snprintf(b, n, "%s", lang_names[lang_at(v)]); return b; }
static const char* lang_locked(void)
{
    if (lang_n() < 2) return "No other language is installed.";
    return pc_in_game() ? "Change it on the title screen." : NULL;
}
/* Subtitles: Off and the installed languages with subtitles, whatever the game's language (lang.h g_subtitles) */
static int subs_n(void) { int n = 1; for (int l = 0; l < LANG_COUNT; l++) n += lang_has_subtitles(l); return n; }
static int subs_at(int v) { for (int l = 0; l < LANG_COUNT; l++) if (lang_has_subtitles(l) && --v == 0) return l; return -1; }
static int subs_get(void) { int v = 1, s = lang_sub(); for (int l = 0; l < s; l++) v += lang_has_subtitles(l); return s < 0 ? 0 : v; }
static void subs_set(int v) { g_subtitles = subs_at(v) < 0 ? 0 : 2 + subs_at(v); }
static const char* subs_name(int v, char* b, int n) { snprintf(b, n, "%s", subs_at(v) < 0 ? tr("Off") : lang_names[subs_at(v)]); return b; }
static const char* subs_locked(void) { return subs_n() < 2 ? "No language with subtitles is installed." : NULL; }
static const char* rifle_locked(void) { return pack_behaviour(BH_RIFLE_STACK) ? "Required by BioRand." : NULL; }   /* (the only pack today: modpack.h) */
/* "Check For Updates" under RecompLauncher (net/update.h update_launcher): Off and locked; recvx.ini keeps the choice */
static int updates_get(void) { return update_launcher() ? UPD_SET_OFF : g_config.update_check; }
static const char* updates_locked(void) { return update_launcher() ? "RecompLauncher keeps this up to date." : NULL; }
/* "You appear as": positions in the menus' list (actors.c, without event doubles) */
static int chr_get(void) { int o = pc_biorand_appear(-1); return appear_pos(o >= 0 ? o : g_coop.chr); }   /* (BioRand's pick of this game shown) */
static void chr_set(int v) { g_coop.chr = appear_at(v); pc_biorand_appear_drop(); }
static const char* chr_name(int v, char* b, int n) { snprintf(b, n, "%s", tr(appear_name(appear_at(v)))); return b; }
/* "Per Character": Claire's and Chris's own (BioRand's picks of this game for them shown) */
static int per_on(void) { return g_appear_per; }
static int per_off(void) { return !g_appear_per; }
static int own_get(int c) { int o = pc_biorand_appear(c); return appear_pos(o >= 0 ? o : appear_choice(g_coop.chr, c)); }
static int claire_get(void) { return own_get(0); }
static int chris_get(void) { return own_get(1); }
static void claire_set(int v) { g_appear_own[0] = appear_at(v); pc_biorand_appear_drop(); }
static void chris_set(int v) { g_appear_own[1] = appear_at(v); pc_biorand_appear_drop(); }
/* saves: the memory card's copied into the native folder (as the first native start does) */
static void import_card(void) { save_import_card(); }
/* "Convert Disc Image to ISO": the game's disc a CHD (cdvd.c); the title opens the conversion (glue/chd_menu.c) */
static void chd_convert(void) { __atomic_store_n(&g_chd_iso.request, 1, __ATOMIC_RELEASE); }
static int chd_shown(void) { return cdvd_is_chd(); }
static const char* chd_locked(void) { return pc_in_game() ? "Only at the title screen." : g_coop.state != COOP_OFF ? "Not during a co-op session." : NULL; }
static const char* in_session(void) { return g_coop.state != COOP_OFF ? "Not during a co-op session." : NULL; }
/* at the title and in the lobby until the game starts; then enemies may run in either game (Shared Enemy Control) */
static const char* in_session_game(void) { return coop_session_game() ? "Not during a co-op session." : NULL; }

/* cheats (F2): the request bits are taken by the game thread at the frame hand-off */
static void heal(void) { __atomic_or_fetch(&g_cheat.request, CHEAT_HEAL, __ATOMIC_ACQ_REL); }
static void save_now(void) { __atomic_or_fetch(&g_cheat.request, CHEAT_SAVE, __ATOMIC_ACQ_REL); }   /* (cheat_glue.c refuses it where it cannot open) */
static void open_box(void) { __atomic_or_fetch(&g_cheat.request, CHEAT_BOX, __ATOMIC_ACQ_REL); }
static void load_now(void) { __atomic_or_fetch(&g_cheat.request, CHEAT_LOAD, __ATOMIC_ACQ_REL); }   /* (not in co-op: in_session) */
static void give(void) { if (g_cheat.give_id) __atomic_or_fetch(&g_cheat.request, CHEAT_GIVE, __ATOMIC_ACQ_REL); }
static void spawn(void) { __atomic_or_fetch(&g_cheat.request, CHEAT_SPAWN, __ATOMIC_ACQ_REL); }
static void teleport(void) { __atomic_or_fetch(&g_cheat.request, CHEAT_TELEPORT, __ATOMIC_ACQ_REL); }
static void here(void) { g_cheat.tp_stg = g_cheat.stg; g_cheat.tp_rom = g_cheat.rom; g_cheat.tp_pos = g_cheat.pos; }
/* teleport rows by name (pc/src/host/teleport.c); the plain numbers until the room list is read */
static const char* tp_stage_nm(int v, char* b, int n) { snprintf(b, n, "%s", tp_stage_name(v)); return b; }
static void tp_stage_set(int v)
{
    int k, f = tp_stage_first(v, &k);
    g_cheat.tp_stg = v;
    if (k) g_cheat.tp_rom = tp_room(f)->rom;
    g_cheat.tp_pos = 0;
}
static int tp_room_get(void)
{
    int k, f = tp_stage_first(g_cheat.tp_stg, &k), i = tp_find(g_cheat.tp_stg, g_cheat.tp_rom);
    return !k ? g_cheat.tp_rom : i >= 0 ? i - f : -1;
}
static void tp_room_set(int v)
{
    int k, f = tp_stage_first(g_cheat.tp_stg, &k);
    g_cheat.tp_rom = k ? tp_room(f + v)->rom : v;
    g_cheat.tp_pos = 0;
}
static int tp_room_n(void) { int k; tp_stage_first(g_cheat.tp_stg, &k); return k ? k : 100; }
/* the value field is narrow: room names without their area ("Prison: "), which the location row
   shows ("Cutscene: " stays). area_len: the length of s's area prefix, 0 if none */
static int area_len(const char* s) { const char* c = strstr(s, ": "); return c && strncmp(s, "Cutscene", 8) ? (int)(c - s) + 2 : 0; }
static void cut(char* s, int k) { memmove(s, s + k, strlen(s + k) + 1); }
static const char* tp_room_nm(int v, char* b, int n)
{
    int k, f = tp_stage_first(g_cheat.tp_stg, &k);
    if (k && v >= 0 && v < k) { cut(b, area_len(tp_room_name(f + v, 0, b, n))); return b; }
    snprintf(b, n, "%d%s", g_cheat.tp_rom, tp_reading() ? tr(" (loading...)") : "");
    return b;
}
static int tp_pos_n(void) { int i = tp_find(g_cheat.tp_stg, g_cheat.tp_rom); return i >= 0 ? tp_entries(i) : 32; }
static const char* tp_pos_nm(int v, char* b, int n)
{
    int i = tp_find(g_cheat.tp_stg, g_cheat.tp_rom);
    if (i >= 0) {   /* "Entry 1: from Prison: Graveyard": the area left out when a room of this location has it */
        char room[96], *from = strstr(tp_entry_name(i, v, b, n), "from ");
        int k, f = tp_stage_first(g_cheat.tp_stg, &k), a = from ? area_len(from + 5) : 0;
        for (int j = 0; a && j < k; j++)
            if (!strncmp(tp_room_name(f + j, 0, room, sizeof(room)), from + 5, a)) { cut(from + 5, a); break; }
        return b;
    }
    snprintf(b, n, "%d", v);
    return b;
}
static int item_get(void) { return g_cheat.give_id; }
static void item_set(int v)   /* on to the next id with a name, in the direction of the step */
{
    int dir = v < g_cheat.give_id ? -1 : 1;
    for (int i = 0; i < CHEAT_ITEMS && !g_cheat.names[v][0]; i++) v = v + dir < 1 ? CHEAT_ITEMS - 1 : v + dir >= CHEAT_ITEMS ? 1 : v + dir;
    g_cheat.give_id = v;
}
static const char* item_name(int v, char* b, int n)
{
    snprintf(b, n, "%d %s", v, v > 0 && v < CHEAT_ITEMS && g_cheat.names[v][0] ? g_cheat.names[v] : "-");
    return b;
}
static int spawn_get(void) { return g_cheat.spawn_idx; }
static void spawn_set(int v) { g_cheat.spawn_idx = v; }
static const char* spawn_nm(int v, char* b, int n) { snprintf(b, n, "%s", spawn_name(v)); return b; }

static const char* const onoff_auto[] = { "Auto", "Off", "On" };
static const char* const display_modes[] = { "Windowed", "Borderless Fullscreen", "Exclusive Fullscreen" };
static const char* const modes3[] = { "Original (4:3)", "Full Width", "Off" };
static const char* const fps_limits[] = { "Display Rate", "30", "60", "90", "120", "144" };   /* render.c present_hz */
static const char* const aspects[] = { "Original (4:3)", "Stretch", "Widescreen" };
static const char* const save_systems[] = { "Separate Files", "Memory Card" };
static const char* const loots[] = { "Shared", "Individual" };
static const char* const gameovers[] = { "Each Player", "Both" };
static const char* const detectors[] = { "Original", "Skipped" };
static const char* const conns[] = { "Automatic", "Direct", "Server Relay" };
static const char* const servers[] = { "EU", "US", "Custom", "None (Direct Only)" };   /* COOP_SRV_* */
static void server_set(int v) { g_coop.server_choice = v; coop_server_apply(&g_coop); }   /* (the next session uses it) */
static const char* const atmos_names[] = { "Original", "Smooth" };
static const char* const free_cam_names[] = { "Behind Character", "Free Camera" };
static const char* const camera_modes[] = { "Fixed", "Over Shoulder", "First Person" };
/* "Camera Mode" (tps.h): third person on or off (ini tps), and which of its cameras (ini tps_first_person); Fixed keeps
   the last one for F5 and the pause menu's next step */
int tps_camera_mode(void) { return g_tps.on ? 1 + !!g_tps.fp : 0; }
void tps_set_camera_mode(int m)
{
    if (m > 0) g_tps.fp = m == 2;
    g_tps.on = m > 0;
}
static const char* const fixed_cam_names[] = { "Classic", "Modern", "Combined" };
static const char* const tps_pad_names[] = { "Classic", "Modern" };
static const char* const noclips[] = { "Off", "Walls", "Walls and Flight" };
static const char* const button_icon_names[] = { "Automatic", "Xbox", "PlayStation", "Switch", "Keyboard and Mouse" };
static const char* const sources[] = { "Auto", "Keyboard and Mouse", "Gamepad Only" };
static const char* const touch_modes[] = { "Off", "Auto", "On" };
static const char* const touch_sticks[] = { "Floating", "Fixed" };
static const char* const touch_aims[] = { "Hold", "Toggle" };
static const char* const touch_styles[] = { "Filled", "Outline" };
static const char* const extras[ENEMY_EXTRA_MAX + 1] = { "Off", "Up to 1", "Up to 2", "Up to 3", "Up to 4", "Up to 5", "Up to 6", "Up to 7", "Up to 8" };
static const char* const varieties[] = { "Mild", "Wild", "Custom" };
static const char* const types_names[ENEMY_TYPES_MAX + 1] = { "No Limit", "1", "2", "3", "4", "5", "6", "7", "8" };
/* Enemy Selection: Wild or Mild also presets "Custom"'s rates, so Custom starts from the last one picked */
static void variety_set(int v)
{
    if (v < 2) enemy_rate_preset(g_enemy_opts.rate, v);
    g_enemy_opts.variety = v;
}
static const char* const cast_pools[] = { "Cutscene Models", "All Models", "Custom" };
static const char* const cast_assigns[] = { "Per Character", "Per Cutscene" };
static const char* const cast_enemies[] = { "Same as Cast", "All Enemies", "Custom", "Off" };   /* cast.h CAST_ENEMY_* */
static const char* const model_modes[] = { "Same for Both", "Per Character" };
static const EnemyOpts* opts_now(void) { return brn_playing() ? enemy_opts() : &g_enemy_opts; }   /* (a native BioRand run decides some) */
static int cast_on(void) { return opts_now()->cast != 0; }
static int voices_on(void) { return opts_now()->voices != 0; }

#define V(x) ((int*)&(x))
const Setting g_settings[] = {
    { SP_DISPLAY, "Display Mode", NULL, 0, 2, 1, display_modes, .get = dmode_get, .set = dmode_set, .apply = settings_apply_display, .group = "WINDOW",
      .help = "Choose windowed, borderless or exclusive fullscreen. Press F11 to switch to windowed and back." },
    { SP_DISPLAY, "Fullscreen Resolution", NULL, 0, 0, 1, .get = fsres_get, .set = fsres_set, .name = fsres_name, .count = fsres_n, .shown = exclusive_on, .apply = settings_apply_display,
      .help = "Set the resolution and refresh rate for exclusive fullscreen. Desktop uses your desktop settings." },
    { SP_DISPLAY, "Window Size", NULL, 0, 5, 1, .get = size_get, .set = size_set, .name = size_name, .locked = fullscreen_on, .apply = settings_apply_window },
    { SP_DISPLAY, "VSync", V(g_config.vsync), 0, 1, 1, .apply = apply_vsync },
    { SP_DISPLAY, "Frame Rate Limit", V(g_config.fps_limit), 0, 5, 1, fps_limits, .help = "Limit the displayed frame rate. Game speed stays the same." },
    { SP_DISPLAY, "Show Frame Rate", V(g_config.show_fps), 0, 1, 1 },
    { SP_DISPLAY, "Performance Graph", NULL, 0, 1, 1, .get = perf_get, .set = perf_set, .shown = new_menu_only,
      .help = "A graph of the time each frame takes, and what it is spent on, in the top right corner." },
    { SP_DISPLAY, "Aspect Ratio", V(g_config.aspect), 0, 2, 1, aspects, .help = "Widescreen shows more at the sides. Menus and 2D artwork stay centered at 4:3.", .group = "PICTURE" },
    { SP_DISPLAY, "Internal Resolution", V(g_config.scale), 0, 8, 1, .name = scale_name, .help = "Set how sharply the game is drawn. Auto adjusts to your window size." },
    { SP_DISPLAY, "Dynamic Resolution", V(g_config.dyn_res), 0, 1, 1, .locked = scale_set,
      .help = "Lower the internal resolution while the graphics card cannot keep up, and raise it again when it can. Only with Internal Resolution Auto." },
    { SP_DISPLAY, "Anti-Aliasing", V(g_config.anti_aliasing), 0, 2, 1, (const char* const[]){ "Off", "FXAA", "SMAA" },
      .help = "Smooth the jagged edges of 3D scenes. Text and menus stay sharp. SMAA keeps more detail than FXAA. Requires Hardware 3D Rendering." },
    { SP_DISPLAY, "Dithering", V(g_config.dithering), 0, 2, 1, (const char* const[]){ "Off", "On", "Deband" },
      .help = "Reduce color banding in dark areas, fog and light gradients of 3D scenes. Deband also smooths steps in the textures. Text and menus stay unchanged. Requires Hardware 3D Rendering." },
    { SP_DISPLAY, "Smoother Motion", V(g_config.interpolate), 0, 1, 1, .help = "Smooth motion between game frames. Adds a small input delay." },
    { SP_DISPLAY, "Smoother Motion Rate", V(g_config.interp_rate), 0, 1, 1, (const char* const[]){ "60 FPS", "Display Rate" }, .locked = interp_off,
      .help = "60 FPS shows a new image about 60 times a second (every second refresh at 120 Hz) and needs less graphics power. Display Rate shows one every refresh." },
    { SP_DISPLAY, "Adaptive Smoother Motion", V(g_config.interp_adaptive), 0, 1, 1, .locked = interp_off,
      .help = "Show fewer in-between images, evenly spaced, while the graphics card cannot make them in time. More come back when it can." },
    { SP_DISPLAY, "Smooth Menus", V(g_config.menu_smooth), 0, 1, 1, .locked = interp_off,
      .help = "Smooth menu movement and improve menu response. Off keeps the original menu frame rate." },
    { SP_DISPLAY, "Motion Trails", V(g_config.frame_blend), -1, 1, 1, onoff_auto, .help = "Add the original motion trails. Auto turns them off when Smoother Motion is on." },
    { SP_DISPLAY, "Item Glint", V(g_config.item_glint), 0, 1, 1, (const char* const[]){ "Original", "Brighter" },
      .help = "Make items on the floor glint twice as often, so they are easier to spot. Original keeps the original glint." },
    { SP_DISPLAY, "Cutscene Bars", V(g_config.cinema_bars), 0, 2, 1, modes3, .help = "Keep cutscene bars at 4:3, extend them across the screen, or hide them. Fades always fill the screen.", .group = "WIDESCREEN" },
    { SP_DISPLAY, "Camera Vignette", V(g_config.screen_filter), 0, 2, 1, modes3, .help = "Keep darkened camera edges at 4:3, extend them across the screen, or hide them." },
    { SP_DISPLAY, "Screen Effects", V(g_config.screen_effects), 0, 2, 1, modes3, .help = "Keep overlays at 4:3, extend them, or hide them. The oil pressure puzzle remains visible." },
    { SP_DISPLAY, "Movie Zoom", V(g_config.movie_zoom), 0, 1, 1, .help = "Enlarge movies to reduce black bars in widescreen without stretching the picture." },
    { SP_DISPLAY, "Fog Intensity", V(g_config.fog_intensity), 0, 100, 5, .fmt = "%d%%", .group = "FOG AND PICTURE",
      .help = "Reduce fog to see farther, including in dark rooms. 100% keeps the original fog; 0% removes it." },
    { SP_DISPLAY, "Brightness", V(g_config.brightness), -50, 50, 1, .fmt = "%+d", .flags = SET_CALIB,
      .help = "Adjust dark areas. The left square on the black strip should be barely visible." },
    { SP_DISPLAY, "Contrast", V(g_config.contrast), 50, 150, 1, .fmt = "%d%%", .flags = SET_CALIB,
      .help = "Adjust the difference between light and dark. The right square on the white strip should be barely visible." },
    { SP_DISPLAY, "Gamma", V(g_config.gamma), 5, 20, 1, .name = tenths, .flags = SET_CALIB,
      .help = "Brighten or darken midtones while keeping black and white unchanged." },
    { SP_DISPLAY, "Reset Picture Calibration", NULL, .flags = SET_ACTION | SET_NOW, .apply = picture_reset,
      .help = "Restore the original brightness, contrast and gamma." },
    { SP_DISPLAY, "Hardware 3D Rendering", V(g_config.native_3d), 0, 1, 1, .help = "Use hardware rendering for 3D models.", .group = "RENDERER" },
    { SP_DISPLAY, "Texture Caching", V(g_config.native_tex), 0, 1, 1, .help = "Reuse textures already loaded by your graphics card." },
    { SP_DISPLAY, "Hide Edge Models", V(g_config.model_cull), 0, 1, 1, .help = "Hide models near screen edges, as in the original; Off keeps them visible. No effect in third person." },
    { SP_DISPLAY, "HD Textures", V(g_config.hd_textures), 0, 1, 1, .flags = SET_RESTART,
      .help = "Use installed high-resolution textures. Off uses the original textures." },
    { SP_DISPLAY, "HD Font", V(g_config.hd_textures_font), 0, 1, 1,
      .help = "Use the texture pack's font. Applies to text loaded after this change." },
    { SP_DISPLAY, "HD Menus", V(g_config.hd_textures_ui), 0, 1, 1,
      .help = "Allow redesigned menus and artwork from the texture pack. Off keeps replacements faithful to the original." },
    { SP_DISPLAY, "Recommended Settings", NULL, .flags = SET_ACTION, .apply = rec_open, .locked = title_only, .group = "PERFORMANCE",
      .help = "Measure your graphics card and show the graphics settings it runs smoothly. Nothing changes until you confirm." },
    { SP_DISPLAY, "Run Benchmark", NULL, .flags = SET_ACTION, .apply = bench_run, .locked = title_only,
      .help = "Visit demanding rooms with your current settings for about 3 minutes and save a report for bug reports. Your saves and settings stay unchanged." },

    { SP_GAMEPLAY, "Skip Intro", V(g_config.skip_intro), 0, 1, 1, .flags = SET_RESTART, .group = "GENERAL", .help = "Go straight to the title screen. Off lets you skip each logo and movie with a button press." },
    { SP_GAMEPLAY, "Check For Updates", V(g_config.update_check), 0, 2, 1, (const char* const[]){ "Off", "Ask to Install", "Notify Only" }, .apply = update_start,
      .get = updates_get, .locked = updates_locked,
      .help = "Check for a newer game version at startup. Ask to Install offers to download and install it on the title screen; Notify Only just shows it there." },
    { SP_GAMEPLAY, "Menu Style", NULL, 0, 2, 1, (const char* const[]){ "Legacy", "Standard", "Redesigned" }, .get = style_get, .set = style_set,
      .count = style_count,
      .help = "Legacy: the previous menus (OPTION with ENHANCED SETTINGS, the old multiplayer lobby and BIORAND screen). Changes when you are back on the title screen." },
    { SP_GAMEPLAY, "Skip Door Animations", V(g_config.skip_doors), 0, 2, 1, (const char* const[]){ "Off", "Instant", "Skippable" },
      .help = "Choose full transitions, instant loading, or animations you can skip with any key or button." },
    { SP_GAMEPLAY, "Fast Loading", V(g_config.fast_loading), 0, 1, 1,
      .help = "Shorten loading waits. Each co-op player chooses separately." },
    { SP_GAMEPLAY, "Battle Game Unlocked", V(g_config.battle_unlocked), 0, 1, 1,
      .help = "Unlock Battle Game and all five characters without completing the story." },
    { SP_GAMEPLAY, "Difficulty Select", V(g_config.difficulty_select), 0, 1, 1,
      .help = "Choose Normal, Easy or Very Easy when starting a new game. Off always starts on Normal." },
    { SP_GAMEPLAY, "Quick Knife", V(g_config.quick_knife), 0, 1, 1,
      .help = "Hold Quick Knife to draw your knife. Release it to return to your previous weapon." },
    { SP_GAMEPLAY, "Auto-climb Stairs", V(g_config.auto_stairs), 0, 1, 1,
      .help = "Climb stairs by moving into them. Ledges, doors and items still need the action button." },
    { SP_GAMEPLAY, "Aim Scoped Weapons Normally", V(g_tps.scope_normal), 0, 1, 1, .help = "Aim and fire the sniper rifle and the linear launcher like other weapons, with auto-aim in the fixed cameras, instead of through the scope." },
    { SP_GAMEPLAY, "Zombie Decapitation", V(g_config.head_blowoff), 0, 1, 1, .help = "Allow zombie heads to burst." },
    { SP_GAMEPLAY, "Stack Rifle Ammo", V(g_config.rifle_stack), 0, 1, 1, .locked = rifle_locked,
      .help = "Combine rifle and assault rifle ammo in your inventory. Off keeps each pickup separate." },
    { SP_GAMEPLAY, "Convert Disc Image to ISO", NULL, .flags = SET_ACTION, .apply = chd_convert, .shown = chd_shown, .locked = chd_locked,
      .group = "DISC IMAGE", .help = "Write the CHD disc image as an ISO into the game's data folder and play from the ISO from the next start. Loading from a CHD is slower and can lead to reading issues." },
    { SP_GAMEPLAY, "Save System", V(g_config.save_system), 0, 1, 1, save_systems,
      .help = "Separate Files allows unlimited saves; Memory Card uses the original 15 saves. Applies next time you save.", .group = "SAVES" },
    { SP_GAMEPLAY, "Import Memory Card Saves", NULL, .flags = SET_ACTION, .apply = import_card,
      .help = "Copy memory card saves to separate files. Existing copies are skipped; the card keeps its saves." },
    { SP_GAMEPLAY, "Free Typewriter Saves", V(g_config.no_ink_ribbon), 0, 1, 1,
      .help = "Save at typewriters without using ink ribbons. In co-op, the host decides." },
    { SP_GAMEPLAY, "Extra Item Boxes and Herbs", V(g_config.extra_objects), 0, 1, 1, .group = "ITEMS",
      .help = "Add item boxes and blue herb planters to some rooms. Useful with the randomizers. In co-op, the host decides." },
    { SP_GAMEPLAY, "Show Randomized Item Models", V(g_config.item_models), 0, 1, 1,
      .help = "In BioRand games, show each randomized item as the item you will get, where the game has a model for it. From the next room." },
    { SP_GAMEPLAY, "Extra Enemies", V(g_enemy_opts.extra), 0, ENEMY_EXTRA_MAX, 1, extras, .help = "Add 0 to this many enemies (random) to rooms with enemies, not save or boss rooms, where the player can walk and away from the doors. Killed ones stay dead. From the next room. In co-op, the host decides.", .group = "ENEMIES" },
    { SP_GAMEPLAY, "Rearranged Enemies", V(g_enemy_opts.place), 0, 1, 1, .help = "Move roaming enemies to new starting positions; story and boss enemies stay. Applies next room." },
    { SP_GAMEPLAY, "Enemy Randomizer", V(g_enemy_opts.rand), 0, 1, 1, .help = "Replace enemies with other types that fit the room; bosses stay. Applies next room." },
    { SP_GAMEPLAY, "Enemy Selection", V(g_enemy_opts.variety), 0, 2, 1, varieties, .set = variety_set,
      .help = "Mild uses two common types per room; Wild adds variety, including Tyrants and bats. Custom uses your rate for each type. Applies next room." },
    { SP_GAMEPLAY, "Types per Room", V(g_enemy_opts.types), 0, ENEMY_TYPES_MAX, 1, types_names,
      .help = "Wild and Custom aim for this many enemy types in each room as far as its enemies allow, and extra enemies can add types. Mild only stays under it. Applies next room." },
    { SP_GAMEPLAY, "Randomize Event Enemies", V(g_enemy_opts.events), 0, 1, 1,
      .help = "Change event enemies too; those needed for scenes only change appearance. Applies next room." },
    { SP_GAMEPLAY, "Enemy Seed", V(g_enemy_opts.seed), 0, 99999, 1, .fmt = "%d", .help = "Use the same seed for repeatable enemy and cast choices. In co-op, both players use the host's seed." },
    { SP_GAMEPLAY, "Break Free Pushes Enemies", V(g_config.break_free), 0, 2, 1, (const char* const[]){ "Off", "Auto", "On" },
      .help = "Breaking free from a grab pushes back every enemy close by. Auto: only with the Enemy Randomizer or Extra Enemies on. In co-op, the host decides." },
    { SP_GAMEPLAY, "Randomize Cutscene Cast", V(g_enemy_opts.cast), 0, 1, 1, .group = "CUTSCENE CAST",
      .help = "Change story characters' appearance in cutscenes using the enemy seed. Applies next room." },
    { SP_GAMEPLAY, "Model Selection", V(g_enemy_opts.cast_all), 0, 2, 1, cast_pools, .shown = cast_on,
      .help = "Cutscene Models have animated faces. All Models includes creatures and others with still faces. Custom uses only the models you check." },
    { SP_GAMEPLAY, "Enemy Models", V(g_enemy_opts.cast_enemy), 0, 3, 1, cast_enemies, .shown = cast_on,
      .help = "What monsters seen only in cutscenes become. All Enemies and Custom use only enemies, Same as Cast uses the Model Selection, Off keeps them as they are." },
    { SP_GAMEPLAY, "Model Assignment", V(g_enemy_opts.cast_assign), 0, 1, 1, cast_assigns, .shown = cast_on,
      .help = "Keep one model for each character, or choose again for each cutscene room. The seed fixes the choices." },
    { SP_GAMEPLAY, "Randomize Voice Lines", V(g_enemy_opts.voices), 0, 1, 1,   /* (cast.h; also for "Character Model" with the cast off) */
      .help = "Characters shown as another story character say random lines of that character, with matching mouth movements. In co-op, the host decides." },
    { SP_GAMEPLAY, "Talking Mouths", V(g_voice_mouths), 0, 1, 1, .shown = voices_on,   /* (cast.h; each screen's own: only the faces) */
      .help = "With Randomize Voice Lines on, new lines also move the speaker's mouth where the original line did not, when it is clear who speaks." },

    { SP_LANG, "Language", NULL, 0, 0, 1, .get = lang_get, .set = lang_set, .name = lang_name, .count = lang_n, .locked = lang_locked, .shown = lang_any,
      .help = "The game's text. Applies from the next screen." },
    { SP_LANG, "Subtitles", NULL, 0, 0, 1, .get = subs_get, .set = subs_set, .name = subs_name, .count = subs_n, .locked = subs_locked, .shown = lang_any,
      .help = "Cutscene subtitles in this language, also with the game in another one." },
    { SP_LANG, "Translated Pictures", V(g_lang_pictures), 0, 1, 1, .shown = lang_any,
      .help = "Pictures with writing in the language (menus, maps, labels). Off shows the English ones, which an HD texture pack can replace." },
    { SP_LANG, "Translated Title Call", V(g_lang_voices), 0, 1, 1, .shown = voices_any,
      .help = "Voice recordings in the language where its disc has them (the title screen's call). Off plays the original ones." },
    { SP_LANG, "Translated Overlay Windows", V(g_tr_overlay), 0, 1, 1, .shown = lang_any,
      .help = "Show the F1, F2, F3 and F9 windows in the game's language. Off keeps them in English." },

    { SP_CONTROLS, "Touch Controls", V(g_touch.mode), 0, 2, 1, touch_modes, .shown = touch_available,
      .help = "The on-screen pad. Auto hides it while a controller is used and shows it again when you touch the screen." },
    { SP_CONTROLS, "Touch Controls Size", V(g_touch.size), 50, 130, 10, .fmt = "%d%%", .shown = touch_available,
      .help = "The size of the on-screen pad." },
    { SP_CONTROLS, "Touch Controls Opacity", V(g_touch.opacity), 5, 100, 5, .fmt = "%d%%", .shown = touch_available,
      .help = "How visible the on-screen pad is." },
    { SP_CONTROLS, "Touch Controls Style", V(g_touch.style), 0, 1, 1, touch_styles, .shown = touch_available,
      .help = "Filled draws the on-screen buttons with a grey body. Outline draws only their border and symbol." },
    { SP_CONTROLS, "Touch Stick", V(g_touch.stick), 0, 1, 1, touch_sticks, .shown = touch_available,
      .help = "Floating puts the stick where your thumb lands on the left side. Fixed keeps it in its corner." },
    { SP_CONTROLS, "Touch Aim", V(g_touch.aim), 0, 1, 1, touch_aims, .shown = touch_available,
      .help = "Toggle: tap the aim button or Quick Knife to keep aiming, tap it again or press Run to stop. Hold: aim only while you hold it." },
    { SP_CONTROLS, "Touch Look Sensitivity", V(g_touch.look), 10, 300, 10, .fmt = "%d%%", .shown = touch_available,
      .help = "How fast dragging on the right side turns the third-person and first-person camera." },
    { SP_CONTROLS, "Touch Vibration", V(g_touch.vibrate), 0, 1, 1, .shown = touch_available,
      .help = "A short vibration when you press an on-screen button." },
    { SP_CONTROLS, "Edit Touch Layout", NULL, .flags = SET_ACTION | SET_NOW, .apply = touch_edit_begin, .shown = touch_available,
      .help = "Move, resize or hide each on-screen control: drag it, pinch it or use - and +. DONE keeps the layout." },
    { SP_CONTROLS, "Input Devices", V(g_input_source), 0, 2, 1, sources, .apply = bind_apply_source,
      .help = "Choose active devices. Gamepad Only works in the background for local co-op; hotkeys still work." },
    { SP_CONTROLS, "Gamepad", V(g_input_pad), 0, 4, 1, .name = bind_pad_choice,
      .help = "Any uses the first connected gamepad. Choose a player number for each window in local co-op." },
    { SP_CONTROLS, "Vibration Strength", V(g_config.rumble), 0, 100, 10, .fmt = "%d%%",
      .help = "Adjust vibration strength. Turn vibration on or off in OPTION > VIBRATION." },
    { SP_CONTROLS, "Mouse In Menus", V(g_menu_mouse.on), 0, 1, 1, .help = "Point and left-click to select in menus. Right-click to go back." },
    { SP_CONTROLS, "Button Icons", V(g_button_icons), 0, 4, 1, button_icon_names, .shown = new_menu_only,
      .help = "The buttons shown in menus. Automatic follows your controller, or the keyboard when you use it. Keyboard and Mouse always shows keys." },
    { SP_CONTROLS, "Fixed Camera Controls", V(g_modern_on), 0, 2, 1, fixed_cam_names,
      .help = "Modern follows screen direction. Combined uses Modern movement with Classic gamepad D-pad controls." },
    { SP_CONTROLS, "Move While Aiming (Fixed Cameras)", V(g_tps.aim_walk_fixed), 0, 1, 1, .help = "Walk slowly while aiming, attacking or reloading with the fixed cameras. Classic controls walk forward and back, Modern towards the direction held. Hold Run to turn and aim up or down." },
    { SP_CONTROLS, "Weapon Shortcuts", V(g_config.weapon_shortcuts), 0, 1, 1,
      .help = "Equip weapons with 1-8, or hold Weapon Shortcuts and press the D-pad. Assign them in the inventory." },

    { SP_TPS, "Camera Mode", V(g_tps.on), 0, 2, 1, camera_modes, .get = tps_camera_mode, .set = tps_set_camera_mode, .group = "CAMERA",
      .help = "Fixed keeps the original cameras. Over Shoulder and First Person give a controllable camera and free aim; events, doors and menus keep their original cameras. Also F5 and the pause menu." },
    { SP_TPS, "Mouse Camera Style", V(g_tps.free_cam), 0, 1, 1, free_cam_names,
      .help = "Behind Character turns you with the mouse. Free Camera lets the camera turn independently." },
    { SP_TPS, "Field Of View", V(g_tps.fov), 40, 120, 5, .fmt = "%d degrees", .help = "Set the horizontal view at 4:3. Widescreen shows more at the sides." },
    { SP_TPS, "Aiming Field of View", V(g_tps.aim_fov), 30, 120, 5, .fmt = "%d degrees" },
    { SP_TPS, "First Person Field of View", V(g_tps.fp_fov), 60, 120, 5, .fmt = "%d degrees",
      .help = "The first-person view at 4:3. Aiming zooms in as much as the third-person Aiming Field of View does." },
    { SP_TPS, "First Person HUD", V(g_tps.fp_hud), 0, 2, 1, (const char* const[]){ "On", "Off", "Minimal" },
      .help = "The HUD in first person: On shows it in the HUD Style, Minimal as a health bar with the ammo counts, Off hides it. The crosshair is its own setting." },
    { SP_TPS, "First Person Body", V(g_tps.fp_body), 0, 1, 1,
      .help = "Your body, arms and legs in first person, without the head: look down to see them. Off shows only the weapon while it is up." },
    { SP_TPS, "Camera Distance", V(g_tps.dist), 0, 400, 5, .name = tenths },
    { SP_TPS, "Aiming Camera Distance", V(g_tps.aim_dist), 0, 400, 5, .name = tenths },
    { SP_TPS, "Camera Height", V(g_tps.height), 0, 300, 5, .name = tenths },
    { SP_TPS, "Shoulder Offset", V(g_tps.shoulder), 0, 150, 5, .name = tenths },
    { SP_TPS, "Left Shoulder", V(g_tps.left), 0, 1, 1 },
    { SP_TPS, "HUD", V(g_tps.hud), 0, 2, 1, (const char* const[]){ "Auto", "On", "Off" },
      .help = "Show health, the equipped weapon and its ammo in a corner. Auto shows them only with the over-the-shoulder camera." },
    { SP_TPS, "HUD Position", V(g_tps.hud_side), 0, 2, 1, (const char* const[]){ "Follow Shoulder", "Left", "Right" },
      .help = "Follow Shoulder places the HUD on the camera's shoulder side, or on the right with fixed cameras." },
    { SP_TPS, "HUD Style", V(g_tps.hud_style), 0, 1, 1, (const char* const[]){ "Weapon Circle", "Minimal" },
      .help = "Weapon Circle shows the weapon in a circle with a health arc. Minimal shows a health bar with the ammo counts." },
    { SP_TPS, "Lighting and Fog", V(g_tps.atmos), 0, 1, 1, atmos_names,
      .help = "Smooth fades lighting, fog and camera shading between views. Original changes them with each fixed camera." },
    { SP_TPS, "Horizontal Mouse Sensitivity", V(g_tps.sens_x), 5, 400, 5, .fmt = "%d%%", .group = "MOUSE AND AIM" },
    { SP_TPS, "Vertical Mouse Sensitivity", V(g_tps.sens_y), 5, 400, 5, .fmt = "%d%%" },
    { SP_TPS, "Aiming Sensitivity", V(g_tps.aim_sens), 10, 200, 5, .fmt = "%d%%", .help = "Adjust mouse sensitivity while aiming, relative to normal sensitivity." },
    { SP_TPS, "Invert Mouse Y", V(g_tps.invert_y), 0, 1, 1 },
    { SP_TPS, "Crosshair", V(g_tps.crosshair), 0, 1, 1 },
    { SP_TPS, "Aim Assist", V(g_tps.auto_aim), 0, 1, 1, .help = "Use lock-on aim. Modern gamepad controls use gentle aim assistance instead. Off gives full free aim." },
    { SP_TPS, "Precise Shots", V(g_tps.precise), 0, 1, 1,
      .help = "Shots must hit the enemy's body. Headshots deal more damage; zombie heads only burst on a headshot." },
    { SP_TPS, "Locational Hit Reactions", V(g_tps.hit_react), 0, 1, 1,
      .help = "Zombies flinch where a shot lands: the head snaps back, an arm jerks or a leg buckles. Damage and timing stay the same." },
    { SP_TPS, "Headshots & Piercing", V(g_tps.headshots), 0, 1, 1,
      .help = "Rifle headshots deal extra damage, a killing headshot from a powerful gun bursts a zombie's head, and sniper rifle shots go through enemies. In co-op, the host decides." },
    { SP_TPS, "Move While Aiming", V(g_tps.aim_walk), 0, 1, 1, .help = "Walk slowly while aiming, attacking or reloading instead of standing still." },
    { SP_TPS, "Gamepad Controls", V(g_tps.pad_modern), 0, 1, 1, tps_pad_names, .group = "GAMEPAD",
      .help = "Modern uses the left stick to move and the right to look and aim. Classic uses tank controls." },
    { SP_TPS, "Gamepad Camera Style", V(g_tps.pad_free_cam), 0, 1, 1, free_cam_names,
      .help = "Behind Character turns you with the sticks and keeps the camera behind you. Free Camera lets the right stick turn the camera independently. Modern controls only." },
    { SP_TPS, "Horizontal Camera Speed", V(g_tps.pad_sens_x), 10, 300, 5, .fmt = "%d%%", .help = "Set horizontal camera speed. At 100%, a full stick turn covers 180 degrees per second." },
    { SP_TPS, "Vertical Camera Speed", V(g_tps.pad_sens_y), 10, 300, 5, .fmt = "%d%%" },
    { SP_TPS, "Stick Aiming Speed", V(g_tps.pad_aim_sens), 10, 200, 5, .fmt = "%d%%", .help = "Adjust right stick speed while aiming, relative to normal camera speed." },
    { SP_TPS, "Invert Stick Y", V(g_tps.pad_invert_y), 0, 1, 1 },
    { SP_TPS, "Movement Dead Zone", V(g_tps.pad_dead_move), 0, 50, 5, .fmt = "%d%%" },
    { SP_TPS, "Camera Dead Zone", V(g_tps.pad_dead_look), 0, 50, 5, .fmt = "%d%%" },

    { SP_AUDIO, "Music And Voice", V(g_config.music_volume), 0, 100, 5, .fmt = "%d%%", .apply = apply_volume },
    { SP_AUDIO, "Sound Effects", V(g_config.sfx_volume), 0, 100, 5, .fmt = "%d%%", .apply = apply_volume },

    { SP_APPEAR, "Character Models", V(g_appear_per), 0, 1, 1, model_modes,
      .help = "Same for Both uses one model for the character you play. Per Character chooses one for Claire and one for Chris; Steve and Wesker look like themselves." },
    { SP_APPEAR, "Character Model", NULL, 0, 0, 1, .get = chr_get, .set = chr_set, .name = chr_name, .count = appear_count, .shown = per_off, .help = "Choose your character's appearance. Your co-op partner sees it too." },
    { SP_APPEAR, "Claire's Model", NULL, 0, 0, 1, .get = claire_get, .set = claire_set, .name = chr_name, .count = appear_count, .shown = per_on,
      .help = "Choose Claire's appearance, also in cutscenes of Chris's part. Your co-op partner sees it while you play her." },
    { SP_APPEAR, "Chris's Model", NULL, 0, 0, 1, .get = chris_get, .set = chris_set, .name = chr_name, .count = appear_count, .shown = per_on,
      .help = "Choose Chris's appearance, also in cutscenes of Claire's part. Your co-op partner sees it while you play him." },
    { SP_APPEAR, "Match Model Animations", V(g_appear_anim), 0, 1, 1, .help = "Use Chris's movements for male models and Claire's for female models." },
    { SP_APPEAR, "Custom Cutscene Model", V(g_appear_cutscene), 0, 1, 1, .help = "Use your chosen model in cutscenes. Off shows the original story character." },
    { SP_APPEAR, "Animated Faces (Experimental)", V(g_appear_face), 0, 1, 1, .help = "Animate your chosen model's face in cutscenes when available. Applies next room." },

    { SP_COOP, "Partner Name Tag", V(g_coop.nametag), 0, 1, 1, .help = "Show your partner's name overhead, or at the screen edge when nearby but out of view.", .group = "PERSONAL SETTINGS" },
    { SP_COOP, "Show Ping", V(g_config.show_ping), 0, 1, 1, .flags = SET_F1, .help = "Show your co-op connection delay beside the frame rate while connected." },
    { SP_COOP, "Hide IP Addresses", V(g_coop.hide_ip), 0, 1, 1, .flags = SET_F1,
      .help = "Hide addresses on screen. Copying an address and joining still work." },
    { SP_COOP, "Follow Host", V(g_coop.follow), 0, 1, 1, .help = "Follow the host through doors. Off allows separate exploration; story scenes can still reunite you." },
    { SP_COOP, "Loot Sharing", V(g_coop.loot), 0, 1, 1, loots, .locked = in_session_game, .help = "Shared divides supplies between you. Individual gives each player a copy. Key items go to both.", .group = "HOST RULES" },
    { SP_COOP, "Duplicate Weapons and Ribbons", V(g_coop.important), 0, 1, 1, .locked = in_session_game,
      .help = "With Shared loot, give each player their own weapons and ink ribbons." },
    { SP_COOP, "Skip Cutscenes Together", V(g_coop.skip_sync), 0, 1, 1,
      .help = "Skip shared cutscenes only after both players choose to skip. The host decides." },
    { SP_COOP, "Game Over Rule", V(g_coop.gameover_both), 0, 1, 1, gameovers,
      .help = "Each Player retries alone. Both lets the host retry for both players, or return both to the title screen." },
    { SP_COOP, "Metal Detector", V(g_coop.skip_detector), 0, 1, 1, detectors,
      .help = "Skipped lets you pass with weapons. Security boxes stay shut unless they hold your items." },
    { SP_COOP, "Quick Start", V(g_coop.quick_start), 0, 1, 1,
      .help = "Start with the manual read and a knife in both players' inventories. No effect with BioRand." },
    { SP_COOP, "Pause Enemies During Trades", V(g_coop.trade_freeze), 0, 1, 1, .help = "Pause enemies while both players are on the trade screen. The host decides." },
    { SP_COOP, "Shared Enemy Control", V(g_coop.shared_enemies), 0, 1, 1, .locked = in_session_game,
      .help = "Each enemy is run by the player fighting it, so hits and grabs react at once for both players. The host decides." },
    { SP_COOP, "Remember Partner Items", V(g_coop.remember), 0, 1, 1, .flags = SET_F1,
      .help = "Keep a partner's items for their next visit. After a crash, their items are restored automatically." },
    { SP_COOP, "Connection", V(g_coop.conn), 0, 2, 1, conns, .locked = in_session,
      .help = "Automatic tries direct, then a server if set. Direct uses an address; Server Relay uses a room code.", .group = "CONNECTION" },
    { SP_COOP, "Co-op Server", V(g_coop.server_choice), 0, COOP_SRV_N - 1, 1, servers, .set = server_set, .locked = in_session,
      .help = "EU and US are the project's servers; Custom is one you type in. Both players need the same server. None: direct connections only." },
    { SP_COOP, "Host Port", V(g_coop.port), 1, 65535, 1, .fmt = "%d", .locked = in_session, .help = "Set your hosting port. Open MULTIPLAYER at the title screen or press F3 to host or join." },
    { SP_COOP, "Automatic Port Forwarding", V(g_coop.upnp), 0, 1, 1, .locked = in_session, .help = "Ask your router to allow internet connections while you host." },

    { SP_EXTRAS, "Infinite Health", V(g_cheat.inf_health), 0, 1, 1, .group = "CHEATS" },
    { SP_EXTRAS, "Infinite Ammo", V(g_cheat.inf_ammo), 0, 1, 1 },
    { SP_EXTRAS, "Pass Through Walls", V(g_cheat.noclip), 0, 2, 1, noclips, .help = "Move through walls and enemies. Flight: Page Up or R2 rises; F, Page Down or L2 descends." },
    { SP_EXTRAS, "Unlock With No Key", V(g_cheat.unlock), 0, 1, 1,
      .help = "Open key locks without carrying the key. Story locks stay. No items are added." },
    { SP_EXTRAS, "Heal Now", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = heal },
    { SP_EXTRAS, "Save Now", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = save_now, .help = "Open the typewriter's save screen here. No ink ribbon needed." },
    { SP_EXTRAS, "Load Game", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = load_now, .locked = in_session,
      .help = "Open the load screen here. Back returns to the game as it was." },
    { SP_EXTRAS, "Open Item Box", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = open_box, .help = "Open the item box here, the same box as at any item box." },
    { SP_EXTRAS, "Item", NULL, 1, CHEAT_ITEMS - 1, 1, .get = item_get, .set = item_set, .name = item_name, .group = "ITEMS" },
    { SP_EXTRAS, "Quantity", V(g_cheat.give_count), 1, 999, 1, .fmt = "%d" },
    { SP_EXTRAS, "Add To Inventory", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = give },
    { SP_EXTRAS, "Enemy", NULL, 0, 0, 1, .get = spawn_get, .set = spawn_set, .name = spawn_nm, .count = spawn_count,
      .help = "Spawned enemies disappear when you leave. Bosses and scripted enemies may fail outside their own rooms.", .group = "SPAWN" },
    { SP_EXTRAS, "Spawn Ahead", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = spawn },
    { SP_EXTRAS, "Location", V(g_cheat.tp_stg), 0, 9, 1, .set = tp_stage_set, .name = tp_stage_nm,
      .help = "Choose a destination. Some rooms may not work at your current point in the story.", .group = "TELEPORT" },
    { SP_EXTRAS, "Room", NULL, 0, 99, 1, .get = tp_room_get, .set = tp_room_set, .name = tp_room_nm, .count = tp_room_n },
    { SP_EXTRAS, "Arrival Point", V(g_cheat.tp_pos), 0, 31, 1, .name = tp_pos_nm, .count = tp_pos_n,
      .help = "Choose which doorway you arrive at." },
    { SP_EXTRAS, "Use Current Room", NULL, .flags = SET_ACTION | SET_GAME_ONLY | SET_NOW, .apply = here, .help = "Select your current room and arrival point." },
    { SP_EXTRAS, "Teleport", NULL, .flags = SET_ACTION | SET_GAME_ONLY, .apply = teleport },
};
const int g_settings_n = (int)SDL_arraysize(g_settings);

/* ---------------------------------------------------------------- access
   Both menus write the variables directly (aligned ints: a reader sees the old or the new
   value). What must not race is the hand-off: the writer's store happens before its flag
   (release), settings_poll takes the flag (acquire) before it applies and saves, so the main
   thread always sees the value that raised the flag. */
static unsigned char dirty[256];
static int dirty_any;

int settings_get(const Setting* s) { return s->get ? s->get() : s->val ? *s->val : 0; }
const Setting* settings_of(const int* val)
{
    for (int i = 0; i < g_settings_n; i++) if (g_settings[i].val == val) return &g_settings[i];
    return NULL;
}
int settings_hi(const Setting* s) { return s->count ? s->count() - 1 : s->hi; }
int settings_is_bool(const Setting* s) { return !(s->flags & SET_ACTION) && s->lo == 0 && s->hi == 1 && !s->names && !s->name && !s->fmt; }

void settings_set(const Setting* s, int v)
{
    int hi = settings_hi(s), i = (int)(s - g_settings);
    if (v < s->lo) v = s->lo;
    if (v > hi) v = hi;
    if (v == settings_get(s)) return;
    if (s->set) s->set(v); else if (s->val) *s->val = v;
    if (i >= 0 && i < (int)sizeof(dirty)) __atomic_store_n(&dirty[i], 1, __ATOMIC_RELEASE);
    __atomic_store_n(&dirty_any, 1, __ATOMIC_RELEASE);
}

void settings_step(const Setting* s, int dir)
{
    int v = settings_get(s), hi = settings_hi(s), st = s->step > 0 ? s->step : 1;
    int choice = s->names || (s->name && s->name != tenths) || settings_is_bool(s);   /* wrap around */
    if (s->flags & SET_ACTION) return;
    if (v < s->lo) v = s->lo - (dir > 0 ? st : 0);   /* not a listed value (window size) */
    v = (v / st + dir) * st;   /* onto the step grid */
    if (choice && v > hi) v = s->lo;
    if (choice && v < s->lo) v = hi;
    settings_set(s, v);
}

void settings_act(const Setting* s) { if (s->apply) s->apply(); }

const char* settings_value(const Setting* s, char* b, int n) { return settings_value_of(s, settings_get(s), b, n); }
const char* settings_value_of(const Setting* s, int v, char* b, int n)
{
    if (s->names && v < s->lo) v = s->lo;   /* (a value from elsewhere: within the names) */
    if (s->names && v > settings_hi(s)) v = settings_hi(s);
    if (s->flags & SET_ACTION) b[0] = 0;
    else if (s->name) s->name(v, b, n);
    else if (s->names) snprintf(b, n, "%s", tr(s->names[v - s->lo]));
    else if (s->fmt) snprintf(b, n, tr(s->fmt), v);
    else snprintf(b, n, "%s", tr(v ? "On" : "Off"));
    return b;
}

const char* settings_locked(const Setting* s)
{
    const char* r = s->locked ? s->locked() : NULL;
    if (!r && (s->flags & SET_GAME_ONLY) && !pc_in_game()) r = "Start or load a game first.";
    if (!r && s->page == SP_EXTRAS && pc_hub_on()) r = "Not in the hub.";   /* the cheats and tools (HUB.md 5.2b) */
    return r ? tr(r) : r;
}

void settings_save_later(void) { __atomic_store_n(&dirty_any, 1, __ATOMIC_RELEASE); }

/* recvx.ini is written SAVE_DELAY_MS after the last change (a slider drag changes the value
   every frame), and at exit if that is still due */
#define SAVE_DELAY_MS 500
static int save_pending;
static void save_at_exit(void) { if (__atomic_exchange_n(&save_pending, 0, __ATOMIC_ACQ_REL)) config_save(); }
void settings_flush(void)
{
    if (__atomic_load_n(&dirty_any, __ATOMIC_ACQUIRE)) __atomic_store_n(&save_pending, 1, __ATOMIC_RELEASE);   /* (its appliers: the next poll) */
    save_at_exit();
}

/* test aid RECVX_STRESS_SETTINGS=seed (2 or more): now and then a graphics setting changed or the window resized while the game runs */
static void stress_graphics(uint32_t seed)
{
    static int* const vars[] = { &g_config.scale, &g_config.dyn_res, &g_config.anti_aliasing, &g_config.dithering, &g_config.interpolate, &g_config.interp_rate,
                                 &g_config.interp_adaptive, &g_config.menu_smooth, &g_config.frame_blend, &g_config.aspect, &g_config.native_3d, &g_config.native_tex,
                                 &g_config.model_cull, &g_config.cinema_bars, &g_config.screen_filter, &g_config.screen_effects, &g_config.fog_intensity,
                                 &g_config.hd_textures_font, &g_config.hd_textures_ui, &g_config.brightness, &g_tps.on };
    static uint32_t x;
    static int wait = 300;
    int k, v;
    if (--wait > 0) return;
    if (!x) x = seed * 2654435761u | 1;
#define ROLL(n) (x ^= x << 13, x ^= x >> 17, x ^= x << 5, (int)((x >> 8) % (uint32_t)(n)))
    wait = ROLL(4) ? 1 + ROLL(120) : 1 + ROLL(3);
    k = ROLL(SDL_arraysize(vars) + 5);
    if (k >= (int)SDL_arraysize(vars)) {
        int w = 160 + ROLL(1200), h = 120 + ROLL(800);
        host_log("stress: window %dx%d\n", w, h);
        SDL_SetWindowSize(g_window, w, h);
        return;
    }
    for (int i = 0; i < g_settings_n; i++)
        if (g_settings[i].val == vars[k]) {
            int hi = vars[k] == &g_config.scale ? 4 : g_settings[i].hi;
            v = g_settings[i].lo + ROLL(hi - g_settings[i].lo + 1);
            host_log("stress: %s %d\n", g_settings[i].label, v);
            settings_set(&g_settings[i], v);
            return;
        }
#undef ROLL
}

/* main thread, once per pumped frame: changes from either menu are applied here (F1 also
   applies its own widgets at once) and recvx.ini is written once they stop. This and the exit
   are the only places config_save() runs once the game thread is up. */
void settings_poll(void)
{
    static int stress = -1, n;
    static uint64_t save_at;
    if (stress < 0) { const char* e = SDL_getenv("RECVX_STRESS_SETTINGS"); stress = e ? SDL_atoi(e) : 0; atexit(save_at_exit); }
    if (stress > 1) stress_graphics((uint32_t)stress);
    if (stress == 1)   /* test aid: both volumes change every pumped frame (applied and saved below) */
        for (int i = 0; i < g_settings_n; i++)
            if (g_settings[i].val == &g_config.music_volume || g_settings[i].val == &g_config.sfx_volume)
                settings_set(&g_settings[i], ++n * 37 % 101);
    if (__atomic_exchange_n(&dirty_any, 0, __ATOMIC_ACQ_REL)) {
        for (int i = 0; i < g_settings_n && i < (int)sizeof(dirty); i++)
            if (__atomic_exchange_n(&dirty[i], 0, __ATOMIC_ACQ_REL))
                if (g_settings[i].apply && !(g_settings[i].flags & SET_ACTION)) g_settings[i].apply();
        save_at = SDL_GetTicks() + SAVE_DELAY_MS;
        __atomic_store_n(&save_pending, 1, __ATOMIC_RELEASE);
    }
    if (save_at && SDL_GetTicks() >= save_at) {
        save_at = 0;
        save_at_exit();
    }
}
