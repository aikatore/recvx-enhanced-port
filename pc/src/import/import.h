/* Importing assets from other games' discs (F9 window; docs/IMPORT_OUTBREAK.md) and other releases of this
   game (languages; docs/LANGUAGES.md). The user's own disc image is read in place; what is extracted goes to
   <dir>/<source>/ (default mods/import), never into the repository. Sources: Resident Evil Outbreak File #2
   (SLUS-20984, characters), Resident Evil: The Umbrella Chronicles (RBUE08, characters), Code: Veronica's Dreamcast release
   (T-1204N, Steve's cutscene model; docs/IMPORT_DREAMCAST.md), Resident Evil: The Darkside Chronicles (SBDE08, characters;
   docs/IMPORT_DARKSIDE.md); languages from Resident Evil Code: Veronica X European (SLES-50306), the US disc with
   the Russian fan translation by Brosko (SLUS-20184), Biohazard Code: Veronica Kanzenban (SLPM-65022), the European
   disc with the Turkish fan translation by Patriots Çeviri (SLES-50306), the US disc with the Brazilian Portuguese
   fan translation by gledson999 (SLUS-20184), the European disc with the Arabic fan translation by Abdulaziz Al-Amri
   (SLES-50306), the Japanese disc with the Korean fan translation (SLPM-65022) and the European disc with the Italian
   fan translation by KimeraVX (SLES-50306). */
#pragma once
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { IMPORT_OUTBREAK2, IMPORT_SLES50306, IMPORT_SLUS20184RU, IMPORT_SLPM65022, IMPORT_SLES50306TR, IMPORT_SLUS20184PT, IMPORT_SLES50306AR,
       IMPORT_SLPM65022KO, IMPORT_SLES50306IT, IMPORT_UMBRELLA, IMPORT_DREAMCAST, IMPORT_DARKSIDE, IMPORT_SOURCES };   /* (new ones at the end: g_import_hidden's bits) */
enum { IMPORT_CAT_CHARACTERS, IMPORT_CAT_LANGUAGES };   /* what a source gives (the IMPORT screen's categories) */

/* the groups of models (F9 lists them by group), and what to extract: bits 1 << group (F9 checkboxes,
   RECVX_IMPORT_WHAT) */
enum { IMPORT_GROUP_PLAYERS, IMPORT_GROUP_CUTSCENE, IMPORT_GROUP_NPCS, IMPORT_GROUP_ENEMIES, IMPORT_GROUPS };
enum { IMPORT_PLAYERS = 1, IMPORT_CUTSCENE = 2, IMPORT_NPCS = 4, IMPORT_ENEMIES = 8, IMPORT_ALL = 15 };
#define IMPORT_VOICES 16   /* not a group of models: the Wii games' voice lines (uc_voice.c, dsc_voice.c; ImportSource.offered) */
/* the groups offered for now (Outbreak's; each source has its own, ImportSource.offered): F9's checkboxes and table, what
   import_run extracts and what "You appear as" lists (a manifest of an older run may hold the others: left out). The
   cutscene / high-detail versions and the enemies work the same way; IMPORT_ALL here brings them back. */
#define IMPORT_OFFERED (IMPORT_PLAYERS | IMPORT_NPCS)

typedef struct ImportSettings {
    char dir[1024];                     /* ini import_dir; empty: <mods>/import (RECVX_MODS, default ./mods) */
    char iso[IMPORT_SOURCES][1024];     /* ini import_<key>_iso */
    int dc_steve;                       /* ini import_dreamcast_steve, "Dreamcast Steve": DC_STEVE_* (docs/IMPORT_DREAMCAST.md) */
    int noask;                          /* ini import_noask: the title's question about older imports answered DON'T ASK AGAIN at
                                           this import_versions_sum (0 never) */
} ImportSettings;
/* "Dreamcast Steve": Off; Cutscenes (his records drawn as the Dreamcast models: cast_glue.c own_look); Cutscenes and
   Gameplay (also played as the Dreamcast Steve: actor_glue.c pc_part_file) */
enum { DC_STEVE_OFF, DC_STEVE_CUTSCENES, DC_STEVE_GAMEPLAY };
extern ImportSettings g_import;

/* one extracted model (a line of <dir>/<source>/manifest.txt) */
typedef struct ImportItem {
    char id[16];          /* the disc's file name without extension, e.g. P00_00 */
    char name[48];        /* e.g. Kevin Ryman */
    char variant[32];     /* e.g. Costume 1 */
    int ok;               /* glTF written */
    int nodes, meshes, verts, tris, textures;
    int player;           /* 1: converted for "You appear as" (<id>.cvxm), 2: male, female in `female`; 3: in the game's own
                             format, a room file holding it (<id>.rdx, dc.c) */
    int female;
    int group;            /* IMPORT_GROUP_* (from the id) */
    char note[160];       /* failure reason, or what was left out */
} ImportItem;

typedef struct ImportSource {
    const char* key;      /* folder and ini name (import_<key>_iso): outbreak2 */
    const char* title;    /* Resident Evil Outbreak File #2 */
    const char* serial;   /* SLUS-20984 (checked in SYSTEM.CNF) */
    int cat;              /* IMPORT_CAT_* */
    const char* help;     /* the IMPORT screen's line for it (NULL: the category's) */
    const char* need;     /* its DISC line, a format with the serial (NULL: the category's) */
    int offered;          /* a character source: the groups offered (IMPORT_* bits: its checkboxes, what is extracted and listed) */
    const char* ext;      /* the disc image's file types for the file dialogs: "rvz", "cue;gdi;chd;cd1" (NULL: iso) */
    const char* groups[IMPORT_GROUPS];   /* its groups' headings in the model lists (actors.c appear_group) */
} ImportSource;
extern const ImportSource import_sources[IMPORT_SOURCES];

/* progress of a running extraction (written by its thread, read by the overlay) */
typedef struct ImportProgress {
    volatile int running, done, total, failed;
    volatile int result;  /* the last run's import_run result, set before running drops to 0 */
    char phase[512];      /* (lang.h TR_TEXT_MAX: a translated reason with a path) what is being done (always 0-terminated); after a run its summary or why the disc is unusable */
} ImportProgress;
extern ImportProgress g_import_progress;

/* the file dialogs' filter for src's disc images (SDL_DialogFileFilter): its name, its pattern */
const char* import_filter_name(int src);
const char* import_filter_pattern(int src);

/* where `src`'s files go; whether that folder is there */
void import_source_dir(int src, char* out, int n);
void import_base_dir(char* out, int n);   /* the imports' folder itself (ini import_dir, else <mods>/import) */
int  import_present(int src);

/* the results of the last extraction of `src` (read from its manifest; a language source has none: lang.h) */
int import_results(int src, ImportItem* out, int max, char* when, int wn);
/* 1: id may name an item's folder in the import dir (letters, digits, '_'; no path), as written and as read back */
int import_id_ok(const char* id);
/* Import versions (docs/ARCHITECTURE.md "Import versions"): the one table of the version each source's import must have and what
   an import again brings (the title's question lists it). Whoever changes an importer so that an older import lacks something or
   has it wrong bumps that source's ver (and says why). import_run writes the version into the import's folder (version.txt:
   "recvx import version <n>"); an import without one is older than any (the imports made before the table) */
typedef struct ImportVersion { int ver; const char* why; } ImportVersion;
extern const ImportVersion import_versions[IMPORT_SOURCES];
/* the version of src's import (0: none written, or no import) */
int import_version(int src);
/* 1: src has an import (its manifest; a language source: a language's lang.txt) made with an older version than import_versions[] */
int import_old(int src);
/* the sum of the required versions: what DON'T ASK AGAIN keeps (ini import_noask; a bump to any source asks again) */
int import_versions_sum(void);
/* 1: the title asks to import again (import_menu.c pc_import_update): an import is older, and DON'T ASK AGAIN (g_import.noask) was
   not answered at this import_versions_sum */
int import_ask(void);

/* runs the extraction of `src` (`what`: IMPORT_* bits) on a thread of its own; 0 if one is running */
int import_start(int src, int what);
/* the same, synchronously (RECVX_IMPORT=outbreak2 headless runs); returns the number of failures, -1 if the disc is unusable */
int import_run(int src, int what);

/* "You appear as": publishes the converted player models of all sources' manifests to
   actors.c (actor_imports). Main thread; at start (config_load) and after an extraction. */
void import_registry_load(void);
/* any thread: 1 asks the main thread for import_registry_load (host.c, every frame; the IMPORT screen's runs) */
extern volatile int g_import_reload;

/* source-specific extractors (ob2.c, uc.c, lang.c) */
int ob2_group(const char* id);   /* IMPORT_GROUP_* of a disc file name, -1: not a character model */
int uc_group(const char* id);
int uc_extract(const char* rvz, const char* outdir, int what, ImportItem* items, int max, int* n);
int ob2_extract(const char* iso, const char* outdir, int what, ImportItem* items, int max, int* n);
int dc_extract(const char* image, const char* outdir, int what, ImportItem* items, int max, int* n);
int dc_model(const char* id, unsigned char* type, unsigned char* ver);   /* the record type and model version of a Dreamcast model; 0 none, 2
    one standing in for its type's records only (not listed: actors.h ACTOR_GROUP_UNLISTED) */
#define DC_PART_ID "STEVE_PLAYER"   /* the Dreamcast Steve's player part file (dc.c): <dreamcast>/STEVE_PLAYER/STEVE_PLAYER.part */
int dc_part_path(char* out, int n);   /* its path; 1 if it is there (game thread too) */
/* Dreamcast GD-ROM images (gdrom.c): a CUE or GDI sheet or a CHD (v5) image; a sector's 2048 bytes of user data by its
   address (the high-density area from 45000); a file of the ISO 9660 file system of the high-density area by path, or an
   entry of an AFS archive there ("SYSTEM.AFS/12") (malloc'd). gd_open: NULL with why in err */
typedef struct GdDisc GdDisc;
GdDisc* gd_open(const char* path, char* err, int en);
int gd_read(GdDisc* d, uint32_t lba, unsigned char* out);
unsigned char* gd_file(GdDisc* d, const char* path, uint32_t* size);
void gd_close(GdDisc* d);
/* (the CHD codecs' decoders and the PVR decoder, for the tests: 1 if exactly outn bytes came out; RGBA8, malloc'd) */
int gd_lzma(const unsigned char* in, size_t inn, unsigned char* out, size_t outn);       /* raw LZMA, lc 3 lp 0 pb 2 */
int gd_inflate(const unsigned char* in, size_t inn, unsigned char* out, size_t outn);    /* raw deflate */
unsigned char* dc_pvr_rgba(const unsigned char* pvrt, uint32_t n, int* w, int* h, char* why, int wn);
int lang_extract(int src, const char* iso, const char* outdir);   /* languages: how many failed, -1 the disc is unusable */
/* lang.c: a language's SYSMES.ALD (l, *n bytes) in the US order (us, nus bytes; fstbl / fsheader the US file tables), malloc'd
   (*n bytes); its file tables fl, hl moved to its pages appended after the US messages in hl_out; NULL: an unknown layout */
unsigned char* lang_sysmes(const unsigned char* us, uint32_t nus, const unsigned char* l, uint32_t* n,
                           const unsigned* fl, const unsigned* hl, unsigned* hl_out);
/* ... the Japanese (and Korean) one (its codes moved up in place): its messages up to the files, its load question and
   its memory card messages (moved, the questions without their YES / NO) at the US places, the US ones elsewhere */
unsigned char* lang_ja_sysmes(const unsigned char* us, uint32_t nus, unsigned char* l, uint32_t* n);

/* disc reading (ob2.c): a file of the ISO 9660 image (`path` with '/' for folders, any case); bytes at an offset;
   the files of an AFS archive at `base` (malloc'd; names from its name table or "#i"; an entry outside: size 0) */
typedef struct AfsFile { int64_t off; uint32_t size; char name[32]; } AfsFile;
int imp_iso_find(FILE* f, const char* path, int64_t* off, uint32_t* size);
int64_t imp_read_at(FILE* f, int64_t off, void* buf, size_t n);
AfsFile* imp_afs_list(FILE* f, int64_t base, uint64_t size, int* count);
/* Wii disc images in Dolphin's RVZ format (rvz.c): open (id: the disc's 6-character id, also when it is refused; NULL: not an
   RVZ image of zstd or stored groups), a file of the game partition by path (malloc'd), a file of a U8 archive by name */
typedef struct RvzDisc RvzDisc;
RvzDisc* rvz_open(const char* path, char* id, int idn);
/* the same, refused unless the disc id is `want` (NULL; the reason, `refuse` or that it is no RVZ image, in g_import_progress.phase) */
RvzDisc* rvz_open_id(const char* path, const char* want, const char* refuse);
unsigned char* rvz_file(RvzDisc* d, const char* path, uint32_t* size);
void rvz_close(RvzDisc* d);
int u8_find(const unsigned char* d, uint32_t n, const char* name, const unsigned char** out, uint32_t* size);

/* Resident Evil: The Darkside Chronicles (dsc.c; docs/IMPORT_DARKSIDE.md): its disc opened (the id SBDE08 checked, as
   rvz_open_id) */
RvzDisc* dsc_open(const char* rvz);
int dsc_extract(const char* rvz, const char* outdir, int what, ImportItem* items, int max, int* n);

/* The Wii games' characters (uc.c converts them; docs/IMPORT_UMBRELLA.md, IMPORT_DARKSIDE.md): what differs per game is
   this table. Data/chara/<key>.arc each, the group by uc_group (P players, E / O the others) */
typedef struct UcChar { const char* key; const char* name; const char* variant; int female; } UcChar;
typedef struct UcGame {
    const UcChar* chars; int n;
    unsigned gindex;                /* the textures' global indices: gindex + 16 x the character's place + k */
    const char* blink_bone;         /* a lid bone turned blink_deg about its own z axis shuts the eyes (The Darkside Chronicles'
                                       mabuta): made the blink morph; NULL: the model's own morph (UC's) */
    float blink_deg;
    const char* const* held_tex;    /* weapons held in a hand by their textures (and blades by their length); NULL: UC's rule */
    int tidy;                       /* a material's layers taken by their slot, the textures of meshes left out dropped (0: UC's files
                                       as they always were: Wesker's and Lisa Trevor's colour maps come by their links' order) */
} UcGame;
/* each character of g whose group is in `what` (IMPORT_* bits) from the open disc into <outdir>/<key>/: how many failed */
int uc_convert_all(const UcGame* g, RvzDisc* d, const char* outdir, int what, ImportItem* items, int max, int* count);

/* Umbrella Chronicles' voice lines (uc_voice.c; docs/IMPORT_UMBRELLA.md "Voice lines"): <outdir>/voice/<n>.adx, voices.txt,
   voices_text.txt from the open disc; how many failed, -1 none readable. uc_voice_guess: the speaker guesses of n lines (id,
   text, f0 set; sorted by id); uc_voice_f0: a line's median pitch */
int uc_voice_extract(RvzDisc* d, const char* outdir);
typedef struct UcVoiceLine {
    char id[48], text[600];
    const char *who, *conf, *kind;   /* a name or "-"; sure, pair, guess, weak, none; line, grunt, radio, npc */
    char scen[8];                    /* "10", "CV3", "-" */
    int ms, bank, pair;
    float f0;                        /* the median pitch in Hz (uc_voice_f0), 0 unknown */
    int wave;                        /* a grunt's wave in its bank */
    char alt[400];                   /* the subtitle in WiiVoices.alt's language (Darkside: the Japanese, for the speaker's sex) */
} UcVoiceLine;
void uc_voice_guess(UcVoiceLine* l, int n);
float uc_voice_f0(const short* x, int n, int rate);
unsigned char* uc_adx_encode(const short* x, int n, int rate, size_t* size);   /* mono 16-bit to a standard ADX file (malloc'd, *size bytes) */
/* wave k of the RWSD at rw of d (n bytes; the waves' data at wbase): its first channel decoded (malloc'd, *count samples at *rate), NULL
   not a DSP-ADPCM wave there */
short* uc_rwsd_wave(const unsigned char* d, uint32_t n, uint32_t rw, uint32_t wbase, int k, int* rate, int* count);
/* the voice reading both Wii games share (uc_voice.c): the stream sounds VO_... of the sound archive (brsar) that are on the disc
   (Data/sound/stream/<name>.brstm), then the grunts: the waves of the named banks (RBNK: their RWAR; Darkside), or (banks NULL)
   the RWSD of the groups CV1_Gr .. CV9_Gr (Umbrella Chronicles); written as in uc_voice_extract. guess: the speakers of the
   lines 0..vo-1 (sorted by id: id, text, alt, f0) and of the grunts vo..n-1 (bank 1.. in the list, wave) */
/* a monster model's own sounds (wii_monster_sounds): the models whose key starts with key (the first row that matches), the
   sound banks of the brsar they come from ("EM05", "EM64 EM65 EM66") and the sounds left out (names: another sex's moans) */
typedef struct WiiMonster { const char *key, *banks, *skip; } WiiMonster;
typedef struct WiiVoices {
    const char *tag, *brsar, *mes, *alt, *head;   /* the log's name, the sound archive, the subtitles (and another language's, NULL none), voices.txt's first line */
    const char* const* banks;                      /* NULL-ended */
    int grunts;                                    /* about how many (the progress) */
    void (*guess)(UcVoiceLine* l, int n, int vo);
    const WiiMonster* monsters;                    /* {NULL}-ended: the monsters' sounds, after the lines (monsters.txt) */
    const char* mhead;                             /* monsters.txt's first line */
} WiiVoices;
int wii_voice_extract(RvzDisc* d, const char* outdir, const WiiVoices* g);
/* the monsters' own sounds of the sound archive sar (n bytes; uc_voice.c): the waves of each bank of g->monsters that a sound
   named EMnnC... plays (Umbrella Chronicles' wave sounds: their RWSD's notes; Darkside's sequenced sounds: their notes through the
   bank's instruments) whose class C is a voice (wii_monster_class) as <outdir>/monster/<n>.adx, and <outdir>/monsters.txt (n |
   sound | class | ms; model | key | the files); how many failed, -1 none written */
int wii_monster_sounds(const unsigned char* sar, uint32_t n, const char* outdir, const WiiVoices* g);
/* a sound's class by the digit after its bank (EM05<C>n): "idle" 1, "attack" 3, "pain" 4 (hurt, dying), "threat" 5; NULL not a
   voice (2: footsteps and moves; 6.. effects) */
const char* wii_monster_class(char c);
/* how much a sound is noise (a swing, a hiss) rather than a voice: the median spectral flatness of its 128-sample frames within
   20 dB of the loudest (0 a tone .. 1 white noise); the import leaves out a monster's sounds over 0.3 */
float wii_flatness(const short* x, int n);
/* the waves (at most max) the notes of a sequence (RSEQ data, its commands from o, labels relative to base) play through the
   bank (RBNK at rb): every program, key and transposition a random prefix allows; the count */
int wii_seq_waves(const unsigned char* d, uint32_t n, uint32_t base, uint32_t o, uint32_t rb, int* out, int max);
/* Darkside Chronicles' voice lines (dsc_voice.c; docs/IMPORT_DARKSIDE.md "Voice lines"), as uc_voice_extract; dsc_voice_guess: the
   speakers of n lines (id, text, alt, f0 set; sorted by id), the grunts after vo */
int dsc_voice_extract(RvzDisc* d, const char* outdir);
void dsc_voice_guess(UcVoiceLine* l, int n, int vo);
/* the voices.txt of src's import (IMPORT_UMBRELLA, IMPORT_DARKSIDE: n | id | ...; its path), for the game (host/voices.c voice_import_load) */
void import_voices_path(int src, char* out, int n);

#ifdef __cplusplus
}
#endif
