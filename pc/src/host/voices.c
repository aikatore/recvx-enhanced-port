/* The voice-line randomizer's catalogue and picks (docs/ACTORS.md "Voice lines"; the game side: pc/glue/cast_glue.c
   pc_voice_on). Every cutscene line is a VoiceOn of a room script (op 25: kind, voice u16, mode, fade, record): a file of
   the voice archive of the room's disc (VOICE1.AFS for stages 0..5, VOICE2.AFS for 6..9). Who says it is the record
   whose mouth the next LipSet (op 61: bank, record, lip entry) moves, before another VoiceOn; without one, the VoiceOn's
   own record (kind 1; its position, mostly the speaker's). The catalogue holds the lines with a LipSet of a story
   character, with that lip entry's bytes (pairs phoneme, time; 0xFF ends) copied from the room: what another role says
   in its place and how its mouth moves. Read from the room files as the teleport list reads them (teleport.c, its
   thread); nothing of the disc is in the repository. No game state here: ctest "cast". */
#include "cast.h"
#include "../import/import.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../include/pc_math.h"   /* pc_sort: equal elements in the same order with every C library */

enum { OP_END = 0, OP_IFEL = 1, OP_ELSE = 2, OP_ENDIF = 3, OP_VOICEON = 25, OP_MESSAGE = 31, OP_LIPSET = 61, OP_LIPSTART = 63, OP_EVTEND = 255 };

static unsigned rd32(const unsigned char* d, long n, long o) { return o >= 0 && o <= n - 4 ? d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (unsigned)d[o + 3] << 24 : 0; }

int voice_lipset(const unsigned char* p, int n, int (*insn)(const unsigned char*), int* rec)
{
    for (int k = 0, o = 0, len; k < 16 && o + 4 <= n; k++, o += len) {
        if (p[o] == OP_LIPSET) { *rec = p[o + 2]; return p[o + 3]; }
        if (p[o] == OP_VOICEON || p[o] == OP_END || p[o] == OP_EVTEND || (len = insn(p + o)) <= 0) return -1;
    }
    return -1;
}

int voice_lipset_before(const unsigned char* p, const unsigned char* von, int (*insn)(const unsigned char*))
{
    for (int k = 0, len; p < von && k < 4; k++, p += len)
        if ((*p != OP_LIPSTART && *p != OP_MESSAGE) || (len = insn(p)) <= 0) return 0;
    return p == von;
}

static const char* const voice_names[VOICE_CHARACTERS] = { NULL, NULL, NULL, NULL, NULL, NULL, NULL, "Jill", "Rebecca", "Billy", "Carlos",
    "Richard", "Ada", "HUNK", "Kevin", "Mark", "Jim", "George", "David", "Alyssa", "Yoko", "Cindy", "Leon", "Krauser", "Sherry", "Annette", "Manuela",
    "Javier", "Marvin", "Chris", "Wesker", "Claire", "Steve", "Alfred", "Alexia" };
const char* voice_name(int c) { return c >= CAST_CHARACTERS && c < VOICE_CHARACTERS ? voice_names[c] : cast_name(c); }
int voice_base(int c) { return c >= VOICE_UC_CHRIS && c < VOICE_CHARACTERS ? "\1\3\0\2\4\5"[c - VOICE_UC_CHRIS] : c; }   /* (Chris, Wesker, Claire,
    Steve, Alfred, Alexia) */
int voice_twin(int c) { return c == 4 ? 5 : c == 5 ? 4 : -1; }

/* the imported lines (voice_import_load), of each import (VOICE_DISC_UC + k): published whole, never freed (the scan thread may read
   the one before) */
typedef struct { unsigned short vid; signed char chr; unsigned char conf, grunt; } VoiceImp;   /* conf: 0 sure, 1 pair, 2 guess (used), 3 weak (only checked), 4 none */
typedef struct { const VoiceImp* l; int n; unsigned hash; int count[VOICE_CHARACTERS]; } Imports;
#define IMPORTS 2
static Imports* imports[IMPORTS];
static const Imports* imp_now(int k) { return __atomic_load_n(&imports[k], __ATOMIC_ACQUIRE); }
unsigned voice_import_hash(void)
{
    unsigned a = imp_now(0) ? imp_now(0)->hash : 0, b = imp_now(1) ? imp_now(1)->hash : 0, h;
    if (!b) return a;   /* (Umbrella Chronicles' alone: as before) */
    h = ((a * 16777619u) ^ b) * 16777619u;
    return h ? h : 1;
}
int voice_import_count(int c)
{
    int n = 0;
    for (int k = 0; k < IMPORTS; k++) { const Imports* m = imp_now(k); n += m && c >= 0 && c < VOICE_CHARACTERS ? m->count[c] : 0; }
    return n;
}

/* a voices.txt name as a voice character of the imported lines (the cast's: their imported pools), -1 none */
static int imp_char(const char* s, size_t n)
{
    for (int c = CAST_CHARACTERS; c < VOICE_CHARACTERS; c++) if (strlen(voice_names[c]) == n && !strncmp(s, voice_names[c], n)) return c;
    return -1;
}

void voice_import_load(int disc, const char* text)
{
    unsigned h = 2166136261u;
    Imports* m;
    VoiceImp* l;
    int cap = 0, k = disc - VOICE_DISC_UC;
    if (k < 0 || k >= IMPORTS) return;
    if (!text) { if (imp_now(k)) __atomic_store_n(&imports[k], (Imports*)NULL, __ATOMIC_RELEASE); return; }
    for (const char* p = text; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    h = h ? h : 1;
    if (imp_now(k) && imp_now(k)->hash == h) return;
    for (const char* p = text; *p; p++) cap += *p == '\n';
    if (!(m = calloc(1, sizeof *m)) || !(l = calloc((size_t)cap + 2, sizeof *l))) { free(m); return; }
    for (const char* p = text; *p;) {   /* n | source id | speaker | confidence | ms | kind | scenario */
        const char *f[7], *e = strchr(p, '\n');
        size_t len[7];
        int k = 0;
        if (!e) e = p + strlen(p);
        for (const char* q = p; k < 7 && q <= e; k++) {
            const char* bar = memchr(q, '|', (size_t)(e - q));
            const char* end = bar ? bar : e;
            while (q < end && *q == ' ') q++;
            f[k] = q; len[k] = (size_t)(end - q);
            while (len[k] && (f[k][len[k] - 1] == ' ' || f[k][len[k] - 1] == '\r')) len[k]--;
            q = end + 1;
        }
        if (k == 7 && *p != '#' && m->n < cap + 1 && f[0][0] >= '0' && f[0][0] <= '9') {
            VoiceImp* v = &l[m->n++];
            static const char* const conf[] = { "sure", "pair", "guess", "weak" };
            v->vid = (unsigned short)atoi(f[0]);
            v->chr = (signed char)imp_char(f[2], len[2]);
            for (v->conf = 0; v->conf < 4 && (len[3] != strlen(conf[v->conf]) || strncmp(f[3], conf[v->conf], len[3])); v->conf++);
            v->grunt = len[5] == 5 && !strncmp(f[5], "grunt", 5);
            if (v->chr >= 0 && v->conf < 3 && (v->grunt || (len[5] == 4 && !strncmp(f[5], "line", 4)))) m->count[v->chr]++;
            else if (!(len[5] == 4 && !strncmp(f[5], "line", 4)) && !v->grunt) v->chr = -1;   /* (radio, the civilians: nobody's) */
        }
        p = *e ? e + 1 : e;
    }
    m->l = l; m->hash = h;
    __atomic_store_n(&imports[k], m, __ATOMIC_RELEASE);
}

/* the imported lines as the catalogue takes them: of a known speaker, or checked by hand (VOICE_CONFIRMED: theirs, the cast's
   characters' the imported pools; "do not use", a later part: none); by character, disc and file */
static int imp_cmp(const void* a, const void* b)
{
    const VoiceLine *x = a, *y = b;
    return x->chr != y->chr ? x->chr - y->chr : x->disc != y->disc ? x->disc - y->disc : x->vid - y->vid;
}
static VoiceLine* imp_lines(int* count)
{
    static const unsigned char pool[CAST_CHARACTERS] = { VOICE_IMP_CLAIRE, VOICE_UC_CHRIS, VOICE_IMP_STEVE, VOICE_UC_WESKER, VOICE_IMP_ALFRED, VOICE_IMP_ALEXIA, 0 };   /* (a
        line checked as the cast's: their imported pool; Rodrigo none) */
    int total = 0, n = 0;
    VoiceLine* out;
    for (int k = 0; k < IMPORTS; k++) total += imp_now(k) ? imp_now(k)->n : 0;
    out = total ? calloc((size_t)total, sizeof *out) : NULL;
    for (int k = 0; out && k < IMPORTS; k++) {
        const Imports* m = imp_now(k);
        for (int i = 0; m && i < m->n; i++) {
            const VoiceImp* v = &m->l[i];
            const VoiceCurated* cv = voice_curated(VOICE_DISC_UC + k, v->vid);
            int chr = v->conf < 3 ? v->chr : -1;
            if (cv && cv->flags & (VOICE_EXCLUDE | VOICE_PART)) continue;
            if (cv && cv->flags & VOICE_CONFIRMED) chr = cv->chr >= 0 && cv->chr < CAST_CHARACTERS ? (pool[cv->chr] ? pool[cv->chr] : -1) : cv->chr;
            if (chr < CAST_CHARACTERS || chr >= VOICE_CHARACTERS) continue;   /* (never in the cast's own pools) */
            out[n++] = (VoiceLine){ .room = VOICE_NO_ROOM, .vid = v->vid, .disc = (unsigned char)(VOICE_DISC_UC + k), .chr = (unsigned char)chr,
                                    .grunt = (unsigned char)(v->grunt || (cv && cv->flags & VOICE_GRUNT)) };
        }
    }
    if (n) pc_sort(out, (size_t)n, sizeof *out, imp_cmp);
    *count = n;
    return out;
}

int voice_model_chr(int m)
{
    if (m >= 0 && m < ACTOR_MODELS) return cast_character(actor_models[m].id, actor_models[m].mdlver);
    if (m >= ACTOR_PART && (m < ACTOR_PART + 5 || m == ACTOR_PART + ACTOR_DC_PART)) return (m - ACTOR_PART) & 3;   /* the player files (4: Claire's second
        costume; 6 the Dreamcast Steve) */
    if (m >= ACTOR_MODELS && m < ACTOR_MODELS + __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE) && actor_imports[m - ACTOR_MODELS].id)   /* a model in
        the game's own format (the Dreamcast Steve): its record type's character, as the catalogue's */
        return cast_character(actor_imports[m - ACTOR_MODELS].id, actor_imports[m - ACTOR_MODELS].mdlver);
    if (m >= ACTOR_MODELS && m < ACTOR_MODELS + __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE) && actor_import_file[m - ACTOR_MODELS] &&
        (actor_import_src[m - ACTOR_MODELS] == IMPORT_UMBRELLA || actor_import_src[m - ACTOR_MODELS] == IMPORT_DARKSIDE)) {   /* a player model of
        Umbrella Chronicles or The Darkside Chronicles, by its id (<dir>/<id>/<id>.cvxm) */
        typedef struct { char id[4]; int c; } Id;
        static const Id uc[] = { { "PCR", VOICE_UC_CHRIS }, { "PWS", VOICE_UC_WESKER }, { "PJL", VOICE_JILL },
            { "PRB", VOICE_REBECCA }, { "PBI", VOICE_BILLY }, { "PCA", VOICE_CARLOS }, { "PRC", VOICE_RICHARD }, { "PAD", VOICE_ADA }, { "PHK", VOICE_HUNK }, { "" } },
            dsc[] = { { "PLO", VOICE_LEON }, { "PCL", VOICE_IMP_CLAIRE }, { "PST", VOICE_IMP_STEVE }, { "PCR", VOICE_UC_CHRIS }, { "PKR", VOICE_KRAUSER },
            { "PAD", VOICE_ADA }, { "PSH", VOICE_SHERRY }, { "PAN", VOICE_ANNETTE }, { "PMA", VOICE_MANUELA }, { "PMB", VOICE_MARVIN }, { "PAF", VOICE_IMP_ALFRED },
            { "PAX", VOICE_IMP_ALEXIA }, { "" } };
        const char *f = actor_import_file[m - ACTOR_MODELS], *s = strrchr(f, '/');
        s = s ? s + 1 : f;
        for (const Id* i = actor_import_src[m - ACTOR_MODELS] == IMPORT_UMBRELLA ? uc : dsc; i->id[0]; i++)
            if (!strncmp(s, i->id, 3)) return voice_import_count(i->c) ? i->c : voice_base(i->c) != i->c ? voice_base(i->c) : -1;
    }
    return -1;   /* other imported models, the zombies' entry: no lines of their own */
}

int g_voice_mouths = 1;
/* the lines without a LipSet whose VoiceOn record is surely the speaker: in the same script, at least 9 in 10 of the lines
   with a LipSet that name that record are said by it; none naming it: every line with one names its speaker. Tried on the
   US disc's lines with both (the LipSet's record the speaker), each judged by the others: 294 of the 428 pass and 284 of
   those are right (97 %, against 81 % for all); 133 of the 191 lines without a LipSet pass. Also (k0) the lines placed at
   the player (kind 0) without a LipSet, which name no record: said by the record that every kind-0 line of the same
   script with a LipSet moves the mouth of (at least one; Claire waking up in RM_6000, Alfred in RM_1020) */
typedef struct { unsigned short room, vid; unsigned char rec, k0; } Sure;

/* the catalogue: built on the scan thread (scan, sure), published whole (voice_scan_done, voice_cache_load), read-only after
   that. A newer one replaces it (other room files: the mods, BioRand; ponytail: the old one is kept, a few KB a rebuild,
   since the game thread may still point into it) */
typedef struct { const VoiceLine* lines; int first[VOICE_CHARACTERS + 1]; const Sure* sure; int sure_n; } Cat;
static Cat* cat;
static VoiceLine* scan;
static Sure* sure;
static int scan_n, scan_cap, sure_n, sure_cap;
static const Cat* cat_now(void) { return __atomic_load_n(&cat, __ATOMIC_ACQUIRE); }

/* the lines checked by hand (docs/ACTORS.md "Lines checked by hand"): a few hundred rows, looked up once per line */
static const VoiceCurated curation[] = {
#include "voice_curation.inc"
};
static const VoiceCurated* cur = curation;
void voice_curation_use(const VoiceCurated* t) { cur = t ? t : curation; }
const VoiceCurated* voice_curated(int disc, int vid)
{
    for (const VoiceCurated* c = cur; c->disc; c++) if (c->disc == disc && c->vid == vid) return c;
    return NULL;
}

typedef struct { int room, ofs, vid, ms, gap; } VoicePlayed;
static const VoicePlayed played[] = {
#define VOICE_PLAYED
#include "voice_curation.inc"
#undef VOICE_PLAYED
};
static int played_cmp(const void* a, const void* b)
{
    const VoicePlayed *x = a, *y = b;
    return x->room != y->room ? (x->room > y->room) - (x->room < y->room) : (x->ofs > y->ofs) - (x->ofs < y->ofs);
}
int voice_played_ms(int room, int ofs, int vid, int* gap)
{
    VoicePlayed k = { room, ofs, 0, 0, 0 };
    const VoicePlayed* p = bsearch(&k, played, sizeof played / sizeof played[0] - 1, sizeof played[0], played_cmp);
    if (!p || p->vid != vid) { *gap = -1; return -1; }   /* (another file there: another room file, a mod's) */
    *gap = p->gap;
    return p->ms;
}

static void add(int room, int disc, int vid, int chr, const unsigned char* lip, int lip_n, int grunt)
{
    VoiceLine* l;
    unsigned char* b = NULL;
    if (scan_n == scan_cap) {
        VoiceLine* q = realloc(scan, sizeof(VoiceLine) * (size_t)(scan_cap + 256));
        if (!q) return;
        scan = q; scan_cap += 256;
    }
    if (lip_n && !(b = malloc((size_t)lip_n))) return;
    if (lip_n) memcpy(b, lip, (size_t)lip_n);
    l = &scan[scan_n++];
    l->room = (unsigned short)room; l->vid = (unsigned short)vid; l->disc = (unsigned char)disc; l->chr = (unsigned char)chr;
    l->lip = b; l->lip_n = (unsigned short)lip_n; l->grunt = (unsigned char)!!grunt;
}

/* lip entry k of the room's list (hed02: a u32 per enemy record, the room motions, the mouths, then the lips: size, bytes;
   -1 ends); its length up to and with the 0xFF, 0 none */
static int lip_entry(const unsigned char* d, long n, int k, const unsigned char** out)
{
    long o = rd32(d, n, rd32(d, n, 0x18) + 4 * ((long)rd32(d, n, rd32(d, n, 0x10) + 0x80 + 2 * 4) + 2));
    for (int i = 0; o > 0 && o + 4 <= n && i <= k; i++) {
        unsigned sz = rd32(d, n, o);
        if (sz == 0xFFFFFFFFu || sz > (unsigned)(n - o - 4)) return 0;
        if (i == k) {
            for (unsigned j = 0; j < sz && j < 4096; j += 2)
                if (d[o + 4 + j] == 0xFF) { *out = d + o + 4; return (int)j + 1; }
            return 0;
        }
        o += 4 + sz;
    }
    return 0;
}

/* the phoneme for a tick this loud: the scenes' lips over their lines' sound (the catalogue's 341 lines with lips, mean |sample| in
   1/30 s, audio_adx_levels' scale, while each shows): 0 the shut mouth (in 76 % of its ticks under 12), 2 at 57 on average,
   4 80, 3 88, 5 97, 1 106 (the widest) */
static int lip_phoneme(int lv) { return lv < 12 ? 0 : lv < 68 ? 2 : lv < 84 ? 4 : lv < 97 ? 3 : 1; }

int voice_lips_make(const unsigned char* lv, int n, unsigned char* out, int max)
{
    int o = 0, i = 0;
    while (i < n && o + 3 <= max) {
        int ph = lip_phoneme(lv[i]), j = i + 1, t;
        while (j < n && (lip_phoneme(lv[j]) == ph || j - i < 2)) j++;   /* (a shape held 2 ticks at least: no flutter) */
        for (t = (j - i) * 2; t > 0 && o + 3 <= max; t -= 254) { out[o++] = (unsigned char)ph; out[o++] = (unsigned char)(t < 254 ? t : 254); }
        i = j;
    }
    if (!o) return 0;
    out[o++] = 0xFF;
    return o;
}

void voice_scan_room(int room, const unsigned char* d, int n, int (*insn)(const unsigned char*))
{
    long rom = rd32(d, n, 0x10), base = rd32(d, n, 0x1C), ep = rd32(d, n, rom + 2 * 4);
    int nr = (int)rd32(d, n, rom + 0x80 + 2 * 4), disc = room / 1000 < 6 ? 1 : 2;
    unsigned first_ofs, offs[260];
    int k = 0;
    if (base <= 0 || base >= n) return;   /* (the file's offsets: negative where long has 32 bits) */
    if (ep < 0 || ep >= n) ep = 0;
    if (nr > 128) nr = 128;               /* (the game's most: room.c bhSetRoom) */
    first_ofs = rd32(d, n, base);   /* hed03: offsets of scd0, scd1, the events, up to the first script */
    for (unsigned i = 0; i * 4 < first_ofs && k < 260 && base + (long)i * 4 + 4 <= n; i++) {
        unsigned v = rd32(d, n, base + (long)i * 4);
        offs[k++] = v;
        if (v && v < first_ofs) first_ofs = v;
    }
    for (int i = 0; i < k; i++) {   /* each script to its End outside any if-block (an event's also at op 255), as teleport.c sweep */
        long o = base + offs[i], ends[64], next = 0;
        int ne = 0, nq = 0, bad = 0;
        Sure q[64];   /* this script's lines without a LipSet that name a record (kind 1), or are placed at the player (kind 0) */
        unsigned short named[256] = { 0 }, right[256] = { 0 };   /* its lines with one naming each record, those said by it */
        int k0rec = -1, k0bad = 0;   /* the record its kind-0 lines with a LipSet move the mouth of; more than one */
        long pre = -1;               /* the end of the last LipSet no line before claims (pre_rec's mouth, entry pre_lip) */
        int pre_rec = 0, pre_lip = 0, claimed = 0;
        for (int j = 0; j < k; j++) if (offs[j] > offs[i] && (!next || offs[j] < (unsigned long)next)) next = offs[j];
        while (o >= 0 && o <= n - 8 && (!next || o < base + next)) {
            int op = d[o], len = insn(d + o), rec, lip;
            const unsigned char* b = NULL;
            while (ne && ends[ne - 1] <= o) ne--;
            if (len <= 0) break;
            lip = op == OP_VOICEON ? voice_lipset(d + o + len, (int)(n - o - len), insn, &rec) : -1;
            if (op == OP_VOICEON) {
                if (lip >= 0) claimed = 1;   /* (the next LipSet is this line's) */
                else if (pre >= 0 && voice_lipset_before(d + pre, d + o, insn)) { lip = pre_lip; rec = pre_rec; }   /* (the LipSet right before) */
                pre = -1;
            }
            if (op == OP_LIPSET) {
                if (claimed) claimed = 0;
                else { pre = o + len; pre_rec = d[o + 2]; pre_lip = d[o + 3]; }
            }
            if (op == OP_VOICEON && d[o + 1] == 1) {   /* (kind 1: the line names a record) */
                if (lip >= 0) { named[d[o + 6]]++; right[d[o + 6]] += rec == d[o + 6]; bad |= rec != d[o + 6]; }
                else if (nq < 64) q[nq++] = (Sure){ (unsigned short)room, (unsigned short)(d[o + 2] | d[o + 3] << 8), d[o + 6], 0 };
            } else if (op == OP_VOICEON && !d[o + 1]) {   /* (kind 0: at the player) */
                if (lip >= 0) { k0bad |= k0rec >= 0 && rec != k0rec; k0rec = rec; }
                else if (nq < 64) q[nq++] = (Sure){ (unsigned short)room, (unsigned short)(d[o + 2] | d[o + 3] << 8), 0, 1 };
            }
            if (op == OP_VOICEON) {
                int vid = d[o + 2] | d[o + 3] << 8, chr = -1, bn = 0;
                const VoiceCurated* cv = voice_curated(disc, vid);
                if (lip >= 0 && rec < nr && ep && (bn = lip_entry(d, n, lip, &b)) > 0) {
                    long r = ep + rec * 0x24;   /* ETTY_WORK: id at 4, mdlver at 9 */
                    chr = r + 0x24 <= n ? cast_character(d[r + 4] | d[r + 5] << 8, d[r + 9]) : -1;
                } else bn = 0;
                if (cv) {   /* checked by hand: its speaker, also without lips; a grunt the tool's guess without a LipSet's; not "do not use" */
                    if (cv->flags & VOICE_CONFIRMED || (chr < 0 && cv->flags & VOICE_GRUNT)) chr = cv->chr;
                    if (cv->flags & (VOICE_EXCLUDE | VOICE_PART)) chr = -1;   /* (a group's later parts: the first stands for it) */
                }
                if (chr >= 0 && (bn || cv)) add(room, disc, vid, chr, b, bn, cv && cv->flags & VOICE_GRUNT);
            }
            if (op == OP_IFEL && ne < 64) ends[ne++] = o + d[o + 1] + 1;
            else if (op == OP_ELSE) { if (ne) ne--; if (ne < 64) ends[ne++] = o + d[o + 1]; }
            else if (op == OP_ENDIF && ne) ne--;
            o += len;
            if (!ne && (op == OP_END || (i >= 2 && op == OP_EVTEND))) break;
        }
        for (int j = 0; j < nq; j++) {
            int r = q[j].rec;
            if (q[j].k0) { if (k0rec < 0 || k0bad) continue; q[j].rec = (unsigned char)k0rec; }
            else if (named[r] ? right[r] * 10 < named[r] * 9 : bad) continue;
            if (sure_n == sure_cap) {
                Sure* g = realloc(sure, sizeof(Sure) * (size_t)(sure_cap + 64));
                if (!g) break;
                sure = g; sure_cap += 64;
            }
            sure[sure_n++] = q[j];
        }
    }
}

int voice_room_lines(int room, const unsigned char* d, int n, int (*insn)(const unsigned char*), VoiceOnAt* out, int max)
{
    long rom = rd32(d, n, 0x10), base = rd32(d, n, 0x1C), ep = rd32(d, n, rom + 2 * 4);
    int nr = (int)rd32(d, n, rom + 0x80 + 2 * 4), disc = room / 1000 < 6 ? 1 : 2, k = 0, c = 0;
    unsigned first_ofs, offs[260];
#define CHR_OF(r) ((r) >= 0 && (r) < nr && ep && ep + (r) * 0x24L + 0x24 <= n ? cast_character(d[ep + (r) * 0x24 + 4] | d[ep + (r) * 0x24 + 5] << 8, d[ep + (r) * 0x24 + 9]) : -1)
    if (base <= 0 || base >= n) return 0;   /* (as voice_scan_room) */
    if (ep < 0 || ep >= n) ep = 0;
    if (nr > 128) nr = 128;
    first_ofs = rd32(d, n, base);
    for (unsigned i = 0; i * 4 < first_ofs && k < 260 && base + (long)i * 4 + 4 <= n; i++) {
        unsigned v = rd32(d, n, base + (long)i * 4);
        offs[k++] = v;
        if (v && v < first_ofs) first_ofs = v;
    }
    for (int i = 0; i < k; i++) {   /* (as voice_scan_room's sweep; the speaker as cast_glue.c pc_voice_on finds it) */
        long o = base + offs[i], ends[64], next = 0, pre = -1;
        int ne = 0, pre_rec = 0, claimed = 0;
        for (int j = 0; j < k; j++) if (offs[j] > offs[i] && (!next || offs[j] < (unsigned long)next)) next = offs[j];
        while (o >= 0 && o <= n - 8 && (!next || o < base + next)) {
            int op = d[o], len = insn(d + o), rec = -1;
            while (ne && ends[ne - 1] <= o) ne--;
            if (len <= 0) break;
            if (op == OP_VOICEON && c < max) {
                VoiceOnAt* v = &out[c++];
                const VoiceCurated* cv;
                v->script = i; v->ofs = (int)(o - base); v->disc = disc; v->vid = d[o + 2] | d[o + 3] << 8; v->kind = d[o + 1];
                v->branch = ne > 0; v->sp = -1;
                if (voice_lipset(d + o + len, (int)(n - o - len), insn, &rec) >= 0) { v->sp = rec; claimed = 1; }
                else if (pre >= 0 && voice_lipset_before(d + pre, d + o, insn)) v->sp = pre_rec;
                else if (v->kind == 1) v->sp = d[o + 6];
                else if (!v->kind) v->sp = voice_said_by(room, v->vid);
                pre = -1;
                v->own = CHR_OF(v->sp);
                if ((cv = voice_curated(disc, v->vid)) && cv->flags & VOICE_CONFIRMED) {   /* (the speaker checked by hand: that character's record) */
                    if (cv->chr < 0) v->own = -2;
                    else if (v->own != cv->chr) {
                        int s0 = v->sp, twin = v->own >= 0 && v->own == voice_twin(cv->chr);
                        for (v->sp = 0; v->sp < nr && CHR_OF(v->sp) != cv->chr; v->sp++);
                        if (v->sp >= nr && twin) v->sp = s0;   /* (none of that character: the VoiceOn's record, the twin, says it) */
                        v->own = v->sp < nr ? cv->chr : -3;
                    }
                }
            }
            if (op == OP_LIPSET) {
                if (claimed) claimed = 0;
                else { pre = o + len; pre_rec = d[o + 2]; }
            }
            if (op == OP_IFEL && ne < 64) ends[ne++] = o + d[o + 1] + 1;
            else if (op == OP_ELSE) { if (ne) ne--; if (ne < 64) ends[ne++] = o + d[o + 1]; }
            else if (op == OP_ENDIF && ne) ne--;
            o += len;
            if (!ne && (op == OP_END || (i >= 2 && op == OP_EVTEND))) break;
        }
    }
    return c;
#undef CHR_OF
}

/* ponytail: a linear search; a few hundred entries, looked up once per line */
int voice_sure(int room, int vid, int rec)
{
    const Cat* c = cat_now();
    for (int i = 0; c && i < c->sure_n; i++) if (c->sure[i].room == room && c->sure[i].vid == vid && c->sure[i].rec == rec) return 1;
    return 0;
}
int voice_said_by(int room, int vid)
{
    const Cat* c = cat_now();
    for (int i = 0; c && i < c->sure_n; i++) if (c->sure[i].k0 && c->sure[i].room == room && c->sure[i].vid == vid) return c->sure[i].rec;
    return -1;
}
int voice_sure_count(void) { const Cat* c = cat_now(); return c ? c->sure_n : -1; }

static void publish(VoiceLine* l, int n, const Sure* su, int sn)
{
    Cat* c = calloc(1, sizeof *c);
    int ni;
    VoiceLine *im = imp_lines(&ni), *q;
    if (ni && (q = realloc(l, sizeof *l * (size_t)(n + ni + 1)))) { memcpy(q + n, im, sizeof *l * (size_t)ni); l = q; n += ni; }   /* (the imported
        lines after the cast's: by character still) */
    free(im);
    if (!c) return;
    for (int k = 0, at = 0; k <= VOICE_CHARACTERS; k++) {
        while (at < n && l[at].chr < k) at++;
        c->first[k] = at;
    }
    c->lines = l; c->sure = su; c->sure_n = sn;
    __atomic_store_n(&cat, c, __ATOMIC_RELEASE);
}

static int by_line(const void* a, const void* b)
{
    const VoiceLine *x = a, *y = b;
    if (x->chr != y->chr) return x->chr - y->chr;
    if (x->disc != y->disc) return x->disc - y->disc;
    if (x->vid != y->vid) return x->vid - y->vid;
    if (!x->lip_n != !y->lip_n) return !x->lip_n - !y->lip_n;   /* (a room with its lips first) */
    return x->room - y->room;
}

void voice_scan_done(void)
{
    int i, j, n = 0;
    unsigned char* two;
    for (const VoiceCurated* c = cur; c->disc; c++) {   /* the lines checked by hand that no room's script says (room VOICE_NO_ROOM) */
        if (c->chr < 0 || c->chr >= CAST_CHARACTERS || c->disc > 2 || !(c->flags & (VOICE_CONFIRMED | VOICE_GRUNT)) || c->flags & (VOICE_EXCLUDE | VOICE_PART)) continue;
        for (i = 0; i < scan_n && (scan[i].disc != c->disc || scan[i].vid != c->vid); i++);
        if (i == scan_n) add(VOICE_NO_ROOM, c->disc, c->vid, c->chr, NULL, 0, c->flags & VOICE_GRUNT);
    }
    two = calloc((size_t)scan_n + 1, 1);
    if (scan_n) pc_sort(scan, (size_t)scan_n, sizeof(VoiceLine), by_line);
    for (i = 0; two && i < scan_n; i++)   /* a file said by two characters in the scripts is nobody's */
        for (j = 0; j < scan_n && !two[i]; j++) two[i] = scan[j].disc == scan[i].disc && scan[j].vid == scan[i].vid && scan[j].chr != scan[i].chr;
    for (i = 0; two && i < scan_n; i++) {   /* each file once: its first room's lips */
        if (two[i] || (n && scan[n - 1].disc == scan[i].disc && scan[n - 1].vid == scan[i].vid)) { free((void*)scan[i].lip); continue; }
        scan[n++] = scan[i];
    }
    free(two);
    publish(scan, n, sure, sure_n);
    scan = NULL; sure = NULL; scan_n = scan_cap = sure_n = sure_cap = 0;   /* (the next build starts afresh) */
}

int voice_count(int chr)
{
    const Cat* c = cat_now();
    if (!c) return -1;
    return chr >= 0 && chr < VOICE_CHARACTERS ? c->first[chr + 1] - c->first[chr] : 0;
}

const VoiceLine* voice_line(int chr, int i)
{
    const Cat* c = cat_now();
    return c && chr >= 0 && chr < VOICE_CHARACTERS && i >= 0 && i < c->first[chr + 1] - c->first[chr] ? &c->lines[c->first[chr] + i] : NULL;
}

/* ---------------------------------------------------------------- the catalogue on disk (teleport.c voices_want)
   "RVXV", the format, the key, the counts (lines, sure lines, lip bytes), an FNV-1a of the rest; then the lines (room,
   file, disc, character, grunt, 0, lip length: 10 bytes), the sure lines (room, file, record, k0: 6), the lips. Little
   endian, the same for every build. */
#define CACHE_HEAD 28
static unsigned fnv(unsigned h, const unsigned char* d, size_t n) { while (n--) h = (h ^ *d++) * 16777619u; return h; }
static unsigned g16(const unsigned char* d) { return d[0] | d[1] << 8; }
static unsigned g32(const unsigned char* d) { return d[0] | d[1] << 8 | d[2] << 16 | (unsigned)d[3] << 24; }
static unsigned char* p16(unsigned char* d, unsigned v) { d[0] = (unsigned char)v; d[1] = (unsigned char)(v >> 8); return d + 2; }
static unsigned char* p32(unsigned char* d, unsigned v) { return p16(p16(d, v & 0xFFFF), v >> 16); }

unsigned voice_cat_hash(void)
{
    unsigned h = fnv(2166136261u, (const unsigned char*)"voices 2", 8);   /* (bump with a change to the scan or the format) */
    for (const VoiceCurated* c = cur; c->disc; c++) {
        unsigned char r[7] = { c->disc, (unsigned char)c->vid, (unsigned char)(c->vid >> 8), (unsigned char)c->chr, c->flags, (unsigned char)c->next, (unsigned char)(c->next >> 8) };
        h = fnv(h, r, sizeof r);
    }
    if (voice_import_hash()) { unsigned v = voice_import_hash(); h = fnv(h, (const unsigned char*)&v, sizeof v); }   /* (the imported lines: none, as before) */
    return h;
}

unsigned voice_played_hash(void) { return fnv(2166136261u, (const unsigned char*)played, sizeof played); }

unsigned char* voice_cache_save(unsigned key, size_t* size)
{
    const Cat* c = cat_now();
    int nl = c ? c->first[CAST_CHARACTERS] : 0, i;
    size_t lips = 0, n;
    unsigned char *b, *d;
    if (!c) return NULL;
    for (i = 0; i < nl; i++) lips += c->lines[i].lip_n;
    n = CACHE_HEAD + (size_t)nl * 10 + (size_t)c->sure_n * 6 + lips;
    if (!(b = malloc(n))) return NULL;
    memcpy(b, "RVXV", 4);
    d = p32(p32(p32(p32(p32(b + 4, 1), key), (unsigned)nl), (unsigned)c->sure_n), (unsigned)lips) + 4;
    for (i = 0; i < nl; i++) {
        const VoiceLine* l = &c->lines[i];
        d = p16(p16(d, l->room), l->vid);
        *d++ = l->disc; *d++ = l->chr; *d++ = l->grunt; *d++ = 0;
        d = p16(d, l->lip_n);
    }
    for (i = 0; i < c->sure_n; i++) { d = p16(p16(d, c->sure[i].room), c->sure[i].vid); *d++ = c->sure[i].rec; *d++ = c->sure[i].k0; }
    for (i = 0; i < nl; i++) if (c->lines[i].lip_n) { memcpy(d, c->lines[i].lip, c->lines[i].lip_n); d += c->lines[i].lip_n; }
    p32(b + 24, fnv(2166136261u, b + CACHE_HEAD, n - CACHE_HEAD));
    *size = n;
    return b;
}

int voice_cache_load(const unsigned char* d, size_t n, unsigned key)
{
    unsigned nl, ns, lips, i, at = 0;
    const unsigned char *l, *q, *lp;
    VoiceLine* v;
    Sure* su;
    unsigned char* lb;
    if (n < CACHE_HEAD || memcmp(d, "RVXV", 4) || g32(d + 4) != 1 || g32(d + 8) != key) return 0;
    nl = g32(d + 12); ns = g32(d + 16); lips = g32(d + 20);
    if (nl > 65536 || ns > 65536 || lips > (1u << 24) || n != CACHE_HEAD + (size_t)nl * 10 + (size_t)ns * 6 + lips ||
        g32(d + 24) != fnv(2166136261u, d + CACHE_HEAD, n - CACHE_HEAD)) return 0;
    l = d + CACHE_HEAD; q = l + (size_t)nl * 10; lp = q + (size_t)ns * 6;
    for (i = 0; i < nl; i++) {   /* (by character, the lips adding up) */
        const unsigned char* e = l + i * 10;
        if (e[4] < 1 || e[4] > 2 || e[5] >= CAST_CHARACTERS || (i && e[5] < l[(i - 1) * 10 + 5]) || (at += g16(e + 8)) > lips) return 0;
    }
    if (at != lips || !(v = calloc(nl + 1, sizeof *v)) || !(su = calloc(ns + 1, sizeof *su)) || !(lb = malloc(lips + 1))) return 0;   /* ponytail: a failed calloc leaks the other */
    memcpy(lb, lp, lips);
    for (i = 0, at = 0; i < nl; i++) {
        const unsigned char* e = l + i * 10;
        v[i].room = (unsigned short)g16(e); v[i].vid = (unsigned short)g16(e + 2); v[i].disc = e[4]; v[i].chr = e[5]; v[i].grunt = e[6];
        v[i].lip_n = (unsigned short)g16(e + 8); v[i].lip = v[i].lip_n ? lb + at : NULL;
        at += v[i].lip_n;
    }
    for (i = 0; i < ns; i++) { const unsigned char* e = q + i * 6; su[i] = (Sure){ (unsigned short)g16(e), (unsigned short)g16(e + 2), e[4], e[5] }; }
    publish(v, (int)nl, su, (int)ns);
    return 1;
}

static unsigned mix(unsigned seed, int room, int disc, int vid, unsigned salt)
{
    unsigned h = seed * 2654435761u ^ ((unsigned)room * 40503u + (unsigned)vid * 0x9E3779B9u + (unsigned)disc * 0x85EBCA6Bu + salt * 0xC2B2AE35u);
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

/* how much a line of len ms fills an original of ms: 1000 + 5000 r^2 (r the part of the original's time it fills): one that
   fills it 6 times as likely as a one-word shout, one filling half 2.25 times (a soft preference: the pool stays wide) */
static unsigned fill_weight(int len, int ms)
{
    unsigned r = (unsigned)((len < ms ? len : ms) * 1000LL / ms);
    return 1000u + 5u * r * r / 1000u;
}

/* ... a line's in place of one of ms that may run to max_ms (0: any, alike): a gasp, grunt or shout (under VOICE_SHORT_MS)
   in place of a spoken line ten times less likely again; 0 one that runs longer or has no length. longer: only those that
   run longer, the shorter the likelier, (max_ms / len)^2 (cast_glue.c cuts them at the original's end) */
static unsigned line_weight(const VoiceLine* l, int ms, int max_ms, int (*ms_of)(const VoiceLine*), int longer)
{
    int len;
    unsigned w;
    if (!max_ms) return longer ? 0u : 1000u;
    if ((len = ms_of(l)) <= 0 || (len > max_ms) != longer) return 0;
    if (longer) return w = (unsigned)(1000LL * max_ms / len), w * w / 1000u + 1u;
    w = fill_weight(len, ms);
    return ms >= VOICE_SHORT_MS && len < VOICE_SHORT_MS ? w / 10u : w;
}

void voice_said_add(VoiceSaid* s, const VoiceLine* l)
{
    if (s->n == VOICE_SAID_MAX) memmove(s->l, s->l + 1, sizeof s->l[0] * --s->n);   /* (the oldest goes: as if not said) */
    s->l[s->n++] = l;
}

int voice_said_age(const VoiceSaid* s, const VoiceLine* l)
{
    for (int i = s->n - 1, k = 0; i >= 0; i--) {   /* (by file: a newer catalogue's line is the same line) */
        if (s->l[i]->chr != l->chr) continue;
        if (s->l[i]->disc == l->disc && s->l[i]->vid == l->vid) return k;
        k++;
    }
    return -1;
}

const VoiceLine* voice_pick(unsigned seed, int room, int disc, int vid, int chr, int ms, int max_ms, int (*ms_of)(const VoiceLine*),
                            int (*age)(const VoiceLine*), int grunts)
{
    const Cat* c = cat_now();
    const VoiceLine* l = c && chr >= 0 && chr < VOICE_CHARACTERS ? &c->lines[c->first[chr]] : NULL;
    int n = l ? c->first[chr + 1] - c->first[chr] : 0, fit = grunts & VOICE_PICK_FIT, i, k, a, tier, pool = 0, cool, best = -1, best_v = 0;
    unsigned h, w, sum = 0;
    if (n <= 0) return NULL;
    h = mix(seed, room, disc, vid, (unsigned)chr);
    grunts &= ~VOICE_PICK_FIT;
    if (ms <= 0 || max_ms <= 0 || !ms_of) max_ms = 0;   /* (any, alike) */
#define SKIP(x) (grunts != VOICE_PICK_ANY && (x)->grunt != (grunts == VOICE_PICK_GRUNTS))   /* (a grunt for a grunt, a spoken line for one) */
#define AGE(x) (age ? age(x) : -1)
#define TAKE(x) (tier ? (a = AGE(x)) < 0 || a >= cool : AGE(x) < 0)   /* (0: not said yet; 1, 2: out of the cooldown) */
#define WEIGHT(x) line_weight(x, ms, max_ms, ms_of, tier == 2)      /* (0, 1: those that end in time; 2: those that run longer) */
    for (i = 0; i < n; i++) pool += !SKIP(&l[i]) && (!max_ms || ms_of(&l[i]) > 0);   /* (the kind's lines with a length, also too long) */
    if (!pool) {   /* none has a length: any; not the one just said while another is there */
        for (k = 0, i = (int)(h % (unsigned)n); k < 2 * n; k++, i = (i + 1) % n)
            if (!SKIP(&l[i]) && (k >= n || AGE(&l[i]) != 0)) return &l[i];
        return NULL;
    }
    cool = pool / 2 > 3 ? pool / 2 : 3;   /* a line comes back only after this many others of the character: min(pool - 1, max(3, pool / 2)) */
    if (cool > pool - 1) cool = pool > 1 ? pool - 1 : 1;   /* (fit too: a gasp whose short lines are all among them stays quiet; one line: never twice in a row) */
    for (tier = 0; tier < (fit ? 2 : 3) && !sum; tier++)   /* of those that end in time: not said yet, else out of the cooldown; else
                                                                (not a gasp) one out of the cooldown that runs longer; weighted */
        for (i = 0; i < n; i++)
            if (!SKIP(&l[i]) && (w = WEIGHT(&l[i])) && TAKE(&l[i])) sum += w;
    if (!sum) {   /* none out of the cooldown: the least recently said, never the last; a gasp's the shortest out of the cooldown,
                     too long then (cast_glue.c keeps it quiet) */
        for (i = 0; i < n; i++) {
            int len = SKIP(&l[i]) ? 0 : max_ms ? ms_of(&l[i]) : 1, v;
            a = AGE(&l[i]);
            if (len <= 0 || (fit ? a >= 0 && a < cool : a == 0)) continue;
            v = fit ? -len : a < 0 ? 1 << 30 : a;
            if (best < 0 || v > best_v) { best = i; best_v = v; }
        }
        return best < 0 ? NULL : &l[best];
    }
    h %= sum;
    for (tier--, i = 0; i < n; i++) {
        if (SKIP(&l[i]) || !(w = WEIGHT(&l[i])) || !TAKE(&l[i])) continue;
        if (h < w) break;
        h -= w;
    }
    return &l[i];
#undef WEIGHT
#undef TAKE
#undef AGE
#undef SKIP
}

static VoiceChoice choose(const VoiceLine* const* as, unsigned seed, int room, int disc, int vid, int chr, int ms, int full, int pl, int gap,
                          int grunt, int (*ms_of)(const VoiceLine*), int (*age)(const VoiceLine*))
{
    VoiceChoice c = { 0 };
    int fit_only, max;
    if (!pl) { c.why = "cut by the next line at once"; return c; }   /* (the next line starts with it: the scene says nothing of it) */
    c.fit = pl > 0 ? pl : full;   /* (until the next line, else its whole length) */
    max = pl > 0 && gap > 0 ? gap : c.fit > 0 ? c.fit + VOICE_GRACE_MS : 0;   /* (by the next line's start, which stops what plays past
        it; else within the grace) */
    c.grunts = grunt ? VOICE_PICK_GRUNTS : VOICE_PICK_ANY;   /* (a grunt for a grunt) */
    if (!grunt && (full <= 0 || full >= VOICE_SHORT_MS)) c.grunts = VOICE_PICK_SPOKEN;   /* (a spoken line for one: never a grunt) */
    fit_only = full > 0 && full < VOICE_SHORT_MS;   /* (a gasp: one that ends in time, else quiet) */
    if (as && !(c.l = *as)) { c.why = "quiet in the plan"; return c; }   /* (voice_choose_as: the line the plan picked) */
    if (!as && !(c.l = voice_pick(seed, room, disc, vid, chr, c.fit, max, ms_of, age,
                                  c.grunts | (fit_only ? VOICE_PICK_FIT : 0)))) {   /* (latent but for grunts: a character with lines has one) */
        c.why = c.grunts == VOICE_PICK_GRUNTS ? "a grunt, and the character has none" : "no line picked";
        return c;
    }
    c.lms = ms_of(c.l);
    if (fit_only && c.lms > c.fit + VOICE_GRACE_MS) { c.l = NULL; c.why = "a short sound, and the character has none"; return c; }
    if (pl > 0 && gap > 0 && c.lms > gap) { c.cut = VOICE_CUT_FADE; c.stop = gap; }   /* (the next line would stop it at once) */
    else if (ms > 0 && c.lms > c.fit + VOICE_GRACE_MS) { c.cut = VOICE_CUT_GRACE; c.stop = c.fit; }
    return c;
}

VoiceChoice voice_choose(unsigned seed, int room, int disc, int vid, int chr, int ms, int full, int pl, int gap, int grunt,
                         int (*ms_of)(const VoiceLine*), int (*age)(const VoiceLine*))
{
    return choose(NULL, seed, room, disc, vid, chr, ms, full, pl, gap, grunt, ms_of, age);
}

VoiceChoice voice_choose_as(const VoiceLine* l, int ms, int full, int pl, int gap, int grunt, int (*ms_of)(const VoiceLine*))
{
    return choose(&l, 0, 0, 0, 0, -1, ms, full, pl, gap, grunt, ms_of, NULL);
}

/* ---------------------------------------------------------------- an enemy model's sounds in place of a line
   Every enemy sound is a program of SE bank 3, which a room's sound pack fills with its own types' sounds (docs/ENEMIES.md
   "Sounds of added types"). The programs here are each type's cries as its code requests them (enNN.c): those on the
   enemy voice channel (SeNo bit 24: the zombies' moans, the dog's barks, Nosferatu's screams), else its hurt and death
   cries, else what its moves sound like (the Tyrant has no voice: its blows and stomps). Each room's bank holds that
   type's sounds and no other type's under those numbers (the numbers collide between types). Program numbers only:
   the sounds are read from the disc. */
static const struct { unsigned char id; unsigned short room; unsigned char n, prog[8]; } creature[] = {
    {  3, 7080, 5, { 3, 4, 14, 16, 17 } },          /* Black Widow: bhEne03_CallSE's, bhEne03_DamageInit's 16, 17 */
    {  4, 3020, 8, { 2, 3, 4, 6, 7, 9, 13, 14 } },  /* Cerberus: the voice channel's barks, growls, howls */
    {  5, 8010, 2, { 17, 18 } },                    /* Hunter (both): bhEne05_InitDamage's hurt and death cries */
    {  6, 6030, 3, { 0, 3, 4 } },                   /* Moth: death, grab, hurt */
    {  7,  130, 3, { 5, 6, 7 } },                   /* Bat: the voice channel's 5, the death squeals */
    {  9, 2000, 4, { 12, 14, 15, 16 } },            /* Bandersnatch (both): the voice channel's (RM_3130 has no bank 3) */
    { 11, 7081, 2, { 1, 2 } },                      /* Spotter: its own two (the Hunters' rooms' bank) */
    { 12, 5820, 3, { 7, 8, 9 } },                   /* Alexia (First Form): the voice channel's */
    { 15, 5800, 3, { 10, 11, 12 } },                /* Nosferatu: the voice channel's (13 is in no bank) */
    { 17, 9280, 3, { 2, 8, 9 } },                   /* Monster Steve: the voice channel's */
    { 19, 5010, 5, { 5, 6, 7, 9, 13 } },            /* Tyrant (both): its voice channel's 2..4 are in no bank */
    { 20, 9170, 4, { 0, 1, 2, 3 } },                /* Ant: its room's four */
    { 21, 3140, 3, { 0, 1, 2 } },                   /* Albinoid (Infant): its room's three (RM_3120's are zombies') */
    { 22, 7100, 7, { 1, 2, 4, 5, 6, 10, 11 } },     /* Albinoid (Adult): the voice channel's */
    { 23, 9050, 5, { 3, 14, 16, 18, 20 } },         /* Giant Black Widow: bhEne23_CallSE's, bhEne23_DG04's 20 */
    { 26,  110, 4, { 20, 21, 22, 23 } },            /* Anatomist Zombie: the voice channel's (bhEne26_SePlay) */
};
/* a zombie's moans: programs 20..23 + add_seno[the type of its model version] (en01.c bhEne01_SePlay, ene01_typ_tbl) */
static const unsigned char zom_typ[][2] = { { 0, 0 }, { 1, 1 }, { 31, 2 }, { 18, 0 }, { 2, 3 }, { 3, 4 }, { 4, 5 }, { 32, 6 },
    { 33, 7 }, { 34, 8 }, { 21, 9 }, { 19, 3 }, { 5, 10 }, { 6, 11 }, { 35, 12 }, { 36, 13 }, { 22, 14 }, { 20, 10 }, { 7, 15 },
    { 8, 16 }, { 37, 17 }, { 38, 18 }, { 24, 15 }, { 9, 19 }, { 10, 20 }, { 25, 21 }, { 39, 22 }, { 40, 23 }, { 41, 24 },
    { 42, 25 }, { 43, 26 } };
static const unsigned char zom_add[27] = { 28, 32, 16, 0, 4, 8, 32, 36, 0, 8, 20, 24, 8, 12, 8, 12, 16, 4, 40, 36, 40, 0, 8, 24, 20, 28, 8 };
#define ZOM_TYPES (int)(sizeof zom_typ / sizeof zom_typ[0])

/* an imported monster of Umbrella Chronicles or The Darkside Chronicles (one whose import has not its own sounds: voice_monster)
   as the game's monster whose sounds it makes, by its id: the actor model of that type and model version, -1 none (the people) */
static int imp_monster(int m)
{
    static const struct { char id[4]; unsigned char type, ver; } as[] = {
        { "EZ", 1, 37 }, { "EFZ", 1, 37 }, { "EMZ", 1, 37 },   /* zombies: a civilian zombie's moans */
        { "EHT", 5, 0 }, { "ELK", 5, 0 },                      /* Hunter; the Licker none of its own: the Hunter's cries */
        { "ETY", 19, 0 }, { "ENS", 19, 0 },                    /* Tyrants; Nemesis a Tyrant */
        { "EGF", 15, 0 }, { "ELT", 15, 0 },                    /* G, Lisa Trevor: Nosferatu's (a mutated man's cries) */
        { "EAX", 12, 0 },                                      /* Alexia transformed: Alexia (First Form) */
        { "EEL", 4, 0 },                                       /* the Eliminator (an ape): Cerberus' growls */
        { "EIV", 9, 0 } };                                     /* Ivy (a plant): the Bandersnatch's */
    int k = m - ACTOR_MODELS;
    const char *f, *s;
    if (k < 0 || k >= __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE) || !(f = actor_import_file[k]) ||
        (actor_import_src[k] != IMPORT_UMBRELLA && actor_import_src[k] != IMPORT_DARKSIDE)) return -1;
    s = strrchr(f, '/') ? strrchr(f, '/') + 1 : f;
    for (int i = 0; i < (int)(sizeof as / sizeof as[0]); i++)
        if (!strncmp(s, as[i].id, strlen(as[i].id)))
            for (int a = 0; a < ACTOR_MODELS; a++) if (actor_models[a].id == as[i].type && actor_models[a].mdlver == as[i].ver) return a;
    return -1;
}

/* the imported monsters' own sounds (monsters.txt: voice_monster_load), of each import: published whole, never freed */
typedef struct { char key[8]; int n; const unsigned short* f; } MonModel;
typedef struct { int n, nm; const unsigned short* ms; const MonModel* m; unsigned hash; } Monsters;
static Monsters* monsters[IMPORTS];

void voice_monster_load(int imp, const char* text)
{
    unsigned h = 2166136261u;
    Monsters* s;
    unsigned short *ms, *f;
    MonModel* mm;
    int lines = 0, nf = 0;
    const char* p;
    if (imp < 0 || imp >= IMPORTS) return;
    if (!text) { __atomic_store_n(&monsters[imp], (Monsters*)NULL, __ATOMIC_RELEASE); return; }
    for (p = text; *p; p++) { h = (h ^ (unsigned char)*p) * 16777619u; lines += *p == '\n'; nf += *p == ' '; }
    if (monsters[imp] && monsters[imp]->hash == h) return;
    s = calloc(1, sizeof *s); ms = calloc((size_t)lines + 1, sizeof *ms); mm = calloc((size_t)lines + 1, sizeof *mm); f = calloc((size_t)nf + 1, sizeof *f);
    if (!s || !ms || !mm || !f) { free(s); free(ms); free(mm); free(f); return; }
    s->ms = ms; s->m = mm; s->hash = h;
    for (p = text; *p; p = *p ? p + 1 : p) {   /* n | sound | class | ms; model | key | n n ... */
        const char* e = p + strcspn(p, "\n");
        int n;
        if (*p >= '0' && *p <= '9') {
            const char* q = p;
            for (int k = 0; k < 3 && q; k++) q = memchr(q, '|', (size_t)(e - q)) ? (const char*)memchr(q, '|', (size_t)(e - q)) + 1 : NULL;
            if (q && (n = atoi(p)) >= 0 && n < lines && n == s->n) ms[s->n++] = (unsigned short)(atoi(q) > 0xFFFF ? 0xFFFF : atoi(q) < 0 ? 0 : atoi(q));   /* (in order) */
        } else if (!strncmp(p, "model | ", 8) && s->nm < lines) {
            MonModel* m = &mm[s->nm];
            const char *k = p + 8, *q = memchr(k, '|', (size_t)(e - k));
            if (!q || q - k < 2 || q - k > (int)sizeof m->key) { p = e; continue; }
            snprintf(m->key, sizeof m->key, "%.*s", (int)(q - k - 1), k);
            m->f = f;
            for (q++; q < e; q += strspn(q, " "))
                if (*q >= '0' && *q <= '9') { if ((n = atoi(q)) < s->n) f[m->n++] = (unsigned short)n; q += strspn(q, "0123456789"); }
                else q++;
            f += m->n;
            if (m->n) s->nm++;
        }
        p = e;
    }
    __atomic_store_n(&monsters[imp], s, __ATOMIC_RELEASE);
}

int voice_monster(int m, int* imp, int* out, int* len, int max)
{
    int k = m - ACTOR_MODELS, i, n = 0;
    const char *f, *s;
    const Monsters* ms;
    if (k < 0 || k >= __atomic_load_n(&actor_import_n, __ATOMIC_ACQUIRE) || !(f = actor_import_file[k]) ||
        (actor_import_src[k] != IMPORT_UMBRELLA && actor_import_src[k] != IMPORT_DARKSIDE)) return 0;
    if (!(ms = __atomic_load_n(&monsters[*imp = actor_import_src[k] == IMPORT_DARKSIDE], __ATOMIC_ACQUIRE))) return 0;
    s = strrchr(f, '/') ? strrchr(f, '/') + 1 : f;
    for (i = 0; i < ms->nm && strncmp(s, ms->m[i].key, strlen(ms->m[i].key)); i++);   /* (the first row of the model's key) */
    for (int j = 0; i < ms->nm && j < ms->m[i].n && n < max; j++) { out[n] = ms->m[i].f[j]; len[n++] = ms->ms[ms->m[i].f[j]]; }
    return n;
}

int voice_creature(int m, int alt, int* room, unsigned char* prog, int max)
{
    const ActorModel* am = m >= 0 && m < ACTOR_MODELS ? &actor_models[m] : NULL;
    int i, n = 0, add = 0;
    if (!am && (i = imp_monster(m)) >= 0) return voice_creature(i, alt, room, prog, max);
    if (!am || max < 44) return 0;
    if (am->id == 1 || am->id == 51 || am->id == 52) {   /* a zombie: its look's moans in its room, any there, RM_0030's */
        for (i = 0; i < ZOM_TYPES && zom_typ[i][0] != am->mdlver; i++);
        if (am->id == 1 && i < ZOM_TYPES) add = zom_add[zom_typ[i][1]];
        else if (!alt) alt = 1;   /* (the scripted zombies have no code of their own: any moans) */
        if (alt > 2) return 0;
        *room = alt == 2 || am->room == 9050 ? 30 : am->room;   /* (RM_9050's bank 3 is the spiders': Bandaged 2) */
        for (i = 20; i < 64; i++) if (alt || (i >= 20 + add && i < 24 + add)) prog[n++] = (unsigned char)i;
        return n;
    }
    for (i = 0; !alt && i < (int)(sizeof creature / sizeof creature[0]); i++)
        if (creature[i].id == am->id) {
            *room = creature[i].room;
            memcpy(prog, creature[i].prog, creature[i].n);
            return creature[i].n;
        }
    return 0;   /* the fish (no sounds), the hazmat man, the story cast (lines of their own) */
}

static int creature_pick(unsigned seed, int room, int disc, int vid, const int* len, int n, int ms, int max_ms, int last, unsigned salt)
{
    unsigned h = mix(seed, room, disc, vid, salt), sum = 0;
    int i, best = 0, pass;
    if (n <= 0) return -1;
    if (ms <= 0 || max_ms <= 0) max_ms = 0x7FFFFFFF, ms = 1;   /* (any, alike) */
    for (i = 1; i < n; i++) if (len[i] < len[best]) best = i;
    for (pass = n > 1 && last >= 0 && last < n ? 0 : 1; pass < 2 && !sum; pass++)   /* not the one before again, unless none else fits */
        for (i = 0; i < n; i++)
            if ((pass || i != last) && len[i] > 0 && len[i] <= max_ms) sum += fill_weight(len[i], ms);   /* (weighted as voice_pick's) */
    if (!sum) return best;   /* (none ends in time: the shortest) */
    h %= sum;
    for (pass--, i = 0; i < n; i++)
        if ((pass || i != last) && len[i] > 0 && len[i] <= max_ms) {
            unsigned w = fill_weight(len[i], ms);
            if (h < w) return i;
            h -= w;
        }
    return best;
}

int voice_creature_pick(unsigned seed, int room, int disc, int vid, const int* len, int n, int ms, int max_ms, int last)
{
    return creature_pick(seed, room, disc, vid, len, n, ms, max_ms, last, 0x100u);
}

int voice_creature_plan(unsigned seed, int room, int disc, int vid, const int* len, int n, int ms, int grace, int last, int* out, int max)
{
    int k, t = 0, left, p;
    if (n <= 0 || max <= 0) return 0;
    if (ms < VOICE_CR_LONG_MS) {   /* (a short line, or one of no known length: one sound, as long as it) */
        out[0] = creature_pick(seed, room, disc, vid, len, n, ms, ms > 0 ? ms + grace : 0, last, 0x100u);
        return 1;
    }
    for (k = 0; k < max && k < 3; k++) {   /* (a few, the next in what is left of half the line) */
        left = ms / 2 - t - (k ? VOICE_CR_GAP_MS : 0);
        if (k && left <= 0) break;
        p = creature_pick(seed, room, disc, vid, len, n, left, left, k ? out[k - 1] : last, 0x100u + (unsigned)k);
        if (k && (p == out[k - 1] || len[p] > left)) break;   /* (none else fits) */
        out[k] = p;
        t += (k ? VOICE_CR_GAP_MS : 0) + len[p];
    }
    return k;
}
