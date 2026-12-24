/* The cutscene cast randomizer (docs/ACTORS.md "Cutscene cast"): which room records are the story
   characters and which "You appear as" model each one is drawn as during cutscenes. Pure functions
   over the catalogue (actors.c), so ctest "cast" checks the picks; the game side (drawing, loading,
   the hand pieces, faces) is pc/glue/cast_glue.c. Visual only: records, scripts and logic are never
   touched. */
#ifndef RECVX_CAST_H
#define RECVX_CAST_H
#include "actors.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define CAST_CHARACTERS 7   /* Claire, Chris, Steve, Wesker, Alfred, Alexia, Rodrigo (not the man in the hazmat suit: his mouth does not move) */
#define CAST_CREATURES 4    /* then the creatures cast as characters of their own (cast_creature): Nosferatu, the Tyrant, the Hunter, Steve's father */
#define CAST_ALL (CAST_CHARACTERS + CAST_CREATURES)

/* the story character (0..7) a record of type id, model version ver is, -1: none (Alfred's and
   Alexia's boss types, props, enemies) */
int cast_character(int id, int ver);
/* the creature (CAST_CHARACTERS..CAST_ALL - 1) record rec of type id in room file room is, -1 none: only the records that
   exist just for a cutscene (docs/ACTORS.md "Creatures"), never an enemy that is fought */
int cast_creature(int room, int rec, int id);
/* the zombies only cutscenes show (docs/ACTORS.md "Scene zombies"): 1 for record rec (type id) of room file room. They
   are cast as CAST_CROWD (after the creatures, outside cast_model's turn), each zombie look a kind of its own */
int cast_scene_zombie(int room, int rec, int id);
#define CAST_CROWD CAST_ALL
/* the name of character or creature c ("Rodrigo", "Nosferatu", CAST_CROWD "Zombie") */
const char* cast_name(int c);
/* how a record of story character c (cast_character) is drawn while character ply (sys->ply_id & 3: 0 Claire, 1 Chris,
   2 Steve, 3 Wesker; -1 none) is played, pending (the one a story switch the script has set makes played, -1) is about
   to be and partner (co-op: the partner's, -1) is: Claire and Chris are never cast: the one played is the game's double
   (its look: "Character Model", actor_glue.c actor_doubles), the other one gets the player's look for that character
   in a cast slot (CAST_LOOK). Steve and Wesker played (or about to be, or the partner's) are the game's doubles;
   everyone else is cast (CAST_PICK), the creatures too. */
enum { CAST_OWN, CAST_LOOK, CAST_PICK };
int cast_role(int c, int ply, int pending, int partner);
/* A hand piece the room script links to a record's (or the player's) hand node, of `nodes` nodes, its root node with a
   mesh of radius root_r (0: none) and children or not, on a model whose hand there is (own, actor_glue.c
   actor_own_hand) 1 its own, 2 missing, 0 none (a cutscene model: the unarmed pieces of another character): hidden while
   the record is drawn as the model (cast_glue.c hands_hide)? 1: every node of a one-node piece (the hand alone); 2: the
   root alone (the hand: the prop below it stays in the model's hand); 0: kept (a prop in the hand's own mesh, a root
   larger than a hand, or a model without that hand of its own: the hand holds the prop) */
int cast_piece_hide(int own, int nodes, float root_r, int root_child);
/* the models a character may be drawn as (all: 0 "Cutscene models", 1 "All models", 2 "Custom": the "All models"
   entries whose bit in off is clear; imports: the imported models 0..imports-1 too), as actor indices (catalogue
   entries, ACTOR_PART + 4 Claire's second costume (the other player files have no face mask: their characters' cutscene
   models stand for them), imports ACTOR_MODELS + k, CAST_ZOMBIES for every zombie look together); the count */
int cast_pool(int all, int imports, int* out, int max, const unsigned char* off);
#define CAST_ZOMBIES 10100   /* cast_pool's one entry for all the zombie looks ("All models"); past ACTOR_PART + 9 */
/* "Enemy Models" (EnemyOpts.cast_enemy; docs/ACTORS.md "Enemy models"): what the creatures (cast_creature) and the scene
   zombies (cast_scene_zombie) are drawn as. SAME: as before it, the creatures from the characters' pool (Model Selection),
   the scene zombies from its monsters; ALL: both from the monsters of "All models" and the zombie looks (the
   enemies' list's monsters, list 2 below); CUSTOM: the checked ones of that list, its characters too (EnemyOpts.cast_enemy_off);
   OFF: themselves */
enum { CAST_ENEMY_SAME, CAST_ENEMY_ALL, CAST_ENEMY_CUSTOM, CAST_ENEMY_OFF };
#define CAST_ENEMY_BYTES 4   /* EnemyOpts.cast_enemy_off: a bit per entry of the enemies' list (17 now: test_cast checks it fits) */

/* "Custom" (docs/ACTORS.md "Cutscene cast"): a bit per "All models" entry, by its position in cast_pool(1, every
   import): the built-in entries, then import k. Set: not checked (so a new import starts checked). "Randomize
   Character Model" has a "Custom" list of its own (list 1 below; cast_appear_off): its "All models" entries, the same way;
   so has "Enemy Models" (list 2; EnemyOpts.cast_enemy_off): the monsters and the zombies' entry, then the characters of
   the cast's list (their cutscene models, Claire's second costume), no imports. */
#define CAST_CUSTOM_MAX (5 + ACTOR_MODELS + 1 + ACTOR_IMPORT_MAX)
#define CAST_OFF_BYTES ((CAST_CUSTOM_MAX + 7) / 8)
extern unsigned char cast_off[CAST_OFF_BYTES];   /* ours (recvx.ini cast_custom_off; co-op: the host's go to the guest) */
extern unsigned char cast_appear_off[CAST_OFF_BYTES];   /* "Randomize Character Model"'s (recvx.ini appear_custom_off; never sent) */
static inline int cast_off_at(const unsigned char* off, int j) { return off && j >= 0 && j < CAST_CUSTOM_MAX && ((off[j >> 3] >> (j & 7)) & 1); }
static inline void cast_off_put(unsigned char* off, int j, int v) { if (j >= 0 && j < CAST_CUSTOM_MAX) off[j >> 3] = (unsigned char)((off[j >> 3] & ~(1 << (j & 7))) | (!!v << (j & 7))); }
/* the "All models" entries in the menus' order (the "You appear as" list's, the zombies' entry where their looks
   start; Claire's, Chris's, Steve's and Wesker's cutscene models, its last, first): each one's position (the bit) and
   model; the count. list: 0 the cast's list, 1 "Randomize Character Model"'s (as cast_appear_pick's pool), 2 "Enemy
   Models"'. imports: as cast_pool's (list 2: none) */
int cast_custom_list(int list, int imports, short* pos, int* model, int max);
/* how entry m is shown (its name; the list's group) and its key in recvx.ini (a name; an import: "import:" its folder) */
const char* cast_entry_name(int m);
const char* cast_entry_group(int m);
const char* cast_entry_key(int m, char* buf, int n);
/* recvx.ini: the entry of key unchecked in list's bits off (cast_off, cast_appear_off, EnemyOpts.cast_enemy_off; imports:
   those listed now), 0 unknown (ignored); every unchecked one's line */
int  cast_off_key(int list, unsigned char* off, const char* key);
void cast_off_write(int list, const unsigned char* off, void (*line)(const char* key, void* ud), void* ud);
/* the cast's list as it starts (recvx.ini without cast_custom_set: config.c): only the models with voice lines checked
   (voice_model_chr: every look of Claire, Chris, Steve, Wesker, Alfred, Alexia and Rodrigo); the zombies, the creatures,
   the characters without lines and the imports listed now unchecked */
void cast_off_default(void);
/* the enemies' list as it starts (recvx.ini without enemy_custom_set: config.c): its characters unchecked in eoff, the
   monsters as they are */
void cast_enemy_default(unsigned char* eoff);
/* the checked ones of list (bits off; imports: as cast_pool's) and its length */
int  cast_custom_count(int list, const unsigned char* off, int imports, int* total);
/* the zombie look (catalogue entry) character c gets when it draws the zombie entry: from (seed, scene, c) */
int cast_zombie_look(unsigned seed, unsigned scene, int c);
/* What character c (a creature too) is drawn as: the actor index, -1 none. scene: 0 for "Fixed per character" (the
   same in every room), else the room file + 1 ("Random per cutscene"). The characters but Claire and Chris (-1: never cast),
   then the creatures, are assigned at once from a shuffle of the pool seeded by (seed, scene), each in turn the next model
   not taken and not its own: different characters get different models while the pool has enough. */
int cast_model(unsigned seed, unsigned scene, int c, int all, int imports, const unsigned char* off, int enemy, const unsigned char* eoff);   /* off: cast_pool's;
   enemy, eoff: "Enemy Models" (CAST_ENEMY_*, its list's bits): other than SAME the creatures take their turn over a shuffle of
   its pool instead, after the characters' (who then have their pool to themselves) */
/* What a scene zombie of type id, model version ver is drawn as (actor index, -1 none): a creature of "All models" (the
   Tyrant, a Bandersnatch, ...) or another zombie look, whatever all is ("Custom": the checked ones of those; never an
   import). One per look (the kind) and (seed, scene); the looks of a scene in turn over a shuffle, so they differ while
   the pool has enough. */
int cast_crowd_model(unsigned seed, unsigned scene, int id, int ver, int all, const unsigned char* off, int enemy, const unsigned char* eoff);   /* (enemy
   other than SAME: its pool instead of the Model Selection's) */
/* identity of the imported models list (names, groups, order): co-op uses them only when both sides
   have the same; 0 with none */
unsigned cast_import_id(void);
struct EnemyOpts;
int cast_imports_now(const struct EnemyOpts* o);   /* cast_glue.c: the imports count the cast's pools take now (0: no game checked, or a co-op
                                                      partner with other imports or other games checked) */
/* the imported games' check boxes (cast_list.c; the lists' rows above their entries, the look picker's, GAME SETUP > CHARACTERS'
   SV_GAME_*, IMPORT's "Show in Model Lists": one setting, actors.h g_import_hidden, ini import_<key>_shown, unchecked at first):
   the games with models in the lists' order (Umbrella Chronicles, Outbreak File 2, Code: Veronica (Dreamcast); import.h sources
   into src, at most 3; the count), a game's name (English, tr), checked, check it (saved, logged), its row drawn, the help line */
enum { CAST_GAMES = 4 };                 /* cast_list_games' most: src has room for them all */
int cast_list_games(int* src);
const char* cast_list_game_name(int s);
int cast_list_game_on(int s);
void cast_list_game_set(int s, int on);
void cast_list_game_draw(float x0, float right, float y, float h, float sc, int s, int sel, int first);
const char* cast_list_game_help(void);
/* "Randomize Played as" (BioRand, docs/BIORAND_INGAME.md S5a): the "You appear as" chr of character c (0 Claire,
   1 Chris, 2 Steve in his section of Claire's part) for BioRand seed number seed, from it alone: an entry of the pool
   all ("Model Selection": 0 the cutscene models but Claire's and Chris's, 1 "All models" with Steve's and Wesker's
   player files too, 2 "Custom": those of 1 whose bit in off is clear; zombies one entry, then a look of them; imports
   0..imports-1 too); the three characters' entries differ while the pool has three. Claire's is the one look of the
   versions before. 0: none (an empty "Custom" pool). */
int cast_appear_pick(unsigned seed, int all, int imports, const unsigned char* off, int c);

/* "Randomize Voice Lines" (voices.c; docs/ACTORS.md "Voice lines"): a role shown as another story character's model
   says random lines of that character, with their mouth movements. The catalogue: every cutscene line a LipSet gives
   to a story character, per character, from the room files (voice_scan_room on the teleport list's thread, then
   voice_scan_done; read-only after that). insn: the script instructions' lengths (net/coop_proto.c coop_insn_len_raw). */
/* The voice characters (VoiceLine.chr): the cast's 7 (cast_character), then those of the imported voice lines (Umbrella
   Chronicles: docs/IMPORT_UMBRELLA.md "Voice lines"), ids kept for Outbreak's survivors (no lines yet), those of The Darkside
   Chronicles (docs/IMPORT_DARKSIDE.md "Voice lines"; Ada's both games'), then the pools of the imported lines of the cast's
   characters, Chris and Wesker (both games), Claire, Steve, Alfred and Alexia (Darkside): never mixed with their own; an
   imported model of theirs says those, voice_model_chr. VOICE_NAMED: the names the voice tool's curation knows
   (pc/tools/voice_curation.py), in this order. */
enum { VOICE_JILL = CAST_CHARACTERS, VOICE_REBECCA, VOICE_BILLY, VOICE_CARLOS, VOICE_RICHARD, VOICE_ADA, VOICE_HUNK,
       VOICE_KEVIN, VOICE_MARK, VOICE_JIM, VOICE_GEORGE, VOICE_DAVID, VOICE_ALYSSA, VOICE_YOKO, VOICE_CINDY,
       VOICE_LEON, VOICE_KRAUSER, VOICE_SHERRY, VOICE_ANNETTE, VOICE_MANUELA, VOICE_JAVIER, VOICE_MARVIN,
       VOICE_NAMED, VOICE_UC_CHRIS = VOICE_NAMED, VOICE_UC_WESKER, VOICE_IMP_CLAIRE, VOICE_IMP_STEVE, VOICE_IMP_ALFRED, VOICE_IMP_ALEXIA,
       VOICE_CHARACTERS };
#define VOICE_DISC_UC 3    /* VoiceLine.disc of an imported Umbrella Chronicles line: <import dir>/umbrella/voice/<vid>.adx */
#define VOICE_DISC_DSC 4   /* ... of an imported Darkside Chronicles line: <import dir>/darkside/voice/<vid>.adx */
const char* voice_name(int c);   /* "Jill"; the cast's: cast_name; the imported pools: "Chris", "Wesker", "Claire", ... */
int voice_base(int c);           /* the cast character c's pool stands in for (VOICE_UC_CHRIS: Chris), else c */
int voice_twin(int c);           /* the other Ashford twin (Alfred 4, Alexia 5), -1 none: a line checked by hand as one's, said where
   only the other is (Alfred dressed as Alexia in RM_2030; Alexia's look on Alfred's record type 96 in 3230, 3240, 6060), is said
   by the VoiceOn's record of the twin (voice_room_lines, pc_voice_on) */
/* voices.txt of an import (disc VOICE_DISC_UC, VOICE_DISC_DSC; import.c import_registry_load; NULL: none): its lines whose
   speaker is known (sure, by the scenario, guessed; or checked by hand, voice_curated(disc, n)) join the catalogue at its next
   build. voice_import_hash: of the texts, 0 none (the catalogue's and co-op's keys; with Umbrella Chronicles' alone its text's
   as before); voice_import_count: the imports' lines of character c by the guesses */
void voice_import_load(int disc, const char* text);
unsigned voice_import_hash(void);
int voice_import_count(int c);
typedef struct VoiceLine {
    unsigned short room, vid;   /* the room file it is said in (VOICE_NO_ROOM: a line checked by hand no script says, or imported); its file in the disc's voice archive */
    unsigned char disc, chr;    /* 1 VOICE1.AFS (stages 0..5), 2 VOICE2.AFS, VOICE_DISC_UC; the voice character */
    unsigned short lip_n;       /* its lip entry: pairs phoneme 0..5, time; 0xFF last (face.c bhSetLip); 0 none (a line checked by hand) */
    unsigned char grunt;        /* a grunt, gasp or short sound (checked by hand: VOICE_GRUNT) */
    const unsigned char* lip;
} VoiceLine;
#define VOICE_NO_ROOM 0xFFFF
/* the lines checked by hand (voice_curation.inc, made by pc/tools/voice_curation.py from the local voice tool's
   voice_curation.json; docs/ACTORS.md "Lines checked by hand"): the character (VOICE_CONFIRMED: who says it, -1 none/other;
   else the tool's guess, which counts for a VOICE_GRUNT only), flags, the next part of a group (lines said as one, 0xFFFF
   none; VOICE_PART: a part after the first) */
typedef struct { unsigned char disc; unsigned short vid; signed char chr; unsigned char flags; unsigned short next; } VoiceCurated;
enum { VOICE_CONFIRMED = 1, VOICE_EXCLUDE = 2, VOICE_GRUNT = 4, VOICE_PART = 8 };
const VoiceCurated* voice_curated(int disc, int vid);   /* NULL: not checked */
void voice_curation_use(const VoiceCurated* t);         /* (tests: another table, { 0 } last; NULL the built-in one) */
/* how long the disc's line vid plays in its scene, the VoiceOn at offset ofs in the room's script block (rom->evtp; the next line of
   the script cuts it there; a group's first part: until its last part's end), from the voice tool's script clock (the
   same file); -1 unknown (the file's length; a group's parts' together). *gap: the time until the next line (or StopVoice)
   starts, at most the length and VOICE_GRACE_MS (a line in its place must end by then), -1 unknown */
int voice_played_ms(int room, int ofs, int vid, int* gap);
/* the LipSet after a VoiceOn (p: the script after it; before another VoiceOn, End or EvtEnd, within 16 instructions):
   its lip entry, *rec its record; -1 none */
int voice_lipset(const unsigned char* p, int n, int (*insn)(const unsigned char*), int* rec);
/* ... or right before it: 1 when only LipStart and MessageSet lie between p (the end of a LipSet) and von (a VoiceOn): the
   two lines of the disc whose mouth starts first (Claire's cry behind the glass in RM_3130, one in RM_6051) */
int voice_lipset_before(const unsigned char* p, const unsigned char* von, int (*insn)(const unsigned char*));
int voice_model_chr(int m);   /* the voice character model m ("You appear as" actor index) speaks as, -1: none (no lines). An imported
   Umbrella Chronicles or Darkside Chronicles player model by its id: the cast's characters (Chris, Wesker; Claire, Steve, Alfred,
   Alexia) the pools of their imported lines while there are any, else their own; Jill, Rebecca, Billy, Carlos, Richard, Ada,
   HUNK, Leon, Krauser, Sherry, Annette, Manuela, Marvin theirs while there are any, else none */
/* a lip entry (pairs phoneme 0..5, time in 1/60 s; 0xFF last, as VoiceLine.lip) for a sound of n ticks of 1/30 s whose loudness
   per tick is lv (audio_adx_levels: 0..255 for 0..1/4 of full scale): the mouth shut in its pauses, wider the louder (the
   phonemes as loud as the scenes' lips show them); into out (max bytes); its length, 0 none */
int voice_lips_make(const unsigned char* lv, int n, unsigned char* out, int max);
void voice_scan_room(int room, const unsigned char* d, int n, int (*insn)(const unsigned char*));   /* an expanded room file */
void voice_scan_done(void);
/* every VoiceOn of an expanded room file in its scripts' order (scd0, scd1, the events; the --voice-plan export): the script
   (0 scd0, 1 scd1, 2 + k event k), its offset in the script block (rom->evtp), the line, the VoiceOn's kind, in an if/else
   block, and its speaker as pc_voice_on finds it (after the catalogue is read: voice_said_by): the record, -1 none; its
   character, -1 not a story character, -2 none of the cast (checked by hand), -3 its character checked by hand not in the
   room; the count (at most max) */
typedef struct { int script, ofs, disc, vid, kind, branch, sp, own; } VoiceOnAt;
int voice_room_lines(int room, const unsigned char* d, int n, int (*insn)(const unsigned char*), VoiceOnAt* out, int max);
int voice_count(int chr);     /* lines of character chr, -1: the catalogue is not read yet */
const VoiceLine* voice_line(int chr, int i);
/* the catalogue on disk (teleport.c voices_want: <save_dir>/voices.cache): voice_cat_hash, the scan's and the hand-checked
   table's part of the key; voice_cache_save, the one published now with the key (malloc'd, *size), NULL none;
   voice_cache_load, one that is whole and has the key published (1), else 0 (nothing changes) */
unsigned voice_cat_hash(void);
/* teleport.c (game thread): the catalogue for the room files the game loads now (BioRand's: biorand_next): the one
   published already, else voices.cache, else read on a thread of its own (cast_room; voices_frame: at the start, at the
   title, whenever the option is turned on or BioRand's choice or the imported lines change); 0: not now (a build runs, the disc not
   open yet) */
int voices_want(void);
void voices_frame(void);
/* teleport.c: fn on every room file the game loads now (the disc's, the mods folder's, BioRand's: biorand_next), expanded
   (head: only up to its scripts' end, as far as the voice scans read); the count, -1 the disc image cannot be read. voices_cat_key: the key of the catalogue published (the room files, the
   tables), 0 none or a new one being read */
int room_each(void (*fn)(int room, const unsigned char* d, int n, void* ud), void* ud, int head);
/* ... of the set with (br 1) or without BioRand's pack, only RM_<only> (-1 all); room_set_key: those files as a hash from h */
int room_each_of(int br, int only, void (*fn)(int room, const unsigned char* d, int n, void* ud), void* ud, int head);
unsigned room_set_key(int br, unsigned h);
unsigned voices_cat_key(void);
void voices_cache_path(char* p, size_t n, const char* name);   /* <save_dir>/name: voices.cache, voices.plan (cast_glue.c) */
/* cast_glue.c, recvx --voice-plan SEED --out PATH (host.c, headless, the disc open): the Randomize Voice Lines choices of every
   cutscene line as JSON, the plan the game plays (docs/ACTORS.md "Voice plan"); 0 written */
int voice_plan_export(int seed, const char* path);
unsigned char* voice_cache_save(unsigned key, size_t* size);
int voice_cache_load(const unsigned char* d, size_t n, unsigned key);
/* the lines said, the latest last (cast_glue.c plan_make: the voice plan's, in its story order): voice_said_add one (the oldest goes when full); voice_said_age, how many other
   lines of l's character were said since l, -1 not said */
#define VOICE_SAID_MAX 256
typedef struct { const VoiceLine* l[VOICE_SAID_MAX]; int n; } VoiceSaid;
void voice_said_add(VoiceSaid* s, const VoiceLine* l);
int voice_said_age(const VoiceSaid* s, const VoiceLine* l);
/* the line of character chr said in place of file vid of disc's archive in room file room for seed, a line of ms
   milliseconds (NULL: chr has none). The cooldown: a line comes back only after min(pool - 1, max(3, pool / 2)) other
   lines of the character (age, NULL: none said; voice_said_age; the pool: its lines of the kind asked for, spoken or
   grunts, with a length), so no line twice in a row and no A-B-A, and no line takes much more than 1 / (cooldown + 1) of
   a character's lines. In this order: 1. one that ends by max_ms (ms_of: a line's length, 0 unknown), not said yet, else
   out of the cooldown, the length a soft preference (the ones filling more of the ms the likelier: 1 + 5 r^2, r the
   part filled; a gasp or shout, under VOICE_SHORT_MS, a tenth of that in place of a line as long or longer); 2. not
   VOICE_PICK_FIT: one out of the cooldown that runs longer, the shorter the likelier ((max_ms / len)^2; cast_glue.c
   cuts it at the original's end); 3. the least recently said but the last (only a pool of one has none out of the
   cooldown: none); VOICE_PICK_FIT (a gasp) none of 1: the shortest out of the cooldown (cast_glue.c keeps it quiet).
   ms or max_ms 0: any, alike. grunts: VOICE_PICK_* (the lines checked by hand as grunts: none, only those, any), |
   VOICE_PICK_FIT */
#define VOICE_SHORT_MS 1200   /* gasps, grunts, shouts: the short sounds (cast_glue.c: a line this short gets one of them) */
enum { VOICE_PICK_SPOKEN, VOICE_PICK_GRUNTS, VOICE_PICK_ANY, VOICE_PICK_FIT = 4 };
const VoiceLine* voice_pick(unsigned seed, int room, int disc, int vid, int chr, int ms, int max_ms, int (*ms_of)(const VoiceLine*),
                            int (*age)(const VoiceLine*), int grunts);
/* What says file vid of disc's archive in room file room (ms its length, full a group's first part's all its parts', pl
   and gap voice_played_ms's, grunt: checked by hand as one) when its speaker is shown as character chr (cast_glue.c
   pc_voice_on, and the --voice-plan export): a line of chr's (voice_pick, for the time it plays, ending by the next line's
   start where that is measured, else within its whole length and VOICE_GRACE_MS more) or nothing. A longer one: faded out
   by the next line's start (measured) or cut where the time and grace end. The caller adds the line to the history. */
#define VOICE_GRACE_MS 1000   /* an inserted line ends at most this long after the original's end, else it is cut there */
#define VOICE_FADE_MS 267     /* ... fading out over 7 sound ticks + 1, a game frame each (ExecAdxFadeManager) */
enum { VOICE_CUT_NONE, VOICE_CUT_FADE, VOICE_CUT_GRACE };
typedef struct {
    const VoiceLine* l;   /* the line, NULL quiet (why) */
    const char* why;
    int fit, lms;         /* the time it plays in, the line's length (a group's all) */
    int grunts, cut;      /* the VOICE_PICK_* asked for; VOICE_CUT_*: faded out by stop (the next line), cut at stop (fit) */
    int stop;
} VoiceChoice;
VoiceChoice voice_choose(unsigned seed, int room, int disc, int vid, int chr, int ms, int full, int pl, int gap, int grunt,
                         int (*ms_of)(const VoiceLine*), int (*age)(const VoiceLine*));
/* ... with line l picked already (the voice plan's, cast_glue.c; NULL: quiet): its fit and cut as voice_choose's */
VoiceChoice voice_choose_as(const VoiceLine* l, int ms, int full, int pl, int gap, int grunt, int (*ms_of)(const VoiceLine*));
unsigned voice_played_hash(void);   /* the played lengths' table (voice_played_ms), for the voice plan's key */
/* "Talking Mouths" (ini voice_mouths, default 1; each screen's own): an inserted line in place of one without a LipSet
   moves the speaker's mouth with its lips, where the speaker is sure. voice_sure: in room file room, file vid's VoiceOn
   names record rec, no LipSet follows, and every line of that script with a LipSet moves the mouth of the record it
   names (its scripter put the speaker there); voice_sure_count: how many, -1 not read yet */
extern int g_voice_mouths;
int voice_sure(int room, int vid, int rec);
int voice_sure_count(void);
/* the record that says file vid in room file room, a line placed at the player (VoiceOn kind 0) without a LipSet: the one
   every kind-0 line of its script with a LipSet moves the mouth of; -1 none (such a line names no record) */
int voice_said_by(int room, int vid);
/* An enemy model (catalogue entry m: a zombie look, a creature) makes its own sounds in place of the line instead
   (docs/ACTORS.md "Voice lines"): the room file whose sound pack's enemy bank (SE bank 3) has them and their programs
   (prog: max >= 44), place alt 0, 1, 2 the next one to look in when the programs are not in that bank (a zombie: its
   look's moans in its room, any moans there, RM_0030's); the count, 0 none (not an enemy, or one without sounds). An imported
   monster of Umbrella Chronicles or The Darkside Chronicles makes the sounds of the game's monster like it (voices.c imp_monster:
   zombies a civilian zombie's, Hunter and Licker the Hunter's, Tyrants and Nemesis the Tyrant's, ...). */
int voice_creature(int m, int alt, int* room, unsigned char* prog, int max);
/* monsters.txt of an import (imp 0 Umbrella Chronicles, 1 Darkside; import.c import_registry_load; NULL: none): its monster
   sounds (<import dir>/<game>/monster/<n>.adx, their lengths) and the models' (key prefix: the files). voice_monster: an
   imported monster's own sounds (catalogue entry m), its import (*imp) and its files (out) with their lengths (len, ms), at most
   max; the count, 0 none (not an imported monster, or an import without them: voice_creature's stand-ins) */
void voice_monster_load(int imp, const char* text);
int voice_monster(int m, int* imp, int* out, int* len, int max);
/* the one sound made in place of file vid of disc's archive in room file room for seed, a line of ms milliseconds: of n
   sounds of len[i] ms, one of those that last at most max_ms, weighted as voice_pick's by how much of the ms they fill,
   else the shortest; ms or max_ms 0: any, alike; not last (the one before; -1 none) while another ends in time; -1: none
   (n 0) */
int voice_creature_pick(unsigned seed, int room, int disc, int vid, const int* len, int n, int ms, int max_ms, int last);
/* ... the few sounds made in place of such a line, in order (out, at most max; the count, 0 none): one for a line under
   VOICE_CR_LONG_MS (voice_creature_pick, max_ms ms + grace); for a longer one up to 3, VOICE_CR_GAP_MS apart, which
   together with the gaps take at most half the line (the first always; another never the one just before; the first
   not last either while another fits) */
#define VOICE_CR_LONG_MS 2400
#define VOICE_CR_GAP_MS 350
int voice_creature_plan(unsigned seed, int room, int disc, int vid, const int* len, int n, int ms, int grace, int last, int* out, int max);

#ifdef __cplusplus
}
#endif
#endif
