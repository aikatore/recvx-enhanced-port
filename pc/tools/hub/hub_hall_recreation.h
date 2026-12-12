/* The hub hall's walkable area and spawn points (docs/HUB.md 6.4), shared by the hub server (pose bounds,
   3.11), the game (ghosts are drawn only inside the boxes) and the room's generator
   (pc/tools/hub/build_hub.py reads this file: the room's entry positions are the spawn points, and its
   check proves every box is reachable floor). Game units (about 10 per metre), y up; the room is RM_1900
   (docs/HUB.md 6.2), ground floor y 0, balcony y 36.

   A change of the walkable area raises HUB_HALL_REV: a game and a hub with different revisions refuse
   each other (HUB_E_HALL), so a server never checks poses against a hall the game does not have. */
#ifndef RECVX_HUB_HALL_H
#define RECVX_HUB_HALL_H

#define HUB_HALL_REV 1

/* a walkable box: x0 <= x <= x1, z0 <= z <= z1, y0 <= y <= y1 (y: the feet; the stairs span both floors) */
typedef struct HubHallBox { short x0, z0, x1, z1, y0, y1; } HubHallBox;
typedef struct HubSpawn { short x, z, ay; } HubSpawn;   /* ay: 65536 = 360 degrees, 0 faces -z (as the game) */

#define HUB_HALL_BOXES 6
#define HUB_HALL_MARGIN 8   /* the server's slack around the boxes (3.11): stair animations, interpolation */
static const HubHallBox hub_hall_boxes[HUB_HALL_BOXES] = {
    { -100,   0,  100, 240,  0,  0 },   /* ground floor of the hall (also under the balconies) */
    { -130, 110, -100, 140,  0,  0 },   /* west side passage (a dead end) */
    {  100,  30,  130,  60,  0,  0 },   /* east side passage (a dead end) */
    {   74, 100,   98, 162,  0, 36 },   /* the staircase on the east wall, foot to landing */
    { -100, 196,  100, 240, 36, 36 },   /* north balcony */
    {   72, 160,  100, 196, 36, 36 },   /* east balcony, the stairs' landing */
};

/* 8 spawn points in a ring around the statue (0, 100), facing away from it */
#define HUB_SPAWNS 8
static const HubSpawn hub_spawns[HUB_SPAWNS] = {
    {   0,  70,     0 }, {  24,  76, 57344 }, {  30, 100, 49152 }, {  24, 124, 40960 },
    {   0, 130, 32768 }, { -24, 124, 24576 }, { -30, 100, 16384 }, { -24,  76,  8192 },
};

#endif
