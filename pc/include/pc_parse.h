/* Checked reading of files the port gets from the disc, the mods folder, HD packs and the import
   (pc/src/host/parse.c). Pure: pc/tests/test_parsers.c feeds them crafted bytes. Every count a file
   gives is bounded by the file's size and by a limit well above what real data has. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* [off, off + len) lies in a buffer of `size` bytes (by subtraction: no wrap-around) */
static inline int pc_range_ok(uint64_t off, uint64_t len, uint64_t size) { return off <= size && len <= size - off; }
/* *r = a * b, a + b; 0 if it does not fit 32 bits */
static inline int pc_mul_ok(uint32_t a, uint32_t b, uint32_t* r) { return !__builtin_mul_overflow(a, b, r); }
static inline int pc_add_ok(uint32_t a, uint32_t b, uint32_t* r) { return !__builtin_add_overflow(a, b, r); }
static inline uint32_t pc_rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint16_t pc_rd16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }

/* ---------------------------------------------------------------- PRS (decomp expand.c Expand)
   n source bytes into d (cap bytes): the output size, PC_PRS_BROKEN if the data runs past its end
   or copies from before the output's start, PC_PRS_FULL if the output does not fit. Reads and
   writes in Expand's order, so the room loader's in-place expansion (the packed copy at the top of
   the arena it expands into) behaves as before. */
#define PC_PRS_BROKEN (-1)
#define PC_PRS_FULL (-2)
#define PC_PRS_MAX (64u << 20)   /* pc_prs_expand's largest output (the game's room arena: 12 MB) */
int32_t pc_prs_decode(const uint8_t* s, uint32_t n, uint8_t* d, uint32_t cap);
/* the first bytes only: once the output is full, what it wrote (cap - 257 bytes at least), else as pc_prs_decode */
int32_t pc_prs_decode_head(const uint8_t* s, uint32_t n, uint8_t* d, uint32_t cap);
/* the same into *out (malloc'd, *cap bytes), grown as needed up to PC_PRS_MAX: the size, -1 if broken */
long pc_prs_expand(const unsigned char* s, long n, unsigned char** out, long* cap);
/* lax: a stream that stops at the data's end without the end mark gives what it expanded so far (the Russian fan
   translation's rooms, docs/LANGUAGES.md) */
long pc_prs_expand_ex(const unsigned char* s, long n, unsigned char** out, long* cap, int lax);
/* n bytes as a PRS stream of literals only (as the Brazilian Portuguese translation's rooms), with the end mark, into out
   (PC_PRS_PACKED(n) bytes): its size */
#define PC_PRS_PACKED(n) ((n) + (n) / 8 + 4)
uint32_t pc_prs_pack_literals(const uint8_t* s, uint32_t n, uint8_t* out);

/* ---------------------------------------------------------------- AFS archives (adx.c, import ob2.c)
   Header (8 bytes): "AFS", u32 count; then count x (u32 offset, u32 size). */
#define PC_AFS_MAX 65536u        /* entries (the largest archive of the game has 525, of Outbreak 1087) */
/* the entry count of the archive of `size` bytes whose first 8 bytes are h; -1 if it is not AFS,
   its count is above PC_AFS_MAX or its table does not fit the archive */
int pc_afs_count(const uint8_t* h, uint64_t size);
/* entry i of the table t (8 + 8 * count bytes, as read from the archive start): 0 if it does not
   lie inside the archive */
int pc_afs_entry(const uint8_t* t, uint32_t i, uint64_t size, uint32_t* off, uint32_t* len);

/* ---------------------------------------------------------------- .cvxm (pc/src/import/impmodel.h)
   Everything pc/glue/actor_glue.c relocates, realizes, uploads, draws and skins checked against the
   file: the header, the one MLB of the chunk list (objects, their links forward only, the model,
   the vertex chunk of nv x 32 bytes, the polygon chunks with every strip index, the texture list),
   the TIM2 chunks of the texture block and the skin array. */
typedef struct PcCvxm {
    uint32_t vtx;       /* file offset of the vertex chunk's first vertex (imp_skin writes nv x 32 bytes there) */
    uint32_t skin;      /* of the skin array (nv entries) */
    uint32_t nv;
    uint32_t end;       /* where what the game reads ends (the texture block's end mark); the skin, read by imp_skin
                           only, lies after it in the files of impmodel.c */
    uint32_t morph, nmorph; /* version 5: the blink's vertex offsets (CvxmMorph, by vertex), 0 none */
    uint32_t hand;          /* version 6: per vertex its hand pose (impmodel.h IMP_HAND_*), 0 none */
} PcCvxm;
#define PC_CVXM_NODES 64          /* objects (impmodel.c CV_MAX; the rig's NODES) */
#define PC_CVXM_VERTS 12288       /* vertices (impmodel.h CVXM_VERTS, pc_prelude.h PC_VERTEX_ENTRIES) */
#define PC_CVXM_TEX 16            /* textures (IMP_TEX) */
int pc_cvxm_check(const uint8_t* f, uint32_t n, PcCvxm* out, char* why, int wn);

/* ---------------------------------------------------------------- HD textures (hdpack.c)
   Limits per replacement (docs/HD_PACK.md): at most 8192 x 8192 (8x the PS2's largest texture,
   1024 x 1024) and 384 MB in memory (a DDS file as read: an uncompressed 8192 x 8192 with all its
   mipmaps is 341 MB; a PNG decoded to RGBA, 256 MB at 8192 x 8192). */
#define PC_HD_MAX_DIM 8192u
#define PC_HD_MAX_BYTES (384ull << 20)
typedef struct PcDds { uint32_t w, h, mips, off, dxgi, block, bgra; } PcDds;
/* the header of a DDS file of n bytes (d: its first `avail` bytes, 148 suffice): 0 if it is not one
   of the formats used, too large, declares more mipmap levels than its size has or its first level
   does not fit */
int pc_dds_parse(const uint8_t* d, size_t avail, uint64_t n, PcDds* x);
/* bytes of mipmap level k */
uint64_t pc_dds_level(const PcDds* x, uint32_t k);
/* a PNG's dimensions from its IHDR (the first 24 bytes); 0 if it is not a PNG */
int pc_png_size(const uint8_t* d, size_t n, uint32_t* w, uint32_t* h);

/* ---------------------------------------------------------------- BioRand start kit (biorand_glue.c)
   The C7/C9 actions (PlItemChangeM, PlItemTamaSet: 4 bytes each) of the "ev_flg 1 clear" blocks of
   room 0/0's entry script, d: the expanded room file (n bytes). at[]: their offsets, at most max.
   Returns their count; -1 if the script is cut off, an instruction's operands are incomplete or a
   block holds an action with an item id >= 156 or a count above 999 (nothing is applied then).
   insn: the script instructions' lengths (net/coop_proto.c coop_insn_len_raw). */
#define PC_KIT_MAX 256
int pc_startkit_scan(const uint8_t* d, uint32_t n, uint32_t* at, int max, int (*insn)(const uint8_t*));

/* ---------------------------------------------------------------- message tables (decomp message.c)
   u32 count, count u32 offsets (from the table's start) of u16 texts ending in 0xFFFF. 0xFF02 (wait) and 0xFF03 (an
   item's name) take an operand, which can be 0xFFFF (0xFF03 0xFFFF: the current item's name, "Take the ...?"): it is
   not the end. A text shows at most 16 choices (0xFF04: the game keeps 16 places, sys->mes_sps). */
/* the length in u16 (with the end) of the text at t, within max u16; 0 if it does not end there or has more choices */
uint32_t pc_mes_len(const uint8_t* t, uint32_t max);
/* the length of message i of the table t (size bytes) within its place (up to the next message's start); 0 if it is
   not whole there (a language import before the 0xFF03 0xFFFF fix cut the text at that operand) */
uint32_t pc_mes_at(const uint8_t* t, uint32_t size, uint32_t i);

/* ---------------------------------------------------------------- a language's pictures (lang_glue.c, docs/LANGUAGES.md)
   A language's file l (nl bytes) against the disc's d (nd bytes), texture by texture: the TIM2 files in both (raw, or
   a PVP chunk's payload), the k-th of l paired with the k-th of d (the same count, the same geometry). A texture is read
   from the disc when it shows the same picture (every pixel within 8 of the disc's colour, 16 of its alpha: a
   re-encode, no writing changed), or, with all, whenever it pairs (but the textures of keep, a bit mask by index: the
   fonts); never when that changes a palette bank (the PLI chunk before it) that a texture staying the language's
   draws with, nor when it changes one of hold (banks 0..127, NULL none: the banks of another file's textures staying
   the language's, the font's): with all, its picture and other palettes are still the disc's, the palettes that go
   to hold's banks the language's. A paired texture staying the language's still gets the disc's global index (Gindex
   bits 0..23, a 3-byte part; its bank bits stay): the game finds textures by it (SearchNumber, and the texture heap's
   compaction moves every entry of a global index: Ps2ReplaceTexAddr), and the European discs number theirs otherwise
   (their flag pages had the US index of other effect textures: shots drew the flags' letters).
   out: the parts to read from the disc (offset in l, offset in d, length). Returns their count. */
typedef struct PcPart { uint32_t off, disc, len; } PcPart;
#define PC_PARTS_MAX 64
int pc_lang_parts(const uint8_t* l, uint32_t nl, const uint8_t* d, uint32_t nd, uint64_t keep, int all, const uint64_t* hold, PcPart* out, int max);
/* the palette banks (0..127) the textures of keep (a bit mask by index, as above) of the file l draw with */
void pc_lang_banks(const uint8_t* l, uint32_t nl, uint64_t keep, uint64_t* banks);

/* ---------------------------------------------------------------- a room's item models ("Show Randomized Item Models")
   d: an expanded room file (n bytes, docs/modding/ROOM_FORMAT.md). Per item record (at most max): its id, its MLB
   (from its model table entry to the next entry of the table or hed02) and the texture list room.c bhSetRoom uploads
   for it (the table entry its id owns, replaying the order: room model, enemy parts, object ids, item ids; to the next
   entry or the file's end; tlen 0: none). Returns the count, -1 if the tables are not inside the file. */
typedef struct PcRoomItem { uint16_t id; uint32_t moff, mlen, toff, tlen; } PcRoomItem;
int pc_room_items(const uint8_t* d, uint32_t n, PcRoomItem* out, int max);

/* ---------------------------------------------------------------- room files (decomp room.c, docs/modding/ROOM_FORMAT.md)
   d: an expanded room file (n bytes), before room.c bhSetRoom reads it. Everything the loader (bhSetRoom,
   bhFinishRoom and what they call: the models' and motions' relocation, the skin conversion, the texture uploads)
   takes from the file as an offset, a count or an index is checked: the header's sections, the room block's record
   arrays and their counts, the cameras' areas, the messages, the ids and links of the records, the model table (chunk
   models: object trees, vertex and polygon chunks with every strip index and texture id), the skin data, the motion
   sets with their key arrays, the scripts' table, and the texture table as the loader replays it (each list's chunks,
   palettes and pictures). Not checked: what the scripts do (their operands index the records), the face and mouth
   data, a motion against the model it later plays on. 0 with the reason in why. */
#define PC_ROOM_VERTS 12288       /* the vertex work buffer (pc_prelude.h PC_VERTEX_ENTRIES) */
typedef struct PcRoom {
    uint32_t eftex;   /* textures its effects load into sys->ef_tex[450], after the game's own */
    int old;          /* a version below 1.72: the game shows its version screen and reads nothing else of it */
    uint32_t cut;     /* refused for a list with more textures than its model has entries: the first such picture's chunk (else 0) */
} PcRoom;
int pc_room_check(const uint8_t* d, uint32_t n, PcRoom* out, char* why, int wn);
/* the same, but a list with more textures than its model has entries ends before the first one too many (written into d):
   no polygon can name those, and the loader would write their entries behind the list. One room of the Japanese disc
   (SLPM-65022, which the desktop builds start too) has such a list */
int pc_room_fit(uint8_t* d, uint32_t n, PcRoom* out, char* why, int wn);

#ifdef __cplusplus
}
#endif
