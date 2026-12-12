/* A small CHD v5 ("cdlz") built in memory for the tests (test_import.c, fuzz_parsers.c), as import/gdrom.c (chd.c) reads it:
   hunks of 8 frames, one MODE1_RAW track (CHT2), the hunk map Huffman-coded with every symbol 4 bits long.
   type[i] (n of them): a map type (4: uncompressed, 5: a copy of hunk ref[i], 7: the type before it (not a 7) ref[i] + 3
   times in all, other: written as given); the k-th uncompressed hunk holds 8k + f at frame f's first user byte. Returns the size
   written into out (cap bytes), 0 if it does not fit. */
#include <stdint.h>
#include <string.h>

#define CHDB_HUNK (2448 * 8)
typedef struct { uint8_t* b; size_t cap, bit; } ChdBits;
static void chdb_put(ChdBits* w, uint64_t v, int n)
{
    for (int i = n - 1; i >= 0; i--, w->bit++)
        if (w->bit >> 3 < w->cap && (v >> i & 1)) w->b[w->bit >> 3] |= (uint8_t)(0x80 >> (w->bit & 7));
}
static void chdb_be(uint8_t* p, uint64_t v, int n) { for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * (n - 1 - i))); }

static size_t chd_build(uint8_t* out, size_t cap, const int* type, const uint32_t* ref, int n, int sb)
{
    uint8_t cm[1024] = { 0 };
    ChdBits w = { cm, sizeof cm, 0 };
    char txt[128];
    int nunc = 0, nmap = 0, tl;   /* (nmap: the hunks, with the repeats) */
    size_t mapoff = 124, meta, data, end;
    for (int s = 0; s < 16; s++) chdb_put(&w, 4, 4);                                     /* every symbol 4 bits: code = symbol */
    for (int i = 0; i < n; i++) {
        chdb_put(&w, (uint64_t)type[i], 4);
        if (type[i] == 7) { chdb_put(&w, ref[i], 4); nmap += 3 + (int)ref[i]; } else nmap++;
    }
    for (int i = 0; i < n; i++) {                                                         /* lengths and offsets (per hunk) */
        int t = type[i], k = t == 7 ? 3 + (int)ref[i] : 1;
        for (int j = 0; j < k; j++) {
            int tt = t == 7 ? type[i - 1] : t;   /* (7: the type before it) */
            if (tt == 4) { chdb_put(&w, 0, 16); nunc++; }
            else if (tt == 5) chdb_put(&w, t == 7 ? ref[i - 1] : ref[i], sb);
            else if (tt < 4) chdb_put(&w, 0, 16);
        }
    }
    tl = snprintf(txt, sizeof txt, "TRACK:1 TYPE:MODE1_RAW SUBTYPE:NONE FRAMES:%d PREGAP:0 PGTYPE:MODE1 PGSUB:RW POSTGAP:0", 8 * nmap);
    meta = mapoff + 16 + (w.bit + 7) / 8;
    data = meta + 16 + (size_t)tl;
    end = data + (size_t)nunc * CHDB_HUNK;
    if (end > cap) return 0;
    memset(out, 0, end);
    memcpy(out, "MComprHD", 8); chdb_be(out + 8, 124, 4); chdb_be(out + 12, 5, 4); memcpy(out + 16, "cdlz", 4);
    chdb_be(out + 32, (uint64_t)nmap * CHDB_HUNK, 8); chdb_be(out + 40, mapoff, 8); chdb_be(out + 48, meta, 8);
    chdb_be(out + 56, CHDB_HUNK, 4); chdb_be(out + 60, 2448, 4);
    chdb_be(out + mapoff, (w.bit + 7) / 8, 4); chdb_be(out + mapoff + 4, data, 6); out[mapoff + 13] = (uint8_t)sb;
    memcpy(out + mapoff + 16, cm, (w.bit + 7) / 8);
    memcpy(out + meta, "CHT2", 4); chdb_be(out + meta + 5, (uint64_t)tl, 3); memcpy(out + meta + 16, txt, (size_t)tl);
    for (int u = 0; u < nunc; u++)
        for (int f = 0; f < 8; f++) chdb_be(out + data + (size_t)u * CHDB_HUNK + (size_t)f * 2448 + 16, (uint64_t)(u * 8 + f), 4);
    return end;
}
