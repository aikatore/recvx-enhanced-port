/* The co-op hub's room RM_1900 (docs/HUB.md section 6): the shipped room file (our own geometry, generated at build
   time by pc/tools/hub/build_hub.py, no textures in it) completed in memory with textures from the player's disc and
   served to the game's room loader in place of a file. Game thread. */
#ifndef RECVX_HUB_ROOM_H
#define RECVX_HUB_ROOM_H
#include <stddef.h>
#include <stdint.h>

#define HUB_ROOM_STAGE 1        /* RM_1900: stage 1, room 90, case 0 */
#define HUB_ROOM_NO 90
#define HUB_ROOM_SPQ 1080       /* its sound bank: the save room's (RM_1080) */
#define HUB_ROOM_BGM 3          /* scd0's BgmOn2 track: the save room theme */

/* its triggers (sys->etc_idx): the PC (type 3, used facing north at the reception counter), the lockers (type 3,
   facing west), the stairs up (type 1, at the foot) and down (type 1, at the landing) */
enum { HUB_TRIG_PC = 0, HUB_TRIG_LOCKER = 1, HUB_TRIG_STAIRS_UP = 2, HUB_TRIG_STAIRS_DOWN = 3 };

/* on: build the room from the disc (once per run; the donors are read and the file packed in a few ms) and serve it
   as RM_1900.RDX (and its sound bank key 1900 as 1080); off: nothing is served, a mods/RM_1900.RDX is the game's
   again. 0 ok, -1 the room could not be built (hub_room_error says why: a donor the disc does not have). */
int hub_room_set(int on);
int hub_room_active(void);
const char* hub_room_error(void);

/* adx.c: the room file `name` (RM_1900.RDX, any case) packed as the loader reads it, while active; NULL otherwise */
const unsigned char* hub_room_file(const char* name, uint32_t* size);
int hub_room_sound_key(int key);   /* sdfunc.c's room bank key through pc_mod_room_sound_key: 1900 -> 1080 while active */

/* the steps, apart for the disc-free test (pc/tests/test_hub_room.c): the shipped file's donor table, and the file
   with the donors' textures from `fetch` (a donor's TIM2 payload: room, list, index -> bytes, NULL if none) */
typedef const unsigned char* (*HubDonorFetch)(int room, int list, int index, uint32_t* size, void* user);
int hub_room_donors(const unsigned char* bin, size_t n, uint32_t* tex_at);   /* the count, -1 not a hub room file */
unsigned char* hub_room_complete(const unsigned char* bin, size_t n, HubDonorFetch fetch, void* user, size_t* out_n,
                                 char* why, size_t whyn);   /* malloc'd, NULL + why on failure */
const unsigned char* hub_room_shipped(size_t* n);   /* the embedded file (NULL in a build without it) */

#endif
