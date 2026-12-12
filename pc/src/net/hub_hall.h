/* The hub hall's walkable area and spawn points (docs/HUB.md 6.4), shared by the hub server (pose bounds, 3.11), the
   game (ghosts are drawn only inside the boxes; a player entering the hall is put on a spawn point) and the tests
   (pc/tools/test_hub_room.py checks every spawn point clear of the room's walls on the disc). Game units (about 10 per
   metre), y up. The hall is RM_1900, the copy of the retail Antarctic mansion hall RM_5820 (pc/src/host/hub_room.h):
   ground floor y 0 (x 0..140, z 0..120, the main stairs in the middle rising to -z), the stairs' landing y 32, the
   gallery y 44 (west, north and east wings), side stairs between them.

   A change of the walkable area raises HUB_HALL_REV: a game and a hub with different revisions refuse each other
   (HUB_E_HALL), so a server never checks poses against a hall the game does not have. (Revision 1 was the parked
   recreation of the RPD hall, pc/tools/hub/.) */
#ifndef RECVX_HUB_HALL_H
#define RECVX_HUB_HALL_H

#define HUB_HALL_REV 2

/* a walkable box: x0 <= x <= x1, z0 <= z <= z1, y0 <= y <= y1 (y: the feet; a staircase spans its two floors) */
typedef struct HubHallBox { short x0, z0, x1, z1, y0, y1; } HubHallBox;
typedef struct HubSpawn { short x, z, ay; } HubSpawn;   /* ay: 65536 = 360 degrees, 0 faces -z (as the game) */

#define HUB_HALL_BOXES 11
#define HUB_HALL_MARGIN 8   /* the server's slack around the boxes (3.11): stair animations, interpolation */
static const HubHallBox hub_hall_boxes[HUB_HALL_BOXES] = {
    {   0,  66, 140, 120,  0,  0 },   /* ground floor: the open hall in front of the stairs */
    {   0,   0,  58,  66,  0,  0 },   /* ground floor west of the stairs */
    {  82,   0, 140,  66,  0,  0 },   /* ground floor east of the stairs (the debris of the fight) */
    {  58,   0,  82,  68,  0, 32 },   /* the main stairs, foot (z 59..65) to the landing */
    {  56,   0,  86,  24, 32, 32 },   /* the landing */
    {  36,   0,  58,  17, 32, 44 },   /* west side stairs, landing to the gallery */
    {  82,   0, 106,  17, 32, 44 },   /* east side stairs */
    {   0,   0,  22,  57, 44, 44 },   /* gallery, west wing */
    {   0,  38,  94,  57, 44, 44 },   /* gallery, north side */
    { 104,   0, 141,  17, 44, 44 },   /* gallery, east corner */
    { 117,   0, 141,  57, 44, 44 },   /* gallery, east wing */
};

/* 32 spawn points on the open floor in front of the stairs (8 x 4, 12 and 10 units apart), facing the stairs */
#define HUB_SPAWNS 32
static const HubSpawn hub_spawns[HUB_SPAWNS] = {
    {  24,  76, 0 }, {  36,  76, 0 }, {  48,  76, 0 }, {  60,  76, 0 }, {  72,  76, 0 }, {  84,  76, 0 }, {  96,  76, 0 }, { 108,  76, 0 },
    {  24,  86, 0 }, {  36,  86, 0 }, {  48,  86, 0 }, {  60,  86, 0 }, {  72,  86, 0 }, {  84,  86, 0 }, {  96,  86, 0 }, { 108,  86, 0 },
    {  24,  96, 0 }, {  36,  96, 0 }, {  48,  96, 0 }, {  60,  96, 0 }, {  72,  96, 0 }, {  84,  96, 0 }, {  96,  96, 0 }, { 108,  96, 0 },
    {  24, 106, 0 }, {  36, 106, 0 }, {  48, 106, 0 }, {  60, 106, 0 }, {  72, 106, 0 }, {  84, 106, 0 }, {  96, 106, 0 }, { 108, 106, 0 },
};

#endif
