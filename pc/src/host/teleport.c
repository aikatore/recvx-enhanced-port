/* Teleport destinations for the F2 window and ENHANCED SETTINGS > EXTRAS (cheat.h tp_*): every
   room file on the disc (the decomp's rdx_files[]) and in the mods folder (with BioRand's pack over it
   when BioRand is on as the list is read; ponytail: read once, a later toggle keeps it), one row per stage and
   room (its story cases together), with its entry positions and, per entry, the rooms whose doors
   lead there: door triggers (type 0) and the scripts' door calls (op 51 SetDoorCall) and door
   triggers (op 37 EtcAtariSet2 with type 0), of any case (docs/modding/ROOM_FORMAT.md).
   All files are read and expanded once, on a background thread with its own handle on the disc
   image, at the first tp_count() (about 600 MB packed: a few seconds); the table is published
   whole and read-only after that, so any thread may read it.
   Names: the save menu's room name from the game's messages (g_cheat.rooms, by RoomNameSwitch),
   else a label of ours, else "Room n (RM_SRRC)" (the spoiler log: ours first, tp_place_full, as the save menu's
   names are short ones); a mods-only room is "Custom room RM_SRRC" or
   the name tag in its header (usrname, when it is not the tools' or retail's own tag). */
#include "../ps2_platform.h"
#include "../audio/audio.h"
#include "../import/chd.h"
#include "cheat.h"
#include "biorand.h"
#include "modpack.h"
#include "cast.h"
#include "enemies.h"
#include "../../include/pc_parse.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern char* rdx_files[205];                    /* ps2_dvd_image.c, sorted names; AFS partition 17 entry i */
unsigned int RoomNameSwitch(unsigned int name); /* bup_00.c: stage * 100 + room -> save menu room name 1..18, 0 none */
extern int g_dev_tools;
void devcat_scan_room(int room, const unsigned char* d, int n);   /* --dev scene list (devcine_glue.c): each file as read */
void devcat_scan_done(void);
int coop_insn_len_raw(const unsigned char* p);   /* net/coop_proto.c */

enum { TP_SRC = 4, MAX_FILES = 1024 };
typedef struct Row {
    TpRoom r;
    unsigned char nsrc[TP_POS];
    short src[TP_POS][TP_SRC];   /* row indices */
} Row;

static Row* rows;
static int nrows, state;         /* 0 not started, 1 reading, 2 ready, 3 failed */
static short at[1000];           /* stage * 100 + room -> row, -1 */

/* ours, for every room the save menu leaves unnamed: from the room's doors, examine messages, items,
   enemies and a look at it (the Battle Game's rooms after the story room they copy); story cases of a
   room, and Claire's and Chris's visits of the same place, share a name */
static const struct { int stg, rom; const char* name; } labels[] = {
    { 0, 0, "Prison: Cell block (start)" }, { 0, 2, "Prison: Graveyard" }, { 0, 3, "Prison: Main gate" },
    { 0, 5, "Prison: Courtyard" }, { 0, 6, "Prison: Barracks" }, { 0, 7, "Prison: Shower room" },
    { 0, 8, "Prison: Guillotine room" }, { 0, 9, "Prison: Metal detector room" }, { 0, 10, "Prison: Outside the main gate" },
    { 0, 11, "Prison: Dissection room" }, { 0, 12, "Prison: Torture room" }, { 0, 13, "Prison: Stone stairway" },
    { 0, 14, "Prison: Exhibition hall" }, { 0, 15, "Prison: Iron statue room" }, { 0, 16, "Prison: Back alley" },
    { 1, 0, "Palace: Front courtyard" }, { 1, 2, "Palace: Main hall" }, { 1, 3, "Palace: Restroom" },
    { 1, 4, "Palace: Portrait room" }, { 1, 5, "Palace: Gold Luger room" }, { 1, 6, "Palace: Projector room" },
    { 1, 7, "Palace: Hallway (crest doors)" }, { 1, 9, "Palace: Office" }, { 1, 10, "Palace: Passage to the residence" },
    { 1, 11, "Palace: Piano room" }, { 1, 12, "Palace: Outer courtyard" }, { 1, 13, "Palace: Submarine dock" },
    { 1, 14, "Palace: Submarine" },
    { 2, 0, "Residence: Front garden" }, { 2, 1, "Residence: Entrance hall" }, { 2, 2, "Residence: Living room" },
    { 2, 3, "Residence: Hallway (large doll)" }, { 2, 4, "Residence: Alfred's room" }, { 2, 5, "Residence: Alexia's room" },
    { 2, 6, "Residence: Attic playroom" },
    { 3, 0, "Military Training Facility: Lift hall" }, { 3, 1, "Military Training Facility: Relief stairway" },
    { 3, 2, "Military Training Facility: Old tank room" }, { 3, 3, "Military Training Facility: Indigo card reader corridor" },
    { 3, 5, "Military Training Facility: Locker room" }, { 3, 6, "Military Training Facility: Pool" },
    { 3, 7, "Military Training Facility: Security office" }, { 3, 8, "Military Training Facility: Checkered corridor" },
    { 3, 9, "Military Training Facility: Entrance yard" }, { 3, 10, "Military Training Facility: Catwalk (sub machine guns)" },
    { 3, 12, "Military Training Facility: Command room" }, { 3, 13, "Military Training Facility: Bio-lab entrance" },
    { 3, 14, "Military Training Facility: Bio-experiment room" }, { 3, 15, "Military Training Facility: Silver card reader corridor" },
    { 3, 16, "Military Training Facility: Storeroom (grenade launcher)" }, { 3, 17, "Military Training Facility: Ventilation room" },
    { 3, 18, "Military Training Facility: Turntable control room" }, { 3, 19, "Military Training Facility: Chemical lab" },
    { 3, 20, "Military Training Facility: Workshop" }, { 3, 21, "Military Training Facility: Face relief room" },
    { 3, 22, "Military Training Facility: Elevator" }, { 3, 23, "Cutscene: Alfred and the Tyrant" },
    { 3, 24, "Cutscene: Alfred's jet take-off" },
    { 4, 0, "Airport: Office" }, { 4, 1, "Airport: Hangar" }, { 4, 2, "Airport: Loading lift room" },
    { 4, 3, "Airport: Submarine dock" }, { 4, 5, "Airport: Submarine" },
    { 5, 1, "Transport plane: Cargo hold" }, { 5, 50, "Battle Game: Start" }, { 5, 51, "Battle Game: Piano room (palace)" },
    { 5, 52, "Battle Game: Stone stairway (prison)" }, { 5, 53, "Battle Game: Back alley (prison)" },
    { 5, 54, "Battle Game: Checkered corridor (training facility)" }, { 5, 55, "Battle Game: Tiger statue room (Antarctic)" },
    { 5, 58, "Battle Game: Ventilation room (training facility)" }, { 5, 59, "Battle Game: Turntable control room (training facility)" },
    { 5, 60, "Battle Game: Main hall (Antarctic)" }, { 5, 61, "Battle Game: Pipe corridor (Antarctic)" },
    { 5, 62, "Battle Game: Indigo card reader corridor (training facility)" }, { 5, 63, "Battle Game: Command room (training facility)" },
    { 5, 64, "Battle Game: Mansion corridor (Antarctic)" }, { 5, 65, "Battle Game: Dissection room (prison)" },
    { 5, 66, "Battle Game: Silver card reader corridor (training facility)" }, { 5, 67, "Battle Game: Locker room (training facility)" },
    { 5, 68, "Battle Game: Frozen corridor (Antarctic)" }, { 5, 69, "Battle Game: Lift hall (training facility)" },
    { 5, 70, "Battle Game: Storeroom (training facility)" }, { 5, 71, "Battle Game: Office (airport)" },
    { 5, 80, "Battle Game: Nosferatu battle" }, { 5, 81, "Battle Game: Alexia battle (final)" },
    { 5, 82, "Battle Game: Alexia battle (mansion hall)" }, { 5, 83, "Battle Game: Gulp Worm battle" },
    { 5, 84, "Battle Game: Tyrant battle" },
    { 6, 1, "Antarctic Base: Workers' quarters" }, { 6, 2, "Antarctic Base: Workshop" }, { 6, 3, "Antarctic Base: Corridor (moth nest)" },
    { 6, 5, "Antarctic Base: Main hall (sorter)" }, { 6, 6, "Antarctic Base: Vehicle bay" }, { 6, 7, "Antarctic Base: Generator room" },
    { 6, 8, "Antarctic Base: Weapons storage" }, { 6, 9, "Antarctic Base: Cultivation room" },
    { 6, 10, "Antarctic Base: Outside (Nosferatu battle)" },
    { 7, 0, "Military Training Facility: Old tank room" }, { 7, 1, "Military Training Facility: Elevator" },
    { 7, 3, "Military Training Facility: Command room" }, { 7, 4, "Military Training Facility: Workshop" },
    { 7, 5, "Military Training Facility: Chemical lab" }, { 7, 6, "Military Training Facility: Face relief room" },
    { 7, 7, "Military Training Facility: Capsule room" }, { 7, 8, "Military Training Facility: Lift corridor" },
    { 7, 10, "Military Training Facility: Albinoid pool" }, { 7, 11, "Military Training Facility: Turntable control room" },
    { 7, 12, "Military Training Facility: Lift hall" }, { 7, 13, "Military Training Facility: Entrance yard" },
    { 7, 14, "Military Training Facility: Relief stairway" }, { 7, 15, "Military Training Facility: Security office" },
    { 7, 16, "Military Training Facility: Turntable landing" }, { 7, 17, "Military Training Facility: Checkered corridor" },
    { 7, 18, "Military Training Facility: Bio-lab entrance" }, { 7, 19, "Military Training Facility: Indigo card reader corridor" },
    { 7, 20, "Military Training Facility: Storeroom (grenade launcher)" }, { 7, 21, "Military Training Facility: Ventilation room" },
    { 7, 23, "Military Training Facility: Underground cave" }, { 7, 25, "Military Training Facility: Ladder room (Albinoid pool)" },
    { 8, 0, "Airport: Office" }, { 8, 1, "Airport: Hangar" }, { 8, 2, "Airport: Loading lift room" },
    { 8, 3, "Cutscene: Wesker's monitor room" }, { 8, 5, "Airport: Submarine dock" },
    { 9, 0, "Antarctic Base: Hangar" }, { 9, 1, "Antarctic Base: Workers' quarters" }, { 9, 2, "Antarctic Base: Workshop" },
    { 9, 3, "Antarctic Base: Corridor (moth nest)" }, { 9, 5, "Antarctic Base: Crane hall" },
    { 9, 6, "Antarctic Base: Passage to the generator room" }, { 9, 7, "Antarctic Base: Generator room" },
    { 9, 8, "Antarctic Base: Weapons storage" },
    { 9, 9, "Antarctic Base: Emergency elevator" }, { 9, 10, "Antarctic Base: Pipe corridor" },
    { 9, 11, "Antarctic Base: Drain control room" }, { 9, 12, "Antarctic Base: Frozen corridor" }, { 9, 13, "Antarctic Base: Pool room" },
    { 9, 15, "Antarctic Base: Mansion hall (cocoon)" }, { 9, 16, "Antarctic Base: Tiger statue room" },
    { 9, 17, "Antarctic Base: Tiger statue elevator" }, { 9, 18, "Antarctic Base: Computer room" },
    { 9, 19, "Antarctic Base: Veronica portrait room" }, { 9, 20, "Antarctic Base: Mansion hallway" },
    { 9, 22, "Antarctic Base: Laboratory" }, { 9, 23, "Antarctic Base: Alfred's room" }, { 9, 24, "Antarctic Base: Alexia's room" },
    { 9, 25, "Antarctic Base: Attic" }, { 9, 26, "Antarctic Base: Mansion study" },
    { 9, 27, "Antarctic Base: Mansion corridor (tentacles)" }, { 9, 28, "Antarctic Base: Steve battle room" },
    { 9, 29, "Antarctic Base: Cell block" }, { 9, 30, "Antarctic Base: Linear launcher room" },
    { 9, 31, "Antarctic Base: Self-destruct terminal" }, { 9, 32, "Antarctic Base: Mansion hall (Alexia battle)" },
    { 9, 34, "Cutscene: Wesker and Claire (1)" }, { 9, 35, "Cutscene: Wesker and Claire (2)" },
    { 9, 36, "Cutscene: Wesker and Claire (3)" }, { 9, 37, "Cutscene: Chris fights Wesker" },
};
/* ours for the 18 rooms the save menu names (RoomNameSwitch), whose names are its short ones ("T Facility: DR",
   "Ant. Base: CR", "Prison: Obs. R"): the spoiler log shows these (tp_place_full); the teleport lists keep the game's.
   From the abbreviation where it is plain (DR the diorama room, Obs. R the observation room, SR a save room, Elev.,
   T.P. the transport plane), else from a look at the room, as the labels above */
static const struct { int stg, rom; const char* name; } full[] = {
    { 0, 1, "Prison: Save room (front)" }, { 0, 4, "Prison: Observation room" }, { 1, 8, "Palace: Save room" },
    { 2, 7, "Residence: Library (save room)" }, { 3, 4, "Military Training Facility: Diorama room" },
    { 3, 11, "Military Training Facility: Rest room (save room)" }, { 4, 4, "Airport: Elevator" },
    { 5, 0, "Transport plane: Cockpit" }, { 6, 0, "Antarctic Base: Transport plane crash site" },
    { 6, 4, "Antarctic Base: Office (save room)" }, { 7, 2, "Military Training Facility: Diorama room" },
    { 7, 9, "Military Training Facility: Save room (island painting)" }, { 7, 22, "Military Training Facility: Underground save room" },
    { 7, 24, "Military Training Facility: Cave (Chris's start)" }, { 8, 4, "Airport: Elevator" },
    { 9, 4, "Antarctic Base: Office (save room)" }, { 9, 14, "Antarctic Base: Save room" }, { 9, 21, "Antarctic Base: Library (save room)" },
};
/* ours, after the save menu's area names; stages 7..9 are Chris's half of the game */
static const char* const stages[10] = {
    "Claire: Rockfort Prison", "Claire: Rockfort Palace", "Claire: Rockfort Residence", "Claire: Military Training Facility",
    "Claire: Rockfort Airport", "Transport plane / Battle Game", "Claire: Antarctic Base", "Chris: Rockfort Island",
    "Chris: Rockfort Airport", "Chris: Antarctic Base",
};

/* ---------------------------------------------------------------- reading */
static unsigned rd32(const unsigned char* d, long n, long o) { return o >= 0 && o <= n - 4 ? d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (unsigned)d[o + 3] << 24 : 0; }

static void add_src(int stg, int rom, int pos, int from)
{
    Row* t;
    int k;
    if (stg > 9 || rom > 99 || at[stg * 100 + rom] < 0 || pos >= TP_POS) return;
    t = &rows[at[stg * 100 + rom]];
    for (k = 0; k < t->nsrc[pos]; k++) if (t->src[pos][k] == from) return;
    if (k < TP_SRC) { t->src[pos][k] = (short)from; t->nsrc[pos]++; }   /* ponytail: a fifth source is left out; none has more than 4 */
}

/* script instruction length (event.c; pc/tools/rdx.py OP_LEN, CTRL_LEN: derived from the handlers) */
static const unsigned char op_len[256] = {
    2, 2, 2, 2, 6, 6, 4, 6, 4, 4, 4, 4, 4, 4, 6, 2, 2, 2, 2, 4, 4, 4, 2, 8, 2, 8, 2, 6, 6, 4, 6, 4,
    4, 6, 4, 6, 4, 10, 2, 2, 2, 2, 4, 2, 4, 2, 2, 4, 4, 2, 12, 8, 12, 4, 6, 2, 6, 4, 2, 6, 4, 4, 4, 4,
    8, 2, 4, 4, 6, 2, 8, 10, 6, 10, 8, 4, 6, 4, 14, 6, 2, 12, 12, 12, 12, 2, 6, 2, 14, 12, 4, 2, 2, 6, 4, 2,
    6, 2, 6, 2, 1, 4, 1, 1, 6, 1, 2, 2, 8, 22, 22, 12, 2, 2, 14, 22, 4, 4, 4, 6, 14, 6, 2, 10, 10, 4, 4, 6,
    4, 2, 4, 2, 8, 4, 16, 2, 10, 2, 2, 12, 6, 2, 4, 4, 2, 4, 2, 2, 4, 4, 2, 8, 12, 4, 4, 6, 2, 4, 2, 2,
    6, 2, 4, 12, 4, 4, 4, 4, 10, 2, 10, 6, 6, 4, 2, 4, 22, 6, 4, 8, 4, 4, 2, 2, 2, 10, 16, 2, 2, 2, 6, 4,
    28, 2, 6, 4, 8, 2, 2, 4, 8, 4, 2, 2, 4, 2, 2, 2, 4, 10, 10, 2, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 4, 3, 4, 2, 2, 1, 1, 2,
};
/* controller ops 100/102/103/105: sub-command, its length incl. the sub-command byte (an unknown one adds nothing) */
static const unsigned char ctrl100[][2] = { { 150, 3 }, { 129, 11 }, { 130, 1 }, { 141, 5 }, { 142, 1 }, { 131, 3 }, { 140, 7 }, { 12, 5 },
    { 13, 5 }, { 132, 5 }, { 143, 3 }, { 145, 5 }, { 137, 3 }, { 128, 1 }, { 139, 1 }, { 7, 7 }, { 52, 1 }, { 0, 1 } };
static const unsigned char ctrl102[][2] = { { 20, 3 }, { 1, 1 } };
static const unsigned char ctrl103[][2] = { { 128, 1 }, { 139, 1 }, { 144, 1 }, { 143, 5 }, { 146, 7 }, { 147, 7 }, { 148, 3 }, { 149, 3 }, { 0, 1 } };
static const unsigned char ctrl105[][2] = { { 53, 3 }, { 51, 5 }, { 52, 3 }, { 50, 3 }, { 47, 1 }, { 43, 4 }, { 44, 4 }, { 45, 4 }, { 42, 3 },
    { 41, 3 }, { 46, 3 }, { 40, 3 }, { 28, 2 }, { 30, 2 }, { 31, 2 }, { 29, 2 }, { 32, 2 }, { 33, 2 }, { 26, 9 }, { 27, 7 }, { 48, 3 },
    { 49, 3 }, { 25, 7 }, { 35, 7 }, { 24, 7 }, { 34, 9 }, { 23, 3 }, { 5, 5 }, { 6, 5 }, { 12, 5 }, { 13, 5 }, { 7, 7 }, { 11, 5 },
    { 8, 7 }, { 9, 5 }, { 2, 2 }, { 3, 2 }, { 4, 2 }, { 17, 2 }, { 18, 2 }, { 19, 2 }, { 22, 5 }, { 10, 5 }, { 132, 5 }, { 140, 7 },
    { 141, 5 }, { 14, 3 }, { 21, 3 }, { 15, 5 }, { 16, 5 }, { 36, 1 }, { 38, 9 }, { 0, 1 } };

static int insn_len(const unsigned char* d, long n, long o)
{
    const unsigned char (*t)[2] = d[o] == 100 ? ctrl100 : d[o] == 102 ? ctrl102 : d[o] == 103 ? ctrl103 : d[o] == 105 ? ctrl105 : NULL;
    int len = op_len[d[o]],
        nt = d[o] == 100 ? SDL_arraysize(ctrl100) : d[o] == 102 ? SDL_arraysize(ctrl102) : d[o] == 103 ? SDL_arraysize(ctrl103) : SDL_arraysize(ctrl105);
    if (t && o + 1 < n)
        for (int k = 0; k < nt; k++) if (t[k][0] == d[o + 1]) { len += t[k][1]; break; }
    return o + len <= n ? len : 0;
}

/* one script, swept as pc/tools/rdx.py disasm_block: to its End (an event's also at op 255) outside any if-block */
static void sweep(const unsigned char* d, long n, long o, long hint, int event, int from)
{
    long ends[64];
    int ne = 0;
    while (o >= 0 && o < n) {   /* (o: from the file) */
        int op = d[o], len;
        while (ne && ends[ne - 1] <= o) ne--;
        if (!(len = insn_len(d, n, o))) return;
        if (op == 51 || (op == 37 && d[o + 8] == 0)) add_src(d[o + 4], d[o + 5], d[o + 6], from);   /* stage, room, entry */
        if (op == 1 && ne < 64) ends[ne++] = o + d[o + 1] + 1;    /* IfelCk: to its Endif / ElseCk */
        else if (op == 2) { if (ne) ne--; if (ne < 64) ends[ne++] = o + d[o + 1]; }   /* ElseCk */
        else if (op == 3 && ne) ne--;                              /* Endif */
        o += len;
        if (!ne && (op == 0 || (event && op == 255))) return;
        if (hint && o > hint) return;
    }
}

/* the expanded room file of row `from`: entries, door triggers, scripts, name tag */
static void parse(const unsigned char* d, long n, int from)
{
    Row* r = &rows[from];
    long rom = rd32(d, n, 0x10), etc = rd32(d, n, rom + 7 * 4), base = rd32(d, n, 0x1C);
    unsigned npos = rd32(d, n, rom + 0x80 + 9 * 4), netc = rd32(d, n, rom + 0x80 + 7 * 4), first, offs[256];
    int k = 0;
    if (npos > r->r.npos) r->r.npos = npos > TP_POS ? TP_POS : npos;
    for (unsigned i = 0; etc && i < netc && i < 4096; i++) {   /* ATR_WORK 0x24: type at 1, prm0..3 at 0x20 */
        long t = etc + i * 0x24;
        if (t >= 0 && t <= n - 0x24 && d[t + 1] == 0) add_src(d[t + 0x20], d[t + 0x21], d[t + 0x22], from);
    }
    first = rd32(d, n, base);   /* hed03: offsets of scd0, scd1, events, up to the first script */
    for (unsigned i = 0; base && i * 4 < first && k < 256; i++) {
        unsigned v = rd32(d, n, base + i * 4);
        offs[k++] = v;
        if (v && v < first) first = v;
    }
    for (int i = 0; i < k; i++) {
        unsigned next = 0;
        for (int j = 0; j < k; j++) if (offs[j] > offs[i] && (!next || offs[j] < next)) next = offs[j];
        sweep(d, n, base + offs[i], next ? base + next : 0, i >= 2, from);
    }
    if (r->r.custom && n >= 0x80 && d[0x60] && memcmp(d + 0x60, "rdxbuild", 9) && memcmp(d + 0x60, "N-MIKAMI", 9)) {
        int j;
        for (j = 0; j < (int)sizeof(r->r.tag) - 1 && d[0x60 + j] >= 0x20 && d[0x60 + j] < 0x7F; j++) r->r.tag[j] = (char)d[0x60 + j];
        r->r.tag[j] = 0;
    }
}

typedef struct File { char name[12]; int disc, mod; } File;

static int file_key(const char* nm) { return (nm[3] - '0') * 100 + (nm[4] - '0') * 10 + (nm[5] - '0'); }
static int is_room_name(const char* nm)
{
    return strlen(nm) == 11 && !SDL_strncasecmp(nm, "RM_", 3) && !SDL_strcasecmp(nm + 7, ".RDX") && SDL_isdigit(nm[3]) && SDL_isdigit(nm[4]) &&
           SDL_isdigit(nm[5]) && SDL_isdigit(nm[6]);
}

static const char* mods_dir(void) { return SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods"; }

/* the room files as the game loads them: the disc's 205, the mods folder's over them, the mod pack's over those (br: the
   set with the selected pack, modpack.h pack_path); the count, *nmod how many are the mods folder's */
static int room_files(File* f, int br, int* nmod)
{
    char** list;
    int nf = 0, i, key;
    *nmod = 0;
    for (i = 0; i < 205; i++) { SDL_strlcpy(f[nf].name, rdx_files[i], sizeof(f[nf].name)); f[nf].disc = i; f[nf++].mod = 0; }
    for (int layer = 0; layer < 1 + br; layer++) {   /* the mods folder, then the pack over it */
        char dir[1100];
        const char* pp = pack_path();
        if (layer && !pp) break;
        snprintf(dir, sizeof(dir), "%s", layer ? pp : mods_dir());
        if (!(list = SDL_GlobDirectory(dir, "RM_*.RDX", SDL_GLOB_CASEINSENSITIVE, &key))) continue;   /* key: the count here */
        for (int m = 0; m < key && nf < MAX_FILES; m++) {
            char nm[12];
            int j;
            if (!is_room_name(list[m])) continue;
            for (j = 0; j < 11; j++) nm[j] = (char)SDL_toupper(list[m][j]);
            nm[11] = 0;
            if (layer && !pack_serves(nm)) continue;   /* (its mod.ini ignores it, as adx.c mod_open_path does) */
            for (j = 0; j < nf && strcmp(f[j].name, nm); j++) {}
            if (j == nf) { SDL_strlcpy(f[nf].name, nm, sizeof(f[nf].name)); f[nf++].disc = -1; }
            *nmod += !f[j].mod;
            f[j].mod = 1 + layer;
        }
        SDL_free(list);
    }
    return nf;
}

static void mod_path(const File* f, char* path, size_t n)
{
    const char* pp = pack_path();
    snprintf(path, n, "%s/%s", f->mod == 2 && pp ? pp : mods_dir(), f->name);
}

/* room file f expanded into *out (*cap; packed through *in, *pcap): its length, -1 unreadable. head: only as far as its
   scripts' end (the header's word at 0x20) and a little more: the voice scans read no further, and the textures after
   them are two thirds of the file */
static long room_read(const File* f, FILE* iso, unsigned char** in, long* pcap, unsigned char** out, long* cap, int head)
{
    long n = -1, m;
    uint32_t lsn, size = 0;
    FILE* h = NULL;
    if (f->mod) {
        char path[1100];
        mod_path(f, path, sizeof(path));
        if ((h = pc_fopen(path, "rb"))) { fseek(h, 0, SEEK_END); size = (uint32_t)ftell(h); fseek(h, 0, SEEK_SET); }
    } else if (adx_afs_locate(17, f->disc, &lsn, &size)) h = iso;   /* (the disc: an ISO or a CHD, chd.h) */
    if (h && size > (uint32_t)*pcap) { unsigned char* p = realloc(*in, size); if (p) { *in = p; *pcap = size; } }
    if (h && size <= (uint32_t)*pcap && (h == iso ? pc_disc_read(iso, (int64_t)lsn * 2048, *in, size) : fread(*in, 1, size, h) == size)) n = size;
    if (h && h != iso) fclose(h);
    if (n >= 0 && head && *cap >= 0x400 && pc_prs_decode_head(*in, (uint32_t)n, *out, 0x400) >= 0x24) {
        uint32_t e = pc_rd32(*out + 0x20);
        if (e >= 0x100 && e <= PC_PRS_MAX - 512) {
            if ((long)e + 512 > *cap) { unsigned char* p = realloc(*out, (size_t)e + 512); if (!p) return -1; *out = p; *cap = (long)e + 512; }
            return (m = pc_prs_decode_head(*in, (uint32_t)n, *out, e + 512)) < 0x80 ? -1 : m;
        }
    }
    return n < 0 || (m = pc_prs_expand(*in, n, out, cap)) < 0x80 ? -1 : m;
}

static int SDLCALL scan(void* ud)
{
    Uint64 t0 = SDL_GetTicks();
    File* f = calloc(MAX_FILES, sizeof(File));
    char why[160];
    FILE* iso = pc_disc_open(g_config.iso_path, why, sizeof(why));
    int nf = 0, nmod = 0, ent = 0, named = 0, bad = 0, i, key;
    long cap = 16 << 20, pcap = 4 << 20;
    unsigned char *out = malloc(cap), *in = malloc(pcap);
    (void)ud;
    if (!f || !out || !in || !iso || !(rows = calloc(1000, sizeof(Row)))) {
        host_log("teleport: cannot read the room list (%s)\n", iso ? "out of memory" : why);
        __atomic_store_n(&state, 3, __ATOMIC_RELEASE);
        pc_disc_close(iso);
        free(f); free(out); free(in);
        return 0;
    }
    nf = room_files(f, pack_dir() != NULL, &nmod);   /* (the set the game loads now) */
    /* rows in stage/room order; a row is custom when no case of it is on the disc */
    for (i = 0; i < 1000; i++) at[i] = -1;
    for (key = 0; key < 1000; key++)
        for (i = 0; i < nf; i++) {
            if (file_key(f[i].name) != key) continue;
            if (at[key] < 0) {
                Row* r = &rows[at[key] = (short)nrows++];
                r->r.stg = (unsigned char)(key / 100); r->r.rom = (unsigned char)(key % 100); r->r.custom = 1;
                SDL_strlcpy(r->r.file, f[i].name, 8);
            }
            if (f[i].disc >= 0) rows[at[key]].r.custom = 0;
        }
    for (i = 0; i < nf; i++) {
        long m = room_read(&f[i], iso, &in, &pcap, &out, &cap, 0);
        if (m < 0) { bad++; host_log("teleport: cannot read %s%s\n", f[i].mod ? "mods/" : "", f[i].name); continue; }
        parse(out, m, at[file_key(f[i].name)]);
        if (g_dev_tools) devcat_scan_room(atoi(f[i].name + 3), out, (int)m);
    }
    for (i = 0; i < nrows; i++) {
        const Row* r = &rows[i];
        int k = RoomNameSwitch(r->r.stg * 100 + r->r.rom);
        named += k != 0;
        for (int p = 0; p < r->r.npos; p++) ent += r->nsrc[p] != 0;
    }
    {
        int npos = 0, own = 0, custom = 0;
        for (i = 0; i < nrows; i++) { npos += rows[i].r.npos; custom += rows[i].r.custom; }
        for (i = 0; i < (int)SDL_arraysize(labels); i++) own += at[labels[i].stg * 100 + labels[i].rom] >= 0;
        host_log("teleport: %d rooms from %d disc and %d mods room files (%d unreadable); names: %d from the save menu, %d ours, %d custom, "
                 "%d numbered; %d entries, %d labelled with the door they come from (%u ms)\n", nrows, 205, nmod, bad, named, own, custom,
                 nrows - named - own - custom, npos, ent, (unsigned)(SDL_GetTicks() - t0));
    }
    pc_disc_close(iso);
    free(f); free(out); free(in);
    if (g_dev_tools) devcat_scan_done();
    __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
    return 0;
}

/* ---------------------------------------------------------------- "Randomize Voice Lines"' catalogue (cast.h voices_want)
   Read from the room files as the game loads them (the disc's, the mods folder's, BioRand's) on a thread of its own, or
   from <save_dir>/voices.cache when its key matches: the disc's room files (the image's size, each file's place and
   length), every mods and BioRand room file served (name, size, time), the scan's version and the table of the lines
   checked by hand (voice_cat_hash). Built anew in the background whenever the key changes; the one before serves meanwhile. */
static int vbusy;             /* a build runs */
static unsigned vkey;         /* the key of the catalogue published or being built, 0 none */
static int vbr;               /* ... with BioRand's pack */

/* the room files of the set (br: with BioRand's pack) as a hash, from h: the disc image's size, each disc file's place
   and length, each mods and BioRand file's name, size and time (also the HD census, hdcensus.c); 0 none */
unsigned room_set_key(int br, unsigned h)
{
    File* f = calloc(MAX_FILES, sizeof(File));
    SDL_PathInfo pi;
    unsigned v[4];
    int nf, nmod, i;
    h ^= (unsigned)br;
    if (!f) return 0;
    if (SDL_GetPathInfo(g_config.iso_path, &pi)) h = (h ^ (unsigned)pi.size ^ (unsigned)(pi.size >> 32)) * 16777619u;
    nf = room_files(f, br, &nmod);
    for (i = 0; i < nf; i++) {
        uint32_t lsn = 0, size = 0;
        char path[1100];
        memset(v, 0, sizeof v);
        if (!f[i].mod) { adx_afs_locate(17, f[i].disc, &lsn, &size); v[0] = lsn; v[1] = size; }
        else { mod_path(&f[i], path, sizeof path); if (SDL_GetPathInfo(path, &pi)) { v[0] = (unsigned)pi.size; v[1] = (unsigned)pi.modify_time; v[2] = (unsigned)(pi.modify_time >> 32); } v[3] = (unsigned)f[i].mod; }
        for (const unsigned char* b = (const unsigned char*)f[i].name; *b; b++) h = (h ^ *b) * 16777619u;
        for (const unsigned char* b = (const unsigned char*)v; b < (const unsigned char*)(v + 4); b++) h = (h ^ *b) * 16777619u;
    }
    free(f);
    return h ? h : 1;
}
static unsigned voices_key(int br) { return room_set_key(br, voice_cat_hash()); }

void voices_cache_path(char* p, size_t n, const char* name) { snprintf(p, n, "%s/%s", g_config.save_dir, name); }
static void cache_path(char* p, size_t n) { voices_cache_path(p, n, "voices.cache"); }
static int cache_fill(FILE* f, void* ud) { const size_t* b = ud; return fwrite((const void*)b[0], 1, b[1], f) == b[1] ? 0 : -1; }

static void voices_log(const char* how, Uint64 t0)
{
    int g[CAST_CHARACTERS] = { 0 }, nl[CAST_CHARACTERS] = { 0 };
    for (int c = 0; c < CAST_CHARACTERS; c++)
        for (int i = 0; i < voice_count(c); i++) { g[c] += voice_line(c, i)->grunt; nl[c] += !voice_line(c, i)->lip_n; }
    host_log("voices: %s (%u ms): Claire %d, Chris %d, Steve %d, Wesker %d, Alfred %d, Alexia %d, Rodrigo %d lines (grunts %d %d %d %d %d %d %d, "
             "without lips %d %d %d %d %d %d %d); %d without a LipSet said surely by their record\n", how, (unsigned)(SDL_GetTicks() - t0),
             voice_count(0), voice_count(1), voice_count(2), voice_count(3), voice_count(4), voice_count(5), voice_count(6),
             g[0], g[1], g[2], g[3], g[4], g[5], g[6], nl[0], nl[1], nl[2], nl[3], nl[4], nl[5], nl[6], voice_sure_count());
    if (voice_import_hash()) {   /* the imported lines (Umbrella Chronicles) */
        char t[512];
        int n = 0;
        t[0] = 0;
        for (int c = CAST_CHARACTERS; c < VOICE_CHARACTERS && n < (int)sizeof t - 40; c++)
            if (voice_count(c) > 0) n += snprintf(t + n, sizeof t - (size_t)n, "%s%s %d", n ? ", " : "", voice_name(c), voice_count(c));
        host_log("voices: imported lines: %s\n", n ? t : "none usable");
    }
}

/* fn for each room file of the set (br) read and expanded (only: just RM_<only>, -1 all; head: room_read's); how many were
   read, -1 none could be */
int room_each_of(int br, int only, void (*fn)(int room, const unsigned char* d, int n, void* ud), void* ud, int head)
{
    File* f = calloc(MAX_FILES, sizeof(File));
    char why[160];
    FILE* iso = pc_disc_open(g_config.iso_path, why, sizeof(why));
    long cap = 16 << 20, pcap = 4 << 20, m;
    unsigned char *out = malloc(cap), *in = malloc(pcap);
    int nf, nmod, i, n = -1;
    if (f && out && in && iso)
        for (nf = room_files(f, br, &nmod), n = i = 0; i < nf; i++)
            if ((only < 0 || atoi(f[i].name + 3) == only) && (m = room_read(&f[i], iso, &in, &pcap, &out, &cap, head)) >= 0) {
                fn(atoi(f[i].name + 3), out, (int)m, ud);
                n++;
            }
    pc_disc_close(iso);
    free(f); free(out); free(in);
    return n;
}
int room_each(void (*fn)(int room, const unsigned char* d, int n, void* ud), void* ud, int head) { return room_each_of(biorand_next(), -1, fn, ud, head); }

static int SDLCALL vscan(void* ud)
{
    Uint64 t0 = SDL_GetTicks();
    File* f = calloc(MAX_FILES, sizeof(File));
    char why[160];
    FILE* iso = pc_disc_open(g_config.iso_path, why, sizeof(why));
    long cap = 16 << 20, pcap = 4 << 20, m;
    unsigned char *out = malloc(cap), *in = malloc(pcap);
    unsigned key = (unsigned)(uintptr_t)ud;
    int nf, nmod, i, bad = 0, bad_disc = 0;
    if (f && out && in && iso) {
        nf = room_files(f, vbr, &nmod);
        for (i = 0; i < nf; i++)
            if ((m = room_read(&f[i], iso, &in, &pcap, &out, &cap, 1)) >= 0) voice_scan_room(atoi(f[i].name + 3), out, (int)m, coop_insn_len_raw);
            else bad++, bad_disc += !f[i].mod;   /* (a broken mods file is part of the key; the disc's should read) */
        voice_scan_done();
        voices_log(bad ? "the lines read from the room files, some unreadable" : "the lines read from the room files", t0);
        {
            size_t b[2] = { 0, 0 };
            char path[1100];
            unsigned char* d = voice_cache_save(key, &b[1]);
            b[0] = (size_t)d;
            cache_path(path, sizeof path);
            if (d && !bad_disc && pc_save_file(path, "wb", cache_fill, b)) host_log("voices: cannot write %s\n", path);
            free(d);
        }
    } else {
        host_log("voices: cannot read the room files (%s)\n", iso ? "out of memory" : why);
        vkey = 0;
    }
    pc_disc_close(iso);
    free(f); free(out); free(in);
    __atomic_store_n(&vbusy, 0, __ATOMIC_RELEASE);
    return 0;
}

unsigned voices_cat_key(void) { return __atomic_load_n(&vbusy, __ATOMIC_ACQUIRE) ? 0 : vkey; }

int voices_want(void)
{
    Uint64 t0 = SDL_GetTicks();
    unsigned key;
    uint32_t lsn, size;
    char path[1100];
    FILE* h;
    static const VoiceCurated none[] = { { 0 } };
    if (__atomic_load_n(&vbusy, __ATOMIC_ACQUIRE) || !g_config.iso_path[0] || !adx_afs_locate(17, 204, &lsn, &size)) return 0;   /* (a build runs; the disc's room archive not open yet) */
    if (SDL_getenv("RECVX_VOICE_CHECKED") && !SDL_atoi(SDL_getenv("RECVX_VOICE_CHECKED"))) voice_curation_use(none);   /* (test aid: without the lines checked by hand) */
    if (!(key = voices_key(biorand_next())) || key == vkey) return 1;
    vkey = key; vbr = biorand_next();
    cache_path(path, sizeof path);
    if ((h = pc_fopen(path, "rb"))) {   /* the one saved, if it is for these room files and whole */
        long n;
        unsigned char* d = NULL;
        int ok = fseek(h, 0, SEEK_END) == 0 && (n = ftell(h)) > 0 && n < (8 << 20) && !fseek(h, 0, SEEK_SET) && (d = malloc((size_t)n)) &&
                 fread(d, 1, (size_t)n, h) == (size_t)n && voice_cache_load(d, (size_t)n, key);
        fclose(h);
        free(d);
        if (ok) { voices_log("the lines from voices.cache", t0); return 1; }
        host_log("voices: voices.cache is for other room files or damaged: read anew\n");
    }
    __atomic_store_n(&vbusy, 1, __ATOMIC_RELEASE);
    {
        SDL_Thread* t = SDL_CreateThread(vscan, "voices", (void*)(uintptr_t)key);
        if (t) SDL_DetachThread(t);
        else { __atomic_store_n(&vbusy, 0, __ATOMIC_RELEASE); vkey = 0; }
    }
    return 1;
}

void voices_frame(void)
{
    static int was, wbr;
    static unsigned wimp;
    int br;
    unsigned imp;
    if (!enemy_opts()->voices || !g_config.iso_path[0]) { was = 0; return; }   /* (in effect: a co-op guest's is the host's) */
    br = biorand_next(); imp = voice_import_hash();
    if (was && br == wbr && imp == wimp) return;   /* (asked when turned on and when BioRand's choice or the imported lines change, until
        it could be: an import's lines read at once, not at the next room load, which then had no plan for its room and kept it quiet:
        a new game's whole opening) */
    wbr = br; wimp = imp;
    was = voices_want();
}

/* ---------------------------------------------------------------- the table */
int tp_count(void)
{
    int s = __atomic_load_n(&state, __ATOMIC_ACQUIRE), zero = 0;
    if (s == 2) return nrows;
    if (!s && __atomic_compare_exchange_n(&state, &zero, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        SDL_Thread* t = SDL_CreateThread(scan, "rooms", NULL);
        if (t) SDL_DetachThread(t);
        else __atomic_store_n(&state, 3, __ATOMIC_RELEASE);
    }
    return 0;
}

int tp_reading(void) { return __atomic_load_n(&state, __ATOMIC_ACQUIRE) == 1; }
void tp_wait(void) { tp_count(); while (tp_reading()) SDL_Delay(1); }
const TpRoom* tp_room(int i) { return i >= 0 && i < tp_count() ? &rows[i].r : NULL; }
int tp_find(int stg, int rom) { return tp_count() && stg >= 0 && stg < 10 && rom >= 0 && rom < 100 ? at[stg * 100 + rom] : -1; }

int tp_stage_first(int stg, int* n)
{
    int i = 0, k = 0, c = tp_count();
    while (i < c && rows[i].r.stg < stg) i++;
    while (i + k < c && rows[i + k].r.stg == stg) k++;
    *n = k;
    return i;
}

const char* tp_stage_name(int stg) { return stg >= 0 && stg < 10 ? stages[stg] : "?"; }

const char* tp_place_name(int stg, int rom)
{
    unsigned k = RoomNameSwitch((unsigned)(stg * 100 + rom));
    if (k && k < SDL_arraysize(g_cheat.rooms) && g_cheat.rooms[k][0]) return g_cheat.rooms[k];
    for (int j = 0; j < (int)SDL_arraysize(labels); j++) if (labels[j].stg == stg && labels[j].rom == rom) return labels[j].name;
    return NULL;
}

const char* tp_place_full(int stg, int rom)
{
    for (int j = 0; j < (int)SDL_arraysize(full); j++) if (full[j].stg == stg && full[j].rom == rom) return full[j].name;
    return tp_place_name(stg, rom);
}

const char* tp_room_name(int i, int with_file, char* b, int n)
{
    const TpRoom* r = tp_room(i);
    const char* nm;
    if (!r) { snprintf(b, n, "-"); return b; }
    nm = tp_place_name(r->stg, r->rom);
    if (r->custom && !r->tag[0]) snprintf(b, n, "Custom room %s", r->file);
    else if (r->custom || nm) snprintf(b, n, with_file ? "%s (%s)" : "%s", r->custom ? r->tag : nm, r->file);
    else snprintf(b, n, "Room %d (%s)", r->rom, r->file);
    return b;
}

int tp_entries(int i) { const TpRoom* r = tp_room(i); return r ? (r->npos ? r->npos : 1) : 0; }

const char* tp_entry_name(int i, int pos, char* b, int n)
{
    const Row* r = tp_room(i) ? &rows[i] : NULL;
    char from[96];
    int k = r && pos >= 0 && pos < TP_POS ? r->nsrc[pos] : 0;
    if (r && !r->r.npos) snprintf(b, n, "Entry %d (no arrival points available)", pos);
    else if (!k) snprintf(b, n, "Entry %d", pos);
    else {
        if (r->src[pos][0] == i) snprintf(from, sizeof(from), "this room");
        else tp_room_name(r->src[pos][0], 0, from, sizeof(from));
        if (k > 1) snprintf(b, n, "Entry %d: from %s +%d", pos, from, k - 1);
        else snprintf(b, n, "Entry %d: from %s", pos, from);
    }
    return b;
}

const char* tp_entry_sources(int i, int pos, char* b, int n)
{
    const Row* r = tp_room(i) ? &rows[i] : NULL;
    char nm[96];
    b[0] = 0;
    for (int k = 0; r && pos >= 0 && pos < TP_POS && k < r->nsrc[pos]; k++) {
        tp_room_name(r->src[pos][k], 1, nm, sizeof(nm));
        snprintf(b + strlen(b), n - strlen(b), "%s%s", k ? "\n" : "", r->src[pos][k] == i ? "this room" : nm);
    }
    return b;
}
