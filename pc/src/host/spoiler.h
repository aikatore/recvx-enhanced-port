/* BioRand's spoiler log (<mods>/biorand/log_pl0.txt) read into what the --dev spoiler screen shows
   (pc/glue/spoiler_menu.c, docs/BIORAND_INGAME.md "Spoiler log"): each item spot, its original item and what BioRand
   put there, the door randomizer's segments with the rooms and keys of each, the start inventory and any enemy line.
   No game data: the parser is plain C (ctest spoiler). Rooms are BioRand's codes 0xSRRV (as the log writes them,
   "A1A0": stage + 1, room in hex, variant), the game's file RM_<stage><room, decimal><variant>. */
#ifndef RECVX_SPOILER_H
#define RECVX_SPOILER_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { SP_ITEMS = 640, SP_ROOMS = 256, SP_SEGS = 8, SP_NEED = 24, SP_INV = 16, SP_NAME = 28, SP_DOORS = 512, SP_DNEED = 4 };

typedef struct SpItem {
    unsigned short room;                /* 0xSRRV */
    unsigned char spot;                 /* the item's id in the room (the log's "A160:6") */
    unsigned char key;                  /* 1 a key item placement ("Placing key item") */
    signed char part;                   /* key items: the checkpoint part (0..), else -1 */
    short old_id, new_id;               /* item ids (the game's), -1 unknown (then the name below) */
    unsigned short old_n, new_n;        /* counts */
    char old_name[SP_NAME], new_name[SP_NAME];   /* BioRand's names ("GreenHerb"), "" unknown original */
} SpItem;

typedef struct SpRoom {
    unsigned short code;
    signed char seg;                    /* its door segment, -1 none */
    char enemy[SP_NAME];                /* "shall have ..." / "with enemy: ...", "" none */
} SpRoom;

typedef struct SpSeg {
    unsigned short from, to;            /* its start and end rooms */
    int nneed;
    short need[SP_NEED];                /* the item ids its locked doors ask for ([EmblemCard] ...), each once */
} SpSeg;

/* a door the player can go through, from its Connected line: "Connected A:da [keys] to B:db (locked #N)" is A's door da
   to B (arriving at B's door db) and, unless B's side is "(always)" locked, B's door db back to A. One door each way.
   "Connected A:da to A:da" (BioRand's lock of a door it left unconnected, a no-op in the game): SPD_SELF, back into A. */
enum { SPD_OTHER_SIDE = 1,              /* the way back: locked from this side until the door is opened from the other */
       SPD_SELF = 2 };                  /* leads back into its own room (no route takes it) */
typedef struct SpDoor {
    unsigned short from, to;            /* rooms, 0xSRRV */
    unsigned char door, entr;           /* its id in from (255: a passage, no door), the door it arrives at in to */
    unsigned char flags, nneed;         /* SPD_*; the keys it asks for */
    signed char seg;                    /* the segment its Connected line is in, -1 none (SPD_SELF) */
    short need[SP_DNEED];
} SpDoor;

typedef struct Spoiler {
    char version[40], seed[80], player[24], scenario[8];
    int nitem, nroom, nseg, ninv, parts, ndoor;   /* parts: key item checkpoints + 1 */
    int truncated;                      /* more lines than the arrays hold (the rest is left out) */
    SpItem item[SP_ITEMS];
    SpRoom room[SP_ROOMS];              /* by code */
    SpSeg seg[SP_SEGS];
    SpDoor door[SP_DOORS];              /* in the log's order (a door, then its way back) */
    struct { short id; unsigned short n; char name[SP_NAME]; } inv[SP_INV];
} Spoiler;

/* text (n bytes, not 0-terminated) into *sp: 0 read, -1 not a BioRand log (nothing in *sp) */
int spoiler_parse(const char* text, size_t n, Spoiler* sp);
int spoiler_item_id(const char* name);          /* BioRand's item name -> id, -1 unknown */
const char* spoiler_item_name(int id);          /* id -> BioRand's name, "" unknown */
int spoiler_room_stage(unsigned short code);    /* the game's stage, room and variant of a code */
int spoiler_room_room(unsigned short code);
int spoiler_room_variant(unsigned short code);
const SpRoom* spoiler_room(const Spoiler* sp, unsigned short code);   /* NULL none */
int spoiler_has_doors(const Spoiler* sp);       /* the door randomizer's segments are listed */
/* the shortest way through the doors from room a to room b (codes): the door indexes into path (max), their count;
   0 a == b, -1 none. A way back locked from its side (SPD_OTHER_SIDE) only when there is no other way. */
int spoiler_route(const Spoiler* sp, unsigned short a, unsigned short b, short* path, int max);

/* the door map's graph (spoiler_menu.c): a node SP_NODE_W x SP_NODE_H (world units) for each room in each segment whose
   doors name it, in groups: each segment, then the rooms with doors of none. A segment's end room is the next one's
   start room, so it is a node in both (the end of one, with that segment's doors, and the start of the next, with its
   own); every other room is in one segment (BioRand uses a room once). A door joins its segment's two nodes. In a group
   the columns are the doors from the segment's start room (breadth first, both ways; nodes it does not reach start
   further columns), each column's order from its neighbours' (barycentres, a few sweeps), the column centred; the
   groups side by side in rows about as wide as the map is high. Deterministic (the log's order only); nodes never
   overlap (ctest spoiler). */
enum { SP_NODE_W = 128, SP_NODE_H = 60, SP_GAP_X = 96, SP_GAP_Y = 40, SP_GROUP_GAP = 240, SP_NODES = SP_ROOMS + SP_SEGS };
typedef struct SpLayout {
    int n;                              /* the nodes */
    short room[SP_NODES];               /* each node's room (its index in sp->room) */
    signed char grp[SP_NODES];          /* its group: a segment, nseg the rooms of none */
    int x[SP_NODES], y[SP_NODES];       /* its top left */
    short dn[SP_DOORS][2];              /* each door's nodes (from, to), -1 none (SPD_SELF) */
    int box[SP_SEGS + 1][4];            /* each group's x0 y0 x1 y1 (the segments, then [nseg] the rooms of none); x0 > x1 none */
    int w, h;                           /* the map: 0, 0 .. w, h */
} SpLayout;
void spoiler_layout(const Spoiler* sp, SpLayout* l);

#ifdef __cplusplus
}
#endif
#endif
