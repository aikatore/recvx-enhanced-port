/* --dev object placer (docs/DEV_PLACEMENTS.md): models of item boxes, herbs and other objects put
   into rooms by hand in the F2 window, drawn only, and exported for a later gameplay option.
   The list is the overlay's (render thread: pc/src/host/overlay.cpp, file I/O placer.c); the game
   thread (pc/glue/placer_glue.c) loads the models, draws the room's entries and projects the
   selected one's gizmo. No locks: the list is a fixed array, a torn read costs one frame's drawing. */
#ifndef RECVX_PLACER_H
#define RECVX_PLACER_H
#ifdef __cplusplus
extern "C" {
#endif

enum { PL_MAX = 256, PL_RING = 48, PL_TYPES = 16 };
enum { PL_TEXT = 36, PL_TEXT_LEN = 16 };   /* a typewriter's location text: bytes (UTF-8 and its NUL), letters at most */
enum { PL_SNAP = 1 };                   /* placer_state.request bits (game thread) */

typedef struct Placement {
    int used;
    int type;                           /* placer_type index */
    int stg, rom, rcase;                /* the room it was placed in (shown in every case of stg/rom) */
    int ply;                            /* sys->ply_id when placed (0 Claire, 1 Chris, 2 Steve, 3 Wesker) */
    float pos[3];                       /* game units, y up */
    int ang[3];                         /* ax, ay, az: 65536 = 360 degrees, njRotateXYZ order */
    int flr;                            /* floor number at pos (bhCheckFloorNum), kept by the game thread */
    char text[PL_TEXT];                 /* typewriter: the save list's location for saves made there (UTF-8), "" the room's */
} Placement;

typedef struct PlacerState {
    /* the overlay's */
    Placement p[PL_MAX];
    volatile int sel;                   /* the selected entry (gizmo), -1 none */
    volatile int request;               /* PL_* bits for the selected entry */
    volatile int rings;                 /* also the pitch and roll rings */
    volatile int gizmo;                 /* the F2 window is open: project the selected entry's gizmo */
    volatile int edited;                /* the game thread changed the list (Snap to Floor, RECVX_PLACE): to be saved */
    /* published by the game thread */
    volatile int in_room;               /* a room is loaded and drawn */
    int stg, rom, rcase, ply;
    float pl_pos[3];                    /* the player */
    int pl_ay;
    const char* result;                 /* last load or snap outcome */
    int type_state[PL_TYPES];           /* 0 not loaded yet, 1 loaded, -1 failed */
    float type_min[PL_TYPES][3], type_max[PL_TYPES][3];   /* the model's extent around its origin (ang 0) */
    /* the selected entry's gizmo in the shown frame, game screen (640x480; 0: not drawn) */
    volatile int gz_ok;
    float gz_len;                       /* axis length, units */
    float gz_o[2], gz_axis[3][2];       /* origin and the tips of +x, +y, +z */
    float gz_ring[3][PL_RING][2];       /* rotation rings about x, y, z: where a point of the model goes at angle 65536*k/PL_RING */
    unsigned char gz_ring_ok[3][PL_RING];   /* in front of the camera */
} PlacerState;

extern PlacerState g_placer;

/* the catalogue (constant, any thread): where each model is on the disc */
enum { PLK_PIECE, PLK_OBJ, PLK_ITEM };
typedef struct PlacerDef {
    const char* key, * name;
    short room;                         /* RM_xxxx.RDX it comes from (a room without enemies: textures follow objects) */
    signed char kind;                   /* PLK_PIECE: nodes of the room model (each with its subtree), PLK_OBJ / PLK_ITEM: a record */
    short rec[8];                       /* the nodes (-1 ends the list) or rec[0] the record */
    short lid;                          /* an object record drawn with it where it stands in that room (the item box's lid), -1 none */
    short item;                         /* the record's item id (PLK_ITEM) or object id (PLK_OBJ, 0 any): checked at load */
} PlacerDef;
extern const PlacerDef placer_defs[];

int placer_types(void);
const char* placer_type_name(int t);    /* "Item Box" */
const char* placer_type_key(int t);     /* "item_box": the export's name */
int placer_type_find(const char* key);  /* -1: unknown */
const char* placer_type_source(int t, char* buf, int n);   /* "RM_1080 room model nodes 50 + object 4" */
int placer_type_item(int t);            /* the inventory item id an item pickup gives, 0 none */

/* game thread */
void placer_frame(void);                /* cheat_frame: loads, requests, floors, test aid RECVX_PLACE */
void placer_draw(void);                 /* game.c bhAllDrawModel, after the room's objects and items (also the extras') */
void placer_textures_released(void);    /* njReleaseTextureAll (actor_textures_released) */
int placer_ready(int t);                /* type t's model is loaded (loads it the first time): 1 */
void placer_put(int t, const float* pos, const int* ang, int lid_ax);   /* draw it there (placer_draw's lights set); lid_ax: the lid's turn */

/* "Extra Item Boxes and Herbs" (pc/src/host/extras.c: the placements and shapes, pure; pc/glue/extras_glue.c: the game's) */
typedef struct ExtraShape {
    const char* key;                    /* placer type */
    float wall[4];                      /* x0 x1 z0 z1 in the model's frame (angle 0): the wall over it */
    float wall_h;
    float trig[4];                      /* the trigger box, same frame */
    int trig_type;                      /* 4: item box (attr 0x2, prm0 its lid's object slot), 3: examine (planter, typewriter) */
    unsigned trig_attr;
    int use_ay;                         /* the player's ay using it, the model's ay 0 (0: from +z, 0x8000 from -z, 0xC000 from -x) */
    int hub;                            /* a co-op hub prop: 1 + HUB_PROP_* (hub_room.h), made only in the hub's room; 0 an extra */
} ExtraShape;
extern const ExtraShape extra_shapes[];
extern const int extra_shape_n;
int extras_n(void);
int extras_get(int i, Placement* p, unsigned* cases, const ExtraShape** shape);   /* 1: entry i, *cases the room cases (bits) */
int extras_get_line(const char* line, Placement* p, unsigned* cases, const ExtraShape** shape);   /* the same of a line */
int extras_hub_n(void);                 /* the co-op hub's props (docs/HUB.md 6.5): placements in its room, as extras */
int extras_hub_get(int i, Placement* p, unsigned* cases, const ExtraShape** shape);
void extras_rect(const Placement* p, const float* r, float* out);   /* model-frame rectangle -> world box (x0 x1 z0 z1) */
int extras_slanted(int ay);             /* more than 10 degrees off the axes */
unsigned extras_facing(int ay, int use_ay);   /* the trigger's attr direction bits: usable facing it from its use side */
void extras_room(void);                 /* game thread: the room was set up (enemyopt_glue.c enemy_room_finished) */
void extras_load(void);                 /* placer_frame: their models and texts, loaded when first needed */
int extras_draw(void);                  /* placer_draw: the extras of this room (count drawn) */
int extras_here(void);                  /* this room shows extras now */
int extras_covers(const Placement* p);  /* a --dev entry where an extra of the same type stands (not drawn twice) */

/* render thread (placer.c): <save dir>/dev_placements.ini */
int placer_load(const char* path);      /* entries read, -1 no file */
int placer_save(const char* path);      /* 0 ok */
int placer_format(char* buf, int cap);  /* the whole list in the file format; length */
int placer_parse_line(const char* line, Placement* out);   /* 1: an entry */
void placer_text_clean(char* t);        /* a location text as kept: no control characters or '"', at most PL_TEXT_LEN letters */

#ifdef __cplusplus
}
#endif
#endif
