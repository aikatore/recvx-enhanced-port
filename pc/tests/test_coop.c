/* Co-op packet checks (pc/src/net/coop_proto.c, docs/COOP.md "Security"): every event type
   with malformed fields, bad datagrams, transfers, the event ring, the join code and the room
   script checks of world events - each rejected without changing anything - then a fuzz loop of
   random and mutated datagrams. */
#include "../src/net/coop_proto.h"
#include "../src/host/enemymdl.h"
#include "../src/host/coop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <math.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static const char* CODE = "ABCD2345";

/* ---------------------------------------------------------------- events */
static Event ev(int type)
{
    Event e;
    memset(&e, 0, sizeof(e));
    e.id = 1;
    e.type = type;
    switch (type) {
    case EV_ENE_HIT: { int k; for (k = 0; k < 6; k++) e.u.eh.jnt[k] = -1; e.u.eh.jnt[0] = 3; e.u.eh.dam[0] = 10; e.u.eh.wpnr_no = 3; e.u.eh.flg = 4; break; }
    case EV_PLY_HIT: e.u.ph.hp_delta = 10; e.u.ph.mode[0] = 2; break;
    case EV_BLOB: case EV_ESTATE: e.u.blob.tid = 1; e.u.blob.total = 2100; e.u.blob.off = 64; e.u.blob.len = 64; break;
    case EV_FLAGS: e.u.fl.n = 2; e.u.fl.word[0] = 3; e.u.fl.word[1] = 119; e.u.fl.set[0] = 1; break;
    case EV_PICKUP: e.u.pk.item = 12; e.u.pk.bit = 146; break;
    case EV_LOST: e.u.lost.item = 82; break;
    case EV_GRAB: case EV_UNGRAB: case EV_ENEOWN: e.idx = 1; e.u.gr.child = 255; e.u.gr.state = 1; e.u.gr.mdl = 0; e.u.gr.cmdl = -1; e.u.gr.mnw = 400; e.u.gr.cmnw = MNW_KEEP; e.u.gr.tid = 3; break;
    case EV_TRIG: e.u.tr.set = 1; e.u.tr.bit = 110; e.u.tr.n = 20; e.u.tr.last = 1; e.u.tr.start = 0x290; break;
    case EV_TRADE: e.u.td.op = TD_OFFER; e.u.td.tid = 7; e.u.td.entry = 12 << 16 | 15; break;
    case EV_BOX: case EV_BOXFIX: e.u.bx.nrm = 1; e.u.bx.nadd = 1; e.u.bx.w[0] = 5 << 16 | 30; e.u.bx.w[1] = 0x1006 << 16 | 6; break;
    case EV_SPAWN: e.idx = 40; e.u.sp.room = 1040; e.u.sp.px = 1; break;
    case EV_EOPTS: e.u.eo.extra = 2; e.u.eo.seed = 123; break;
    case EV_ATR: e.u.at.kind = ATR_WAL; e.u.at.n = 2; e.u.at.ix[0] = 8; e.u.at.ix[1] = 46; e.u.at.r[1].type = 1; break;
    case EV_GRANT: e.stg = 0; e.rom = 3; e.u.gt.item = 9; e.u.gt.count = 12; e.u.gt.p[0] = 22; e.u.gt.p[2] = -93.5f; break;
    case EV_TSCREEN: e.u.ts.op = TS_STATE; e.u.ts.slots = 8; e.u.ts.cell = 2; e.u.ts.pcell = TSC_NONE; e.u.ts.eq = 0; e.u.ts.sid = 9;
                     e.u.ts.give = 12 << 16 | 15; e.u.ts.inv[0] = 0x1005 << 16 | 6; e.u.ts.inv[2] = 12 << 16 | 15; break;
    case EV_OWN: e.u.blob.total = COOP_OWN_SIZE; e.u.blob.off = 1536; e.u.blob.len = 28; e.u.blob.pad = 1; break;
    case EV_GONE: e.u.gn.n = 2; e.u.gn.slot[0] = 3; e.u.gn.id[0] = 1; e.u.gn.slot[1] = 30; e.u.gn.id[1] = 1; break;
    case EV_SKIP: e.stg = 0; e.rom = 2; e.u.sk.op = SKIP_GO; break;
    case EV_CASTOFF: e.u.co.at = 4 * COOP_CASTOFF_CHUNK; e.u.co.n = 9; e.u.co.bits[0] = 0x5A; break;
    case EV_EMODEL: e.u.em.v[0] = EM_IMPORT; e.u.em.key[0] = 0x9E3779B9u; e.u.em.v[2] = EM_MODEL + 17; e.u.em.v[3] = EM_RANDOM_UC_ZOMBIE; break;
    case EV_BRSEED: memcpy(e.u.br.str, "R840-T1C0-XXHH4HZZZMEZ9H0007JZZZZZZZ5ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ", COOP_BR_STR);
                    memcpy(e.u.br.dig, "8465e8280f3a", COOP_BR_DIG); break;
    case EV_FX: e.idx = 4; e.u.fx.id = 350; e.u.fx.flg = 1; e.u.fx.owner = 4; e.u.fx.txp = 0; e.u.fx.mlw = -1; e.u.fx.stflg = 0x20; e.u.fx.tex_id = 7;   /* a zombie's vomit */
        coop_fx_put(&e.u.fx.exp0, &e.u.fx.refs, FXR_EXP0, FX_NONE); e.u.fx.s[0] = 896; break;
    }
    return e;
}
static int host_sends(int t) { return t != EV_GONE && t != EV_OWN; }
static int guest_sends(int t) { return t != EV_BLOB && t != EV_BOXFIX && t != EV_EOPTS && t != EV_SKIP && t != EV_BRSEED && t != EV_CASTOFF && t != EV_EMODEL; }

/* a generic EV_FX of effect `id` as its FxRule allows it (any rule's for an id without one) */
static Event fx_sample(int id)
{
    const FxRule* s = coop_fx_rule(id) ? coop_fx_rule(id) : coop_fx_rule(5);
    Event e = ev(EV_FX);
    memset(&e.u.fx, 0, sizeof(e.u.fx));
    e.idx = 0;
    e.u.fx.id = (uint16_t)id;
    while (s->types && !(s->types >> e.u.fx.type & 1)) e.u.fx.type++;
    e.u.fx.flr_no = s->flr_min > 0 ? s->flr_min : s->flr_max < 0 ? s->flr_max : 0;
    e.u.fx.lkono = s->lk_min;
    e.u.fx.flg = 1 | s->flg | (s->refs & FXF_LINK_REQ ? 0x80 : 0);
    if (s->refs & (FXF_LINK_REQ | FXF_LKWK)) e.idx = 3;
    else coop_fx_put(&e.idx, &e.u.fx.refs, FXR_IDX, FX_NONE);
    e.u.fx.txp = s->refs & FXF_TXP ? 1 : -1;
    e.u.fx.stflg = s->refs & FXF_TXP ? 0x20 : 0;
    e.u.fx.tex_id = s->refs & FXF_TXP ? 2 : -1;
    e.u.fx.mlw = s->refs & FXF_MLW ? 2 : -1;
    if (s->refs & (FXF_TXP | FXF_MLW)) e.u.fx.owner = 4;
    else coop_fx_put(&e.u.fx.owner, &e.u.fx.refs, FXR_OWNER, FX_NONE);
    if (s->refs & FXF_EXP0) e.u.fx.exp0 = 5;
    else coop_fx_put(&e.u.fx.exp0, &e.u.fx.refs, FXR_EXP0, FX_NONE);
    if (s->refs & FXF_EXP1) { e.u.fx.x1 = 9; e.u.fx.owner = 1; e.u.fx.refs &= ~FXR_OWNER; }   /* (Alexia 1's fire manager: her exp0 0x20) */
    if (s->refs & FXF_AO) e.u.fx.ao[1] = 16384;
    e.u.fx.s[0] = e.u.fx.s[1] = e.u.fx.s[2] = 256;
    return e;
}

/* a malformed variant of a valid event must be rejected */
#define BAD(type, from_host, stmt) do { Event e_ = ev(type); Event* e = &e_; stmt; CHECK(coop_check_event(e, from_host) != COOP_OK); } while (0)
#define GOOD(type, from_host, stmt) do { Event e_ = ev(type); Event* e = &e_; stmt; CHECK(coop_check_event(e, from_host) == COOP_OK); } while (0)

static void test_events(void)
{
    int t;
    for (t = 1; t < EV_TYPES; t++) {   /* every type: the sample passes from the side that sends it, not from the other */
        Event e = ev(t);
        if (host_sends(t)) CHECK(coop_check_event(&e, 1) == COOP_OK);
        if (guest_sends(t)) CHECK(coop_check_event(&e, 0) == COOP_OK);
        if (!host_sends(t)) CHECK(coop_check_event(&e, 1) == COOP_BAD_DIR);
        if (!guest_sends(t)) CHECK(coop_check_event(&e, 0) == COOP_BAD_DIR);
    }
    BAD(0, 1, (void)0);
    BAD(EV_TYPES, 1, (void)0);
    BAD(200, 0, (void)0);
    /* B2: hit joints 0..63 (dam[64]) or the absent sentinel, damage bounded, only the hit bits */
    BAD(EV_ENE_HIT, 0, e->u.eh.jnt[0] = 64);
    BAD(EV_ENE_HIT, 0, e->u.eh.jnt[2] = 127);
    BAD(EV_ENE_HIT, 0, e->u.eh.jnt[5] = -2);
    BAD(EV_ENE_HIT, 0, e->u.eh.dam[0] = -5);
    BAD(EV_ENE_HIT, 0, e->u.eh.dam[0] = 1 << 30);
    BAD(EV_ENE_HIT, 0, e->u.eh.dam[1] = 5);              /* damage on an absent joint */
    BAD(EV_ENE_HIT, 0, e->u.eh.flg = 0x80);
    BAD(EV_ENE_HIT, 0, e->u.eh.flg = 4 | COOP_HIT_AIM | 0x100);   /* the aim height is at_flg 0xE << 8, nothing else */
    BAD(EV_ENE_HIT, 0, e->u.eh.flg = 4 | 0x8000);      /* (59) a push is no hit */
    {   /* (protocol 59) "Break Free Pushes Enemies": a push for the runner from dp, no joints, damage or hit bits */
        Event e = ev(EV_ENE_HIT);
        int k;
        for (k = 0; k < 6; k++) { e.u.eh.jnt[k] = -1; e.u.eh.dam[k] = 0; }
        e.u.eh.flg = COOP_HIT_SHOVE; e.u.eh.wpnr_no = 0; e.u.eh.djnt_no = -1;
        CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        e.u.eh.flg = COOP_HIT_SHOVE | COOP_HIT_FWD; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.eh.flg = COOP_HIT_SHOVE | 0x10000u; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);   /* (59..61 COOP_HIT_MARK: gone in 62) */
        e.u.eh.flg = COOP_HIT_SHOVE | COOP_HIT_AIM; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);
        e.u.eh.flg = COOP_HIT_SHOVE; e.u.eh.comb_flg = 0x10; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);
        e.u.eh.comb_flg = 0; e.u.eh.jnt[0] = 3; e.u.eh.dam[0] = 10; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);
    }
    { Event e = ev(EV_ENE_HIT); e.u.eh.flg = 4 | COOP_HIT_AIM | COOP_HIT_FWD; CHECK(coop_check_event(&e, 1) == COOP_OK); }   /* (56) passed on to the runner */
    { Event e = ev(EV_ENE_HIT); e.u.eh.flg = 4 | COOP_HIT_AIM | 0xE00; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    { Event e = ev(EV_ENE_HIT); e.u.eh.flg = 4 | COOP_HIT_AIM | 0x400 | COOP_HIT_PRECISE; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    BAD(EV_ENE_HIT, 0, e->u.eh.comb_flg = 0x81);
    BAD(EV_ENE_HIT, 0, e->u.eh.wpnr_no = 23);
    BAD(EV_ENE_HIT, 0, e->u.eh.djnt_no = 64);
    BAD(EV_ENE_HIT, 0, e->idx = 255);                    /* slots 0..254 (protocol 24) */
    { Event e = ev(EV_ENE_HIT); e.idx = 254; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    BAD(EV_ENE_HIT, 0, e->u.eh.dv[1] = NAN);
    BAD(EV_ENE_HIT, 0, e->u.eh.dp[0] = INFINITY);
    BAD(EV_PLY_HIT, 1, e->u.ph.hp_delta = -1);
    BAD(EV_PLY_HIT, 1, e->u.ph.hp_delta = 5000);
    BAD(EV_PLY_HIT, 1, e->u.ph.dv[2] = NAN);
    /* B6: chunk lengths and offsets */
    BAD(EV_BLOB, 1, e->u.blob.len = 65);
    BAD(EV_BLOB, 1, e->u.blob.len = 0);
    BAD(EV_BLOB, 1, e->u.blob.off = 30);
    BAD(EV_BLOB, 1, e->u.blob.off = 2100);
    BAD(EV_BLOB, 1, (e->u.blob.off = 2048, e->u.blob.len = 64));   /* past the end */
    BAD(EV_BLOB, 1, e->u.blob.len = 10);                          /* short, not the last chunk */
    BAD(EV_BLOB, 1, e->u.blob.total = 0);
    BAD(EV_ESTATE, 0, e->u.blob.len = 200);
    /* B1: flag words */
    BAD(EV_FLAGS, 0, e->u.fl.n = 0);
    BAD(EV_FLAGS, 0, e->u.fl.n = 7);
    BAD(EV_FLAGS, 0, e->u.fl.n = 255);
    BAD(EV_FLAGS, 0, e->u.fl.word[1] = 120 + ENEMY_XDEAD_WORDS);   /* (120..: the extras' dead flags) */
    { Event e = ev(EV_FLAGS); e.u.fl.word[1] = 120 + ENEMY_XDEAD_WORDS - 1; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    BAD(EV_FLAGS, 1, e->u.fl.word[0] = 255);
    BAD(EV_PICKUP, 0, e->u.pk.item = 156);
    BAD(EV_PICKUP, 0, e->u.pk.bit = 512);
    BAD(EV_PICKUP, 0, e->u.pk.bit = -2);
    BAD(EV_PICKUP, 0, e->u.pk.undo = 1);                  /* only the host settles a spot both took */
    BAD(EV_PICKUP, 1, e->u.pk.undo = 2);
    BAD(EV_PICKUP, 1, (e->u.pk.undo = 1, e->u.pk.bit = -1));
    { Event u = ev(EV_PICKUP); u.u.pk.undo = 1; u.u.pk.item = 0; CHECK(coop_check_event(&u, 1) == COOP_OK); }
    BAD(EV_LOST, 0, e->u.lost.item = 0);
    BAD(EV_LOST, 0, e->u.lost.item = 200);
    /* B3: grabs */
    BAD(EV_GRAB, 1, e->idx = 255);
    { Event e = ev(EV_GRAB); e.idx = 254; e.u.gr.child = 200; CHECK(coop_check_event(&e, 1) == COOP_OK); }   /* any child byte: a slot or 255 none */
    BAD(EV_GRAB, 1, e->u.gr.mdl = 16);
    BAD(EV_GRAB, 1, e->u.gr.cmdl = -2);
    BAD(EV_GRAB, 1, e->u.gr.mnw = 512);
    BAD(EV_GRAB, 1, e->u.gr.mnw = -100);
    BAD(EV_GRAB, 1, e->u.gr.state = 2);
    BAD(EV_UNGRAB, 0, e->u.gr.state = 3);
    BAD(EV_ENEOWN, 1, e->u.gr.state = 3);   /* (53) the hand-in: the guest claims (3), the host answers (4) */
    BAD(EV_ENEOWN, 0, e->u.gr.state = 4);
    BAD(EV_ENEOWN, 0, e->u.gr.state = 5);                 /* (56) the room's runner: child COOP_ROOM_* ... */
    BAD(EV_ENEOWN, 0, (e->u.gr.state = 5, e->u.gr.child = COOP_ROOM_CLAIM));   /* ... the host asks for the claims */
    BAD(EV_ENEOWN, 0, (e->u.gr.state = 5, e->u.gr.child = COOP_ROOM_HOST));    /* ... the host's verdict */
    BAD(EV_ENEOWN, 1, (e->u.gr.state = 5, e->u.gr.child = COOP_ROOM_DONE));    /* ... the guest's claims are in */
    BAD(EV_ENEOWN, 1, (e->u.gr.state = 5, e->u.gr.child = COOP_ROOM_GUEST));
    BAD(EV_ENEOWN, 1, e->u.gr.state = 7);
    BAD(EV_ENEOWN, 1, e->u.gr.pset = 2);                   /* (56) pset: the giver leaves */
    {
        Event e = ev(EV_ENEOWN);
        e.u.gr.state = 5; e.u.gr.child = COOP_ROOM_CLAIM; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.gr.child = COOP_ROOM_HOST; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.gr.child = COOP_ROOM_DONE; CHECK(coop_check_event(&e, 0) == COOP_OK);
        e = ev(EV_ENEOWN); e.u.gr.state = 6; CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        e = ev(EV_ENEOWN); e.u.gr.pset = 1; e.u.gr.tid = 0; CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
    }
    { Event e = ev(EV_ENEOWN); e.u.gr.state = 3; CHECK(coop_check_event(&e, 0) == COOP_OK); e.u.gr.state = 4; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    BAD(EV_ENEOWN, 0, e->idx = 255);
    { Event e = ev(EV_UNGRAB); e.u.gr.state = 2; CHECK(coop_check_event(&e, 1) == COOP_OK); }   /* (46) the grab is over, kept */
    BAD(EV_UNGRAB, 0, e->u.gr.cmnw = 0x7000);
    /* B5: world events */
    BAD(EV_TRIG, 0, e->u.tr.set = 4);                 /* rm_flg: no world flag */
    BAD(EV_TRIG, 0, e->u.tr.set = 0);
    BAD(EV_TRIG, 0, e->u.tr.bit = 1024);
    BAD(EV_TRIG, 0, (e->u.tr.set = 8, e->u.tr.bit = 256));
    BAD(EV_TRIG, 0, (e->u.tr.set = 2, e->u.tr.bit = 600));
    BAD(EV_TRIG, 0, e->u.tr.val = 2);
    BAD(EV_TRIG, 0, e->u.tr.n = 0);
    BAD(EV_TRIG, 0, e->u.tr.n = COOP_TRIG_OPS + 1);
    BAD(EV_TRIG, 0, e->u.tr.first = 5);
    BAD(EV_TRIG, 0, (e->u.tr.first = 24, e->u.tr.n = 20));
    BAD(EV_TRIG, 0, e->u.tr.last = 0);
    /* B9: item words */
    BAD(EV_TRADE, 0, e->u.td.op = 0);
    BAD(EV_TRADE, 0, e->u.td.op = 5);
    BAD(EV_TRADE, 0, e->u.td.yes = 3);
    BAD(EV_TRADE, 0, e->u.td.entry = 0);
    BAD(EV_TRADE, 0, e->u.td.entry = 156 << 16 | 1);
    BAD(EV_TRADE, 0, e->u.td.entry = 12 << 16 | 1000);
    /* EV_OWN (protocol 16): chunks of the guest's COOP_OWN_SIZE items, pad 0/1; EV_BLOB's pad 0..2 (protocol 22: 2 a shared
       game over's continue), EV_ESTATE's 0 */
    BAD(EV_OWN, 0, e->u.blob.total = COOP_OWN_SIZE + 64);
    BAD(EV_OWN, 0, e->u.blob.total = 2100);
    BAD(EV_OWN, 0, e->u.blob.pad = 2);
    BAD(EV_OWN, 0, e->u.blob.off = 1600);
    BAD(EV_OWN, 0, e->u.blob.off = 1500);
    BAD(EV_OWN, 0, (e->u.blob.off = 64, e->u.blob.len = 28));   /* short, not the last chunk */
    BAD(EV_BLOB, 1, e->u.blob.pad = 3);
    BAD(EV_ESTATE, 1, e->u.blob.pad = 1);
    { Event e = ev(EV_BLOB); e.u.blob.pad = 1; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    { Event e = ev(EV_BLOB); e.u.blob.pad = 2; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    { Event e = ev(EV_OWN); e.u.blob.tid = 40000; CHECK(coop_check_event(&e, 0) == COOP_OK); }   /* protocol 22: the guest's last loaded state */
    /* EV_SKIP (protocol 19): the host's "skip now", SKIP_GO only, in a room of the save format */
    BAD(EV_SKIP, 1, e->u.sk.op = 0);
    BAD(EV_SKIP, 1, e->u.sk.op = SKIP_GO + 1);
    BAD(EV_SKIP, 1, e->stg = 10);
    BAD(EV_SKIP, 1, e->rom = 100);
    BAD(EV_SKIP, 0, (void)0);                            /* the guest never decides */
    /* EV_BRSEED (protocol 30): the host's BioRand seed string in BioRand's alphabet, its CLI digest in lower-case hex;
       either may be all zero (unknown) */
    BAD(EV_BRSEED, 0, (void)0);                          /* the host's only */
    BAD(EV_BRSEED, 1, e->u.br.str[20] = 'I');            /* not in the alphabet */
    BAD(EV_BRSEED, 1, e->u.br.str[20] = 'h');            /* lower case: the receiver takes what BioRand writes */
    BAD(EV_BRSEED, 1, e->u.br.str[67] = 0);              /* short */
    BAD(EV_BRSEED, 1, e->u.br.str[0] = 'S');
    BAD(EV_BRSEED, 1, e->u.br.str[4] = 'A');
    BAD(EV_BRSEED, 1, e->u.br.str[9] = '0');
    BAD(EV_BRSEED, 1, e->u.br.dig[3] = 'E');
    BAD(EV_BRSEED, 1, e->u.br.dig[11] = 0);
    BAD(EV_BRSEED, 1, e->u.br.dig[0] = '\n');
    { Event e = ev(EV_BRSEED); memset(e.u.br.str, 0, sizeof(e.u.br.str)); CHECK(coop_check_event(&e, 1) == COOP_OK); }   /* unknown */
    { Event e = ev(EV_BRSEED); memset(e.u.br.dig, 0, sizeof(e.u.br.dig)); CHECK(coop_check_event(&e, 1) == COOP_OK); }
    /* EV_CASTOFF (protocol 31): a chunk of the host's "Custom" list, in place; EV_EOPTS's cast_all 2 */
    BAD(EV_CASTOFF, 0, (void)0);                         /* the host's only */
    BAD(EV_CASTOFF, 1, e->u.co.n = 0);
    BAD(EV_CASTOFF, 1, e->u.co.n = COOP_CASTOFF_CHUNK + 1);
    BAD(EV_CASTOFF, 1, e->u.co.n = 17);                  /* past the list's end */
    BAD(EV_CASTOFF, 1, e->u.co.at = 3);                  /* not a chunk's start */
    BAD(EV_CASTOFF, 1, e->u.co.at = 5 * COOP_CASTOFF_CHUNK);
    BAD(EV_CASTOFF, 1, e->u.co.pad = 1);
    { Event e = ev(EV_CASTOFF); e.u.co.at = 0; e.u.co.n = COOP_CASTOFF_CHUNK; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    /* EV_EMODEL (protocol 61): the host's "Enemy Models" */
    BAD(EV_EMODEL, 0, (void)0);                          /* the host's only */
    BAD(EV_EMODEL, 1, e->u.em.v[1] = EM_RANDOM_END);
    BAD(EV_EMODEL, 1, e->u.em.v[1] = EM_MODEL + ACTOR_MODELS);
    BAD(EV_EMODEL, 1, e->u.em.v[1] = EM_IMPORT + ACTOR_IMPORT_MAX);
    BAD(EV_EMODEL, 1, e->u.em.v[EM_CATS] = 1);           /* past the categories */
    BAD(EV_EMODEL, 1, e->u.em.v[0] = EM_IMPORT + 40);    /* (protocol 62) an import goes by its key, never by the host's index */
    BAD(EV_EMODEL, 1, e->u.em.key[0] = 0);               /* ... with one */
    BAD(EV_EMODEL, 1, e->u.em.key[2] = 7);               /* ... and only an import has one */
    { Event e = ev(EV_EOPTS); e.u.eo.cast_all = 2; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    { Event e = ev(EV_EOPTS); e.u.eo.variety = 2; e.u.eo.types = ENEMY_TYPES_MAX; e.u.eo.extra = ENEMY_EXTRA_MAX; memset(e.u.eo.rate, ENEMY_RATE_MAX, ENEMY_RATE_N); CHECK(coop_check_event(&e, 1) == COOP_OK); }   /* (protocol 38) */
    /* EV_GONE: 1..COOP_GONE_MAX enemy slots below COOP_ENE_SLOTS, a room case */
    BAD(EV_GONE, 0, e->u.gn.n = 0);
    BAD(EV_GONE, 0, e->u.gn.n = COOP_GONE_MAX + 1);
    BAD(EV_GONE, 0, e->u.gn.slot[1] = 255);
    { Event e = ev(EV_GONE); e.u.gn.slot[0] = 254; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    BAD(EV_GONE, 0, e->idx = 10);
    /* EV_TSCREEN: ops, cells 0..9, grid sizes 8/10, item words; the host commits (SWAP, QUERY), the guest answers (DONE) */
    BAD(EV_TSCREEN, 0, e->u.ts.op = 0);
    BAD(EV_TSCREEN, 1, e->u.ts.op = TS_DECLINE + 1);
    BAD(EV_TSCREEN, 0, e->u.ts.op = TS_SWAP);
    BAD(EV_TSCREEN, 0, e->u.ts.op = TS_QUERY);
    BAD(EV_TSCREEN, 1, e->u.ts.op = TS_DONE);
    BAD(EV_TSCREEN, 0, e->u.ts.cell = 10);
    BAD(EV_TSCREEN, 1, e->u.ts.pcell = 200);
    BAD(EV_TSCREEN, 0, e->u.ts.eq = 12);
    BAD(EV_TSCREEN, 0, e->u.ts.slots = 9);
    BAD(EV_TSCREEN, 1, e->u.ts.ready = 2);
    BAD(EV_TSCREEN, 0, e->u.ts.yes = 2);
    BAD(EV_TSCREEN, 0, e->u.ts.why = TS_WHY_MAX);
    BAD(EV_TSCREEN, 1, e->u.ts.give = 156 << 16 | 1);
    BAD(EV_TSCREEN, 0, e->u.ts.take = 5 << 16 | 1000);
    BAD(EV_TSCREEN, 1, e->u.ts.inv[9] = 0xFF0001);
    {   /* the other ops pass from their side; an empty word (0) is no item */
        Event e = ev(EV_TSCREEN);
        e.u.ts.op = TS_SWAP; e.u.ts.slots = 0; e.u.ts.take = 0; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.ts.op = TS_DONE; e.u.ts.why = 3; CHECK(coop_check_event(&e, 0) == COOP_OK);
        e.u.ts.op = TS_REQ; CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        /* protocol 17: an item request (either side) names a cell and its item, or withdraws with neither; a decline names both */
        e = ev(EV_TSCREEN);
        e.u.ts.op = TS_WANT; e.u.ts.cell = 3; e.u.ts.take = 0x170001; CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        e.u.ts.op = TS_DECLINE; CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        e.u.ts.op = TS_WANT; e.u.ts.cell = TSC_NONE; e.u.ts.take = 0; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.ts.take = 0x170001; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);                     /* withdrawn, but an item */
        e.u.ts.cell = 3; e.u.ts.take = 0; CHECK(coop_check_event(&e, 0) == COOP_BAD_FIELD);          /* a cell, no item */
        e.u.ts.cell = 10; e.u.ts.take = 0x170001; CHECK(coop_check_event(&e, 0) == COOP_BAD_FIELD);  /* no such cell */
        e.u.ts.cell = 3; e.u.ts.take = 156 << 16 | 1; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD); /* no such item */
        e.u.ts.take = 0x17 << 16 | 1000; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);          /* count */
        e.u.ts.op = TS_DECLINE; e.u.ts.cell = TSC_NONE; e.u.ts.take = 0x170001; CHECK(coop_check_event(&e, 0) == COOP_BAD_FIELD);
        e.u.ts.cell = 2; e.u.ts.take = 0; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);
    }
    BAD(EV_BOX, 0, e->u.bx.nrm = 0 * (e->u.bx.nadd = 0));
    BAD(EV_BOX, 0, e->u.bx.nadd = 16);
    BAD(EV_BOX, 0, e->u.bx.w[0] = 0);
    BAD(EV_BOX, 0, e->u.bx.w[1] = 0xFF0001);
    BAD(EV_BOX, 1, e->u.bx.w[0] = 5 << 16 | 0xFFFF);
    BAD(EV_SPAWN, 1, e->idx = 255);
    BAD(EV_SPAWN, 1, e->u.sp.pz = NAN);
    BAD(EV_SPAWN, 1, e->u.sp.dead = ENEMY_XDEAD_BASE - 1);   /* an extra enemy's dead flag: 0 (none) or ENEMY_XDEAD_BASE + its bit */
    BAD(EV_SPAWN, 1, e->u.sp.dead = ENEMY_XDEAD_BASE + ENEMY_XDEAD_WORDS * 32);
    { Event e = ev(EV_SPAWN); e.u.sp.dead = ENEMY_XDEAD_BASE + ENEMY_XDEAD_WORDS * 32 - 1; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    /* the host's randomizer result (protocol 52): SPAWN_NOTE_DONE with up to 128 notes, SPAWN_NOTE_RAND for a record 0..127 */
    BAD(EV_SPAWN, 1, e->u.sp.pad = 1);
    BAD(EV_SPAWN, 1, e->u.sp.pad = SPAWN_NOTE_DONE + 1);
    BAD(EV_SPAWN, 1, (e->u.sp.pad = SPAWN_NOTE_DONE, e->u.sp.rec = 129));
    BAD(EV_SPAWN, 1, (e->u.sp.pad = SPAWN_NOTE_RAND, e->idx = 128));
    { Event e = ev(EV_SPAWN); e.u.sp.pad = SPAWN_NOTE_DONE; e.u.sp.rec = 128; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    { Event e = ev(EV_SPAWN); e.u.sp.pad = SPAWN_NOTE_RAND; e.idx = 127; CHECK(coop_check_event(&e, 1) == COOP_OK); }
    /* (53) the guest's own extras of a room load: SPAWN_NOTE_XDONE with 0..ENEMY_EXTRA_MAX or SPAWN_XDONE_NONE, only from the guest */
    BAD(EV_SPAWN, 1, (e->u.sp.pad = SPAWN_NOTE_XDONE, e->u.sp.rec = 2));
    BAD(EV_SPAWN, 0, (e->u.sp.pad = SPAWN_NOTE_XDONE, e->u.sp.rec = ENEMY_EXTRA_MAX + 1));
    BAD(EV_SPAWN, 0, e->u.sp.pad = SPAWN_NOTE_XDONE + 1);
    { Event e = ev(EV_SPAWN); e.u.sp.pad = SPAWN_NOTE_XDONE; e.u.sp.rec = SPAWN_XDONE_NONE; CHECK(coop_check_event(&e, 0) == COOP_OK);
      e.u.sp.rec = ENEMY_EXTRA_MAX; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    /* the record type indexes its enemy's tables (en01 *Type[16], en13/14 BrainType[2], en18 InitAction[10] ...), the floor
       rom->grand[flr + 2] (32): either way, from either side */
    BAD(EV_SPAWN, 1, (e->u.sp.id = 1, e->u.sp.type = 200, e->u.sp.flr = -100));
    BAD(EV_SPAWN, 0, (e->u.sp.id = 1, e->u.sp.type = 200));
    BAD(EV_SPAWN, 0, e->u.sp.flr = -3);
    BAD(EV_SPAWN, 1, e->u.sp.flr = 30);
    { Event e = ev(EV_SPAWN); e.u.sp.flr = -2; CHECK(coop_check_event(&e, 1) == COOP_OK); e.u.sp.flr = 29; CHECK(coop_check_event(&e, 0) == COOP_OK); }
    {
        static const int T[][2] = { { 1, 16 }, { 3, 8 }, { 4, 3 }, { 5, 8 }, { 6, 1 }, { 7, 5 }, { 9, 11 }, { 11, 5 }, { 12, 2 }, { 13, 2 }, { 14, 2 },
                                    { 18, 10 }, { 19, 3 }, { 22, 1 }, { 23, 2 }, { 24, 1 }, { 30, 1 }, { 54, 1 }, { 55, 1 } };
        int k;
        for (k = 0; k < (int)(sizeof(T) / sizeof(T[0])); k++) {
            Event e = ev(EV_SPAWN);
            e.u.sp.id = (unsigned char)T[k][0];
            e.u.sp.type = (unsigned char)(T[k][1] - 1); CHECK(coop_check_event(&e, 1) == COOP_OK && coop_check_event(&e, 0) == COOP_OK);
            e.u.sp.type = (unsigned char)T[k][1]; CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD && coop_check_event(&e, 0) == COOP_BAD_FIELD);
            CHECK(!coop_ene_type_ok(T[k][0], T[k][1]) && coop_ene_type_ok(T[k][0], 0));
        }
        CHECK(coop_ene_type_ok(71, 5) && coop_ene_type_ok(29, 3) && coop_ene_type_ok(20, 255));   /* (no table by type: the disc's own types) */
    }
    BAD(EV_EOPTS, 1, e->u.eo.extra = ENEMY_EXTRA_MAX + 1);
    BAD(EV_EOPTS, 1, e->u.eo.seed = -1);
    BAD(EV_EOPTS, 1, e->u.eo.rand = 2);
    BAD(EV_EOPTS, 1, e->u.eo.variety = 3);
    BAD(EV_EOPTS, 1, e->u.eo.types = ENEMY_TYPES_MAX + 1);
    BAD(EV_EOPTS, 1, e->u.eo.types = -1);
    BAD(EV_EOPTS, 1, e->u.eo.rate[ENEMY_RATE_N - 1] = ENEMY_RATE_MAX + 1);
    BAD(EV_EOPTS, 1, e->u.eo.events = -1);
    BAD(EV_EOPTS, 1, e->u.eo.cast = 2);
    BAD(EV_EOPTS, 1, e->u.eo.cast_all = 3);
    BAD(EV_EOPTS, 1, e->u.eo.cast_assign = -1);
    BAD(EV_EOPTS, 1, e->u.eo.cast_imports = 2);
    BAD(EV_EOPTS, 1, e->u.eo.voices = 2);
    /* EV_FX: an effect number the game has, references to an enemy slot or FX_*, finite floats; bursts bounded */
    /* EV_GRANT: an item the game has, a floor, a count, a room, a position the save region can hold */
    BAD(EV_GRANT, 0, e->u.gt.item = 0);
    BAD(EV_GRANT, 1, e->u.gt.item = 156);
    BAD(EV_GRANT, 0, e->u.gt.flr_no = -1);
    BAD(EV_GRANT, 0, e->u.gt.flr_no = 64);
    BAD(EV_GRANT, 0, e->u.gt.flr_no = 30);   /* 6 bits of a floor -2..29: 0..29, 62, 63 */
    BAD(EV_GRANT, 1, e->u.gt.flr_no = 61);
    GOOD(EV_GRANT, 0, e->u.gt.flr_no = 29);
    GOOD(EV_GRANT, 1, e->u.gt.flr_no = 62);
    GOOD(EV_GRANT, 0, e->u.gt.flr_no = 63);
    BAD(EV_GRANT, 1, e->u.gt.count = 1000);
    BAD(EV_GRANT, 0, e->stg = 10);
    BAD(EV_GRANT, 0, e->rom = 100);
    BAD(EV_GRANT, 1, e->u.gt.p[1] = NAN);
    BAD(EV_GRANT, 0, e->u.gt.p[2] = 321);
    BAD(EV_GRANT, 0, e->u.gt.p[0] = -400);
    BAD(EV_FX, 0, e->u.fx.id = 400);
    BAD(EV_FX, 1, e->u.fx.refs &= ~FXR_IDX; e->idx = 255);   /* a slot byte (no FXR bit): 0..254 */
    BAD(EV_FX, 1, e->u.fx.owner = 255);
    BAD(EV_FX, 1, e->u.fx.refs |= FXR_OWNER; e->u.fx.owner = 3);   /* an FX_* byte: 0..2 */
    BAD(EV_FX, 1, e->u.fx.exp0 = 200);
    BAD(EV_FX, 1, e->u.fx.refs |= 8);
    {   /* references round trip: slots 0..254 and FX_* */
        Event e = ev(EV_FX);
        int r[] = { 0, 127, 128, 253, 254, FX_RECEIVER, FX_SENDER, FX_NONE }, k;
        for (k = 0; k < 8; k++) {
            e.u.fx.refs = 0;
            coop_fx_put(&e.idx, &e.u.fx.refs, FXR_IDX, r[k]);
            coop_fx_put(&e.u.fx.owner, &e.u.fx.refs, FXR_OWNER, r[7 - k]);
            coop_fx_put(&e.u.fx.exp0, &e.u.fx.refs, FXR_EXP0, r[k]);
            CHECK(coop_fx_get(e.idx, e.u.fx.refs, FXR_IDX) == r[k] && coop_fx_get(e.u.fx.owner, e.u.fx.refs, FXR_OWNER) == r[7 - k] &&
                  coop_fx_get(e.u.fx.exp0, e.u.fx.refs, FXR_EXP0) == r[k]);
        }
        e = ev(EV_FX);   /* the vomit's zombie and model owner: any slot, or a player (FX_*) */
        for (k = 0; k < 7; k++) {
            e.u.fx.refs = 0;
            coop_fx_put(&e.idx, &e.u.fx.refs, FXR_IDX, r[k]);
            coop_fx_put(&e.u.fx.owner, &e.u.fx.refs, FXR_OWNER, r[6 - k]);
            coop_fx_put(&e.u.fx.exp0, &e.u.fx.refs, FXR_EXP0, FX_NONE);
            CHECK(coop_check_event(&e, 1) == COOP_OK);
        }
    }
    {   /* protocol 28: only the effects co-op sends, each field as its creators set it (FxRule) */
        Event e;
        int id, n = 0;
        for (id = 0; id < 400; id++) {   /* each rule's own sample passes; no other effect number does */
            if (id == FX_PARTICLE || id == FX_BURST) continue;
            e = fx_sample(id);
            CHECK((coop_check_event(&e, 1) == COOP_OK) == (coop_fx_rule(id) != NULL));
            n += coop_fx_rule(id) != NULL;
        }
        CHECK(n == 43);   /* (protocol 58: 301) */
#define BADFX(id_, stmt) do { Event e_ = fx_sample(id_); Event* e = &e_; CHECK(coop_check_event(e, 1) == COOP_OK); stmt; CHECK(coop_check_event(e, 1) == COOP_BAD_FIELD); } while (0)
        BADFX(265, e->u.fx.x1 = 0);                          /* (protocol 57) its exp1: a word of its owner's work */
        BADFX(265, e->u.fx.x1 = FX_X1_MAX + 1);
        BADFX(265, coop_fx_put(&e->u.fx.owner, &e->u.fx.refs, FXR_OWNER, FX_SENDER));   /* (a player has no such work) */
        BADFX(265, e->u.fx.ao[0] = 20000);
        BADFX(5, e->u.fx.x1 = 1);                            /* no other effect has one */
        BADFX(5, e->u.fx.ao[2] = 1);
        e = fx_sample(5);   /* the review's crafted entry: effect 195, type 65535, active, mode0 0, scale z 512, nothing referenced, txp = mlw = -1 */
        e.u.fx.id = 195; e.u.fx.type = 65535; e.u.fx.s[2] = 512;
        CHECK(coop_check_event(&e, 1) == COOP_BAD_FIELD);
        BADFX(5, e->u.fx.type = 65535);           /* types: past its tables */
        BADFX(5, e->u.fx.type = 3);
        BADFX(256, e->u.fx.type = 7);
        BADFX(2, e->u.fx.type = 2);               /* (a type its init knows, but not one its creator makes) */
        BADFX(130, e->u.fx.type = 5);
        BADFX(11, e->u.fx.type = 5);              /* 11: a mdlver 1 type with mdlver 0 */
        { Event x = fx_sample(11); x.u.fx.type = 5; x.u.fx.mdlver = 1; CHECK(coop_check_event(&x, 1) == COOP_OK); }
        BADFX(5, e->u.fx.mode[0] = 1);            /* modes: a fresh entry */
        BADFX(350, e->u.fx.mode[1] = 3);
        BADFX(297, e->u.fx.mode[3] = 255);
        BADFX(5, e->u.fx.mdlver = 4);             /* mdlver: its texture's frames, its tables */
        BADFX(13, e->u.fx.mdlver = 2);
        BADFX(23, e->u.fx.flr_no = 2);            /* flr_no: 23's ani_ct */
        BADFX(23, e->u.fx.flr_no = -1);
        BADFX(24, e->u.fx.ct[0] = -1);            /* counters: indices, lives, delays */
        BADFX(24, e->u.fx.ct[0] = 48);
        BADFX(252, e->u.fx.ct[0] = 121);
        BADFX(274, e->u.fx.ct[0] = -5);
        BADFX(354, e->u.fx.ct[1] = 1);
        BADFX(350, e->u.fx.ct[3] = 65);
        { Event x = fx_sample(130); x.u.fx.ct[0] = -32768; x.u.fx.ct[3] = 32767; CHECK(coop_check_event(&x, 1) == COOP_OK); }   /* (its init sets them) */
        BADFX(350, e->u.fx.txp = -1);             /* textures: an effect drawn with its owner's texture has one ... */
        BADFX(350, e->u.fx.tex_id = -1);
        BADFX(350, e->u.fx.stflg = 0);
        BADFX(5, e->u.fx.txp = 0; e->u.fx.owner = 4; e->u.fx.refs &= ~FXR_OWNER);   /* ... the others none */
        BADFX(5, e->u.fx.tex_id = 0);
        BADFX(5, e->u.fx.stflg = 0x20);
        BADFX(364, e->u.fx.mlw = -1);             /* models: 364 is a part of its owner's model, the others their own */
        BADFX(5, e->u.fx.mlw = 0; e->u.fx.owner = 4; e->u.fx.refs &= ~FXR_OWNER);
        BADFX(364, e->u.fx.refs |= FXR_OWNER; e->u.fx.owner = FX_NONE - FX_RECEIVER);   /* a model needs its owner */
        BADFX(2, e->u.fx.flg |= 0x80);            /* links: flg 0x80 only with what it follows ... */
        BADFX(5, e->u.fx.flg |= 0x80);
        BADFX(252, e->u.fx.flg &= ~0x80);         /* ... and always for those whose steps read it */
        BADFX(252, e->u.fx.refs |= FXR_IDX; e->idx = FX_NONE - FX_RECEIVER);
        BADFX(350, e->u.fx.flg |= 0x80);          /* the vomit's zombie without the flag */
        BADFX(350, e->u.fx.refs |= FXR_IDX; e->idx = FX_NONE - FX_RECEIVER);
        BADFX(370, e->u.fx.type = 3);             /* 370's types 3 5 6 7 read their link */
        { Event x = fx_sample(370); x.u.fx.type = 3; x.u.fx.flg |= 0x80; x.idx = 7; x.u.fx.refs &= ~FXR_IDX; CHECK(coop_check_event(&x, 1) == COOP_OK); }
        BADFX(5, e->u.fx.flg |= 0x10000);         /* flags: bhCheckWall on an effect, a texture group, ... */
        BADFX(5, e->u.fx.flg |= 0x800000);
        BADFX(2, e->u.fx.flg &= ~0x100000u; e->u.fx.flg |= 0x40000);
        BADFX(5, e->u.fx.flg = 0);
        BADFX(5, e->u.fx.exp0 = 4; e->u.fx.refs &= ~FXR_EXP0);   /* exp0: only for those that belong to a work */
        BADFX(355, e->u.fx.refs |= FXR_EXP0; e->u.fx.exp0 = FX_NONE - FX_RECEIVER);
        BADFX(108, e->u.fx.lkono = 11);           /* 108: its ripple sizes, near the room */
        BADFX(108, e->u.fx.p[2] = 20000);
        BADFX(16, e->u.fx.lkono = 0);             /* 16: its delay */
        BADFX(11, e->u.fx.lkono = 3);
    }
    BAD(EV_FX, 0, e->u.fx.lkono = 64);
    BAD(EV_FX, 0, e->u.fx.txp = 16);
    BAD(EV_FX, 0, e->u.fx.mlw = -2);
    BAD(EV_FX, 0, e->u.fx.p[1] = NAN);
    BAD(EV_FX, 0, e->u.fx.o[2] = INFINITY);
    BAD(EV_FX, 0, e->u.fx.n[0] = NAN);
    {   /* a particle burst */
        Event e = ev(EV_FX);
        float pos[3] = { 1, 2, 3 };
        memset(&e.u, 0, sizeof(e.u));
        e.u.fxr.id = FX_BURST; e.u.fxr.nw = FX_RAW_WORDS; e.u.fxr.w[0] = 12; e.u.fxr.w[4] = 9; memcpy(&e.u.fxr.w[9], pos, sizeof(pos));
        CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        e.u.fxr.w[0] = 33; CHECK(coop_check_event(&e, 0) != COOP_OK); e.u.fxr.w[0] = 12;
        e.u.fxr.w[4] = 0xFFFFFFFF; CHECK(coop_check_event(&e, 0) != COOP_OK); e.u.fxr.w[4] = 9;
        e.u.fxr.nw = 17; CHECK(coop_check_event(&e, 0) != COOP_OK); e.u.fxr.nw = FX_RAW_WORDS;
        e.idx = 200; CHECK(coop_check_event(&e, 0) == COOP_OK); e.idx = 0;   /* a burst follows nothing: idx is not read */
        { float f = NAN; memcpy(&e.u.fxr.w[13], &f, 4); } CHECK(coop_check_event(&e, 0) != COOP_OK);
    }
    {   /* a Bandersnatch's arm */
        Event e = ev(EV_FX);
        memset(&e.u, 0, sizeof(e.u));
        e.idx = 3; e.u.fxa.id = FX_ARM; e.u.fxa.len[3] = 12.5f;
        CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.idx = 255; CHECK(coop_check_event(&e, 1) != COOP_OK); e.idx = 254;
        CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.fxa.len[1] = NAN; CHECK(coop_check_event(&e, 1) != COOP_OK);
    }
    {   /* a zombie's flinch where a shot hit it (FX_REACT) */
        Event e = ev(EV_FX);
        memset(&e.u, 0, sizeof(e.u));
        e.idx = 3; e.u.fxk.id = FX_REACT; e.u.fxk.rg = 1; e.u.fxk.d[0] = 1;
        CHECK(coop_check_event(&e, 0) == COOP_OK && coop_check_event(&e, 1) == COOP_OK);
        e.u.fxk.rg = 0; CHECK(coop_check_event(&e, 0) != COOP_OK);
        e.u.fxk.rg = FX_REACT_REGIONS; CHECK(coop_check_event(&e, 0) != COOP_OK); e.u.fxk.rg = 5;
        CHECK(coop_check_event(&e, 0) == COOP_OK);
        e.idx = 255; CHECK(coop_check_event(&e, 0) != COOP_OK); e.idx = 3;
        e.u.fxk.d[2] = 2; CHECK(coop_check_event(&e, 0) != COOP_OK); e.u.fxk.d[2] = 0;
        e.u.fxk.d[1] = NAN; CHECK(coop_check_event(&e, 0) != COOP_OK);
    }
    {   /* (protocol 57) a blood pool's call */
        Event e = ev(EV_FX);
        memset(&e.u, 0, sizeof(e.u));
        e.u.fxb.id = FX_POOL; e.u.fxb.bank = 1; e.u.fxb.srt_dir[4] = 15; e.u.fxb.bld_spd = 0.06f; e.u.fxb.pos[0] = 40;
        coop_fx_put(&e.idx, &e.u.fxb.refs, FXR_IDX, FX_NONE);
        CHECK(coop_check_event(&e, 1) == COOP_OK && coop_check_event(&e, 0) == COOP_OK);
        e.u.fxb.srt_dir[2] = 16; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxb.srt_dir[2] = -1; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxb.srt_dir[2] = 3;
        e.u.fxb.bank = 4; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxb.bank = 3;
        e.u.fxb.srt_spd[1] = NAN; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxb.srt_spd[1] = 0.5f;
        e.u.fxb.pos[2] = 20000; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxb.pos[2] = 0;
        e.u.fxb.refs = 0; e.idx = 7; CHECK(coop_check_event(&e, 1) == COOP_OK);   /* (it follows enemy 7) */
        e.idx = 255; CHECK(coop_check_event(&e, 1) != COOP_OK);
    }
    {   /* (protocol 58) an effect starter's call with a node of an enemy */
        Event e = ev(EV_FX);
        memset(&e.u, 0, sizeof(e.u));
        e.idx = 2; e.u.fxc.id = FX_CALL; e.u.fxc.fn = FXN_BLOOD; e.u.fxc.node = 9; e.u.fxc.a = 2 | (int32_t)0x80000000u; e.u.fxc.v[4] = 1;
        CHECK(coop_check_event(&e, 1) == COOP_OK && coop_check_event(&e, 0) == COOP_OK);
        e.u.fxc.a = 6; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.a = 5;   /* rySetEffBlood's table: 6 types */
        e.u.fxc.node = 64; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.node = 9;
        e.idx = 255; CHECK(coop_check_event(&e, 1) != COOP_OK); e.idx = 2;
        e.u.fxc.v[1] = NAN; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.v[1] = 20000; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.v[1] = 0;
        e.u.fxc.fn = FXN_N; CHECK(coop_check_event(&e, 1) != COOP_OK);
        e.u.fxc.fn = FXN_CLAW; e.u.fxc.a = -1; e.u.fxc.b = 16; e.u.fxc.v[4] = 0; e.u.fxc.v[0] = -2; e.u.fxc.v[1] = 3;
        CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.fxc.b = 65; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.b = 16;
        e.u.fxc.v[2] = 1; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.v[2] = 0;   /* (floats past its own: none) */
        e.u.fxc.fn = FXN_SHAKE; memset(e.u.fxc.v, 0, sizeof(e.u.fxc.v)); e.u.fxc.b = 0; e.u.fxc.node = 0; e.u.fxc.a = 2;
        CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.fxc.a = 3; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.a = 1;
        e.u.fxc.node = 1; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxc.node = 0;
        e.u.fxc.fn = FXN_PTCL2V; e.u.fxc.a = 3; e.u.fxc.v[4] = 1;
        CHECK(coop_check_event(&e, 1) != COOP_OK);   /* (it takes no enemy) */
        e.idx = 255; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.fxc.a = 61; CHECK(coop_check_event(&e, 1) != COOP_OK);
        e.u.fxc.fn = FXN_PTCL; e.idx = 4; e.u.fxc.a = 8; e.u.fxc.v[4] = 0; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.fxc.v[4] = 1; CHECK(coop_check_event(&e, 1) != COOP_OK);
    }
    {   /* a particle call */
        Event e = ev(EV_FX);
        memset(&e.u, 0, sizeof(e.u));
        e.idx = 3; e.u.fxp.id = FX_PARTICLE; e.u.fxp.typ = 5; e.u.fxp.lnk = 9; e.u.fxp.dir[2] = 1;
        CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.u.fxp.typ = FX_PTCL_TYPES; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxp.typ = 5;
        e.u.fxp.lnk = 64; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxp.lnk = 9;
        e.u.fxp.mk2 = 2; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxp.mk2 = 1;
        e.idx = 254; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.idx = 255; CHECK(coop_check_event(&e, 1) != COOP_OK);
        e.u.fxp.refs = FXR_IDX; e.idx = FX_NONE - FX_RECEIVER; CHECK(coop_check_event(&e, 1) == COOP_OK);
        e.idx = 3; CHECK(coop_check_event(&e, 1) != COOP_OK);
        e.u.fxp.refs = FXR_OWNER; e.idx = 3; CHECK(coop_check_event(&e, 1) != COOP_OK); e.u.fxp.refs = 0;
        e.u.fxp.dir[0] = NAN; CHECK(coop_check_event(&e, 1) != COOP_OK);
    }
    BAD(EV_ATR, 0, e->u.at.kind = 4);
    BAD(EV_ATR, 0, e->u.at.n = 0);
    BAD(EV_ATR, 0, e->u.at.n = 3);
    BAD(EV_ATR, 0, e->u.at.r[0].p[3] = NAN);
    BAD(EV_ATR, 0, e->u.at.r[1].type = 9);
    BAD(EV_ATR, 0, (e->u.at.kind = ATR_OBJ, e->u.at.ix[0] = 3));    /* objects 0..3 are not synced */
    BAD(EV_ATR, 0, (e->u.at.kind = ATR_OBJ, e->u.at.ix[1] = 32));   /* sys->obwp has 32 */
    BAD(EV_ATR, 0, (e->u.at.kind = ATR_OBJ, e->u.at.r[0].p[4] = 3e9f));   /* an angle no int holds */
    {   /* objects 4..31 with int angles pass */
        Event e = ev(EV_ATR);
        e.u.at.kind = ATR_OBJ; e.u.at.ix[0] = 4; e.u.at.ix[1] = 31; e.u.at.r[0].p[3] = -65536; e.u.at.r[1].p[5] = 6553600;
        CHECK(coop_check_event(&e, 0) == COOP_OK);
    }
}

static void test_snaps(void)
{
    EneSnap s;
    memset(&s, 0, sizeof(s));
    s.idx = 5; s.mdl = 0; s.mnw = 12; s.mtn_no = 40;
    CHECK(coop_check_snap(&s) == COOP_OK);
    s.mnw = MNW_ROOM; CHECK(coop_check_snap(&s) == COOP_OK);
    s.mnw = MNW_KEEP; s.mdl = -1; CHECK(coop_check_snap(&s) == COOP_OK);
#define BADS(stmt) do { EneSnap t = s; stmt; CHECK(coop_check_snap(&t) != COOP_OK); } while (0)
    BADS(t.idx = 255);
    { EneSnap t = s; t.idx = 254; CHECK(coop_check_snap(&t) == COOP_OK); }
    BADS(t.mdl = 16);          /* B4: the model index into mdl[16] */
    BADS(t.mdl = -2);
    BADS(t.mdl = 127);
    BADS(t.id = 100);          /* the enemy type: bhJumpEnemy[100] */
    BADS(t.root = 4);          /* SNAP_ROOT_STILL, SNAP_NECK (protocol 45) */
    { EneSnap t = s; t.root = SNAP_ROOT_STILL | SNAP_NECK; CHECK(coop_check_snap(&t) == COOP_OK); }
    BADS(t.mnw = 512);         /* B4: motion sets only as offsets 0..511 */
    BADS(t.mnw = -1);
    BADS(t.mnw = 0x7000);
    BADS(t.mtn_no = 512);
    BADS(t.mtn_no = -1);
    BADS(t.frm_no = -1);
    BADS(t.px = NAN);
    BADS(t.watr[6] = INFINITY);
}

/* ---------------------------------------------------------------- datagrams */
static int dgram(unsigned char* buf, int nev, int nene, int ext, uint32_t sid)
{
    Pose p;
    int n = sizeof(Pose), k;
    memset(&p, 0, sizeof(p));
    p.magic = COOP_MAGIC; p.version = COOP_VERSION; p.type = PKT_POSE; p.sid = sid;
    p.nev = nev; p.nene = nene; p.flags = ext ? PF_EXT : 0; p.mset = MSET_OWN;
    memcpy(buf, &p, sizeof(p));
    for (k = 0; k < nev; k++) { Event e = ev(EV_FLAGS); e.id = k + 1; memcpy(buf + n, &e, sizeof(e)); n += sizeof(e); }
    if (nene) {   /* protocol 45: a block of full records */
        static CoopSnapTx t;
        int at = n;
        coop_snaptx_reset(&t);
        n += COOP_SNAP_HDR;
        for (k = 0; k < nene; k++) { EneSnap s; memset(&s, 0, sizeof(s)); s.idx = k; s.mdl = -1; s.mnw = MNW_KEEP; n += coop_snaptx_put(&t, 1, &s, buf + n, 256, NULL); }
        buf[at] = (unsigned char)(n - at - COOP_SNAP_HDR); buf[at + 1] = (unsigned char)((n - at - COOP_SNAP_HDR) >> 8); buf[at + 2] = 0x80;
    }
    if (ext) { memset(buf + n, 0, sizeof(PoseExt)); n += sizeof(PoseExt); }
    return n;
}

static void test_dgrams(void)
{
    static unsigned char b[4096];
    int n, nev, nene, ext;
    Pose p;
    n = dgram(b, 3, 4, 1, 77);
    CHECK(n <= COOP_DGRAM_MAX);
    CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK && nev == 3 && nene == 4 && ext == 1);
    CHECK(coop_check_all(b, n - 1, 1, &nev, &nene, &ext) == COOP_BAD_SIZE);
    CHECK(coop_check_all(b, n + 1, 1, &nev, &nene, &ext) == COOP_BAD_SIZE);
    CHECK(coop_check_all(b, 10, 1, &nev, &nene, &ext) == COOP_BAD_SIZE);
    memcpy(&p, b, sizeof(p));
#define BADP(stmt, want) do { Pose q = p; stmt; memcpy(b, &q, sizeof(q)); CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == want); memcpy(b, &p, sizeof(p)); } while (0)
    BADP(q.magic = 1, COOP_BAD_HDR);
    BADP(q.version = 10, COOP_BAD_VERSION);
    BADP(q.version = COOP_VERSION - 1, COOP_BAD_VERSION);   /* protocol 63 (no PoseExt.look): refused, the version message says why */
    BADP(q.type = 9, COOP_BAD_TYPE);
    BADP(q.snap_ack = 12345, COOP_OK);            /* protocol 45: the old rsv acknowledges snapshots (any frame) */
    BADP(q.sid = 78, COOP_OK);
    BADP(q.nev = 17, COOP_BAD_COUNT);             /* oversized counts */
    BADP(q.nene = 5, COOP_BAD_FIELD);             /* protocol 45: more records than the block has */
    BADP(q.nene = 3, COOP_BAD_SIZE);              /* ... or fewer */
    BADP(q.nev = 255, COOP_BAD_COUNT);
    BADP(q.nev = 2, COOP_BAD_SIZE);               /* counts that do not match the size */
    BADP(q.flags = 0, COOP_BAD_SIZE);             /* no PoseExt flagged, one there */
    BADP(q.px = NAN, COOP_BAD_FLOAT);
    BADP(q.mset = 300, COOP_BAD_FIELD);
    BADP(q.mset = 255, COOP_BAD_FIELD);
    BADP(q.busy = 7, COOP_BAD_FIELD);
    BADP(q.busy = BUSY_DOOR + 1, COOP_BAD_FIELD);
    BADP(q.busy = BUSY_DOOR, COOP_OK);            /* (56) in a door, the next room loading */
    BADP(q.busy = BUSY_PAUSED, COOP_OK);          /* (56) in game, its enemies stand still */
    BADP(q.flr = 33, COOP_BAD_FIELD);             /* flr_no 30: past rom->grand[32] */
    BADP(q.flr = 255, COOP_BAD_FIELD);
    BADP(q.flr = 32, COOP_OK);                    /* floors -2..29, 0 = not sent */
    BADP(q.flr = 1, COOP_OK);
    BADP(q.rcase = 10, COOP_OK);                  /* room case 9 (+ 1), 0 = not sent */
    BADP(q.rcase = 11, COOP_BAD_FIELD);
    BADP(q.rcase = 255, COOP_BAD_FIELD);
    BADP(q.pflg = 0xFF, COOP_OK);                 /* hit/held and the aim pitch: every value */
    BADP(q.use = 255, COOP_OK);                   /* the trigger in use + 1: every value (0 none) */
    BADP(q.legs = 255, COOP_OK);                  /* the legs under the aim: every value */
    BADP(q.legs_frm = 255, COOP_OK);
    {   /* the legs: the walk and its turn back as sent */
        int m, y;
        for (m = 0; m < 20; m += m == 3 ? 13 : 1)
            for (y = -15; y <= 15; y++) {
                uint8_t v = coop_legs_pack(m, y * COOP_LEGS_STEP + (y > 0 ? 100 : y < 0 ? -100 : 0));
                CHECK(coop_legs_mtn(v) == m && coop_legs_yaw(v) == y * COOP_LEGS_STEP);
            }
    }
    {   /* the aim pitch in pflg's spare bits: every step back as sent, hit/held kept; a build before it sends straight */
        int v;
        for (v = -COOP_PITCH_MAX; v <= COOP_PITCH_MAX; v++) {
            uint8_t f = (uint8_t)(coop_pitch_bits(v) | 6);
            CHECK(coop_pitch_get(f) == v && (f & 6) == 6);
        }
        CHECK(coop_pitch_get(0) == 0 && coop_pitch_get(2) == 0 && coop_pitch_get(4) == 0 && coop_pitch_get(6) == 0);
    }
    BADP(q.flags |= PF_CINE | PF_SKIP, COOP_OK);   /* protocol 19: in a cutscene, wants to skip it */
    BADP(q.flags |= PF_GAME_OVER, COOP_OK);       /* protocol 22: our game over runs (every flag bit is in use) */
    BADP(q.opts = OPT_ALL, COOP_OK);              /* every game rule */
    BADP(q.opts = OPT_GAMEOVER_BOTH, COOP_OK);    /* protocol 22: "Game over: Both" */
    BADP(q.opts = OPT_SKIP_DETECTOR, COOP_OK);    /* protocol 22: the metal detector rule */
    BADP(q.opts = OPT_QUICK_START, COOP_OK);      /* protocol 23: the quick start rule (every option bit is in use) */
    BADP(q.opts2 = OPT2_EXTRA_OBJECTS, COOP_OK);  /* protocol 33: more rules, extra item boxes and herbs */
    BADP(q.opts2 = OPT2_HEADSHOTS, COOP_OK);      /* protocol 41: third person "Headshots & Piercing" */
    BADP(q.opts2 = OPT2_SHOVE, COOP_OK);          /* protocol 59: "Break Free Pushes Enemies" */
    BADP(q.opts2 = OPT2_ALL + 1, COOP_BAD_FIELD); /* only the rules this protocol has */
    {   /* the PoseExt's enumerations (protocol 16) */
        PoseExt x;
        memset(&x, 0, sizeof(x));
        x.items = ITEMS_CURRENT; x.rec = REC_OFF;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
        x.items = ITEMS_CURRENT + 1;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        x.items = 0; x.rec = REC_OFF + 1;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        x.rec = 0; x.br = 1; x.br_seed = 123456; x.br_id = 0x1234;   /* protocol 27: BioRand */
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
        for (uint32_t s = 0; ; s = s ? s * 2 + 1 : 1) {   /* a native run's seed, 0 to 2^31 - 1: a run, and the seed again; never "unknown" */
            CHECK(coop_br_is_run(coop_br_run(s)) && (coop_br_run(s) & ~COOP_BR_RUN) == s && coop_br_run(s) != 0xFFFFFFFFu);
            if (s == 0x7FFFFFFFu) break;
        }
        CHECK(!coop_br_is_run(0xFFFFFFFFu) && !coop_br_is_run(0) && !coop_br_is_run(0xFFFFF));   /* a legacy pack's: unknown, or 20 bits */
        x.br = 2;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        x.br = 1; x.br_pad = 1;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        x.br_pad = 0;   /* protocol 63: the sender's system and capabilities */
        x.plat = COOP_OS_ANDROID | COOP_ARCH_ARM64 << 4; x.caps = 0;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
        CHECK(!strcmp(coop_os_name(b[n - sizeof(x) + offsetof(PoseExt, plat)]), "Android") &&
              !strcmp(coop_arch_name(b[n - sizeof(x) + offsetof(PoseExt, plat)]), "arm64"));   /* (the byte where it goes on the wire) */
        CHECK(!strcmp(coop_os_name(COOP_OS_WINDOWS | COOP_ARCH_I686 << 4), "Windows") && !strcmp(coop_arch_name(COOP_OS_WINDOWS | COOP_ARCH_I686 << 4), "i686"));
        CHECK(!coop_os_name(0)[0] && !coop_arch_name(0)[0]);   /* unknown */
        x.plat = COOP_OS_LINUX | COOP_ARCH_X86_64 << 4; x.caps = COOP_CAP_BIORAND_GEN;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
        x.plat = COOP_OS_OTHER + 1;   /* a system we do not know */
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        x.plat = (COOP_ARCH_OTHER + 1) << 4;   /* a CPU we do not know */
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        x.plat = 0; x.caps = COOP_CAP_BIORAND_GEN << 1;   /* an unknown capability */
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD);
        /* protocol 64: the sender's imported look as its key (enemymdl.h emodel_import_key), after imp_id: the extension's last
           4 bytes on every system (no padding: crossplay). Any value passes: the receiver looks it up in its own imports
           (coop_glue.c coop_partner_look) and shows the character played for one it lacks */
        CHECK(sizeof(PoseExt) == 112 && offsetof(PoseExt, look) == 108 && offsetof(PoseExt, imp_id) == 104);
        x.caps = 0; x.look = 0xDEADBEEFu;
        memcpy(b + n - sizeof(x), &x, sizeof(x));
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
        CHECK(b[n - 4] == 0xEF && b[n - 1] == 0xDE);   /* (little-endian on every target, as every field) */
        memset(b + n - sizeof(x), 0, sizeof(x));
    }
    {   /* one bad event spoils the datagram */
        Event e = ev(EV_ENE_HIT);
        e.u.eh.jnt[0] = 100;
        memcpy(b + sizeof(Pose) + sizeof(Event), &e, sizeof(e));
        CHECK(coop_check_all(b, n, 0, &nev, &nene, &ext) == COOP_BAD_FIELD);
        n = dgram(b, 3, 4, 1, 77);
    }
    {   /* one bad snapshot record too: slot 255, a mask bit past the fields, a block length that is not the datagram's */
        unsigned char* r = b + sizeof(Pose) + 3 * sizeof(Event);
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
        r[COOP_SNAP_HDR] = 255; CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_FIELD); r[COOP_SNAP_HDR] = 0;
        r[2] = 0x90; CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_SIZE); r[2] = 0x80;
        r[0]++; CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_BAD_SIZE); r[0]--;
        CHECK(coop_check_all(b, n, 1, &nev, &nene, &ext) == COOP_OK);
    }
    {   /* a goodbye and a rejection are bare poses; the handshake's types never get here */
        Pose q = p;
        q.type = PKT_BYE; q.nev = q.nene = 0; q.flags = 0;
        memcpy(b, &q, sizeof(q));
        CHECK(coop_check_all(b, sizeof(Pose), 1, &nev, &nene, &ext) == COOP_OK);
        CHECK(coop_check_all(b, sizeof(Pose) + 1, 1, &nev, &nene, &ext) == COOP_BAD_SIZE);
        q.type = PKT_REJECT;
        memcpy(b, &q, sizeof(q));
        CHECK(coop_check_all(b, sizeof(Pose), 1, &nev, &nene, &ext) == COOP_OK);
        q.type = PKT_HELLO;
        memcpy(b, &q, sizeof(q));
        CHECK(coop_check_all(b, sizeof(Pose), 1, &nev, &nene, &ext) == COOP_BAD_TYPE);
        q.type = PKT_HELLO_ACK;
        memcpy(b, &q, sizeof(q));
        CHECK(coop_check_all(b, sizeof(Pose), 1, &nev, &nene, &ext) == COOP_BAD_TYPE);
    }
    /* B10: the largest frame part still fits a datagram */
    CHECK(sizeof(Pose) + sizeof(PoseExt) + sizeof(Event) <= COOP_DGRAM_MAX && sizeof(Pose) + COOP_SNAP_HDR + COOP_SNAP_REC_MAX <= COOP_DGRAM_MAX);
}

/* ---------------------------------------------------------------- transfers */
static void test_xfer(void)
{
    static unsigned char buf[0x900 + 16], copy[sizeof(buf)], data[64];
    CoopXfer x, xc;
    int off, r, total = 2100;
    memset(buf, 0xEE, sizeof(buf));
    memset(data, 0x5A, sizeof(data));
    coop_xfer_init(&x, buf, 0x900);
    /* B6: a chunk ending at the total does not complete a transfer missing others */
    CHECK(coop_xfer_chunk(&x, 1, total, 2048, total - 2048, data) == 0 && !x.done);
#define XBAD(...) do { memcpy(copy, buf, sizeof(buf)); xc = x; CHECK(coop_xfer_chunk(&x, __VA_ARGS__) == -1); \
                       CHECK(!memcmp(copy, buf, sizeof(buf)) && !memcmp(&xc, &x, sizeof(x))); } while (0)
    XBAD(1, total, 0, 65, data);            /* longer than a chunk */
    XBAD(1, total, 32, 64, data);           /* not on a chunk boundary */
    XBAD(1, total, 2048, 64, data);         /* past the end */
    XBAD(1, total, 0, 10, data);            /* short, not the last */
    XBAD(1, 1000, 0, 64, data);             /* the same transfer with another size */
    XBAD(1, 0x901, 0, 64, data);            /* bigger than the buffer */
    XBAD(0, total, 0, 64, data);            /* no transfer id */
    XBAD(1, total, -64, 64, data);
    CHECK(buf[0x900] == 0xEE);              /* nothing beyond the buffer */
    for (off = 0, r = 0; off < 2048; off += 64) r = coop_xfer_chunk(&x, 1, total, off, 64, data);
    CHECK(r == 1 && x.done);                /* every chunk: complete */
    CHECK(coop_xfer_chunk(&x, 2, total, 0, 64, data) == 0 && !x.done);   /* a new transfer starts over */
    coop_xfer_reset(&x);
    CHECK(!x.done && !x.tid);
    {   /* estate size: 4576 bytes in 72 chunks */
        static unsigned char big[4608];
        coop_xfer_init(&x, big, sizeof(big));
        for (off = 0, r = 0; off < 4576; off += 64) r = coop_xfer_chunk(&x, 9, 4576, off, 4576 - off < 64 ? 4576 - off : 64, data);
        CHECK(r == 1);
    }
}

/* (protocol 56) EV_ESTATE's packing: the zero words left out */
static void test_zpack(void)
{
    static unsigned char in[5256], z[5256 + 200], out[5256 + 64];
    int n, k, len;
    for (n = 0; n <= 5256; n += n < 64 ? 4 : 1972) {
        memset(in, 0, sizeof(in));
        for (k = 0; k < n; k += 4 + (k % 7) * 4) in[k + (k / 4) % 4] = (unsigned char)(k * 13 + 1);   /* (a word in every few) */
        len = coop_zpack(in, n, z, sizeof(z));
        CHECK(len >= 2 + (n / 4 + 7) / 8 && len <= 2 + (n / 4 + 7) / 8 + n);
        memset(out, 0xEE, sizeof(out));
        CHECK(coop_zunpack(z, len, out, sizeof(out)) == n && !memcmp(in, out, n));
        if (n) CHECK(coop_zunpack(z, len, out, n - 1) == -1);    /* larger than the buffer */
        if (len > 2 + (n / 4 + 7) / 8) {
            CHECK(coop_zunpack(z, len - 1, out, sizeof(out)) == -1);   /* a word cut */
            CHECK(coop_zunpack(z, len + 4, out, sizeof(out)) == -1);   /* a word too many */
        }
    }
    memset(in, 0, sizeof(in));
    CHECK(coop_zpack(in, 3848, z, sizeof(z)) == 2 + 121);          /* all zero: the bits only */
    CHECK(coop_zpack(in, 6, z, sizeof(z)) == 0);                   /* not whole words */
    CHECK(coop_zpack(in, COOP_ZPACK_MAX + 4, z, sizeof(z)) == 0);
    memset(in, 1, sizeof(in));
    CHECK(coop_zpack(in, 3848, z, 3000) == 0);                     /* does not fit */
    z[0] = 7; z[1] = 0; CHECK(coop_zunpack(z, 3, out, sizeof(out)) == -1);   /* n not whole words */
    z[0] = 8; z[1] = 0; z[2] = 0x04; CHECK(coop_zunpack(z, 3, out, sizeof(out)) == -1);   /* a bit past the last word */
    CHECK(coop_zunpack(z, 1, out, sizeof(out)) == -1);
}

/* ---------------------------------------------------------------- the event ring */
static void test_ring(void)
{
    static CoopRing r, c;
    Event e = ev(EV_FLAGS);
    int k, ok = 1;
    coop_ring_reset(&r);
    for (k = 0; k < COOP_RING; k++) ok &= coop_ring_push(&r, &e);
    CHECK(ok && r.next - r.head == COOP_RING && !r.overflow);
    c = r;
    CHECK(!coop_ring_push(&r, &e) && r.overflow);          /* B7: full - refused, nothing dropped */
    CHECK(r.head == c.head && r.next == c.next && !memcmp(r.ev, c.ev, sizeof(r.ev)));
    CHECK(coop_ring_get(&r, 1) && coop_ring_get(&r, 1)->id == 1);   /* the oldest is still there */
    CHECK(!coop_ring_push(&r, &e));                         /* stays refused until the resync */
    coop_ring_ack(&r, 100000);                              /* acknowledgements out of range change nothing */
    coop_ring_ack(&r, 0);
    CHECK(r.head == 1);
    coop_ring_ack(&r, 10);
    CHECK(r.head == 11 && !coop_ring_get(&r, 10) && coop_ring_get(&r, 11));
    coop_ring_reset(&r);
    CHECK(coop_ring_push(&r, &e) && e.id == 1);
}

/* ---------------------------------------------------------------- join code */
static void test_code(void)
{
    char host[64], code[COOP_CODE_LEN + 1], c2[COOP_CODE_LEN + 1];
    int port, k;
    CHECK(coop_parse_join("1.2.3.4:7150#abcd-2345", host, sizeof(host), &port, code) && !strcmp(host, "1.2.3.4") && port == 7150 && !strcmp(code, "ABCD2345"));
    CHECK(coop_parse_join("example.org:7140 ABCD 2345", host, sizeof(host), &port, code) && !strcmp(host, "example.org") && !strcmp(code, "ABCD2345"));
    CHECK(coop_parse_join("1.2.3.4:7140", host, sizeof(host), &port, code) && code[0] == 0);   /* no code: the joiner is told */
    CHECK(coop_parse_join("1.2.3.4:7140#ABCD", host, sizeof(host), &port, code) && !strcmp(code, "?"));   /* malformed */
    CHECK(coop_parse_join("1.2.3.4:7140#ABCD234O", host, sizeof(host), &port, code) && !strcmp(code, "?"));   /* O is no code letter */
    CHECK(!coop_parse_join("1.2.3.4:70000#ABCD2345", host, sizeof(host), &port, code));
    CHECK(!coop_parse_join(":7140#ABCD2345", host, sizeof(host), &port, code));
    for (k = 0; k < 100; k++) {   /* the host's code (coop_glue.c host_code): OS randomness, as room codes */
        uint8_t rnd8[COOP_CODE_LEN];
        CHECK(rdv_random(rnd8, sizeof(rnd8)));
        rdv_code_from(rnd8, code);
        CHECK(rdv_code_norm(code, c2) && !strcmp(code, c2) && strlen(code) == COOP_CODE_LEN);
        if (k) CHECK(strcmp(code, host));   /* host: the previous one */
        strcpy(host, code);
    }
    CHECK(rdv_code_norm("abcd-2345", code) && !strcmp(code, "ABCD2345") && !rdv_code_norm("ABCD234O", code) && !rdv_code_norm("ABCD23456", code));
}

/* ---------------------------------------------------------------- direct sessions (protocol 28) */
#define HIP 0x0100007Fu                 /* 127.0.0.1, network order */
#define JIP 0x0200000Au                 /* 10.0.0.2 */
static uint16_t jport = 7000;           /* the joiner's port in shake, send_j */
static uint8_t wire[2048];
/* the joiner j (at ip:7000) shakes hands with the host h: 1 when j has keys */
static int shake(CoopDirect* h, CoopDirect* j, uint32_t ip, uint32_t now)
{
    CoopHello m, r;
    int rn, k;
    if (!coop_direct_hello(j, HIP, 7140, &m)) return 0;
    memcpy(wire, &m, sizeof(m));
    k = coop_direct_in(h, ip, jport, now, wire, sizeof(m), sizeof(wire), &r, &rn);
    if (k || rn != (int)sizeof(r) || r.type != PKT_HELLO_ACK) return 0;
    memcpy(wire, &r, sizeof(r));
    CHECK(coop_direct_in(j, HIP, 7140, now, wire, sizeof(r), sizeof(wire), &m, &rn) == 0 && rn == 0);
    return coop_direct_ready(j, HIP, 7140);
}
/* j sends a pose; what h makes of it (the plain length, 0, COOP_DIN_WRONG) */
static int send_j(CoopDirect* h, CoopDirect* j, uint32_t ip, uint32_t now, uint32_t sid)
{
    unsigned char pose[512];
    CoopHello r;
    int n = dgram(pose, 1, 0, 0, sid), k, rn;
    k = coop_direct_seal(j, HIP, 7140, pose, n, wire, sizeof(wire));
    if (!k) return -100;
    CHECK(k == n + COOP_DIRECT_OVER);
    k = coop_direct_in(h, ip, jport, now, wire, k, sizeof(wire), &r, &rn);
    if (k > 0) CHECK(k == n && !memcmp(wire, pose, n));   /* what was sealed, nothing else */
    return k;
}
static void test_direct(void)
{
    static CoopDirect h, j, x;
    static unsigned char sealed[2048];
    CoopHello m, r;
    unsigned char pose[512];
    int k, rn, n, i;
    uint32_t t = 1000, w;
    coop_direct_init(&h, 1, CODE);
    coop_direct_init(&j, 0, CODE);
    CHECK(!coop_direct_ready(&j, HIP, 7140) && !coop_direct_seal(&j, HIP, 7140, "x", 1, wire, sizeof(wire)));   /* no keys: nothing goes */
    CHECK(shake(&h, &j, JIP, t));
    CHECK(!coop_direct_ready(&h, JIP, 7000));     /* the host sends only once the joiner proved the code */
    CHECK(send_j(&h, &j, JIP, t, 5) > 0);         /* it did: its datagram opened */
    CHECK(coop_direct_ready(&h, JIP, 7000));
    {   /* and back: the joiner opens the host's */
        n = dgram(pose, 2, 1, 1, 9);
        k = coop_direct_seal(&h, JIP, 7000, pose, n, wire, sizeof(wire));
        CHECK(k == n + COOP_DIRECT_OVER && k <= COOP_DGRAM_MAX + COOP_DIRECT_OVER);
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, k, sizeof(wire), &r, &rn) == n && !memcmp(wire, pose, n));
        k = coop_direct_seal(&h, JIP, 7000, pose, n, wire, sizeof(wire));
        CHECK(coop_direct_in(&j, HIP, 7141, t, wire, k, sizeof(wire), &r, &rn) == 0);   /* from another address: not the host's */
        memcpy(sealed, wire, k);
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, k, sizeof(wire), &r, &rn) == n);
        memcpy(wire, sealed, k);
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, k, sizeof(wire), &r, &rn) == 0);   /* a replay */
        k = coop_direct_seal(&h, JIP, 7000, pose, n, wire, sizeof(wire));
        wire[40] ^= 1;
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, k, sizeof(wire), &r, &rn) == 0);   /* altered */
        k = coop_direct_seal(&j, HIP, 7140, pose, n, wire, sizeof(wire));
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, k, sizeof(wire), &r, &rn) == 0);   /* our own, reflected: other direction, other key */
    }
    /* every character of the code counts: a joiner with one character off gets a session whose datagrams do not open */
    for (i = 0; i < COOP_CODE_LEN; i++) {
        char c[COOP_CODE_LEN + 1];
        strcpy(c, CODE);
        c[i] = c[i] == 'Z' ? 'Y' : 'Z';
        coop_direct_init(&x, 0, c);
        CHECK(shake(&h, &x, JIP + (uint32_t)(i + 1) * 0x1000000u, t));   /* the handshake itself shows nothing */
        CHECK(send_j(&h, &x, JIP + (uint32_t)(i + 1) * 0x1000000u, t, 7) == COOP_DIN_WRONG);
        t += 1000;
    }
    {   /* a wrong code from one address: it waits, longer each time, up to a minute; no answer meanwhile */
        uint32_t bad = 0x0300000Au, last = 0;
        static CoopDirect nw;
        for (i = 0; i < 12; i++) {
            coop_direct_init(&x, 0, "ZZZZ2345");
            CHECK(shake(&h, &x, bad, t));
            CHECK(send_j(&h, &x, bad, t, 7) == COOP_DIN_WRONG);
            w = (uint32_t)coop_guard_wait(&h.guard, bad, t);
            CHECK(w >= COOP_GUARD_MIN && w <= COOP_GUARD_MAX && w >= last);
            last = w;
            CHECK(shake(&h, &x, bad, t + w - 1));    /* (its HELLO again: the answer it has, no new keys) */
            coop_direct_init(&nw, 0, "ZZZZ2345");
            CHECK(!shake(&h, &nw, bad, t + w - 1));  /* still waiting: a new HELLO goes unanswered */
            t += w;
        }
        CHECK(last == COOP_GUARD_MAX);
        CHECK(send_j(&h, &x, bad, t, 7) == 0);   /* its handshake's guess is spent: counted once, then dropped without a word */
        CHECK(shake(&h, &j, JIP, t));            /* meanwhile the right joiner (its own address) is answered at once */
        CHECK(send_j(&h, &j, JIP, t, 6) > 0);
        t += COOP_GUARD_FORGET + 1;
        coop_direct_init(&x, 0, "ZZZZ2345");
        CHECK(shake(&h, &x, bad, t) && send_j(&h, &x, bad, t, 7) == COOP_DIN_WRONG);
        CHECK(coop_guard_wait(&h.guard, bad, t) == COOP_GUARD_MIN);   /* forgotten after 10 minutes: a fresh start */
    }
    {   /* COOP_HS_ADDR open guesses per address (any port): one more pushes its oldest out, and each fails once */
        static CoopDirect y[COOP_HS_ADDR + 1];
        uint32_t ip = 0x0400000Au;
        for (i = 0; i <= COOP_HS_ADDR; i++) {
            coop_direct_init(&y[i], 0, "ZZZZ2345");
            jport = (uint16_t)(7000 + i);
            CHECK(shake(&h, &y[i], ip, t + (uint32_t)i));
        }
        jport = 7000;
        CHECK(send_j(&h, &y[0], ip, t, 7) == 0);   /* its handshake is gone */
        for (i = 1; i <= COOP_HS_ADDR; i++) {
            jport = (uint16_t)(7000 + i);
            CHECK(send_j(&h, &y[i], ip, t, 7) == COOP_DIN_WRONG && send_j(&h, &y[i], ip, t, 7) == 0);
        }
        jport = 7000;
        t += COOP_GUARD_MAX;
    }
    {   /* Nobody who can only send in another's name ends or blocks a join. An answer proves nothing: the joiner keeps one
           set of keys per answer and its secret until a datagram of the host's opens, and the host keeps a handshake that
           a datagram did not open with */
        static CoopDirect f;
        CoopHello fa, ga;
        uint32_t ip = 0x0500000Au;
        int wrong = 0, opened = 0;
        coop_direct_init(&j, 0, CODE);
        coop_direct_init(&f, 1, "ZZZZ2345");   /* (the forger: a host without the code) */
        CHECK(coop_direct_hello(&j, HIP, 7140, &m));
        memcpy(wire, &m, sizeof(m));
        CHECK(coop_direct_in(&f, ip, 7000, t, wire, sizeof(m), sizeof(wire), &fa, &rn) == 0 && rn == sizeof(fa));
        memcpy(wire, &m, sizeof(m));
        CHECK(coop_direct_in(&h, ip, 7000, t, wire, sizeof(m), sizeof(wire), &ga, &rn) == 0 && rn == sizeof(ga));
        memcpy(wire, &fa, sizeof(fa));   /* the forged answer comes first, in the host's name */
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, sizeof(fa), sizeof(wire), &r, &rn) == 0 && rn == 0);
        CHECK(coop_direct_ready(&j, HIP, 7140) && !coop_direct_proven(&j, HIP, 7140));
        CHECK(coop_direct_hello(&j, HIP, 7140, &r) && !memcmp(&r, &m, sizeof(m)));   /* still the same HELLO: the host's answer fits it */
        CHECK(send_j(&h, &j, ip, t, 7) == COOP_DIN_WRONG);   /* sealed with the forger's keys: the host says so once ... */
        { uint32_t mg = RDV_E2E_MAGIC; memset(wire, 0x45, 300); memcpy(wire, &mg, 4); }   /* (and garbage in the joiner's name) */
        CHECK(coop_direct_in(&h, ip, 7000, t, wire, 300, sizeof(wire), &r, &rn) == 0);
        memcpy(wire, &m, sizeof(m));     /* ... and keeps the handshake: the joiner's HELLO again gets the same answer, also while its address waits */
        CHECK(coop_guard_wait(&h.guard, ip, t) > 0);
        CHECK(coop_direct_in(&h, ip, 7000, t, wire, sizeof(m), sizeof(wire), &r, &rn) == 0 && rn == sizeof(r) && !memcmp(&r, &ga, sizeof(ga)));
        memcpy(wire, &ga, sizeof(ga));   /* the host's answer, second */
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, sizeof(ga), sizeof(wire), &r, &rn) == 0);
        memcpy(wire, &fa, sizeof(fa));   /* (the forged one again: not a third set of keys, and no counter starts over) */
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, sizeof(fa), sizeof(wire), &r, &rn) == 0);
        for (i = 0; i < 4; i++) {        /* the joiner's datagrams go with each answer's keys in turn: every second one is the host's */
            k = send_j(&h, &j, ip, t, 7);
            CHECK(k > 0 || k == 0);
            opened += k > 0; wrong += k == 0;
        }
        CHECK(opened == 2 && wrong == 2 && coop_direct_ready(&h, ip, 7000));
        CHECK(!coop_direct_proven(&j, HIP, 7140));
        n = dgram(pose, 2, 1, 1, 9);     /* the host's first datagram: only its keys open it, and the forger's are gone with the secret */
        k = coop_direct_seal(&h, ip, 7000, pose, n, wire, sizeof(wire));
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, k, sizeof(wire), &r, &rn) == n && coop_direct_proven(&j, HIP, 7140));
        for (i = 0; i < 4; i++) CHECK(send_j(&h, &j, ip, t, 7) > 0);
        memcpy(wire, &fa, sizeof(fa));
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, sizeof(fa), sizeof(wire), &r, &rn) == 0);
        for (i = 0; i < 4; i++) CHECK(send_j(&h, &j, ip, t, 7) > 0);   /* a late forged answer changes nothing */
        /* the proven joiner's address is not held up by failures in its name: a HELLO and garbage from it (another port), and
           its own new HELLO (its game restarted) is still answered at once */
        coop_direct_init(&x, 0, "ZZZZ2345");
        jport = 7009;
        CHECK(shake(&h, &x, ip, t) && send_j(&h, &x, ip, t, 7) == COOP_DIN_WRONG);
        jport = 7000;
        CHECK(coop_guard_wait(&h.guard, ip, t) > 0);
        CHECK(send_j(&h, &j, ip, t, 7) > 0);
        coop_direct_init(&j, 0, CODE);
        CHECK(shake(&h, &j, ip, t) && send_j(&h, &j, ip, t, 7) > 0);
        /* more answers than a host gives: the joiner starts over with a new HELLO, and the host's answer to that one works */
        coop_direct_init(&j, 0, CODE);
        CHECK(coop_direct_hello(&j, HIP, 7140, &m));
        for (i = 0; i < COOP_HS_N; i++) {
            fa = m; fa.type = PKT_HELLO_ACK; fa.key[0] ^= (uint8_t)(i + 1); fa.key[5] ^= 0x5A;
            memcpy(wire, &fa, sizeof(fa));
            CHECK(coop_direct_in(&j, HIP, 7140, t, wire, sizeof(fa), sizeof(wire), &r, &rn) == 0);
        }
        CHECK(!coop_direct_ready(&j, HIP, 7140) && coop_direct_hello(&j, HIP, 7140, &r) && memcmp(&r, &m, sizeof(m)));
        coop_direct_forget(&h, ip, 7000);
        t += COOP_GUARD_MAX;
        CHECK(shake(&h, &j, ip, t) && send_j(&h, &j, ip, t, 7) > 0);
        t += COOP_GUARD_MAX;
    }
    {   /* the guard table is bounded: more failing addresses than it has push out the oldest */
        CoopGuard g;
        memset(&g, 0, sizeof(g));
        for (i = 0; i < COOP_GUARD_N * 3; i++) coop_guard_fail(&g, 1000 + i, 5000 + i);
        CHECK(coop_guard_wait(&g, 1000, 5000 + i) == 0 && coop_guard_wait(&g, 1000 + i - 1, 5000 + i) > 0);
    }
    {   /* a lost answer: the repeated HELLO gets the same answer (no new keys), a stranger's HELLO flood only COOP_HS_RATE a second */
        CoopHello r2;
        coop_direct_init(&j, 0, CODE);
        CHECK(coop_direct_hello(&j, HIP, 7140, &m));
        memcpy(wire, &m, sizeof(m));
        CHECK(coop_direct_in(&h, JIP, 7000, t, wire, sizeof(m), sizeof(wire), &r, &rn) == 0 && rn == sizeof(r));
        memcpy(wire, &m, sizeof(m));
        CHECK(coop_direct_in(&h, JIP, 7000, t, wire, sizeof(m), sizeof(wire), &r2, &rn) == 0 && rn == sizeof(r2) && !memcmp(&r, &r2, sizeof(r)));
        t += 2000;
        for (i = k = 0; i < 100; i++) {
            coop_direct_init(&x, 0, CODE);
            CHECK(coop_direct_hello(&x, HIP, 7140, &m));
            memcpy(wire, &m, sizeof(m));
            coop_direct_in(&h, 0x0A000000u + i, 7000, t, wire, sizeof(m), sizeof(wire), &r, &rn);
            k += rn > 0;
        }
        CHECK(k == COOP_HS_RATE);
        memcpy(wire, &r2, sizeof(r2));   /* the first answer reaches the joiner late: its keys still open at the host */
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, sizeof(r2), sizeof(wire), &m, &rn) == 0 && coop_direct_ready(&j, HIP, 7140));
        CHECK(send_j(&h, &j, JIP, t, 8) > 0);   /* (the flood pushed out unproven handshakes only) */
        t += 1000;
        coop_direct_init(&x, 0, CODE);
        CHECK(shake(&h, &x, 0x0B000000u, t));   /* a second later the budget is back */
    }
    {   /* malformed handshakes: no answer */
        CoopHello z;
        CHECK(coop_direct_hello(&x, HIP, 7140, &m));
        z = m; z.zero[5] = 1; memcpy(wire, &z, sizeof(z));
        CHECK(coop_direct_in(&h, 0x0C000000u, 7000, t, wire, sizeof(z), sizeof(wire), &r, &rn) == 0 && rn == 0);
        memcpy(wire, &m, sizeof(m));
        CHECK(coop_direct_in(&h, 0x0C000000u, 7000, t, wire, sizeof(m) - 1, sizeof(wire), &r, &rn) == 0 && rn == 0);
        z = m; memset(z.key, 0, 32); memcpy(wire, &z, sizeof(z));   /* a low-order value: no secret in it */
        CHECK(coop_direct_in(&h, 0x0C000001u, 7000, t, wire, sizeof(z), sizeof(wire), &r, &rn) == 0 && rn == 0);
        memcpy(wire, &m, sizeof(m));
        CHECK(coop_direct_in(&j, 0x0C000000u, 7000, t, wire, sizeof(m), sizeof(wire), &r, &rn) == 0 && rn == 0);   /* a joiner answers no HELLO */
        z = m; z.version = COOP_VERSION - 1; memcpy(wire, &z, sizeof(z));
        CHECK(coop_direct_in(&h, 0x0C000000u, 7000, t, wire, sizeof(z), sizeof(wire), &r, &rn) == COOP_DIN_RAW);   /* another build: reported */
        n = dgram(wire, 0, 0, 0, 1);
        CHECK(coop_direct_in(&h, 0x0C000000u, 7000, t, wire, n, sizeof(wire), &r, &rn) == 0);   /* a plain pose of this protocol: dropped */
        ((Pose*)wire)->type = PKT_REJECT;
        CHECK(coop_direct_in(&j, HIP, 7140, t, wire, n, sizeof(wire), &r, &rn) == COOP_DIN_RAW);   /* a rejection: plain text */
        memset(wire, 0x45, 300);
        CHECK(coop_direct_in(&h, JIP, 7000, t, wire, 300, sizeof(wire), &r, &rn) == 0);   /* garbage */
        CHECK(sizeof(CoopHello) == sizeof(Pose));
    }
    /* the table of handshakes is bounded and a proven session stays while handshakes flood in */
    for (i = 0; i < COOP_HS_N * 4; i++) {
        coop_direct_init(&x, 0, CODE);
        t += 1000 / COOP_HS_RATE + 1;
        CHECK(shake(&h, &x, 0x0D000000u + i, t));
    }
    CHECK(send_j(&h, &j, JIP, t, 8) > 0);
    coop_direct_forget(&h, JIP, 7000);
    CHECK(!coop_direct_ready(&h, JIP, 7000) && send_j(&h, &j, JIP, t, 8) == 0);   /* removed: its keys are gone */
    coop_direct_wipe(&h);
    coop_direct_wipe(&j);
}

/* ---------------------------------------------------------------- EV_ATR: what of a partner's record is taken */
static void test_atr(void)
{
    /* EtcAtariSet2 7: attr 0x1234, prm 5 6 7 8, type 2; WalAtariSet2 3 and FlrAtariSet2 1 likewise */
    static const uint8_t ops[3][10] = { { 37, 7, 0x34, 0x12, 5, 6, 7, 8, 2, 0 }, { 123, 3, 1, 0, 0, 0, 0, 0, 4, 0 }, { 124, 1, 0, 0, 2, 0, 0, 0, 1, 0 } };
    AtrSet set[3];
    AtrRec mine, in, r;
    int k;
    for (k = 0; k < 3; k++) CHECK(coop_atr_set(ops[k], &set[k]));
    { uint8_t evtoff[4] = { 11, 7, 1, 0 }; AtrSet x; CHECK(!coop_atr_set(evtoff, &x)); }   /* EtcAtariSet (on/off): not a field write */
    CHECK(set[0].kind == ATR_ETC && set[0].ix == 7 && set[0].attr == 0x1234 && set[0].prm[0] == 5 && set[0].prm[3] == 8 && set[0].type == 2);
    CHECK(set[1].kind == ATR_WAL && set[1].ix == 3 && set[2].kind == ATR_FLR && set[2].ix == 1);
    memset(&mine, 0, sizeof(mine));
    mine.flg = 1; mine.type = 1; mine.id = 9; mine.flr_no = 2; mine.attr = 0x40; mine.prm[0] = 3;
    /* a partner's record with an out-of-range prm0 (itwp/obwp have 32) and everything else changed:
       only flg and the placement are taken */
    in = mine;
    in.flg = 0; in.type = 2; in.id = 200; in.flr_no = 100; in.attr = 0xFFFF; in.prm[0] = 255; in.p[0] = 12.5f; in.p[5] = 3;
    r = mine;
    coop_atr_merge(&r, &in, ATR_ETC, 7, set, 3);
    CHECK(r.flg == 0 && r.p[0] == 12.5f && r.p[5] == 3 && r.type == 1 && r.id == 9 && r.flr_no == 2 && r.attr == 0x40 && r.prm[0] == 3);
    /* what the room's own EtcAtariSet2 7 writes is taken - for that record only; id, flr_no stay */
    in.type = 2; in.attr = 0x1234; in.prm[0] = 5; in.prm[1] = 6; in.prm[2] = 7; in.prm[3] = 8;
    r = mine;
    coop_atr_merge(&r, &in, ATR_ETC, 7, set, 3);
    CHECK(r.type == 2 && r.attr == 0x1234 && r.prm[0] == 5 && r.prm[3] == 8 && r.id == 9 && r.flr_no == 2);
    r = mine;
    coop_atr_merge(&r, &in, ATR_ETC, 8, set, 3);
    CHECK(r.type == 1 && r.prm[0] == 3);
    r = mine;
    coop_atr_merge(&r, &in, ATR_WAL, 7, set, 3);
    CHECK(r.type == 1 && r.attr == 0x40);
    in.prm[3] = 9;   /* one byte off */
    r = mine;
    coop_atr_merge(&r, &in, ATR_ETC, 7, set, 3);
    CHECK(r.type == 1 && r.prm[3] == 0);
}

/* ---------------------------------------------------------------- world event actions */
static void test_trig(void)
{
    /* a then-part: Set ev 10 (6), EvtOn (4), WalAtariSet (4), SetDoorCall (8), LoadWork player (4),
       CommonCtr.12 (6), Sv etc_idx (4), End */
    static const unsigned char d[] = { 5, 1, 10, 0, 0, 0,   20, 0, 1, 6,   10, 8, 1, 0,   51, 0, 6, 0, 2, 4, 1, 30,
                                       101, 0, 0, 0,   105, 12, 1, 0, 1, 0,   8, 20, 0, 0,   0, 0 };
    const int then1 = sizeof(d) - 2;
    unsigned short ok[] = { 0, 6, 10, 14, 22, 26, 32 };
    unsigned short mid[] = { 0, 7 }, back[] = { 6, 0 }, out[] = { 0, then1 }, past[] = { 0, 200 };
    CHECK(coop_trig_ops_ok(d, sizeof(d), 0, then1, ok, 7));
    CHECK(coop_trig_ops_ok(d, sizeof(d), 0, then1, ok + 2, 3));
    CHECK(!coop_trig_ops_ok(d, sizeof(d), 0, then1, mid, 2));     /* B5: inside an instruction */
    CHECK(!coop_trig_ops_ok(d, sizeof(d), 0, then1, back, 2));    /* out of order */
    CHECK(!coop_trig_ops_ok(d, sizeof(d), 0, then1, out, 2));     /* outside the block */
    CHECK(!coop_trig_ops_ok(d, sizeof(d), 0, then1, past, 2));
    CHECK(!coop_trig_ops_ok(d, sizeof(d), 6, then1, ok, 1));      /* before the then-part */
    CHECK(!coop_trig_ops_ok(d, 10, 0, then1, ok, 2));             /* a block past the script */
    CHECK(coop_op_replay(d + 0) && coop_op_replay(d + 6) && coop_op_replay(d + 10) && coop_op_replay(d + 32));
    CHECK(!coop_op_replay(d + 14));   /* SetDoorCall: the partner's own door */
    CHECK(!coop_op_replay(d + 22));   /* LoadWork of the player */
    CHECK(coop_insn_len_raw(d + 26) == 6 && coop_insn_len_raw(d + 14) == 8);
    {   /* a block replayed (coop_glue.c replay): a controller op runs only behind a LoadWork of the list that ran */
        static const unsigned char lw[] = { 101, 1, 2, 0 }, ctr[] = { 105, 12, 1, 0, 1, 0 }, sub[] = { 103, 128 }, mv[] = { 102, 1 };
        int w = 0;
        CHECK(!coop_trig_step(ctr, &w) && !coop_trig_step(sub, &w) && !coop_trig_step(mv, &w));   /* none before it: the work is another script's */
        CHECK(coop_trig_step(d + 0, &w) && coop_trig_step(d + 32, &w) && !w);   /* other actions need no work */
        CHECK(!coop_trig_step(d + 14, &w));               /* (a door: never) */
        CHECK(coop_trig_step(lw, &w) && w && coop_trig_step(ctr, &w) && coop_trig_step(sub, &w) && coop_trig_step(mv, &w));
        CHECK(!coop_trig_step(d + 22, &w) && !w && !coop_trig_step(ctr, &w));   /* behind the player's LoadWork: not run */
        CHECK(coop_trig_step(d + 0, &w) && coop_trig_step(lw, &w) && coop_trig_step(ctr, &w));
    }
}

/* ---------------------------------------------------------------- the save region (EV_BLOB's game state, a card save) */
static int room_ok(int stg, int rom_no, int rcase) { return stg == 1 && rom_no == 5 && rcase <= 1; }
/* the check as it was before the equipped slot was one of its fields (protocol 64's first builds) */
static const char* save_check_old(const uint8_t* b)
{
    int i;
    for (i = 0; i < 256; i++) { uint32_t w; memcpy(&w, b + COOP_SV_ITM + i * 4, 4); if (((w >> 16) & 0xFF) >= 156) return "invalid item data"; }
    return NULL;
}
static void test_save(void)
{
    static uint8_t good[COOP_SV_SIZE + 4];
    uint8_t b[sizeof(good)];
    uint32_t w;
    float f;
    int i, v;
#define ITM(b, i) ((b) + COOP_SV_ITM + (i) * 4)
#define FIELD(off, lo, hi, why) for (v = -128; v < 128; v++) { memcpy(b, good, sizeof(b)); b[off] = (uint8_t)v; \
        CHECK((coop_save_check(b, room_ok) == NULL) == (v >= (lo) && v <= (hi))); if (v < (lo) || v > (hi)) CHECK(!strcmp(coop_save_check(b, room_ok), why)); }
    w = 10; memcpy(good, &w, 4);
    good[COOP_SV_PLY_ID] = 2; good[COOP_SV_STG] = 1; good[COOP_SV_ROM] = 5; good[COOP_SV_RCASE] = 1; good[COOP_SV_POS] = 3; good[COOP_SV_FLR] = (uint8_t)-2;
    w = 2; memcpy(good + COOP_SV_MODE, &w, 4);
    good[COOP_SV_WNO] = 22; good[COOP_SV_WNO + 3] = 7;
    for (i = 0; i < 4; i++) { w = (uint32_t)(i * 3 + 2); memcpy(ITM(good, i * 16), &w, 4); }   /* equipped: slots 2, 5, 8, 11 */
    for (i = 1; i < 256; i++) if (i >= 64 || (i & 15)) { w = (uint32_t)(i % 156) << 16 | 0x0100FFFFu; memcpy(ITM(good, i), &w, 4); }
    for (i = 256; i < 384; i++) if (i < COOP_GRANT0 || i >= COOP_GRANT0 + COOP_GRANT_N * 5) { w = 0xFFFFFFFFu; memcpy(ITM(good, i), &w, 4); }   /* no items: any value */
    w = 62u << 24 | 155u << 16 | 999; memcpy(ITM(good, COOP_GRANT0 + 5), &w, 4);
    CHECK(coop_save_check(good, room_ok) == NULL);
    FIELD(COOP_SV_PLY_ID, 0, 3, "incompatible save data");
    FIELD(COOP_SV_STG, 1, 1, v < 0 || v > 9 ? "incompatible save data" : "room unavailable");
    FIELD(COOP_SV_ROM, 5, 5, v < 0 ? "incompatible save data" : "room unavailable");
    FIELD(COOP_SV_RCASE, 0, 1, v < 0 || v > 9 ? "incompatible save data" : "room unavailable");
    FIELD(COOP_SV_POS, 0, 127, "incompatible save data");
    FIELD(COOP_SV_FLR, -2, 29, "incompatible save data");
    FIELD(COOP_SV_MODE, 0, 2, "incompatible save data");
    for (i = 0; i < 4; i++) FIELD(COOP_SV_WNO + i, 0, 22, "invalid weapon data");
    for (i = 0; i < 3; i++) {   /* the position: finite */
        memcpy(b, good, sizeof(b)); f = NAN; memcpy(b + COOP_SV_PLY_POS + i * 4, &f, 4); CHECK(coop_save_check(b, room_ok));
        memcpy(b, good, sizeof(b)); f = -INFINITY; memcpy(b + COOP_SV_PLY_POS + i * 4, &f, 4); CHECK(coop_save_check(b, room_ok));
        memcpy(b, good, sizeof(b)); f = 99999; memcpy(b + COOP_SV_PLY_POS + i * 4, &f, 4); CHECK(!coop_save_check(b, room_ok));
    }
    memcpy(b, good, sizeof(b)); b[0] = 9; CHECK(coop_save_check(b, room_ok));   /* another version */
    for (i = 0; i < 256; i++) {   /* items the game knows, in every word of the inventories and boxes */
        memcpy(b, good, sizeof(b)); memcpy(&w, ITM(b, i), 4); w = (w & 0xFF00FFFFu) | 156u << 16; memcpy(ITM(b, i), &w, 4);
        CHECK(coop_save_check(b, room_ok) && !strcmp(coop_save_check(b, room_ok), "invalid item data"));
    }
    /* word 0 of each inventory, the equipped slot: 0..11. The game reads and writes pip[(short)pip[0]] with it (weapon.c
       bhCheckBullet, bhCountBullet): any other value is a word outside the 16 of the inventory, up to 128 KB off */
    for (i = 0; i < 4; i++) {
        static const uint32_t bad[] = { 12, 15, 16, 383, 384, 0x7FFF, 0x8000, 0xFFFF, 0x1000B, 0xFF000002u };
        for (v = 0; v < 12; v++) { memcpy(b, good, sizeof(b)); w = (uint32_t)v; memcpy(ITM(b, i * 16), &w, 4); CHECK(!coop_save_check(b, room_ok)); }
        for (v = 0; v < (int)(sizeof(bad) / sizeof(bad[0])); v++) {
            int at = i * 16 + (short)bad[v];   /* the word of sys->itm[384] the game would use */
            memcpy(b, good, sizeof(b)); memcpy(ITM(b, i * 16), &bad[v], 4);
            if (!(bad[v] >> 16 & 0xFF)) CHECK(save_check_old(b) == NULL);   /* the old check took it: its "item" bits are 0 */
            if (bad[v] == 0x7FFF || bad[v] == 0x8000) CHECK(at < 0 || at >= 384);   /* outside the item words altogether */
            CHECK(coop_save_check(b, room_ok) && !strcmp(coop_save_check(b, room_ok), "invalid item data"));
        }
    }
    for (i = 0; i < COOP_GRANT_N; i++)   /* pending event items: an item, a floor (6 bits of -2..29) */
        for (v = 0; v < 256; v++) {
            memcpy(b, good, sizeof(b)); w = (uint32_t)v << 24 | 9u << 16 | 1; memcpy(ITM(b, COOP_GRANT0 + i * 5), &w, 4);
            CHECK((coop_save_check(b, room_ok) == NULL) == (v < 30 || v == 62 || v == 63));
            memcpy(b, good, sizeof(b)); w = (uint32_t)v << 16; memcpy(ITM(b, COOP_GRANT0 + i * 5), &w, 4);
            CHECK((coop_save_check(b, room_ok) == NULL) == (v < 156));
        }
    for (v = 0; v < 64; v++) CHECK(coop_grant_flr_ok(v) == (v < 30 || v > 61) && (!coop_grant_flr_ok(v) || coop_grant_flr(v) == (int8_t)(v << 2) >> 2));
    CHECK(coop_grant_flr(62) == -2 && coop_grant_flr(63) == -1 && coop_grant_flr(29) == 29 && !coop_grant_flr_ok(-1) && !coop_grant_flr_ok(64));
    /* entry numbers (room.c, event.c pc_entry_no): inside the room's count as they are; past it only while the read
       stays in the room file (the disc's doors into 7/3: entries 1..3 of 1), else entry 0 */
    for (v = -130; v < 300; v++) {
        CHECK(coop_entry_fit(v, 4, 1000) == (v >= 0 ? v : 0));
        CHECK(coop_entry_fit(v, 4, 6) == (v >= 0 && v < 6 ? v : 0));
        CHECK(coop_entry_fit(v, 4, 0) == (v >= 0 && v < 4 ? v : 0) && coop_entry_fit(v, 4, -50) == (v >= 0 && v < 4 ? v : 0));
        CHECK(coop_entry_fit(v, 0, 0) == 0);
    }
#undef FIELD
#undef ITM
}

/* ---------------------------------------------------------------- spots that wake enemies (coop_wake_scan) */
static int wakes(const unsigned char* d, int n, const CoopWake* want, int nw)
{
    static const uint32_t evs[1] = { 0 }, eve[1] = { 14 };   /* event 0: the first 14 bytes */
    CoopWake w[8];
    int k = coop_wake_scan(d, n, 14, n, evs, eve, 1, w, 8), i;
    if (k != nw) return 0;
    for (i = 0; i < k; i++) if (w[i].etc != want[i].etc || w[i].ix != want[i].ix) return 0;
    return 1;
}
static void test_wake(void)
{
    /* event 0: LoadWork enemy 4, CommonCtr 46 1, SubCtr 143 1 0 0 0. scd1 from 14: 0/8's floor 6 block (14), a floor 8
       block with a door (60), a floor 9 block starting event 0 (82), a floor 7 block touching no enemy (96), a block on
       trigger 13 (112), End */
    static const unsigned char d[] = {
        101, 1, 4, 0,   105, 46, 1, 0,   103, 143, 1, 0, 0, 0,
        1, 44,   4, 4, 3, 0, 0, 0,   4, 10, 22, 0, 6, 0,   101, 1, 0, 0,   105, 46, 1, 0,   103, 143, 1, 0, 0, 0,
                 5, 10, 22, 0, 6, 1,   12, 6, 1, 0,   5, 4, 3, 0, 0, 1,   3, 0,
        1, 20,   4, 10, 22, 0, 8, 0,   101, 1, 1, 0,   51, 0, 8, 0, 5, 62, 1, 67,   3, 0,
        1, 12,   4, 10, 22, 0, 9, 0,   20, 0, 0, 0,   3, 0,
        1, 14,   4, 10, 22, 0, 7, 0,   5, 4, 1, 0, 0, 0,   3, 0,
        1, 16,   4, 10, 23, 0, 13, 0,   101, 1, 2, 0,   105, 46, 1, 0,   3, 0,
        0, 0 };
    static const CoopWake want[] = { { 0, 6 }, { 0, 9 }, { 1, 13 } }, w2[] = { { 0, 6 }, { 1, 13 } };
    unsigned char e[sizeof(d)];
    CHECK(sizeof(d) == 132 && wakes(d, sizeof(d), want, 3));
    memcpy(e, d, sizeof(d)); e[29] = 0;    /* the floor 6 block loads the player: no wake */
    CHECK(wakes(e, sizeof(e), want + 1, 2));
    memcpy(e, d, sizeof(d)); e[43] = 1;    /* its Set writes a world flag (ev_flg): no wake */
    CHECK(wakes(e, sizeof(e), want + 1, 2));
    memcpy(e, d, sizeof(d)); e[27] = 1;    /* it tests "not on floor 6" */
    CHECK(wakes(e, sizeof(e), want + 1, 2));
    memcpy(e, d, sizeof(d)); e[58] = 2; e[59] = 2;   /* its Endif an ElseCk: an else part (empty) */
    CHECK(wakes(e, sizeof(e), want + 1, 2));
    memcpy(e, d, sizeof(d)); e[93] = 1;    /* the floor 9 block starts event 1, which the script has not */
    CHECK(wakes(e, sizeof(e), w2, 2));
    memcpy(e, d, sizeof(d)); e[102] = 6;   /* the floor 7 block tests floor 6: a block on floor 6 touching no enemy */
    CHECK(wakes(e, sizeof(e), want + 1, 2));
    memcpy(e, d, sizeof(d)); e[90] = 101; e[91] = 1;   /* LoadWork enemy 0 (and 0, 0) in place of the EvtOn */
    CHECK(wakes(e, sizeof(e), want, 3));
    CHECK(wakes(d, 40, want, 0));          /* scd1 past the script's end: nothing */
}

/* ---------------------------------------------------------------- fuzz */
static unsigned int rng = 12345;
static unsigned int rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* what an accepted event may contain (independent of coop_check_event's code) */
static int sane(const Event* e)
{
    int k;
    if (e->type == 0 || e->type >= EV_TYPES) return 0;
    if (e->type == EV_ENE_HIT) for (k = 0; k < 6; k++) if (e->u.eh.jnt[k] < -1 || e->u.eh.jnt[k] > 63) return 0;
    if (e->type == EV_PICKUP && (e->u.pk.undo > 1 || e->u.pk.bit < -1 || e->u.pk.bit >= 512)) return 0;
    if (e->type == EV_FLAGS) { if (e->u.fl.n > 6) return 0; for (k = 0; k < e->u.fl.n; k++) if (e->u.fl.word[k] >= 120 + ENEMY_XDEAD_WORDS) return 0; }
    if (e->type == EV_BLOB || e->type == EV_ESTATE || e->type == EV_OWN) if (e->u.blob.len > 64 || e->u.blob.off + e->u.blob.len > e->u.blob.total || e->u.blob.pad > (e->type == EV_BLOB ? 2 : 1)) return 0;
    if (e->type == EV_OWN && e->u.blob.total != COOP_OWN_SIZE) return 0;
    if (e->type == EV_TRIG && (e->u.tr.n > COOP_TRIG_OPS || e->u.tr.bit >= 1024)) return 0;
    if (e->type == EV_BOX && e->u.bx.nrm + e->u.bx.nadd > 16) return 0;
    if (e->type == EV_ATR && (e->u.at.n > 2 || (e->u.at.kind == ATR_OBJ && (e->u.at.ix[0] < 4 || e->u.at.ix[0] > 31)))) return 0;
    if (e->type == EV_GRANT && (e->u.gt.item == 0 || e->u.gt.item > 155 || e->u.gt.count > 999 || e->stg > 9 || e->rom > 99 ||
                                !(fabsf(e->u.gt.p[0]) <= 320 && fabsf(e->u.gt.p[1]) <= 320 && fabsf(e->u.gt.p[2]) <= 320))) return 0;
    if (e->type == EV_TSCREEN) {
        if (e->u.ts.op < 1 || e->u.ts.op > TS_DECLINE || (e->u.ts.cell > 9 && e->u.ts.cell != 255) || (e->u.ts.pcell > 9 && e->u.ts.pcell != 255)) return 0;
        if ((e->u.ts.op == TS_WANT || e->u.ts.op == TS_DECLINE) && (e->u.ts.cell == 255) != !e->u.ts.take) return 0;
        if (e->u.ts.op == TS_DECLINE && !e->u.ts.take) return 0;
        if (e->u.ts.take && (((e->u.ts.take >> 16) & 0xFF) == 0 || ((e->u.ts.take >> 16) & 0xFF) > 155 || (e->u.ts.take & 0xFFFF) > 999)) return 0;
        for (k = 0; k < 10; k++) if (e->u.ts.inv[k] && (((e->u.ts.inv[k] >> 16) & 0xFF) > 155 || (e->u.ts.inv[k] & 0xFFFF) > 999)) return 0;
        if (e->u.ts.give && (((e->u.ts.give >> 16) & 0xFF) == 0 || (e->u.ts.give & 0xFFFF) > 999)) return 0;
    }
    if (e->type == EV_FX && e->u.fx.id == FX_CALL)   /* (protocol 58) a call: an enemy slot (none for PTCL2V), a node, a function */
        return e->u.fxc.fn < FXN_N && e->u.fxc.node < 64 && (e->u.fxc.fn == FXN_PTCL2V ? e->idx == 255 : e->idx < 255);
    if (e->type == EV_FX && e->u.fx.id != FX_BURST) {   /* what it follows: a slot 0..254 or FX_* */
        int r = coop_fx_get(e->idx, e->u.fx.id == FX_PARTICLE ? e->u.fxp.refs : e->u.fx.id == FX_POOL ? e->u.fxb.refs : e->u.fx.id == FX_ARM ? 0 : e->u.fx.refs, FXR_IDX);
        if (r == 255 || r > FX_NONE) return 0;
    }
    if (e->type == EV_FX && e->u.fx.id == FX_POOL) { for (k = 0; k < 5; k++) if ((uint32_t)e->u.fxb.srt_dir[k] > 15) return 0; return e->u.fxb.bank <= 3; }
    if (e->type == EV_FX && (e->u.fx.id >= 400 || (e->u.fx.id != FX_BURST && e->u.fx.lkono >= 64))) return 0;
    if (e->type == EV_FX && e->u.fx.id == FX_BURST && (e->u.fxr.w[0] > 32 || e->u.fxr.w[4] > 600)) return 0;
    if (e->type == EV_FX && e->u.fx.id == FX_PARTICLE && (e->u.fxp.typ >= FX_PTCL_TYPES || e->u.fxp.lnk >= 64)) return 0;
    return 1;
}

static void fuzz(int iters)
{
    static unsigned char b[COOP_DGRAM_MAX + 64], xbuf[0x900 + 64], copy[sizeof(xbuf)];
    CoopXfer x;
    int i, accepted = 0, evs = 0;
    coop_xfer_init(&x, xbuf, 0x900);
    for (i = 0; i < iters; i++) {
        int n, nev, nene, ext, k, r;
        if (i % 3 == 0) {   /* random bytes after a valid header */
            n = sizeof(Pose) + rnd() % (COOP_DGRAM_MAX - sizeof(Pose));
            for (k = 0; k < n; k++) b[k] = rnd();
            if (i % 2) { Pose p; memcpy(&p, b, sizeof(p)); p.magic = COOP_MAGIC; p.version = COOP_VERSION; p.type = PKT_POSE; memcpy(b, &p, sizeof(p)); }
        } else {            /* a valid datagram, a few bytes or fields changed */
            int ne = rnd() % 9, ns = rnd() % 4;
            int ext1 = rnd() & 1;   /* (one rnd() per statement: the order of a call's arguments is the compiler's) */
            n = dgram(b, ne, ns, ext1, rnd());
            for (k = 0; k < ne; k++) { Event e = ev(1 + rnd() % (EV_TYPES - 1)); memcpy(b + sizeof(Pose) + k * sizeof(Event), &e, sizeof(e)); }
            for (k = rnd() % 6; k > 0 && n > (int)sizeof(Pose); k--) { int at = sizeof(Pose) + rnd() % (n - sizeof(Pose)); b[at] = rnd(); }
            if (rnd() % 8 == 0) n += (int)(rnd() % 5) - 2;
        }
        r = coop_check_all(b, n, rnd() & 1, &nev, &nene, &ext);
        if (r == COOP_OK) {
            accepted++;
            for (k = 0; k < nev; k++) {
                Event e;
                memcpy(&e, b + sizeof(Pose) + k * sizeof(Event), sizeof(e));
                CHECK(sane(&e));
                evs++;
                if (e.type == EV_BLOB) {   /* accepted chunks never write past the transfer */
                    memcpy(copy, xbuf, sizeof(xbuf));
                    if (coop_xfer_chunk(&x, e.u.blob.tid, e.u.blob.total, e.u.blob.off, e.u.blob.len, e.u.blob.data) < 0) CHECK(!memcmp(copy, xbuf, sizeof(xbuf)));
                    CHECK(!memcmp(copy + 0x900, xbuf + 0x900, 64));
                }
            }
        }
        {   /* random chunks straight into a transfer */
            int tid = rnd() % 4, total = rnd() % 0xA00, off = (int)(rnd() % 0xA00) - 64, len = rnd() % 80;
            memcpy(copy, xbuf, sizeof(xbuf));
            if (coop_xfer_chunk(&x, tid, total, off, len, b) < 0) CHECK(!memcmp(copy, xbuf, sizeof(xbuf)));
            CHECK(!memcmp(copy + 0x900, xbuf + 0x900, 64));
        }
    }
    printf("fuzz: %d datagrams, %d accepted (%d events), no crash\n", iters, accepted, evs);
}

/* ---------------------------------------------------------------- snapshots, protocol 45 (CoopSnapTx / CoopSnapRx) */
static float frnd(float lo, float hi) { return lo + (hi - lo) * (rnd() % 100000) / 100000.0f; }
static void snap_new(EneSnap* s, int idx)   /* a valid enemy state */
{
    int k;
    memset(s, 0, sizeof(*s));
    s->idx = idx; s->id = 1 + rnd() % 60; s->mdl = rnd() % 3; s->mnw = rnd() % 512; s->mtn_no = rnd() % 40;
    s->mode[0] = 1; s->flg = 0x1 | (rnd() & 0x80); s->hp = 200; s->hokan_rate = 0x4000; s->mtn_add = 0x10000;
    s->px = frnd(-3000, 3000); s->py = frnd(-50, 50); s->pz = frnd(-3000, 3000); s->ay = rnd() & 0xFFFF;
    for (k = 0; k < 6; k++) s->watr[k] = (&s->px)[k % 3] + frnd(-8, 8);
    s->watr[6] = 2.0f; s->root = rnd() % 4;
    s->link = (s->flg & 0x80) ? 1 + rnd() % 128 : 0;   /* (protocol 55) */
}
static void snap_step(EneSnap* s, uint32_t seq)   /* a frame of it: walks, turns, animates; now and then a new motion or a hit */
{
    int k;
    float dx = frnd(-1.2f, 1.2f), dz = frnd(-1.2f, 1.2f);
    s->px += dx; s->pz += dz;
    for (k = 0; k < 6; k++) s->watr[k] += k % 3 == 0 ? dx : k % 3 == 2 ? dz : frnd(-0.1f, 0.1f);
    s->ay += (int)(rnd() % 400) - 200;
    s->frm_no += s->mtn_add;
    s->neck = ((s->neck + rnd() % 64) & 0xFFFF) | (s->neck & 0xFFFF0000u);   /* the head turning */
    if (rnd() % 40 == 0) { s->mtn_no = rnd() % 40; s->frm_no = 0; s->hokan_count = 6; s->mtn_seq = seq; s->mtn_frm0 = 0; s->mtn_add = 0x8000 + rnd() % 0x10000; }
    if (rnd() % 60 == 0) { s->hp -= 10; s->mode[0] = 2; s->flg ^= 0x4; }
    if (s->hokan_count) s->hokan_count--;
}
static void snap_expect(const EneSnap* s, EneSnap* want)   /* what the receiver must give back */
{
    CoopSnapQ q;
    coop_snap_quant(s, &q);
    CHECK(coop_snap_dequant(&q, s->idx, want));
}

#define SIM_SLOTS 60
typedef struct { double bytes, recs, full; int taken, lost_dg, max_gap, frames, all_frames; uint32_t bad; } SimOut;
/* frames of SIM_SLOTS moving enemies through a channel: datagrams of `dg` bytes lost at loss %, acknowledgements
   `delay` frames late and lost at ack_loss %; the receiver restarted at frame `restart` (0 never). Every snapshot
   taken must be the sender's state, quantized, exactly. */
static int sim_reorder;                 /* % of datagrams held back until after the next frame's */
static void snap_sim(int loss, int ack_loss, int delay, int frames, int restart, int dg, SimOut* o)
{
    static uint8_t held[COOP_DGRAM_MAX];
    int held_n = 0, held_rec = 0;
    uint32_t held_seq = 0;
    static CoopSnapTx t;
    static CoopSnapRx r;
    static EneSnap truth[SIM_SLOTS], out[SIM_SLOTS], truth_at[2][SIM_SLOTS];
    static uint8_t recs[COOP_ENE_SLOTS * COOP_SNAP_REC_MAX], blk[COOP_DGRAM_MAX];
    uint32_t acks[64] = { 0 }, seq;
    int last[SIM_SLOTS], k, rl[SIM_SLOTS];
    memset(o, 0, sizeof(*o));
    coop_snaptx_reset(&t); coop_snaprx_reset(&r);
    for (k = 0; k < SIM_SLOTS; k++) { snap_new(&truth[k], k * 4); last[k] = 0; }
    for (seq = 1; seq <= (uint32_t)frames; seq++) {
        int used = 0, i = 0, ro = 0, part = 0, got_all = 1, got[SIM_SLOTS] = { 0 };
        for (k = 0; k < SIM_SLOTS; k++) {
            int full;
            snap_step(&truth[k], seq);
            rl[k] = coop_snaptx_put(&t, seq, &truth[k], recs + used, (int)sizeof(recs) - used, &full);
            CHECK(rl[k] > 0 && rl[k] <= COOP_SNAP_REC_MAX);
            used += rl[k]; o->full += full;
        }
        o->bytes += used; o->recs += SIM_SLOTS;
        while (i < SIM_SLOTS) {   /* datagrams as send_frame lays them out */
            int b = 0, bl = 0, n;
            while (i + b < SIM_SLOTS && COOP_SNAP_HDR + bl + rl[i + b] <= dg) bl += rl[i + b++];
            blk[0] = (uint8_t)bl; blk[1] = (uint8_t)(bl >> 8); blk[2] = (uint8_t)(part++ | (i + b == SIM_SLOTS ? 0x80 : 0));
            memcpy(blk + COOP_SNAP_HDR, recs + ro, bl);
            CHECK(coop_snap_check(blk, COOP_SNAP_HDR + bl, b) == COOP_OK);
            if (sim_reorder && !held_n && (int)(rnd() % 100) < sim_reorder) {   /* this one comes late */
                memcpy(held, blk, COOP_SNAP_HDR + bl); held_n = COOP_SNAP_HDR + bl; held_rec = b; held_seq = seq;
            } else if ((int)(rnd() % 100) >= loss) {
                n = coop_snaprx_take(&r, seq, blk, COOP_SNAP_HDR + bl, b, out);
                for (k = 0; k < n; k++) {
                    EneSnap want;
                    int s = out[k].idx / 4;
                    snap_expect(&truth[s], &want);
                    CHECK(s < SIM_SLOTS && !memcmp(&want, &out[k], sizeof(want)));
                    got[s] = 1;
                }
                o->taken += n;
            } else o->lost_dg++;
            i += b; ro += bl;
        }
        if (held_n && held_seq != seq) {   /* the late one, after this frame's */
            int n = coop_snaprx_take(&r, held_seq, held, held_n, held_rec, out);
            for (k = 0; k < n; k++) {
                EneSnap want;
                snap_expect(&truth_at[held_seq % 2][out[k].idx / 4], &want);
                CHECK(!memcmp(&want, &out[k], sizeof(want)));
            }
            held_n = 0;
        }
        memcpy(truth_at[seq % 2], truth, sizeof(truth));
        for (k = 0; k < SIM_SLOTS; k++) {
            if (got[k]) { if ((int)seq - last[k] - 1 > o->max_gap && seq > 1) o->max_gap = (int)seq - last[k] - 1; last[k] = (int)seq; }
            else got_all = 0;
        }
        o->all_frames += got_all;
        acks[(seq + delay) % 64] = (int)(rnd() % 100) >= ack_loss ? r.ack : 0;   /* our Pose.snap_ack on its way back */
        if (acks[seq % 64]) coop_snaptx_ack(&t, acks[seq % 64]);
        acks[seq % 64] = 0;
        if (restart && seq == (uint32_t)restart) coop_snaprx_reset(&r);
    }
    o->frames = frames;
    o->bad = r.n_bad;
}

static void test_snapcodec(void)
{
    SimOut o;
    int i, k;
    {   /* the quantization: positions and the capsule within half a step, frames within 1/256 (the whole frame exact), the rest exact */
        double pe = 0, fe = 0;
        for (i = 0; i < 20000; i++) {
            EneSnap s, d;
            CoopSnapQ q;
            snap_new(&s, rnd() % COOP_ENE_SLOTS);
            s.frm_no = rnd() & 0x7FFFFFF; s.mtn_frm0 = rnd() & 0x7FFFFF; s.ax = (int)rnd(); s.az = -(int)(rnd() & 0xFFFF); s.flg2 = rnd(); s.stflg = rnd();
            s.mdflg = rnd(); s.hp = (int)rnd(); s.hokan_rate = (int)rnd(); s.mtn_md = rnd() & 3; s.mtn_seq = rnd(); s.neck = rnd();
            s.mode[1] = rnd(); s.mode[3] = rnd(); s.mnw = i & 1 ? MNW_ROOM : MNW_KEEP; s.mdl = -1;
            coop_snap_quant(&s, &q);
            CHECK(coop_snap_dequant(&q, s.idx, &d));
            CHECK(coop_check_snap(&d) == COOP_OK);
            pe = fmax(pe, fabs(d.px - s.px)); pe = fmax(pe, fabs(d.pz - s.pz)); pe = fmax(pe, fabs(d.py - s.py));
            for (k = 0; k < 7; k++) pe = fmax(pe, fabs(d.watr[k] - s.watr[k]));
            fe = fmax(fe, (s.frm_no - d.frm_no) / 65536.0);
            CHECK(d.frm_no >> 16 == s.frm_no >> 16 && d.frm_no <= s.frm_no && s.frm_no - d.frm_no < 256);
            CHECK(d.idx == s.idx && d.ax == s.ax && d.ay == s.ay && d.az == s.az && d.mtn_no == s.mtn_no && d.mtn_md == s.mtn_md);
            CHECK(d.flg == s.flg && d.flg2 == s.flg2 && d.stflg == s.stflg && d.mdflg == s.mdflg && d.hp == s.hp && d.hokan_rate == s.hokan_rate);
            CHECK(d.hokan_count == s.hokan_count && d.id == s.id && d.root == s.root && d.mdl == s.mdl && d.mnw == s.mnw && !memcmp(d.mode, s.mode, 4));
            CHECK(d.mtn_add == s.mtn_add && d.mtn_seq == s.mtn_seq && d.neck == s.neck && d.mtn_frm0 >> 8 == s.mtn_frm0 >> 8);
        }
        CHECK(pe <= 0.5 / COOP_SNAP_Q + 1e-3 && fe < 1.0 / 256);
        printf("snapshots: quantization error at most %.5f units (1/%g unit steps), %.5f frames\n", pe, COOP_SNAP_Q, fe);
    }
    snap_sim(0, 0, 2, 600, 0, 1100, &o);   /* no loss: every slot every frame, small records */
    CHECK(o.all_frames == o.frames && o.bad == 0 && o.max_gap == 0);
    CHECK(o.bytes / o.recs < 20.0 && o.full <= 3 * SIM_SLOTS);   /* (full until the first acknowledgement is back) */
    printf("snapshots, no loss: %.1f bytes per record, %.0f bytes per frame of %d moving enemies\n", o.bytes / o.recs, o.bytes / o.frames, SIM_SLOTS);
    snap_sim(10, 10, 4, 3000, 0, 400, &o);   /* 10 % datagrams and acknowledgements lost, 4 frames back: never a wrong one, never a base missing */
    CHECK(o.bad == 0 && o.max_gap <= 8 && o.taken > 0.8 * o.frames * SIM_SLOTS);
    printf("snapshots, 10%% loss: %.1f bytes per record, %.2f full records per frame, longest gap %d frames, %.1f%% of frames whole\n",
           o.bytes / o.recs, o.full / o.frames, o.max_gap, 100.0 * o.all_frames / o.frames);
    snap_sim(50, 50, 6, 2000, 0, 300, &o);   /* half of everything lost: still never wrong */
    CHECK(o.bad == 0 && o.taken > 0);
    snap_sim(0, 100, 2, 200, 0, 1100, &o);   /* no acknowledgement ever: full records, all taken */
    CHECK(o.bad == 0 && o.all_frames == o.frames && o.full == o.recs);
    sim_reorder = 5;   /* 5 % of datagrams a frame late, 5 % lost: late ones are taken and exact */
    snap_sim(5, 5, 3, 2000, 0, 400, &o);
    CHECK(o.bad == 0 && o.max_gap <= 8);
    sim_reorder = 0;
    snap_sim(2, 2, 3, 600, 300, 600, &o);    /* the receiver restarts: records without their base until they age out, then whole again */
    CHECK(o.bad > 0 && o.max_gap <= COOP_SNAP_HIST + 3 + 4 && o.all_frames > o.frames - COOP_SNAP_HIST - 40);
    printf("snapshots, receiver restarted: %u records dropped, longest gap %d frames\n", o.bad, o.max_gap);
    {   /* older frames are not taken; a frame is whole only with all its parts */
        static CoopSnapTx t;
        static CoopSnapRx r;
        EneSnap s, out[2];
        uint8_t b[256];
        int n;
        coop_snaptx_reset(&t); coop_snaprx_reset(&r);
        snap_new(&s, 7);
        n = coop_snaptx_put(&t, 10, &s, b + COOP_SNAP_HDR, 200, NULL);
        b[0] = (uint8_t)n; b[1] = 0; b[2] = 1 | 0x80;   /* part 1, the last: part 0 missing */
        CHECK(coop_snaprx_take(&r, 10, b, n + COOP_SNAP_HDR, 1, out) == 1 && r.ack == 0);
        b[2] = 0;
        CHECK(coop_snaprx_take(&r, 10, b, n + COOP_SNAP_HDR, 1, out) == 1 && r.ack == 10);
        CHECK(coop_snaprx_take(&r, 9, b, n + COOP_SNAP_HDR, 1, out) == 1 && r.ack == 10);   /* a late frame (playout buffers take them) */
        CHECK(coop_snaprx_take(&r, 10 - COOP_SNAP_HIST, b, n + COOP_SNAP_HDR, 1, out) == 0);   /* too late */
        CHECK(coop_snaptx_put(&t, 0, &s, b, 200, NULL) == 0);
        coop_snaptx_ack(&t, 10);
        CHECK(t.acked[7] == 10);
        coop_snaptx_ack(&t, 11);   /* a frame that never had slot 7 */
        CHECK(t.acked[7] == 10);
        n = coop_snaptx_put(&t, 11, &s, b + COOP_SNAP_HDR, 200, NULL);
        CHECK(n == 3 && b[COOP_SNAP_HDR + 1] == 1);   /* unchanged: slot, age 1, an empty mask */
        CHECK(coop_snaptx_put(&t, 12, &s, b, 2, NULL) == 0);   /* no room: nothing noted */
        CHECK(t.h[7][12 % COOP_SNAP_HIST].seq != 12);
    }
}

static void fuzz_snap(int iters)
{
    static CoopSnapTx t;
    static CoopSnapRx r;
    static EneSnap truth[8], out[COOP_ENE_SLOTS];
    static uint8_t b[COOP_DGRAM_MAX];
    uint32_t seq = 1;
    int i, k, ok = 0, taken = 0;
    coop_snaptx_reset(&t); coop_snaprx_reset(&r);
    for (k = 0; k < 8; k++) snap_new(&truth[k], k);
    for (i = 0; i < iters; i++, seq++) {
        int n = COOP_SNAP_HDR, nrec, got;
        if (i % 2) {   /* a valid frame (bases on both sides), then a few bytes changed */
            for (k = 0; k < 8; k++) { snap_step(&truth[k], seq); n += coop_snaptx_put(&t, seq, &truth[k], b + n, (int)sizeof(b) - n, NULL); }
            b[0] = (uint8_t)(n - COOP_SNAP_HDR); b[1] = (uint8_t)((n - COOP_SNAP_HDR) >> 8); b[2] = 0x80;
            nrec = 8;
            if (rnd() % 3) for (k = rnd() % 4; k >= 0; k--) { int at = rnd() % n; b[at] = rnd(); }
            if (rnd() % 8 == 0) nrec = rnd() % 12;
            if (rnd() % 8 == 0) n = rnd() % (n + 4);
        } else {       /* random bytes, a random count */
            n = rnd() % (int)sizeof(b);
            for (k = 0; k < n; k++) b[k] = rnd();
            if (rnd() & 1 && n >= 2) { b[0] = (uint8_t)(n - COOP_SNAP_HDR); b[1] = (uint8_t)((n - COOP_SNAP_HDR) >> 8); }
            nrec = rnd() % 256;
        }
        ok += coop_snap_check(b, n, nrec) == COOP_OK;
        got = coop_snaprx_take(&r, rnd() % 4 ? seq : rnd(), b, n, nrec, out);
        CHECK(got >= 0 && got <= nrec);
        for (k = 0; k < got; k++) CHECK(coop_check_snap(&out[k]) == COOP_OK);
        taken += got;
        coop_snaptx_ack(&t, rnd() % 3 ? r.ack : rnd());
    }
    printf("fuzz: %d snapshot blocks, %d well-formed, %d snapshots taken, no crash\n", iters, ok, taken);
}

/* ---------------------------------------------------------------- enemy targets (coop_pick_target) */
static int pick(int cur, float d0, float d1, int b0, int b1, int f0, int f1, int commit)
{
    CoopTgtIn in = { { d0, d1 }, { b0, b1 }, { f0, f1 }, commit };
    return coop_pick_target(cur, &in);
}
/* coop_ene_modes_ok: a partner's type and modes never index past the tables of the types that change hands
   (en01 en01b en04 en05 en09 en26; protocol 54 the hand-in's en03 en06 en07 en08 en10 en11 en19 en20 en21 en22 en23 en24 en25;
   protocol 57 the bosses en02 en12 en16 en17 en54 en55), nor a NULL entry (en19's Mode0[4], en16's [2..4], the knights' [2] [4]);
   what the game itself runs passes */
static void test_ene_modes(void)
{
    static const struct { int id, types, m2[4], brain, nul; } T[] = {   /* the decomp's table sizes (Nage of en05: none) */
        { 4, 3, { 13, 2, 3, 1 }, 12 }, { 5, 8, { 18, 1000, 14, 9 }, 0 }, { 9, 11, { 15, 2, 11, 1 }, 12 }, { 26, 1000, { 17, 1, 16, 1 }, 0 },
        { 3, 2, { 20, 2, 13, 6 }, 0 }, { 6, 1, { 11, 1, 2, 5 }, 0 }, { 7, 2, { 9, 2, 1000, 7 }, 0 }, { 8, 1000, { 3, 1000, 1000, 1000 }, 0 },
        { 10, 1000, { 3, 1000, 1000, 1000 }, 0 }, { 11, 5, { 10, 1000, 1000, 1000 }, 0 }, { 19, 3, { 1000, 1000, 1000, 1000 }, 0 },
        { 20, 1000, { 8, 1000, 1000, 1000 }, 0 }, { 21, 1000, { 9, 1, 1000, 1 }, 0 }, { 22, 1, { 7, 1000, 3, 2 }, 6 },
        { 23, 2, { 13, 1, 8, 4 }, 0 }, { 24, 1, { 6, 1000, 1000, 1000 }, 0 }, { 25, 1000, { 4, 1000, 1000, 1000 }, 0 },
        { 2, 1000, { 6, 1000, 2, 2 }, 0 }, { 12, 2, { 8, 1, 1, 1 }, 0 }, { 16, 1000, { 3, 1000, 1000, 1000 }, 0, 0x1C },
        { 17, 1000, { 7, 1000, 1, 1000 }, 7 }, { 54, 1, { 1, 1000, 1, 1000 }, 0, 0x14 }, { 55, 1, { 1, 1000, 1, 1000 }, 0, 0x14 },
    };
    const int nt = (int)(sizeof(T) / sizeof(T[0]));
    int k, type, m0, m1, m2, up, bad = 0;
    for (type = 0; type < 256; type++)
        for (m0 = 0; m0 < 256; m0++)
            for (m1 = 0; m1 < 4; m1++)
                for (m2 = 0; m2 < 256; m2++) {
                    for (up = 0; up < 2; up++) {   /* the zombie: *Type[16], mode2 (+10 for types 2 3 6 7 9) in 17 / 4 / 17 / 4 */
                        int ten = (m0 == 1 || m0 == 3) && (type == 2 || type == 3 || type == 6 || type == 7 || type == 9), i = m2 + 10 * ten;
                        int nul = !up && ((m0 == 1 && i == 13) || (m0 == 2 && i == 3) || (m0 == 3 && (i == 12 || i == 13)));
                        int n = m0 == 1 || m0 == 3 ? 17 : 4;
                        if (coop_ene_modes_ok(1, type, m0, m1, m2, up) && (type >= 16 || m0 > 5 || (m0 >= 1 && m0 <= 4 && (i >= n || nul)) ||
                                                                            (m0 == 4 && !m2 && m1 >= 3)))
                            bad++;
                    }
                    for (k = 0; k < nt; k++)
                        if (coop_ene_modes_ok(T[k].id, type, m0, m1, m2, 0) &&
                            (type >= T[k].types || m0 > 5 || (m0 >= 1 && m0 <= 4 && m2 >= T[k].m2[m0 - 1]) || (m0 == 1 && m1 == 1 && T[k].brain && m2 >= T[k].brain) ||
                             (T[k].id == 19 && m0 == 4) || (m0 < 8 && (T[k].nul >> m0 & 1))))
                            bad++;
                }
    CHECK(bad == 0);
    CHECK(coop_ene_modes_ok(1, 0, 1, 1, 16, 0) && !coop_ene_modes_ok(1, 0, 1, 1, 13, 0) && coop_ene_modes_ok(1, 0, 1, 1, 13, 1));
    CHECK(coop_ene_modes_ok(1, 2, 1, 1, 6, 0) && !coop_ene_modes_ok(1, 2, 1, 1, 7, 0) && !coop_ene_modes_ok(1, 2, 1, 1, 3, 0));   /* a crawler */
    CHECK(coop_ene_modes_ok(1, 15, 2, 0, 2, 0) && !coop_ene_modes_ok(1, 16, 1, 0, 0, 0) && !coop_ene_modes_ok(1, 0, 6, 0, 0, 0));
    CHECK(coop_ene_modes_ok(1, 0, 4, 2, 0, 0) && !coop_ene_modes_ok(1, 0, 4, 3, 0, 0) && coop_ene_modes_ok(1, 0, 5, 9, 99, 0));
    CHECK(coop_ene_modes_ok(4, 2, 1, 0, 12, 0) && !coop_ene_modes_ok(4, 2, 1, 1, 12, 0) && !coop_ene_modes_ok(4, 3, 1, 0, 0, 0));
    CHECK(coop_ene_modes_ok(5, 7, 2, 0, 200, 0) && !coop_ene_modes_ok(5, 8, 1, 0, 0, 0) && !coop_ene_modes_ok(5, 0, 4, 0, 9, 0));
    CHECK(coop_ene_modes_ok(9, 10, 1, 0, 14, 0) && !coop_ene_modes_ok(9, 11, 1, 0, 0, 0) && !coop_ene_modes_ok(26, 200, 3, 0, 16, 0));
    CHECK(coop_ene_modes_ok(7, 1, 1, 1, 8, 0) && !coop_ene_modes_ok(7, 1, 1, 1, 9, 0) && coop_ene_modes_ok(7, 1, 3, 0, 200, 0));   /* a bat: Damage has no table */
    CHECK(coop_ene_modes_ok(19, 2, 5, 0, 0, 0) && !coop_ene_modes_ok(19, 0, 4, 0, 0, 0) && !coop_ene_modes_ok(19, 3, 1, 0, 0, 0));   /* the Tyrant: NULL Mode0[4] */
    CHECK(!coop_ene_modes_ok(24, 0, 6, 0, 0, 0));   /* a baby spider inside its mother (Mode0[6]) never takes a partner's state */
    CHECK(coop_ene_modes_ok(13, 1, 255, 255, 255, 0) && !coop_ene_modes_ok(13, 2, 0, 0, 0, 0));   /* not a type that changes hands: its type only */
    CHECK(coop_ene_modes_ok(18, 9, 0, 0, 0, 0) && !coop_ene_modes_ok(18, 10, 0, 0, 0, 0) && coop_ene_modes_ok(29, 200, 1, 0, 0, 0));
    /* (protocol 57) the bosses: their real modes pass, past their tables or a NULL Mode0 entry not */
    CHECK(coop_ene_modes_ok(2, 1, 1, 1, 5, 0) && coop_ene_modes_ok(2, 0, 4, 0, 1, 0) && !coop_ene_modes_ok(2, 0, 1, 0, 6, 0) &&
          !coop_ene_modes_ok(2, 0, 3, 0, 2, 0) && !coop_ene_modes_ok(2, 0, 6, 0, 0, 0));   /* the Gulp Worm */
    CHECK(coop_ene_modes_ok(12, 1, 1, 1, 1, 0) && coop_ene_modes_ok(12, 0, 1, 0, 7, 0) && coop_ene_modes_ok(12, 0, 2, 0, 0, 0) &&
          !coop_ene_modes_ok(12, 2, 1, 1, 1, 0) && !coop_ene_modes_ok(12, 0, 1, 0, 8, 0) && !coop_ene_modes_ok(12, 0, 4, 0, 1, 0));   /* Alexia 1 */
    CHECK(coop_ene_modes_ok(16, 1, 1, 1, 2, 0) && coop_ene_modes_ok(16, 0, 5, 0, 9, 0) && !coop_ene_modes_ok(16, 0, 1, 0, 3, 0) &&
          !coop_ene_modes_ok(16, 0, 2, 0, 0, 0) && !coop_ene_modes_ok(16, 0, 3, 0, 0, 0) && !coop_ene_modes_ok(16, 0, 4, 0, 0, 0));   /* Alfred */
    CHECK(coop_ene_modes_ok(17, 0, 1, 1, 6, 0) && coop_ene_modes_ok(17, 0, 3, 0, 0, 0) && coop_ene_modes_ok(17, 0, 2, 0, 50, 0) &&
          !coop_ene_modes_ok(17, 0, 1, 1, 7, 0) && !coop_ene_modes_ok(17, 0, 3, 0, 1, 0));   /* Steve */
    CHECK(coop_ene_modes_ok(54, 0, 1, 0, 0, 0) && coop_ene_modes_ok(55, 0, 3, 0, 0, 0) && !coop_ene_modes_ok(54, 1, 1, 0, 0, 0) &&
          !coop_ene_modes_ok(55, 0, 1, 0, 1, 0) && !coop_ene_modes_ok(54, 0, 2, 0, 0, 0) && !coop_ene_modes_ok(55, 0, 4, 0, 0, 0));   /* the knights */
}

static void test_target(void)
{
    float n = 10.0f * 10.0f, f = 13.0f * 13.0f;   /* 1 m and 1.3 m, squared */
    enum { F = COOP_TGT_FREE, A = COOP_TGT_ATTACK, HOLD = COOP_TGT_HOLD };
    /* nearer player wins only by the margin: 1.0 vs 1.1 m keeps the target either way */
    CHECK(pick(0, n, 11.0f * 11.0f, 0, 0, 0, 0, F) == 0);
    CHECK(pick(1, 11.0f * 11.0f, n, 0, 0, 0, 0, F) == 1);
    CHECK(pick(0, f, n, 0, 0, 0, 0, F) == 1);
    CHECK(pick(1, n, f, 0, 0, 0, 0, F) == 0);
    /* no flipping back and forth around equal distances */
    { int t = 0, k; for (k = 0; k < 100; k++) t = pick(t, k & 1 ? n : n * 1.2f, k & 1 ? n * 1.2f : n, 0, 0, 0, 0, F); CHECK(t == 0); }
    /* holding (or driving its victim's motions): the victim stays, whatever the distances or who is busy */
    CHECK(pick(0, 30.0f * 30.0f, 1.0f, 0, 0, 0, 1, HOLD) == 0);
    CHECK(pick(0, 90.0f * 90.0f, 1.0f, 0, 0, 0, 1, HOLD) == 0);
    CHECK(pick(1, 1.0f, 30.0f * 30.0f, 0, 1, 1, 0, HOLD) == 1);
    CHECK(pick(0, n, n, 1, 0, 0, 0, HOLD) == 0);
    /* its grab/bite state: the victim stays while within 3 m, not when it is farther */
    CHECK(pick(0, 30.0f * 30.0f, 1.0f, 0, 0, 0, 1, A) == 0);
    CHECK(pick(1, 1.0f, 30.0f * 30.0f, 0, 1, 0, 0, A) == 1);
    CHECK(pick(0, n, n, 1, 0, 0, 0, A) == 0);
    CHECK(pick(0, 50.0f * 50.0f, n, 0, 0, 0, 0, A) == 1);
    CHECK(pick(0, 50.0f * 50.0f, n, 0, 1, 0, 0, A) == 0);   /* (not to a busy one) */
    /* its hit and death states commit to nobody: a staggering enemy takes the nearer player */
    CHECK(pick(0, 50.0f * 50.0f, n, 0, 0, 0, 0, F) == 1);
    /* a busy target is left for the free player within reach, not beyond it */
    CHECK(pick(0, n, f, 1, 0, 0, 0, F) == 1);
    CHECK(pick(1, f, n, 0, 1, 0, 0, F) == 0);
    CHECK(pick(0, n, 50.0f * 50.0f, 1, 0, 0, 0, F) == 0);
    /* never to a busy player, however near (also one the loop guard keeps it away from) */
    CHECK(pick(0, f * 4.0f, 1.0f, 0, 1, 0, 0, F) == 0);
    CHECK(pick(0, n, n, 1, 1, 0, 0, F) == 0);
    /* right in front: the player it would walk into is its target, before the distance rule */
    CHECK(pick(0, 12.0f * 12.0f, 11.0f * 11.0f, 0, 0, 0, 1, F) == 1);   /* 1.1 m in front vs 1.2 m behind */
    CHECK(pick(0, 10.0f * 10.0f, 14.0f * 14.0f, 0, 0, 0, 1, F) == 1);   /* also when the other is a little nearer, behind it */
    CHECK(pick(1, 10.0f * 10.0f, 14.0f * 14.0f, 0, 0, 0, 1, F) == 1);   /* and it stays (no flip back to the nearer) */
    CHECK(pick(0, 5.0f * 5.0f, 14.0f * 14.0f, 0, 0, 0, 1, F) == 0);     /* not over a target at less than half the distance */
    CHECK(pick(1, 5.0f * 5.0f, 14.0f * 14.0f, 0, 0, 0, 1, F) == 0);     /* (which it turns to) */
    CHECK(pick(0, 4.5f * 4.5f, 14.0f * 14.0f, 0, 0, 1, 0, F) == 0);     /* and then keeps */
    CHECK(pick(0, 14.0f * 14.0f, 10.0f * 10.0f, 0, 0, 1, 1, F) == 0);   /* both in front: it keeps its target */
    CHECK(pick(1, 10.0f * 10.0f, 14.0f * 14.0f, 0, 0, 1, 1, F) == 1);
    CHECK(pick(0, 14.0f * 14.0f, 5.0f * 5.0f, 0, 0, 1, 1, F) == 1);     /* (or the one at less than half the distance) */
    CHECK(pick(0, 12.0f * 12.0f, 11.0f * 11.0f, 0, 0, 0, 1, A) == 0);   /* mid-attack it keeps its victim */
    /* the anti flip-flop holds with the front rule: two players crossing in front alternately keep one target */
    { int t = 0, k, flips = 0; for (k = 0; k < 100; k++) { int u = pick(t, n, n, 0, 0, 1, 1, F); flips += u != t; t = u; } CHECK(flips == 0); }
    /* the loop guard: the third attack within the window trips it, then the enemy cools down */
    {
        CoopAtk a = { 0 };
        CHECK(!coop_atk_note(&a, 1000) && !coop_atk_note(&a, 1025));
        CHECK(coop_atk_note(&a, 1050));
        CHECK(coop_atk_cooling(&a, 1051) && coop_atk_cooling(&a, 1050 + COOP_LOOP_COOL - 1) && !coop_atk_cooling(&a, 1050 + COOP_LOOP_COOL));
        /* attacks spread wider than the window never trip it (a retail pace: a grab, then another) */
        memset(&a, 0, sizeof(a));
        { unsigned int t; int hit = 0; for (t = 100; t < 5000; t += COOP_LOOP_WIN / 2 + 1) hit |= coop_atk_note(&a, t); CHECK(!hit); }
        /* a Hunter's swipes, 36 frames apart, are no loop; a grab started again every 20 frames is */
        memset(&a, 0, sizeof(a));
        { unsigned int t; int hit = 0; for (t = 100; t < 5000; t += 36) hit |= coop_atk_note(&a, t); CHECK(!hit); }
        memset(&a, 0, sizeof(a));
        CHECK(!coop_atk_note(&a, 100) && !coop_atk_note(&a, 120) && coop_atk_note(&a, 140));
        memset(&a, 0, sizeof(a));
        CHECK(!coop_atk_cooling(&a, 0) && !coop_atk_cooling(&a, 12345));
    }
}

/* ---------------------------------------------------------------- playout (ctest coop_playout)
   Synthetic paths: the host sends frame k (m datagrams back to back) on its 29.97 Hz grid, with clock drift, stalls it
   catches up from and a re-phase; each datagram gets delay + uniform jitter (+ spikes), never overtakes the one before
   (as udp_proxy.py), some are lost. The guest's hand-offs run on their own grid at a phase; at each it feeds what
   arrived and asks for P. Measured: uneven steps of P (!= +1), shown frames not complete yet (late; lost ones apart),
   the display lag (hand-off minus the host's send of the frame shown). */
typedef struct { const char* name; double delay, jit, loss, spike_p, spike_ms, drift_ppm, phase_ms; int frames, dg, stall_every, stall_len, rephase_at;
                 double rephase_ms; } PoPath;
typedef struct { double uneven, missing, lost, lag, ow98; int back, uneven_tail; } PoRes;
static uint32_t po_rng = 12345;
static double po_u(void) { po_rng = po_rng * 1664525u + 1013904223u; return (po_rng >> 8) / 16777216.0; }
static int cmpd(const void* a, const void* b) { double x = *(const double*)a, y = *(const double*)b; return (x > y) - (x < y); }
static PoRes po_run(const PoPath* p)
{
    static CoopPlayout po;
    int n = p->frames, k, j, na = 0, i = 0, shown = 0, une = 0, miss = 0, nlost = 0, back = 0, tail = 0, lagn = 0;
    double* S = calloc(n + 1, sizeof(double)), *done = calloc(n + 1, sizeof(double)), *ow = calloc(n + 1, sizeof(double));
    char* lost = calloc(n + 1, 1);
    struct { double t; uint32_t seq; }* A = calloc((size_t)(n + 1) * p->dg, sizeof(*A));
    double last = 0, stall_end = 0, h, lag = 0, T = COOP_TICK_US, start;
    uint32_t P, prev = 0;
    PoRes r;
    coop_playout_reset(&po);
    for (k = 1; k <= n; k++) {
        double g = 1e6 + k * T * (1 + p->drift_ppm * 1e-6);
        if (p->stall_every && k % p->stall_every == 0) stall_end = g + p->stall_len * T;   /* this frame and the next ones late, then back to back */
        if (p->rephase_at && k >= p->rephase_at) g += p->rephase_ms * 1000;
        S[k] = g > stall_end ? g : stall_end;
        for (j = 0; j < p->dg; j++) {
            double d = (p->delay + (po_u() * 2 - 1) * p->jit) * 1000, t;
            if (po_u() < p->spike_p) d += po_u() * p->spike_ms * 1000;
            if (po_u() * 100 < p->loss) { lost[k] = 1; continue; }
            t = S[k] + j * 50 + (d > 0 ? d : 0);
            if (t < last) t = last;
            last = t;
            A[na].t = t; A[na++].seq = k;
            if (t > done[k]) done[k] = t;
        }
    }
    for (k = 1; k <= n; k++) { ow[k - 1] = lost[k] ? 0 : done[k] - S[k]; nlost += lost[k]; }
    qsort(ow, n, sizeof(double), cmpd);
    start = 1e6 + 100 * T + p->phase_ms * 1000;   /* after 100 frames */
    for (h = 1e6 + p->phase_ms * 1000; h < S[n] - 5 * T; h += T) {
        while (i < na && A[i].t <= h) { coop_playout_arrive(&po, A[i].seq, (uint64_t)A[i].t, 1); i++; }
        if (!coop_playout_frame(&po, (uint64_t)h, &P)) continue;
        if (h >= start && prev) {
            shown++;
            une += P - prev != 1;
            back += (int32_t)(P - prev) < 0;
            if (p->rephase_at && h > S[p->rephase_at] + 60 * T) tail += P - prev != 1;
            if (P >= 1 && P <= (uint32_t)n) {
                miss += lost[P] || done[P] > h;
                lag += h - S[P]; lagn++;
            }
        }
        prev = P;
    }
    r.uneven = 100.0 * une / (shown ? shown : 1);
    r.missing = 100.0 * miss / (shown ? shown : 1);
    r.lost = 100.0 * nlost / n;
    r.lag = lag / (lagn ? lagn : 1) / 1000;
    r.ow98 = ow[nlost + (int)(0.98 * (n - nlost - 1))] / 1000;
    r.back = back; r.uneven_tail = tail;
    printf("playout %-28s uneven %.3f%%  shown frames not in %.3f%% (frames lost %.2f%%)  lag %.1f ms (one way p98 %.1f)  margin %.1f ms\n",
           p->name, r.uneven, r.missing, r.lost, r.lag, r.ow98, coop_playout_margin_ms(&po));
    free(S); free(done); free(ow); free(lost); free(A);
    return r;
}

/* 30 Hz, 20 ms one way, exact stamps; at 10 s for H ms either the path holds every datagram and delivers them in one
   burst at its end (any OS), or the receiver stalls with no hand-off and reads them at its end, the first stamped
   exact, the rest with the read time (Windows). Frames where P is older than the CoopSnapHist (every puppet frozen). */
static int po_freeze(int H, int hitch)
{
    static CoopPlayout po;
    double T = COOP_TICK_US, t0 = 1e6, fs = t0 + 300 * T, fe = fs + H * 1000.0;
    uint32_t P, seq = 1, last = 0;
    int f, out = 0;
    coop_playout_reset(&po);
    for (f = 0; f < 30 * 90; f++) {
        double now = t0 + f * T + 5000;
        if (hitch && now >= fs && now < fe) continue;
        for (;;) {
            double a = t0 + seq * T + 20000;
            int ex = 1;
            if (a >= fs && a < fe) {
                if (!hitch) a = fe + (seq % 3) * 100;
                else if (a - fs >= T) { a = now; ex = 0; }
            }
            if (a > now) break;
            coop_playout_arrive(&po, seq++, (uint64_t)a, ex);
        }
        if (!coop_playout_frame(&po, (uint64_t)now, &P)) continue;
        if ((int32_t)(P - last) < 0) out += 1000;
        last = P;
        out += (int32_t)(po.newest - P) >= COOP_HIST;
    }
    return out;
}

static void test_playout(void)
{
    static const PoPath paths[] = {
        { "LAN", 0.2, 0.1, 0, 0, 0, 0, 7, 9000, 4 },
        { "30+-8", 30, 8, 0, 0, 0, 0, 13, 9000, 4 },
        { "60+-25, 2% loss", 60, 25, 2, 0, 0, 0, 21, 9000, 4 },
        { "relay 40+-12", 40, 12, 0, 0, 0, 0, 3, 9000, 5 },
        { "30+-3, 2% spikes +60", 30, 3, 0, 0.02, 60, 0, 29, 9000, 4 },
        { "30+-8, drift +50 ppm", 30, 8, 0, 0, 0, 50, 11, 36000, 4 },
        { "30+-8, drift -50 ppm", 30, 8, 0, 0, 0, -50, 17, 36000, 4 },
        { "30+-8, host clock 33 ms off", 30, 8, 0, 0, 0, 0, 32.9, 9000, 4 },
    };
    int k;
    for (k = 0; k < (int)(sizeof(paths) / sizeof(paths[0])); k++) {
        PoRes r = po_run(&paths[k]);
        double frame_lost = 100.0 - 100.0 * pow(1 - paths[k].loss / 100, paths[k].dg);
        CHECK(r.uneven <= (paths[k].drift_ppm ? 0.05 : 0.5));
        CHECK(r.missing <= frame_lost + 0.5 + (paths[k].spike_p ? 2.0 : 0));   /* (a spike over the margin is late: 98th percentile) */
        CHECK(r.lag <= r.ow98 + COOP_TICK_US / 1000 + 4);
        CHECK(r.back == 0);
    }
    {   /* the host stalls 3 frames every 20 s and catches up: one hold and one catch-up step each at most */
        PoPath p = { "30+-8, stalls", 30, 8, 0, 0, 0, 0, 5, 9000, 4, 600, 3 };
        PoRes r = po_run(&p);
        CHECK(r.uneven * 9000 / 100 <= 3.0 * 9000 / 600 + 0.005 * 9000);
        CHECK(r.back == 0 && r.missing < 3.0);
    }
    {   /* the host stops for 1.5 s and its grid re-phases: no step back, in step again 2 s later */
        PoPath p = { "30+-8, re-phase 1.5 s", 30, 8, 0, 0, 0, 0, 9, 9000, 4, 0, 0, 3000, 1500 };
        PoRes r = po_run(&p);
        CHECK(r.back == 0 && r.uneven_tail <= 1);
        CHECK(r.lag <= r.ow98 + COOP_TICK_US / 1000 + 4 + 1500.0 * 60 / 9000);
    }
    {   /* a burst after a path freeze, a Windows receiver hitch: the re-anchor stays under the cap, no freeze, no step back */
        static const int H[] = { 300, 600, 1000, 2000, 3000 };
        int k;
        for (k = 0; k < 5; k++) { CHECK(po_freeze(H[k], 0) == 0); CHECK(po_freeze(H[k], 1) == 0); }
    }
    {   /* a slot's state at P: exact, between two (also a turn across 0), carried on (at most COOP_PO_EXTRA), held, once when old */
        static CoopSnapHist h;
        EneSnap s, o;
        uint32_t from;
        memset(&h, 0, sizeof(h)); memset(&s, 0, sizeof(s));
        s.mtn_no = 3; s.frm_no = 10 << 16; s.px = 100; s.ay = 0xFFF0; s.hp = 50;
        coop_hist_put(&h, 100, &s);
        CHECK(coop_hist_at(&h, 99, 0, &o, &from) == COOP_AT_NONE);
        CHECK(coop_hist_at(&h, 100, 0, &o, &from) == COOP_AT_EXACT && from == 100 && o.px == 100);
        CHECK(coop_hist_at(&h, 102, 100, &o, &from) == COOP_AT_EXTRAP && o.px == 100 && o.frm_no == 10 << 16);   /* one snapshot: held */
        s.frm_no = 12 << 16; s.px = 104; s.ay = 0x10; s.hp = 40;
        coop_hist_put(&h, 102, &s);
        CHECK(coop_hist_at(&h, 101, 0, &o, &from) == COOP_AT_INTERP && from == 100 && fabsf(o.px - 102) < 1e-3f && o.frm_no == 11 << 16 && o.ay == 0 && o.hp == 50);
        CHECK(coop_hist_at(&h, 104, 102, &o, &from) == COOP_AT_EXTRAP && fabsf(o.px - 108) < 1e-3f && o.frm_no == 14 << 16 && o.ay == 0x30 && o.hp == 40);
        CHECK(coop_hist_at(&h, 102 + COOP_PO_EXTRA, 102, &o, &from) == COOP_AT_EXTRAP);
        CHECK(coop_hist_at(&h, 103 + COOP_PO_EXTRA, 102, &o, &from) == COOP_AT_NONE);   /* held: nothing to apply */
        CHECK(coop_hist_at(&h, 103 + COOP_PO_EXTRA, 100, &o, &from) == COOP_AT_OLD && from == 102 && o.px == 104);   /* not applied yet: once */
        s.mtn_no = 4; s.frm_no = 0; s.px = 400;                                          /* another motion, and a jump */
        coop_hist_put(&h, 103, &s);
        CHECK(coop_hist_at(&h, 105, 103, &o, &from) == COOP_AT_EXTRAP && o.px == 400 && o.frm_no == 0);
        coop_hist_put(&h, 95, &s);                                                       /* older than the place holds: ignored */
        CHECK(h.seq[95 % COOP_HIST] == 103);
        /* the motion's anchor (protocol 47): one snapshot carried on at its speed; between, the next one's anchor from its
           frame on */
        memset(&h, 0, sizeof(h)); memset(&s, 0, sizeof(s));
        s.mtn_no = 2; s.frm_no = 7 << 16; s.mtn_seq = 198; s.mtn_frm0 = 5 << 16; s.mtn_add = 1 << 16;
        coop_hist_put(&h, 200, &s);
        CHECK(coop_hist_at(&h, 203, 200, &o, &from) == COOP_AT_EXTRAP && o.frm_no == 10 << 16);
        s.mtn_md = 1;                                                                   /* back and forth: no anchor */
        coop_hist_put(&h, 200, &s);
        CHECK(coop_hist_at(&h, 203, 200, &o, &from) == COOP_AT_EXTRAP && o.frm_no == 7 << 16);
        s.mtn_md = 0;
        coop_hist_put(&h, 200, &s);
        s.frm_no = 1 << 15; s.mtn_seq = 202; s.mtn_frm0 = 0; s.mtn_add = 1 << 15;     /* re-anchored at 202 (a hit's slow-down) */
        coop_hist_put(&h, 203, &s);
        CHECK(coop_hist_at(&h, 201, 0, &o, &from) == COOP_AT_INTERP && o.frm_no == 8 << 16);   /* still the first anchor */
        CHECK(coop_hist_at(&h, 202, 0, &o, &from) == COOP_AT_INTERP && o.frm_no == 0);         /* the next one's */
    }
    {   /* the partner's pose at P: exact, between (a lost one), carried on (a late one, at most COOP_POSE_EXTRA), held;
           a grab, a hit, another motion or a jump: the frames as they came */
        static CoopPoseHist h;
        Pose p, o;
        memset(&h, 0, sizeof(h)); memset(&p, 0, sizeof(p));
        p.mset = MSET_OWN; p.mtn_no = 4; p.frm_no = 10 << 16; p.px = 100; p.pz = 50; p.ay = 0xFFF0; p.hp = 100;
        CHECK(coop_pose_at(&h, 100, &o) == COOP_AT_NONE);
        p.seq = 100; coop_pose_put(&h, &p);
        CHECK(coop_pose_at(&h, 99, &o) == COOP_AT_NONE);
        CHECK(coop_pose_at(&h, 100, &o) == COOP_AT_EXACT && o.px == 100);
        CHECK(coop_pose_at(&h, 101, &o) == COOP_AT_OLD && o.px == 100);                   /* one pose: held */
        p.seq = 102; p.px = 104; p.frm_no = 12 << 16; p.ay = 0x10; p.hp = 90; coop_pose_put(&h, &p);   /* 101 lost */
        CHECK(coop_pose_at(&h, 101, &o) == COOP_AT_INTERP && fabsf(o.px - 102) < 1e-3f && o.frm_no == 11 << 16 && o.ay == 0 && o.hp == 100);
        CHECK(coop_pose_at(&h, 104, &o) == COOP_AT_EXTRAP && fabsf(o.px - 108) < 1e-3f && o.frm_no == 14 << 16 && o.ay == 0x30 && o.hp == 90);
        CHECK(coop_pose_at(&h, 102 + COOP_POSE_EXTRA + 1, &o) == COOP_AT_OLD && o.px == 104);   /* then held */
        p.seq = 102; p.px = 999; coop_pose_put(&h, &p);                                 /* another datagram of 102: the first kept */
        CHECK(coop_pose_at(&h, 102, &o) == COOP_AT_EXACT && o.px == 104);
        p.seq = 104; p.px = 108; p.pflg = 4; coop_pose_put(&h, &p);                     /* held by an enemy */
        CHECK(coop_pose_at(&h, 103, &o) == COOP_AT_OLD && o.px == 104);
        p.seq = 106; p.px = 112; p.pflg = 0; p.mset = 3; coop_pose_put(&h, &p);         /* grabbed: the enemy's motion set */
        CHECK(coop_pose_at(&h, 107, &o) == COOP_AT_OLD && o.px == 112 && o.mset == 3);
        p.seq = 108; p.mset = MSET_OWN; p.mtn_no = 5; p.px = 116; coop_pose_put(&h, &p);
        p.seq = 110; p.mtn_no = 6; p.px = 120; coop_pose_put(&h, &p);                    /* another motion */
        CHECK(coop_pose_at(&h, 109, &o) == COOP_AT_OLD && o.px == 116 && o.mtn_no == 5);
        p.seq = 112; p.px = 200; coop_pose_put(&h, &p);                                  /* a jump (a door, a teleport) */
        CHECK(coop_pose_at(&h, 111, &o) == COOP_AT_OLD && o.px == 120);
        p.seq = 96; coop_pose_put(&h, &p);                                               /* older than the place holds: ignored */
        CHECK(h.seq[96 % COOP_POSE_HIST] == 112);
    }
}

/* ---------------------------------------------------------------- "Co-op Server" (coop.h): the choice from a recvx.ini
   (coop_server_choice, else migrated from coop_server), --coop-server's text, and what each choice connects to */
static void srv_case(const char* ini_server, int version_seen, int want, const char* want_server, const char* want_custom)
{
    static CoopState c;
    memset(&c, 0, sizeof(c));
    snprintf(c.server_custom, sizeof(c.server_custom), "old.example");   /* a Custom text from before stays unless replaced */
    snprintf(c.server, sizeof(c.server), "%s", ini_server);
    coop_server_migrate(&c, version_seen);
    CHECK(c.server_choice == want);
    CHECK(!strcmp(c.server, want_server));
    CHECK(!strcmp(c.server_custom, want_custom));
    if (c.server_choice != want || strcmp(c.server, want_server)) printf("  case \"%s\" (version %d): choice %d, server \"%s\"\n", ini_server, version_seen, c.server_choice, c.server);
}
static void test_server(void)
{
    CoopState c;
    /* a file without coop_server_choice */
    srv_case("eu.cvxenhanced.de", 1, COOP_SRV_US, COOP_US_SERVER, "old.example");      /* the old default: the new default */
    srv_case("EU.CVXEnhanced.de:7141", 1, COOP_SRV_US, COOP_US_SERVER, "old.example");  /* any case, the default port */
    srv_case("eu.cvxenhanced.de:7000", 1, COOP_SRV_CUSTOM, "eu.cvxenhanced.de:7000", "eu.cvxenhanced.de:7000");   /* another port: typed */
    srv_case("us.cvxenhanced.de", 1, COOP_SRV_US, COOP_US_SERVER, "old.example");
    srv_case("Us.cvxenhanced.de:7141", 1, COOP_SRV_US, COOP_US_SERVER, "old.example");
    srv_case("", 1, COOP_SRV_NONE, "", "old.example");                                   /* cleared on purpose: none */
    srv_case("", 0, COOP_SRV_US, COOP_US_SERVER, "old.example");                         /* before coop_server_version: the default */
    srv_case("127.0.0.1:7141", 1, COOP_SRV_CUSTOM, "127.0.0.1:7141", "127.0.0.1:7141");
    srv_case("my.server.example", 0, COOP_SRV_CUSTOM, "my.server.example", "my.server.example");
    srv_case("eu.cvxenhanced.de.evil", 1, COOP_SRV_CUSTOM, "eu.cvxenhanced.de.evil", "eu.cvxenhanced.de.evil");   /* not a prefix match */
    srv_case("eu.cvxenhanced.d", 1, COOP_SRV_CUSTOM, "eu.cvxenhanced.d", "eu.cvxenhanced.d");
    /* the ini words */
    for (int i = 0; i < COOP_SRV_N; i++) CHECK(coop_server_key_of(coop_server_key(i)) == i);
    CHECK(coop_server_key_of("EU") == -1 && coop_server_key_of("") == -1 && coop_server_key_of("eux") == -1 && coop_server_key_of("e") == -1);
    CHECK(!strcmp(coop_server_key(COOP_SRV_CUSTOM), "custom") && !strcmp(coop_server_key(COOP_SRV_NONE), "none"));
    /* each choice applied; --coop-server's text (coop_server_set: an explicit eu stays EU) */
    memset(&c, 0, sizeof(c));
    snprintf(c.server_custom, sizeof(c.server_custom), "10.0.0.9:7200");
    c.server_choice = COOP_SRV_EU; coop_server_apply(&c); CHECK(!strcmp(c.server, COOP_EU_SERVER));
    c.server_choice = COOP_SRV_US; coop_server_apply(&c); CHECK(!strcmp(c.server, COOP_US_SERVER));
    c.server_choice = COOP_SRV_CUSTOM; coop_server_apply(&c); CHECK(!strcmp(c.server, "10.0.0.9:7200"));
    c.server_choice = COOP_SRV_NONE; coop_server_apply(&c); CHECK(!c.server[0]);
    c.server_choice = COOP_SRV_CUSTOM; c.server_custom[0] = 0; coop_server_apply(&c); CHECK(!c.server[0]);   /* Custom left empty: none */
    coop_server_set(&c, "eu.cvxenhanced.de"); CHECK(c.server_choice == COOP_SRV_EU && !strcmp(c.server, COOP_EU_SERVER));
    coop_server_set(&c, "127.0.0.1:9000"); CHECK(c.server_choice == COOP_SRV_CUSTOM && !strcmp(c.server, "127.0.0.1:9000") && !strcmp(c.server_custom, "127.0.0.1:9000"));
    coop_server_set(&c, ""); CHECK(c.server_choice == COOP_SRV_NONE && !c.server[0] && !strcmp(c.server_custom, "127.0.0.1:9000"));
    CHECK(!strcmp(COOP_DEFAULT_SERVER, COOP_US_SERVER));
}

/* the partner's index fields our game takes from its state (docs/COOP.md "Security"): EV_GRAB's image of our player
   (bhCtrPly_mode0[9] by mode0, bhEne01_PlyDmgMode[2] by mode2) and EV_ESTATE's enemy work (coop_ene_idx_fit). A new field
   our game indexes with gets a row here */
static void test_index_fields(void)
{
    static const struct { int off, lo, hi; } F[] = {   /* CoopEneIdx field, its range with a model of 40 nodes */
        { offsetof(CoopEneIdx, flr_no), -2, 30 }, { offsetof(CoopEneIdx, flr_nob), -2, 30 }, { offsetof(CoopEneIdx, wpnr_no), 0, 23 },
        { offsetof(CoopEneIdx, wpnl_no), 0, 23 }, { offsetof(CoopEneIdx, djnt_no), -1, 40 }, { offsetof(CoopEneIdx, lok_jno), 0, 40 },
        { offsetof(CoopEneIdx, comb_wep), 0, 23 },
    };
    const CoopEneIdx own = { 3, 3, 5, 0, 12, 10, 4, { 1, 5, 12, 30, 9, 27, 32, -1 } };
    int k, v, m0, m2;
    for (m0 = 0; m0 < 256; m0++)
        for (m2 = 0; m2 < 256; m2++) CHECK(coop_grab_ply_ok(m0, m2) == (m0 == 4 && m2 < 2));
    for (k = 0; k < (int)(sizeof(F) / sizeof(F[0])); k++)
        for (v = -300; v < 300; v++) {
            CoopEneIdx x = own, bad = own;
            *(int*)((char*)&x + F[k].off) = v;
            coop_ene_idx_fit(&x, &own, 40);
            CHECK(*(int*)((char*)&x + F[k].off) == (v >= F[k].lo && v < F[k].hi ? v : *(const int*)((const char*)&own + F[k].off)));
            *(int*)((char*)&bad + F[k].off) = 1000;   /* ours out of range too (another model): 0 */
            x = bad; *(int*)((char*)&x + F[k].off) = v;
            coop_ene_idx_fit(&x, &bad, 40);
            CHECK(*(int*)((char*)&x + F[k].off) == (v >= F[k].lo && v < F[k].hi ? v : 0));
        }
    for (v = -128; v < 128; v++) {   /* clp_jno: -1 ends the list */
        CoopEneIdx x = own;
        x.clp_jno[3] = (signed char)v;
        coop_ene_idx_fit(&x, &own, 40);
        CHECK(x.clp_jno[3] == (v >= -1 && v < 40 ? v : 30));
    }
    { CoopEneIdx x = own; x.djnt_no = 63; coop_ene_idx_fit(&x, &own, 100); CHECK(x.djnt_no == 63); x.djnt_no = 64; coop_ene_idx_fit(&x, &own, 100); CHECK(x.djnt_no == 12); }
}

int main(int argc, char** argv)
{
    if (argc > 1 && !strcmp(argv[1], "playout")) { test_playout(); printf("%d checks, %d failed\n", checks, fails); return fails != 0; }
    test_target();
    test_ene_modes();
    test_index_fields();
    test_save();
    test_server();
    int iters = argc > 1 ? atoi(argv[1]) : 200000;
    test_events();
    test_snaps();
    test_dgrams();
    test_xfer();
    test_zpack();
    test_ring();
    test_code();
    test_direct();
    test_atr();
    test_trig();
    test_wake();
    fuzz(iters);
    test_snapcodec();
    fuzz_snap(iters);
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
