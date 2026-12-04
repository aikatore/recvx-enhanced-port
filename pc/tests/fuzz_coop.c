/* Mutation fuzzer for coop_proto.c's receive side (ctest coop_fuzz, under ASan + UBSan; argument: iterations, then an
   optional seed). Seeds are valid datagrams (a pose with events, a coded snapshot block, a PoseExt), mutated by bits, bytes,
   inserts, deletes and their counts; each goes through coop_check_all both ways, then what the game does with what passes
   (coop_snaprx_take, coop_xfer_chunk), and coop_zunpack, coop_direct_in (host and joiner), coop_trig_ops_ok,
   coop_wake_scan and coop_atr_set over the raw bytes; random Events through coop_check_event. It finds memory errors only:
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
    }
    if (n >= 2) {   /* room-script tables over random bytes */
        uint16_t ops[COOP_TRIG_OPS]; int nops = d[0] % COOP_TRIG_OPS;
        for (k = 0; k < nops; k++) ops[k] = (uint16_t)(rnd() % (n + 4));
        coop_trig_ops_ok(d, n, d[1] % n, n - (rnd() % 3), ops, nops);
        uint32_t evs[4], eve[4]; for (k = 0; k < 4; k++) { evs[k] = rnd() % n; eve[k] = evs[k] + rnd() % (n - evs[k] + 1); }
        CoopWake w[16];
        int s1 = rnd() % n;
        coop_wake_scan(d, n, s1, s1 + rnd() % (n - s1 + 1), evs, eve, 4, w, 16);
        AtrSet as; coop_atr_set(d, &as);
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
