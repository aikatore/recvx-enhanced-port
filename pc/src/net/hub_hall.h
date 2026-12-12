/* The hub hall's walkable area and spawn points (docs/HUB.md 6.4), shared by the hub server
   (pose bounds, speed and spawn checks) and the game (ghosts drawn only inside). Owner: M1c (the
   room). PROVISIONAL: one rectangle around the statue until M1c measures the real hall; a change
   of the boxes raises HUB_HALL_REV (old games then get HUB_E_HALL). Units: game units (a HubPose
   carries 1/16 unit). */
#ifndef RECVX_HUB_HALL_H
#define RECVX_HUB_HALL_H

#define HUB_HALL_REV 1
#define HUB_HALL_MARGIN 8               /* units a pose may lie outside the boxes (HUB.md 3.11) */

typedef struct HubBox { short x0, z0, x1, z1, y0, y1; } HubBox;
typedef struct HubSpawn { short x, y, z; unsigned short ay; } HubSpawn;

/* up to 16 boxes (their union is the walkable area) */
static const HubBox hub_hall_boxes[] = {
    { -1200, -1200, 1200, 1200, -200, 600 },
};
#define HUB_HALL_NBOX (int)(sizeof(hub_hall_boxes) / sizeof(hub_hall_boxes[0]))

/* 8 spawn points around the statue (the room's entry positions) */
static const HubSpawn hub_hall_spawns[8] = {
    { 300, 0, 0, 0xC000 }, { 212, 0, 212, 0xA000 }, { 0, 0, 300, 0x8000 }, { -212, 0, 212, 0x6000 },
    { -300, 0, 0, 0x4000 }, { -212, 0, -212, 0x2000 }, { 0, 0, -300, 0 }, { 212, 0, -212, 0xE000 },
};
#endif
