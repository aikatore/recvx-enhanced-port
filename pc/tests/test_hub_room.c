/* The hub room (pc/src/host/hub_room.c, docs/HUB.md 6), disc-free: the hub version of a synthetic room file in the
   retail layout. scd0 becomes BgmOn2 3 + InitModelSet hiding each enemy and item + End (the effects a script switches
   listed), scd1 End, the other scripts
   and every byte outside the scripts and the trigger flags stay; stairs and steps stay on, the other triggers go
   off; files it cannot change are refused; the all-literal PRS wrap expands to the same bytes. */
#include "../src/host/hub_room.h"
#include "../include/pc_parse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...) { (void)fmt; }
const unsigned char* actor_room_file(int rm, int* len, unsigned char** scratch, int* cap)
{
    (void)rm; (void)len; (void)scratch; (void)cap;
    return NULL;
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void put32(unsigned char* p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }

enum { N = 0x1000, H0 = 0x80, ETCP = 0x200, H3 = 0x400, H4 = 0x800 };
static const unsigned char types[] = { 1, 4, 3, 1, 0, 2, 3 };   /* stairs, pickup, examine, stairs, door, step, examine */

/* a room: 3 enemies, 1 item, 7 triggers; scripts scd0 (60 bytes: an unconditional and a conditional EffDispSet, End, then
   0x11), scd1 (16 of 0x22), event 0 (8 of 0x33) */
static void room(unsigned char* f, int scd0_len)
{
    int i;
    memset(f, 0x5A, N);
    put32(f, 0x41200000u);
    put32(f + 0x10, H0); put32(f + 0x1C, H3); put32(f + 0x20, H4);
    memset(f + H0, 0, 0xC0);
    put32(f + H0 + 4 * 7, ETCP);
    put32(f + H0 + 0x80 + 4 * 2, 3); put32(f + H0 + 0x80 + 4 * 4, 1); put32(f + H0 + 0x80 + 4 * 7, sizeof types);
    for (i = 0; i < (int)sizeof types; i++) { f[ETCP + 0x24 * i] = 1; f[ETCP + 0x24 * i + 1] = types[i]; }
    put32(f + H3, 12); put32(f + H3 + 4, 12 + scd0_len); put32(f + H3 + 8, 12 + scd0_len + 16);
    memset(f + H3 + 12, 0x11, scd0_len);
    if (scd0_len >= 16) {   /* EffDispSet 5 hide; IfelCk { EffDispSet 6 hide } Endif; End */
        static const unsigned char s0[] = { 0x43, 5, 0, 0, 0x01, 6, 0x43, 6, 0, 0, 0x03, 0, 0, 0 };
        memcpy(f + H3 + 12, s0, sizeof s0);
    }
    memset(f + H3 + 12 + scd0_len, 0x22, 16);
    memset(f + H3 + 12 + scd0_len + 16, 0x33, 8);
}

int main(void)
{
    static unsigned char f[N], g[N], back[N + 64], packed[PC_PRS_PACKED(N)];
    static const unsigned char want[] = { 0x95, 3, 0, 0, 0x24, 1, 0, 0, 0x24, 1, 1, 0, 0x24, 1, 2, 0, 0x24, 3, 0, 0, 0, 0 };
    char why[160];
    unsigned char effs[256];
    uint32_t i, pn;
    room(f, 60);
    memcpy(g, f, N);
    CHECK(hub_room_patch(f, N, effs, why, sizeof why) == 2);
    CHECK(!memcmp(f + H3 + 12, want, sizeof want));                       /* scd0 */
    for (i = 0; i < 256; i++) CHECK(effs[i] == (i == 5 || i == 6));       /* the effects its scripts switch */
    CHECK(f[H3 + 12 + 60] == 0 && f[H3 + 13 + 60] == 0);                  /* scd1: End */
    for (i = 0; i < sizeof types; i++)                                    /* triggers */
        CHECK(f[ETCP + 0x24 * i] == (types[i] == 1 || types[i] == 2 ? 1 : 0));
    for (i = 0; i < N; i++) {                                            /* nothing else changed */
        int in_scd0 = i >= H3 + 12 && i < H3 + 12 + sizeof want, in_scd1 = i == H3 + 72 || i == H3 + 73;
        int trig_flg = i >= ETCP && i < ETCP + 0x24 * sizeof types && (i - ETCP) % 0x24 == 0;
        if (!in_scd0 && !in_scd1 && !trig_flg && f[i] != g[i]) { CHECK(f[i] == g[i]); break; }
    }
    CHECK(f[H3 + 12 + sizeof want] == 0x11);   /* the rest of the old scd0 lies there unread */
    /* (the scd0 of the fixture with only 16 bytes: no room for the 22-byte hub entry) */
    /* refused: an entry script too short for the new one, a foreign file, a damaged header */
    room(f, 16);
    CHECK(hub_room_patch(f, N, effs, why, sizeof why) < 0 && strstr(why, "too short"));
    room(f, 60); f[3] = 0;
    CHECK(hub_room_patch(f, N, effs, why, sizeof why) < 0);
    room(f, 60); put32(f + 0x1C, N + 4);
    CHECK(hub_room_patch(f, N, effs, why, sizeof why) < 0);
    room(f, 60); put32(f + H0 + 0x80 + 4 * 7, 300);
    CHECK(hub_room_patch(f, N, effs, why, sizeof why) < 0);
    /* the loader's form: an all-literal PRS stream that expands to the same bytes */
    room(f, 60);
    CHECK(hub_room_patch(f, N, effs, why, sizeof why) == 2);
    pn = pc_prs_pack_literals(f, N, packed);
    CHECK(pc_prs_decode(packed, pn, back, sizeof back) == N && !memcmp(back, f, N));
    /* nothing served while the hub is off */
    {
        uint32_t sz;
        CHECK(!hub_room_active() && !hub_room_file("RM_1900.RDX", &sz) && hub_room_sound_key(1900) == 1900);
    }
    printf("%s\n", fails ? "FAILED" : "ok");
    return fails != 0;
}
