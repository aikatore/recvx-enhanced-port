/* ctest "spoiler": BioRand's spoiler log parser (src/host/spoiler.c) on a small made-up log - segments and their
   rooms and keys, key items with their originals (rdt.json's) and parts, replaced, swapped and linked spots, the start
   inventory, an enemy line - and on odd input (empty, not a log, cut lines); the doors of the Connected lines (each way,
   one-way, locked from one side, keys) and the shortest way through them (spoiler_route); the door map's layout
   (spoiler_layout) of a made-up 150-room door graph: a node for every room with a door (a segment's end room also in
   the next segment, as its start), each door joining two nodes of its segment, none overlapping, inside its group, the
   groups apart, each segment's start room in its first column, the same layout every time. With a file argument: that
   log's summary and its layout checked. */
#include "../src/host/spoiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); bad++; } } while (0)

static const char logtext[] =
    "BioRand 3.3.2 (7955765)\r\n"
    "    Seed: R840-Z3VU-TEST\r\n"
    "    Player: 0 Claire\r\n"
    "    Scenario: A\r\n"
    "Creating Random Room Graph:\n"
    "    Creating segment from 1000 to 6000:\n"
    "        Connected 1000:0 to A1A0:0\n"
    "        Connected 40C0:1 [EmblemCard] to 5020:2 (locked #129)\n"
    "        Connected 7050:2 [GasMask, MiningRoomKey, PlantPot] to 40D0:0 (locked #133)\n"
    "        Connected 40D0:1 (unblock) [EmblemCard] to 6000:5 (locked #135)\n"
    "    Creating segment from 6000 to 8080:\n"
    "        Connected 6000:255 to 7000:255 (always)\n"
    "        Connected 7000:3 to 8080:0\n"
    "    4011:1 -> null\n"
    "        Connected 4011:1 to 4011:1\n"
    "Randomizing Items:\n"
    "    Placing key items:\n"
    "        Placing key item (EmblemCard x1) in A160:6\n"
    "        ------------ checkpoint ------------\n"
    "        Placing key item (EaglePlate x1) in 2080:7\n"
    "    Randomizing non-key items:\n"
    "        Replaced 8170:7 [BlueHerb x1] with 8170:7 [M1P x1]\n"
    "        Replaced 3070:254 [AirForceProof x1] with 3070:254 [SubMachineGun x224]\n"
    "        Swapped 1040:7 [InkRibbon x3] with 3020:4 [GreenHerb x1]\n"
    "        Replaced 1000:9 [SomeNewItem x2] with 1000:9 [AnotherNewItem x5]\n"
    "        Replaced 1000:x [broken\n"
    "    Setting up linked items:\n"
    "        A160:6 [EmblemCard x1] placed at A161:6\n"
    "Randomizing Inventory 0:\n"
    "    Adding CombatKnife x1\n"
    "    Adding HandgunGlock17 x18 as special item\n"
    "Randomizing enemies:\n"
    "1010 shall have Zombie\n"
    "Replacing enemies:\n";

/* the door map: a way back locked from its side is taken only when there is no other */
static const char maptext[] =
    "BioRand 3.3.2 (7955765)\n"
    "    Creating segment from 1000 to 1030:\n"
    "        Connected 1000:0 to 1010:0\n"
    "        Connected 1010:1 to 1020:0\n"
    "        Connected 1000:1 [EmblemCard] to 1020:1 (locked #130)\n"
    "        Connected 1020:2 to 1030:255 (always)\n"
    "    1030:0 -> null\n"
    "        Connected 1030:0 to 1030:0\n";

static const SpDoor* door(const Spoiler* sp, int from, int id)
{
    for (int i = 0; i < sp->ndoor; i++)
        if (sp->door[i].from == from && sp->door[i].door == id) return &sp->door[i];
    return NULL;
}

static const SpItem* at(const Spoiler* sp, int room, int spot)
{
    for (int i = 0; i < sp->nitem; i++)
        if (sp->item[i].room == room && sp->item[i].spot == spot) return &sp->item[i];
    return NULL;
}

/* the layout's rules (ctest and a real log's dump): 0 when all hold */
static int layout_bad(const Spoiler* sp)
{
    static SpLayout l, l2;
    int n = 0, g;
    spoiler_layout(sp, &l);
    spoiler_layout(sp, &l2);
#define LCHECK(c) do { if (!(c)) { if (n++ < 5) printf("layout FAIL line %d: %s\n", __LINE__, #c); } } while (0)
    LCHECK(!memcmp(&l, &l2, sizeof(l)));   /* deterministic */
    for (int i = 0; i < sp->nroom; i++) {   /* a room with a door: a node; two only for a segment's end room, the next one's start */
        int doors = 0, nodes = 0, gs[2] = { -1, -1 };
        for (int d = 0; d < sp->ndoor; d++) doors += sp->door[d].from == sp->room[i].code || sp->door[d].to == sp->room[i].code;
        for (int j = 0; j < l.n; j++) if (l.room[j] == i && nodes++ < 2) gs[nodes - 1] = l.grp[j];
        LCHECK((nodes > 0) == (doors > 0) && nodes <= 2);
        if (nodes == 2 && !strncmp(sp->version, "native ", 7)) LCHECK(gs[1] == gs[0] + 1);   /* (native: a segment's end is a piece of several rooms) */
        else if (nodes == 2) LCHECK(gs[1] == gs[0] + 1 && sp->seg[gs[0]].to == sp->room[i].code && sp->seg[gs[1]].from == sp->room[i].code);
    }
    for (int d = 0; d < sp->ndoor; d++) {   /* a door joins two nodes of its segment (none: a door back into its room) */
        const SpDoor* e = &sp->door[d];
        if (e->flags & SPD_SELF) { LCHECK(l.dn[d][0] < 0 && l.dn[d][1] < 0); continue; }
        LCHECK(l.dn[d][0] >= 0 && l.dn[d][1] >= 0 && l.grp[l.dn[d][0]] == e->seg && l.grp[l.dn[d][1]] == e->seg);
        LCHECK(sp->room[l.room[l.dn[d][0]]].code == e->from && sp->room[l.room[l.dn[d][1]]].code == e->to);
    }
    for (int i = 0; i < l.n; i++) {
        int x = l.x[i], y = l.y[i];
        const int* b = l.box[l.grp[i]];
        LCHECK(x >= b[0] && y >= b[1] && x + SP_NODE_W <= b[2] && y + SP_NODE_H <= b[3]);
        LCHECK(x >= 0 && y >= 0 && x + SP_NODE_W <= l.w && y + SP_NODE_H <= l.h);
        for (int j = 0; j < i; j++)   /* apart by at least half a gap */
            LCHECK(abs(l.x[j] - x) >= SP_NODE_W + SP_GAP_X / 2 || abs(l.y[j] - y) >= SP_NODE_H + SP_GAP_Y / 2);
    }
    for (g = 0; g < sp->nseg; g++) {   /* the start room in the first column; the groups apart */
        for (int i = 0; i < l.n; i++)
            if (l.grp[i] == g && sp->room[l.room[i]].code == sp->seg[g].from) LCHECK(l.x[i] == l.box[g][0]);
        for (int h = 0; h < g; h++)
            if (l.box[h][0] <= l.box[h][2] && l.box[g][0] <= l.box[g][2])
                LCHECK(l.box[h][2] + SP_GROUP_GAP <= l.box[g][0] || l.box[g][2] + SP_GROUP_GAP <= l.box[h][0] ||
                       l.box[h][3] + SP_GROUP_GAP <= l.box[g][1] || l.box[g][3] + SP_GROUP_GAP <= l.box[h][1]);
    }
#undef LCHECK
    return n;
}

/* a made-up door graph: 6 segments of 25 rooms (a chain, branches and loops from a fixed pseudo-random sequence, one-way
   passages, keys, dead ends), each segment's last room the next one's start */
static size_t graph_log(char* t, size_t cap)
{
    unsigned r = 12345;
    size_t k = (size_t)snprintf(t, cap, "BioRand 3.3.2 (x)\n");
#define ROOM(s, i) (0x1000 + ((s) * 25 + (i)) * 16)
    for (int s = 0; s < 6; s++) {
        k += (size_t)snprintf(t + k, cap - k, "    Creating segment from %04X to %04X:\n", ROOM(s, 0), ROOM(s + 1, 0));
        for (int i = 1; i <= 25; i++) {
            int from = (r = r * 1103515245u + 12345u) >> 16, a = i < 25 ? i - 1 - (int)(from % (i < 4 ? i : 4)) : 24;
            k += (size_t)snprintf(t + k, cap - k, "        Connected %04X:%d%s to %04X:0%s\n", ROOM(s, a), i % 7, i % 5 == 0 ? " [EmblemCard]" : "",
                                  i < 25 ? ROOM(s, i) : ROOM(s + 1, 0), i % 11 == 0 ? " (always)" : "");
            if (i % 6 == 0) k += (size_t)snprintf(t + k, cap - k, "        Connected %04X:9 to %04X:8\n", ROOM(s, i), ROOM(s, i / 2));
        }
        k += (size_t)snprintf(t + k, cap - k, "    %04X:3 -> null\n        Connected %04X:3 to %04X:3\n", ROOM(s, 7), ROOM(s, 7), ROOM(s, 7));
    }
#undef ROOM
    return k;
}

static int dump(const char* path)
{
    static Spoiler sp;
    FILE* f = fopen(path, "rb");
    static char buf[1 << 20];
    size_t n;
    if (!f) { printf("%s: not found\n", path); return 1; }
    n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    if (spoiler_parse(buf, n, &sp)) { printf("%s: not a BioRand log\n", path); return 1; }
    printf("%s | %s | %s %s: %d spots, %d rooms, %d segments, %d parts, %d start items%s\n", sp.version, sp.seed, sp.player,
           sp.scenario, sp.nitem, sp.nroom, sp.nseg, sp.parts, sp.ninv, sp.truncated ? " (truncated)" : "");
    printf("%d doors; from 1000:", sp.ndoor);
    for (int s = 0; s < sp.nseg; s++) {   /* the way to each segment's end */
        short path[64];
        int n = spoiler_route(&sp, 0x1000, sp.seg[s].to, path, 64);
        printf(" to %04X %d doors%s", sp.seg[s].to, n, s + 1 < sp.nseg ? "," : "\n");
    }
    for (int s = 0; s < sp.nseg; s++) {
        int rooms = 0;
        for (int r = 0; r < sp.nroom; r++) rooms += sp.room[r].seg == s;
        printf("segment %d: %04X -> %04X, %d rooms, %d keys:", s + 1, sp.seg[s].from, sp.seg[s].to, rooms, sp.seg[s].nneed);
        for (int k = 0; k < sp.seg[s].nneed; k++) printf(" %s", spoiler_item_name(sp.seg[s].need[k]));
        printf("\n");
    }
    {
        static SpLayout l;
        int bad_l = layout_bad(&sp);
        spoiler_layout(&sp, &l);
        printf("layout: %d x %d, %s\n", l.w, l.h, bad_l ? "FAILED" : "ok");
        if (bad_l) return 1;
    }
    for (int i = 0; i < sp.nitem; i++) {
        const SpItem* it = &sp.item[i];
        const SpRoom* r = spoiler_room(&sp, it->room);
        printf("%04X:%-3d seg %2d %s%d  %s(%d) x%d -> %s(%d) x%d\n", it->room, it->spot, r ? r->seg + 1 : 0, it->key ? "K" : " ", it->part + 1,
               it->old_name, it->old_id, it->old_n, it->new_name, it->new_id, it->new_n);
    }
    return 0;
}

int main(int argc, char** argv)
{
    static Spoiler sp;
    const SpItem* it;
    const SpRoom* r;
    if (argc > 1) return dump(argv[1]);

    CHECK(spoiler_parse("", 0, &sp) == -1);
    CHECK(spoiler_parse("hello\nworld\n", 12, &sp) == -1);
    CHECK(spoiler_parse("\xEF\xBB\xBF" "BioRand 9.9\n", 15, &sp) == 0 && sp.nitem == 0 && !strcmp(sp.version, "9.9"));
    CHECK(spoiler_parse(logtext, sizeof(logtext) - 1, &sp) == 0);
    CHECK(!strcmp(sp.version, "3.3.2 (7955765)"));
    CHECK(!strcmp(sp.seed, "R840-Z3VU-TEST"));
    CHECK(!strcmp(sp.player, "Claire") && !strcmp(sp.scenario, "A"));
    CHECK(spoiler_has_doors(&sp) && sp.nseg == 2);
    CHECK(sp.seg[0].from == 0x1000 && sp.seg[0].to == 0x6000 && sp.seg[1].from == 0x6000 && sp.seg[1].to == 0x8080);
    CHECK(sp.seg[0].nneed == 4 && sp.seg[0].need[0] == spoiler_item_id("EmblemCard") && sp.seg[0].need[3] == spoiler_item_id("PlantPot"));
    CHECK(sp.seg[1].nneed == 0);
    CHECK((r = spoiler_room(&sp, 0x1000)) && r->seg == 0);
    CHECK((r = spoiler_room(&sp, 0x6000)) && r->seg == 1);   /* the start of segment 2, the end of segment 1 */
    CHECK((r = spoiler_room(&sp, 0x8080)) && r->seg == 1);
    CHECK((r = spoiler_room(&sp, 0x4011)) && r->seg == -1);   /* (after the segments: no segment) */
    CHECK((r = spoiler_room(&sp, 0x1010)) && !strcmp(r->enemy, "Zombie"));
    CHECK(sp.parts == 2);
    CHECK((it = at(&sp, 0xA160, 6)) && it->key && it->part == 0 && it->new_id == spoiler_item_id("EmblemCard") &&
          it->old_id == spoiler_item_id("GreenHerb") && it->old_n == 1);   /* rdt.json: A160:6 a green herb */
    CHECK((it = at(&sp, 0x2080, 7)) && it->key && it->part == 1 && !strcmp(it->new_name, "EaglePlate"));
    CHECK((it = at(&sp, 0x8170, 7)) && !it->key && it->part == -1 && it->old_id == spoiler_item_id("BlueHerb") && it->new_id == spoiler_item_id("M1P"));
    CHECK((it = at(&sp, 0x3070, 254)) && it->new_n == 224 && !strcmp(it->old_name, "AirForceProof"));
    CHECK((it = at(&sp, 0x1040, 7)) && it->old_n == 3 && it->new_id == spoiler_item_id("GreenHerb"));   /* swapped: the first spot */
    CHECK(!at(&sp, 0x3020, 4));
    CHECK((it = at(&sp, 0x1000, 9)) && it->old_id == -1 && it->new_id == -1 && !strcmp(it->new_name, "AnotherNewItem") && it->new_n == 5);
    CHECK((it = at(&sp, 0xA161, 6)) && it->key && it->new_id == spoiler_item_id("EmblemCard"));   /* linked */
    CHECK(sp.nitem == 7);
    for (int i = 1; i < sp.nitem; i++) CHECK(sp.item[i - 1].room < sp.item[i].room || (sp.item[i - 1].room == sp.item[i].room && sp.item[i - 1].spot < sp.item[i].spot));
    CHECK(sp.ninv == 2 && sp.inv[1].id == spoiler_item_id("HandgunGlock17") && sp.inv[1].n == 18);
    CHECK(!sp.truncated);
    CHECK(spoiler_room_stage(0xA1A0) == 9 && spoiler_room_room(0xA1A0) == 26 && spoiler_room_variant(0xA1A0) == 0);   /* RM_9260 */
    CHECK(spoiler_item_id("GreenHerb") == 0x15 && !strcmp(spoiler_item_name(0x15), "GreenHerb") && spoiler_item_id("Nope") == -1);

    /* the doors: each way, keys on the way there; "(locked #N)": the way back opens from the other side; "(always)":
       one-way; the dead end after "-> null" (a door to itself) none */
    {
        const SpDoor* d;
        short path[8];
        CHECK(sp.ndoor == 12);
        CHECK((d = door(&sp, 0x1000, 0)) && d->to == 0xA1A0 && d->entr == 0 && !d->flags && !d->nneed);
        CHECK((d = door(&sp, 0xA1A0, 0)) && d->to == 0x1000 && d->entr == 0 && !d->flags);
        CHECK((d = door(&sp, 0x40C0, 1)) && d->to == 0x5020 && d->entr == 2 && d->nneed == 1 && d->need[0] == spoiler_item_id("EmblemCard") && !d->flags);
        CHECK((d = door(&sp, 0x5020, 2)) && d->to == 0x40C0 && d->flags == SPD_OTHER_SIDE && !d->nneed);
        CHECK((d = door(&sp, 0x7050, 2)) && d->nneed == 3 && d->need[2] == spoiler_item_id("PlantPot"));
        CHECK((d = door(&sp, 0x40D0, 1)) && d->to == 0x6000 && d->nneed == 1);   /* "(unblock) [EmblemCard]" */
        CHECK((d = door(&sp, 0x6000, 255)) && d->to == 0x7000);
        CHECK(!door(&sp, 0x7000, 255));                                         /* (always): one-way */
        CHECK((d = door(&sp, 0x4011, 1)) && d->to == 0x4011 && d->entr == 1 && d->flags == SPD_SELF);   /* a dead end: back in */
        CHECK(spoiler_room(&sp, 0x5020) && spoiler_room(&sp, 0x7000));          /* door rooms are rooms */
        CHECK(spoiler_route(&sp, 0x1000, 0x1000, path, 8) == 0);
        CHECK(spoiler_route(&sp, 0x1000, 0xA1A0, path, 8) == 1 && sp.door[path[0]].from == 0x1000 && sp.door[path[0]].door == 0);
        CHECK(spoiler_route(&sp, 0x6000, 0x8080, path, 8) == 2 && sp.door[path[0]].door == 255 && sp.door[path[1]].from == 0x7000 && sp.door[path[1]].to == 0x8080);
        CHECK(spoiler_route(&sp, 0x8080, 0x6000, path, 8) == -1);               /* no way back through the one-way passage */
        CHECK(spoiler_route(&sp, 0x5020, 0x40C0, path, 8) == 1 && sp.door[path[0]].flags == SPD_OTHER_SIDE);   /* the only way */
        CHECK(spoiler_route(&sp, 0x1000, 0x8080, path, 8) == -1);               /* (not connected here) */
        CHECK(spoiler_route(&sp, 0x1000, 0x9999, path, 8) == -1 && spoiler_route(&sp, 0x6000, 0x8080, path, 1) == -1);

        CHECK(spoiler_parse(maptext, sizeof(maptext) - 1, &sp) == 0 && sp.ndoor == 8 && door(&sp, 0x1030, 0)->flags == SPD_SELF);
        CHECK(spoiler_route(&sp, 0x1000, 0x1020, path, 8) == 1 && sp.door[path[0]].nneed == 1);
        CHECK(spoiler_route(&sp, 0x1020, 0x1000, path, 8) == 2 && sp.door[path[0]].to == 0x1010 && sp.door[path[1]].to == 0x1000);   /* round the lock */
        CHECK(spoiler_route(&sp, 0x1000, 0x1030, path, 8) == 2 && spoiler_route(&sp, 0x1030, 0x1000, path, 8) == -1);
        CHECK(spoiler_parse(logtext, sizeof(logtext) - 1, &sp) == 0);
    }

    /* the door map's layout: the made-up log's, a made-up 150-room graph's */
    CHECK(layout_bad(&sp) == 0);
    {   /* 6000 ends segment 1 and starts segment 2: a node in each, with that segment's doors (none drawn across) */
        static SpLayout l;
        int a = -1, b = -1;
        spoiler_layout(&sp, &l);
        for (int i = 0; i < l.n; i++)
            if (sp.room[l.room[i]].code == 0x6000) { if (l.grp[i] == 0) a = i; else if (l.grp[i] == 1) b = i; }
        CHECK(a >= 0 && b >= 0 && door(&sp, 0x40D0, 1)->seg == 0 && door(&sp, 0x6000, 255)->seg == 1 && door(&sp, 0x4011, 1)->seg == -1);
        CHECK(l.dn[door(&sp, 0x40D0, 1) - sp.door][1] == a && l.dn[door(&sp, 0x6000, 255) - sp.door][0] == b);
    }
    {
        static char g[64 << 10];
        static SpLayout l;
        size_t k = graph_log(g, sizeof(g));
        CHECK(spoiler_parse(g, k, &sp) == 0 && sp.nseg == 6 && sp.nroom >= 150 && !sp.truncated);
        CHECK(layout_bad(&sp) == 0);
        spoiler_layout(&sp, &l);
        CHECK(l.w > 0 && l.h > 0 && l.w < 4 * l.h + 8 * SP_NODE_W && l.h < 4 * l.w);   /* (not one long row or column) */
        CHECK(spoiler_parse(logtext, sizeof(logtext) - 1, &sp) == 0);
    }

    /* every prefix of the log: no crash, no stray read (ASan/valgrind), a sane count */
    for (size_t n = 0; n < sizeof(logtext); n++) {
        int rc = spoiler_parse(logtext, n, &sp);
        CHECK(rc == -1 || (sp.nitem <= 7 && sp.nseg <= 2 && sp.ndoor <= 12));
    }
    /* too many segments and spots: kept to the arrays, marked */
    {
        static char big[200000];
        size_t k = (size_t)snprintf(big, sizeof(big), "BioRand x\n");
        for (int s = 0; s < SP_SEGS + 3; s++) k += (size_t)snprintf(big + k, sizeof(big) - k, "    Creating segment from 1000 to 2000:\n");
        for (int i = 0; i < SP_ITEMS + 50; i++)
            k += (size_t)snprintf(big + k, sizeof(big) - k, "Replaced %04X:%d [GreenHerb x1] with %04X:%d [RedHerb x1]\n", 0x1000 + (i / 200) * 16, i % 200, 0x1000 + (i / 200) * 16, i % 200);
        CHECK(spoiler_parse(big, k, &sp) == 0 && sp.nseg == SP_SEGS && sp.nitem == SP_ITEMS && sp.truncated);
        k = (size_t)snprintf(big, sizeof(big), "BioRand x\n    Creating segment from 1000 to 2000:\n");
        for (int i = 0; i < SP_DOORS; i++) k += (size_t)snprintf(big + k, sizeof(big) - k, "        Connected %04X:1 to %04X:0\n", 0x1000 + i * 16, 0x1010 + i * 16);
        CHECK(spoiler_parse(big, k, &sp) == 0 && sp.ndoor == SP_DOORS && sp.truncated);
    }
    printf(bad ? "%d failed\n" : "spoiler: all passed\n", bad);
    return bad != 0;
}
