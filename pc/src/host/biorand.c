/* BioRand packs: the folder, its seed, whether the loader serves it (biorand.h). Any thread; biorand_scan at
   the start and on the title menu (lobby_glue.c), the rest reads its result. */
#include "../ps2_platform.h"
#include "biorand.h"
#include "brn.h"
#include "modpack.h"
#include "settings.h"
#include "../../include/pc_parse.h"
#include "../net/biorand_dl.h"
#include "biorand_opts.h"
#include "spoiler.h"
#include "lang.h"
#include "fileio.h"
#include "cast.h"
#include "../audio/audio.h"
#include "../import/chd.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static struct {
    int pack, seed;
    unsigned int id;
    char text[24];
    char str[BIORAND_SEED_LEN + 1];   /* the log's whole seed string when it is one we can decode, else "" */
    int game;                         /* this game plays the pack (biorand_game) */
} br = { .seed = -1 };

static const char* mods_dir(void) { return SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods"; }

static unsigned int fnv(unsigned int h, const void* p, size_t n)
{
    const unsigned char* b = p;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}

/* The identity: log_pl0.txt (the seed line with every option, the spoiler of every item and door) and the room
   files' names and sizes, not their bytes (ponytail: a pack is ~1.4 GB; hash the contents if two packs ever share
   a log). */
/* A pack is a mod pack (modpack.h) the loader serves while the game plays BioRand. BioRand Classic writes no mod.ini:
   such a pack gets this one, every game patch the classic packs count on and the title picture left out (its colours
   come out broken; the disc's, or an HD pack's, shows). A mod.ini in the folder replaces it whole. */
static const char legacy_ini[] = "[mod]\nkind = biorand\nignore = ADV.AFS/2\n"
                                 "[behaviours]\nrifle_ammo_stack = 1\nnosferatu_cure = 1\nbox_key_items = 1\nscript_weapon_skip = 1\nstart_kit = 1\n";

extern int g_dev_mode;   /* (bindings.c) */
int biorand_shown(void) { return g_dev_mode; }

void biorand_scan(void)
{
    char dir[1100], path[1200], line[256];
    char** list;
    int n = 0, i, rooms = 0, seed = -1, log = 0;
    unsigned int id = 2166136261u, sum = 0;
    FILE* f;
    if (!g_dev_mode) {   /* hidden: no pack, so nothing of BioRand is shown or read */
        br.pack = 0, br.seed = -1, br.id = 0, br.text[0] = br.str[0] = 0;
        pack_select(NULL, NULL, NULL);
        return;
    }
    snprintf(dir, sizeof(dir), "%s/biorand", mods_dir());
    if ((list = SDL_GlobDirectory(dir, "RM_*.RDX", SDL_GLOB_CASEINSENSITIVE, &n))) {
        for (i = 0; i < n; i++) {
            SDL_PathInfo pi;
            snprintf(path, sizeof(path), "%s/%s", dir, list[i]);
            if (!SDL_GetPathInfo(path, &pi)) continue;
            sum += fnv(fnv(2166136261u, list[i], strlen(list[i])), &pi.size, sizeof(pi.size));   /* in any order */
            rooms++;
        }
        SDL_free(list);
    }
    br.str[0] = 0;
    snprintf(path, sizeof(path), "%s/log_pl0.txt", dir);
    if ((f = pc_fopen(path, "rb"))) {
        size_t k;
        unsigned char buf[4096];
        log = 1;
        while (fgets(line, sizeof(line), f)) {   /* "    Seed: R840-0KR3-T4HH..." (line 2; BaseRandomiser.GenerateRdts) */
            const char* l = line + strspn(line, " \t");
            if (!strncmp(l, "Seed: ", 6)) {
                BioOpts o;
                seed = pc_biorand_seed(l + 6);
                l += 6;
                snprintf(br.str, sizeof(br.str), "%.*s", (int)strcspn(l, " \t\r\n"), l);
                if (strlen(br.str) != BIORAND_SEED_LEN || biorand_seed_decode(br.str, &o)) br.str[0] = 0;   /* (co-op sends it) */
                break;
            }
        }
        rewind(f);
        while ((k = fread(buf, 1, sizeof(buf), f)) > 0) id = fnv(id, buf, k);
        fclose(f);
    }
    id = fnv(id, &sum, sizeof(sum));
    br.seed = rooms || log ? seed : -1;
    br.id = rooms || log ? (id ? id : 1) : 0;
    if (br.seed >= 0) snprintf(br.text, sizeof(br.text), "seed %d", br.seed);
    else br.text[0] = 0;
    br.pack = rooms || log;
    pack_select(br.pack ? dir : NULL, legacy_ini, biorand_active);   /* the loader's pack (modpack.h); legacy: no mod.ini */
    if (br.pack) host_log("biorand: pack in %s: %d room files, %s (id %08x); the co-op rule BIORAND %s\n", dir, rooms,
                          br.seed >= 0 ? br.text : "seed unknown", br.id, g_config.biorand ? "on" : "off");
}

int biorand_pack(void) { return br.pack; }
int biorand_seed(void) { return br.seed; }
unsigned int biorand_id(void) { return br.id; }
const char* biorand_seed_text(void)   /* (shown: in the language) */
{
    static char t[64];
    if (br.seed < 0) return "";
    snprintf(t, sizeof(t), tr("seed %d"), br.seed);
    return t;
}
const char* biorand_seed_string(void) { return br.str; }

/* this game's state; a co-op guest follows the host (coop_biorand: the host's choice, checked against our pack) */
int biorand_active(void)
{
    int c;
    if (!br.pack) return 0;
    c = coop_biorand();
    return c >= 0 ? c : br.game;
}

void biorand_game(int on)
{
    if (br.game != !!on) host_log("biorand: this game %s BioRand\n", on ? "plays" : "does not play");
    br.game = !!on;
}

int biorand_next(void)
{
    if (pc_in_game() || coop_biorand() >= 0) return biorand_active();
    return br.pack && (br.game || g_config.biorand);
}

/* the setting changes at the title only: a game running has its room files */
const char* biorand_locked(void)
{
    if (!br.pack) return BIORAND_NO_PACK;
    if (pc_in_game()) return "Only at the title screen.";
    if (coop_biorand() >= 0) return "The co-op host decides.";
    return NULL;
}

int biorand_setting(void) { return g_config.biorand; }

/* ---------------------------------------------------------------- generating */
/* p made absolute from the current directory (where the game reads it from) */
static void abs_path(const char* p, char* out, int n)
{
    char* cwd;
    if (p[0] == '/' || p[0] == '\\' || (p[0] && p[1] == ':') || !(cwd = SDL_GetCurrentDirectory())) { snprintf(out, n, "%s", p); return; }
    snprintf(out, n, "%s%s", cwd, p[0] == '.' && (p[1] == '/' || p[1] == '\\') ? p + 2 : p);   /* (SDL ends it with a separator) */
    SDL_free(cwd);
}

static void mods_abs(char* out, int n)
{
    abs_path(mods_dir(), out, n);
    SDL_CreateDirectory(out);
}

int biorand_mods_free_mb(void)
{
    char m[1100];
    const char* test = SDL_getenv("RECVX_BIORAND_FREE_MB_TEST");   /* test aid: the free space to assume, in MB */
    mods_abs(m, sizeof(m));
    return test ? SDL_atoi(test) : biorand_free_mb(m);
}

int biorand_iso_known(void) { return g_config.iso_path[0] != 0; }

/* BIORAND_CONFIG: <save>/biorand/settings.json, ours only (BioRand's GUI keeps its own). generateCvPcMod: the PC mod
   folder, not a PS2 image; disableCustomContent: BioRand's custom data folder is always the default config folder,
   so off, one seed gives one pack everywhere. The CLI adds seedCv and lastSelectedGame; rewritten each run. */
int biorand_generate(const char* seed_string)
{
    char dir[1100], cfg[1200], iso[1100], mods[1100];
    const char* test = SDL_getenv("RECVX_BIORAND_ISO_TEST");   /* test aid: another image for the CLI (a bad path) */
    SDL_IOStream* f;
    int ok;
    {   /* the CLI reads the disc itself: an ISO only (a CHD is the game's own, import/chd.c) */
        FILE* d = pc_fopen(test ? test : g_config.iso_path, "rb");
        ok = d && chd_magic(d);
        if (d) fclose(d);
        if (ok) { host_log("biorand: the disc image is a CHD; BioRand reads an ISO only\n"); return -2; }
    }
    abs_path(g_config.save_dir, dir, sizeof(dir));
    snprintf(cfg, sizeof(cfg), "%s/biorand", dir);
    SDL_CreateDirectory(cfg);
    snprintf(cfg, sizeof(cfg), "%s/biorand/settings.json", dir);
    f = SDL_IOFromFile(cfg, "wb");
    ok = f && SDL_IOprintf(f, "{\n  \"lastSelectedGame\": 3,\n  \"generateCvPcMod\": true,\n  \"disableCustomContent\": true\n}\n") > 0;
    if (f && !SDL_CloseIO(f)) ok = 0;
    if (!ok) { host_log("biorand: cannot write %s\n", cfg); return -1; }
    abs_path(test ? test : g_config.iso_path, iso, sizeof(iso));
    mods_abs(mods, sizeof(mods));
    return biorand_cli_generate(seed_string, iso, mods, cfg);
}

/* ---------------------------------------------------------------- the automatic update check (biorand.h) */
static int auto_tried, auto_offered;
static char auto_latest[BRDL_DIGEST_CAP];

void biorand_auto_check(void)
{
    const char* e = SDL_getenv("RECVX_UPDATE_CHECK");
    int64_t now = (int64_t)time(NULL);
    if (auto_tried || !BIORAND_GENERATES || !g_config.update_check || (e && !strcmp(e, "0"))) return;
    auto_tried = 1;
    if (!biorand_cli_present()) return;   /* (none: the screens offer the download themselves) */
    if (!brdl_auto_due(g_biorand_check_time, now)) { host_log("biorand: automatic update check: the last was %lld s ago\n", (long long)(now - g_biorand_check_time)); return; }
    if (biorand_auto_start()) host_log("biorand: automatic update check started\n");
}

int biorand_auto_offer(void)
{
    if (auto_offered || biorand_auto_state(auto_latest) != BRDL_AUTO_ANSWERED) return 0;
    auto_offered = 1;
    if (!biorand_cli_present() || !brdl_auto_newer(auto_latest, g_biorand_cli_digest, g_biorand_skip)) return 0;
    host_log("biorand: automatic update check: offering nightly %s\n", auto_latest);
    return 1;
}

void biorand_auto_skip(void)
{
    SDL_strlcpy(g_biorand_skip, auto_latest, sizeof(g_biorand_skip));
    settings_save_later();
    host_log("biorand: skipping nightly %s\n", g_biorand_skip);
}

int biorand_toggle(void)
{
    if (biorand_locked()) return 0;
    g_config.biorand ^= 1;
    settings_save_later();
    host_log("biorand: %s at the title (%s)\n", g_config.biorand ? "on" : "off", br.seed >= 0 ? br.text : "seed unknown");
    return 1;
}

/* BioRand's PS2 build patches rifle stacking in; its amounts count on it (a pack's mod.ini rifle_ammo_stack) */
int biorand_rifle_stack(void) { return g_config.rifle_stack || pack_behaviour(BH_RIFLE_STACK); }

void* biorand_room0(int* size)
{
    char path[1200];
    unsigned char *in = NULL, *d = NULL;
    long n, cap = 4 << 20, m = -1;
    FILE* f;
    if (!pack_path()) return NULL;
    snprintf(path, sizeof(path), "%s/RM_0000.RDX", pack_path());
    if (!(f = pc_fopen(path, "rb"))) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0 && n < (32 << 20) && (in = malloc(n)) && (d = malloc(cap)) && fread(in, 1, n, f) == (size_t)n) m = pc_prs_expand(in, n, &d, &cap);
    fclose(f);
    free(in);
    if (m < 0x80) { free(d); return NULL; }
    *size = (int)m;
    return d;
}

/* ---------------------------------------------------------------- the spoiler log (spoiler.h) */
/* read once per pack: again only when its identity (biorand_id) or the log's size or time changed. One block on the
   heap, freed when it is read again and at the exit */
static struct { Spoiler* sp; unsigned int id; long long size, mtime; int state; } sl;   /* state: SPOILER_* */

static void spoiler_free(void) { free(sl.sp); sl.sp = NULL; sl.id = 0; sl.state = SPOILER_NONE; }

const Spoiler* biorand_spoiler(int* state)
{
    static int registered;
    unsigned int id = brn_playing() ? (unsigned int)pack_ini()->id : biorand_id();
    char path[1200];
    SDL_PathInfo pi;
    char* text = NULL;
    FILE* f;
    long n = -1;
    if (pack_path()) snprintf(path, sizeof(path), "%s/%s", pack_path(), brn_playing() ? "spoiler.txt" : "log_pl0.txt");   /* (a native run's: its own log, same syntax) */
    else snprintf(path, sizeof(path), "%s/biorand/log_pl0.txt", mods_dir());   /* (no pack: missing, as before) */
    if (!SDL_GetPathInfo(path, &pi)) pi.size = (Uint64)-1, pi.modify_time = 0;
    if (sl.state != SPOILER_NONE && sl.id == id && sl.size == (long long)pi.size && sl.mtime == (long long)pi.modify_time) {
        *state = sl.state;
        return sl.sp;
    }
    if (!registered++) atexit(spoiler_free);
    spoiler_free();
    sl.id = id; sl.size = (long long)pi.size; sl.mtime = (long long)pi.modify_time;
    sl.state = SPOILER_MISSING;
    if ((f = pc_fopen(path, "rb"))) {
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        fseek(f, 0, SEEK_SET);
        sl.state = SPOILER_BROKEN;
        if (n >= 0 && n <= (4 << 20) && (text = malloc((size_t)n + 1)) && fread(text, 1, (size_t)n, f) == (size_t)n &&
            (sl.sp = malloc(sizeof(Spoiler))) && !spoiler_parse(text, (size_t)n, sl.sp))
            sl.state = SPOILER_OK;
        fclose(f);
        free(text);
        if (sl.state != SPOILER_OK) { free(sl.sp); sl.sp = NULL; }
    }
    host_log("biorand: spoiler log %s: %s", path, sl.state == SPOILER_OK ? "read" : sl.state == SPOILER_MISSING ? "missing" : "not a BioRand log");
    if (sl.sp) host_log(" (%d spots, %d rooms, %d segments%s)", sl.sp->nitem, sl.sp->nroom, sl.sp->nseg, sl.sp->truncated ? ", cut" : "");
    host_log("\n");
    *state = sl.state;
    return sl.sp;
}

/* ---------------------------------------------------------------- "Show Randomized Item Models" (pc/glue/itemmdl_glue.c)
   Per item id: the ground model (MLB) of its first item record in the room files as the game loads them, and the texture
   list room.c uploads for it (pc_room_items), copied out of the room files once per run on a thread of its own when the
   setting first wants them. Nothing derived from the disc is written anywhere. */
static BrItemModel imodel[256];
static int istate;   /* 0 not read, 1 reading, 2 ready */

static void item_room(int room, const unsigned char* d, int n, void* ud)
{
    PcRoomItem it[64];
    int c = pc_room_items(d, (uint32_t)n, it, 64), *found = ud;
    for (int i = 0; i < c; i++) {
        BrItemModel* m = &imodel[it[i].id & 255];
        unsigned char* b;
        if (it[i].id > 255 || m->mlb || it[i].mlen < 16 || it[i].mlen > (1u << 20) || it[i].tlen > (4u << 20)) continue;
        if (!(b = malloc(it[i].mlen + it[i].tlen + 8))) continue;
        memcpy(b, d + it[i].moff, it[i].mlen);
        memcpy(b + it[i].mlen, d + it[i].toff, it[i].tlen);
        memset(b + it[i].mlen + it[i].tlen, 0xFF, 8);   /* a chunk code -1 ends the list (a file's last list has none) */
        m->tex = it[i].tlen ? b + it[i].mlen : NULL;
        m->mlen = (int)it[i].mlen;
        m->tlen = it[i].tlen ? (int)it[i].tlen + 8 : 0;
        m->mmis = (int)(it[i].moff & 63);
        m->tmis = (int)(it[i].toff & 63);
        m->room = room;
        m->mlb = b;
        ++*found;
    }
}

static int SDLCALL item_scan(void* ud)
{
    Uint64 t0 = SDL_GetTicks();
    int found = 0, n = room_each(item_room, &found, 0);
    size_t bytes = 0;
    (void)ud;
    for (int i = 0; i < 256; i++) bytes += imodel[i].mlb ? (size_t)(imodel[i].mlen + imodel[i].tlen) : 0;
    host_log("biorand: item models: %d item ids with a ground model in %d room files, %u KB (%u ms)\n", found, n, (unsigned)(bytes >> 10),
             (unsigned)(SDL_GetTicks() - t0));
    __atomic_store_n(&istate, 2, __ATOMIC_RELEASE);   /* (none found: none shown this run) */
    return 0;
}

int biorand_item_models_want(void)
{
    uint32_t lsn, size;
    int s = __atomic_load_n(&istate, __ATOMIC_ACQUIRE);
    if (s || !biorand_item_models_on()) return s == 2;   /* (read only once a BioRand game plays) */
    if (!g_config.iso_path[0] || !adx_afs_locate(17, 204, &lsn, &size)) return 0;   /* (the disc's room archive not open yet) */
    __atomic_store_n(&istate, 1, __ATOMIC_RELEASE);
    SDL_Thread* t = SDL_CreateThread(item_scan, "itemmodels", NULL);
    if (t) SDL_DetachThread(t);
    else __atomic_store_n(&istate, 0, __ATOMIC_RELEASE);
    return 0;
}

int biorand_item_models_on(void) { return g_config.item_models && (biorand_active() || brn_playing()); }   /* (legacy or native) */
double biorand_ms(void) { return (double)SDL_GetTicksNS() / 1e6; }

const BrItemModel* biorand_item_model(int id)
{
    return __atomic_load_n(&istate, __ATOMIC_ACQUIRE) == 2 && id >= 0 && id < 256 && imodel[id].mlb ? &imodel[id] : NULL;
}
