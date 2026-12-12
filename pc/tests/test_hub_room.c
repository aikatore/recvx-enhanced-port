/* The hub room (pc/src/host/hub_room.c, docs/HUB.md 6.5), disc-free: the file the executable carries has no textures
   (no TIM2 / PLI chunk anywhere, the texture section is exactly the donor table), and completing it with donors
   (synthetic pictures here) gives a room file the loader takes: one texture list, every TIM2 the donor's bytes with
   the Gindex replaced, the end mark, and the all-literal PRS wrap expanding to the same bytes. */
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

static unsigned char pic[64][0xD0 + 64];
static const unsigned char* fetch(int room, int list, int index, uint32_t* size, void* user)
{
    int k = (*(int*)user)++;
    if (k >= 64 || room == 9999) return NULL;
    memset(pic[k], 0x40 + k, sizeof pic[k]);
    pic[k][0x90] = 3;                   /* PictFormat: own CLUT */
    pic[k][0x93] = (k & 1) ? 4 : 5;     /* 4 / 8 bit */
    pic[k][0] = (unsigned char)list; pic[k][1] = (unsigned char)index;
    *size = sizeof pic[k];
    return pic[k];
}

static int has(const unsigned char* b, size_t n, const char* s)
{
    size_t m = strlen(s), i;
    for (i = 0; i + m <= n; i++)
        if (!memcmp(b + i, s, m)) return 1;
    return 0;
}

int main(void)
{
    size_t n, out_n;
    const unsigned char* bin = hub_room_shipped(&n);
    uint32_t h4, at, p;
    int cnt, k, calls = 0;
    unsigned char *room, *packed, *back;
    char why[160];

    CHECK(bin && n > 0x80);
    if (!bin) return 1;
    cnt = hub_room_donors(bin, n, &h4);
    CHECK(cnt >= 1 && cnt <= 64);
    /* no game data: no picture or palette chunk anywhere, and nothing after the donor table but alignment */
    CHECK(!has(bin, n, "TIM2") && !has(bin, n, "PLI"));
    for (p = h4 + 12 + 8 * (uint32_t)cnt; p < n; p++) CHECK(bin[p] == 0);
    /* a broken or foreign file is refused */
    CHECK(hub_room_donors(bin, 0x40, &at) < 0);
    {
        unsigned char* bad = malloc(n);
        memcpy(bad, bin, n);
        bad[h4 + 4] = 'X';
        CHECK(hub_room_donors(bad, n, &at) < 0);
        free(bad);
    }

    room = hub_room_complete(bin, n, fetch, &calls, &out_n, why, sizeof why);
    CHECK(room && calls == cnt);
    if (room) {
        CHECK(!memcmp(room, bin, h4));
        CHECK(pc_rd32(room + h4) == 1 && pc_rd32(room + h4 + 4) == h4 + 16);
        for (k = 0, p = h4 + 16; k < cnt; k++) {
            uint32_t sz = pc_rd32(room + p + 4);
            CHECK(!memcmp(room + p, "TIM2", 4) && sz == sizeof pic[k]);
            CHECK(pc_rd32(room + p + 32 + 8) == pc_rd32(bin + h4 + 12 + 8 * k + 4));   /* the table's Gindex */
            CHECK(pc_rd32(room + p + 32 + 8) >= 0x00B00000u && pc_rd32(room + p + 32 + 8) < 0x00C00000u);
            CHECK(room[p + 32] == bin[h4 + 12 + 8 * k + 2] && room[p + 33] == bin[h4 + 12 + 8 * k + 3]);   /* its list, index */
            CHECK(room[p + 32 + 0x40] == 0x40 + k);   /* the picture itself, as it was */
            p += 32 + sz;
        }
        CHECK(pc_rd32(room + p) == 0xFFFFFFFFu && p + 32 == out_n);
        /* the loader's form: an all-literal PRS stream that expands to the same bytes */
        packed = malloc(PC_PRS_PACKED(out_n));
        back = malloc(out_n + 64);
        {
            uint32_t pn = pc_prs_pack_literals(room, (uint32_t)out_n, packed);
            CHECK(pc_prs_decode(packed, pn, back, (uint32_t)out_n + 64) == (int32_t)out_n && !memcmp(back, room, out_n));
        }
        free(packed); free(back); free(room);
    }
    /* a donor the disc does not have: no room, a reason */
    {
        unsigned char* bad = malloc(n);
        memcpy(bad, bin, n);
        bad[h4 + 12] = 0x0F; bad[h4 + 13] = 0x27;   /* room 9999 */
        calls = 0;
        CHECK(!hub_room_complete(bad, n, fetch, &calls, &out_n, why, sizeof why) && strstr(why, "not on this disc"));
        free(bad);
    }
    printf("%s: %d donors, %u bytes shipped\n", fails ? "FAILED" : "ok", cnt, (unsigned)n);
    return fails != 0;
}
