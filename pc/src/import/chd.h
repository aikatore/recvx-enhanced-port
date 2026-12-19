/* MAME CHD images (chd.c): version 5, as chdman createcd / createdvd / createraw write them, read in place. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

/* A CHD's logical data: its hunks decoded (codecs zlib, lzma, zstd, huff, flac; CD: cdlz, cdzl, cdzs, cdfl, whose frames
   are 2352 bytes of sector and 96 of subcode: the subcode reads as zeros, a sector whose sync and ECC chdman stripped
   comes without them; its user data is whole). chd_open takes f (on success; else the caller closes it); NULL with why
   in err. One thread at a time per Chd (its hunk cache). */
typedef struct Chd Chd;
Chd* chd_open(FILE* f, char* err, int en);
int chd_magic(FILE* f);                                            /* 1: f is a CHD ("MComprHD"); f left at its start */
void chd_close(Chd* c);
uint32_t chd_unit(const Chd* c);                                   /* bytes per unit: 2448 a CD frame, 2048 a DVD sector */
int chd_read(Chd* c, uint64_t off, void* dst, size_t n);           /* n bytes of the logical data; 1 ok */
int chd_meta(Chd* c, int i, char tag[4], char* txt, size_t n);    /* the i-th metadata entry: its tag and text (NUL-ended;
                                                                      "" if longer than n - 1); its length, -1 no such entry */

/* A PS2 disc image as 2048-byte sectors: an ISO, or a CHD of one (createdvd; createcd: its first track, MODE1 or
   MODE2 form 1, a stored pregap skipped). pc_disc_open: a FILE* that pc_disc_read reads either way (a CHD's is
   registered with its reader; anything else is returned as an ISO for the caller to check); NULL with why in err.
   pc_disc_close closes both kinds. */
FILE* pc_disc_open(const char* path, char* err, int en);
int pc_disc_read(FILE* f, int64_t off, void* dst, size_t n);      /* 1 if all n bytes were read */
void pc_disc_close(FILE* f);
/* a file of the disc image f by its ISO 9660 path ("SLUS_201.84", "ENG/SYSMES1.ALD"; any case): buf NULL gives its size
   (-1 missing), else n bytes at off into buf: n, -1 not there or unreadable (native BioRand's reader, capi.h BrnRead) */
int64_t pc_disc_file(FILE* f, const char* path, int64_t off, void* buf, int64_t n);
int pc_disc_is_chd(FILE* f);                                       /* 1: a CHD (its reads decode) */
int64_t pc_disc_size(FILE* f);                                     /* the bytes pc_disc_read reads (a CHD: its sectors'; an ISO: the
                                                                      file's), -1 unknown */

/* chd_iso.c: a CHD of the game's disc written out as an ISO (docs/USER_GUIDE.md "CHD disc images"; the title's question,
   glue/chd_menu.c). chd_to_iso: the CHD's sectors (pc_disc_read, decoded on several threads) into iso + ".part", each
   chunk hashed (XXH3) as written, the file read back and every chunk's hash compared, then flushed to the disk and renamed
   to iso; a failure, a cancel or a crash leaves no iso (a crash may leave the .part, truncated by the next try). Before:
   the folder's free space (pc_disk_free) against the ISO's size. j: the progress, read by another thread (atomics);
   cancel set by it. Returns CHD_ISO_*; why in err (English, for the log). Any thread. */
enum { CHD_ISO_OK = 0, CHD_ISO_FAIL = -1, CHD_ISO_CANCELLED = -2, CHD_ISO_SPACE = -3 };
typedef struct {
    int64_t done, total;   /* bytes written and read back so far, of total (2x the ISO's size) */
    int stage;             /* 0 writing, 1 reading back */
    int cancel;            /* 1: stop at the next chunk */
    int64_t need, avail;   /* CHD_ISO_SPACE: the ISO's size, the folder's free bytes */
} ChdIsoJob;
int chd_to_iso(const char* chd, const char* iso, ChdIsoJob* j, char* err, int en);

/* the conversion remembered (recvx.ini chd_iso_from / chd_iso_to / chd_iso_noask; config.c): which CHD (its path, size
   and modification time), which ISO (its path and size); the title's question answered DON'T ASK AGAIN. active: this run
   plays that ISO for the CHD named (host.c: recvx.ini's iso key keeps the CHD); request: SETTINGS' "Convert Disc Image to
   ISO" was chosen, the title starts it (atomic) */
typedef struct { char chd[1024], iso[1024]; int64_t chd_size, chd_mtime, iso_size; int noask, active, request; } ChdIsoMap;
extern ChdIsoMap g_chd_iso;
int chd_iso_id(const char* path, int64_t* size, int64_t* mtime);   /* a file's size and modification time (0 unknown: a content://
                                                                      URI); 1 ok */
const char* chd_iso_mapped(const char* chd);                       /* the ISO converted from chd while both are as they were, or NULL */
int chd_iso_path(const char* chd, char* out, size_t n);            /* where its ISO goes: <data folder>/disc/<its name>.iso; 0: too long */
void chd_iso_sweep(void);                                          /* <data folder>/disc/'s stale *.iso.part (a conversion killed) deleted */
/* the title's conversion (glue/chd_menu.c, which cannot include SDL's headers) on a thread of its own: chd_iso_begin starts
   chd into chd_iso_path's ISO (its folder made; one of that name made from another CHD stays: "X (2).iso"), 1 started; chd_iso_end: CHD_ISO_RUNNING while it runs, then its CHD_ISO_*
   (why in err) once, an OK one remembered in g_chd_iso (the caller saves recvx.ini); chd_iso_stop cancels it and waits.
   g_chd_iso_job: its progress */
#define CHD_ISO_RUNNING (-100)
extern ChdIsoJob g_chd_iso_job;
int chd_iso_begin(const char* chd);
int chd_iso_end(char* err, int en);
void chd_iso_stop(void);

#ifdef __cplusplus
}
#endif
