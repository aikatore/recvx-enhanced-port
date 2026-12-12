/* The co-op hub's room (hub_room.h, docs/HUB.md 6).
 *
 * At hub entry the disc's RM_5820 is read and expanded (actor_room_file: the disc's room files, never the mods
 * folder's or a BioRand pack's), copied, changed in place by hub_room_patch (record and script bytes only: no
 * section moves, so every offset of the file stays valid) and wrapped as an all-literal PRS stream, the form the
 * loader expects (system.c: pc_prs_decode; 12.5 % larger, no compressor). adx.c then gives the game that copy from
 * memory for RM_1900.RDX while the hub is on. Nothing is written anywhere, the repository carries no byte of it. */
#include "hub_room.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "pc_parse.h"
#include "../net/coop_proto.h"   /* coop_insn_len_raw: the room script instructions' lengths */

void host_log(const char* fmt, ...);
const unsigned char* actor_room_file(int rm, int* len, unsigned char** scratch, int* cap);   /* actor_glue.c */

/* ---------------------------------------------------------------- the hub version (pure) */
#define ROM_PTR(k) (4 * (k))            /* ROM_WORK: 16 section offsets, then (at 0x80) the counts */
#define ROM_CNT(k) (0x80 + 4 * (k))
enum { P_ETC = 7, C_ENE = 2, C_ITM = 4, C_ETC = 7 };
#define ATR_SIZE 0x24                   /* ATR_WORK: flg u8 at 0, type u8 at 1 */

int hub_room_patch(unsigned char* f, uint32_t n, unsigned char* effs, char* why, size_t whyn)
{
    uint32_t h0, h3, h4, etcp, etc_n, ene_n, itm_n, s0, s1, end, first, i, k, need, neff;
    unsigned char* p;
    if (n < 0x80 || pc_rd32(f) != 0x41200000u) { snprintf(why, whyn, "not a room file"); return -1; }   /* (ver 10.0) */
    h0 = pc_rd32(f + 0x10); h3 = pc_rd32(f + 0x1C); h4 = pc_rd32(f + 0x20);
    if (!pc_range_ok(h0, 0xC0, n) || !pc_range_ok(h3, 8, n) || h4 > n || h3 >= h4) { snprintf(why, whyn, "damaged header"); return -1; }
    etcp = pc_rd32(f + h0 + ROM_PTR(P_ETC)); etc_n = pc_rd32(f + h0 + ROM_CNT(C_ETC));
    ene_n = pc_rd32(f + h0 + ROM_CNT(C_ENE)); itm_n = pc_rd32(f + h0 + ROM_CNT(C_ITM));
    if (etc_n > 256 || ene_n > 128 || itm_n > 32 || !pc_range_ok(etcp, (uint64_t)etc_n * ATR_SIZE, n)) { snprintf(why, whyn, "damaged records"); return -1; }
    /* the script table at hed03: offsets from hed03, the first code offset ends it (word 0 scd0, word 1 scd1) */
    first = pc_rd32(f + h3);
    if (first < 8 || first % 4 || !pc_range_ok(h3, first, h4)) { snprintf(why, whyn, "damaged script table"); return -1; }
    s0 = h3 + first;
    s1 = h3 + pc_rd32(f + h3 + 4);
    for (end = h4, i = 0; i < first / 4; i++) {   /* scd0's room: up to the next script (or the section's end) */
        uint32_t o = h3 + pc_rd32(f + h3 + 4 * i);
        if (o > s0 && o < end) end = o;
    }
    {   /* every effect a script of the room switches (EffDispSet, op 0x43: effect, 0 hide / 1 show) belongs to its story
           (RM_5820: the blood and debris of the fight, shown and hidden by its events): hidden in the hub (effs[k] = 1; the
           glue hides them at the room's set-up, extras_glue.c). The effects no script touches (the room's lasting look)
           stay as the records have them. A linear sweep of each script (all 205
           retail rooms' scripts sweep cleanly, docs/modding/ROOM_FORMAT.md); an unknown op ends that script's sweep. */
        uint32_t q, e, lim;
        int len;
        memset(effs, 0, 256);
        for (i = 0; i < first / 4; i++) {
            q = h3 + pc_rd32(f + h3 + 4 * i);
            for (lim = h4, k = 0; k < first / 4; k++) {   /* up to the next script */
                e = h3 + pc_rd32(f + h3 + 4 * k);
                if (e > q && e < lim) lim = e;
            }
            for (; q + 4 <= lim && (len = coop_insn_len_raw(f + q)) > 0 && q + (uint32_t)len <= lim; q += (uint32_t)len)
                if (f[q] == 0x43) effs[f[q + 1]] = 1;
        }
        for (neff = 0, k = 0; k < 256; k++) neff += effs[k];
    }
    need = 4 + 4 * (ene_n + itm_n) + 2;
    if (end - s0 < need || !pc_range_ok(s1, 2, h4)) { snprintf(why, whyn, "its scripts are too short"); return -1; }
    /* scd0: BgmOn2 3 (op 149: track, two operands 0, as RM_1080), every enemy and item hidden
       (InitModelSet, op 36: class 1 enemy / 3 item, record, 0 hide), End (op 0). Nothing else of the room's entry runs:
       no events (EvtOn), no cutscene (CineSet), no story flags; the room's lights and fog stay as its records have them. */
    p = f + s0;
    *p++ = 0x95; *p++ = 3; *p++ = 0; *p++ = 0;
    for (k = 0; k < ene_n; k++) { *p++ = 0x24; *p++ = 1; *p++ = (unsigned char)k; *p++ = 0; }
    for (k = 0; k < itm_n; k++) { *p++ = 0x24; *p++ = 3; *p++ = (unsigned char)k; *p++ = 0; }
    *p++ = 0; *p = 0;
    f[s1] = f[s1 + 1] = 0;   /* scd1: End (no per-frame story logic) */
    /* triggers: the stairs and steps stay, the rest (doors, examine texts and events, pickups) off */
    for (i = 0; i < etc_n; i++) {
        unsigned char* t = f + etcp + i * ATR_SIZE;
        if (t[1] != 1 && t[1] != 2) t[0] &= (unsigned char)~0x1;
    }
    return (int)neff;
}

/* ---------------------------------------------------------------- serving */
static unsigned char* packed;   /* RM_1900.RDX as the loader reads it (made once a run) */
static unsigned char eff_hide[256];   /* its effects a script switches: hidden (hub_room_effect_hidden) */
static uint32_t packed_n;
static int active;
static char err[160];

int hub_room_set(int on)
{
    unsigned char *scratch, *room;
    const unsigned char* rf;
    int len, cap, neff;
    uint64_t t0 = SDL_GetTicksNS();
    active = 0;
    if (!on) return 0;
    if (!packed) {
        if (!(rf = actor_room_file(HUB_ROOM_SOURCE, &len, &scratch, &cap)) || len <= 0) {
            snprintf(err, sizeof err, "RM_%04d.RDX cannot be read from the disc", HUB_ROOM_SOURCE);
            host_log("hub: %s\n", err);
            return -1;
        }
        if (!(room = malloc((size_t)len))) { snprintf(err, sizeof err, "out of memory"); return -1; }
        memcpy(room, rf, (size_t)len);
        if ((neff = hub_room_patch(room, (uint32_t)len, eff_hide, err, sizeof err)) < 0) {
            host_log("hub: RM_%04d.RDX of this disc: %s\n", HUB_ROOM_SOURCE, err);
            free(room);
            return -1;
        }
        if ((packed = malloc(PC_PRS_PACKED((uint32_t)len)))) packed_n = pc_prs_pack_literals(room, (uint32_t)len, packed);
        free(room);
        if (!packed) { snprintf(err, sizeof err, "out of memory"); return -1; }
        host_log("hub: room RM_%04d made from RM_%04d (%d KB, %d story effects hidden), %.1f ms\n", HUB_ROOM_FILE, HUB_ROOM_SOURCE,
                 len >> 10, neff, (double)(SDL_GetTicksNS() - t0) / 1e6);
    }
    active = 1;
    return 0;
}

int hub_room_active(void) { return active; }
int hub_room_effect_hidden(int k) { return active && k >= 0 && k < 256 && eff_hide[k]; }
const char* hub_room_error(void) { return err; }
int hub_room_here(int stg, int rom) { return active && stg == HUB_ROOM_STAGE && rom == HUB_ROOM_NO; }

const unsigned char* hub_room_file(const char* name, uint32_t* size)
{
    static int aid = -1;
    char want[16];
    if (!name || (!active && !aid)) return NULL;
    while (*name == '\\' || *name == '/') name++;
    snprintf(want, sizeof want, "RM_%04d.RDX", HUB_ROOM_FILE);
    if (SDL_strcasecmp(name, want)) return NULL;
    if (!active) {   /* test aid until the hub mode exists (docs/HUB.md M2): RECVX_HUB_ROOM=1 serves it when the game asks */
        if (aid < 0) aid = SDL_getenv("RECVX_HUB_ROOM") && SDL_getenv("RECVX_HUB_ROOM")[0] == '1';
        if (!aid || hub_room_set(1)) return NULL;
    }
    *size = packed_n;
    return packed;
}

int hub_room_sound_key(int key)
{
    if (active && key == HUB_ROOM_FILE) {
        host_log("hub: room sound key %d uses %d\n", key, HUB_ROOM_SPQ);
        return HUB_ROOM_SPQ;
    }
    return key;
}
