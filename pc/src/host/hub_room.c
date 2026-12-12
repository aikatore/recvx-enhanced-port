/* The co-op hub's room RM_1900 (hub_room.h, docs/HUB.md 6.5).
 *
 * The executable carries the room as build_hub.py made it: the expanded room file whose texture section (the last,
 * hed04) is a donor table instead of textures: u32 0 (no texture lists, so the file alone is a valid room without
 * textures), "HUBT", u32 n, then n x (u16 room, u8 list, u8 index, u32 Gindex): material k is the index-th TIM2 of
 * texture list `list` of the disc's RM_<room>.RDX. At hub entry the donors are read from the player's disc
 * (actor_room_file: the disc's room files, never the mods folder's), their native TIM2 payloads copied as they are
 * (all palettes, alpha) with only the Gindex replaced (0x00B00000 + k: a range no retail texture and no import uses, so
 * the texture manager shares nothing with another room's by accident), and written as the room model's one texture
 * list in the table's place. The loader expects a packed file (system.c: pc_prs_decode): the result is wrapped as an
 * all-literal PRS stream (12.5 % larger, no compressor) and served from memory by adx.c. No cache file, nothing
 * written. A donor the disc lacks (another revision) fails the build: the hub cannot open. */
#include "hub_room.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "pc_parse.h"

void host_log(const char* fmt, ...);
const unsigned char* actor_room_file(int rm, int* len, unsigned char** scratch, int* cap);   /* actor_glue.c */

#define HUB_TEX_MAX 64          /* docs/HUB.md 6.3 */
#define HUB_FILE_MAX (3u << 20) /* expanded, with textures (6.3) */

/* ---------------------------------------------------------------- the embedded file (build_hub.py at build time) */
#if defined(_WIN32) && defined(HUB_ROOM_BIN)
#include <windows.h>
const unsigned char* hub_room_shipped(size_t* n)   /* res/recvx.rc: HUB_ROOM RCDATA */
{
    HRSRC r = FindResourceA(NULL, "HUB_ROOM", MAKEINTRESOURCEA(10));   /* RT_RCDATA */
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    *n = g ? SizeofResource(NULL, r) : 0;
    return g ? (const unsigned char*)LockResource(g) : NULL;
}
#elif defined(HUB_ROOM_BIN)   /* (beside our texts' table, outside the game's address window: tr.c) */
__asm__(".pushsection .trtab,\"a\"\n.balign 16\nhub_room_bin:\n.incbin \"" HUB_ROOM_BIN "\"\nhub_room_bin_end:\n.popsection");
#ifdef __aarch64__   /* PC-relative: through the GOT, aarch64 ld gives both labels one entry (the section symbol's addend is lost) */
__attribute__((visibility("hidden")))
#endif
extern const unsigned char hub_room_bin[], hub_room_bin_end[];
const unsigned char* hub_room_shipped(size_t* n) { *n = (size_t)(hub_room_bin_end - hub_room_bin); return hub_room_bin; }
#else
const unsigned char* hub_room_shipped(size_t* n) { *n = 0; return NULL; }
#endif

/* ---------------------------------------------------------------- building (pure: pc/tests/test_hub_room.c) */
int hub_room_donors(const unsigned char* b, size_t n, uint32_t* tex_at)
{
    uint32_t h4, cnt;
    if (n < 0x80 || n > HUB_FILE_MAX || pc_rd32(b) != 0x41200000u) return -1;   /* (ver 10.0) */
    h4 = pc_rd32(b + 0x20);
    if (!pc_range_ok(h4, 12, n) || pc_rd32(b + h4) != 0 || memcmp(b + h4 + 4, "HUBT", 4)) return -1;
    cnt = pc_rd32(b + h4 + 8);
    if (cnt < 1 || cnt > HUB_TEX_MAX || !pc_range_ok(h4 + 12, 8 * (uint64_t)cnt, n)) return -1;
    *tex_at = h4;
    return (int)cnt;
}

unsigned char* hub_room_complete(const unsigned char* bin, size_t n, HubDonorFetch fetch, void* user, size_t* out_n,
                                 char* why, size_t whyn)
{
    uint32_t h4, sz, at;
    int cnt = hub_room_donors(bin, n, &h4), k;
    unsigned char* out;
    size_t cap;
    if (cnt < 0) { snprintf(why, whyn, "the hub room file is damaged"); return NULL; }
    cap = HUB_FILE_MAX;
    if (!(out = malloc(cap))) { snprintf(why, whyn, "out of memory"); return NULL; }
    memcpy(out, bin, h4);
    at = h4 + 16;   /* u32 1 (one list: the room model's), its offset (from the file's start, as the loader relocates), pad */
    memset(out + h4, 0, 16);
    out[h4] = 1;
    memcpy(out + h4 + 4, &at, 4);   /* (little-endian hosts only, as the game) */
    for (k = 0; k < cnt; k++) {
        const unsigned char* e = bin + h4 + 12 + 8 * k;
        const unsigned char* t = fetch(pc_rd16(e), e[2], e[3], &sz, user);
        if (!t || sz < 0xD0 || (t[0x93] != 4 && t[0x93] != 5) || (t[0x90] >= 5 && t[0x90] <= 8)) {
            snprintf(why, whyn, "texture %d of RM_%04u.RDX list %u is %s", e[3], pc_rd16(e), e[2], t ? "not an 8/4-bit picture with its own palette" : "not on this disc");
            free(out);
            return NULL;
        }
        if (!pc_range_ok(at, 32 + (uint64_t)sz + 32, cap)) { snprintf(why, whyn, "the textures do not fit 3 MB"); free(out); return NULL; }
        memset(out + at, 0, 32);
        memcpy(out + at, "TIM2", 4);
        memcpy(out + at + 4, &sz, 4);
        memcpy(out + at + 32, t, sz);
        memcpy(out + at + 32 + 8, e + 4, 4);   /* Gindex (TIM2 picture header + 8) */
        at += 32 + sz;
    }
    memset(out + at, 0, 32);
    memset(out + at, 0xFF, 4);   /* the list's end: code -1 */
    *out_n = at + 32;
    return out;
}

/* the index-th TIM2 payload of texture list `list` of an expanded room file */
static const unsigned char* room_tim2(const unsigned char* rf, uint32_t n, int list, int index, uint32_t* size)
{
    uint32_t h4 = pc_rd32(rf + 0x20), p, sz;
    int k = 0;
    if (n < 0x80 || !pc_range_ok(h4, 4, n) || (uint32_t)list >= pc_rd32(rf + h4) || !pc_range_ok(h4 + 4, 4 * ((uint64_t)list + 1), n)) return NULL;
    for (p = pc_rd32(rf + h4 + 4 + 4 * list); pc_range_ok(p, 32, n) && pc_rd32(rf + p) != 0xFFFFFFFFu; p += 32 + sz) {
        sz = pc_rd32(rf + p + 4);
        if (!pc_range_ok(p + 32, sz, n)) return NULL;
        if (!memcmp(rf + p, "TIM2", 4) && k++ == index) { *size = sz; return rf + p + 32; }
    }
    return NULL;
}

static const unsigned char* disc_fetch(int room, int list, int index, uint32_t* size, void* user)
{
    unsigned char* scratch;
    int len, cap;
    const unsigned char* rf = actor_room_file(room, &len, &scratch, &cap);
    (void)user;
    return rf && len > 0 ? room_tim2(rf, (uint32_t)len, list, index, size) : NULL;
}

/* ---------------------------------------------------------------- serving */
static unsigned char* packed;   /* RM_1900.RDX as the loader reads it (built once a run) */
static uint32_t packed_n;
static int active;
static char err[160];

int hub_room_set(int on)
{
    size_t bn, n;
    const unsigned char* bin;
    unsigned char* room;
    uint64_t t0 = SDL_GetTicksNS();
    active = 0;
    if (!on) return 0;
    if (!packed) {
        if (!(bin = hub_room_shipped(&bn))) { snprintf(err, sizeof err, "this build has no hub room"); return -1; }
        if (!(room = hub_room_complete(bin, bn, disc_fetch, NULL, &n, err, sizeof err))) {
            host_log("hub: the hub room could not be built from your disc: %s\n", err);
            return -1;
        }
        if ((packed = malloc(PC_PRS_PACKED(n)))) packed_n = pc_prs_pack_literals(room, (uint32_t)n, packed);
        free(room);
        if (!packed) { snprintf(err, sizeof err, "out of memory"); return -1; }
        host_log("hub: room RM_1900 built: %u KB with the disc's textures (%u KB shipped), %.1f ms\n", (unsigned)(n >> 10),
                 (unsigned)(bn >> 10), (double)(SDL_GetTicksNS() - t0) / 1e6);
    }
    active = 1;
    return 0;
}

int hub_room_active(void) { return active; }
const char* hub_room_error(void) { return err; }

const unsigned char* hub_room_file(const char* name, uint32_t* size)
{
    static int aid = -1;
    if (!name || (!active && !aid)) return NULL;
    while (*name == '\\' || *name == '/') name++;
    if (SDL_strcasecmp(name, "RM_1900.RDX")) return NULL;
    if (!active) {   /* test aid until the hub mode exists (docs/HUB.md M2): RECVX_HUB_ROOM=1 serves it when the game asks */
        if (aid < 0) aid = SDL_getenv("RECVX_HUB_ROOM") && SDL_getenv("RECVX_HUB_ROOM")[0] == '1';
        if (!aid || hub_room_set(1)) return NULL;
    }
    *size = packed_n;
    return packed;
}

int hub_room_sound_key(int key)
{
    if (active && key == HUB_ROOM_STAGE * 1000 + HUB_ROOM_NO * 10) {
        host_log("hub: room sound key %d uses %d\n", key, HUB_ROOM_SPQ);
        return HUB_ROOM_SPQ;
    }
    return key;
}
