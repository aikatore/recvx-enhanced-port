/* Dreamcast GD-ROM images (docs/IMPORT_DREAMCAST.md "Disc images"): the user data of a sector by its disc address
   (LBA; the high-density area starts at 45000) from
   - a CUE sheet with one BIN file per track (Redump): a file's first sector is the next free address of its area
     (0, or 45000 after "REM HIGH-DENSITY AREA"), MODE1/2352, MODE2/2352 or MODE1/2048 sectors,
   - a GDI sheet (TOSEC, Dreamcast emulators): each track's address, type, sector size and file,
   - a MAME CHD (version 5, chdman createcd; TOSEC's .CD1 files are such images renamed; read by chd.c): the track
     list of its GD-ROM (or CD) metadata.
   Then ISO 9660 in the high-density area (sector 45016): files by path. */
#include "import.h"
#include "chd.h"
#include "../host/fileio.h"
#include "../../include/pc_parse.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#define GD_HD 45000u
#define GD_TRACKS 99
#define CD_FRAME 2352u
#define CHD_FRAME 2448u       /* a CD frame in a CHD: the sector and 96 bytes of subcode */

typedef struct GdTrack {
    uint32_t lba, n;          /* first address, sectors */
    int data;                 /* a data track */
    int file;                 /* CUE / GDI: its file (files[]); CHD: -1 */
    int64_t off;              /* CUE / GDI: byte offset of its first sector in the file; CHD: its first frame */
    uint32_t ssize, user;     /* bytes per sector, offset of the user data in it */
} GdTrack;

struct GdDisc {
    int ntrack;
    GdTrack t[GD_TRACKS];
    int nfile;
    FILE* f[GD_TRACKS];
    Chd* chd;
};

/* ---------------------------------------------------------------- CHD */
/* the tracks (GD-ROM: CHGD; CD: CHT2, CHTR): consecutive in the image, each padded to 4 frames; on a GD-ROM track 3
   starts the high-density area. A pregap stored with the track (PGTYPE V...) comes first. */
static int chd_tracks(GdDisc* d, char* err, int en)
{
    uint32_t lba = 0, frame = 0;
    int gd = 0;
    char tag[4], txt[256];
    if (chd_unit(d->chd) != CHD_FRAME) { snprintf(err, en, "not a CD image (CHD)"); return 0; }
    for (int i = 0; d->ntrack < GD_TRACKS && chd_meta(d->chd, i, tag, txt, sizeof(txt)) >= 0; i++) {
        char type[32] = "", pgtype[32] = "";
        int tk = 0, frames = 0, pregap = 0, pad = 0, postgap = 0;
        if (memcmp(tag, "CHGD", 4) && memcmp(tag, "CHT2", 4) && memcmp(tag, "CHTR", 4)) continue;
        gd |= !memcmp(tag, "CHGD", 4);
        if (!memcmp(tag, "CHGD", 4)) sscanf(txt, "TRACK:%d TYPE:%31s SUBTYPE:%*s FRAMES:%d PAD:%d PREGAP:%d PGTYPE:%31s PGSUB:%*s POSTGAP:%d", &tk, type, &frames, &pad, &pregap, pgtype, &postgap);
        else if (!memcmp(tag, "CHT2", 4)) sscanf(txt, "TRACK:%d TYPE:%31s SUBTYPE:%*s FRAMES:%d PREGAP:%d PGTYPE:%31s PGSUB:%*s POSTGAP:%d", &tk, type, &frames, &pregap, pgtype, &postgap);
        else sscanf(txt, "TRACK:%d TYPE:%31s SUBTYPE:%*s FRAMES:%d", &tk, type, &frames);
        if (frames <= 0) continue;
        GdTrack* t = &d->t[d->ntrack++];
        if (gd && tk == 3 && lba < GD_HD) lba = GD_HD;
        int skip = pgtype[0] == 'V' && pregap > 0 && pregap < frames ? pregap : 0;
        t->lba = lba + (uint32_t)skip; t->n = (uint32_t)(frames - skip);
        t->file = -1; t->off = frame + skip;
        t->data = strcmp(type, "AUDIO") != 0;
        t->ssize = CD_FRAME;
        t->user = !strncmp(type, "MODE2", 5) ? 24 : !strcmp(type, "MODE1") ? 0 : 16;   /* (MODE1: 2048-byte sectors) */
        if (!strcmp(type, "MODE1")) t->ssize = 2048;
        lba += (uint32_t)frames;
        frame += ((uint32_t)frames + 3) & ~3u;
    }
    if (!d->ntrack) { snprintf(err, en, "the CHD has no CD track list"); return 0; }
    return 1;
}

/* ---------------------------------------------------------------- CUE, GDI */
static int add_file(GdDisc* d, const char* sheet, const char* name)
{
    char p[1400];
    const char* s = strrchr(sheet, '/');
#ifdef _WIN32
    const char* b = strrchr(sheet, '\\');
    if (b && (!s || b > s)) s = b;
#endif
    if (d->nfile == GD_TRACKS) return -1;
    if (s) snprintf(p, sizeof(p), "%.*s/%s", (int)(s - sheet), sheet, name);
    else snprintf(p, sizeof(p), "%s", name);
    if (!(d->f[d->nfile] = pc_fopen(p, "rb"))) return -1;
    return d->nfile++;
}
static int64_t file_size(FILE* f) { return fseeko(f, 0, SEEK_END) ? -1 : (int64_t)ftello(f); }

static int cue_open(GdDisc* d, const char* path, FILE* f, char* err, int en)
{
    char line[1200];
    uint32_t lba = 0, flba = 0;
    int file = -1;
    while (fgets(line, sizeof(line), f) && d->ntrack < GD_TRACKS) {
        char* w = line;
        while (isspace((unsigned char)*w)) w++;
        if (!strncmp(w, "REM", 3) && strstr(w, "HIGH-DENSITY")) lba = GD_HD;
        else if (!strncmp(w, "FILE", 4)) {
            char *a = strchr(w, '"'), *b = a ? strrchr(a + 1, '"') : NULL;
            if (!a || !b) { snprintf(err, en, "a FILE line without a quoted name"); return 0; }
            *b = 0;
            if ((file = add_file(d, path, a + 1)) < 0) { snprintf(err, en, "cannot open %s", a + 1); return 0; }
            int64_t n = file_size(d->f[file]);
            if (n < 0) return 0;
            flba = lba;
            lba += (uint32_t)(n / CD_FRAME);   /* (the next file's first address; 2048-byte tracks: below) */
        } else if (!strncmp(w, "TRACK", 5) && file >= 0) {
            char mode[32] = "";
            sscanf(w, "TRACK %*d %31s", mode);
            GdTrack* t = &d->t[d->ntrack++];
            int64_t n = file_size(d->f[file]);
            t->file = file; t->off = 0; t->lba = flba;
            t->data = strcmp(mode, "AUDIO") != 0;
            t->ssize = !strcmp(mode, "MODE1/2048") ? 2048 : CD_FRAME;
            t->user = !strncmp(mode, "MODE2", 5) ? 24 : t->ssize == 2048 ? 0 : 16;
            t->n = (uint32_t)(n / t->ssize);
            if (t->ssize == 2048) lba = flba + t->n;
        }
    }
    if (!d->ntrack) { snprintf(err, en, "the CUE sheet lists no track"); return 0; }
    return 1;
}

static int gdi_open(GdDisc* d, const char* path, FILE* f, char* err, int en)
{
    char line[1200];
    int n = 0;
    if (!fgets(line, sizeof(line), f) || (n = atoi(line)) <= 0 || n > GD_TRACKS) { snprintf(err, en, "not a GDI sheet"); return 0; }
    while (d->ntrack < n && fgets(line, sizeof(line), f)) {
        unsigned tk, lba, type, ss;
        int used = 0;
        char name[1100];
        long long off = 0;
        if (sscanf(line, "%u %u %u %u %n", &tk, &lba, &type, &ss, &used) != 4) continue;
        char* s = line + used;
        if (*s == '"') { char* e = strchr(s + 1, '"'); if (!e) continue; snprintf(name, sizeof(name), "%.*s", (int)(e - s - 1), s + 1); off = atoll(e + 1); }
        else if (sscanf(s, "%1099s %lld", name, &off) < 1) continue;
        GdTrack* t = &d->t[d->ntrack++];
        if ((t->file = add_file(d, path, name)) < 0) { snprintf(err, en, "cannot open %s", name); return 0; }
        t->lba = lba; t->data = type == 4; t->ssize = ss == 2048 ? 2048 : CD_FRAME;
        t->user = t->ssize == 2048 ? 0 : 16;
        t->off = 0;   /* (the last field: an offset GDI writers always leave 0) */
        int64_t sz = file_size(d->f[t->file]);
        t->n = sz > 0 ? (uint32_t)(sz / t->ssize) : 0;
    }
    if (!d->ntrack) { snprintf(err, en, "the GDI sheet lists no track"); return 0; }
    return 1;
}

/* ---------------------------------------------------------------- the disc */
void gd_close(GdDisc* d)
{
    if (!d) return;
    for (int i = 0; i < d->nfile; i++) fclose(d->f[i]);
    chd_close(d->chd);
    free(d);
}

GdDisc* gd_open(const char* path, char* err, int en)
{
    GdDisc* d = calloc(1, sizeof(GdDisc));
    FILE* f = pc_fopen(path, "rb");
    char head[16] = "";
    int ok = 0;
    err[0] = 0;
    if (!d || !f) { snprintf(err, en, "cannot open the file"); if (f) fclose(f); free(d); return NULL; }
    if (fread(head, 1, sizeof(head), f) == sizeof(head) && !memcmp(head, "MComprHD", 8)) {
        rewind(f);
        ok = (d->chd = chd_open(f, err, en)) && chd_tracks(d, err, en);
        if (!d->chd) fclose(f);   /* (else d->chd owns it) */
    } else {
        const char* x = strrchr(path, '.');
        rewind(f);
        if (x && !strcasecmp(x, ".gdi")) ok = gdi_open(d, path, f, err, en);
        else if (x && !strcasecmp(x, ".cue")) ok = cue_open(d, path, f, err, en);
        else snprintf(err, en, "not a CUE or GDI sheet or a CHD image");
        fclose(f);
    }
    if (!ok) { if (!err[0]) snprintf(err, en, "out of memory"); gd_close(d); return NULL; }
    return d;
}

int gd_read(GdDisc* d, uint32_t lba, uint8_t* out)
{
    for (int i = 0; i < d->ntrack; i++) {
        const GdTrack* t = &d->t[i];
        if (!t->data || lba < t->lba || lba - t->lba >= t->n) continue;
        uint32_t k = lba - t->lba;
        if (t->file >= 0) {
            FILE* f = d->f[t->file];
            return !fseeko(f, (off_t)(t->off + (int64_t)k * t->ssize + t->user), SEEK_SET) && fread(out, 1, 2048, f) == 2048;
        }
        return chd_read(d->chd, (uint64_t)(t->off + k) * CHD_FRAME + t->user, out, 2048);
    }
    return 0;
}

/* `n` bytes from sector lba on (malloc'd) */
static uint8_t* gd_bytes(GdDisc* d, uint32_t lba, uint32_t n)
{
    uint8_t* b = malloc(((size_t)n + 2047) & ~(size_t)2047);
    for (uint32_t k = 0; b && k < (n + 2047) / 2048; k++)
        if (!gd_read(d, lba + k, b + (size_t)k * 2048)) { free(b); return NULL; }
    return b;
}

uint8_t* gd_file(GdDisc* d, const char* path, uint32_t* size)
{
    uint8_t pvd[2048];
    if (!gd_read(d, GD_HD + 16, pvd) || memcmp(pvd + 1, "CD001", 5)) return NULL;
    uint32_t ext = pc_rd32(pvd + 156 + 2), len = pc_rd32(pvd + 156 + 10);
    for (const char* p = path; *p;) {
        const char* e = strchr(p, '/');
        size_t pl = e ? (size_t)(e - p) : strlen(p);
        if (len > (4u << 20)) return NULL;
        uint8_t* dir = gd_bytes(d, ext, len);
        int found = 0;
        for (uint32_t o = 0; dir && o + 33 < len;) {
            uint8_t rl = dir[o];
            if (!rl) { o = (o / 2048 + 1) * 2048; continue; }
            if (o + rl > len || rl < 33 + dir[o + 32]) break;
            const char* nm = (const char*)dir + o + 33;
            size_t nl = dir[o + 32];
            while (nl && (nm[nl - 1] == '.' || nm[nl - 1] == ';' || isdigit((unsigned char)nm[nl - 1])) && memchr(nm, ';', nl)) nl--;   /* (";1") */
            if (nl == pl && !strncasecmp(nm, p, pl)) { ext = pc_rd32(dir + o + 2); len = pc_rd32(dir + o + 10); found = 1 + !(dir[o + 25] & 2); break; }
            o += rl;
        }
        free(dir);
        if (!found) return NULL;
        p = e ? e + 1 : p + pl;
        if (found == 2 && e) {   /* a file with more path: an entry of the AFS archive it is ("SYSTEM.AFS/12") */
            uint32_t k = (uint32_t)strtoul(p, NULL, 10), at = 8 + 8 * k, off;
            uint8_t* toc = len >= 8 && k < 4096 && at + 8 <= len ? gd_bytes(d, ext, at + 8) : NULL;
            int ok = toc && !memcmp(toc, "AFS", 3) && k < pc_rd32(toc + 4);
            off = ok ? pc_rd32(toc + at) : 0;
            ok = ok && !(off % 2048) && off < len && pc_rd32(toc + at + 4) <= len - off;
            if (ok) { ext += off / 2048; len = pc_rd32(toc + at + 4); }
            free(toc);
            if (!ok) return NULL;
            break;
        }
    }
    if (len > (64u << 20)) return NULL;
    *size = len;
    return gd_bytes(d, ext, len);
}
