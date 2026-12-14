/* The co-op hub's room RM_1900 (docs/HUB.md section 6): a copy of the retail Antarctic mansion hall RM_5820 (stage 5,
   room 82: where Alexia's first form is fought), made from the player's own disc at hub entry and served to the game's
   room loader as stage 1, room 90: the copy's entry and frame scripts replaced (no events, cutscenes, story flags or
   items given; the save room theme), its enemies and pickups hidden, its examine and pickup triggers off (the stairs
   stay). A room number of its own: the story's RM_5820 is never touched, and nothing the game or the port keys by
   5/82 (the map, co-op, cast, enemy options, saves) sees the hub. Only while the hub is on (hub_room_set). Game
   thread. */
#ifndef RECVX_HUB_ROOM_H
#define RECVX_HUB_ROOM_H
#include <stddef.h>
#include <stdint.h>

#define HUB_ROOM_STAGE 1
#define HUB_ROOM_NO 90
#define HUB_ROOM_FILE 1900      /* stage * 1000 + room * 10 + case: its file name and sound bank key */
#define HUB_ROOM_SOURCE 5820    /* the disc's room it is made from */
#define HUB_ROOM_SPQ 1080       /* its sound bank in the hub: the save room's (RM_1080) */
#define HUB_ROOM_BGM 3          /* the entry script's BgmOn2 track: the save room theme */

/* its props (pc/src/host/extras.c hub_lines, made at room set-up as the "Extra Item Boxes" are: a wall and a type 3
   trigger each, after the room's records): their use calls hub_prop_used (pc/glue/extras_glue.c) with these */
enum { HUB_PROP_TERMINAL, HUB_PROP_LOCKER, HUB_PROPS };

/* on: make the copy from the disc (once per run, a few ms) and serve it as RM_1900.RDX, with sound bank 1080; off:
   nothing is served (a mods folder's RM_1900.RDX is the game's again). 0 ok, -1 failed (hub_room_error: why). */
int hub_room_set(int on);
int hub_room_active(void);
const char* hub_room_error(void);
int hub_room_here(int stg, int rom);   /* the hub is on and stg/rom is its room */

/* adx.c: RM_1900.RDX (any case) packed as the loader reads it, while active; NULL otherwise */
const unsigned char* hub_room_file(const char* name, uint32_t* size);
int hub_room_sound_key(int key);   /* sdfunc.c's room bank key (pc_mod_room_sound_key): 1900 -> 1080 while active */

/* the hub version of an expanded room file, in place (pure: pc/tests/test_hub_room.c): scd0 becomes BgmOn2 3,
   InitModelSet hiding every enemy and item record, End; scd1 End; every trigger but stairs and steps (types 1, 2)
   off; effs[k] (256) set for every effect record a script of the room switches (EffDispSet: its story's; hidden at the
   room's set-up). The count of those effects, -1 not a room file this can change (why) */
int hub_room_patch(unsigned char* f, uint32_t n, unsigned char* effs, char* why, size_t whyn);
int hub_room_effect_hidden(int k);   /* effect record k of the hub's room is one of those */

/* the saved copy of the hub's room (made once, kept beside the imports; hub_room.c, HUB.md 6.2), pure for the tests:
   load: 1 when path holds this build's version of the source (src_size bytes hashing to src_hash) and its MAC checks
   with key (this install's secret: hub_room_set; into out, effs, neff, rep), else 0 and why; save: 1 when written (a
   temporary file renamed over it) */
uint64_t hub_room_hash(const unsigned char* p, uint32_t n);   /* FNV-1a 64 */
int hub_room_cache_load(const char* path, const unsigned char key[32], uint32_t src_size, uint64_t src_hash, unsigned char* out, uint32_t cap,
                        unsigned char* effs, int* neff, int* rep, char* why, size_t whyn);
int hub_room_cache_save(const char* path, const unsigned char key[32], uint32_t src_size, uint64_t src_hash, const unsigned char* room, uint32_t n,
                        const unsigned char* effs, int neff, int rep);

#endif
