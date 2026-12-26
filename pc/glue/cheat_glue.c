/* F2 cheat menu: applied on the game thread once per frame (at the frame hand-off), so the
   game never sees its state change mid-frame. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/room.h"
#include "../../decomp/include/ps2/veronica/prog/player.h"
#include "../../decomp/include/ps2/veronica/prog/effect.h"
#include "../../decomp/include/ps2/veronica/prog/sub1.h"
#include "../../decomp/include/ps2/veronica/prog/pwksub.h"
#include "../../decomp/include/ps2/veronica/prog/item.h"
#include "../../decomp/include/ps2/veronica/prog/hitchk.h"
#include "../../decomp/include/ps2/veronica/prog/system.h"
#include "../../decomp/include/ps2/veronica/prog/sdfunc.h"
void bhSetMessage(int mes_typ, int mes_idx);   /* message.h (its macros.h clashes with this file's headers) */
#include "../src/host/cheat.h"
#include "../src/host/placer.h"
#include "../src/host/lang.h"
#include "../src/host/coop.h"
#include "../src/host/hub.h"
#include "../src/net/coop_proto.h"
#include "pc_rules.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CheatState g_cheat = { .give_count = 1 };

/* infinite ammo: every shot goes through bhCheckBullet/bhCountBullet (weapon.c), which then take
   the path of the game's own unlimited weapons (no count check, no decrement) */
int pc_inf_ammo(void) { return g_cheat.inf_ammo; }

/* test aid RECVX_TEST_READ_HOLD=n: each room file takes n more frames to read (system.c), as from the disc or
   while the PS2 waits for a pad's vibration to end (VibWait): rom stays cleared (bhInitRoom) that long */
int pc_test_read_hold(void)
{
    static int n = -1, k;
    if (n < 0) n = getenv("RECVX_TEST_READ_HOLD") ? atoi(getenv("RECVX_TEST_READ_HOLD")) : 0;
    if (++k <= n) return 1;
    k = 0;
    return 0;
}

/* noclip: player.c bhControlPlayer skips the enemy push (flg 0x8) and the wall check (0x10,
   which also does slopes) for the returned flags. Walking never changes the height otherwise
   (no gravity; height comes from the room's floor levels), so the player stays at its height.
   Mode 2 also moves up/down (pad_noclip_vertical) and keeps the floor number (triggers, walls
   per floor) in step. Turning noclip off after flying puts the player back on the floor level
   it took off from (the height levels say nothing about where there is ground, so a level
   between is no safer); walls push it out as usual - in the room it took off in (another room's
   level means nothing here: there it stays where it is). Only our player: co-op runs the partner
   through plp too. */
int pad_noclip_vertical(void);
int pc_in_play(const BH_PWORK* p, int scope);   /* reload_glue.c */
int pc_weapon_at_rest(void);                    /* knife_glue.c */
uint64_t gs_frame_count(void);
unsigned int pc_noclip(void)
{
    static int flew, base, room;   /* base: floor number at take-off, in that room */
    int mode = g_cheat.noclip, v;
    if (plp != &ply || pc_hub_on()) return 0;   /* (the co-op hub: no noclip, HUB.md 5.2b) */
    if (mode == 2 && plp->mode0 == 1 && (v = pad_noclip_vertical())) {
        if (!flew) { flew = 1; base = plp->flr_no; room = coop_room_key(); }
        plp->py += v;   /* a unit per frame; the player is about 17 tall */
        bhSetFloorNum(plp);
    }
    if (!mode && flew) {
        if (room == coop_room_key()) {
            plp->py = rom->grand[base + 2];
            bhSetFloorNum(plp);
        }
        flew = 0;
    }
    return mode ? 0x18 : 0;
}

/* Unlock all: the game opens a lock in one of two ways, both kept, with the key taken as carried only there.
   - A use spot is a floor record of type 0 listing up to four items (prm0..3): standing in it, the item screen's
     Use (sub1.c ItemUse/Use_05) sets sb_id and cb_flg 0x400, and the room script, which runs on in the item
     screen (st_flg 0x8), tests "on floor N, item X used" and plays the unlock. Here the examine press in such a
     spot uses the spot's key item instead (pc_unlock_examine): the next scd1 sees exactly that state. When the
     script does nothing with it (a spot already done), the press examines as usual, one frame later.
   - A door with a question ("Will you use the Silver Key?") is chosen by the script's PlItemCheck: scd0 sets
     the door's message by it, scd1 opens the door on "Yes" when it still holds. pc_unlock_held passes such a
     check for a key item (itemdata type 0x40: no weapon, ammo, herb, ribbon or lighter) that has a use spot in
     this room, as pc_rules.h pc_unlock_rule says.
   No item is added; the scripts' PlItemLost/PlItemLostEx of a key the player does not have find nothing. */
void host_log(const char* fmt, ...);
int Event_exec(unsigned int task_level, unsigned int evt_id);   /* event.c */
static int key_item(int id) { return id > 0 && id < 156 && (itemdata[id].type & 0x40); }
static int carried(int id)
{
    for (int c = sys->ply_id * 16 + 1; c < sys->ply_id * 16 + 12; c++)   /* as bhPlItemCheck */
        if ((unsigned char)(sys->itm[c] >> 16) == id) return 1;
    return 0;
}

static int has_spot(int item)
{
    for (int i = 0; i < rom->flr_n; i++) {
        const ATR_WORK* z = &rom->flrp[i];
        if (z->type == 0 && (z->prm0 == item || z->prm1 == item || z->prm2 == item || z->prm3 == item)) return 1;
    }
    return 0;
}

/* Switched in a room, the cheat changes at once what the entry script (scd0) decided by such a check,
   instead of at the next entry: the check's block (the IfelCk it is a test of) is noted as scd0 runs
   it, with what its parts write. Blocks whose then-part and optional else part only set rm_flg bits
   and the room's trigger and floor records (EtcAtariSet(2), FlrAtariSet(2)) qualify: the door's
   message and the bit scd1 asks for before it opens the door. Nothing else of scd0 runs again
   (enemies, items, cutscenes, music). On a switch the block's tests are evaluated again (the game's
   own handlers, in place); when they now choose the other part, its writes are made, and what only
   the part taken before wrote goes back to the value from before the block. A block whose records
   changed since (its door was opened meanwhile) is left as it is. */
#define SITES 16
#define SITE_W 12
enum { W_RM, W_ETC, W_ETC_ON, W_FLR, W_FLR_ON };
typedef struct { unsigned int attr, prm; unsigned char type; } Val;
typedef struct {
    unsigned int ifel, then0, els, end;   /* offsets in the event block: IfelCk, its then-part, the else part (0: none), the end */
    int part, n;                          /* the part that ran last (1 then, 0 else; -1: left alone) */
    struct { unsigned char kind, ix, set[2]; Val pre, val[2]; } w[SITE_W];
} Site;
static Site site[SITES];
static int nsite, recording, evaluating, unlock_applied;

extern unsigned char* bhScePtr;   /* event.c */
extern unsigned int* G_Sp;
extern int bhIfelFlg;
extern unsigned int (*bhScenarioJmpT[256])();

static void note_site(int item);
int pc_unlock_held(int item)
{
    const unsigned int* t = (const unsigned int*)rom->evtp;
    int part, ok;
    if (!key_item(item) || pc_hub_on()) return 0;   /* (the co-op hub: no unlocking, HUB.md 5.2b) */
    part = pc_script_part(t, (unsigned int)(bhScePtr - (const unsigned char*)t));
    ok = pc_unlock_rule(1, part, *bhScePtr, sys->stg_no, sys->rom_no, has_spot(item));
    if (ok && part == 0 && recording && !evaluating) note_site(item);
    return ok && g_cheat.unlock;
}

static ATR_WORK* atr(int kind, int ix)
{
    int etc = kind == W_ETC || kind == W_ETC_ON;
    if (kind == W_RM || ix >= (etc ? rom->etc_n : rom->flr_n)) return NULL;
    return etc ? &rom->etcp[ix] : &rom->flrp[ix];
}
static Val get(int kind, int ix)
{
    ATR_WORK* a = atr(kind, ix);
    Val v = { 0, 0, 0 };
    if (kind == W_RM) v.attr = sys->rm_flg >> (31 - ix) & 1;
    else if (kind == W_ETC_ON || kind == W_FLR_ON) v.attr = a->flg & 1;
    else { v.attr = a->attr; v.type = a->type; v.prm = a->prm0 | a->prm1 << 8 | a->prm2 << 16 | (unsigned int)a->prm3 << 24; }
    return v;
}
static void put(int kind, int ix, Val v)
{
    ATR_WORK* a = atr(kind, ix);
    if (kind == W_RM) sys->rm_flg = (sys->rm_flg & ~(0x80000000u >> ix)) | v.attr << (31 - ix);
    else if (kind == W_ETC_ON || kind == W_FLR_ON) a->flg = (a->flg & ~1) | v.attr;
    else { a->attr = v.attr; a->type = v.type; a->prm0 = v.prm; a->prm1 = v.prm >> 8; a->prm2 = v.prm >> 16; a->prm3 = v.prm >> 24; }
}
static int same(Val a, Val b) { return a.attr == b.attr && a.prm == b.prm && a.type == b.type; }

/* what part k (1 then, 0 else) of s writes from d + o to d + e; 0: an instruction that does not qualify */
static int parse_part(Site* s, const unsigned char* d, unsigned int o, unsigned int e, int k)
{
    while (o < e) {
        const unsigned char* p = d + o;
        int len = coop_insn_len_raw(p), kind, ix, j;
        Val v = { 0, 0, 0 };
        if (len <= 0 || o + len > e) return 0;
        switch (p[0]) {
        case 5:   /* Set rm_flg bit: set (0) or clear (1) */
            if (p[1] != 4 || (p[2] | p[3] << 8) > 31 || p[5] > 1) return 0;
            kind = W_RM; ix = p[2]; v.attr = !p[5];
            break;
        case 11: case 12:   /* EtcAtariSet, FlrAtariSet: on (0) or off */
            kind = p[0] == 11 ? W_ETC_ON : W_FLR_ON; ix = p[1]; v.attr = !p[2];
            break;
        case 37: case 124: {   /* EtcAtariSet2, FlrAtariSet2: type, attr, prm */
            AtrSet a;
            coop_atr_set(p, &a);
            kind = p[0] == 37 ? W_ETC : W_FLR; ix = a.ix;
            v.attr = a.attr; v.type = a.type; v.prm = a.prm[0] | a.prm[1] << 8 | a.prm[2] << 16 | (unsigned int)a.prm[3] << 24;
            break;
        }
        default: return 0;
        }
        if (kind != W_RM && !atr(kind, ix)) return 0;
        for (j = 0; j < s->n && (s->w[j].kind != kind || s->w[j].ix != ix); j++) {}
        if (j == s->n) {
            if (s->n == SITE_W) return 0;
            s->n++;
            s->w[j].kind = kind; s->w[j].ix = ix;
            s->w[j].pre = get(kind, ix);   /* (as before the block: noted at its tests) */
        }
        s->w[j].set[k] = 1;
        s->w[j].val[k] = v;
        o += len;
    }
    return 1;
}

/* the block's tests hold now */
static int tests_hold(const Site* s)
{
    unsigned char *keep = bhScePtr, *d = (unsigned char*)rom->evtp;
    unsigned int* sp = G_Sp;
    int fl = bhIfelFlg, ok = 1;
    evaluating = 1;
    for (bhScePtr = d + s->ifel + 2; ok && bhScePtr < d + s->then0;) ok = bhScenarioJmpT[*bhScePtr]() != 0;
    evaluating = 0;
    bhScePtr = keep; G_Sp = sp; bhIfelFlg = fl;
    return ok;
}

/* scd0's check of `item` at bhScePtr - 2 (pc_unlock_held): its block. IfelCk n at o jumps to o + 2 + n when a
   test fails (G_Sp - 1): behind its Endif, or into the else part behind an ElseCk m, which ends m further */
static void note_site(int item)
{
    unsigned char* d = (unsigned char*)rom->evtp;
    unsigned int q = (unsigned int)(bhScePtr - 2 - d), f = (unsigned int)((unsigned char*)(G_Sp - 1) - d), o, p;
    Site* s = &site[nsite];
    int i;
    if (nsite == SITES || f <= q + 2 || f - q > 0x200) return;
    for (i = 0; i < nsite; i++)
        if (site[i].ifel < q && site[i].then0 > q) return;   /* (the block's second check) */
    for (o = q; o >= 2 && o + 64 > q; o--) {   /* its IfelCk: tests only from there to the check */
        if (d[o - 2] != 1 || o + d[o - 1] != f) continue;
        for (p = o; p < q && coop_op_cond(d[p]) && coop_insn_len_raw(d + p) > 0; p += coop_insn_len_raw(d + p)) {}
        if (p == q) break;
    }
    if (o < 2 || o + 64 <= q) return;
    memset(s, 0, sizeof(*s));
    s->ifel = o - 2;
    for (p = q; coop_op_cond(d[p]) && coop_insn_len_raw(d + p) > 0; p += coop_insn_len_raw(d + p)) {}
    s->then0 = p;
    if (d[f - 2] == 2) { s->els = f; s->end = f - 2 + d[f - 1]; }
    else if (d[f - 2] == 3 && !d[f - 1]) s->end = f;
    else return;
    if (s->then0 > f - 2 || !parse_part(s, d, s->then0, f - 2, 1) || (s->els && !parse_part(s, d, s->els, s->end, 0))) {
        host_log("unlock: %d/%d entry script block %04x (item %d) does more than set records: not switched in the room\n",
                 sys->stg_no, sys->rom_no, s->ifel, item);
        return;
    }
    s->part = tests_hold(s);
    nsite++;
}

/* event.c bhInitEvent: a room's entry script is about to run */
void pc_unlock_room(void)
{
    nsite = 0;
    recording = 1;
    unlock_applied = g_cheat.unlock;
}

/* at the hand-off: the cheat was switched in this room */
static void unlock_switch(void)
{
    int i, j, want;
    if (g_cheat.unlock == unlock_applied || recording) return;
    if (!sys->tk_flg || !(sys->sp_flg & 0x2) || (sys->cb_flg & 0x1) || (sys->gm_flg & 0x9) || !rom || !rom->evtp) return;   /* in a room, not leaving it */
    unlock_applied = g_cheat.unlock;
    for (i = 0; i < nsite; i++) {
        Site* s = &site[i];
        if (s->part < 0 || (want = tests_hold(s)) == s->part) continue;
        for (j = 0; j < s->n && (!s->w[j].set[s->part] || same(get(s->w[j].kind, s->w[j].ix), s->w[j].val[s->part])); j++) {}
        if (j < s->n) {
            host_log("unlock: %d/%d entry script block %04x changed since: left as it is\n", sys->stg_no, sys->rom_no, s->ifel);
            s->part = -1;
            continue;
        }
        for (j = 0; j < s->n; j++)
            if (s->w[j].set[want]) put(s->w[j].kind, s->w[j].ix, s->w[j].val[want]);
            else if (s->w[j].set[s->part]) put(s->w[j].kind, s->w[j].ix, s->w[j].pre);
        host_log("unlock: %d/%d entry script block %04x now takes its %s part\n", sys->stg_no, sys->rom_no, s->ifel, want ? "then" : "else");
        s->part = want;
    }
}

static int unlock_item, unlock_sb, unlock_live, unlock_hit;
int pc_unlock_examine(void)
{
    static unsigned char turn;   /* a spot for several items (the proofs, the jewels): each press the next */
    unsigned char ids[4];
    int n = 0;
    if (!g_cheat.unlock || plp != &ply || !(sys->cb_flg & 0x200) || sys->flr_idx >= (unsigned int)rom->flr_n || pc_hub_on()) return 0;
    {
        const ATR_WORK* z = &rom->flrp[sys->flr_idx];
        const unsigned char p[4] = { z->prm0, z->prm1, z->prm2, z->prm3 };
        if (z->type != 0) return 0;
        for (int i = 0; i < 4; i++)
            if (key_item(p[i]) && !carried(p[i])) ids[n++] = p[i];
    }
    if (!n) return 0;   /* carried: the item screen uses it as usual */
    unlock_item = ids[turn++ % n];
    return 1;
}

/* event.c bhUseItemCheck, bhCmpB: a script tests the item used (sb_id) and it is ours. It is taken when the
   rest of that test holds too (the tests after it: the item screen is up, a floor, a flag). What else the
   frame's scripts change says nothing: many change flags every frame. */
void pc_unlock_item_tested(void)
{
    unsigned char* keep = bhScePtr;
    int ok = 1;
    if (!unlock_live || evaluating || sys->sb_id != unlock_item) return;
    evaluating = 1;
    while (ok && coop_op_cond(*bhScePtr)) {
        unsigned char op = *bhScePtr;
        if (op == 4 || op == 6 || op == 7 || op == 16 || op == 17) ok = bhScenarioJmpT[op]() != 0;   /* Ck CmpB CmpW UseItemCheck PlItemCheck */
        else if (coop_insn_len_raw(bhScePtr) > 0) bhScePtr += coop_insn_len_raw(bhScePtr);   /* (others, e.g. RandTest, not run twice: as holding) */
        else break;
    }
    evaluating = 0;
    bhScePtr = keep;
    unlock_hit |= ok;
}

void pc_unlock_scd1(int after)
{
    static int st8;
    recording = 0;   /* (the entry script is done) */
    if (!unlock_item) return;
    if (!after) {   /* the frame after the item screen's Use */
        unlock_sb = sys->sb_id;
        sys->sb_id = unlock_item;
        sys->cb_flg |= 0x400;
        st8 = !(sys->st_flg & 0x8);
        sys->st_flg |= 0x8;
        unlock_live = 1;
        unlock_hit = 0;
        return;
    }
    unlock_live = 0;
    if (st8) sys->st_flg &= ~0x8;
    sys->cb_flg &= ~0x400;   /* StatusMain clears it on its next frame */
    host_log("unlock: item %d used in %d/%d, %s\n", unlock_item, sys->stg_no, sys->rom_no, unlock_hit ? "taken" : "nothing reacts");
    unlock_item = 0;
    if (!unlock_hit) {   /* nothing here wants it: the press examines */
        sys->sb_id = unlock_sb;
        if (plp == &ply) bhCheckExmAtari(plp);
    }
}

/* item and room names from the game's own message data (lang.h pc_glyphs_utf8: UTF-8). Built when the data
   appears or moves (the system load sets sys->mes_ip twice: the file, then its table), not every frame:
   the overlay (render thread) reads them. A name that changes is published whole: its first character
   last, so a reader sees the old name, an empty one (skipped) or the new one. */
static void publish(char* out, int size, const unsigned int* tab, int i)
{
    unsigned int ofs = tab[i + 1];
    const unsigned short* dp = (const unsigned short*)((const char*)tab + ofs);
    char name[32] = { 0 };
    int n = 0;
    if (ofs < 0x40000) {   /* sysmes.ald is 87 KB (a language's about 100 KB) */
        pc_glyphs_utf8(dp, name, size < (int)sizeof(name) ? size : (int)sizeof(name));   /* (UTF-8: a language's letters) */
        n = (int)strlen(name);
    }
    while (n && name[n - 1] == ' ') name[--n] = 0;   /* "Starting Part 2 " */
    if (!memcmp(name, out, size)) return;
    __atomic_store_n(&out[0], 0, __ATOMIC_RELEASE);
    memcpy(out + 1, name + 1, size - 1);
    __atomic_store_n(&out[0], name[0], __ATOMIC_RELEASE);
}

static void read_names(void)
{
    static const unsigned int* built;
    if (sys->mes_ip == built) return;
    built = sys->mes_ip;
    for (int id = 0; id < CHEAT_ITEMS; id++) publish(g_cheat.names[id], sizeof(g_cheat.names[id]), sys->mes_ip, id);
    /* the save menu's room names (the teleport lists, pc/src/host/teleport.c): message 215 + RoomNameSwitch of the second table */
    for (int k = 1; k < 19 && sys->mes_sp && sys->mes_sp[0] > 233; k++) publish(g_cheat.rooms[k], sizeof(g_cheat.rooms[k]), sys->mes_sp, 215 + k);
}

/* Music on a room change without a door. The room scripts turn their music and ambience off as
   the player uses a door to a room without them (BgmOff2, BGSeOff2), and the next room's entry
   script (scd0) asks for its own (BgmOn2, BGSeOn2), which plays on when it is already playing.
   With no door the first half is missing, and the music went on in rooms without their own.
   So around the next room's entry script (sdfunc.c Com_StartInitScript, Com_FinishInitScript):
   before it, the music and ambience are off as such a door leaves them; after it, what the
   script asked for again plays on, and the rest fades out as at a door (Com_ExecRoomFadeOut). */
extern int CurrentBgmNo, CurrentBgmVolume, ReqFadeBgmNo, CurrentBgSeNo[2], ReqFadeBgSe[2];
extern unsigned int AdxPlayFlag[2];
void StopBgm(int FadeOutRate);   /* sdfunc.h (its macros.h clashes here) */
void StopBgm2();
void StopBackGroundSeEx(unsigned int SlotNo, short Timer);
void StopBackGroundSe2(unsigned int SlotNo);
static int warp_sound, warp_bgm, warp_vol, warp_bgse[2];

void cheat_warp_sound(int after)
{
    int i, r;
    if (!warp_sound) return;
    if (!after) {
        warp_bgm = CurrentBgmNo; warp_vol = CurrentBgmVolume;
        StopBgm2();
        for (i = 0; i < 2; i++) { warp_bgse[i] = CurrentBgSeNo[i]; StopBackGroundSe2(i); }
        return;
    }
    warp_sound = 0;
    if ((r = pc_warp_bgm(ReqFadeBgmNo, CurrentBgmNo, CurrentBgmVolume, warp_bgm, warp_vol, AdxPlayFlag[0] != 0)) < 0) StopBgm(400);
    else ReqFadeBgmNo = r;
    for (i = 0; i < 2; i++)
        if ((r = pc_warp_bgse(ReqFadeBgSe[i], CurrentBgSeNo[i], warp_bgse[i])) < 0) StopBackGroundSeEx(i, 400);
        else ReqFadeBgSe[i] = r;
}

/* a warp that never reached its room's entry script (the game ended in the transition: game over, the
   title, a co-op session closing) must not make the next ordinary door take the warp's music rule; a
   quick knife drawn when the game ended gives nothing back in the next one (knife_glue.c); the third-person
   camera of the game that ended no longer counts as on (tps_glue.c) */
static int warp_mnw;   /* a warp asked for, its room not loaded yet (cheat_warp_arrive) */
void cheat_game_exit(void) { warp_sound = warp_mnw = 0; nsite = recording = 0; knife_game_exit(); wpn_game_exit(); tps_game_exit(); }

/* the game's own door transition (door type 255: no animation), for the teleport, the co-op
   follow and test aids. An enemy grab plays the player on the enemy's motion set (en01sub.c);
   the new room frees it, and the room change would animate from it (crash in bhSetMotion), so
   take the player's own set back first, as the game does when a grab ends. Again when the room is loaded
   (room.c bhFinishRoom, before bhInitRoomChangePlayer poses the player): the player's own step can take a
   borrowed set once more on the frames before the door runs (a scene's room motion, mode 7: a test scene's
   warp in 9/14 posed the player on the freed RM_9140 motions in 9/15, a crash).
   The room file is RM_<stage><room><case>: a door's script picks the case (RoomCaseNo) before it calls the
   door, a warp has none of its own. It loads `rcase` (the co-op host's), or our case as it is, as the room
   has it; else the room's first case. A case only another room has (the prison yard 0/3 has two, 0/10 one)
   was a file the loader waited for for good: stuck in the load screen.
   Out of a scene whose skip was just asked for: the request goes. A door leaves the scene's events standing still
   (sp_flg), but the room's per-frame script answers the request during the fade, and the scene's end opens the scene's
   own door (9/37 to 9/36) or starts its movie (9/36): a second transition across the first, after which the new room
   drew the old one's freed objects (a crash in bhDrawObjItm, njCnkCsUvh; pc/tools/retry_check.sh). */
int GetFileSize(char* FileName);   /* gdlib.c: 0 when neither the disc nor the mods folder has it */
static int room_case_exists(int stg, int rom, int c)
{
    char name[16];
    snprintf(name, sizeof(name), "rm_%1d%02d%1d.rdx", stg, rom, c);   /* as system.c's room load names it */
    return c >= 0 && c <= 9 && GetFileSize(name) != 0;
}
/* test aids: the player and its collision points moved together to x, z facing ay (no wall check across the jump) */
void cheat_put_player(float x, float z, int ay)
{
    EXP_WORK* e = (EXP_WORK*)plp->exp0;
    float dx = x - plp->px, dz = z - plp->pz;
    plp->px += dx; plp->pxb += dx; plp->pz += dz; plp->pzb += dz; plp->ay = ay;
    plp->flg &= ~0xC0000;   /* not placed by the legs of the last pose (bhFixPosition) */
    if (e) { e->fpx += dx; e->bpx += dx; e->bpxb += dx; e->spx += dx; e->plx += dx; e->fpz += dz; e->bpz += dz; e->bpzb += dz; e->spz += dz; e->plz += dz; }
}

void cheat_room_warp(int stg, int rom, int pos, int rcase)
{
    int c;
    if (pc_hub_on() && !hub_test()) { host_log("warp: not in the co-op hub\n"); return; }   /* (every caller: F2, the test scenes, HUB.md 5.2b) */
    if (rcase < 0) rcase = sys->rcase;
    for (c = 0; c <= 9 && !room_case_exists(stg, rom, rcase); c++)
        if (room_case_exists(stg, rom, c)) { host_log("warp: room %d/%d has no case %d: case %d\n", stg, rom, rcase, c); rcase = c; }
    sys->rcase = (char)rcase;
    plp->mnwP = plp->mnwPb;
    warp_sound = warp_mnw = 1;
    sys->cb_flg &= ~0x10000000;
    bhSetDoorDemo(0, stg, rom, pos, 255);
}
void cheat_warp_arrive(void)
{
    if (warp_mnw && sys->ddmd) { warp_mnw = 0; plp->mnwP = plp->mnwPb; }   /* (ddmd: by a door. A warp asked for just as a game
        over's continue starts waits out the continue's own room, whose scene can take the borrowed set again: a crash in 5/1) */
}

static void teleport(int stg, int rom, int pos, int rcase)
{
    static const char* pl = (const char*)-1;
    static int nth;
    if (pl == (const char*)-1) pl = getenv("RECVX_PLAYER");
    nth++;
    /* test aid: the first teleport (RECVX_PLAYER="n:k": the k-th) switches the character as script op bhPlayerChangeSet does */
    if (pl && (!strchr(pl, ':') || nth >= atoi(strchr(pl, ':') + 1))) {
        sys->cng_pid = atoi(pl) & 3;
        sys->cb_flg |= 0x80;
        pl = NULL;
    }
    cheat_room_warp(stg, rom, pos, rcase);
}

/* teleports wait out what a door trigger waits out (hitchk.c), and the Battle Game's character select (RM_5500):
   its player gets a character, model and motions only on the way to the first room; one teleported out of it
   runs without them (bhSetMotion faults, or dies at once). Nor out of a game over (ts_flg 0x4000 off: gameover.c's task
   runs, or the continue's game is not there yet): the door never ran, stuck for good. Nor before the player's first step in
   a new game (mode0 0: bhSetPlayer is still to come): the next room's bhInitRoomChangePlayer sets mode0 1, and the player
   stays without flg 0x1 until the next new game (its lighter gave no light in any room: bhControlLight turns off a light
   whose holder is not there). Nor in the title's attract demo (ss_flg 0x400000): the player's button that ends it, on the
   frame between the room's end of load and its entry script, leaves the enemies without their first step (sp_flg 0x20),
   which the demos' three rooms get by with but not every room (0/7's script on a zombie without its link: a crash) */
static int teleport_refused(void)
{
    return !plp->mode0 || (sys->gm_flg & 0x9) || !(sys->ts_flg & 0x4000) || (sys->cb_flg & 0x1) || (sys->ss_flg & 0x400000) || (sys->stg_no == 5 && sys->rom_no == 50);
}

/* RECVX_MONKEY=seed[:pace[:walk]] (pc/tools/playtest.py): a random player for crash hunting. Its own generator from the seed (the game's
   random numbers are left alone): random pad input (monkey_pad, read by pad.c and tps_input.c; also in the title and the
   menus), and in game every few frames (pace: the longest wait, default 150) something a player or a room can do: a teleport
   to any room, entry and case (or back to the last room), the player put before one of the room's doors with the action
   button pressed, enemies, health down to a game over and back, a retry point, weapons, saving, loading, the item box, the
   character played or shown, cutscene skips, the full-screen distortion. Logged as "monkey: ..." lines. walk 1: only what a
   player walking through the rooms does (doors, fights, no menus, no teleports), so two of them in co-op meet; +2: dying too; +4: with enemies of the F2 spawner */
static uint32_t mk_rng[2];   /* 0 the pad's, 1 the game's */
static unsigned int mk_seed;
static int mk_pace = -1;     /* 0: off */
static int mk_walk;
static int mk_press;         /* reports for which the action button is pressed now and then */
static int mk_begun;         /* a game was played: three of four seeds leave the title to RECVX_INPUT's NEW GAME before */
static int mk_skip;          /* reports for which START is up, then pressed (a cutscene skip) */
static int mk_rand(int s, int n)
{
    uint32_t x = mk_rng[s];
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    mk_rng[s] = x;
    return (int)((x >> 8) % (uint32_t)n);
}
static int monkey_on(void)
{
    if (mk_pace < 0) {
        const char* e = getenv("RECVX_MONKEY");
        unsigned int seed = 0;
        int pace = 150;
        mk_pace = 0;
        if (e && sscanf(e, "%u:%d:%d", &seed, &pace, &mk_walk) >= 1) {
            mk_seed = seed;
            mk_rng[0] = seed * 2654435761u | 1; mk_rng[1] = seed * 2246822519u | 1;
            mk_pace = pace < 1 ? 1 : pace;
        }
    }
    return mk_pace;
}
/* the DS2 buttons (active high) and the sticks (-1..1, y up: left x y, right x y) of this report; 0: no monkey */
int monkey_pad(int advance, uint32_t* buttons, float* stick)
{
    enum { SELECT = 1, R3 = 4, START = 8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L2 = 0x100, R2 = 0x200, L1 = 0x400, R1 = 0x800,
           TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000 };
    static const uint32_t act[] = { 0, 0, SQUARE, SQUARE, CROSS, CROSS, CROSS, R1, R1 | CROSS, R1 | CROSS, L1, CIRCLE, CIRCLE, TRIANGLE, SELECT, START, L2, R2, R3 };
    static uint32_t held;
    static float st[4];
    static int left;
    if (!monkey_on()) return 0;
    if (advance) {   /* (a sign of life for playtest.py: also in menus and the title) */
        static unsigned int n;
        if (++n % 600 == 0) printf("monkey: report %u, room %d/%d, task %x\n", n, sys ? sys->stg_no : -1, sys ? sys->rom_no : -1, sys ? sys->tk_flg : 0);
    }
    if (!mk_begun && (mk_seed & 3)) return 0;
    if (advance && --left < 0) {
        left = mk_rand(0, 4) ? mk_rand(0, 12) : mk_rand(0, 60);
        held = act[mk_rand(0, mk_walk ? 13 : (int)(sizeof(act) / sizeof(act[0])))];   /* (13: up to the menus' buttons) */
        if (mk_rand(0, 3)) held |= mk_rand(0, 3) ? UP : 1u << (4 + mk_rand(0, 4));
        if (!mk_rand(0, 3)) held |= mk_rand(0, 2) ? LEFT : RIGHT;
        for (int i = 0; i < 4; i++) st[i] = mk_rand(0, 3) ? 0.0f : mk_rand(0, 3) ? (float)(mk_rand(0, 201) - 100) / 100.0f : (float)(mk_rand(0, 3) - 1);
    }
    *buttons = mk_skip > 0 ? (mk_skip > 2 ? 0 : START) : mk_press > 0 ? (mk_press & 4 ? CROSS : 0) : held;
    if (advance && mk_skip > 0) mk_skip--;
    if (advance && mk_press > 0) mk_press--;
    memcpy(stick, st, sizeof(st));
    return 1;
}
static void monkey_frame(int clock)   /* a game frame of a game in play */
{
    static const unsigned short arms[] = { 9, 2, 8, 6, 0x1006, 0x2006, 0x4006, 11, 5, 7, 0x2007, 10, 32, 4, 142, 55 };   /* (sub1.c WeaponSet's item numbers; 55 the lighter) */
    static int wait = 60, last_i = -1, now_i = -1, cine, distort = -1;
    int what, i, n;
    mk_begun = 1;
    if (sys->cb_flg & 0x4) {   /* a cutscene: skipped at any moment of it, or watched */
        if (cine <= 0) cine = 1 + mk_rand(1, 400);
        if (--cine == 0 && mk_rand(1, 4)) { mk_skip = 4; printf("monkey: %d START in the cutscene of %d/%d\n", clock, sys->stg_no, sys->rom_no); }
    }
    if (sys->stg_no == 5 && sys->rom_no == 50) return;   /* the Battle Game's character select: only the buttons */
    if (distort >= 0 && eff[distort].id == 110 && eff[distort].mode0) { eff[distort].mode1 = 1; distort = -1; }   /* (once its Init ran, as a room script does) */
    if (--wait > 0) return;
    wait = 1 + mk_rand(1, mk_rand(1, 4) ? mk_pace : (mk_pace + 9) / 10);   /* (now and then several at once) */
    what = mk_rand(1, 100);
    if (mk_walk) what = what < 72 ? 36 + mk_rand(1, 20) : what < 82 ? (mk_walk & 4 ? 62 : 76) : what < 96 || !(mk_walk & 2) ? 76 : 70;   /* doors; an enemy (4); health back; little health or none (2) */
    if (what < 36 && tp_count()) {
        if (teleport_refused()) { wait = 1 + mk_rand(1, 10); return; }
        i = what < 10 && last_i >= 0 ? last_i : mk_rand(1, tp_count());
        if (tp_room(i)->stg == 5 && tp_room(i)->rom == 50) return;   /* (the Battle Game's character select) */
        last_i = now_i; now_i = i;
        if (!mk_rand(1, 12) && plp->hp >= 0) {   /* (a dead one would stay dead at the retry point it sets) */ sys->cng_pid = mk_rand(1, 4); sys->cb_flg |= 0x80; printf("monkey: %d character %d with it\n", clock, sys->cng_pid); }
        n = tp_entries(i) > 0 ? mk_rand(1, tp_entries(i)) : 0;
        what = mk_rand(1, 3) ? -1 : mk_rand(1, 3);
        printf("monkey: %d teleport to %d/%d/%d case %d (st %08x cb %08x hp %d)\n", clock, tp_room(i)->stg, tp_room(i)->rom, n, what, sys->st_flg, sys->cb_flg, plp->hp);
        cheat_room_warp(tp_room(i)->stg, tp_room(i)->rom, n, what);
    } else if (what < 62) {   /* a door (hitchk.c bhCheckExmAtari type 0), or any other trigger, the action button before it */
        const ATR_WORK* a;
        int ay;
        if (!pc_in_play(plp, 0) || !rom->etcp || rom->etc_n <= 0) { wait = 1 + mk_rand(1, 10); return; }
        i = mk_rand(1, rom->etc_n);
        for (n = 0; n < rom->etc_n && what < 56 && rom->etcp[i].type != 0; n++) i = (i + 1) % rom->etc_n;
        a = &rom->etcp[i];
        ay = mk_rand(1, 4) * 0x4000;
        plp->py = a->py; plp->flr_no = a->flr_no;
        cheat_put_player(a->px + a->w / 2 + (ay == 0x4000 ? 3.0f : ay == 0xC000 ? -3.0f : 0.0f), a->pz + a->d / 2 + (ay == 0 ? 3.0f : ay == 0x8000 ? -3.0f : 0.0f), ay);
        mk_press = 24;
        printf("monkey: %d before trigger %d (type %d flg %x) of %d/%d\n", clock, i, a->type, a->flg, sys->stg_no, sys->rom_no);
    } else if (what < 70) {
        g_cheat.spawn_idx = mk_rand(1, spawn_count());
        printf("monkey: %d spawn %d\n", clock, g_cheat.spawn_idx);
        __atomic_or_fetch(&g_cheat.request, CHEAT_SPAWN, __ATOMIC_ACQ_REL);
    } else if (what < 76) {
        plp->hp = mk_rand(1, 3) ? 1 + mk_rand(1, 40) : -1;
        printf("monkey: %d health %d\n", clock, plp->hp);
    } else if (what < 82) plp->hp = 160;
    else if (what < 85) {
        if (!(sys->cb_flg & 0x1) && pc_in_play(plp, 0)) { bhPushGameData(); printf("monkey: %d retry point in %d/%d\n", clock, sys->stg_no, sys->rom_no); }
    } else if (what < 91) {
        static const int req[] = { CHEAT_SAVE, CHEAT_LOAD, CHEAT_BOX };
        i = mk_rand(1, 3);
        printf("monkey: %d open %s\n", clock, i == 0 ? "save" : i == 1 ? "load" : "item box");
        __atomic_or_fetch(&g_cheat.request, req[i], __ATOMIC_ACQ_REL);
    } else if (what < 94) {
        unsigned int* inv = &sys->itm[sys->ply_id * 16];
        if (pc_weapon_at_rest() && sys->obwp->mlwP) {   /* (as the weapon wheel; on the way out of the character select there is no weapon yet) */
            i = arms[mk_rand(1, (int)(sizeof(arms) / sizeof(arms[0])))];
            printf("monkey: %d equip %d\n", clock, i);
            inv[2] = (unsigned int)i << 16 | 50; inv[0] = 0; plp->wpnr_no = 0; swork.pip = inv;
            WeaponSet(2, 2);
        }
    } else if (what < 96) { g_cheat.unlock = mk_rand(1, 2); g_cheat.inf_ammo = mk_rand(1, 2); }
    else if (what < 98) { g_coop.chr = mk_rand(1, 60); printf("monkey: %d appear as %d\n", clock, g_coop.chr); }
    else if (pc_in_play(plp, 0)) {
        POINT pt = { plp->px, plp->py, plp->pz, 0, 0, 0 };
        distort = bhSetEffectEvt(110, &pt, 0, 0, 0);
        printf("monkey: %d distortion\n", clock);
    }
}

/* Testing aid for headless runs, keyed to game frames since start (frames in which the game
   task advanced sys->gfrm_ct, which restarts per room):
   RECVX_TELEPORT="frame:stage:room:pos[:case],delay:stage:room:pos,..." (later entries: frames after
   the previous teleport; case: the room case to load, else ours as it is) and RECVX_EQUIP="frame:item:count[,item:count...]" (puts a weapon item
   in the first slot and equips it with the inventory's WeaponSet; the item may carry its ammo
   kind, e.g. 4102 = 0x1006 grenade launcher with acid rounds; further entries fill the next
   slots; after a ';' another "frame:item:count" equips again later: a weapon switch).
   RECVX_WARP="stage:room:frame:x:z:angle[:y:floor],..." puts the player at x/z facing `angle` once it has
   been `frame` game frames in that room (independent of how the room was reached, e.g. a
   co-op join); with y and floor also at that height on that floor (flr_no: a camera area on another floor).
   RECVX_INF_AMMO=1 turns the infinite ammo cheat on, RECVX_UNLOCK=1 "Unlock all" (RECVX_UNLOCK="frame:0/1,..." switches
   it at those game frames); RECVX_NOCLIP="frame:mode,..." sets the
   noclip mode (0/1/2) at that game frame; it also logs the position every 15 game frames and any jump
   of more than 2 units in one tick ("test: JUMP").
   RECVX_EFFECT="frame:effno:type:mode1" spawns effect effno at the player at that game frame
   and sets its mode1 two frames later (e.g. "60:110:0:1": the full-screen distortion of
   bhEff110, which reads the frame buffer back every frame - StoreRenderTex).
   RECVX_PLAYER=n ("n:k": the k-th) : the first RECVX_TELEPORT also switches the character played to n (0 Claire,
   1 Chris, 2 Steve, 3 Wesker) as the story's character switch does.
   RECVX_APPEAR="frame:chr,..." sets "You appear as" (g_coop.chr, the ini's coop_char) at that
   game frame.
   RECVX_SKIP_CINE=n skips each cutscene (as its skip button: cb_flg 0x10000000) after n game frames.
   RECVX_FLAGS="set:bit,..." sets these story flags at the first game frame (set as in the room
   scripts: 1 ev_flg, 2 ky_flg, 3 ed_flg, 7 it_flg, 8 mp_flg; e.g. "1:183,1:184"). */
static void scripted(unsigned int* inv)
{
    static const char *tp = (const char*)-1, *eq, *wp, *ef, *nc, *ap, *ul;
    static int ef_slot = -1, ef_frame, nclog;
    float x, z;
    static int last, clock, prev, room, in_room;
    int f, a, b, c, n;
    if (tp == (const char*)-1) {
        tp = getenv("RECVX_TELEPORT"); eq = getenv("RECVX_EQUIP"); wp = getenv("RECVX_WARP"); ef = getenv("RECVX_EFFECT");
        if (getenv("RECVX_INF_AMMO")) g_cheat.inf_ammo = 1;
        ul = getenv("RECVX_UNLOCK");
        if (ul && !strchr(ul, ':')) { g_cheat.unlock = atoi(ul) != 0; ul = NULL; }
        nc = getenv("RECVX_NOCLIP");
        nclog = nc != NULL;
        ap = getenv("RECVX_APPEAR");
    }
    if (nclog && sys->gfrm_ct != prev && clock % 15 == 0)   /* with RECVX_NOCLIP: the path taken */
        printf("test: game frame %d room %d/%d pos %.1f %.1f %.1f floor %d noclip %d case %d\n", clock, sys->stg_no, sys->rom_no, plp->px, plp->py,
               plp->pz, plp->flr_no, g_cheat.noclip, sys->rcase);
    if (nclog) {   /* and any jump of more than 2 units in one tick (the player moved by code, not by walking) */
        static float lx, lz;
        static int lroom = -1;
        if (lroom == coop_room_key() && (plp->px - lx) * (plp->px - lx) + (plp->pz - lz) * (plp->pz - lz) > 4.0f)
            printf("test: JUMP at game frame %d room %d/%d from %.1f %.1f to %.1f %.1f %.1f floor %d\n", clock, sys->stg_no, sys->rom_no, lx, lz,
                   plp->px, plp->py, plp->pz, plp->flr_no);
        lx = plp->px; lz = plp->pz; lroom = coop_room_key();
    }
    {   /* RECVX_DROP="frame:slot,...": the F2 inventory's X on that slot (CHEAT_DROP) at that game frame */
        static const char* dr = (const char*)-1;
        if (dr == (const char*)-1) dr = getenv("RECVX_DROP");
        if (dr && sscanf(dr, "%d:%d%n", &f, &a, &n) == 2 && clock >= f) {
            g_cheat.drop_slot = a;
            __atomic_or_fetch(&g_cheat.request, CHEAT_DROP, __ATOMIC_ACQ_REL);
            dr = dr[n] == ',' ? dr + n + 1 : NULL;
        }
    }
    if (nc && sscanf(nc, "%d:%d%n", &f, &a, &n) == 2 && clock >= f) {
        printf("test: noclip %d at game frame %d (%.1f %.1f %.1f)\n", a, clock, plp->px, plp->py, plp->pz);
        g_cheat.noclip = a;
        nc = nc[n] == ',' ? nc + n + 1 : NULL;
    }
    if (wp && sscanf(wp, "%d:%d:%d:%f:%f:%d%n", &a, &b, &f, &x, &z, &c, &n) == 6 && sys->stg_no == a && sys->rom_no == b &&
        in_room >= f && !(sys->gm_flg & 0x9) && !(sys->cb_flg & 0x1)) {
        float y;
        int flr, m = 0;
        printf("test: warp to (%.1f %.1f) in %d/%d\n", x, z, a, b);
        cheat_put_player(x, z, c);
        if (sscanf(wp + n, ":%f:%d%n", &y, &flr, &m) == 2) {   /* ":y:floor": on another floor (a camera area there) */
            EXP_WORK* e = (EXP_WORK*)plp->exp0;
            float dy = y - plp->py;
            plp->py += dy; plp->pyb += dy; plp->flr_no = (char)flr; plp->flr_nob = (char)flr;
            if (e) { e->fpy += dy; e->bpy += dy; e->bpyb += dy; e->spy += dy; e->ply += dy; }
            n += m;
        }
        wp = wp[n] == ',' ? wp + n + 1 : NULL;
    }
    {
        static const char* fl = (const char*)-1;
        if (fl == (const char*)-1) fl = getenv("RECVX_FLAGS");
        for (; fl && sscanf(fl, "%d:%d%n", &a, &b, &n) == 2; fl = fl[n] == ',' ? fl + n + 1 : NULL) {
            unsigned int* w = a == 1 ? sys->ev_flg : a == 2 ? sys->ky_flg : a == 3 ? sys->ed_flg : a == 7 ? sys->it_flg : a == 8 ? sys->mp_flg : NULL;
            if (w && b >= 0 && b < 256 * (a == 8 ? 1 : a == 2 || a == 7 ? 2 : 4)) { w[b >> 5] |= 0x80000000u >> (b & 31); printf("test: flag %d:%d set\n", a, b); }
        }
    }
    {
        static const char* sk = (const char*)-1;
        static int cine;
        if (sk == (const char*)-1) sk = getenv("RECVX_SKIP_CINE");
        if (sk && (sys->cb_flg & 0x4) && !(sys->st_flg & 0x1C040008)) {
            if (sys->gfrm_ct != prev && ++cine == atoi(sk)) { sys->cb_flg |= 0x10000000; printf("test: cutscene skipped in %d/%d\n", sys->stg_no, sys->rom_no); }
        } else cine = 0;
    }
    if (coop_room_key() != room) { room = coop_room_key(); in_room = 0; }
    if (sys->gfrm_ct != prev) {
        prev = sys->gfrm_ct; clock++; in_room++;
        if (monkey_on()) monkey_frame(clock);
    }
    if (tp && sscanf(tp, "%d:%d:%d:%d%n", &f, &a, &b, &c, &n) == 4 && clock >= f + last &&
        !teleport_refused()) {
        int rc = -1, m = 0;
        if (tp[n] == ':' && sscanf(tp + n, ":%d%n", &rc, &m) == 1) n += m;   /* an optional room case */
        printf("test: teleport to %d/%d/%d case %d at game frame %d\n", a, b, c, rc, clock);
        teleport(a, b, c, rc);
        last = clock;
        tp = tp[n] == ',' ? tp + n + 1 : NULL;
    }
    {   /* RECVX_TP_NAME="frame:entry:room name,...": the teleport lists' room of that name (as the menus show it,
           e.g. "Prison: Obs. R"), then the menus' Teleport; frames as RECVX_TELEPORT. RECVX_TP_LIST=1 logs the lists. */
        static const char *tn = (const char*)-1, *tl;
        char want[64], nm[96], en[96];
        if (tn == (const char*)-1) { tn = getenv("RECVX_TP_NAME"); tl = getenv("RECVX_TP_LIST"); }
        if (tl && tp_count() && g_cheat.rooms[1][0]) {   /* with the game's names */
            for (int i = 0; i < tp_count(); i++) {
                const TpRoom* r = tp_room(i);
                printf("rooms: %d/%02d %s | %s | %s", r->stg, r->rom, r->file, tp_stage_name(r->stg), tp_room_name(i, 0, nm, sizeof(nm)));
                for (int p = 0; p < tp_entries(i); p++) printf(" | %s", tp_entry_name(i, p, en, sizeof(en)));
                printf("\n");
            }
            tl = NULL;
        }
        if (tn && sscanf(tn, "%d", &f) == 1 && clock >= f + last) tp_wait();   /* the list on this frame, however long the scan takes */
        if (tn && tp_count() && sscanf(tn, "%d:%d:%n", &f, &c, &n) == 2 && clock >= f + last && !teleport_refused()) {
            int i, len = (int)strcspn(tn + n, ",");
            snprintf(want, sizeof(want), "%.*s", len, tn + n);
            for (i = 0; i < tp_count() && strcmp(tp_room_name(i, 0, nm, sizeof(nm)), want); i++) {}
            if (i < tp_count()) {
                g_cheat.tp_stg = tp_room(i)->stg; g_cheat.tp_rom = tp_room(i)->rom; g_cheat.tp_pos = c;
                __atomic_or_fetch(&g_cheat.request, CHEAT_TELEPORT, __ATOMIC_ACQ_REL);
                printf("test: teleport to '%s' (%d/%d, %s) at game frame %d\n", want, g_cheat.tp_stg, g_cheat.tp_rom, tp_entry_name(i, c, en, sizeof(en)), clock);
            } else printf("test: no room named '%s' in the teleport list\n", want);
            last = clock;
            tn = tn[n + len] == ',' ? tn + n + len + 1 : NULL;
        }
    }
    if (ef && sscanf(ef, "%d:%d:%d:%d", &f, &a, &b, &c) == 4) {
        if (ef_slot < 0 && clock >= f) {
            POINT pt = { plp->px, plp->py, plp->pz, 0, 0, 0 };
            ef_slot = bhSetEffectEvt(a, &pt, (unsigned short)b, 0, 0);
            ef_frame = clock;
            printf("test: effect %d type %d -> slot %d at game frame %d\n", a, b, ef_slot, clock);
            if (ef_slot < 0) ef = NULL;
        } else if (ef_slot >= 0 && clock >= ef_frame + 2) {
            eff[ef_slot].mode1 = (unsigned char)c;
            ef = NULL;
        }
    }
    {   /* RECVX_EFF_MODE1="f:id:type:mode1,...": at game frame f, mode1 of every live effect of that id and type
           (e.g. "200:263:0:1": the fires laid out in Alexia's hall burn, as in her fight) */
        static const char* em = (const char*)-1;
        if (em == (const char*)-1) em = getenv("RECVX_EFF_MODE1");
        while (em && sscanf(em, "%d:%d:%d:%d%n", &f, &a, &b, &c, &n) == 4 && clock >= f) {
            int hit = 0;
            for (int i = 0; i < 512; i++)
                if ((eff[i].flg & 1) && eff[i].id == a && eff[i].type == b) { eff[i].mode1 = (unsigned char)c; hit++; }
            printf("test: effect %d type %d: mode1 %d on %d at game frame %d\n", a, b, c, hit, clock);
            em = em[n] == ',' ? em + n + 1 : NULL;
        }
    }
    {   /* RECVX_RETRY="frame,...": a retry point here (as the scripts' ReTryPointSet): the game over's continue resumes in this room */
        static const char* rt = (const char*)-1;
        if (rt == (const char*)-1) rt = getenv("RECVX_RETRY");
        if (rt && *rt && clock >= atoi(rt) && !(sys->cb_flg & 0x1)) {
            bhPushGameData();
            printf("test: retry point in %d/%d at game frame %d\n", sys->stg_no, sys->rom_no, clock);
            rt = strchr(rt, ',') ? strchr(rt, ',') + 1 : NULL;
        }
    }
    {   /* RECVX_TEST_TYPEWRITER="frame,...": the typewriter's save screen at that game frame (as its ink ribbon question's yes) */
        static const char* tw = (const char*)-1;
        if (tw == (const char*)-1) tw = getenv("RECVX_TEST_TYPEWRITER");
        if (tw && *tw && clock >= atoi(tw) && !(sys->cb_flg & 0x1)) {
            sys->cb_flg |= 0x200000;
            printf("test: typewriter in %d/%d at game frame %d\n", sys->stg_no, sys->rom_no, clock);
            tw = strchr(tw, ',') ? strchr(tw, ',') + 1 : NULL;
        }
    }
    {   /* RECVX_CHEAT_SAVE / RECVX_CHEAT_BOX / RECVX_CHEAT_LOAD="frame,...": the F2 Save Now / Open Item Box / Load Game
           (CHEAT_SAVE, CHEAT_BOX, CHEAT_LOAD) at that game frame */
        static const char *cs = (const char*)-1, *cb, *cl;
        if (cs == (const char*)-1) { cs = getenv("RECVX_CHEAT_SAVE"); cb = getenv("RECVX_CHEAT_BOX"); cl = getenv("RECVX_CHEAT_LOAD"); }
        if (cs && *cs && clock >= atoi(cs)) { __atomic_or_fetch(&g_cheat.request, CHEAT_SAVE, __ATOMIC_ACQ_REL); cs = strchr(cs, ',') ? strchr(cs, ',') + 1 : NULL; }
        if (cb && *cb && clock >= atoi(cb)) { __atomic_or_fetch(&g_cheat.request, CHEAT_BOX, __ATOMIC_ACQ_REL); cb = strchr(cb, ',') ? strchr(cb, ',') + 1 : NULL; }
        if (cl && *cl && clock >= atoi(cl)) { __atomic_or_fetch(&g_cheat.request, CHEAT_LOAD, __ATOMIC_ACQ_REL); cl = strchr(cl, ',') ? strchr(cl, ',') + 1 : NULL; }
    }
    {   /* RECVX_TEST_COMPUTER="frame:n,...": computer terminal n at that game frame (as the room scripts' EvtComSet n) */
        static const char* ct = (const char*)-1;
        if (ct == (const char*)-1) ct = getenv("RECVX_TEST_COMPUTER");
        if (ct && sscanf(ct, "%d:%d%n", &f, &a, &n) == 2 && clock >= f && !(sys->cb_flg & 0x1)) {
            sys->com_num = a;
            sys->cb_flg |= 0x400000;
            printf("test: computer %d in %d/%d at game frame %d\n", a, sys->stg_no, sys->rom_no, clock);
            ct = ct[n] == ',' ? ct + n + 1 : NULL;
        }
    }
    {   /* RECVX_TEST_EVENT="frame:level:ev,...": the room script's event ev at that task level from that game frame (as its
           EvtOn: a cutscene without walking to its trigger; entries of the same frame start together, as a script starts them) */
        static const char* te = (const char*)-1;
        int lv;
        if (te == (const char*)-1) te = getenv("RECVX_TEST_EVENT");
        while (te && sscanf(te, "%d:%d:%d%n", &f, &lv, &a, &n) == 3 && clock >= f && !(sys->cb_flg & 0x1)) {
            Event_exec((unsigned)lv, (unsigned)a);
            printf("test: event %d at task level %d in %d/%d at game frame %d\n", a, lv, sys->stg_no, sys->rom_no, clock);
            te = te[n] == ',' ? te + n + 1 : NULL;
        }
    }
    {   /* RECVX_TEST_ROOMFLAGS="frame:mask,...": rm_flg |= mask at that game frame (bit n of the scripts is 0x80000000 >> n):
           a room script's local step without its input (1/05's switch panel solved: C, E and "decide", 14800000) */
        static const char* rf = (const char*)-1;
        unsigned int m;
        if (rf == (const char*)-1) rf = getenv("RECVX_TEST_ROOMFLAGS");
        if (rf && sscanf(rf, "%d:%x%n", &f, &m, &n) == 2 && clock >= f) {
            sys->rm_flg |= m;
            printf("test: room flags |= %08x in %d/%d at game frame %d\n", m, sys->stg_no, sys->rom_no, clock);
            rf = rf[n] == ',' ? rf + n + 1 : NULL;
        }
    }
    {   /* RECVX_TEST_EXAMINE="frame:etc,...": the action button on room trigger etc at that game frame, wherever the player
           stands, as bhCheckExmAtari takes a type 3 trigger: the scripts' "at trigger" test and its message (co-op: unless
           the partner is using it) */
        static const char* ex = (const char*)-1;
        if (ex == (const char*)-1) ex = getenv("RECVX_TEST_EXAMINE");
        if (ex && sscanf(ex, "%d:%d%n", &f, &a, &n) == 2 && clock >= f && !(sys->cb_flg & 0x1)) {
            if (coop_on && coop_examine(a))
                printf("test: examine trigger %d in %d/%d at game frame %d: the partner is using it\n", a, sys->stg_no, sys->rom_no, clock);
            else {
                sys->etc_idx = a;
                sys->cb_flg |= 0x100;
                if (a < rom->etc_n && rom->etcp[a].type == 3 && (rom->etcp[a].attr & 0x8000)) {
                    bhSetMessage(0, rom->etcp[a].prm1);
                    sys->pad_onb = sys->pad_on; sys->pad_psb = sys->pad_ps; sys->pad_oldb = sys->pad_old;
                    sys->pad_ps = 0;
                    sys->cb_flg |= 0x20;
                    sys->st_flg |= 0x2004;
                }
                printf("test: examine trigger %d in %d/%d at game frame %d\n", a, sys->stg_no, sys->rom_no, clock);
            }
            ex = ex[n] == ',' ? ex + n + 1 : NULL;
        }
    }
    {   /* RECVX_HP="frame:hp,...": our health set at that game frame (a quick game over) */
        static const char* hp = (const char*)-1;
        if (hp == (const char*)-1) hp = getenv("RECVX_HP");
        if (hp && sscanf(hp, "%d:%d%n", &f, &a, &n) == 2 && clock >= f) {
            plp->hp = a;
            printf("test: health %d at game frame %d\n", a, clock);
            hp = hp[n] == ',' ? hp + n + 1 : NULL;
        }
    }
    if (ul && sscanf(ul, "%d:%d%n", &f, &a, &n) == 2 && clock >= f) {
        printf("test: unlock all %d at game frame %d in %d/%d\n", a, clock, sys->stg_no, sys->rom_no);
        g_cheat.unlock = a != 0;
        ul = ul[n] == ',' ? ul + n + 1 : NULL;
    }
    if (ap && sscanf(ap, "%d:%d%n", &f, &a, &n) == 2 && clock >= f) {
        printf("test: appear as %d at game frame %d\n", a, clock);
        g_coop.chr = a;
        ap = ap[n] == ',' ? ap + n + 1 : NULL;
    }
    spawn_frame(clock);   /* RECVX_SPAWN (pc/glue/spawn_glue.c) */
    /* in play, weapon down (mode1 0), on our own motion set, as the inventory and the quick knife switch: a switch
       mid-shot, in a grab or in a scene (room motions) realized the weapon motions into another set or left the old
       weapon's motion on the new one (crash in bhSetMotion) */
    if (eq && sscanf(eq, "%d:%d:%d%n", &f, &a, &b, &n) == 3 && clock >= f && sys->mn_mode0 == 0 && pc_in_play(plp, 0) &&
        plp->mnwP == plp->mnwPb && plp->mode1 == 0) {
        printf("test: equip item %d at game frame %d (presented %u)\n", a, clock, (unsigned)gs_frame_count());
        inv[2] = (unsigned int)a << 16 | b;
        inv[0] = 0;
        plp->wpnr_no = 0;
        swork.pip = inv;
        WeaponSet(2, 2);   /* weapon number from the item (incl. its ammo kind), slot, model load */
        for (eq += n, c = 3; c < 12 && sscanf(eq, ",%d:%d%n", &a, &b, &n) == 2; eq += n) inv[c++] = (unsigned int)a << 16 | b;
        eq = *eq == ';' ? eq + 1 : NULL;   /* "...;frame:item:count": equip another later (a weapon switch) */
    }
    {   /* RECVX_BAG="frame:eq:item:count,item:count,...[;frame:eq:...]": the bag from slot 2 on and the equipped slot eq, as
           they are (after RECVX_EQUIP put the weapon in the hand: e.g. the weapon after other items, as the item box can
           arrange); after a ';' another bag later; a frame "p<n>" is presented frame n (the first game frame after it: the
           inventory screens of a test, one bag each) */
        static const char* bag = (const char*)-1;
        if (bag == (const char*)-1) bag = getenv("RECVX_BAG");
        int slot, pf = bag && *bag == 'p';   /* "p<frame>": a presented frame (the first game frame after it) */
        if (bag && sscanf(bag + pf, "%d:%d%n", &f, &slot, &n) == 2 && (pf ? (int)gs_frame_count() : clock) >= f) {
            printf("test: bag set at game frame %d, equipped slot %d\n", clock, slot);
            for (bag += pf + n, c = 2; c < 12 && sscanf(bag, "%*[:,]%d:%d%n", &a, &b, &n) == 2; bag += n) inv[c++] = (unsigned int)a << 16 | b;
            inv[0] = slot;
            bag = *bag == ';' ? bag + 1 : NULL;   /* "...;frame:eq:item:count,...": another bag later */
        }
    }
}

/* RECVX_ITEM_TRACE=1: the inventory (equipped index, lighter slot, slots), the item box's first 16 entries
   (sys->itm[64]) and the two security boxes (sys->itm[192], [224]: the metal detector's trays in 0/9) whenever a word changes, with
   the box screen's cursors (listcsr_0/listcsr_2, ips1); by presented frame, as RECVX_INPUT */
static void item_trace(const unsigned int* inv)
{
    static int on = -1;
    static unsigned int seen[64];
    unsigned int now[64];
    int c;
    if (on < 0) on = getenv("RECVX_ITEM_TRACE") != NULL;
    if (!on) return;
    if (sys->stg_no == 0 && sys->rom_no == 9) {   /* the detector's script: floor zone, rm_flg bit 2 (metal carried), ev_flg bit 53 (gone off) */
        static unsigned int det = ~0u;
        unsigned int d = sys->flr_idx << 2 | !!(sys->rm_flg & 0x20000000) << 1 | !!(sys->ev_flg[1] & 0x400);
        if (d != det)
            printf("detector: frame %u floor %u metal %u alarm %u\n", (unsigned)gs_frame_count(), d >> 2, d >> 1 & 1, d & 1);
        det = d;
    }
    for (c = 0; c < 16; c++) { now[c] = inv[c]; now[16 + c] = sys->itm[192 + c]; now[32 + c] = sys->itm[224 + c]; now[48 + c] = sys->itm[64 + c]; }
    if (!memcmp(now, seen, sizeof(now))) return;
    memcpy(seen, now, sizeof(now));
    printf("items: frame %u room %d/%d cursor %u/%u box cursor %d; equipped %u", (unsigned)gs_frame_count(), sys->stg_no, sys->rom_no,
           swork.listcsr_0, swork.listcsr_2, (int)swork.ips1, now[0]);
    for (c = 1; c < 64; c++) {
        if (!(c & 15)) printf("\n  box %d:", c == 16 ? 192 : c == 32 ? 224 : 64);
        else if (c == 1) printf("\n  inventory:");
        if (now[c] >> 16) printf(" [%d] %s(%u) %u", c & 15, g_cheat.names[(now[c] >> 16) & 0xFF], (now[c] >> 16) & 0xFF, now[c] & 0xFFFF);
        else if (now[c]) printf(" [%d] junk %#x", c & 15, now[c]);
        else if (c < 16) printf(" [%d] -", c);
    }
    printf("\n");
}

/* Save Now / Open Item Box (CHEAT_SAVE, CHEAT_BOX): system.c bhCheckSubTask opens the typewriter's save screen
   on cb_flg 0x200000 (what the typewriter's script sets on "Yes": no ink ribbon asked for or used) and the item
   box on cb_flg 0x40000 (a box trigger without a lid, hitchk.c). Only where both open at once (bhCheckSubTask's
   own conditions) and the player is free (no event, door, menu, message, raised weapon, grab, first person):
   a flag set elsewhere would wait and open the screen later. Not in the Battle Game, which has neither. Co-op:
   either player may save, as at a typewriter; the shared box (shared loot) not while the partner has it open. */
extern unsigned char PauseBtn;   /* system.c */
void snd_sysbank_load(void);     /* audio/snd_iop.c: the typewriter keys outside save rooms */
static int cheat_saving;         /* the open save screen is ours: ps2_McSaveFile.c mcWriteStartSaveFile uses no ink ribbon */
int pc_cheat_save(void) { return cheat_saving; }
enum { ANY_BOX, ANY_SAVE, ANY_LOAD };
static const char* anywhere_refused(int kind)
{
    static const char* const busy[] = { "Cannot open the item box now. Finish the current action first.",
                                        "Cannot save now. Finish the current action first.",
                                        "Cannot load now. Finish the current action first." };
    if (sys->gm_mode == 3) return "Not in the Battle Game.";
    if (kind == ANY_LOAD && g_coop.state != COOP_OFF) return "Not during a co-op session.";   /* the partner's game would not follow */
    if (!pc_in_play(plp, 0) || plp->mnwP != plp->mnwPb || (plp->flg & 0x6) || plp->hp < 0 || !(sys->ts_flg & 0x1000) ||
        (sys->ss_flg & 0x80000000) || (sys->st_flg & 0x1C04200C) || (sys->cb_flg & 0x27F4037) || PauseBtn)
        return busy[kind];
    if (kind == ANY_BOX && coop_box_busy()) return "Your partner is using the item box.";
    return NULL;
}

/* Load Game (CHEAT_LOAD): the typewriter's screen opened as for Save Now, with the load screen in place of the save
   screen (bup_00.c TypewriterInit/Main): the save system and rows of the title's LOAD GAME. A save picked: this game
   ends as the title's does (bhExitGame, as bhPopGameData's continue) and the save's starts as LOAD GAME starts it
   (TypewriterExit: tk_flg 0x300010 with ss_flg 0x200). Back: out as the save screen leaves, the save region as it
   was (a read fills it before the BioRand question, whose NO goes back: ps2_McSaveFile.c mcCheckReadStartSaveFile). */
static int cheat_loading;
static unsigned char load_keep[0x834];   /* the save region (coop_glue.c EV_BLOB: 0x834 bytes) */
#define SAVE_REGION ((int)((char*)&sys->save_end - (char*)&sys->version))
_Static_assert(offsetof(SYS_WORK, save_end) - offsetof(SYS_WORK, version) == sizeof(load_keep), "the save region");
int pc_cheat_load(void) { return cheat_loading; }
int pc_cheat_load_exit(void)
{
    if (!cheat_loading) return 0;
    cheat_loading = 0;
    if (!(sys->typ_flg & 0x10)) {   /* back: TypewriterExit as after the save screen (typ_flg 0x8) */
        memcpy(&sys->version, load_keep, SAVE_REGION);
        sys->typ_md0 = 2;
        sys->typ_md1 = 0;
        sys->typ_flg |= 0x8;
        host_log("cheat: load anywhere: back to the game in %d/%d\n", sys->stg_no, sys->rom_no);
        return 1;
    }
    memcpy(load_keep, &sys->version, SAVE_REGION);   /* the loaded save (bhInitSystem clears it) */
    RequestAllStopSoundEx(1, 1, 0);
    sys->ss_flg |= 0x20000;
    bhExitGame();
    memcpy(&sys->version, load_keep, SAVE_REGION);
    sys->ss_flg |= 0x200;
    sys->tk_flg = 0x300010;
    sys->ts_flg = 0;
    sys->ss_flg &= ~0x20000;
    host_log("cheat: load anywhere: the save's game starts in %d/%d\n", sys->stg_no, sys->rom_no);
    return 1;
}

/* item id, count (its word's number: ammunition, rounds loaded) into the current player's inventory as a pickup puts it
   (pc_rules.h pc_inv_add: onto stacks, a two-slot item into two cells; the lighter / Claire's lockpick into the special
   slot while it is empty); full and box: into the main item box (sys->itm[64..191]; not in co-op: the box is the
   session's). Returns CHEAT_GIVE_*. Game thread (also inside the OPTION task: the inventory is plain data there). */
extern short standard[4][2];   /* sub1.c: the special slot's items per player */
int cheat_give(int id, int count, int box)
{
    unsigned int* inv, w;
    int ply, i;
    if (!sys || id <= 0 || id >= CHEAT_ITEMS || pc_hub_on()) return CHEAT_GIVE_FULL;   /* (the co-op hub: nothing given, HUB.md 5.2b) */
    ply = sys->ply_id > 2 ? 0 : sys->ply_id;
    inv = &sys->itm[ply * 16];
    w = (unsigned int)id << 16 | (count & 0xFFFF);
    if (pc_to_special(inv, id, standard[ply][0], standard[ply][1])) { inv[1] = w; return CHEAT_GIVE_INV; }
    if (pc_inv_add(inv, (sys->gm_flg & 0x8000000) ? 10 : 8, w, itemdata)) return CHEAT_GIVE_INV;
    if (!box || coop_on) return CHEAT_GIVE_FULL;
    for (i = 64; i < 64 + 128; i++)
        if (!(sys->itm[i] >> 16)) { sys->itm[i] = w; return CHEAT_GIVE_BOX; }
    return CHEAT_GIVE_FULL;
}

void devcine_frame(void);   /* --dev cutscene log (devcine_glue.c) */
void bench_frame(void);     /* the in-game benchmark's tour (bench_glue.c) */
void cheat_frame(void)
{
    unsigned int* inv;
    int max_hp, slots, i, req;

    devcine_frame();
    if (!sys || !plp) return;
    inv = &sys->itm[sys->ply_id * 16];
    max_hp = sys->gm_mode == 2 ? 320 : 160;
    slots = (sys->gm_flg & 0x8000000) ? 10 : 8;
    if (sys->mes_ip) read_names();
    placer_frame();   /* --dev object placer (placer_glue.c) */
    item_trace(inv);
    if (sys->tk_flg && (sys->sp_flg & 0x2) && (!pc_hub_on() || hub_test())) scripted(inv);   /* in game (the co-op hub: in a test run only, hub.h) */
    bench_frame();
    unlock_switch();
    if (!(sys->cb_flg & 0x200000)) cheat_saving = cheat_loading = 0;   /* (bup_00.c TypewriterExit: the screen closed) */

    g_cheat.hp = plp->hp;
    g_cheat.stg = sys->stg_no; g_cheat.rom = sys->rom_no; g_cheat.pos = sys->pos_no;
    g_cheat.player = sys->ply_id;
    g_cheat.slots = slots;
    for (i = 0; i < 12; i++) g_cheat.inv[i] = inv[i];

    if (g_cheat.inf_health && plp->hp < max_hp) plp->hp = max_hp;

    req = __atomic_exchange_n(&g_cheat.request, 0, __ATOMIC_ACQ_REL);
    if (req && pc_hub_on()) {   /* the co-op hub: none of the tools that change the game (HUB.md 5.2b; the windows are closed there too) */
        host_log("cheat: request %#x refused: not in the co-op hub\n", (unsigned)req);
        g_cheat.result = "Not in the hub.";
        return;
    }
#define ANYWHERE (CHEAT_SAVE | CHEAT_BOX | CHEAT_LOAD)
    if (req & ANYWHERE) {   /* during a screen fade (ENHANCED SETTINGS' rows run as OPTION fades the game back
                               in): kept until it ends, at most 60 frames, then decided as below */
        static int fade_wait;
        if ((sys->cb_flg & 0x2) && fade_wait < 60) {
            fade_wait++;
            __atomic_or_fetch(&g_cheat.request, req & ANYWHERE, __ATOMIC_ACQ_REL);
            req &= ~ANYWHERE;
        } else fade_wait = 0;
    }
    if (!req) return;
    if (req & CHEAT_HEAL) { plp->hp = max_hp; g_cheat.result = "Health restored."; }
    if (req & CHEAT_GIVE) {
        g_cheat.result = cheat_give(g_cheat.give_id, g_cheat.give_count, 0) ? "Item added." : "Inventory full.";
    }
    if (req & CHEAT_DROP) {   /* the inventory's X: the slot emptied, as the item box leaves it; the weapon in hand first put away
                                 the inventory's way (WeaponSet on its own slot unequips), only with the weapon down as the quick knife */
        int s = g_cheat.drop_slot;
        if (s < 1 || s >= 2 + slots || !(inv[s] >> 16)) g_cheat.result = "Item removed.";
        else if ((int)inv[0] == s && !(sys->mn_mode0 == 0 && pc_in_play(plp, 0) && plp->mnwP == plp->mnwPb && plp->mode1 == 0))
            g_cheat.result = "Cannot remove the weapon in hand now. Lower it first.";
        else {
            if ((int)inv[0] == s) { swork.pip = inv; WeaponSet(s, s); }
            inv[s] = 0;
            g_cheat.result = "Item removed.";
        }
        if (getenv("RECVX_DROP")) printf("test: drop slot %d: %s (equipped %u, weapon %d; mn_mode0 %d play %d mot %d mode1 %d)\n", s, g_cheat.result, inv[0], plp->wpnr_no, sys->mn_mode0, pc_in_play(plp, 0), plp->mnwP == plp->mnwPb, plp->mode1);
    }
    if (req & ANYWHERE) {   /* Save Now / Open Item Box / Load Game: the requests a typewriter's "Yes" and a box trigger make */
        static const char* const what[] = { "item box anywhere", "save anywhere", "load anywhere" };
        int kind = (req & CHEAT_LOAD) ? ANY_LOAD : (req & CHEAT_SAVE) ? ANY_SAVE : ANY_BOX;
        const char* why = anywhere_refused(kind);
        if (why) g_cheat.result = why;
        else if (kind == ANY_BOX) { sys->cb_flg |= 0x40000; g_cheat.result = "Opening the item box."; }
        else {
            sys->cb_flg |= 0x200000;
            if (kind == ANY_SAVE) { cheat_saving = 1; g_cheat.result = "Opening the save screen."; }
            else { cheat_loading = 1; memcpy(load_keep, &sys->version, SAVE_REGION); g_cheat.result = "Opening the load screen."; }
            snd_sysbank_load();
        }
        host_log("cheat: %s in %d/%d at (%.1f %.1f %.1f): %s (play %d st %08x cb %08x gm %08x ts %08x flg %x mode0 %d)\n", what[kind],
                 sys->stg_no, sys->rom_no, plp->px, plp->py, plp->pz, g_cheat.result, pc_in_play(plp, 0), sys->st_flg, sys->cb_flg, sys->gm_flg, sys->ts_flg, plp->flg, plp->mode0);
    }
    if (req & CHEAT_SPAWN) __atomic_store_n(&g_cheat.result, spawn_enemy(g_cheat.spawn_idx), __ATOMIC_RELEASE);   /* (its text in a buffer: published) */
    if (req & CHEAT_TELEPORT) {
        /* the game's own door transition (door type 255 skips the animation), under the
           conditions the door trigger checks (hitchk.c) */
        if (teleport_refused()) g_cheat.result = "Cannot teleport now. Finish the current action first.";
        else {
            teleport(g_cheat.tp_stg, g_cheat.tp_rom, g_cheat.tp_pos, -1);
            g_cheat.result = "Teleporting...";
        }
    }
}
