/* Mutation fuzzer for coop_proto.c's receive side (ctest coop_fuzz, under ASan + UBSan; argument: iterations, then an
   optional seed). Seeds are valid datagrams (a pose with events, a coded snapshot block, a PoseExt), mutated by bits, bytes,
   inserts, deletes and their counts; each goes through coop_check_all both ways, then what the game does with what passes
   (coop_snaprx_take, coop_xfer_chunk), and coop_zunpack, coop_direct_in (host and joiner, answers in the host's name),
   coop_trig_ops_ok, coop_trig_step, coop_wake_scan, coop_atr_set and coop_save_check over the raw bytes; random Events through coop_check_event. It finds memory errors only:
   the bounds of the fields the game indexes with are test_coop's (test_events, test_index_fields). */
#include "../src/net/coop_proto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stddef.h>

static uint64_t rs = 88172645463325252ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }

static CoopSnapRx srx;
static CoopSnapTx stx;
static EneSnap out[256];
static uint8_t seeds[8][COOP_DGRAM_MAX];
static int seedn[8], nseed;

static void mk_seed(void)
{
    uint8_t* b = seeds[nseed];
    Pose p; memset(&p, 0, sizeof p);
    p.magic = COOP_MAGIC; p.version = COOP_VERSION; p.type = PKT_POSE; p.seq = 5 + nseed; p.mset = MSET_OWN;
    int at = sizeof(Pose), k;
    p.nev = nseed % 3;
    for (k = 0; k < p.nev; k++) {
        Event e; memset(&e, 0, sizeof e);
        e.id = k + 1; e.type = (uint8_t)(1 + rnd() % (EV_TYPES - 1));
        memcpy(b + at, &e, sizeof e); at += sizeof e;
    }
    int nrec = nseed % 4;
    if (nrec) {
        uint8_t* h = b + at; int len = 0;
        for (k = 0; k < nrec; k++) {
            EneSnap s; memset(&s, 0, sizeof s);
            s.idx = (uint8_t)(k * 7); s.mnw = MNW_KEEP; s.px = 1.5f * k; s.mtn_no = k; s.mdl = -1; s.id = 1;
            int full; len += coop_snaptx_put(&stx, p.seq, &s, h + 3 + len, 900, &full);
        }
        h[0] = (uint8_t)len; h[1] = (uint8_t)(len >> 8); h[2] = 0x80;
        at += 3 + len;
    }
    p.nene = (uint8_t)nrec;
    if (nseed & 1) { PoseExt x; memset(&x, 0, sizeof x); p.flags |= PF_EXT; memcpy(b + at, &x, sizeof x); at += sizeof x; }
    memcpy(b, &p, sizeof p);
    seedn[nseed++] = at;
}

static int any_room(int stg, int rom_no, int rcase) { return stg >= 0 && stg <= 9 && rom_no >= 0 && rcase >= 0; }

static void one(uint8_t* d, int n)
{
    int nev, nene, ext, k, r;
    for (int fh = 0; fh < 2; fh++) {
        r = coop_check_all(d, n, fh, &nev, &nene, &ext);
        if (!r) {
            Pose p; memcpy(&p, d, sizeof p);
            if (p.type != PKT_POSE) continue;
            const uint8_t* sb = d + sizeof(Pose) + nev * sizeof(Event);
            int len = n - (int)(sb - d) - ext * (int)sizeof(PoseExt);
            if (len < 0 || sb + len > d + n) abort();
            if (nene) {
                int got = coop_snaprx_take(&srx, p.seq, sb, len, nene, out);
                if (got > nene) abort();
                for (k = 0; k < got; k++) if (out[k].idx >= COOP_ENE_SLOTS || coop_check_snap(&out[k])) abort();
            }
            for (k = 0; k < nev; k++) {
                Event e; memcpy(&e, d + sizeof(Pose) + k * sizeof(Event), sizeof e);
                if (e.type == EV_ESTATE || e.type == EV_BLOB || e.type == EV_OWN) {
                    static uint8_t xb[8192]; static CoopXfer x; static int xi;
                    if (!xi) { coop_xfer_init(&x, xb, sizeof xb); xi = 1; }
                    coop_xfer_chunk(&x, e.u.blob.tid, e.u.blob.total, e.u.blob.off, e.u.blob.len, e.u.blob.data);
                }
            }
        }
    }
    {   /* zunpack on raw bytes */
        static uint8_t o[COOP_ZPACK_MAX];
        int m = coop_zunpack(d, n, o, (int)(rnd() % sizeof o));
        if (m > (int)sizeof o) abort();
    }
    {   /* direct handshake as host and joiner */
        static CoopDirect hd, jd; static int di;
        uint8_t buf[RDV_DGRAM_MAX + 128]; CoopHello rep; int rn;
        if (!di) { coop_direct_init(&hd, 1, "ABCDEFGH"); coop_direct_init(&jd, 0, "ABCDEFGH"); CoopHello h; coop_direct_hello(&jd, 1, 2, &h); di = 1; }
        if (n <= (int)sizeof buf) {
            memcpy(buf, d, n); coop_direct_in(&hd, rnd() & 3, 2, rnd(), buf, n, sizeof buf, &rep, &rn);
            memcpy(buf, d, n); coop_direct_in(&jd, 1, 2, rnd(), buf, n, sizeof buf, &rep, &rn);
        }
        if (rnd() % 256 == 0) {   /* answers in the host's name (any key), and what the joiner seals with their keys in turn */
            CoopHello a; memset(&a, 0, sizeof a);
            a.magic = COOP_MAGIC; a.version = COOP_VERSION; a.type = PKT_HELLO_ACK;
            for (k = 0; k < 32; k++) a.key[k] = (uint8_t)rnd();
            memcpy(buf, &a, sizeof a); coop_direct_in(&jd, 1, 2, rnd(), buf, sizeof a, sizeof buf, &rep, &rn);
            if (coop_direct_ready(&jd, 1, 2) && coop_direct_seal(&jd, 1, 2, d, n > 64 ? 64 : n, buf, sizeof buf) > 64 + COOP_DIRECT_OVER) abort();
            if (!coop_direct_hello(&jd, 1, 2, &a) || coop_direct_proven(&jd, 1, 2)) abort();   /* (no datagram of a host's ever opened) */
        }
    }
    if (n >= 2) {   /* room-script tables over random bytes */
        uint16_t ops[COOP_TRIG_OPS]; int nops = d[0] % COOP_TRIG_OPS;
        for (k = 0; k < nops; k++) ops[k] = (uint16_t)(rnd() % (n + 4));
        coop_trig_ops_ok(d, n, d[1] % n, n - (rnd() % 3), ops, nops);
        {   /* a block's actions one by one: a controller op never without a LoadWork that ran before it */
            int work = 0, sel = 0;
            for (k = 0; k + 1 < n; k++) {
                int run = coop_trig_step(d + k, &work);
                if (run && d[k] == 101) sel = 1;
                if (!run && d[k] == 101) sel = 0;
                if (run && d[k] >= 100 && d[k] <= 105 && !sel) abort();
            }
        }
        uint32_t evs[4], eve[4]; for (k = 0; k < 4; k++) { evs[k] = rnd() % n; eve[k] = evs[k] + rnd() % (n - evs[k] + 1); }
        CoopWake w[16];
        int s1 = rnd() % n;
        coop_wake_scan(d, n, s1, s1 + rnd() % (n - s1 + 1), evs, eve, 4, w, 16);
        AtrSet as; coop_atr_set(d, &as);
    }
    {   /* a save region of these bytes: what passes has every index the game takes from it in range */
        uint8_t sv[COOP_SV_SIZE] = { 10 };   /* (a new game's, mostly zero: fine) */
        for (k = rnd() % 7; k > 0 && n; k--) {
            static const uint16_t at[] = { COOP_SV_PLY_ID, COOP_SV_STG, COOP_SV_POS, COOP_SV_FLR, COOP_SV_MODE, COOP_SV_WNO, COOP_SV_PLY_POS + 3, COOP_SV_ITM };
            int o = rnd() & 1 ? at[rnd() % 8] + rnd() % 4 : COOP_SV_ITM + rnd() % (384 * 4);
            sv[o] = d[rnd() % n];
        }
        if (!coop_save_check(sv, any_room)) {
            uint32_t w; float p[3];
            if (sv[COOP_SV_PLY_ID] > 3 || (int8_t)sv[COOP_SV_FLR] < -2 || (int8_t)sv[COOP_SV_FLR] > 29) abort();
            memcpy(p, sv + COOP_SV_PLY_POS, 12);
            if (!(fabsf(p[0]) < 1e6f && fabsf(p[1]) < 1e6f && fabsf(p[2]) < 1e6f)) abort();
            for (k = 0; k < 4; k++) { memcpy(&w, sv + COOP_SV_ITM + k * 64, 4); if (w > 11 || sv[COOP_SV_WNO + k] > 22) abort(); }
            for (k = 0; k < 256; k++) { memcpy(&w, sv + COOP_SV_ITM + k * 4, 4); if ((w >> 16 & 0xFF) >= 156) abort(); }
            for (k = 0; k < COOP_GRANT_N; k++) {
                memcpy(&w, sv + COOP_SV_ITM + (COOP_GRANT0 + k * 5) * 4, 4);
                if ((w >> 16 & 0xFF) >= 156 || coop_grant_flr((int)(w >> 24)) < -2 || coop_grant_flr((int)(w >> 24)) > 29) abort();
            }
        }
        if (coop_entry_fit((int)rnd() % 512 - 128, d[0] & 63, (int)(rnd() % 300) - 20) < 0) abort();
    }
}

int main(int argc, char** argv)
{
    long iters = argc > 1 ? atol(argv[1]) : 1000000;
    if (argc > 2) rs ^= strtoull(argv[2], 0, 0);
    {   /* (UBSan) an empty STATUS (recvx-client status): rdv_build's copy of no payload, which is NULL */
        RdvMsg m; uint8_t b[RDV_DGRAM_MAX];
        memset(&m, 0, sizeof m); m.type = RDV_STATUS;
        if (rdv_build(b, sizeof b, &m) <= 0) abort();
    }
    coop_snaprx_reset(&srx); coop_snaptx_reset(&stx);
    while (nseed < 8) mk_seed();
    static uint8_t d[COOP_DGRAM_MAX + 64];
    long pass = 0, snaps = 0;
    for (long it = 0; it < iters; it++) {
        int s = rnd() % nseed, n = seedn[s];
        memcpy(d, seeds[s], n);
        int muts = 1 + rnd() % 8;
        for (int m = 0; m < muts; m++) {
            int op = rnd() % 6, at = n ? rnd() % n : 0;
            if (op == 0 && n) d[at] ^= (uint8_t)(1 << (rnd() & 7));
            else if (op == 1 && n) d[at] = (uint8_t)rnd();
            else if (op == 2 && n < (int)sizeof d) { memmove(d + at + 1, d + at, n - at); d[at] = (uint8_t)rnd(); n++; }
            else if (op == 3 && n > 1) { memmove(d + at, d + at + 1, n - at - 1); n--; }
            else if (op == 4 && n >= 8) { /* keep header valid, randomise counts */ d[offsetof(Pose, nev)] = rnd() % 4; d[offsetof(Pose, nene)] = rnd() % 5; }
            else if (op == 5 && n > 4) { uint32_t v = rnd(); memcpy(d + (at & ~3) % (n - 3), &v, 4); }
        }
        int nev, nene, ext;
        if (!coop_check_all(d, n, it & 1, &nev, &nene, &ext)) { pass++; snaps += nene; }
        one(d, n);
        if (rnd() % 64 == 0) {   /* random events through the checks, then fields used as indices */
            Event e; for (unsigned k = 0; k < sizeof e; k++) ((uint8_t*)&e)[k] = (uint8_t)rnd();
            e.type = (uint8_t)(rnd() % (EV_TYPES + 1));
            coop_check_event(&e, rnd() & 1);
        }
    }
    printf("iters %ld, passed checks %ld, snapshot records %ld\n", iters, pass, snaps);
    return 0;
}
