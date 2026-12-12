/* The hub hall's walkable area and spawn points (docs/HUB.md 6.4), shared by the hub server (pose bounds, 3.11), the
   game (ghosts are drawn only inside the boxes; a player entering the hall is put on a spawn point) and the tests
   (pc/tools/test_hub_room.py checks every spawn point clear of the room's walls on the disc). Game units (about 10 per
   metre), y up. The hall is RM_1900, the copy of the retail Antarctic mansion hall RM_5820 (pc/src/host/hub_room.h):
   its ground floor y 0 (x 0..140, z 0..120). The stairs in the middle (to a landing y 32 and the gallery y 44) are
   closed by the room's own collision at this point of the story, as on the disc: the hub is the ground floor.

   A change of the walkable area raises HUB_HALL_REV: a game and a hub with different revisions refuse each other
   (HUB_E_HALL), so a server never checks poses against a hall the game does not have. (Revision 1 was the parked
   recreation of the RPD hall, pc/tools/hub/.) */
#ifndef RECVX_HUB_HALL_H
#define RECVX_HUB_HALL_H

#define HUB_HALL_REV 2
#define HUB_HALL_MARGIN 8               /* units a pose may lie outside the boxes (3.11): interpolation, a step past an edge */

typedef struct HubBox { short x0, z0, x1, z1, y0, y1; } HubBox;   /* x0 <= x <= x1, z0 <= z <= z1, y0 <= y <= y1 (the feet) */
typedef struct HubSpawn { short x, y, z; unsigned short ay; } HubSpawn;   /* ay: 65536 = 360 degrees, 0 faces -z (as the game) */

/* up to 16 boxes (their union is the walkable area) */
static const HubBox hub_hall_boxes[] = {
    {   0,  66, 140, 120,  0,  0 },   /* the open hall in front of the stairs */
    {   0,   0,  58,  66,  0,  0 },   /* west of the stairs */
    {  82,   0, 140,  66,  0,  0 },   /* east of the stairs */
};
#define HUB_HALL_NBOX (int)(sizeof(hub_hall_boxes) / sizeof(hub_hall_boxes[0]))

/* 32 spawn points on the open floor in front of the stairs (8 x 4, 12 and 10 units apart), facing the stairs */
#define HUB_HALL_NSPAWN 32
static const HubSpawn hub_hall_spawns[HUB_HALL_NSPAWN] = {
    {  24, 0,  76, 0 }, {  36, 0,  76, 0 }, {  48, 0,  76, 0 }, {  60, 0,  76, 0 }, {  72, 0,  76, 0 }, {  84, 0,  76, 0 }, {  96, 0,  76, 0 }, { 108, 0,  76, 0 },
    {  24, 0,  86, 0 }, {  36, 0,  86, 0 }, {  48, 0,  86, 0 }, {  60, 0,  86, 0 }, {  72, 0,  86, 0 }, {  84, 0,  86, 0 }, {  96, 0,  86, 0 }, { 108, 0,  86, 0 },
    {  24, 0,  96, 0 }, {  36, 0,  96, 0 }, {  48, 0,  96, 0 }, {  60, 0,  96, 0 }, {  72, 0,  96, 0 }, {  84, 0,  96, 0 }, {  96, 0,  96, 0 }, { 108, 0,  96, 0 },
    {  24, 0, 106, 0 }, {  36, 0, 106, 0 }, {  48, 0, 106, 0 }, {  60, 0, 106, 0 }, {  72, 0, 106, 0 }, {  84, 0, 106, 0 }, {  96, 0, 106, 0 }, { 108, 0, 106, 0 },
};

#endif
