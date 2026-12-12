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
int pc_disc_is_chd(FILE* f);                                       /* 1: a CHD (its reads decode) */

#ifdef __cplusplus
}
#endif
