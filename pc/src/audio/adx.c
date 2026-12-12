/*
 * CRI ADX middleware (ADXF file system + ADXT stream player) on the host.
 *
 * ADXF: AFS archive partitions and plain files, read from the disc image.
 * ADXT: stream state machine with the same status/time behaviour as the
 *       original (the game waits on ADXT_STAT_PLAYEND for voice lines), driven
 *       by the audio mixer when it plays the stream, or by wall-clock time.
 */
#include "../ps2_platform.h"
#include "audio.h"
#include "../host/biorand.h"
#include "../host/lang.h"
#include "../host/hub_room.h"
#include "../gs/hdcensus.h"
#include "../../include/pc_parse.h"
#include <SDL3/SDL.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef _WIN32
#include <dirent.h>
#endif

#define ADXF_STAT_STOP    1
#define ADXF_STAT_READING 2
#define ADXF_STAT_READEND 3
#define ADXF_STAT_ERROR   4

#define ADXT_STAT_STOP    0
#define ADXT_STAT_DECINFO 1
#define ADXT_STAT_PREP    2
#define ADXT_STAT_PLAYING 3
#define ADXT_STAT_DECEND  4
#define ADXT_STAT_PLAYEND 5
#define ADXT_STAT_ERROR   6

#define SECTOR 2048

/* ---------------- mods folder ----------------
   Files in $RECVX_MODS (default ./mods) replace disc files without touching the image
   (docs/modding/README.md "The mods folder"): <mods>/NAME for files opened by name (room files RM_SRRC.RDX, also names the
   disc does not have, and plain ISO files), <mods>/<AFS file>/<id> for entries of AFS archives
   (e.g. mods/MRY.AFS/12). While BioRand is on, <mods>/biorand/ (its pack: room files, SYSTEM.AFS/10, /11;
   not its title picture ADV.AFS/2) comes first; off, that folder is not looked at (pc/src/host/biorand.h). */
/* dir/name, its letters' case as the folder has them: the game asks for upper-case names (SYSMES.ALD), a mod may
   bring sysmes.ald (Windows' file system ignores case anyway) */
static FILE* mod_fopen(const char* dir, const char* name, char* path, size_t npath)
{
    FILE* f;
    snprintf(path, npath, "%s/%s", dir, name);
    if ((f = pc_fopen(path, "rb"))) return f;
#ifndef _WIN32
    {
        size_t at = strlen(dir) + 1, n;
        if (at >= npath) return NULL;
        while (name[0]) {   /* each part of name (MRY.AFS/12): the folder's entry of that name in any case */
            const char* end = strchr(name, '/');
            DIR* d;
            struct dirent* e;
            int found = 0;
            n = end ? (size_t)(end - name) : strlen(name);
            path[at - 1] = 0;
            if (!(d = opendir(path))) return NULL;
            while ((e = readdir(d)))
                if (strlen(e->d_name) == n && !SDL_strncasecmp(e->d_name, name, n) && at + n + 1 < npath) {
                    path[at - 1] = '/';
                    memcpy(path + at, e->d_name, n + 1);
                    found = 1;
                    break;
                }
            closedir(d);
            if (!found) { snprintf(path, npath, "%s/%s", dir, name); return NULL; }
            at += n + 1;
            name += n + (end != NULL);
        }
        f = pc_fopen(path, "rb");
    }
#endif
    return f;
}

static FILE* mod_open_path(const char* name, uint32_t* size, char* path, size_t npath, int* srcp)
{
    static const char* dir;
    FILE* f = NULL;
    const char* ld;
    int src = LF_BIORAND;
    if (!dir) dir = SDL_getenv("RECVX_MODS") ? SDL_getenv("RECVX_MODS") : "mods";
    while (*name == '\\' || *name == '/') name++;
    if (biorand_active() && SDL_strcasecmp(name, "ADV.AFS/2")) {   /* (not its title picture: its colours are broken; the disc's, or an HD pack's) */
        char bd[512];
        snprintf(bd, sizeof bd, "%s/biorand", dir);
        f = mod_fopen(bd, name, path, npath);
    }
    if (!f) { f = mod_fopen(dir, name, path, npath); src = LF_MODS; }
    if (!f && (ld = pc_lang_file_dir(name))) {   /* the language's version of the file (lang.h; docs/LANGUAGES.md; its names upper case) */
        char up[64];
        int i;
        for (i = 0; name[i] && i < 63; i++) up[i] = name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i];
        up[i] = 0;
        snprintf(path, npath, "%s/%s", ld, up);
        f = pc_fopen(path, "rb");
        src = LF_LANG;
    }
    pc_lang_file_opened(name, f ? src : LF_DISC);
    if (!f) return NULL;
    if (srcp) *srcp = src;   /* (LF_*) */
    {
        long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
        if (n < 0 || n > 0x7FFFF800L) {   /* (sizes are ints in the game; whole sectors are read) */
            host_log("mods: %s cannot be read\n", path);
            fclose(f);
            return NULL;
        }
        *size = (uint32_t)n;
    }
    if (src != LF_LANG) host_log("mods: %s replaces the disc file (%u bytes)\n", path, *size);
    return f;
}
static FILE* mod_open(const char* name, uint32_t* size) { char path[512]; return mod_open_path(name, size, path, sizeof path, NULL); }
FILE* pc_mod_fopen(const char* name, uint32_t* size) { return mod_open(name, size); }   /* (movie_glue.c: a movie) */

int pc_mod_file_size(const char* name)
{
    uint32_t size;
    FILE* f;
    if (hub_room_file(name, &size)) return (int)size;   /* the hub's room, while it is served (hub_room.h) */
    f = mod_open(name, &size);
    if (!f) return -1;
    fclose(f);
    return (int)size;
}

/* Optional room-bank dependency, authored text only: RM_1150.SPQ.key contains
   a decimal retail key such as 60 (RM_0060). No recursive aliases. */
int pc_mod_room_sound_key(int key)
{
    const char* dir = SDL_getenv("RECVX_MODS");
    char path[512], text[32], *end;
    long donor;
    FILE* f;
    if (key != (donor = hub_room_sound_key(key))) return (int)donor;   /* the hub's room: the save room's bank */
    if (key < 0 || key > 9999) return key;
    if (snprintf(path, sizeof(path), "%s/RM_%04d.SPQ.key",
                 dir ? dir : "mods", key) >= (int)sizeof(path)) return key;
    f = pc_fopen(path, "r");
    if (!f) return key;
    if (!fgets(text, sizeof(text), f)) { fclose(f); return key; }
    fclose(f);
    donor = strtol(text, &end, 10);
    if (end == text || donor < 0 || donor > 9999) return key;
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') ++end;
    if (*end) return key;
    host_log("mods: room sound key %04d uses %04ld\n", key, donor);
    return (int)donor;
}

/* ---------------- AFS partitions ---------------- */
#define MAX_PT 32
typedef struct { uint32_t lsn; uint32_t count; uint32_t* ofs; uint32_t* size; char name[32]; } Partition;
static Partition pt[MAX_PT];

#define AFS_BAD 0xFFFFFFFFu   /* Partition.size of an entry outside the archive */
static int load_partition(int ptid, const char* fname)
{
    uint32_t lsn, size, count, nsec, bad = 0;
    uint8_t sec[SECTOR], *toc;
    uint32_t *ofs, *len;
    int n;
    Partition* p;
    if (ptid < 0 || ptid >= MAX_PT) return 0;
    p = &pt[ptid];   /* (unusable until this parse has succeeded) */
    SDL_free(p->ofs); SDL_free(p->size);
    memset(p, 0, sizeof(*p));
    if (!cdvd_find_file(fname, &lsn, &size)) { host_log("adxf: partition file %s not found\n", fname); return 0; }
    if (!cdvd_read_sectors(lsn, 1, sec) || (n = pc_afs_count(sec, size)) < 0) { host_log("adxf: %s is not AFS (or its table does not fit it)\n", fname); return 0; }
    count = (uint32_t)n;
    nsec = (8 + count * 8 + SECTOR - 1) / SECTOR;   /* (count <= PC_AFS_MAX: no overflow) */
    toc = SDL_malloc((size_t)nsec * SECTOR);
    ofs = SDL_malloc((count ? count : 1) * sizeof(uint32_t));
    len = SDL_malloc((count ? count : 1) * sizeof(uint32_t));
    if (!toc || !ofs || !len || !cdvd_read_sectors(lsn, nsec, toc)) {
        host_log("adxf: cannot read the table of %s\n", fname);
        SDL_free(toc); SDL_free(ofs); SDL_free(len);
        return 0;
    }
    for (uint32_t i = 0; i < count; i++)
        if (!pc_afs_entry(toc, i, size, &ofs[i], &len[i])) { len[i] = AFS_BAD; bad++; }
    SDL_free(toc);
    if (bad) host_log("adxf: %s: %u entries outside the archive, not read\n", fname, bad);
    while (*fname == '\\') fname++;
    SDL_strlcpy(p->name, fname, sizeof(p->name));
    p->lsn = lsn;
    p->ofs = ofs;
    p->size = len;
    p->count = count;
    return 1;
}

int adx_afs_locate(int ptid, int fid, uint32_t* lsn, uint32_t* size)
{
    if (ptid < 0 || ptid >= MAX_PT || !pt[ptid].ofs || fid < 0 || (uint32_t)fid >= pt[ptid].count || pt[ptid].size[fid] == AFS_BAD) return 0;
    *lsn = pt[ptid].lsn + pt[ptid].ofs[fid] / SECTOR;
    *size = pt[ptid].size[fid];
    return 1;
}

/* the AFS file of partition ptid (ITEM1.AFS), NULL none (lang_glue.c: a language's file pages) */
const char* adx_afs_name(int ptid) { return ptid >= 0 && ptid < MAX_PT && pt[ptid].name[0] ? pt[ptid].name : NULL; }

/* bytes [off, off + n) of the disc file at sector lsn (also lang_glue.c) */
int adx_disc_read(uint32_t lsn, uint32_t off, void* dst, uint32_t n)
{
    uint8_t sec[SECTOR];
    for (uint32_t k; n; dst = (char*)dst + k, off += k, n -= k) {
        k = SECTOR - off % SECTOR < n ? SECTOR - off % SECTOR : n;
        if (!cdvd_read_sectors(lsn + off / SECTOR, 1, sec)) return 0;
        memcpy(dst, sec + off % SECTOR, k);
    }
    return 1;
}

/* ---------------- ADXF ---------------- */
typedef struct { int used; uint32_t lsn, size, pos_sct; int stat; FILE* host; PcPart* parts; int nparts; const unsigned char* mem; } AdxfFile;   /* (parts: lang.h pc_lang_disc_parts; mem: a file in memory, the hub's room) */
static AdxfFile files[32];
static int pt_stat[MAX_PT];

void ADXF_Init(void) {}
void ADXF_Finish(void) {}

int ADXF_LoadPartitionNw(int ptid, const char* fname, void* dir, void* ptinfo)
{
    (void)dir; (void)ptinfo;
    pt_stat[ptid & (MAX_PT - 1)] = load_partition(ptid, fname) ? ADXF_STAT_READEND : ADXF_STAT_ERROR;
    return 0;
}
int ADXF_GetPtStat(int ptid) { return pt_stat[ptid & (MAX_PT - 1)]; }

/* a partition of a folder's files <dir>/<id>.adx instead of an AFS archive (the imported voice lines: cast_glue.c), dir NULL
   none; 1 the folder is there */
static char* pt_dir[MAX_PT];
int adx_folder_partition(int ptid, const char* dir)
{
    if (ptid < 0 || ptid >= MAX_PT) return 0;
    if (!dir) { SDL_free(pt_dir[ptid]); pt_dir[ptid] = NULL; return 0; }
    if (!pt_dir[ptid] || strcmp(pt_dir[ptid], dir)) { SDL_free(pt_dir[ptid]); pt_dir[ptid] = SDL_strdup(dir); }
    pt_stat[ptid] = SDL_GetPathInfo(dir, NULL) ? ADXF_STAT_READEND : ADXF_STAT_ERROR;
    return pt_stat[ptid] == ADXF_STAT_READEND;
}

/* file fid of partition ptid from a file (its path, size): a folder partition's, else <mods>/<AFS file>/<id>; NULL: the disc's */
static FILE* entry_open(int ptid, int fid, uint32_t* size, char* path, size_t npath)
{
    char name[64];
    FILE* f;
    long n;
    if (ptid < 0 || ptid >= MAX_PT) return NULL;
    if (pt_dir[ptid]) {
        snprintf(path, npath, "%s/%d.adx", pt_dir[ptid], fid);
        if (!(f = pc_fopen(path, "rb"))) return NULL;
        if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || n > 0x7FFFF800L) { fclose(f); return NULL; }
        *size = (uint32_t)n;
        return f;
    }
    if (!pt[ptid].name[0]) return NULL;
    snprintf(name, sizeof(name), "%s/%d", pt[ptid].name, fid);
    return mod_open_path(name, size, path, npath, NULL);
}

static AdxfFile* new_file(void)
{
    for (int i = 0; i < 32; i++) if (!files[i].used) { memset(&files[i], 0, sizeof(files[i])); files[i].used = 1; files[i].stat = ADXF_STAT_STOP; return &files[i]; }
    host_log("adxf: out of handles\n");
    return NULL;
}

static AdxfFile* open_host(FILE* hf, uint32_t size)
{
    AdxfFile* f = new_file();
    if (!f) { fclose(hf); return NULL; }
    f->host = hf; f->size = size;
    return f;
}

/* a file of the mods folder by name, NULL if there is none (adxwrap.c OpenAfsIsoFile) */
void* pc_mod_open(const char* name)
{
    uint32_t size;
    const unsigned char* m = hub_room_file(name, &size);
    FILE* hf;
    AdxfFile* f;
    if (m) {   /* the hub's room (hub_room.h), from memory */
        if ((f = new_file())) { f->mem = m; f->size = size; }
        return f;
    }
    hf = mod_open(name, &size);
    return hf ? open_host(hf, size) : NULL;
}

void ADXF_Close(void* h);
const char* pc_part_file(int ptid, int flid, char* path, int n);   /* actor_glue.c: an imported player part file for this entry, NULL none */
void* ADXF_OpenAfs(int ptid, int flid)
{
    uint32_t lsn, size, n;
    AdxfFile* f;
    FILE* hf;
    char name[64], path[1200];
    int src;
    if (pc_part_file(ptid, flid, path, sizeof path) && (hf = pc_fopen(path, "rb"))) {   /* (the Dreamcast Steve: docs/IMPORT_DREAMCAST.md) */
        long len = fseek(hf, 0, SEEK_END) ? -1 : ftell(hf);
        if (len > 4096 && len < (16L << 20)) { host_log("adxf: %s for %d/%d (%ld bytes)\n", path, ptid, flid, len); return open_host(hf, (uint32_t)len); }
        fclose(hf);
    }
    if (ptid >= 0 && ptid < MAX_PT && pt[ptid].name[0]) {
        hdcensus_afs(pt[ptid].name, flid);   /* (HD textures: a player model's or weapon's replacements loaded ahead) */
        snprintf(name, sizeof(name), "%s/%d", pt[ptid].name, flid);
        if ((hf = mod_open_path(name, &size, path, sizeof path, &src))) {
            f = open_host(hf, size);
            if (f && src == LF_LANG && adx_afs_locate(ptid, flid, &lsn, &n) && (f->parts = malloc(PC_PARTS_MAX * sizeof(PcPart)))) {
                f->lsn = lsn;   /* a language's file: parts of it the disc's */
                if ((f->nparts = pc_lang_disc_parts(name, hf, size, lsn, n, f->parts, PC_PARTS_MAX)) < 0) {   /* the disc's whole */
                    ADXF_Close(f);
                    pc_lang_file_opened(name, LF_DISC);
                    f = NULL;
                } else if (!f->nparts) { free(f->parts); f->parts = NULL; }
            }
            if (f) return f;
        }
    }
    if (!adx_afs_locate(ptid, flid, &lsn, &size)) { host_log("adxf: no file %d in partition %d\n", flid, ptid); return NULL; }
    if (!(f = new_file())) return NULL;
    f->lsn = lsn; f->size = size;
    return f;
}

void* ADXF_Open(const char* fname, void* atr)
{
    uint32_t lsn, size;
    AdxfFile* f;
    (void)atr;
    if ((f = pc_mod_open(fname))) return f;
    if (!cdvd_find_file(fname, &lsn, &size)) { host_log("adxf: cannot open %s\n", fname); return NULL; }
    if (!(f = new_file())) return NULL;
    f->lsn = lsn; f->size = size;
    return f;
}

void ADXF_Close(void* h)
{
    AdxfFile* f = h;
    if (!f) return;
    if (f->host) fclose(f->host);
    f->host = NULL;
    free(f->parts);
    f->parts = NULL;
    f->nparts = 0;
    f->used = 0;
}
int ADXF_GetFsizeByte(void* h) { return h ? (int)((AdxfFile*)h)->size : 0; }
int ADXF_GetFsizeSct(void* h) { return h ? (int)((((AdxfFile*)h)->size + SECTOR - 1) / SECTOR) : 0; }
int ADXF_GetStat(void* h) { return h ? ((AdxfFile*)h)->stat : ADXF_STAT_ERROR; }
int ADXF_Stop(void* h) { if (h) ((AdxfFile*)h)->stat = ADXF_STAT_STOP; return 0; }

int ADXF_ReadNw32(void* h, int nsct, void* buf)
{
    AdxfFile* f = h;
    if (!f) return 0;
    if (f->mem) {   /* whole sectors, as from the disc: the tail of the last one is zero */
        uint64_t at = (uint64_t)f->pos_sct * SECTOR, want = (uint64_t)nsct * SECTOR, got = at < f->size ? f->size - at : 0;
        if (got > want) got = want;
        if (got) memcpy(buf, f->mem + at, (size_t)got);
        memset((char*)buf + got, 0, (size_t)(want - got));
        f->stat = ADXF_STAT_READEND;
    } else if (f->host) {   /* whole sectors, as from the disc: the tail of the last one is zero */
        size_t want = (size_t)nsct * SECTOR, got;
        fseek(f->host, (long)f->pos_sct * SECTOR, SEEK_SET);
        got = fread(buf, 1, want, f->host);
        memset((char*)buf + got, 0, want - got);
        for (int k = 0; k < f->nparts; k++) {   /* the disc's bytes there (lang.h pc_lang_disc_parts) */
            const PcPart* p = &f->parts[k];
            uint64_t a = (uint64_t)f->pos_sct * SECTOR, lo = a > p->off ? a : p->off, hi = (uint64_t)p->off + p->len;
            if (hi > a + got) hi = a + got;
            if (lo < hi) adx_disc_read(f->lsn, p->disc + (uint32_t)(lo - p->off), (char*)buf + (lo - a), (uint32_t)(hi - lo));
        }
        f->stat = ADXF_STAT_READEND;
    } else
    f->stat = cdvd_read_sectors(f->lsn + f->pos_sct, (uint32_t)nsct, buf) ? ADXF_STAT_READEND : ADXF_STAT_ERROR;
    f->pos_sct += (uint32_t)nsct;
    ps2_poll_interrupts();
    return nsct;
}
int ADXF_ReadNw(void* h, int nsct, void* buf) { return ADXF_ReadNw32(h, nsct, buf); }

/* ---------------- ADXT ---------------- */
#define MAX_ADXT 8
typedef struct {
    int used, stat, paused, loop;
    int vol;                 /* 0.1 dB, 0 = max, -999 = mute */
    uint32_t rate, total, channels;
    uint64_t start_ns, pause_ns, paused_total_ns;
    int voice;               /* mixer voice, -1 if none */
} AdxTalk;
static AdxTalk talk[MAX_ADXT];
static int output_mono;
static uint64_t played_samples(AdxTalk* t);

void ADXT_Init(void) {}
void ADXT_Finish(void) {}
void ADXT_SetupHostFs(void* prm) { (void)prm; }
void ADXT_SetupDvdFs(void* prm) { (void)prm; }
void ADXT_SetNumRetry(int n) { (void)n; }
void ADXT_SetOutputMono(int flag) { output_mono = flag; audio_set_mono(flag); }
void ADXPS2_SetupThrd(void* p) { (void)p; }
void ADXPS2_Lock(void) {}
void ADXPS2_Unlock(void) {}

void* ADXT_Create(int maxnch, void* work, int worksize)
{
    (void)maxnch; (void)work; (void)worksize;
    for (int i = 0; i < MAX_ADXT; i++) if (!talk[i].used) {
        memset(&talk[i], 0, sizeof(talk[i]));
        talk[i].used = 1; talk[i].stat = ADXT_STAT_STOP; talk[i].voice = -1;
        return &talk[i];
    }
    return NULL;
}

void ADXT_Stop(void* h)
{
    AdxTalk* t = h;
    if (!t) return;
    if (t->stat == ADXT_STAT_PLAYING && SDL_getenv("RECVX_CAST_TRACE") && t->rate)   /* test aid (the voice lines' log) */
        host_log("adxt: stop talk %d at %d of %d ms\n", (int)(t - talk), (int)(played_samples(t) * 1000 / t->rate), (int)((uint64_t)t->total * 1000 / t->rate));
    if (t->voice >= 0) { audio_stream_stop(t->voice); t->voice = -1; }
    t->stat = ADXT_STAT_STOP;
}

void ADXT_Destroy(void* h) { AdxTalk* t = h; if (!t) return; ADXT_Stop(h); t->used = 0; }

static uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

void ADXT_StartAfs(void* h, int ptid, int fid)
{
    AdxTalk* t = h;
    uint32_t lsn = 0, size;
    uint8_t hdr[SECTOR] = { 0 };
    char path[1200];
    FILE* hf = NULL;
    int ok, mod = 0;
    if (!t) return;
    ADXT_Stop(h);
    hf = entry_open(ptid, fid, &size, path, sizeof path);   /* <mods>/<AFS file>/<id>, as ADXF_OpenAfs; a folder partition's */
    if (hf) { rewind(hf); ok = fread(hdr, 1, SECTOR, hf) >= 0x34; fclose(hf); mod = 1; }
    else ok = adx_afs_locate(ptid, fid, &lsn, &size) && cdvd_read_sectors(lsn, 1, hdr);
    if (!ok || hdr[0] != 0x80) {
        host_log("adxt: cannot start %d/%d\n", ptid, fid);
        t->stat = ADXT_STAT_ERROR;
        return;
    }
    t->channels = hdr[7];
    t->rate = be32(hdr + 8);
    t->total = be32(hdr + 12);
    /* loop flag: version 3 header at 0x18, version 4 at 0x24 */
    t->loop = (hdr[0x12] == 3) ? be32(hdr + 0x18) != 0 : (hdr[0x12] == 4) ? be32(hdr + 0x24) != 0 : 0;
    t->start_ns = SDL_GetTicksNS();
    t->paused_total_ns = 0;
    t->paused = 0;
    t->stat = ADXT_STAT_PLAYING;
    t->voice = audio_stream_start_adx(mod ? path : g_config.iso_path, mod ? 0 : (uint64_t)lsn * SECTOR, size, t->vol);
    host_log("adxt: start %d/%d (%u Hz, %u ch, %u samples, loop %d) voice %d talk %d%s%s\n", ptid, fid, t->rate, t->channels, t->total, t->loop, t->voice, (int)(t - talk), mod ? " from " : "", mod ? path : "");
}

/* how long file fid of partition ptid plays (its ADX header, as ADXT_StartAfs finds it), ms; 0 unknown (the voice
   lines: pc/glue/cast_glue.c; also a damaged header: a rate below 8000 Hz or over 10 minutes, which a line's wait for
   its end would take as is) */
int adx_length_ms(int ptid, int fid)
{
    uint32_t lsn, size;
    uint8_t hdr[SECTOR] = { 0 };
    char path[1200];
    FILE* hf = NULL;
    int ok;
    hf = entry_open(ptid, fid, &size, path, sizeof path);
    if (hf) { rewind(hf); ok = fread(hdr, 1, SECTOR, hf) >= 0x34; fclose(hf); }
    else ok = adx_afs_locate(ptid, fid, &lsn, &size) && cdvd_read_sectors(lsn, 1, hdr);
    if (!ok || hdr[0] != 0x80 || be32(hdr + 8) < 8000) return 0;
    uint64_t ms = (uint64_t)be32(hdr + 12) * 1000 / be32(hdr + 8);
    return ms <= 10 * 60 * 1000 ? (int)ms : 0;
}

/* file fid of partition ptid as ADXT_StartAfs plays it (a mods file first): its loudness per 1/30 s (audio_adx_levels) */
int adx_levels(int ptid, int fid, unsigned char* out, int max)
{
    uint32_t lsn = 0, size;
    char path[1200];
    FILE* hf = NULL;
    hf = entry_open(ptid, fid, &size, path, sizeof path);
    if (hf) { fclose(hf); return audio_adx_levels(path, 0, size, out, max); }
    return adx_afs_locate(ptid, fid, &lsn, &size) ? audio_adx_levels(g_config.iso_path, (uint64_t)lsn * SECTOR, size, out, max) : -1;
}

static uint64_t played_samples(AdxTalk* t)
{
    uint64_t now = t->paused ? t->pause_ns : SDL_GetTicksNS();
    if (t->voice >= 0) return audio_stream_position(t->voice);
    return (now - t->start_ns - t->paused_total_ns) * t->rate / 1000000000ull;
}

int ADXT_GetStat(void* h)
{
    AdxTalk* t = h;
    if (!t) return ADXT_STAT_ERROR;
    if (t->stat == ADXT_STAT_PLAYING && !t->loop && t->rate) {
        int done = t->voice >= 0 ? audio_stream_finished(t->voice) : played_samples(t) >= t->total;
        if (done) t->stat = ADXT_STAT_PLAYEND;
        if (done && SDL_getenv("RECVX_CAST_TRACE")) host_log("adxt: end talk %d (%d ms)\n", (int)(t - talk), (int)((uint64_t)t->total * 1000 / t->rate));
    }
    return t->stat;
}

void ADXT_GetTime(void* h, int* ncount, int* tscale)
{
    AdxTalk* t = h;
    if (!t || t->stat < ADXT_STAT_PLAYING) { *ncount = 0; *tscale = 1; return; }
    *ncount = (int)played_samples(t);
    *tscale = (int)(t->rate ? t->rate : 1);
}

/* ADXT_Pause is provided by the decomp (ps2_cri_adxt.c): it is empty on the retail PS2 build. */

void ADXT_SetOutVol(void* h, int vol)
{
    AdxTalk* t = h;
    if (!t) return;
    t->vol = vol;
    if (t->voice >= 0) audio_stream_volume(t->voice, vol);
}

void ADXT_SetSvrFreq(void* h, int f) { (void)h; (void)f; }
void ADXT_SetReloadSct(void* h, int n) { (void)h; (void)n; }
void ADXT_SetAutoRcvr(void* h, int m) { (void)h; (void)m; }
