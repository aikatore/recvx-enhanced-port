/* BioRand's spoiler log reader (src/host/spoiler.c: a text file of a pack or a shared run) under AddressSanitizer +
   UBSan (ctest -L fuzz): a log that names its rooms in every segment (more nodes than the door map has: the review's),
   then random mutations of made-up logs, each parsed, laid out (spoiler_layout) and routed (spoiler_route).
   usage: fuzz_spoiler <iterations>   (FUZZ_SEED=n: other mutations) */
#include "../src/host/spoiler.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }

static const char seed0[] =
    "BioRand 3.3.2 (x)\n    Seed: R840-TEST\n    Player: 0 Claire\n    Scenario: A\n"
    "    Creating segment from 1000 to 6000:\n"
    "        Connected 1000:0 to A1A0:0\n"
    "        Connected 40C0:1 [EmblemCard] to 5020:2 (locked #129)\n"
    "        Connected 7050:2 [GasMask, MiningRoomKey, PlantPot] to 40D0:0 (locked #133)\n"
    "        Connected 40D0:1 (unblock) [EmblemCard] to 6000:5 (locked #135)\n"
    "    Creating segment from 6000 to 8080:\n"
    "        Connected 6000:255 to 7000:255 (always)\n"
    "        Connected 7000:3 to 8080:0\n"
    "    4011:1 -> null\n        Connected 4011:1 to 4011:1\n"
    "        Placing key item (EmblemCard x1) in A160:6\n        ------------ checkpoint ------------\n"
    "        Replaced 8170:7 [BlueHerb x1] with 8170:7 [M1P x1]\n        Swapped 1040:7 [InkRibbon x3] with 3020:4 [GreenHerb x1]\n"
    "        A160:6 [EmblemCard x1] placed at A161:6\n"
    "Randomizing Inventory 0:\n    Adding CombatKnife x1\nRandomizing enemies:\n1010 shall have Zombie\n"
    "Randomizing room 1020 with enemy: Zombie\n";

/* `segs` segments, each with `lines` doors over the same `rooms` rooms */
static size_t dense(char* t, size_t cap, int segs, int lines, int rooms)
{
    size_t k = (size_t)snprintf(t, cap, "BioRand 3.3.2 (x)\n");
    for (int s = 0; s < segs && k + 128 < cap; s++) {
        k += (size_t)snprintf(t + k, cap - k, "    Creating segment from %04X to %04X:\n", 0x1000 + 16 * s, 0x1000 + 16 * (s + 1));
        for (int i = 0; i < lines && k + 64 < cap; i++)
            k += (size_t)snprintf(t + k, cap - k, "        Connected %04X:%d to %04X:%d\n", 0x1000 + 16 * (2 * i % rooms), i % 200, 0x1000 + 16 * ((2 * i + 1) % rooms), s);
    }
    return k;
}

static void run(const char* text, size_t n)
{
    static Spoiler sp;
    static SpLayout l;
    short path[64];
    char* x = malloc(n ? n : 1);   /* (an exact-size copy, not 0-terminated: a read past the end is seen) */
    memcpy(x, text, n);
    if (!spoiler_parse(x, n, &sp)) {
        spoiler_layout(&sp, &l);
        if (l.n < 0 || l.n > SP_NODES) abort();
        for (int k = 0; k < 4 && sp.nroom; k++) spoiler_route(&sp, sp.room[rnd() % (unsigned)sp.nroom].code, sp.room[rnd() % (unsigned)sp.nroom].code, path, 64);
        spoiler_room(&sp, (unsigned short)rnd());
    }
    free(x);
}

int main(int argc, char** argv)
{
    static char seed[3][1 << 16], b[(1 << 16) + 256];
    static Spoiler sp;
    static SpLayout l;
    size_t sn[3];
    long iters = argc > 1 ? atol(argv[1]) : 1000;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (getenv("FUZZ_SEED")) rs ^= strtoull(getenv("FUZZ_SEED"), NULL, 0) * 0x2545F4914F6CDD1Dull;
    memcpy(seed[0], seed0, sn[0] = sizeof(seed0) - 1);
    sn[1] = dense(seed[1], sizeof seed[1], 8, 32, 64);     /* 64 rooms in each of 8 segments: 512 nodes asked for */
    sn[2] = dense(seed[2], sizeof seed[2], 8, 100, 300);   /* more doors and rooms than the tables hold */
    CHECK(!spoiler_parse(seed[1], sn[1], &sp) && sp.nseg == 8 && sp.nroom == 64);
    spoiler_layout(&sp, &l);
    CHECK(l.n == SP_NODES);   /* the nodes there is room for; the doors of the others join nothing */
    for (int d = 0; d < sp.ndoor; d++) CHECK(l.dn[d][0] < SP_NODES && l.dn[d][1] < SP_NODES);
    CHECK(!spoiler_parse(seed[2], sn[2], &sp) && sp.truncated && sp.ndoor == SP_DOORS);
    for (int s = 0; s < 3; s++) run(seed[s], sn[s]);
    for (long it = 0; it < iters; it++) {
        int s = (int)(rnd() % 3);
        size_t n = sn[s];
        memcpy(b, seed[s], n);
        for (int k = 1 + (int)(rnd() % 6); k > 0 && n; k--) {
            size_t at = rnd() % n, len;
            switch (rnd() % 6) {
            case 0: b[at] = (char)rnd(); break;
            case 1: b[at] = "0123456789ABCDEF:[], x\n-"[rnd() % 24]; break;
            case 2: n = at + 1; break;   /* cut short */
            case 3: len = 1 + rnd() % 40; if (at + len <= n) { memmove(b + at, b + at + len, n - at - len); n -= len; } break;   /* a piece out */
            case 4: len = 1 + rnd() % 80; if (n + len < sizeof b) { size_t src = rnd() % n; if (src + len > n) len = n - src; memmove(b + at + len, b + at, n - at); memmove(b + at, b + (src >= at ? src + len : src), len); n += len; } break;   /* a piece again */
            default: memset(b + at, "9F \n"[rnd() % 4], 1 + rnd() % 8 < n - at ? 1 + rnd() % 8 : n - at); break;
            }
        }
        run(b, n);
    }
    printf("spoiler fuzz: %ld iterations, no sanitizer report\n", iters);
    return 0;
}
