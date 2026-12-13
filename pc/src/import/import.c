/* Imports from other games' discs: the F9 window's extraction thread, its manifest, and the
   converted player models for "You appear as" (import.h; docs/IMPORT_OUTBREAK.md). */
#include "import.h"
#include "../host/lang.h"
#include "../host/actors.h"
#include "../host/fileio.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void host_log(const char* fmt, ...);
void voice_import_load(int disc, const char* text);   /* host/voices.c */
void voice_monster_load(int imp, const char* text);

ImportSettings g_import;
ImportProgress g_import_progress;
volatile int g_import_reload;
const ImportSource import_sources[IMPORT_SOURCES] = {
    { "outbreak2", "Resident Evil Outbreak File #2", "SLUS-20984", IMPORT_CAT_CHARACTERS, NULL, NULL, IMPORT_OFFERED, NULL,
      { "Outbreak Characters", "Outbreak Cutscenes", "Outbreak Supporting Cast", "Outbreak Enemies" } },
    { "sles50306", "Resident Evil Code: Veronica X (Europe)", "SLES-50306", IMPORT_CAT_LANGUAGES,
      "French, German and Spanish, with cutscene subtitles. Import them from your own disc image of the European release (SLES-50306).", NULL },
    { "slus20184ru", "Resident Evil Code: Veronica X (Russian fan translation)", "SLUS-20184", IMPORT_CAT_LANGUAGES,
      "Russian fan translation by Brosko, with cutscene subtitles. Import it from your own disc image of the US release (SLUS-20184) with the Russian patch.",
      "Needs the US disc image with the Russian fan translation by Brosko: %s." },
    { "slpm65022", "Biohazard Code: Veronica Kanzenban (Japan)", "SLPM-65022", IMPORT_CAT_LANGUAGES,
      "Japanese, with cutscene subtitles. Import it from your own disc image of the Japanese release (SLPM-65022).",
      "Needs a Japanese disc image of Biohazard Code: Veronica Kanzenban: %s." },
    { "sles50306tr", "Resident Evil Code: Veronica X (Turkish fan translation)", "SLES-50306", IMPORT_CAT_LANGUAGES,
      "Turkish fan translation by Patriots \xC3\x87" "eviri, with cutscene subtitles. Import it from your own disc image of the European release (SLES-50306) with the Turkish patch.",
      "Needs the European disc image with the Turkish fan translation by Patriots \xC3\x87" "eviri: %s." },
    { "slus20184pt", "Resident Evil Code: Veronica X (Brazilian Portuguese fan translation)", "SLUS-20184", IMPORT_CAT_LANGUAGES,
      "Brazilian Portuguese fan translation by gledson999, with cutscene subtitles. Import it from your own disc image of the US release (SLUS-20184) with the patch.",
      "Needs the US disc image with the Brazilian Portuguese fan translation by gledson999: %s." },
    { "sles50306ar", "Resident Evil Code: Veronica X (Arabic fan translation)", "SLES-50306", IMPORT_CAT_LANGUAGES,
      "Arabic fan translation by Abdulaziz Al-Amri (SKZEZO EDITING), with cutscene subtitles. Import it from your own disc image of the European release (SLES-50306) with the Arabic patch.",
      "Needs the European disc image with the Arabic fan translation by Abdulaziz Al-Amri: %s." },
    { "slpm65022ko", "Biohazard Code: Veronica Kanzenban (Korean fan translation)", "SLPM-65022", IMPORT_CAT_LANGUAGES,
      "Korean fan translation, with cutscene subtitles. Import it from your own disc image of the Japanese release (SLPM-65022) with the Korean patch.",
      "Needs the Japanese disc image with the Korean fan translation: %s." },
    { "sles50306it", "Resident Evil Code: Veronica X (Italian fan translation)", "SLES-50306", IMPORT_CAT_LANGUAGES,
      "Italian fan translation by KimeraVX, with cutscene subtitles. Import it from your own disc image of the European release (SLES-50306) with the Italian patch.",
      "Needs the European disc image with the Italian fan translation by KimeraVX: %s." },
    { "umbrella", "Resident Evil: The Umbrella Chronicles", "RBUE08", IMPORT_CAT_CHARACTERS,
      "Chris, Jill, Rebecca, Richard, Kenneth, Billy, Carlos, Ada, HUNK and Wesker in their costumes, and the game's monsters. Import them from your own disc image of the US Wii release (RBUE08) in Dolphin's RVZ format.",
      "Needs a clean US disc image of Resident Evil: The Umbrella Chronicles in Dolphin's RVZ format: %s.", IMPORT_PLAYERS | IMPORT_NPCS | IMPORT_VOICES, "rvz",
      { "Umbrella Chronicles Characters", "Umbrella Chronicles Cutscenes", "Umbrella Chronicles Monsters and Others", "Umbrella Chronicles Enemies" } },
    { "dreamcast", "Resident Evil Code: Veronica (Dreamcast)", "T-1204N", IMPORT_CAT_CHARACTERS,
      "Steve with his Dreamcast hairstyle: his player model to play him or wear as a look, and his cutscene models, face and mouth moving as the game's own. Import them from your own disc image of the US Dreamcast release (disc 1) as a CUE, GDI or CHD image.",
      "Needs the US Dreamcast disc 1 of Resident Evil Code: Veronica as a CUE, GDI or CHD image: %s.", IMPORT_PLAYERS, "cue;gdi;chd;cd1",
      { "Dreamcast Models", "Dreamcast Models", "Dreamcast Models", "Dreamcast Models" } },
    { "darkside", "Resident Evil: The Darkside Chronicles", "SBDE08", IMPORT_CAT_CHARACTERS,
      "Claire, Leon, Chris, Krauser, Steve, Sherry, Alfred, Alexia, Annette, Ada, Manuela and others in their costumes, and the game's monsters. Import them from your own disc image of the US Wii release (SBDE08) in Dolphin's RVZ format.",
      "Needs a clean US disc image of Resident Evil: The Darkside Chronicles in Dolphin's RVZ format: %s.", IMPORT_PLAYERS | IMPORT_NPCS | IMPORT_VOICES, "rvz",
      { "Darkside Chronicles Characters", "Darkside Chronicles Cutscenes", "Darkside Chronicles Monsters and Others", "Darkside Chronicles Enemies" } },
};

const char* import_filter_name(int src)
{
    const char* e = src >= 0 && src < IMPORT_SOURCES ? import_sources[src].ext : NULL;
    return !e ? "PS2 disc image (*.iso, *.chd)" : !strcmp(e, "rvz") ? "Wii disc image, Dolphin RVZ (*.rvz)" : "Dreamcast disc image (*.cue, *.gdi, *.chd, *.cd1)";
}
const char* import_filter_pattern(int src)
{
    const char* e = src >= 0 && src < IMPORT_SOURCES ? import_sources[src].ext : NULL;
    return e ? e : "iso;chd";
}

#define ITEMS_MAX 1024

/* ini import_dir, else <mods>/import (RECVX_MODS, default ./mods) */
static void source_dir(int src, char* out, int n)
{
    const char* mods = SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods";
    if (g_import.dir[0]) snprintf(out, n, "%s/%s", g_import.dir, import_sources[src].key);
    else snprintf(out, n, "%s/import/%s", mods, import_sources[src].key);
}
void import_source_dir(int src, char* out, int n) { source_dir(src, out, n); }
void import_base_dir(char* out, int n)   /* (the co-op hub's saved room goes in <it>/hub: hub_room.c) */
{
    const char* mods = SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods";
    if (g_import.dir[0]) snprintf(out, n, "%s", g_import.dir);
    else snprintf(out, n, "%s/import", mods);
}
void import_voices_path(int src, char* out, int n)
{
    char d[1100];
    source_dir(src, d, sizeof(d));
    snprintf(out, n, "%s/voices.txt", d);
}
int import_present(int src)
{
    char d[1100];
    source_dir(src, d, sizeof(d));
    return SDL_GetPathInfo(d, NULL);
}

/* <dir>/<source>/manifest.txt: a header, then one line per model:
   item|id|name|variant|ok|nodes|meshes|verts|tris|textures|player|female|note
   The header's version: 2 since the models' single triangles are joined into strips (impmodel.c join_tris; Umbrella
   Chronicles' zombie EZ00 drew 5631 one-triangle strips, its Smoother Motion and draws cost 4 x a frame);
   3 since Umbrella Chronicles' see-through strips are joined per texture (impmodel.c see_pack; Carlos's hair and lashes:
   1014 strips, each drawn and depth-sorted on its own, -> 132); 4 since the Wii models' strips whose translucent material culls back
   faces are drawn from the front only (ImpStrip.front: the hair's inner cards showed dark through the outer ones). Whether an
   import must be made again: its version.txt against import_versions (import_old), not this */
#define MANIFEST_VERSION 4
typedef struct Save { int src, n; const ImportItem* it; const char* iso; } Save;

static int write_manifest(FILE* f, void* ud)
{
    const Save* s = ud;
    char when[64];
    time_t t = time(NULL);
    strftime(when, sizeof(when), "%Y-%m-%d %H:%M", localtime(&t));
    fprintf(f, "# recvx import manifest %d: %s (%s)\nsource|%s\niso|%s\nwhen|%s\n", MANIFEST_VERSION, import_sources[s->src].title,
            import_sources[s->src].serial, import_sources[s->src].key, s->iso, when);
    for (int i = 0; i < s->n; i++) {
        const ImportItem* x = &s->it[i];
        fprintf(f, "item|%s|%s|%s|%d|%d|%d|%d|%d|%d|%d|%d|%s\n", x->id, x->name, x->variant, x->ok, x->nodes, x->meshes,
                x->verts, x->tris, x->textures, x->player, x->female, x->note);
    }
    return ferror(f) ? -1 : 0;
}

/* Version 1 (the table's first): an import before it lacks, Umbrella Chronicles' and Darkside's, the hair drawn as on the Wii
   (manifest 4: the strips whose translucent material culls back faces from the front only), the faster drawing of joined strips
   (manifest 2, 3), the monsters' own sounds (monsters.txt), Umbrella Chronicles' clean grunts and speakers (voices.txt 2); the
   others nothing but the version itself (asked once, so that every import is of a known version from now on) */
#define MARK "the version mark only"
const ImportVersion import_versions[IMPORT_SOURCES] = {
    [IMPORT_OUTBREAK2] = { 1, MARK }, [IMPORT_SLES50306] = { 1, MARK }, [IMPORT_SLUS20184RU] = { 1, MARK }, [IMPORT_SLPM65022] = { 1, MARK },
    [IMPORT_SLES50306TR] = { 1, MARK }, [IMPORT_SLUS20184PT] = { 1, MARK }, [IMPORT_SLES50306AR] = { 1, MARK }, [IMPORT_SLPM65022KO] = { 1, MARK },
    [IMPORT_SLES50306IT] = { 1, MARK }, [IMPORT_UMBRELLA] = { 1, "hair, voice lines and monster sounds" }, [IMPORT_DREAMCAST] = { 1, MARK },
    [IMPORT_DARKSIDE] = { 1, "hair and monster sounds" },
};
#undef MARK

int import_versions_sum(void)
{
    int s = 0;
    for (int i = 0; i < IMPORT_SOURCES; i++) s += import_versions[i].ver;
    return s;
}

int import_ask(void)
{
    if (g_import.noask == import_versions_sum()) return 0;   /* (DON'T ASK AGAIN at these versions) */
    for (int s = 0; s < IMPORT_SOURCES; s++)
        if (import_old(s)) return 1;
    return 0;
}

int import_version(int src)
{
    char p[1100], line[64];
    int v = 0;
    FILE* f;
    source_dir(src, p, sizeof(p));
    SDL_strlcat(p, "/version.txt", sizeof(p));
    if (!(f = pc_fopen(p, "r"))) return 0;
    if (!fgets(line, sizeof(line), f) || sscanf(line, "recvx import version %d", &v) != 1 || v < 0) v = 0;
    fclose(f);
    return v;
}

static int put_version(FILE* f, void* ud) { return fprintf(f, "recvx import version %d\n", *(const int*)ud) > 0 ? 0 : -1; }

int import_old(int src)
{
    char d[1100], p[1200];
    int have = 0;
    if (src < 0 || src >= IMPORT_SOURCES) return 0;
    source_dir(src, d, sizeof(d));
    if (import_sources[src].cat == IMPORT_CAT_LANGUAGES)   /* (its languages' folders, written last: lang.c) */
        for (int l = 1; l < LANG_COUNT && !have; l++) { snprintf(p, sizeof(p), "%s/%s/lang.txt", d, lang_codes[l]); have = SDL_GetPathInfo(p, NULL); }
    else { snprintf(p, sizeof(p), "%s/manifest.txt", d); have = SDL_GetPathInfo(p, NULL); }
    return have && import_version(src) < import_versions[src].ver;
}

int import_id_ok(const char* id)
{
    if (!*id) return 0;
    for (; *id; id++)
        if (!SDL_isalnum((unsigned char)*id) && *id != '_') return 0;
    return 1;
}

int import_results(int src, ImportItem* out, int max, char* when, int wn)
{
    char p[1100], line[512];
    int n = 0;
    source_dir(src, p, sizeof(p));
    SDL_strlcat(p, "/manifest.txt", sizeof(p));
    FILE* f = import_sources[src].cat == IMPORT_CAT_CHARACTERS ? pc_fopen(p, "r") : NULL;
    if (when && wn) when[0] = 0;
    if (!f) return 0;
    while (fgets(line, sizeof(line), f) && n < max) {
        char* c = strpbrk(line, "\r\n");
        if (c) *c = 0;
        if (!strncmp(line, "when|", 5) && when) snprintf(when, wn, "%s", line + 5);
        if (strncmp(line, "item|", 5)) continue;
        char* fld[13] = { 0 };
        int k = 0;
        for (char* s = line + 5; s && k < 13; k++) { fld[k] = s; s = strchr(s, '|'); if (s) *s++ = 0; }
        if (k < 12 || !import_id_ok(fld[0])) continue;
        ImportItem* x = &out[n++];
        memset(x, 0, sizeof(*x));
        snprintf(x->id, sizeof(x->id), "%s", fld[0]);
        snprintf(x->name, sizeof(x->name), "%s", fld[1]);
        snprintf(x->variant, sizeof(x->variant), "%s", fld[2]);
        x->ok = atoi(fld[3]); x->nodes = atoi(fld[4]); x->meshes = atoi(fld[5]); x->verts = atoi(fld[6]);
        x->tris = atoi(fld[7]); x->textures = atoi(fld[8]); x->player = atoi(fld[9]); x->female = atoi(fld[10]);
        snprintf(x->note, sizeof(x->note), "%s", fld[11] ? fld[11] : "");
        x->group = src == IMPORT_UMBRELLA || src == IMPORT_DARKSIDE ? uc_group(x->id) : src == IMPORT_DREAMCAST ? IMPORT_GROUP_PLAYERS : ob2_group(x->id);
    }
    fclose(f);
    return n;
}

/* <dir>/version.txt: the version this import is made with (import_versions) */
static void write_version(int src, const char* dir)
{
    char p[1200];
    int v = import_versions[src].ver;
    snprintf(p, sizeof(p), "%s/version.txt", dir);
    if (pc_save_file(p, "w", put_version, &v)) host_log("import: cannot write %s\n", p);
}

int import_run(int src, int what)
{
    static ImportItem items[ITEMS_MAX];
    char dir[1100], p[1200];
    int n = 0, r;
    ImportProgress* pg = &g_import_progress;
    pg->done = pg->total = pg->failed = 0;
    snprintf(pg->phase, sizeof(pg->phase), tr("Reading disc..."));
    source_dir(src, dir, sizeof(dir));
    SDL_CreateDirectory(dir);   /* (creates the parents too) */
    if (import_sources[src].cat == IMPORT_CAT_LANGUAGES) {
        r = lang_extract(src, g_import.iso[src], dir);
        host_log("import: %s: %s\n", import_sources[src].key, pg->phase);
        if (r >= 0) write_version(src, dir);
        return r;
    }
    what &= import_sources[src].offered;
    r = src == IMPORT_UMBRELLA ? uc_extract(g_import.iso[src], dir, what, items, ITEMS_MAX, &n)
        : src == IMPORT_DREAMCAST ? dc_extract(g_import.iso[src], dir, what, items, ITEMS_MAX, &n)
        : src == IMPORT_DARKSIDE ? dsc_extract(g_import.iso[src], dir, what, items, ITEMS_MAX, &n)
        : ob2_extract(g_import.iso[src], dir, what, items, ITEMS_MAX, &n);
    if (r < 0) { host_log("import: %s: %s\n", import_sources[src].key, pg->phase); return -1; }
    Save s = { src, n, items, g_import.iso[src] };
    snprintf(p, sizeof(p), "%s/manifest.txt", dir);
    if (pc_save_file(p, "w", write_manifest, &s)) host_log("import: cannot write %s\n", p);
    write_version(src, dir);
    int players = 0;
    for (int i = 0; i < n; i++) {
        players += items[i].player != 0;
        if (!items[i].ok || items[i].note[0]) host_log("import: %s %s: %s\n", items[i].id, items[i].ok ? "written" : "FAILED", items[i].note);
    }
    snprintf(pg->phase, sizeof(pg->phase), tr("Imported %d of %d models; %d playable models."), n - r, n, players);
    host_log("import: %s: %d models extracted to %s, %d failed, %d usable as player models\n", import_sources[src].key, n - r, dir, r, players);
    return r;
}

static int run_src, run_what;
static int SDLCALL run_thread(void* ud)
{
    (void)ud;
    g_import_progress.result = import_run(run_src, run_what);
    __atomic_store_n(&g_import_progress.running, 0, __ATOMIC_RELEASE);
    return 0;
}

int import_start(int src, int what)
{
    int idle = 0;   /* (the overlay's F9 and the IMPORT screen: main and game thread) */
    if (!__atomic_compare_exchange_n(&g_import_progress.running, &idle, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
    run_src = src; run_what = what;
    SDL_Thread* t = SDL_CreateThread(run_thread, "import", NULL);
    if (!t) { g_import_progress.running = 0; return 0; }
    SDL_DetachThread(t);
    return 1;
}

int dc_part_path(char* out, int n)
{
    char dir[1100];
    source_dir(IMPORT_DREAMCAST, dir, sizeof(dir));
    SDL_snprintf(out, (size_t)n, "%s/%s/%s.part", dir, DC_PART_ID, DC_PART_ID);
    return SDL_GetPathInfo(out, NULL);
}

/* ---------------------------------------------------------------- "You appear as" */
void import_registry_load(void)
{
    static ImportItem items[ITEMS_MAX];
    int k = actor_import_n, full = 0, part = 0;   /* (we are the only writer) */
    for (int src = 0; src < IMPORT_SOURCES; src++) {
        char dir[1100];
        int n = import_results(src, items, ITEMS_MAX, NULL, 0);
        if (import_old(src)) host_log("import: %s: an older import (version %d, %d needed); import it again (EXTRA > IMPORT): %s\n", import_sources[src].key,
                                      import_version(src), import_versions[src].ver, import_versions[src].why);
        source_dir(src, dir, sizeof(dir));
        for (int g = 0; g < IMPORT_GROUPS; g++)   /* grouped (the manifest is in disc order): the lobby's list shows the groups */
        for (int i = 0; i < n; i++) {
            char file[1200], name[96];
            int j;
            if (!items[i].player || (items[i].group > 0 ? items[i].group : 0) != g || !(import_sources[src].offered & (1 << g))) continue;
            unsigned char type = 0, ver = 0;   /* (a model in the game's own format: its record's type, as a catalogue entry) */
            int listed = 1;
            if (src == IMPORT_DREAMCAST && !strcmp(items[i].id, DC_PART_ID)) { part = items[i].ok && dc_part_path(file, sizeof(file)); continue; }   /* (not an
                entry: the look COOP_CHR_DC, actors.h) */
            if (items[i].player == 3 && !(src == IMPORT_DREAMCAST && (listed = dc_model(items[i].id, &type, &ver)))) continue;
            SDL_snprintf(file, sizeof(file), "%s/%s/%s.%s", dir, items[i].id, items[i].id, items[i].player == 3 ? "rdx" : "cvxm");
            for (j = 0; j < k && strcmp(actor_import_file[j], file); j++) {}
            if (j < k) continue;   /* listed already: it keeps its place (a later extraction appends) */
            if (k == ACTOR_IMPORT_MAX) { full++; continue; }
            if (items[i].variant[0]) SDL_snprintf(name, sizeof(name), "%s (%s)", items[i].name, items[i].variant);
            else SDL_snprintf(name, sizeof(name), "%s", items[i].name);
            char *f = SDL_strdup(file), *nm = SDL_strdup(name);   /* never freed: the game may show it any time */
            if (!f || !nm) { SDL_free(f); SDL_free(nm); full++; continue; }
            actor_import_file[k] = f;
            actor_import_group[k] = (unsigned char)(listed == 2 ? ACTOR_GROUP_UNLISTED : items[i].group >= 0 ? items[i].group : 0);
            actor_import_src[k] = (unsigned char)src;
            actor_import_heading[k] = import_sources[src].groups[actor_import_group[k] & 3];
            actor_imports[k] = (ActorModel){ .name = nm, .anim = items[i].female ? ANIM_FEMALE : ANIM_MALE, .id = type, .mdlver = ver };
            k++;
        }
    }
    for (int v = 0; v < 4; v++) {   /* the voice lines of Umbrella Chronicles and The Darkside Chronicles (host/voices.c, discs 3 and 4), then
        their monsters' sounds (monsters.txt): the lists, none without */
        char p[1200];
        FILE* f;
        long len = 0;
        char* t = NULL;
        import_voices_path(v & 1 ? IMPORT_DARKSIDE : IMPORT_UMBRELLA, p, sizeof(p));
        if (v >= 2 && strrchr(p, '/')) strcpy(strrchr(p, '/') + 1, "monsters.txt");
        if ((f = pc_fopen(p, "rb"))) {
            if (!fseek(f, 0, SEEK_END) && (len = ftell(f)) > 0 && len < (4 << 20) && !fseek(f, 0, SEEK_SET) && (t = malloc((size_t)len + 1)) &&
                fread(t, 1, (size_t)len, f) == (size_t)len) t[len] = 0;
            else { free(t); t = NULL; }
            fclose(f);
        }
        if (v < 2) voice_import_load(3 + v, t);
        else voice_monster_load(v - 2, t);
        free(t);
    }
    if (full) host_log("import: the list of imported models is full (%d): %d more not listed\n", ACTOR_IMPORT_MAX, full);
    if (part != actor_dc_part) host_log("import: the Dreamcast Steve's player model %s\n", part ? "is there" : "is gone");
    __atomic_store_n(&actor_dc_part, part, __ATOMIC_RELEASE);
    if (k != actor_import_n) host_log("import: %d imported player models listed\n", k);
    __atomic_store_n(&actor_import_n, k, __ATOMIC_RELEASE);
}
