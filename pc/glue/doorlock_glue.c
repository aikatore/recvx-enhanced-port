/* Native BioRand's door locks (docs/BIORAND_INGAME.md "M7"): the doors a run's mod.ini [locks] names (host/modpack.h;
 * written by the generator's lock stage, pc/biorand/core/locks.cpp) refuse to open until their condition holds:
 *   blocked        never ("The door is locked. I can't open it.");
 *   side F         once ev_flg F is set ("It's locked from the other side.");
 *   unlock F       the open side of a side lock: the first use sets F ("You've unlocked the door."), then it opens;
 *   key I F HOLD   with item I in the bag the first use sets F ("You've unlocked the door."), without it "It's locked.";
 *                  then it opens. The key stays in the bag while one of its locks is shut: a room script's PlItemLost of
 *                  it (its own door in the game) is held back and noted in HOLD, and the last of its locks takes it.
 * The texts are the game's own room messages (the player's language through the translation's room text, else the
 * disc's), shown as a message trigger shows its message (hitchk.c bhCheckExmAtari, type 3 with attr 0x8000). The flags
 * are saved ev_flg bits no retail script uses, so a save keeps an opened lock, and co-op mirrors them as any ev_flg.
 *
 * Hooks (decomp, TARGET_PC): hitchk.c bhCheckExmAtari asks pc_door_lock(trigger) for a door trigger (type 0) and a
 * message trigger a script turns into a door (type 3) before it acts; event.c bhPlItemLost asks pc_keep_item(item).
 * Both are no-ops (0) unless a native BioRand run plays (brn_playing) and its mod.ini has [locks]: nobody else, and no
 * legacy BioRand pack, is affected. Game thread. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../src/host/modpack.h"
#include "../src/host/brn.h"
#include "../include/pc_parse.h"
#include "../include/pc_disc32.h"
#include <stdio.h>
#include <string.h>

void host_log(const char* fmt, ...);
const unsigned char* actor_room_file(int rm, int* len, unsigned char** scratch, int* cap);   /* actor_glue.c */
const unsigned short* pc_lang_room_text(const char* room, unsigned int i, unsigned int* len);   /* lang_glue.c */

/* the run's lock table, NULL when no native run with locks plays */
static const ModIni* table(void)
{
    const ModIni* m;
    if (!brn_playing() || !pack_dir()) return NULL;
    m = pack_ini();
    return m->nlocks ? m : NULL;
}

static int flag_on(int n) { return (sys->ev_flg[n >> 5] & (0x80000000u >> (n & 31))) != 0; }
static void flag_set(int n) { sys->ev_flg[n >> 5] |= 0x80000000u >> (n & 31); }

/* the bag's word of item (event.c bhPlItemLost's range: the player's slots 2..11), -1 none */
static int bag_slot(int item)
{
    int b = sys->ply_id * 16;
    for (int c = b + 2; c < b + 12; c++)
        if ((unsigned char)(sys->itm[c] >> 16) == item) return c;
    return -1;
}

/* event.c bhPlItemLost's removal of the word at c: the equipped index follows, the words behind move up */
static void bag_remove(int c)
{
    int b = sys->ply_id * 16;
    sys->itm[c] = 0;
    if (c - b <= (int)sys->itm[b] && sys->itm[b] != 0) {
        if ((int)sys->itm[b] == c) sys->itm[b] = 0;
        else sys->itm[b]--;
    }
    for (; c < b + 12; c++) sys->itm[c] = sys->itm[c + 1];
}

/* ---------------------------------------------------------------- the game's texts */
/* "It's locked.", "The door is locked. I can't open it.", "It's locked from the other side.", "You've unlocked the door." */
enum { T_LOCKED, T_BLOCKED, T_SIDE, T_UNLOCKED, T_N_ };
static const struct { short room, mes; } tsrc[T_N_] = { { 5000, 9 }, { 3100, 0 }, { 3030, 1 }, { 3000, 3 } };
static unsigned int mtxt[128];          /* the message shown, as the game reads one (u16, 0xFFFF end) */
static unsigned short us[T_N_][256];    /* the disc's, read once (a room file is read for it) */
static unsigned us_n[T_N_];

/* text k: the translation's room text, else the disc's (the room file's message table); 0 none */
static int text(int k)
{
    unsigned char* scr = NULL;
    int len = 0, cap = 0;
    unsigned int n = 0, at;
    char file[16];
    const unsigned short* t;
    const unsigned char* rf;
    snprintf(file, sizeof(file), "RM_%04d.RDX", tsrc[k].room);
    if ((t = pc_lang_room_text(file, tsrc[k].mes, &n)) && n && n < 256) {
        memcpy(mtxt, t, 2 * n);
    } else {
        if (!us_n[k]) {
            if (!(rf = actor_room_file(tsrc[k].room, &len, &scr, &cap)) || !pc_range_ok(pc_rd32(rf + 16), sizeof(ROM_WORK32), (unsigned)len)) return 0;
            at = (unsigned int)(uintptr_t)((const ROM_WORK32*)(rf + pc_rd32(rf + 16)))->mesp;
            if (at >= (unsigned)len || !(n = pc_mes_at(rf + at, (unsigned)len - at, tsrc[k].mes)) || n >= 256) return 0;
            memcpy(us[k], rf + at + pc_rd32(rf + at + 4 + 4 * tsrc[k].mes), 2 * n);
            us_n[k] = n;
        }
        memcpy(mtxt, us[k], 2 * us_n[k]);
    }
    ((unsigned short*)mtxt)[255] = 0xFFFF;
    return 1;
}

/* message.c bhSetMessage with text k, and what hitchk.c does for a message trigger (the pad held, the message mode) */
static void say(int k)
{
    if (!text(k)) return;
    sys->mes_idx = 1;
    sys->mes_dp = mtxt;
    sys->mes_ct = sys->mes_tim = sys->mes_fls = sys->mes_sel = 0;
    sys->st_flg |= 0x200;
    sys->st_flg &= ~(0x80000 | 0x8000 | 0x4000 | 0x1000 | 0x400 | 0x800);
    sys->cb_flg &= ~(0x20000000 | 0x2000 | 0x1000);
    sys->pad_onb = sys->pad_on; sys->pad_psb = sys->pad_ps; sys->pad_oldb = sys->pad_old;
    sys->pad_ps = 0;
    sys->cb_flg |= 0x20;
    sys->st_flg |= 0x2000 | 0x4;
}

/* ---------------------------------------------------------------- the hooks */
/* every lock of item open: the last use takes the key when the game wanted it gone meanwhile (its hold flag) */
static void key_done(const ModIni* m, const PackLock* k)
{
    int c;
    for (int i = 0; i < m->nlocks; i++)
        if (m->locks[i].kind == LK_KEY && m->locks[i].item == k->item && !flag_on(m->locks[i].flag)) return;
    if (k->hold && flag_on(k->hold) && (c = bag_slot(k->item)) >= 0) {
        bag_remove(c);
        host_log("doorlock: item %d: its last lock opened, the game had used it: taken\n", k->item);
    }
}

int pc_door_lock(int trig)
{
    const ModIni* m = table();
    const PackLock* k = NULL;
    unsigned rdt;
    if (!m || !sys || trig < 0 || trig > 254) return 0;
    rdt = (unsigned)(sys->stg_no + 1) << 12 | (unsigned)(sys->rom_no & 0xFF) << 4 | (unsigned)(sys->rcase & 0xF);
    for (int i = 0; i < m->nlocks && !k; i++)
        if (m->locks[i].rdt == rdt && m->locks[i].trig == trig) k = &m->locks[i];
    if (!k || (k->kind != LK_BLOCKED && flag_on(k->flag))) return 0;
    switch (k->kind) {
    case LK_BLOCKED: say(T_BLOCKED); break;
    case LK_SIDE: say(T_SIDE); break;
    case LK_UNLOCK: flag_set(k->flag); say(T_UNLOCKED); break;
    case LK_KEY:
        if (bag_slot(k->item) < 0) { say(T_LOCKED); break; }
        flag_set(k->flag);
        say(T_UNLOCKED);
        key_done(m, k);
        break;
    }
    host_log("doorlock: %04X trigger %d: %s (flag %d%s)\n", rdt, trig,
             k->kind == LK_BLOCKED ? "blocked" : k->kind == LK_SIDE ? "locked from the other side" : k->kind == LK_UNLOCK ? "unlocked"
             : flag_on(k->flag) ? "unlocked with the key" : "locked, no key", k->flag, k->kind == LK_KEY ? (bag_slot(k->item) >= 0 ? ", key in the bag" : "") : "");
    return 1;
}

int pc_keep_item(int item)
{
    const ModIni* m = table();
    if (!m) return 0;
    for (int i = 0; i < m->nlocks; i++) {
        const PackLock* k = &m->locks[i];
        if (k->kind == LK_KEY && k->item == item && !flag_on(k->flag)) {
            if (k->hold) flag_set(k->hold);
            host_log("doorlock: item %d kept: a lock of it (%04X trigger %d) is still shut\n", item, k->rdt, k->trig);
            return 1;
        }
    }
    return 0;
}
