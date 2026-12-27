/* User settings: <save_dir>/recvx.ini, "key = value" lines. */
#include "../ps2_platform.h"
#include "coop.h"
#include "actors.h"
#include "tps.h"
#include "menu_mouse.h"
#include "enemies.h"
#include "cast.h"
#include "bindings.h"
#include "menu_layout.h"
#include "modern.h"
#include "../net/rdv_proto.h"
#include "../net/biorand_dl.h"
#include "../net/update.h"
#include "../net/hub_client.h"
#include "biorand_opts.h"
#include "biorand.h"
#include "brn.h"
#include "../import/import.h"
#include "../import/chd.h"
#include "lang.h"
#include "weapons.h"
#include "devcine.h"
#include "changelog.h"
#include "enemymdl.h"
#include "touch.h"
#include "recommend.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifndef _WIN32
#include <sys/stat.h>   /* fchmod */
#endif

static int cast_custom_set;   /* 1: the cutscene cast's "Custom" list is its cast_custom_off lines (0: cast_default) */
static int enemy_custom_set;  /* 1: "Enemy Models"' list is its enemy_custom_off lines (0: its characters unchecked too, cast_default) */
static const struct { const char* key; int* val; int lo, hi; } keys[] = {
    { "window_w", &g_config.window_w, 320, 16384 },
    { "window_h", &g_config.window_h, 240, 16384 },
    { "fullscreen", &g_config.fullscreen, 0, 1 },
    { "fullscreen_exclusive", &g_config.fullscreen_exclusive, 0, 1 },   /* 0 borderless, 1 exclusive */
    { "fullscreen_w", &g_config.fullscreen_w, 0, 16384 },   /* exclusive: 0 = the desktop's resolution and refresh */
    { "fullscreen_h", &g_config.fullscreen_h, 0, 16384 },
    { "fullscreen_hz", &g_config.fullscreen_hz, 0, 1000 },
    { "borderless_extra", &g_config.borderless_extra, 0, 16 },   /* Windows borderless: 1 px past the monitor, 0 = exactly it */
    { "vsync", &g_config.vsync, 0, 1 },
    { "fps_limit", &g_config.fps_limit, 0, 5 },
    { "scale", &g_config.scale, 0, 8 },
    { "aspect", &g_config.aspect, 0, 2 },
    { "show_fps", &g_config.show_fps, 0, 1 },
    { "show_ping", &g_config.show_ping, 0, 1 },
    { "music_volume", &g_config.music_volume, 0, 100 },
    { "sfx_volume", &g_config.sfx_volume, 0, 100 },
    { "rumble_strength", &g_config.rumble, 0, 100 },
    { "screen_filter", &g_config.screen_filter, 0, 2 },
    { "cinema_bars", &g_config.cinema_bars, 0, 2 },
    { "screen_effects", &g_config.screen_effects, 0, 2 },
    { "movie_zoom", &g_config.movie_zoom, 0, 1 },
    { "fog_intensity", &g_config.fog_intensity, 0, 100 },
    { "brightness", &g_config.brightness, -50, 50 },
    { "contrast", &g_config.contrast, 50, 150 },
    { "gamma", &g_config.gamma, 5, 20 },
    { "anti_aliasing", &g_config.anti_aliasing, 0, 2 },   /* 0 off, 1 FXAA, 2 SMAA */
    { "dithering", &g_config.dithering, 0, 2 },   /* 0 off, 1 on, 2 deband */
    { "dyn_res", &g_config.dyn_res, 0, 1 },
    { "perf_log", &g_config.perf_log, 0, 3600 },  /* the perf log every n seconds, 0 off (render.c; a diagnosis aid, ini only) */       /* with scale = 0 (Auto): lowered while the GPU cannot keep up */
    { "gl_debug", &g_config.gl_debug, 0, 2 },     /* the driver's messages in the log (gs_gl.c gl_debug_setup; a diagnosis aid, ini only) */
    { "skip_doors", &g_config.skip_doors, 0, 2 },     /* 0 off, 1 instant, 2 skippable */
    { "fast_loading", &g_config.fast_loading, 0, 1 },
    { "quick_knife", &g_config.quick_knife, 0, 1 },
    { "weapon_shortcuts", &g_config.weapon_shortcuts, 0, 1 },
    { "button_icons", &g_button_icons, 0, 4 },   /* the new menu's button hints: 0 automatic, 1 Xbox, 2 PlayStation, 3 Switch, 4 keyboard */
    { "legacy_menu", &g_legacy_menu, 0, 1 },     /* the old menus (menu_layout.h; --legacy-menu, --new-menu for one run); 1 = Menu Style Legacy */
    { "menu_style", &g_menu_style, 0, 2 },       /* Menu Style: 0 Legacy, 1 Standard, 2 Redesigned (--dev only; menu_layout.h) */
    { "auto_stairs", &g_config.auto_stairs, 0, 1 },
    { "head_blowoff", &g_config.head_blowoff, 0, 1 },
    { "model_cull", &g_config.model_cull, 0, 1 },
    { "skip_intro", &g_config.skip_intro, 0, 1 },
    { "battle_unlocked", &g_config.battle_unlocked, 0, 1 },
    { "difficulty_select", &g_config.difficulty_select, 0, 1 },
    { "newgame_difficulty", &g_config.newgame_difficulty, 0, 2 },   /* GAME SETUP's Difficulty (the new menu, setup_glue.c) */
    { "biorand", &g_config.biorand, 0, 1 },             /* BioRand's pack in mods/biorand served (biorand.h) */
    { "rifle_stack", &g_config.rifle_stack, 0, 1 },     /* rifle ammo stacks (forced on while BioRand is on) */
    { "no_ink_ribbon", &g_config.no_ink_ribbon, 0, 1 },   /* typewriters save without an ink ribbon (co-op: the host's) */
    { "extra_objects", &g_config.extra_objects, 0, 1 },   /* extra item boxes and blue herb planters (co-op: the host's) */
    { "biorand_item_models", &g_config.item_models, 0, 1 },   /* BioRand item spots show the new item's ground model (each player's own) */
    { "item_glint", &g_config.item_glint, 0, 1 },       /* 1 pickups glint twice as often, 0 as the original (each player's own) */
    { "break_free", &g_config.break_free, 0, 2 },         /* breaking free from a grab pushes every enemy around (co-op: the host's) */
    { "save_system", &g_config.save_system, 0, 1 },     /* 0 native files, 1 memory card */
    { "update_check", &g_config.update_check, 0, 2 },  /* 0 off, 1 ask to install (the old "on"), 2 notify only: the newest version once per start (net/update.h) */
    { "native_3d", &g_config.native_3d, 0, 1 },
    { "native_tex", &g_config.native_tex, 0, 1 },
    { "hd_textures", &g_config.hd_textures, 0, 1 },
    { "hd_textures_font", &g_config.hd_textures_font, 0, 1 },
    { "hd_textures_ui", &g_config.hd_textures_ui, 0, 1 },
    { "interpolate", &g_config.interpolate, 0, 1 },
    { "interpolate_rate", &g_config.interp_rate, 0, 1 },       /* 0 60 FPS (the default, also without the key), 1 Display Rate */
    { "interpolate_adaptive", &g_config.interp_adaptive, 0, 1 },
    { "smooth_menus", &g_config.menu_smooth, 0, 1 },
    { "frame_blend", &g_config.frame_blend, -1, 1 },
    { "coop_port", &g_coop.port, 1, 65535 },
    { "coop_char", &g_coop.chr, 0, COOP_CHR_CINE },   /* (imports and the ids between: checked after import_registry_load) */
    { "appear_per_char", &g_appear_per, 0, 1 },        /* "Character Models": 0 Same for Both, 1 Per Character (actors.h) */
    { "appear_claire", &g_appear_own[0], -1, COOP_CHR_CINE },   /* "Claire's Model", -1: coop_char's */
    { "appear_chris", &g_appear_own[1], -1, COOP_CHR_CINE },    /* "Chris's Model" */
    { "appear_gender_anim", &g_appear_anim, 0, 1 },
    { "appear_cutscene_face", &g_appear_face, 0, 1 },
    { "appear_in_cutscenes", &g_appear_cutscene, 0, 1 },
    { "coop_loot", &g_coop.loot, 0, 1 },
    { "coop_follow", &g_coop.follow, 0, 1 },
    { "coop_upnp", &g_coop.upnp, 0, 1 },
    { "coop_conn", &g_coop.conn, 0, 2 },                 /* COOP_CONN_*: Automatic, Direct, Via server */
    { "coop_nametag", &g_coop.nametag, 0, 1 },
    { "coop_trade_freeze", &g_coop.trade_freeze, 0, 1 },  /* host: enemies stand still while both trade */
    { "coop_items", &g_coop.items, COOP_ITEMS_CURRENT, 999999 },   /* COOP_ITEMS_*, else a save (lobby.h: card slot, native number - 1) */
    { "coop_remember", &g_coop.remember, 0, 1 },          /* host: saved partner inventories */
    { "coop_important", &g_coop.important, 0, 1 },        /* host, shared loot: weapons and ink ribbons for both */
    { "coop_skip_sync", &g_coop.skip_sync, 0, 1 },        /* host: a cutscene is skipped when both press skip */
    { "coop_gameover", &g_coop.gameover_both, 0, 1 },     /* host: 0 each player, 1 both (one game over is both players') */
    { "coop_skip_detector", &g_coop.skip_detector, 0, 1 }, /* host: no metal detector in the prison (0/9) */
    { "coop_quick_start", &g_coop.quick_start, 0, 1 },    /* host: a new game starts with the manual read and the knife */
    { "coop_shared_enemies", &g_coop.shared_enemies, 0, 1 }, /* host: each enemy runs in the game of the player fighting it */
    { "hide_ip", &g_coop.hide_ip, 0, 1 },
    { "hub_players_drawn", &g_hub.drawn, 4, 32 },        /* the hub's "Players Drawn" (4, 8, 16, 32: hub_client.h HubLocal) */
    { "hub_name_tags", &g_hub.nametags, 0, 2 },          /* its "Name Tags": HUB_TAGS_* On, Nearby, Off */                /* Hide IP addresses: on screen masked (coop_shown) */
    { "coop_start", &g_coop.start, 0, 1000002 },
    { "menu_mouse", (int*)&g_menu_mouse.on, 0, 1 },
    { "touch_controls", &g_touch.mode, 0, 2 },   /* the on-screen pad (touch.h; Android): 0 off, 1 auto, 2 on */
    { "touch_size", &g_touch.size, 50, 130 },
    { "touch_opacity", &g_touch.opacity, 5, 100 },
    { "touch_style", &g_touch.style, 0, 1 },     /* 0 filled, 1 outline */
    { "touch_stick", &g_touch.stick, 0, 1 },     /* 0 floating, 1 fixed */
    { "touch_aim", &g_touch.aim, 0, 1 },         /* 0 hold, 1 toggle */
    { "touch_look", &g_touch.look, 10, 300 },
    { "touch_vibration", &g_touch.vibrate, 0, 1 },
    { "input_source", &g_input_source, 0, 2 },            /* INPUT_*: Auto, Keyboard/mouse only, Gamepad only */
    { "input_pad", &g_input_pad, 0, 4 },                  /* 0 any gamepad, n player n's (bindings.c) */
    { "fixed_cam_controls", &g_modern_on, 0, 2 },        /* fixed cameras: 0 classic (tank), 1 modern (camera-relative), 2 combined */
    { "enemy_extra", &g_enemy_opts.extra, 0, ENEMY_EXTRA_MAX },   /* enemy options (docs/ENEMIES.md "Enemy options") */
    { "enemy_place", &g_enemy_opts.place, 0, 1 },
    { "enemy_random", &g_enemy_opts.rand, 0, 1 },
    { "enemy_seed", &g_enemy_opts.seed, 0, 0x7FFFFFFF },
    { "enemy_variety", &g_enemy_opts.variety, 0, 2 },    /* 0 Mild, 1 Wild, 2 Custom (enemy_rates line) */
    { "enemy_types", &g_enemy_opts.types, 0, ENEMY_TYPES_MAX },   /* Types per Room, 0 no limit */
    { "enemy_random_events", &g_enemy_opts.events, 0, 1 },
    { "cast_random", &g_enemy_opts.cast, 0, 3 },         /* cutscene cast (docs/ACTORS.md "Cutscene cast"): 0/1 (an older 2, Enemies, is off; 3, Both, on: config_load) */
    { "cast_models", &g_enemy_opts.cast_all, 0, 2 },     /* characters: 0 cutscene models, 1 all models, 2 custom (cast_custom_off lines) */
    { "cast_assign", &g_enemy_opts.cast_assign, 0, 1 },  /* 0 fixed per character, 1 random per cutscene */
    { "cast_custom_set", &cast_custom_set, 0, 1 },
    { "enemy_custom_set", &enemy_custom_set, 0, 1 },
    { "cast_enemy_models", &g_enemy_opts.cast_enemy, 0, 3 },   /* its creatures and scene zombies (cast.h CAST_ENEMY_*: 0 same as cast, 1 all enemies,
                                                                  2 custom (enemy_custom_off lines), 3 off; absent: config_load) */
    { "voice_random", &g_enemy_opts.voices, 0, 1 },              /* "Randomize Voice Lines" (cast.h) */
    { "voice_mouths", &g_voice_mouths, 0, 1 },                   /* its "Talking Mouths" (cast.h; each screen's own) */
    { "biorand_appear_models", &g_biorand_appear_pool, 0, 2 },     /* "Randomize Character Model"'s Model Selection (biorand_opts.h; appear_custom_off lines) */
    { "subtitles", &g_subtitles, 0, 1 + LANG_COUNT },     /* cutscene subtitles: 0 off, 1 the game language's, 2 + LANG_* (lang.h) */
    { "translated_pictures", &g_lang_pictures, 0, 1 },    /* the language's pictures with writing: 0 the disc's (lang.h) */
    { "translated_voices", &g_lang_voices, 0, 1 },        /* the language's sounds (the title call): 0 the disc's (lang.h) */
    { "translate_overlay", &g_tr_overlay, 0, 1 },         /* the F1, F2, F3, F9 windows (and --dev F6) in the language: 0 English (lang.h) */
    { "tps", (int*)&g_tps.on, 0, 1 },
    { "tps_fov", &g_tps.fov, 30, 130 },
    { "tps_aim_fov", &g_tps.aim_fov, 20, 130 },
    { "tps_distance", &g_tps.dist, 0, 600 },
    { "tps_aim_distance", &g_tps.aim_dist, 0, 600 },
    { "tps_height", &g_tps.height, 0, 300 },
    { "tps_shoulder", &g_tps.shoulder, 0, 200 },
    { "tps_left_shoulder", &g_tps.left, 0, 1 },
    { "tps_sens_x", &g_tps.sens_x, 1, 1000 },
    { "tps_sens_y", &g_tps.sens_y, 1, 1000 },
    { "tps_aim_sens", &g_tps.aim_sens, 1, 300 },
    { "tps_invert_y", &g_tps.invert_y, 0, 1 },
    { "tps_crosshair", &g_tps.crosshair, 0, 1 },
    { "hud", &g_tps.hud, 0, 2 },                          /* the HUD (hud_glue.c): 0 Auto (third person), 1 On, 2 Off */
    { "hud_position", &g_tps.hud_side, 0, 2 },            /* 0 the shoulder's side, 1 left, 2 right */
    { "hud_style", &g_tps.hud_style, 0, 1 },              /* 0 Weapon Circle, 1 Minimal */
    { "tps_auto_aim", &g_tps.auto_aim, 0, 1 },
    { "tps_precise_hits", &g_tps.precise, 0, 1 },
    { "tps_aim_walk", &g_tps.aim_walk, 0, 1 },
    { "fixed_aim_walk", &g_tps.aim_walk_fixed, 0, 1 },
    { "scope_normal", &g_tps.scope_normal, 0, 1 },
    { "tps_hit_react", &g_tps.hit_react, 0, 1 },
    { "tps_headshots", &g_tps.headshots, 0, 1 },
    { "tps_atmos", &g_tps.atmos, 0, 1 },
    { "tps_free_camera", &g_tps.free_cam, 0, 1 },
    { "tps_first_person", &g_tps.fp, 0, 1 },             /* "Camera Mode" First Person (with tps = 1) */
    { "fp_fov", &g_tps.fp_fov, 60, 120 },   /* (the row's range, settings.c) */
    { "fp_body", &g_tps.fp_body, 0, 1 },                  /* "First Person Body": 1 drawn without its head, 0 not drawn */
    { "fp_hud", &g_tps.fp_hud, 0, 2 },                    /* "First Person HUD": 0 On, 1 Off, 2 Minimal */
    { "tps_key", &g_tps.key, 1, 511 },
    { "tps_pad_controls", &g_tps.pad_modern, 0, 1 },     /* third-person gamepad: 0 classic (tank), 1 modern (twin-stick) */
    { "tps_pad_free_camera", &g_tps.pad_free_cam, 0, 1 }, /* Modern gamepad camera: 0 behind the character, 1 free */
    { "tps_pad_sens_x", &g_tps.pad_sens_x, 1, 1000 },
    { "tps_pad_sens_y", &g_tps.pad_sens_y, 1, 1000 },
    { "tps_pad_aim_sens", &g_tps.pad_aim_sens, 1, 300 },
    { "tps_pad_invert_y", &g_tps.pad_invert_y, 0, 1 },
    { "tps_pad_dead_move", &g_tps.pad_dead_move, 0, 90 },
    { "tps_pad_dead_look", &g_tps.pad_dead_look, 0, 90 },
};

static void default_name(void);
static int player_id(void);
static void key_load(const char* ini, int ini_keys);
static void key_save(void);
static int key_line(const char* l) { l += strspn(l, " \t"); return !strncmp(l, "coop_player_key", 15) || !strncmp(l, "hub_identity", 12); }

/* the cutscene cast's "Custom" list as it starts (cast.h cast_off_default: the models with voice lines checked), once: in
   a file without cast_custom_set (a first start, or a file from before it) with no cast_custom_off line (had: it has one,
   that list is kept) and "Custom" not chosen (it was shown all checked: that is kept). Every save writes it set. So for
   "Enemy Models"' list: without enemy_custom_set (a first start, or a file from before its characters) they start
   unchecked, its lines kept for the monsters. */
static void cast_default(int had)
{
    if (!cast_custom_set && !had && g_enemy_opts.cast_all != 2) cast_off_default();
    if (!enemy_custom_set) cast_enemy_default(g_enemy_opts.cast_enemy_off);
    cast_custom_set = enemy_custom_set = 1;
}

/* hex text <-> bytes (the player id and secret) */
static int unhex(const char* s, unsigned char* out, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned v;
        if (!SDL_isxdigit((unsigned char)s[2 * i]) || !SDL_isxdigit((unsigned char)s[2 * i + 1]) || sscanf(s + 2 * i, "%2x", &v) != 1) return 0;
        out[i] = (unsigned char)v;
    }
    return 1;
}
static void hex(FILE* f, const unsigned char* b, int n) { for (int i = 0; i < n; i++) fprintf(f, "%02x", b[i]); }
static int nonzero(const unsigned char* b, int n) { while (n--) if (*b++) return 1; return 0; }

static char* trim(char* s)
{
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ') s[--n] = 0;
    return s;
}

static char ini_hd_dir[1024];
static unsigned import_seen;   /* the sources whose import_<key>_shown the file names */
static int import_shown_version;   /* the file's import_shown_version: 0 a file from before the checkboxes */

/* "import_<key>_iso = <path>" (import.h), "import_<key>_shown = 0|1" (actors.h g_import_hidden): 1 if it is one */
static int import_iso_line(const char* line)
{
    for (int s = 0; s < IMPORT_SOURCES; s++) {
        size_t n = strlen(import_sources[s].key);
        const char* v = line + 7 + n;
        if (strncmp(line + 7, import_sources[s].key, n)) continue;
        if (!strncmp(v, "_shown", 6)) {
            for (v += 6; *v == ' '; v++) {}
            if (*v++ != '=') return 0;
            if (atoi(v)) g_import_hidden &= ~(1u << s); else g_import_hidden |= 1u << s;
            import_seen |= 1u << s;
            return 1;
        }
        if (s == IMPORT_DREAMCAST && !strncmp(v, "_steve", 6)) {   /* (Steve in Cutscenes) */
            for (v += 6; *v == ' '; v++) {}
            if (*v++ != '=') return 0;
            g_import.dc_steve = atoi(v) >= DC_STEVE_GAMEPLAY ? DC_STEVE_GAMEPLAY : atoi(v) > 0;   /* (1: Cutscenes, as before Gameplay) */
            return 1;
        }
        if (strncmp(v, "_iso", 4)) continue;
        for (v += 4; *v == ' '; v++) {}
        if (*v++ != '=') return 0;
        while (*v == ' ') v++;
        snprintf(g_import.iso[s], sizeof(g_import.iso[s]), "%.*s", (int)strcspn(v, "\r\n"), v);
        return 1;
    }
    return 0;
}

static void path(char* out, size_t n) { SDL_snprintf(out, n, "%s/recvx.ini", g_config.save_dir); }

/* a look in use stays listed while its source is hidden (actors.h appear_in_use): Your Look, Claire's, Chris's, this game's random looks */
static int look_in_use(int chr)
{
    if (chr == g_coop.chr || chr == g_appear_own[0] || chr == g_appear_own[1]) return 1;
    for (int p = 0; p < 3; p++) if (pc_biorand_appear(p) == chr) return 1;
    return 0;
}

/* recvx.ini is there but cannot be read (permissions, another program holding it, an I/O error): this run uses
   what was read (or the defaults) and never writes the file, so nothing in it is lost (a missing file is a first start) */
static void unreadable(const char* p, int err)
{
    char msg[1300];
    g_config_readonly = 1;
    SDL_snprintf(msg, sizeof(msg), "Cannot read the settings file %s (%s).\n\nThe game runs with default settings and does not save "
                 "settings this time, so the file is kept as it is. Check the file's permissions, or close the program that holds it, "
                 "then start the game again.", p, strerror(err));
    host_log("config: %s\n", msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Code: Veronica X", msg, NULL);   /* (before SDL_Init is allowed) */
}

int g_brn_notice_off;   /* (brn.h) */

void config_load(void)
{
    char p[1100], line[1100], k[64], val[128];
    int v;
    long long ll[2];   /* (chd_iso_*) */
    int combined_seen = 0, server_seen = 0, choice = -1, had_off = 0, migrate, enemy = g_enemy_opts.cast_enemy, ini_keys = 0, touch_seen = 0, touch_op = g_touch.opacity;
    unsigned rec_seen = 0;
    FILE* f;
    appear_in_use = look_in_use;
    for (int s = 0; s < IMPORT_SOURCES; s++)   /* the imported games start unchecked (not in the lists or pools): a file's import_<key>_shown = 1
                                                  checks one; a file from before (no import_shown_version): below */
        if (import_sources[s].cat == IMPORT_CAT_CHARACTERS) g_import_hidden |= 1u << s;
    path(p, sizeof(p));
    if (!(f = pc_fopen(p, "r"))) {   /* first start: the defaults (player_id saves them) */
        int err = errno;
        if (SDL_GetPathInfo(p, NULL)) unreadable(p, err);
        else g_rec_mask = rec_mask_of(0, 0);   /* a fresh install: the recommended settings detected (recommend.h) */
        import_registry_load();
        cast_default(0);
        default_name();
        key_load(p, 0);   /* (a recvx.ini deleted: the hub identity stays) */
        player_id();
        return;
    }
    g_enemy_opts.cast_enemy = -1;   /* (absent: a file from before "Enemy Models", below; else the default, or RECVX_CAST_ENEMY's) */
    while (fgets(line, sizeof(line), f))
        if (rec_ini_line(line, &rec_seen), 0) continue;   /* (the keys a first start's detection may set: recommend.h) */
        else if (ini_keys |= key_line(line), 0) continue;   /* (a file from before recvx.key: key_load) */
        else if (sscanf(line, " coop_join = %127s", g_coop.join) == 1) continue;
        else if (sscanf(line, " fixed_cam_version = %d", &v) == 1) { combined_seen = 1; continue; }
        else if (sscanf(line, " coop_server_version = %d", &v) == 1) { server_seen = 1; continue; }
        else if (sscanf(line, " coop_server_choice = %15s", k) == 1) { choice = coop_server_key_of(k); continue; }   /* (unknown: as a file without it) */
        else if (!strncmp(line, "coop_server_custom =", 20)) { if (sscanf(line + 20, " %127s", g_coop.server_custom) != 1) g_coop.server_custom[0] = 0; continue; }
        else if (sscanf(line, " coop_player_id = %127s", val) == 1) { if (!unhex(val, g_coop.pid, 16)) memset(g_coop.pid, 0, 16); continue; }
        else if (sscanf(line, " coop_player_key = %127s", val) == 1) { if (!unhex(val, g_coop.pkey, 32)) memset(g_coop.pkey, 0, 32); continue; }
        else if (!strncmp(line, "coop_server =", 13)) { if (sscanf(line + 13, " %127s", g_coop.server) != 1) g_coop.server[0] = 0; continue; }   /* empty: no server (before coop_server_version: the default, below) */
        else if (sscanf(line, " coop_name = %15[^\r\n]", g_coop.name) == 1) continue;
        else if (sscanf(line, " iso = %1023[^\r\n]", g_config.iso_path) == 1) continue;
        else if (sscanf(line, " chd_iso_from = %lld %lld %1023[^\r\n]", &ll[0], &ll[1], g_chd_iso.chd) == 3) { g_chd_iso.chd_size = ll[0]; g_chd_iso.chd_mtime = ll[1]; continue; }   /* a CHD converted (chd.h) */
        else if (sscanf(line, " chd_iso_to = %lld %1023[^\r\n]", &ll[0], g_chd_iso.iso) == 2) { g_chd_iso.iso_size = ll[0]; continue; }
        else if (sscanf(line, " chd_iso_noask = %d", &g_chd_iso.noask) == 1) continue;
        else if (sscanf(line, " hd_textures_dir = %1023[^\r\n]", ini_hd_dir) == 1) { SDL_strlcpy(g_config.hd_textures_dir, ini_hd_dir, sizeof(ini_hd_dir)); continue; }
        else if (sscanf(line, " import_dir = %1023[^\r\n]", g_import.dir) == 1) continue;
        else if (sscanf(line, " import_shown_version = %d", &import_shown_version) == 1) continue;   /* F9 imports (pc/src/import) */
        else if (sscanf(line, " import_noask = %d", &g_import.noask) == 1) continue;   /* DON'T ASK AGAIN about older imports (import.h) */
        else if (!strncmp(line, "import_", 7) && import_iso_line(line)) continue;   /* import_<key>_iso */
        else if (sscanf(line, " language = %7s", k) == 1) { for (int l = 0; l < LANG_COUNT; l++) if (!strcmp(k, lang_codes[l])) g_lang = l; continue; }   /* (lang.h) */
        else if (sscanf(line, " biorand_cli_digest = %71s", g_biorand_cli_digest) == 1) continue;   /* the installed BioRand CLI (biorand_dl.h) */
        else if (sscanf(line, " biorand_skip = %71s", g_biorand_skip) == 1) continue;   /* the automatic BioRand check's SKIP THIS VERSION (biorand_dl.h) */
        else if (sscanf(line, " biorand_notice_off = %d", &g_brn_notice_off) == 1) continue;   /* EXTRA > BIORAND's notice: DON'T SHOW AGAIN (brn.h) */
        else if (sscanf(line, " biorand_check_time = %lld", &ll[0]) == 1) { g_biorand_check_time = ll[0]; continue; }   /* ... its last answer (Unix seconds) */
        else if (sscanf(line, " update_skip = %31s", g_update_skip) == 1) continue;   /* SKIP THIS VERSION (update.h) */
        else if (sscanf(line, " whatsnew_seen = %31s", g_whatsnew_seen) == 1) continue;   /* WHAT'S NEW opened in this version (changelog.h) */
        else if (sscanf(line, " biorand_seed = %71s", g_biorand_seed) == 1) continue;   /* the BioRand generator's options (biorand_opts.h), checked when used */
        else if (!strncmp(line, "enemy_rates =", 13)) { line[strcspn(line, "\r\n")] = 0; enemy_rates_ini(line + 13 + strspn(line + 13, " ")); continue; }   /* "Custom"'s rates (enemies.h), applied once the variants are known */
        else if (sscanf(line, " cast_monsters_alone = %d", &v) == 1) { enemy_cast_alone_set(&g_enemy_opts, v != 0); continue; }   /* (enemies.h; only once set, in the new menu) */
        else if (sscanf(line, " biorand_appear = %d", &g_biorand_appear) == 1) { g_biorand_appear = g_biorand_appear == 2 ? 2 : g_biorand_appear != 0; continue; }   /* "Randomize Played as" (biorand_opts.h) */
        else if (sscanf(line, " dev_cutscene_overlay = %d", &g_devcine_show) == 1) { g_devcine_show = g_devcine_show != 0; continue; }   /* --dev cutscene log (devcine.h) */
        else if (!strncmp(line, "cast_custom_off =", 17) || !strncmp(line, "appear_custom_off =", 19) || !strncmp(line, "enemy_custom_off =", 18)) continue;   /* (below, once the imports are listed) */
        else if (sscanf(line, " %63[a-z_0-9] = %127[^\r\n]", k, val) == 2 && hub_ini_line(k, trim(val))) continue;   /* the hub identity, mute and hide lists, custom hubs' keys (hub_client.h) */
        else if (sscanf(line, " %63[a-z_0-9] = %127[^\r\n]", k, val) == 2 && bind_ini_line(k, trim(val))) continue;
        else if (sscanf(line, " %63[a-z_0-9] = %127[^\r\n]", k, val) == 2 && touch_ini_line(k, val)) continue;   /* the touch layout (touch.h) */
        else if (sscanf(line, " %63[a-z_0-9] = %127[^\r\n]", k, val) == 2 && wpn_ini_line(k, val)) continue;   /* weapon shortcuts (weapons.h) */
        else if (sscanf(line, " %63[a-z_0-9] = %d", k, &v) == 2) {
            touch_seen |= !strcmp(k, "touch_opacity") | !strcmp(k, "touch_style") << 1;
            for (size_t i = 0; i < SDL_arraysize(keys); i++)
                if (!strcmp(k, keys[i].key) && v >= keys[i].lo && v <= keys[i].hi) *keys[i].val = v;
        }
    if (ferror(f)) unreadable(p, errno);   /* (part read) */
    else g_rec_mask = rec_mask_of(1, rec_seen);   /* the game's own file: 0; a launcher's partial one: the keys it left out */
    if (!import_shown_version)   /* a file from before the checkboxes (it wrote only = 0, absent was shown): its imported games stay
                                    checked after updating; only a new install starts them unchecked */
        for (int s = 0; s < IMPORT_SOURCES; s++)
            if (import_sources[s].cat == IMPORT_CAT_CHARACTERS && !(import_seen & (1u << s))) g_import_hidden &= ~(1u << s);
    import_registry_load();   /* the imported player models: their chr values exist from here */
    /* a file from before "Enemy Models": the cast's "Custom" keeps its monsters' checks in the enemies' list (the same names)
       and its creatures and scene zombies on them; else they become enemies (the scene zombies did with every pool) */
    migrate = g_enemy_opts.cast_enemy < 0 && g_enemy_opts.cast_all == 2;
    if (g_enemy_opts.cast_enemy < 0) g_enemy_opts.cast_enemy = migrate ? CAST_ENEMY_CUSTOM : enemy;
    rewind(f);   /* the cutscene cast's, "Randomize Character Model"'s and "Enemy Models"' "Custom": a line per model not checked, by its key
                    (cast.h; an unknown one is ignored) */
    while (fgets(line, sizeof(line), f)) {
        int list = !strncmp(line, "appear_custom_off =", 19) ? 1 : !strncmp(line, "enemy_custom_off =", 18) ? 2 : !strncmp(line, "cast_custom_off =", 17) ? 0 : -1;
        char* v = line + (list == 1 ? 19 : list == 2 ? 18 : 17);
        if (sscanf(line, " %63[a-z_0-9] = %127[^\r\n]", k, val) == 2 && emodel_ini_line(k, trim(val))) continue;   /* "Enemy Models" (enemymdl.h) */
        if (list < 0) continue;
        had_off |= !list;
        v += strspn(v, " ");
        v[strcspn(v, "\r\n")] = 0;
        cast_off_key(list, list == 2 ? g_enemy_opts.cast_enemy_off : list ? cast_appear_off : cast_off, trim(v));
        if (!list && migrate) cast_off_key(2, g_enemy_opts.cast_enemy_off, v);
    }
    fclose(f);
    cast_default(had_off);
    /* a file from before Combined (no fixed_cam_version line): Modern, the default then and always
       written, becomes Combined; Classic, never the default since Modern, stays */
    if (!combined_seen && g_modern_on == 1) g_modern_on = MODERN_COMBINED;
    /* a file from before the touch controls' "Style" (touch_opacity, no touch_style): the old default 60, always written, becomes
       the new look; another value was chosen: it stays, Filled as it was */
    if (touch_seen == 1) { if (g_touch.opacity == 60) g_touch.opacity = touch_op; else g_touch.style = 0; }
    /* "Co-op Server": the choice, or from a file before it its coop_server (coop.h coop_server_migrate: the old default EU becomes US) */
    if (choice >= 0) { g_coop.server_choice = choice; coop_server_apply(&g_coop); }
    else coop_server_migrate(&g_coop, server_seen);
    g_coop.chr = appear_canon(g_coop.chr);   /* an event double no longer listed: its listed twin (actors.c) */
    for (int c = 0; c < 2; c++) if (g_appear_own[c] >= 0) g_appear_own[c] = appear_canon(g_appear_own[c]);
    g_enemy_opts.cast = g_enemy_opts.cast == 1 || g_enemy_opts.cast == 3;   /* the cutscene cast had 1 Characters, 2 Enemies, 3 Both: the characters' on */
    if (g_legacy_menu) g_menu_style = 0;   /* (an older ini's legacy_menu = 1: Legacy, both keys written so) */
    default_name();
    key_load(p, ini_keys);
    player_id();
}

/* recvx.key beside recvx.ini: the co-op secret (coop_player_key) and the hub identity's seed (hub_identity), in the ini's
   format, readable by the owner alone. Not in recvx.ini, the file players post when they ask for help. They stay in the
   ini (key_in_ini) only while recvx.key cannot be written. */
static unsigned char key_file[64];   /* what recvx.key holds: the secret, the seed */
static int key_in_ini;
static int write_key(FILE* f, void* ud)
{
    (void)ud;
#ifndef _WIN32
    fchmod(fileno(f), 0600);   /* (Android: the shared storage has no modes; the app's folder there is its own) */
#endif
    if (nonzero(g_coop.pkey, 32)) { fprintf(f, "coop_player_key = "); hex(f, g_coop.pkey, 32); fprintf(f, "\n"); }
    hub_ini_write(f, 1);
    return 0;
}
static void key_save(void)
{
    unsigned char now[64];
    char p[1100];
    memcpy(now, g_coop.pkey, 32);
    memcpy(now + 32, g_hub.seed, 32);
    if (g_config_readonly || (!key_in_ini && !memcmp(now, key_file, 64))) return;
    SDL_snprintf(p, sizeof(p), "%s/recvx.key", g_config.save_dir);
    key_in_ini = pc_save_file(p, "w", write_key, NULL) != 0;
    if (key_in_ini) host_log("config: cannot write %s: the keys stay in recvx.ini\n", p);
    else memcpy(key_file, now, 64);
}
/* config_load, after the ini: recvx.key's values (they win). ini_keys: an ini from before it, with the two lines: they go
   to recvx.key and out of the ini, whose other lines stay byte for byte (not config_save: not everything is loaded yet) */
static void key_load(const char* ini, int ini_keys)
{
    char p[1100], tmp[1100], line[1100], k[64], val[128];
    FILE *f, *out;
    SDL_snprintf(p, sizeof(p), "%s/recvx.key", g_config.save_dir);
    if ((f = pc_fopen(p, "r"))) {
        while (fgets(line, sizeof(line), f))
            if (sscanf(line, " coop_player_key = %127s", val) == 1) { if (!unhex(val, g_coop.pkey, 32)) memset(g_coop.pkey, 0, 32); }
            else if (sscanf(line, " %63[a-z_0-9] = %127[^\r\n]", k, val) == 2) hub_ini_line(k, trim(val));
        fclose(f);
        memcpy(key_file, g_coop.pkey, 32);
        memcpy(key_file + 32, g_hub.seed, 32);
    }
    if (!ini_keys || g_config_readonly) return;   /* (unreadable(): nothing written this run) */
    key_in_ini = 1;   /* (so written even when recvx.key had the same) */
    key_save();
    if (key_in_ini || !(f = pc_fopen(ini, "r"))) return;
    if ((out = pc_open_temp(ini, "w", tmp, sizeof(tmp)))) {
        int ok;
        while (fgets(line, sizeof(line), f)) if (!key_line(line)) fputs(line, out);
        ok = !ferror(f);
        fclose(f);   /* (Windows: before the rename over it) */
        if (pc_replace_file(out, ok, tmp, ini) != 0) host_log("config: cannot write %s\n", ini);
    } else fclose(f);
}

/* Co-op: this installation's player id and secret (docs/COOP.md "Saved partner inventories"),
   drawn once from the OS's randomness and written to recvx.ini and recvx.key at once. The host keeps a
   partner's items under its id; the secret makes the rejoin tags (rdv_rejoin_tag) that let only
   this player take its own place back. (Two copies of the game sharing a save folder are one player.) */
static int player_id(void)
{
    int have = nonzero(g_coop.pid, 16);
    if (have && nonzero(g_coop.pkey, 32)) return 1;
    if ((!have && !rdv_random(g_coop.pid, 16)) || (!nonzero(g_coop.pkey, 32) && !rdv_random(g_coop.pkey, 32))) { host_log("config: no randomness for the co-op player id\n"); return 0; }
    if (have) key_save();   /* (recvx.key lost: a new secret for the same id, recvx.ini as it is) */
    else config_save();     /* (a first start, or recvx.ini lost: a new id, recvx.key's secret kept) */
    return 1;
}

/* the co-op name before one is chosen: "Player" (not the login name: strangers in a lobby or the hub would read it);
   only what the game's font can show */
static void default_name(void)
{
    if (!g_coop.name[0]) SDL_strlcpy(g_coop.name, "Player", sizeof(g_coop.name));
    for (char* d = g_coop.name; *d; d++)
        if (!(SDL_isalnum((unsigned char)*d) || strchr(" -_.!?'()+", *d))) *d = '_';
}

static void off_line(const char* key, void* f) { fprintf((FILE*)f, "cast_custom_off = %s\n", key); }
static void appear_off_line(const char* key, void* f) { fprintf((FILE*)f, "appear_custom_off = %s\n", key); }
static void enemy_off_line(const char* key, void* f) { fprintf((FILE*)f, "enemy_custom_off = %s\n", key); }

static void emodel_line(const char* key, const char* val, void* f) { fprintf((FILE*)f, "%s = %s\n", key, val); }

static int write_ini(FILE* f, void* ud)
{
    (void)ud;
    for (size_t i = 0; i < SDL_arraysize(keys); i++) fprintf(f, "%s = %d\n", keys[i].key, *keys[i].val);
    fprintf(f, "cast_imports = 1\nbiorand_appear_imports = 1\n");   /* (the old Include Imported Models, not read since the imported games'
                                                                       checkboxes, import_<key>_shown: written on, so an older version
                                                                       takes the checked games' models too) */
    fprintf(f, "fixed_cam_version = 1\n");   /* fixed_cam_controls knows Combined (config_load) */
    fprintf(f, "defaults_version = 1\n");   /* the game's own file: no first-start detection ever again (recommend.h) */
    fprintf(f, "coop_join = %s\n", g_coop.join);
    fprintf(f, "coop_server_choice = %s\n", coop_server_key(g_coop.server_choice));   /* "Co-op Server" (coop.h COOP_SRV_*) */
    fprintf(f, "coop_server_custom = %s\n", g_coop.server_custom);
    fprintf(f, "coop_server = %s\n", g_coop.server);   /* the server in effect: what an older version reads */
    fprintf(f, "coop_server_version = 1\n");   /* an empty coop_server is a choice (config_load) */
    if (g_coop.name[0]) fprintf(f, "coop_name = %s\n", g_coop.name);
    if (nonzero(g_coop.pid, 16)) {   /* who we are in co-op: made once; its secret is in recvx.key (key_save) */
        fprintf(f, "coop_player_id = "); hex(f, g_coop.pid, 16);
        fprintf(f, "\n");
    }
    if (key_in_ini) write_key(f, NULL);   /* (recvx.key cannot be written: here as before, this file the owner's alone too) */
    hub_ini_write(f, 0);   /* hub_mute, hub_hide, hub_key (hub_identity, made on the first hub contact: recvx.key) */
    if (g_chd_iso.active) fprintf(f, "iso = %s\n", g_chd_iso.chd);   /* (the CHD chosen, played from its ISO this run: host.c) */
    else if (g_config.iso_path[0]) fprintf(f, "iso = %s\n", g_config.iso_path);
    if (g_chd_iso.chd[0] && g_chd_iso.iso[0]) {
        fprintf(f, "chd_iso_from = %lld %lld %s\n", (long long)g_chd_iso.chd_size, (long long)g_chd_iso.chd_mtime, g_chd_iso.chd);
        fprintf(f, "chd_iso_to = %lld %s\n", (long long)g_chd_iso.iso_size, g_chd_iso.iso);
    }
    if (g_chd_iso.noask) fprintf(f, "chd_iso_noask = %d\n", g_chd_iso.noask);
    if (ini_hd_dir[0]) fprintf(f, "hd_textures_dir = %s\n", ini_hd_dir);   /* not --hd-textures */
    if (g_import.dir[0]) fprintf(f, "import_dir = %s\n", g_import.dir);
    for (int s = 0; s < IMPORT_SOURCES; s++) if (g_import.iso[s][0]) fprintf(f, "import_%s_iso = %s\n", import_sources[s].key, g_import.iso[s]);
    for (int s = 0; s < IMPORT_SOURCES; s++)   /* (every game's, checked or not: absent means unchecked) */
        if (import_sources[s].cat == IMPORT_CAT_CHARACTERS) fprintf(f, "import_%s_shown = %d\n", import_sources[s].key, !((g_import_hidden >> s) & 1));
    fprintf(f, "import_shown_version = 1\n");   /* (absent: an older file, config_load) */
    if (g_import.noask) fprintf(f, "import_noask = %d\n", g_import.noask);
    if (g_import.dc_steve) fprintf(f, "import_%s_steve = %d\n", import_sources[IMPORT_DREAMCAST].key, g_import.dc_steve);
    if (g_lang) fprintf(f, "language = %s\n", lang_codes[g_lang]);
    if (g_biorand_cli_digest[0]) fprintf(f, "biorand_cli_digest = %s\n", g_biorand_cli_digest);
    if (g_biorand_skip[0]) fprintf(f, "biorand_skip = %s\n", g_biorand_skip);
    if (g_brn_notice_off) fprintf(f, "biorand_notice_off = 1\n");
    if (g_biorand_check_time) fprintf(f, "biorand_check_time = %lld\n", (long long)g_biorand_check_time);
    if (g_update_skip[0]) fprintf(f, "update_skip = %s\n", g_update_skip);
    if (g_whatsnew_seen[0]) fprintf(f, "whatsnew_seen = %s\n", g_whatsnew_seen);
    if (g_biorand_seed[0]) fprintf(f, "biorand_seed = %s\n", g_biorand_seed);
    fprintf(f, "enemy_rates = %s\n", enemy_rates_text());   /* "Custom"'s rates (enemies.h) */
    if (g_biorand_appear) fprintf(f, "biorand_appear = %d\n", g_biorand_appear);   /* (like biorand_seed: only once set, in the BIORAND menu) */
    if (enemy_cast_alone(&g_enemy_opts)) fprintf(f, "cast_monsters_alone = 1\n");   /* "Cutscene Monsters" without the cast (enemies.h) */
    if (!g_devcine_show) fprintf(f, "dev_cutscene_overlay = 0\n");   /* (only once turned off, in the --dev F6 window) */
    cast_off_write(0, cast_off, off_line, f);
    cast_off_write(1, cast_appear_off, appear_off_line, f);
    cast_off_write(2, g_enemy_opts.cast_enemy_off, enemy_off_line, f);
    emodel_ini_write(emodel_line, f);   /* "Enemy Models": a line per category not Original */
    bind_ini_write(f);
    wpn_ini_write(f);
    touch_ini_write(f);
    return 0;
}

/* Main thread only (settings_poll, and main() before the game thread starts); everyone else
   asks with settings_save_later(). Written to a temporary file and renamed over recvx.ini, so a
   crash or full disk never leaves a truncated file. */
int g_config_readonly;
void config_save(void)
{
    char p[1100];
    if (g_config_readonly) return;
    if (g_bench_hold) { g_bench_save_skipped = 1; return; }   /* the benchmark's temporary settings (bench_glue.c): written when they are back */
    SDL_CreateDirectory(g_config.save_dir);
    key_save();   /* (recvx.key, when its keys are new) */
    path(p, sizeof(p));
    if (pc_save_file(p, "w", write_ini, NULL) != 0) host_log("config: cannot write %s\n", p);
}
