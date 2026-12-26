/* Quick knife (docs/ARCHITECTURE.md "Input"): while its key is held the knife is equipped and
   readied as if chosen in the inventory and aimed, so the fire button slashes; on release the
   weapon equipped before comes back once the knife is lowered again. Everything goes through
   the inventory's own WeaponSet (equipped slot sys->itm[ply*16], weapon number, the weapon
   file load, motions), so ammo, aiming, firing, the third-person pose and the co-op pose of
   the knife are the game's. Game thread: knife_pad from bhSetPad (pad.c), after tps_pad. */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/main.h"
#include "../../decomp/include/ps2/veronica/prog/sub1.h"
#include "../src/host/cheat.h"
#include "../src/host/bindings.h"   /* g_wpn_overlay */
#include "../src/host/hub.h"
#include <stdlib.h>

int pad_quick_knife(void);
int pc_in_play(const BH_PWORK* p, int scope);   /* reload_glue.c */
int pc_quick_knife_on(void);   /* the option (host.c) */

#define KNIFE 8                         /* item 8 "Combat Knife", weapon 2 (WpnTab flag 0x40000000: the knife's hit check) */
#define ID(v) ((v) >> 16 & 0x7FF)       /* item id without the ammo kind and unlimited bits */

static int state;                       /* 0 idle, 1 held, 2 released: the weapon before comes back when the knife is down,
                                           3 died with it (lost) */
static int own;                         /* we equipped it (else it was equipped already: nothing to give back) */
static int knife_slot, prev_slot, prev_id;
static int prev_wno, chr;               /* the weapon number before (-1 unknown), whose bag it is */

static unsigned int* inv(void) { return &sys->itm[sys->ply_id * 16]; }

/* normal play: our player in control; no event, door, menu, first person or attract demo (reload_glue.c) */
static int in_play(void) { return pc_in_play(plp, 0); }

/* weapon down and standing, turning, walking, running or stepping back (not the quick turn,
   stairs, pushing, ...), or in the idle animation (mode2 13, after 10 s standing: flg 0x10000 is
   its pad lock, which the aim button breaks as from standing, bhCPM0_action) */
static int at_rest(void)
{
    return in_play() && plp->mode1 == 0 && ((plp->mode2 <= 11 && !(plp->flg & 0x10000)) || plp->mode2 == 13);
}
int pc_weapon_at_rest(void) { return sys && plp && at_rest(); }   /* also the weapon shortcuts' (weapon_glue.c) */

/* the knife is drawn by its key or about to be given back: the weapon shortcuts wait (weapon_glue.c) */
int knife_busy(void) { return state || (pc_quick_knife_on() && g_cheat.noclip != 2 && pad_quick_knife()); }
int knife_drawn(void) { return state != 0; }   /* (the wheel, once up, minds only this) */
int knife_leaving(void) { return state == 2; }
int knife_in_bag(void)                          /* its slot, 0 none */
{
    int i, n = (sys->gm_flg & 0x8000000) ? 11 : 9;   /* [1] the separate slot (lighter), [2..] the grid */
    for (i = 1; i <= n; i++) if (ID(inv()[i]) == KNIFE) return i;
    return 0;
}
/* the weapon in slot was chosen with the knife out by a tap (weapon_glue.c request): that one comes when the knife goes */
void knife_next(int slot) { prev_slot = slot; prev_id = ID(inv()[slot]); own = 1; prev_wno = -1; }

static void equip(int slot)
{
    swork.pip = inv();
    WeaponSet(slot, slot);   /* as the inventory: weapon number, equipped slot, weapon file load */
}

static int before(const unsigned int* iv)   /* the slot of the weapon before, 0 it is gone */
{
    int i, n = (sys->gm_flg & 0x8000000) ? 11 : 9;
    if (ID(iv[prev_slot]) == prev_id) return prev_slot;
    for (i = 1; i <= n; i++) if (ID(iv[i]) == prev_id) return i;   /* moved */
    return 0;
}

/* dead, or a scene changed the character, with the knife still in the hand: it cannot be put away any more, so the bag and the
   weapon number say at once what was there before (a co-op guest comes back with the items it died with; the character who
   left takes up that weapon when he or she is back) */
static int lost_to;
static int lost(void)   /* 1: done */
{
    unsigned int* iv = &sys->itm[chr * 16];
    int to = prev_id ? before(iv) : 0;
    if (!own || prev_wno < 0 || iv[0] != (unsigned int)knife_slot || ID(iv[knife_slot]) != KNIFE || (prev_id && !to)) return 0;
    iv[0] = lost_to = to;
    sys->ply_wno[chr] = prev_wno;
    if (chr == sys->ply_id) plp->wpnr_no = prev_wno;
    host_log("knife: out as the player died or changed: slot %d is the weapon of character %d again\n", to, chr);
    return 1;
}

static void give_back(void)
{
    unsigned int* iv = inv();
    int to = prev_id ? before(iv) : knife_slot;   /* nothing before: the knife's slot again unequips it (WeaponSet) */
    host_log("knife: back to %s (slot %d, item %d, count %d)\n", !prev_id ? "no weapon" : to ? "the weapon before" : "nothing (it is gone), the knife stays",
             to, to && prev_id ? ID(iv[to]) : 0, to && prev_id ? iv[to] & 0xFFFF : 0);
    if (to) equip(to);
    state = 0;
}

/* RECVX_KNIFE_TRACE=1 (test aid): state, player mode and the room's enemy health every 15 frames
   while the key is held. RECVX_KNIFE_DROP=1: drawing the knife empties the previous weapon's
   slot (as if it were used up or thrown away meanwhile). */
static int knife_drop(void)
{
    static int on = -1;
    if (on < 0) on = getenv("RECVX_KNIFE_DROP") != NULL;
    return on;
}

static void trace(void)
{
    static int on = -1, n;
    float hp = 0;
    unsigned int* iv = inv();
    if (on < 0) on = getenv("RECVX_KNIFE_TRACE") != NULL;
    if (!on || n++ % 15) return;
    for (int i = 0; i < sys->ewk_n; i++) if (ene[i].flg & 1) hp += ene[i].hp;
    host_log("knife: trace state %d play %d rest %d mode %d/%d/%d/%d weapon %d inv %x %x %x %x enemy hp %.0f\n", state, in_play(), at_rest(), plp->mode0,
             plp->mode1, plp->mode2, plp->mode3, plp->wpnr_no, iv[0], iv[1], iv[2], iv[3], hp);
}

void knife_game_exit(void) { state = 0; }

/* pad.c bhSetPad, before pad_ps is derived (virtual bits) */
unsigned int knife_pad(unsigned int pad)
{
    unsigned int* iv;
    int held;
    if (!sys || !plp || pc_hub_on()) return pad;   /* (the co-op hub: no quick knife, hub.h) */
    iv = inv();
    if (state && sys->ply_id != chr) { if (state != 3) lost(); state = 0; }
    if (state && state != 3 && (plp->mode0 == 3 || plp->hp <= 0)) state = lost() ? 3 : 0;
    if (state == 3) {
        if (plp->hp <= 0 || !at_rest()) return pad;
        if (iv[0] != (unsigned int)lost_to || ID(iv[knife_slot]) != KNIFE) state = 0;
        else { iv[0] = knife_slot; give_back(); }   /* alive after all (Infinite Health), or a guest is back: what the bag says into the hand */
    }
    if (state && (iv[0] != (unsigned int)knife_slot || ID(iv[knife_slot]) != KNIFE)) {
        host_log("knife: weapon changed elsewhere, nothing to give back\n");   /* inventory, script */
        state = 0;
    }
    held = pc_quick_knife_on() && g_cheat.noclip != 2 && !g_wpn_overlay && pad_quick_knife();   /* not while the weapon wheel is up */
    if (held) trace();
    if (held && state == 2) state = 1;
    if (held && !state && at_rest()) {
        if ((knife_slot = knife_in_bag())) {
            state = 1;
            chr = sys->ply_id;
            prev_wno = plp->wpnr_no;
            own = iv[0] != (unsigned int)knife_slot;
            prev_slot = iv[0];
            prev_id = prev_slot ? ID(iv[prev_slot]) : 0;
            host_log("knife: drawn from slot %d (before: slot %d, item %d, count %d)\n", knife_slot, prev_slot, prev_id, prev_id ? iv[prev_slot] & 0xFFFF : 0);
            if (own) equip(knife_slot);
            if (own && prev_id && knife_drop()) iv[prev_slot] = 0;
        }
    }
    if (state == 1 && !held) {
        state = own ? 2 : 0;
        host_log("knife: released in mode %d/%d%s\n", plp->mode1, plp->mode2, own ? "" : " (it was equipped before: it stays)");
    }
    if (state == 2 && at_rest()) give_back();   /* after the swing: the game lowers the knife first */
    if (state == 1 && in_play()) pad |= 0x10;   /* readied: fire slashes */
    return pad;
}
