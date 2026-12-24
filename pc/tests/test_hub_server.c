/* The hub server core (pc/hub/hub_server.c) on a fake network and clock, the second half of
   ctest hub: the handshake (bad cookie, signature, version, name, replay, a repeated AUTH), the
   amplification invariant over every clear reply, halls (automatic placement and hall_fill, all
   full, switches ok / full / rate / cooldown, an older game's NEW HALL, reloads raising and lowering halls and
   players_per_hall, per-hall metrics; the hub's own hall policy: halls_min open from the start, one more at
   halls_open_at, extras closing when empty but never below halls_min), the roster, interest management, pose bounds and speed,
   the list and its filters, proposals (accept and handoff, decline and its cooldown, every
   time-out, cancel, gone, busy, incompatible, restricted, not yours, a re-handoff), moderation
   and the ban file, budgets, path validation (a forged source does not move a session; acknowledgements beyond what was
   sent ignored; NAT rebinding), the pre-session buckets, a HANDOFF burst, the config parser against the example,
   log privacy, and that no limit can be used against other players (an ENTER or menu-flag flood and the roster, parked
   sessions and the places, one address's identities and the invites). */
#include "../hub/hub_server.h"
#include "../src/net/hub_hall.h"
#include "monocypher.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint64_t now = 10000000;

/* ---------------------------------------------------------------- the fake network */
typedef struct { RdvAddr to; uint8_t* b; int n; } Sent;
static Sent sent[65536];
static int nsent, last_in, amp_bad;
static RdvAddr watch;            /* what the hub sent this address: bytes, datagrams by type (the type byte is in the clear) */
static long watch_bytes, watch_type[64];
static void cap(const RdvAddr* to, const uint8_t* b, int n)
{
    int t = n >= 8 ? b[6] : 0;
    if ((t == HUB_CHALLENGE || t == HUB_ERROR) && n > last_in) amp_bad++;   /* a clear reply larger than its request */
    if (!memcmp(to, &watch, sizeof(watch))) { watch_bytes += n; watch_type[t & 63]++; }
    if (nsent == 65536) return;
    sent[nsent].to = *to;
    sent[nsent].b = malloc(n);
    memcpy(sent[nsent].b, b, n);
    sent[nsent].n = n;
    nsent++;
}
static void input(const RdvAddr* from, const uint8_t* b, int n) { last_in = n; hub_input(from, b, n, now); }
static RdvAddr A(int last, int port) { RdvAddr a; memset(&a, 0, sizeof(a)); a.fam = 4; a.ip[0] = 198; a.ip[1] = 51; a.ip[2] = 100; a.ip[3] = last; a.port = port; return a; }

/* a fake game */
typedef struct C {
    RdvAddr a;
    uint8_t isk[64], ipk[32], esk[32], epk[32], hsk[32], hpk[32], spk[32];
    HubKeys k;
    HubCard card;
    uint32_t sid, rseq, rx_ack, nonce;
    uint64_t ctr, rtop, rwin, rx_bits;
    char name[16];
    uint16_t coop;
    int live, nin;
    HubMsg* in;                 /* what arrived since clear() (reliable ones once) */
    int welcome_n, err, auth_n;
    uint8_t auth[HUB_AUTH_LEN];   /* the last AUTH (a resend: its WELCOME was lost) */
} C;
static C* clients[256];
static int nclients;

static void clear(C* c) { free(c->in); c->in = NULL; c->nin = 0; }
static void pump(C* c)   /* the datagrams for c: opened, deduplicated, acknowledged on the next send */
{
    int i, k = 0;
    for (i = 0; i < nsent; i++) {
        HubMsg m;
        int t;
        if (memcmp(&sent[i].to, &c->a, sizeof(c->a))) { sent[k++] = sent[i]; continue; }
        t = hub_parse(sent[i].b, sent[i].n, &m, NULL);
        if (t == HUB_ERROR) { c->err = m.code; c->in = realloc(c->in, (c->nin + 1) * sizeof(HubMsg)); c->in[c->nin++] = m; }
        else if (t > 0 && m.sealed_only) {
            HubSeal s = { c->k.sc, 0, 0, 1 };
            if (hub_parse(sent[i].b, sent[i].n, &m, &s) == t && !rdv_replayed(c->rtop, c->rwin, m.ctr + 1)) {
                int fresh = 1;
                rdv_replay_mark(&c->rtop, &c->rwin, m.ctr + 1);
                if (t == HUB_WELCOME) c->welcome_n++;
                if (m.rseq) {
                    uint32_t d = m.rseq - c->rx_ack - 1;
                    if (m.rseq <= c->rx_ack || (d < 64 && (c->rx_bits >> d & 1))) fresh = 0;
                    else if (d < 33) { c->rx_bits |= 1ull << d; while (c->rx_bits & 1) { c->rx_bits >>= 1; c->rx_ack++; } }
                }
                if (fresh) { c->in = realloc(c->in, (c->nin + 1) * sizeof(HubMsg)); c->in[c->nin++] = m; }
            }
        } else if (t > 0) { c->in = realloc(c->in, (c->nin + 1) * sizeof(HubMsg)); c->in[c->nin++] = m; }
        free(sent[i].b);
    }
    nsent = k;
}
static HubMsg* first(C* c, int type) { int i; pump(c); for (i = 0; i < c->nin; i++) if (c->in[i].type == type) return &c->in[i]; return NULL; }
static HubMsg* last(C* c, int type) { int i; pump(c); for (i = c->nin - 1; i >= 0; i--) if (c->in[i].type == type) return &c->in[i]; return NULL; }
static int count(C* c, int type) { int i, n = 0; pump(c); for (i = 0; i < c->nin; i++) n += c->in[i].type == type; return n; }

static int csend(C* c, HubMsg* m)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal s = { c->k.cs, c->sid, ++c->ctr, 0 };
    int n;
    pump(c);
    if (hub_reliable(m->type) && !m->rseq) m->rseq = ++c->rseq;
    m->ack = c->rx_ack;
    m->ack_bits = (uint32_t)(c->rx_bits >> 1);
    n = hub_build(b, sizeof(b), m, &s);
    CHECK(n > 0);
    input(&c->a, b, n);
    return n;
}
/* sealed from c's address as it is, reading nothing and acknowledging `ack` (a client that does not acknowledge, or
   lies about it): the bytes sent */
static int rsend(C* c, HubMsg* m, uint32_t ack)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal s = { c->k.cs, c->sid, ++c->ctr, 0 };
    int n;
    if (hub_reliable(m->type) && !m->rseq) m->rseq = ++c->rseq;
    m->ack = ack;
    m->ack_bits = 0;
    n = hub_build(b, sizeof(b), m, &s);
    CHECK(n > 0);
    input(&c->a, b, n);
    return n;
}
static void simple(C* c, int type) { HubMsg m; memset(&m, 0, sizeof(m)); m.type = type; csend(c, &m); }

/* advance the clock; every live client acknowledges once a second (a KEEPALIVE) */
static void step(uint64_t ms)
{
    uint64_t end = now + ms, sec = now;
    while (now < end) {
        int i;
        now += 5;
        hub_tick(now);
        if (now - sec >= 1000) {
            sec = now;
            for (i = 0; i < nclients; i++)
                if (clients[i]->live) { HubMsg m; memset(&m, 0, sizeof(m)); m.type = HUB_KEEPALIVE; m.time = (uint32_t)now; csend(clients[i], &m); }
        }
    }
}

static void mkclient(C* c, int ip, int port, const char* name)
{
    uint8_t seed[32];
    memset(c, 0, sizeof(*c));
    c->a = A(ip, port);
    rdv_random(seed, 32);
    rdv_random(c->esk, 32);
    rdv_random(c->hsk, 32);
    hub_identity(seed, c->isk, c->ipk);
    crypto_x25519_public_key(c->epk, c->esk);
    crypto_x25519_public_key(c->hpk, c->hsk);
    hub_card_make(&c->card, c->isk, c->ipk, c->hpk);
    snprintf(c->name, sizeof(c->name), "%s", name);
    c->coop = 63;
    c->nonce = 0x1234 + ip;
    if (nclients < 256) clients[nclients++] = c;
}

/* HELLO .. WELCOME; the reply type (WELCOME or ERROR) */
static int hs_mutate;   /* 1 bad hello signature, 2 another cookie, 3 a client version of the hub protocol */
static int connect_c(C* c)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubMsg m, *r;
    HubSeal s = { 0 };
    int n;
    pump(c);   /* what the old session still had on the wire: under the old keys */
    clear(c);
    rdv_random(c->esk, 32);   /* a fresh ephemeral key per hub session, as the game */
    crypto_x25519_public_key(c->epk, c->esk);
    c->rtop = c->rwin = c->rx_bits = 0;
    c->rx_ack = c->rseq = 0;
    c->ctr = 0;
    memset(&m, 0, sizeof(m));
    m.type = HUB_HELLO;
    m.nonce = c->nonce;
    n = hub_build(b, sizeof(b), &m, NULL);
    if (hs_mutate == 3) b[4] = 2;
    input(&c->a, b, n);
    if (!(r = first(c, HUB_CHALLENGE))) return (r = first(c, HUB_ERROR)) ? HUB_ERROR : 0;
    CHECK(r->nonce == c->nonce);
    memcpy(c->spk, r->spk, 32);
    CHECK(hub_client_keys(&c->k, c->esk, c->epk, r->spk, r->epk, r->cookie));
    memset(&m, 0, sizeof(m));
    m.type = HUB_AUTH; m.nonce = c->nonce;
    memcpy(m.cookie, r->cookie, 16);
    memcpy(m.epk, c->epk, 32);
    memcpy(m.auth.ipk, c->ipk, 32); memcpy(m.auth.hpk, c->hpk, 32);
    snprintf(m.auth.name, sizeof(m.auth.name), "%s", c->name);
    snprintf(m.auth.build, sizeof(m.auth.build), "0.9.3");
    m.auth.coop_ver = c->coop; m.auth.rdv_ver = RDV_VERSION;
    hub_auth_sign(&m, c->isk, r->epk, r->spk);
    if (hs_mutate == 1) m.auth.hello_sig[5] ^= 1;
    if (hs_mutate == 2) m.cookie[0] ^= 1;
    s.key = c->k.cs;
    n = hub_build(b, sizeof(b), &m, &s);
    memcpy(c->auth, b, n);
    c->auth_n = n;
    clear(c);
    input(&c->a, b, n);
    if ((r = first(c, HUB_WELCOME))) {
        uint8_t id[16];
        hub_id_of(c->ipk, id);
        CHECK(!memcmp(r->id, id, 16));
        c->sid = r->sid;
        c->live = 1;
        return HUB_WELCOME;
    }
    return first(c, HUB_ERROR) ? HUB_ERROR : 0;
}

static void enter(C* c, int hall)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_ENTER;
    m.hall = (uint16_t)hall;
    csend(c, &m);
}
static void pose(C* c, int x, int y, int z)   /* in units */
{
    static uint16_t seq;
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_POSE;
    m.time = (uint32_t)now;
    m.pose.x = (int16_t)(x * 16); m.pose.y = (int16_t)(y * 16); m.pose.z = (int16_t)(z * 16);
    m.pose.seq = ++seq;
    csend(c, &m);
}
static int in_hall(C* c) { HubMsg* i = last(c, HUB_INSTANCE); return i ? i->hall : 0; }

/* NAT rebinding as the game does it: c's datagrams come from a new port; the hub probes it (a KEEPALIVE with a token,
   and a copy of an acknowledged sequence, which the game answers with its next KEEPALIVE), and c echoes the token.
   Before that the new address gets no more bytes than it sent */
static void rebind(C* c, int port)
{
    HubMsg m, *k = NULL;
    long in = 0;
    int i;
    c->a.port = (uint16_t)port;
    watch = c->a;
    watch_bytes = 0;
    clear(c);
    for (i = 0; i < 20 && !k; i++) {
        now += 50;
        hub_tick(now);
        memset(&m, 0, sizeof(m));
        m.type = HUB_KEEPALIVE;
        in += csend(c, &m);
        k = last(c, HUB_KEEPALIVE);
    }
    CHECK(k != NULL && watch_bytes > 0 && watch_bytes <= in);
    if (!k) return;
    memset(&m, 0, sizeof(m));
    m.type = HUB_KEEPALIVE;
    m.echo = k->time;
    csend(c, &m);
    memset(&watch, 0, sizeof(watch));
}

static HubConfig base(void)
{
    HubConfig c;
    hub_defaults(&c);
    c.max_players = 64;
    c.sessions_per_ip = 64;
    c.hello_per_sec = 1000;
    c.msgs_per_sec = 1000;
    c.in_kbps = 1000;
    c.out_kbps = 1000;
    return c;
}
static uint8_t keys[2][32] = { { 1, 2, 3 }, { 9, 9, 9 } };
static void start(const HubConfig* c)
{
    int i;
    for (i = 0; i < nclients; i++) clients[i]->live = 0;   /* (every client is static: still there) */
    nclients = 0;
    for (i = 0; i < nsent; i++) free(sent[i].b);
    nsent = 0;
    now += 3600000;
    hub_proc.started_at = 1.8e9;
    hub_proc.start_ms = now;
    CHECK(hub_init(c, (const uint8_t(*)[32])keys, 1, cap, now));
}

/* ---------------------------------------------------------------- tests */
static void test_handshake(void)
{
    HubConfig cf = base();
    static C a, b, d;
    uint8_t buf[HUB_DGRAM_MAX];
    HubMsg m;
    int n;
    start(&cf);
    mkclient(&a, 1, 5000, "Ann");
    CHECK(connect_c(&a) == HUB_WELCOME);
    {   /* the static key in CHALLENGE is the hub's */
        uint8_t pk[32];
        hub_static_pk(0, pk);
        CHECK(!memcmp(pk, a.spk, 32));
    }
    /* a repeated AUTH (lost WELCOME): the same WELCOME again, no second session */
    {
        mkclient(&b, 2, 5000, "Bob");
        CHECK(connect_c(&b) == HUB_WELCOME);
        CHECK(hub_stats()->sessions == 2 && b.welcome_n == 1);
        pump(&b);
        input(&b.a, b.auth, b.auth_n);   /* (the client drops the copy: counter 0 seen) */
        CHECK(hub_stats()->sessions == 2 && nsent == 1 && sent[0].b[6] == HUB_WELCOME);
        pump(&b);
        b.auth[100] ^= 1;   /* the same ephemeral key, a broken seal: no WELCOME, the session stays */
        input(&b.a, b.auth, b.auth_n);
        CHECK(hub_stats()->sessions == 2 && nsent == 0);
    }
    /* bad hello signature, another cookie, another protocol version, a bad name */
    mkclient(&d, 3, 5000, "Dan");
    hs_mutate = 1;
    CHECK(connect_c(&d) == HUB_ERROR && d.err == HUB_E_AUTH);
    now += 1000;
    hs_mutate = 2;
    CHECK(connect_c(&d) == HUB_ERROR && d.err == HUB_E_COOKIE);
    now += 1000;
    hs_mutate = 3;
    CHECK(connect_c(&d) == HUB_ERROR && d.err == HUB_E_VERSION);
    hs_mutate = 0;
    now += 1000;
    snprintf(d.name, sizeof(d.name), " bad");
    CHECK(connect_c(&d) == HUB_ERROR && d.err == HUB_E_NAME);
    now += 1000;
    snprintf(d.name, sizeof(d.name), "Dan");
    CHECK(connect_c(&d) == HUB_WELCOME && hub_stats()->sessions == 3);
    /* an ERROR at most once a second per address */
    {
        int before = count(&d, HUB_ERROR);
        hs_mutate = 1;
        connect_c(&d);
        connect_c(&d);
        hs_mutate = 0;
        CHECK(count(&d, HUB_ERROR) - before <= 1);
        now += 1000;
        CHECK(connect_c(&d) == HUB_WELCOME);   /* (the same ID again: the old session replaced) */
        CHECK(hub_stats()->sessions == 3);
    }
    /* a stale cookie: two minutes later the CHALLENGE's cookie is refused */
    {
        HubMsg *r;
        HubSeal s = { 0 };
        static C e;
        mkclient(&e, 4, 5000, "Eve");
        memset(&m, 0, sizeof(m));
        m.type = HUB_HELLO; m.nonce = 5;
        input(&e.a, buf, hub_build(buf, sizeof(buf), &m, NULL));
        r = first(&e, HUB_CHALLENGE);
        CHECK(r != NULL);
        if (r) {
            HubMsg q;
            hub_client_keys(&e.k, e.esk, e.epk, r->spk, r->epk, r->cookie);
            memset(&q, 0, sizeof(q));
            q.type = HUB_AUTH; memcpy(q.cookie, r->cookie, 16); memcpy(q.epk, e.epk, 32);
            memcpy(q.auth.ipk, e.ipk, 32); strcpy(q.auth.name, "Eve"); strcpy(q.auth.build, "0.9.3");
            hub_auth_sign(&q, e.isk, r->epk, r->spk);
            s.key = e.k.cs;
            n = hub_build(buf, sizeof(buf), &q, &s);
            now += 125000;
            clear(&e);
            input(&e.a, buf, n);
            CHECK(first(&e, HUB_ERROR) && e.err == HUB_E_COOKIE);
        }
    }
    /* a replayed sealed datagram: dropped as a replay */
    {
        HubSeal s = { a.k.cs, a.sid, ++a.ctr, 0 };
        unsigned long long r0 = hub_stats()->drop_replay;
        memset(&m, 0, sizeof(m));
        m.type = HUB_KEEPALIVE;
        n = hub_build(buf, sizeof(buf), &m, &s);
        input(&a.a, buf, n);
        input(&a.a, buf, n);
        CHECK(hub_stats()->drop_replay == r0 + 1);
        /* a forged one (another key) */
        s.key = a.k.sc; s.ctr = ++a.ctr;
        n = hub_build(buf, sizeof(buf), &m, &s);
        r0 = hub_stats()->drop_auth;
        input(&a.a, buf, n);
        CHECK(hub_stats()->drop_auth == r0 + 1);
    }
    /* an unknown session: ERROR SESSION (a hub restart) */
    {
        HubSeal s = { a.k.cs, a.sid ^ 0x10000, 1, 0 };
        memset(&m, 0, sizeof(m));
        m.type = HUB_KEEPALIVE;
        n = hub_build(buf, sizeof(buf), &m, &s);
        clear(&a);
        now += 1000;
        input(&a.a, buf, n);
        CHECK(first(&a, HUB_ERROR) && a.err == HUB_E_SESSION);
    }
    /* NAT rebinding: a valid frame from a new port moves the session once that port echoed the hub's probe */
    a.a.port = 5001;
    now += 1000;
    simple(&a, HUB_HALLS_REQ);
    CHECK(first(&a, HUB_HALLS) == NULL);   /* (it went to 5000: not moved by one datagram) */
    a.a.port = 5000;
    pump(&a);
    rebind(&a, 5001);
    now += 1000;
    simple(&a, HUB_HALLS_REQ);
    CHECK(first(&a, HUB_HALLS) != NULL);
    /* sessions_per_ip and max_players */
    {
        HubConfig c2 = base();
        static C x[3];
        c2.sessions_per_ip = 2;
        start(&c2);
        mkclient(&x[0], 7, 1, "A1"); mkclient(&x[1], 7, 2, "A2"); mkclient(&x[2], 7, 3, "A3");
        CHECK(connect_c(&x[0]) == HUB_WELCOME && connect_c(&x[1]) == HUB_WELCOME);
        CHECK(connect_c(&x[2]) == HUB_ERROR && x[2].err == HUB_E_FULL);
    }
    /* the session time-out */
    {
        HubConfig c2 = base();
        static C x;
        start(&c2);
        mkclient(&x, 8, 1, "Quiet");
        CHECK(connect_c(&x) == HUB_WELCOME);
        x.live = 0;
        step(11000);
        CHECK(hub_stats()->sessions == 0);
    }
    CHECK(amp_bad == 0);
}

static void test_halls(void)
{
    HubConfig cf = base();
    static C c[40];
    int i, h1 = 0;
    char txt[8192];
    cf.halls = 3; cf.players_per_hall = 4; cf.hall_fill = 3; cf.switch_cooldown = 10; cf.switches_per_min = 2;
    cf.halls_min = 2; cf.halls_open_at = 75;   /* 2 open; the 3rd when 6 of their 8 places are taken */
    start(&cf);
    step(1100);
    CHECK(hub_stats()->halls_open == 2);
    for (i = 0; i < 14; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "P%d", i);
        mkclient(&c[i], 20 + i, 6000, nm);
        CHECK(connect_c(&c[i]) == HUB_WELCOME);
    }
    /* automatic placement: 3 per hall (hall_fill; hall 3 opens with the 6th player), then the emptiest with a free
       place, then full */
    for (i = 0; i < 9; i++) { enter(&c[i], 0); CHECK(in_hall(&c[i]) == 1 + i / 3); }
    for (i = 9; i < 12; i++) { enter(&c[i], 0); CHECK(in_hall(&c[i]) == 1 + (i - 9)); }
    enter(&c[12], 0);
    {
        HubMsg* f = first(&c[12], HUB_FAIL);
        CHECK(f && f->code == HUB_E_HALLS_FULL && f->detail == 12 && !in_hall(&c[12]));
    }
    CHECK(hub_stats()->halls_full == 1 && hub_stats()->players_in_halls == 12);
    step(1100);
    CHECK(hub_stats()->waiting_full == 1 && hub_stats()->halls_open == 3);
    /* INSTANCE and the roster: everyone of hall 1 sees 4 entries (itself too) */
    {
        int set = 0, k;
        for (k = 0; k < c[0].nin; k++)
            if (c[0].in[k].type == HUB_ROSTER) { int e; for (e = 0; e < c[0].in[k].n; e++) set += c[0].in[k].e.roster[e].op == HUB_RO_SET; }
        CHECK(set >= 4);
        CHECK(first(&c[0], HUB_INSTANCE)->hall_rev == HUB_HALL_REV);
    }
    /* HALLS */
    clear(&c[0]);
    simple(&c[0], HUB_HALLS_REQ);
    {
        HubMsg* h = first(&c[0], HUB_HALLS);
        CHECK(h && h->n == 3 && h->halls == 3 && h->capacity == 4 && h->hflags == 0 && (h->e.hall_list[0].flags & HUB_HF_FULL) && h->e.hall_list[2].hall == 3);
    }
    simple(&c[0], HUB_HALLS_REQ);   /* twice in a second: dropped */
    CHECK(count(&c[0], HUB_HALLS) == 1);
    /* a switch: into a full hall refused, rate (cooldown), ok after it */
    clear(&c[0]);
    enter(&c[0], 2);
    CHECK(first(&c[0], HUB_FAIL) && first(&c[0], HUB_FAIL)->code == HUB_E_RATE);   /* within the cooldown of its entry */
    step(10500);
    clear(&c[0]);
    enter(&c[0], 2);
    CHECK(first(&c[0], HUB_FAIL) && first(&c[0], HUB_FAIL)->code == HUB_E_HALL_FULL);
    c[5].live = 0;   /* one leaves hall 2 */
    simple(&c[5], HUB_LEAVE);
    c[5].live = 1;
    clear(&c[0]);
    enter(&c[0], 2);
    CHECK(in_hall(&c[0]) == 2 && hub_stats()->switch_ok == 1);
    /* the old hall's members hear the remove */
    {
        HubMsg* r = last(&c[1], HUB_ROSTER);
        step(100);
        r = last(&c[1], HUB_ROSTER);
        CHECK(r != NULL);
    }
    step(10500);
    clear(&c[0]);
    enter(&c[0], HUB_HALL_NEW);   /* an older game's NEW HALL as a switch: refused, the player stays */
    CHECK(first(&c[0], HUB_FAIL) && first(&c[0], HUB_FAIL)->code == HUB_E_HALLS_FULL && !first(&c[0], HUB_INSTANCE));
    CHECK(hub_stats()->switch_ok == 1);
    /* a reload raising halls: 12 of 12 places taken, so the hub opens halls 4 and 5 (12 of 20 is below 75 %); the
       waiting one gets in, a switch to hall 5 works */
    cf.halls = 5;
    hub_reconfig(&cf, now);
    clear(&c[12]);
    enter(&c[12], 0);
    CHECK(in_hall(&c[12]) == 4);
    step(10500);
    clear(&c[0]);
    enter(&c[0], 5);
    CHECK(in_hall(&c[0]) == 5);
    /* switches_per_min: 2 done this minute -> RATE */
    step(10500);
    clear(&c[0]);
    enter(&c[0], 1);
    CHECK(first(&c[0], HUB_FAIL) && first(&c[0], HUB_FAIL)->code == HUB_E_RATE && hub_stats()->switch_rate >= 2);
    /* a reload lowering halls: halls 4 and 5 close to newcomers, members stay and are told */
    cf.halls = 3;
    hub_reconfig(&cf, now);
    step(100);
    {
        HubMsg* nt = last(&c[0], HUB_NOTICE);
        CHECK(nt && nt->code == HUB_N_HALL_CLOSING && nt->detail == 5);
    }
    clear(&c[13]);
    enter(&c[13], 4);
    CHECK(first(&c[13], HUB_FAIL) && first(&c[13], HUB_FAIL)->code == HUB_E_HALL_FULL);
    /* raising players_per_hall: newcomers fit into hall 1 again */
    cf.players_per_hall = 6; cf.hall_fill = 6;
    hub_reconfig(&cf, now);
    clear(&c[13]);
    enter(&c[13], 0);
    h1 = in_hall(&c[13]);
    CHECK(h1 >= 1 && h1 <= 3);
    /* per-hall metrics */
    hub_status_text(txt, sizeof(txt));
    CHECK(strstr(txt, "recvxhub_hall_players{hall=\"1\"}") && strstr(txt, "recvxhub_halls_max 3") && strstr(txt, "recvxhub_hall_capacity 6"));
    CHECK(hub_status_json(txt, sizeof(txt), now) > 0 && strstr(txt, "\"hall_list\":[{\"hall\":1,") && strstr(txt, "\"closing\":true") &&
          strstr(txt, "\"waiting_full\":"));
    hub_summary(txt, sizeof(txt));
    CHECK(strstr(txt, "halls 5/3 (") != NULL);
    /* a closing hall closes when its last member left */
    simple(&c[0], HUB_LEAVE);
    step(1100);
    CHECK(hub_stats()->halls_open == 4);
    /* an empty hall closes 60 s after its last member left */
    for (i = 0; i < 14; i++) if (in_hall(&c[i]) == 4) simple(&c[i], HUB_LEAVE);
    step(61000);
    CHECK(hub_stats()->halls_open == 3);
    CHECK(amp_bad == 0);
}

/* (M6) the hub opens and closes halls, players never: halls_min from the start, one more at halls_open_at percent of
   the open places, extras close 60 s after their last player left unless the rest would be at the threshold, never
   below halls_min; an older game's NEW HALL on entering is automatic placement; a closed number is not opened */
static int open_list(C* c, int* nums)   /* HALLS: the open hall numbers */
{
    HubMsg* h;
    int i;
    step(1100);   /* (HALLS_REQ: once a second) */
    clear(c);
    simple(c, HUB_HALLS_REQ);
    if (!(h = first(c, HUB_HALLS)) || h->hflags) return -1;
    for (i = 0; i < h->n; i++) nums[i] = h->e.hall_list[i].hall;
    return h->n;
}
static void test_hall_policy(void)
{
    HubConfig cf = base();
    static C c[8];
    int i, n, nums[256];
    start(&cf);   /* the defaults: 5 of 8 */
    step(1100);
    CHECK(hub_stats()->halls_open == 5);
    cf.halls = 3;   /* halls_min 5 clamped to halls 3 */
    start(&cf);
    step(1100);
    CHECK(hub_stats()->halls_open == 3);
    cf.halls = 4; cf.players_per_hall = 4; cf.hall_fill = 4; cf.halls_min = 2; cf.halls_open_at = 50; cf.switch_cooldown = 0;
    start(&cf);
    for (i = 0; i < 8; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "Q%d", i);
        mkclient(&c[i], 120 + i, 6000, nm);
        CHECK(connect_c(&c[i]) == HUB_WELCOME);
    }
    n = open_list(&c[0], nums);
    CHECK(n == 2 && nums[0] == 1 && nums[1] == 2);
    for (i = 0; i < 4; i++) { enter(&c[i], 0); CHECK(in_hall(&c[i]) == 1); }   /* 4 of 8 places: hall 3 opens */
    n = open_list(&c[0], nums);
    CHECK(n == 3 && nums[2] == 3);
    enter(&c[4], 0);
    enter(&c[5], 0);   /* 6 of 12: hall 4 opens, no more (halls 4) */
    CHECK(in_hall(&c[4]) == 2 && in_hall(&c[5]) == 2);
    step(1100);
    CHECK(hub_stats()->halls_open == 4);
    /* a closed number is not opened by a player (before M6 it was: a regroup after a restart), and a refused
       switch leaves the player where it is */
    simple(&c[4], HUB_LEAVE); simple(&c[5], HUB_LEAVE);   /* 4 of 16: halls 3 and 4 are extras now */
    step(61000);   /* hall 3 (the first empty for 60 s) closes; then 2 and 4 stay: without one, 4 of 8 is at 50 % */
    n = open_list(&c[0], nums);
    CHECK(n == 3 && nums[0] == 1 && nums[1] == 2 && nums[2] == 4);
    clear(&c[4]);
    enter(&c[4], 3);
    CHECK(first(&c[4], HUB_FAIL) && first(&c[4], HUB_FAIL)->code == HUB_E_HALL_FULL && !in_hall(&c[4]));
    clear(&c[0]);
    enter(&c[0], 3);
    CHECK(first(&c[0], HUB_FAIL) && first(&c[0], HUB_FAIL)->code == HUB_E_HALL_FULL && !first(&c[0], HUB_INSTANCE));
    /* an older game's NEW HALL on entering: automatic placement (hall 1 is at hall_fill: the fullest below it, 2) */
    clear(&c[4]);
    enter(&c[4], HUB_HALL_NEW);
    CHECK(in_hall(&c[4]) == 2);
    simple(&c[4], HUB_LEAVE);
    simple(&c[3], HUB_LEAVE);   /* 3 of 12: hall 4 closes, 3 of 8 is below 50 % */
    step(61000);
    n = open_list(&c[0], nums);
    CHECK(n == 2 && nums[0] == 1 && nums[1] == 2);
    for (i = 0; i < 3; i++) simple(&c[i], HUB_LEAVE);   /* nobody left: still halls_min */
    step(121000);
    n = open_list(&c[0], nums);
    CHECK(n == 2 && nums[0] == 1 && nums[1] == 2);
    /* a reload raising halls_min opens at once; lowering it lets the empty extras close */
    cf.halls_min = 4;
    hub_reconfig(&cf, now);
    step(1100);
    CHECK(hub_stats()->halls_open == 4);
    cf.halls_min = 1;
    hub_reconfig(&cf, now);
    step(61000);
    n = open_list(&c[0], nums);
    CHECK(n == 1);   /* (the one that was empty the shortest: halls close in the order their 60 s end) */
    CHECK(amp_bad == 0);
}

static void test_poses(void)
{
    HubConfig cf = base();
    static C c[6];
    int i;
    cf.ghosts_k = 2;
    start(&cf);
    for (i = 0; i < 5; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "G%d", i);
        mkclient(&c[i], 60 + i, 7000, nm);
        CHECK(connect_c(&c[i]) == HUB_WELCOME);
        enter(&c[i], 0);
    }
    /* first poses at the spawn points */
    for (i = 0; i < 5; i++) pose(&c[i], hub_hall_spawns[i].x, 0, hub_hall_spawns[i].z);
    CHECK(hub_stats()->drop_pose_bounds == 0);
    step(200);
    /* interest: c0 at spawn 0: the 2 nearest of spawns 1..4 (a row, 12 units apart: hub_hall.h) are 1 and 2 */
    {
        HubMsg* p = last(&c[0], HUB_POSES);
        int slots[2];
        CHECK(p && p->n == 2);
        if (p && p->n == 2) {
            int j;
            for (j = 0; j < 2; j++) slots[j] = p->e.poses[j].slot;
            /* the two nearest of spawns 1..4 to spawn 0 are 1 and 2 (12 and 24 units) */
            CHECK(slots[0] == 1 && slots[1] == 2);
        }
    }
    /* bounds: outside the boxes dropped; motion out of range (moves along +x from spawn 0, inside the hall) */
    {
        unsigned long long b0 = hub_stats()->drop_pose_bounds, s0 = hub_stats()->drop_pose_speed;
        int bx = hub_hall_spawns[0].x, bz = hub_hall_spawns[0].z;
        pose(&c[0], 1500, 0, 0);
        CHECK(hub_stats()->drop_pose_bounds == b0 + 1);
        step(100);
        pose(&c[0], bx + 5, 0, bz);    /* 5 units in 100 ms: fine */
        CHECK(hub_stats()->drop_pose_speed == s0 && hub_stats()->drop_pose_bounds == b0 + 1);
        step(100);
        pose(&c[0], bx + 80, 0, bz);   /* 75 units at once: beyond the allowance */
        CHECK(hub_stats()->drop_pose_speed == s0 + 1);
        pose(&c[0], bx + 55, 0, bz);   /* 50: the allowance (once per 5 s) */
        CHECK(hub_stats()->drop_pose_speed == s0 + 1);
        step(100);
        pose(&c[0], bx + 105, 0, bz);  /* 50 again within 5 s: refused */
        CHECK(hub_stats()->drop_pose_speed == s0 + 2);
        /* bunched poses after a hiccup: a second of saved budget */
        step(1000);
        pose(&c[0], bx + 85, 0, bz); pose(&c[0], bx + 95, 0, bz);
        CHECK(hub_stats()->drop_pose_speed == s0 + 2);
    }
    /* the first pose after an entry far from any spawn: refused */
    {
        unsigned long long b0 = hub_stats()->drop_pose_bounds;
        pose(&c[4], hub_hall_spawns[4].x + 5, 0, hub_hall_spawns[4].z);
        step(11000);
        clear(&c[4]);
        enter(&c[4], 0);   /* (a refresh of its own hall: a new entry) */
        pose(&c[4], 0, 0, 0);
        CHECK(hub_stats()->drop_pose_bounds == b0 + 1);
    }
    /* 50 bad poses in a minute: kicked */
    {
        unsigned long long k0 = hub_stats()->kicked;
        for (i = 0; i < 50; i++) { pose(&c[3], 1500, 0, 0); step(70); }
        CHECK(hub_stats()->kicked == k0 + 1 && last(&c[3], HUB_BYE) && last(&c[3], HUB_BYE)->reason == HUB_B_KICKED);
        c[3].live = 0;
    }
    /* out budget: POSES trimmed to fit, counted (1 KB/s: below the parser's minimum, set directly) */
    {
        unsigned long long o0 = hub_stats()->drop_out_bw;
        cf.out_kbps = 1;
        cf.ghosts_k = 32;
        hub_reconfig(&cf, now);
        for (i = 0; i < 5; i++) { pose(&c[1], hub_hall_spawns[1].x, 0, hub_hall_spawns[1].z); pose(&c[2], hub_hall_spawns[2].x, 0, hub_hall_spawns[2].z); step(1000); }
        CHECK(hub_stats()->drop_out_bw > o0);
    }
}

static void test_list(void)
{
    HubConfig cf = base();
    static C c[20];
    int i;
    HubMsg m, *r;
    cf.games_per_ip = 2;
    start(&cf);
    for (i = 0; i < 18; i++) {
        char nm[16];
        snprintf(nm, sizeof(nm), "L%d", i);
        mkclient(&c[i], 80 + i, 8000, nm);
        if (i == 16) c[i].coop = 62;   /* another co-op version */
        CHECK(connect_c(&c[i]) == HUB_WELCOME);
    }
    for (i = 0; i < 15; i++) {
        memset(&m, 0, sizeof(m));
        m.type = HUB_PUBLISH;
        m.pub.coop_ver = 63; m.pub.rdv_ver = RDV_VERSION; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
        m.pub.setup.extra = (uint8_t)(i % 9);
        csend(&c[i], &m);
        r = first(&c[i], HUB_PUBLISHED);
        CHECK(r && r->result == 0 && r->game_id);
        step(10);
    }
    CHECK(hub_stats()->games == 15);
    /* a bad setup: refused */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISH; m.pub.used = 1; m.pub.max = 3; strcpy(m.pub.build, "x");
    {
        unsigned long long i0 = hub_stats()->drop_invalid;
        csend(&c[15], &m);
        CHECK(hub_stats()->drop_invalid == i0 + 1 && hub_stats()->games == 15);
    }
    /* the list: newest first, 12 per page, the requester's own game left out */
    memset(&m, 0, sizeof(m));
    m.type = HUB_LIST_REQ; m.req = 5;
    clear(&c[17]);
    csend(&c[17], &m);
    r = first(&c[17], HUB_LIST);
    CHECK(r && r->req == 5 && r->total == 15 && r->pages == 2 && r->n == 12 && r->e.games[0].setup.extra == 14 % 9 && !strcmp(r->e.games[0].name, "L14"));
    m.page = 1; m.req = 6;
    clear(&c[17]);
    csend(&c[17], &m);
    r = first(&c[17], HUB_LIST);
    CHECK(r && r->n == 3 && r->page == 1);
    clear(&c[0]);
    m.page = 0;
    csend(&c[0], &m);
    r = first(&c[0], HUB_LIST);
    CHECK(r && r->total == 14);   /* not its own */
    /* another co-op version sees none of them */
    clear(&c[16]);
    csend(&c[16], &m);
    r = first(&c[16], HUB_LIST);
    CHECK(r && r->total == 0);
    /* a full game unlisted until it changes back; UNPUBLISH */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 2; m.pub.max = 2;
    csend(&c[1], &m);
    simple(&c[2], HUB_UNPUBLISH);
    memset(&m, 0, sizeof(m));
    m.type = HUB_LIST_REQ;
    clear(&c[17]);
    csend(&c[17], &m);
    r = first(&c[17], HUB_LIST);
    CHECK(r && r->total == 13 && hub_stats()->games == 14);
    /* list_per_min */
    {
        unsigned long long d0 = hub_stats()->drop_msg_rate;
        for (i = 0; i < 40; i++) csend(&c[17], &m);
        CHECK(hub_stats()->drop_msg_rate > d0);
    }
    /* games_per_ip: three sessions of one address, the third refused */
    {
        static C x[3];
        for (i = 0; i < 3; i++) {
            mkclient(&x[i], 120, 100 + i, "Same");
            snprintf(x[i].name, sizeof(x[i].name), "S%d", i);
            CHECK(connect_c(&x[i]) == HUB_WELCOME);
            memset(&m, 0, sizeof(m));
            m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
            csend(&x[i], &m);
            r = first(&x[i], HUB_PUBLISHED);
            CHECK(r && r->result == (i < 2 ? 0 : HUB_E_TOO_MANY));
        }
    }
    /* a session's end unlists its game */
    {
        unsigned g = hub_stats()->games;
        simple(&c[3], HUB_BYE);
        c[3].live = 0;
        CHECK(hub_stats()->games == g - 1);
    }
}

/* B asks A's game, A answers; returns the pid seen by A (0 none) */
static uint32_t ask_join(C* b, C* a, uint32_t game, uint32_t cid)
{
    HubMsg m, *r;
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = cid; m.kind = HUB_K_JOIN; m.game_id = game;
    clear(a);
    csend(b, &m);
    r = first(a, HUB_PROPOSAL_IN);
    if (!r) return 0;
    CHECK(r->kind == HUB_K_JOIN && hub_card_check(&r->card) && !memcmp(r->card.id, b->card.id, 16) && !strcmp(r->name, b->name));
    return r->pid;
}
static void reply(C* a, uint32_t pid, int ans) { HubMsg m; memset(&m, 0, sizeof(m)); m.type = HUB_REPLY; m.pid = pid; m.answer = (uint8_t)ans; csend(a, &m); }

static void test_proposals(void)
{
    HubConfig cf = base();
    static C a, b, d, e, x;
    HubMsg m, *r;
    uint32_t game, pid;
    cf.decline_cooldown = 120; cf.proposal_timeout = 60; cf.handoff_timeout = 30; cf.pending_per_target = 1;
    start(&cf);
    mkclient(&a, 150, 9000, "Host"); mkclient(&b, 151, 9000, "Guest"); mkclient(&d, 152, 9000, "Dora"); mkclient(&e, 153, 9000, "Old");
    e.coop = 60;
    CHECK(connect_c(&a) == HUB_WELCOME && connect_c(&b) == HUB_WELCOME && connect_c(&d) == HUB_WELCOME && connect_c(&e) == HUB_WELCOME);
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
    csend(&a, &m);
    game = first(&a, HUB_PUBLISHED)->game_id;
    /* accept, handoff, CLOSED after the guest acknowledged it */
    clear(&b);
    pid = ask_join(&b, &a, game, 11);
    CHECK(pid != 0);
    reply(&a, pid, HUB_A_ACCEPT);
    r = first(&b, HUB_RESULT);
    CHECK(r && r->cid == 11 && r->pid == pid && r->answer == HUB_A_ACCEPT && !memcmp(r->card.id, a.card.id, 16) && hub_card_check(&r->card));
    {
        HubHandoff h = { 1, 0, RDV_VERSION, 63, "K7QMAB23", "" }, o;
        HubCard host = a.card, guest = b.card;
        memset(&m, 0, sizeof(m));
        m.type = HUB_HANDOFF; m.pid = pid;
        CHECK(hub_handoff_seal(m.blob, &h, a.hsk, &host, &guest, pid));
        clear(&a);
        csend(&b, &m);   /* the guest cannot send it: not the hosting side */
        CHECK(first(&b, HUB_FAIL) && first(&b, HUB_FAIL)->code == HUB_E_NOT_YOURS);
        memset(&m, 0, sizeof(m));
        m.type = HUB_HANDOFF; m.pid = pid;
        hub_handoff_seal(m.blob, &h, a.hsk, &host, &guest, pid);
        csend(&a, &m);
        r = first(&b, HUB_HANDOFF_IN);
        CHECK(r && r->pid == pid && !memcmp(r->blob, m.blob, HUB_BLOB_LEN) && hub_handoff_open(&o, r->blob, b.hsk, &host, &guest, pid) &&
              !strcmp(o.code, "K7QMAB23"));
        simple(&b, HUB_KEEPALIVE);   /* the acknowledgement: counted, the proposal stays open for a re-handoff */
        CHECK(!first(&a, HUB_CLOSED) && hub_stats()->props[HUB_A_ACCEPT] == 1);
        /* a re-handoff for the same pid within handoff_timeout still reaches the guest (HANDOFF_GAP_MS after the last) */
        clear(&b);
        memset(&m, 0, sizeof(m));
        m.type = HUB_HANDOFF; m.pid = pid;
        hub_handoff_seal(m.blob, &h, a.hsk, &host, &guest, pid);
        csend(&a, &m);
        CHECK(first(&b, HUB_HANDOFF_IN) == NULL);
        step(2100);
        CHECK(first(&b, HUB_HANDOFF_IN) != NULL);
        CHECK(hub_stats()->handoffs == 2 && hub_stats()->props[HUB_A_ACCEPT] == 1);
        /* handoff_timeout after the last handoff: CLOSED ACCEPT to both */
        step(31000);
        r = first(&a, HUB_CLOSED);
        CHECK(r && r->pid == pid && r->answer == HUB_A_ACCEPT && first(&b, HUB_CLOSED) && first(&b, HUB_CLOSED)->answer == HUB_A_ACCEPT);
        CHECK(hub_stats()->props[HUB_A_ACCEPT] == 1 && hub_stats()->proposals == 0);
    }
    /* decline: the cooldown makes the next ask BUSY, after it fine */
    clear(&b);
    pid = ask_join(&b, &a, game, 12);
    reply(&a, pid, HUB_A_DECLINE);
    r = first(&b, HUB_RESULT);
    CHECK(r && r->answer == HUB_A_DECLINE && first(&b, HUB_CLOSED));
    step(11000);
    clear(&b);
    CHECK(ask_join(&b, &a, game, 13) == 0);
    r = first(&b, HUB_RESULT);
    CHECK(r && r->cid == 13 && r->answer == HUB_A_BUSY);
    step(110000);
    clear(&b);
    pid = ask_join(&b, &a, game, 14);
    CHECK(pid != 0);
    /* busy: one open proposal per proposer; pending_per_target 1 */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 15; m.kind = HUB_K_INVITE; memcpy(m.id, d.card.id, 16);
    csend(&b, &m);
    r = last(&b, HUB_RESULT);
    CHECK(r && r->cid == 15 && r->answer == HUB_A_BUSY);
    clear(&d);
    CHECK(ask_join(&d, &a, game, 16) == 0 && first(&d, HUB_RESULT)->answer == HUB_A_BUSY);
    /* not yours: d answers b's proposal */
    clear(&d);
    reply(&d, pid, HUB_A_ACCEPT);
    CHECK(first(&d, HUB_FAIL) && first(&d, HUB_FAIL)->code == HUB_E_NOT_YOURS);
    /* the proposal time-out */
    clear(&b); clear(&a);
    step(61000);
    r = first(&b, HUB_RESULT);
    CHECK(r && r->cid == 14 && r->answer == HUB_A_TIMEOUT && first(&a, HUB_CLOSED) && first(&a, HUB_CLOSED)->answer == HUB_A_TIMEOUT);
    /* the handoff time-out after an accept */
    clear(&b);
    pid = ask_join(&b, &a, game, 17);
    reply(&a, pid, HUB_A_ACCEPT);
    clear(&b); clear(&a);
    step(31000);
    CHECK(first(&b, HUB_CLOSED) && first(&b, HUB_CLOSED)->answer == HUB_A_TIMEOUT && first(&a, HUB_CLOSED));
    /* an invite: a hosts, b answers; cancel */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 18; m.kind = HUB_K_INVITE; memcpy(m.id, b.card.id, 16);
    clear(&b);
    csend(&a, &m);
    r = first(&b, HUB_PROPOSAL_IN);
    CHECK(r && r->kind == HUB_K_INVITE && r->pflags == 1);   /* (a has a game: its setup) */
    pid = r ? r->pid : 0;
    memset(&m, 0, sizeof(m));
    m.type = HUB_CANCEL; m.cid = 18;
    csend(&a, &m);
    CHECK(first(&b, HUB_CLOSED) && first(&b, HUB_CLOSED)->answer == HUB_A_CANCELLED);
    /* incompatible versions; an invite to nobody; a gone target */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 19; m.kind = HUB_K_INVITE; memcpy(m.id, e.card.id, 16);
    csend(&a, &m);
    CHECK(last(&a, HUB_RESULT)->answer == HUB_A_INCOMPATIBLE);
    m.cid = 20; memset(m.id, 7, 16); m.rseq = 0;
    csend(&a, &m);
    CHECK(last(&a, HUB_RESULT)->answer == HUB_A_GONE);
    step(11000);
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 21; m.kind = HUB_K_INVITE; memcpy(m.id, d.card.id, 16);
    clear(&a);
    csend(&a, &m);
    CHECK(first(&d, HUB_PROPOSAL_IN) != NULL);
    simple(&d, HUB_BYE);
    d.live = 0;
    r = first(&a, HUB_RESULT);
    CHECK(r && r->cid == 21 && r->answer == HUB_A_GONE);
    /* a join request to a game that is gone */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 22; m.kind = HUB_K_JOIN; m.game_id = game ^ 1;
    csend(&b, &m);
    CHECK(last(&b, HUB_FAIL) && last(&b, HUB_FAIL)->code == HUB_E_NO_GAME);
    /* proposals_per_min */
    {
        int i;
        mkclient(&x, 154, 9000, "Spam");
        CHECK(connect_c(&x) == HUB_WELCOME);
        for (i = 0; i < 8; i++) {
            memset(&m, 0, sizeof(m));
            m.type = HUB_PROPOSE; m.cid = 100 + i; m.kind = HUB_K_INVITE; memset(m.id, 7, 16);
            csend(&x, &m);
        }
        r = last(&x, HUB_FAIL);
        CHECK(r && r->code == HUB_E_RATE);
    }
    CHECK(hub_stats()->proposals == 0);
}

static void test_moderation(void)
{
    HubConfig cf = base();
    static C a, b, c2;
    char o[4096], hex[33], t[8192];
    HubMsg m, *r;
    start(&cf);
    mkclient(&a, 170, 9100, "Troll"); mkclient(&b, 171, 9100, "Nice");
    CHECK(connect_c(&a) == HUB_WELCOME && connect_c(&b) == HUB_WELCOME);
    enter(&a, 0); enter(&b, 0);
    hub_id_hex(a.card.id, hex);
    /* find, hide: restricted, name hidden in the roster, no PUBLISH or PROPOSE */
    CHECK(hub_oper("find Troll", o, sizeof(o), now) > 0 && strstr(o, hex));
    CHECK(hub_oper("find Nobody", o, sizeof(o), now) > 0 && strstr(o, "nobody"));
    snprintf(t, sizeof(t), "hide %.8s 2", hex);
    CHECK(hub_oper(t, o, sizeof(o), now) > 0 && strstr(o, "hidden"));
    CHECK(last(&a, HUB_NOTICE) && last(&a, HUB_NOTICE)->code == HUB_N_RESTRICTED);
    step(100);
    {
        HubMsg* rs = last(&b, HUB_ROSTER);
        int k, seen = 0;
        for (k = 0; rs && k < rs->n; k++)
            if (!memcmp(rs->e.roster[k].id, a.card.id, 16)) { seen = 1; CHECK((rs->e.roster[k].flags & HUB_RF_HIDDEN) && !rs->e.roster[k].name[0]); }
        CHECK(seen);
    }
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
    csend(&a, &m);
    CHECK(first(&a, HUB_PUBLISHED) && first(&a, HUB_PUBLISHED)->result == HUB_E_RESTRICTED);
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 1; m.kind = HUB_K_INVITE; memcpy(m.id, b.card.id, 16);
    csend(&a, &m);
    CHECK(last(&a, HUB_RESULT) && last(&a, HUB_RESULT)->answer == HUB_A_RESTRICTED);
    /* ban with the address: BYE BANNED, AUTH refused with the time left, also for a new key from that address */
    snprintf(t, sizeof(t), "ban %s 1 ip", hex);
    CHECK(hub_oper(t, o, sizeof(o), now) > 0 && strstr(o, "banned"));
    CHECK(last(&a, HUB_BYE) && last(&a, HUB_BYE)->reason == HUB_B_BANNED);
    a.live = 0;
    now += 2000;
    CHECK(connect_c(&a) == HUB_ERROR && a.err == HUB_E_BANNED && last(&a, HUB_ERROR)->detail > 3500);
    mkclient(&c2, 170, 9200, "Other");
    now += 2000;
    CHECK(connect_c(&c2) == HUB_ERROR && c2.err == HUB_E_BANNED);
    CHECK(hub_oper("bans", o, sizeof(o), now) > 0 && strstr(o, "2 entries"));
    /* the ban file: written, read into a fresh hub, enforced */
    CHECK(hub_bans_dirty());
    CHECK(hub_bans_text(t, sizeof(t)) > 0 && strstr(t, hex));
    hub_bans_saved();
    {
        char saved[8192];
        strcpy(saved, t);
        keys[0][1] ^= 0x5a;   /* a key rotation replaced key 0: the address part of a ban still holds (the salt is in the file) */
        start(&cf);
        CHECK(hub_bans_load(saved) == 0 && !hub_bans_dirty());
        CHECK(hub_bans_load("ban zz 1\nhide 00 2 3\nsalt 12\n") == 3);
        now += 2000;
        CHECK(connect_c(&a) == HUB_ERROR && a.err == HUB_E_BANNED);
        now += 2000;
        CHECK(connect_c(&c2) == HUB_ERROR && c2.err == HUB_E_BANNED);
        snprintf(t, sizeof(t), "unban %s", hex);
        CHECK(hub_oper(t, o, sizeof(o), now) > 0 && strstr(o, "done"));
        now += 2000;
        CHECK(connect_c(&a) == HUB_WELCOME);
        r = first(&a, HUB_WELCOME);
        CHECK(r && (r->wflags & HUB_WF_RESTRICTED));   /* still hidden */
        /* bans expire */
        snprintf(t, sizeof(t), "unhide %s", hex);
        hub_oper(t, o, sizeof(o), now);
        snprintf(t, sizeof(t), "ban %s 0.001", hex);
        hub_oper(t, o, sizeof(o), now);
        a.live = 0;
        step(6000);
        now += 2000;
        CHECK(connect_c(&a) == HUB_WELCOME);
        CHECK(hub_oper("kick 0123", o, sizeof(o), now) > 0 && strstr(o, "not an ID"));
        snprintf(t, sizeof(t), "kick %s", hex);
        hub_oper(t, o, sizeof(o), now);
        { HubMsg* by = last(&a, HUB_BYE); if (!by || by->reason != HUB_B_KICKED) printf("kick: [%s] bye %d\n", o, by ? by->reason : -1); CHECK(strstr(o, "kicked") && by && by->reason == HUB_B_KICKED); }
    }
}

/* MODEL's own budget (0.5 a second, bursts of 3): a flood of look changes reaches the hall as at most a few roster
   updates; the ones over the budget are held, and the last one arrives once the budget refilled (M6) */
static int model_sets(C* c, const uint8_t id[16], int* num)
{
    int k, e, n = 0;
    pump(c);
    for (k = 0; k < c->nin; k++)
        if (c->in[k].type == HUB_ROSTER)
            for (e = 0; e < c->in[k].n; e++)
                if (c->in[k].e.roster[e].op == HUB_RO_SET && !memcmp(c->in[k].e.roster[e].id, id, 16)) { n++; *num = c->in[k].e.roster[e].model.num; }
    return n;
}
static void test_models(void)
{
    HubConfig cf = base();
    static C a, b;
    HubMsg m;
    int i, num = 0, n;
    unsigned long long h0;
    start(&cf);
    mkclient(&a, 190, 9400, "Looks");
    mkclient(&b, 191, 9400, "Watch");
    CHECK(connect_c(&a) == HUB_WELCOME && connect_c(&b) == HUB_WELCOME);
    enter(&a, 0);
    enter(&b, 0);
    step(500);
    clear(&b);
    h0 = hub_stats()->model_held;
    for (i = 0; i < 12; i++) {   /* 12 looks in 0.6 s, the last one num 5 */
        memset(&m, 0, sizeof(m));
        m.type = HUB_MODEL;
        m.model.kind = 1;
        m.model.num = (uint16_t)(i == 11 ? 5 : 2 + i % 3);
        csend(&a, &m);
        step(50);
    }
    n = model_sets(&b, a.card.id, &num);
    if (!(n >= 1 && n <= 4)) printf("models: %d roster sets in the flood\n", n);
    CHECK(n >= 1 && n <= 4);   /* (the burst of 3, at most one more refilled; the other 8 held) */
    CHECK(hub_stats()->model_held - h0 >= 8);
    clear(&b);
    step(3000);
    n = model_sets(&b, a.card.id, &num);
    CHECK(n == 1 && num == 5);   /* the last look, once */
    clear(&b);
    step(3000);
    CHECK(model_sets(&b, a.card.id, &num) == 0);   /* (nothing more) */
}

static void test_budgets(void)
{
    HubConfig cf = base();
    static C a, f;
    uint8_t buf[HUB_DGRAM_MAX];
    HubMsg m;
    int i;
    cf.msgs_per_sec = 10;
    cf.hello_per_sec = 2;
    start(&cf);
    mkclient(&a, 180, 9300, "Flood");
    CHECK(connect_c(&a) == HUB_WELCOME);
    {
        unsigned long long d0 = hub_stats()->drop_msg_rate;
        for (i = 0; i < 40; i++) simple(&a, HUB_KEEPALIVE);
        CHECK(hub_stats()->drop_msg_rate - d0 >= 15);
    }
    /* spoofed copies of a's frames from another address cannot drain a's budget (they are
       charged to that address's pre-session bucket and fail the replay check anyway) */
    step(3000);
    {
        HubSeal s = { a.k.cs, a.sid, ++a.ctr, 0 };
        RdvAddr spoof = A(181, 1);
        unsigned long long d0 = hub_stats()->drop_msg_rate;
        memset(&m, 0, sizeof(m));
        m.type = HUB_KEEPALIVE;
        hub_build(buf, sizeof(buf), &m, &s);
        for (i = 0; i < 100; i++) input(&spoof, buf, HUB_OVER + HUB_KEEPALIVE_BODY);
        simple(&a, HUB_KEEPALIVE);
        CHECK(hub_stats()->drop_msg_rate == d0);
    }
    /* hello_per_sec: a burst of 4 (2 s), then dropped */
    {
        unsigned long long d0 = hub_stats()->drop_hello_rate;
        mkclient(&f, 182, 9300, "Hello");
        memset(&m, 0, sizeof(m));
        m.type = HUB_HELLO;
        for (i = 0; i < 10; i++) input(&f.a, buf, hub_build(buf, sizeof(buf), &m, NULL));
        CHECK(hub_stats()->drop_hello_rate - d0 == 6 && count(&f, HUB_CHALLENGE) == 4);
    }
    CHECK(amp_bad == 0);
}

static void test_config(void)
{
    HubConfig d, c;
    char msg[160];
    int warn = 0;
    FILE* nul = fopen("/dev/null", "w");
    hub_defaults(&d);
    hub_defaults(&c);
#ifdef HUB_EXAMPLE
    CHECK(hub_config_file(&c, HUB_EXAMPLE, &warn, NULL) == 0 && warn == 0);
    CHECK(!memcmp(&c, &d, sizeof(c)));   /* the example lists every key at its default */
#endif
    CHECK(hub_config_text(&c, "halls = 300\n", "t", &warn, nul) == 1 && c.halls == 8);
    CHECK(hub_config_text(&c, "players_per_hall = 1\n", "t", &warn, nul) == 1);
    CHECK(hub_config_text(&c, "halls_min = 0\n", "t", &warn, nul) == 1 && hub_config_text(&c, "halls_min = 257\n", "t", &warn, nul) == 1);
    CHECK(hub_config_text(&c, "halls_open_at = 0\n", "t", &warn, nul) == 1 && hub_config_text(&c, "halls_open_at = 101\n", "t", &warn, nul) == 1);
    CHECK(hub_config_text(&c, "halls_min = 256\nhalls-open-at=100\n", "t", &warn, nul) == 0 && c.halls_min == 256 && c.halls_open_at == 100);
    CHECK(hub_config_text(&c, "halls = 12\nplayers-per-hall=16\n", "t", &warn, nul) == 0 && c.halls == 12 && c.players_per_hall == 16);
    warn = 0;
    CHECK(hub_config_text(&c, "nonsense = 1\n", "t", &warn, nul) == 0 && warn == 1);
    CHECK(hub_config_set(&c, "listen", "127.0.0.1, 10.0.0.1", msg, sizeof(msg)) == 1 && c.nlisten == 2);
    CHECK(hub_config_set(&c, "key_file", "/etc/hub.key", msg, sizeof(msg)) == 1 && !strcmp(c.key_file, "/etc/hub.key"));
    CHECK(hub_config_set(&c, "oper_secret", "s3cret", msg, sizeof(msg)) == 1 && !strcmp(c.oper_secret, "s3cret"));
    CHECK(hub_config_set(&c, "oper_secret", "0123456789012345678901234567890123456789012345678901234567890123", msg, sizeof(msg)) == 0);
    CHECK(hub_config_set(&c, "log_level", "loud", msg, sizeof(msg)) == 0);
    CHECK(hub_config_set(&c, "port", "48400", msg, sizeof(msg)) == 1 && c.port == 48400);
    fclose(nul);
}

/* the log: no full IDs, names or addresses at the normal level; /24 in verbose */
static void test_log(void)
{
    HubConfig cf = base();
    static C a;
    char path[] = "/tmp/hublogXXXXXX", buf[65536], hex[33], o[512], t[128];
    int fd = mkstemp(path);
    FILE* f;
    size_t n;
    if (fd < 0) { CHECK(0); return; }
    f = fdopen(fd, "w+");
    hub_log = f;
    start(&cf);
    cf.verbose = 1;
    hub_reconfig(&cf, now);
    mkclient(&a, 190, 9400, "Secret");
    CHECK(connect_c(&a) == HUB_WELCOME);
    enter(&a, 0);
    hub_id_hex(a.card.id, hex);
    snprintf(t, sizeof(t), "hide %s 1", hex);
    hub_oper(t, o, sizeof(o), now);
    cf.verbose = 1;
    hub_reconfig(&cf, now);
    simple(&a, HUB_BYE);
    a.live = 0;
    fflush(f);
    rewind(f);
    n = fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = 0;
    CHECK(n > 0 && !strstr(buf, hex) && !strstr(buf, "Secret") && !strstr(buf, "198.51.100.190"));
    CHECK(strstr(buf, "198.51.100.x") != NULL);   /* (verbose: the /24) */
    hub_log = NULL;
    fclose(f);
    remove(path);
}

/* path validation (review finding: reflection by rebinding): a session's holder forging another source cannot point the
   hub's traffic at it, nor free its own address of the per-address limits; acknowledgements beyond what was sent are
   ignored */
static void test_paths(void)
{
    HubConfig cf = base();
    static C x, y, z;
    RdvAddr real, victim = A(99, 7);
    HubMsg m;
    long in = 0;
    int i;
    cf.sessions_per_ip = 1;
    start(&cf);
    mkclient(&x, 20, 1, "Mallory"); mkclient(&y, 21, 1, "Yan"); mkclient(&z, 20, 2, "Zed");
    CHECK(connect_c(&x) == HUB_WELCOME && connect_c(&y) == HUB_WELCOME);
    enter(&x, HUB_HALL_AUTO); enter(&y, HUB_HALL_AUTO);
    CHECK(in_hall(&x) && in_hall(&x) == in_hall(&y));
    pose(&x, hub_hall_spawns[0].x, hub_hall_spawns[0].y, hub_hall_spawns[0].z);
    pose(&y, hub_hall_spawns[0].x, hub_hall_spawns[0].y, hub_hall_spawns[0].z);
    real = x.a;
    x.live = 0;
    /* x forges the victim's address for 2.5 s: LIST_REQ, HALLS_REQ, KEEPALIVEs acknowledging everything (0xFFFFFFF0) */
    watch = victim;
    watch_bytes = 0;
    memset(watch_type, 0, sizeof(watch_type));
    x.a = victim;
    for (i = 0; i < 100; i++) {
        memset(&m, 0, sizeof(m));
        m.type = i % 4 == 0 ? HUB_LIST_REQ : i % 4 == 1 ? HUB_HALLS_REQ : HUB_KEEPALIVE;
        in += rsend(&x, &m, 0xFFFFFFF0u);
        now += 25;
        hub_tick(now);
        if (i % 20 == 0) { HubMsg k; memset(&k, 0, sizeof(k)); k.type = HUB_KEEPALIVE; csend(&y, &k); }
    }
    CHECK(watch_bytes <= in && !watch_type[HUB_POSES] && !watch_type[HUB_LIST] && !watch_type[HUB_HALLS]);
    memset(&watch, 0, sizeof(watch));
    x.a = real;
    CHECK(hub_stats()->sessions == 2);
    CHECK(connect_c(&z) == HUB_ERROR && z.err == HUB_E_FULL);   /* x's address still holds its session */
    pump(&x);
    clear(&x);
    /* an acknowledgement above what was sent does not empty the queue: a reliable message not acknowledged is sent again */
    {
        HubMsg k;
        watch = real;
        memset(watch_type, 0, sizeof(watch_type));
        enter(&x, in_hall(&y));   /* (its own hall: a refresh, INSTANCE again) */
        CHECK(watch_type[HUB_INSTANCE] == 1);
        memset(&k, 0, sizeof(k));
        k.type = HUB_KEEPALIVE;
        rsend(&x, &k, 0xFFFFFFF0u);
        for (i = 0; i < 100; i++) { now += 5; hub_tick(now); }
        CHECK(watch_type[HUB_INSTANCE] >= 2);
        memset(&watch, 0, sizeof(watch));
    }
    /* and the honest rebinding still works (in a hall: POSES follow it) */
    pump(&x);
    x.live = 1;
    rebind(&x, 3);
    clear(&x);
    pose(&y, hub_hall_spawns[0].x, hub_hall_spawns[0].y, hub_hall_spawns[0].z);
    step(300);
    CHECK(first(&x, HUB_POSES) != NULL && hub_stats()->sessions == 2);
    CHECK(amp_bad == 0);
}

/* the pre-session budgets: HELLOs per address and port, AUTHs per address and for all together only once their cookie
   holds. So HELLOs from forged sources, also ones forged in a player's own address, use up nothing its game needs */
static void test_hello_slots(void)
{
    HubConfig cf = base();
    static C real, twin;
    uint8_t buf[HUB_DGRAM_MAX];
    HubMsg m;
    int i, n;
    cf.hello_per_sec = 2;
    cf.hello_total_per_sec = 5;
    start(&cf);
    memset(&m, 0, sizeof(m));
    m.type = HUB_HELLO;
    n = hub_build(buf, sizeof(buf), &m, NULL);
    mkclient(&real, 210, 1, "Real");
    {
        unsigned long long h0 = hub_stats()->hellos, d0 = hub_stats()->drop_hello_rate;
        for (i = 0; i < 3000; i++) {   /* forged sources from anywhere, every third in the real client's own address */
            RdvAddr r = A(0, 1);
            rdv_random(r.ip, 4);
            r.ip[0] |= 1;
            if (i % 3 == 0) { r = real.a; r.port = (uint16_t)(2 + i); }
            input(&r, buf, n);
        }
        CHECK(hub_stats()->hellos - h0 > 2900);
        d0 = hub_stats()->drop_hello_rate;
        h0 = hub_stats()->hellos;
        for (i = 0; i < 10; i++) input(&real.a, buf, n);   /* (one address and port: its burst of 4, the rest dropped) */
        CHECK(hub_stats()->hellos - h0 == 4 && hub_stats()->drop_hello_rate - d0 == 6);
        pump(&real);
        clear(&real);
    }
    step(2000);
    CHECK(connect_c(&real) == HUB_WELCOME);
    /* AUTH: per address whatever the port (hello_per_sec, bursts of 2 s), so new ports are no new budget */
    {
        unsigned long long d0 = hub_stats()->drop_hello_rate;
        int ok = 0;
        for (i = 0; i < 8; i++) {
            mkclient(&twin, 211, 100 + i, "Twin");
            ok += connect_c(&twin) == HUB_WELCOME;
        }
        CHECK(ok == 4 && hub_stats()->drop_hello_rate - d0 == 4);
    }
    CHECK(amp_bad == 0);
}

/* a host's HANDOFF burst (one per msgs_per_sec token) does not overflow the guest's queue: one HANDOFF_IN at a time, the
   newest held; a queue full of the guest's own unacknowledged answers drops another session's messages rather than ending
   the guest; and a session that ends with proposals open is counted once */
static void test_handoff_burst(void)
{
    HubConfig cf = base();
    static C a, b, c;
    HubMsg m, *r;
    HubHandoff h = { 1, 0, RDV_VERSION, 63, "K7QMAB23", "" };
    uint32_t game, pid;
    int i;
    start(&cf);
    mkclient(&a, 160, 1, "Host"); mkclient(&b, 161, 1, "Guest"); mkclient(&c, 162, 1, "Other");
    CHECK(connect_c(&a) == HUB_WELCOME && connect_c(&b) == HUB_WELCOME && connect_c(&c) == HUB_WELCOME);
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
    csend(&a, &m);
    game = first(&a, HUB_PUBLISHED)->game_id;
    pid = ask_join(&b, &a, game, 21);
    reply(&a, pid, HUB_A_ACCEPT);
    CHECK(pid && first(&b, HUB_RESULT));
    clear(&b);
    for (i = 0; i < 75; i++) {
        memset(&m, 0, sizeof(m));
        m.type = HUB_HANDOFF; m.pid = pid;
        snprintf(h.code, sizeof(h.code), "K7QMA%c%c%c", "K7QMAB23"[i / 64 % 8], "K7QMAB23"[i / 8 % 8], "K7QMAB23"[i % 8]);   /* (a valid code each) */
        hub_handoff_seal(m.blob, &h, a.hsk, &a.card, &b.card, pid);
        csend(&a, &m);
    }
    CHECK(count(&b, HUB_HANDOFF_IN) == 1 && hub_stats()->sessions == 3);
    step(2100);
    r = last(&b, HUB_HANDOFF_IN);
    {
        HubHandoff o;
        CHECK(count(&b, HUB_HANDOFF_IN) == 2 && r && hub_handoff_open(&o, r->blob, b.hsk, &a.card, &b.card, pid) && !strcmp(o.code, "K7QMA77Q"));   /* the newest: 74 */
    }
    /* b stops acknowledging and fills its queue with its own answers (PUBLISHED); a's handoffs to it are dropped, b stays */
    b.live = 0;
    pump(&b);
    for (i = 0; i < 64; i++) {
        memset(&m, 0, sizeof(m));
        m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
        rsend(&b, &m, b.rx_ack);
    }
    CHECK(hub_stats()->sessions == 3);
    for (i = 0; i < 4; i++) {
        memset(&m, 0, sizeof(m));
        m.type = HUB_HANDOFF; m.pid = pid;
        hub_handoff_seal(m.blob, &h, a.hsk, &a.card, &b.card, pid);
        csend(&a, &m);
        now += 2100;
        hub_tick(now);
    }
    CHECK(hub_stats()->sessions == 3);
    /* one more of its own: b's queue overflows, b ends; its proposal closes (CLOSED to a), b counted once */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
    rsend(&b, &m, b.rx_ack);
    CHECK(hub_stats()->sessions == 2 && hub_stats()->proposals == 0 && first(&a, HUB_CLOSED));
    CHECK(connect_c(&b) == HUB_WELCOME && hub_stats()->sessions == 3);
}

/* c stops acknowledging and fills its queue with 64 of its own answers (PUBLISHED): one more reliable message does not fit */
static void fill(C* c)
{
    HubMsg m;
    int i;
    c->live = 0;
    pump(c);
    for (i = 0; i < 64; i++) {
        memset(&m, 0, sizeof(m));
        m.type = HUB_PUBLISH; m.pub.coop_ver = 63; strcpy(m.pub.build, "0.9.3"); m.pub.used = 1; m.pub.max = 2;
        rsend(c, &m, c->rx_ack);
    }
}
/* the inviter never waits for nothing: a proposal to a player whose queue is full is answered BUSY at once (its
   PROPOSAL_IN, another session's message, would be dropped: the proposer waited until proposal_timeout and the invite
   never showed); a RESULT to a proposer whose own queue is full ends that session (its own answer, like the others; a
   dropped one left the proposer waiting for good) */
static void test_full_queue(void)
{
    HubConfig cf = base();
    static C a, b, c;
    HubMsg m, *r;
    uint32_t pid;
    start(&cf);
    mkclient(&a, 170, 1, "Ann"); mkclient(&b, 171, 1, "Bob"); mkclient(&c, 172, 1, "Cid");
    CHECK(connect_c(&a) == HUB_WELCOME && connect_c(&b) == HUB_WELCOME && connect_c(&c) == HUB_WELCOME);
    fill(&b);
    CHECK(hub_stats()->sessions == 3);
    clear(&a);
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 31; m.kind = HUB_K_INVITE; memcpy(m.id, b.card.id, 16);
    csend(&a, &m);
    r = last(&a, HUB_RESULT);
    CHECK(r && r->cid == 31 && r->answer == HUB_A_BUSY && hub_stats()->proposals == 0 && hub_stats()->sessions == 3);
    /* a invites c, a's queue fills, c declines: a's RESULT does not fit: a ends, the proposal with it */
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 32; m.kind = HUB_K_INVITE; memcpy(m.id, c.card.id, 16);
    csend(&a, &m);
    r = last(&c, HUB_PROPOSAL_IN);
    CHECK(r != NULL);
    pid = r ? r->pid : 0;
    fill(&a);
    CHECK(hub_stats()->sessions == 3 && hub_stats()->proposals == 1);
    reply(&c, pid, HUB_A_DECLINE);
    CHECK(hub_stats()->sessions == 2 && hub_stats()->proposals == 0);
}

/* no limit or request may be used against the other players (docs/HUB.md 3.11): an ENTER into its own hall tells the hall
   no more than a MODEL does, a flag that flips with every pose reaches it twice a second, sessions parked without a sign
   of their player give way when every place is taken, and new identities of one address are no new invites */
static int rate_fails(C* c) { int i, n = 0; pump(c); for (i = 0; i < c->nin; i++) n += c->in[i].type == HUB_FAIL && c->in[i].code == HUB_E_RATE; return n; }
static void test_fairness(void)
{
    HubConfig cf = base();
    static C a, b, c[8], v, x[3], o;
    HubMsg m, *r;
    int i, k, n, num = 0, hall;
    start(&cf);
    mkclient(&a, 220, 9500, "Loud");
    mkclient(&b, 221, 9500, "Quiet");
    CHECK(connect_c(&a) == HUB_WELCOME && connect_c(&b) == HUB_WELCOME);
    enter(&a, 0);
    enter(&b, 0);
    step(500);
    hall = in_hall(&a);
    CHECK(hall && hall == in_hall(&b));
    clear(&a);
    clear(&b);
    for (i = 0; i < 400; i++) {   /* 400 ENTERs into its own hall in 10 s, each with another look */
        memset(&m, 0, sizeof(m));
        m.type = HUB_ENTER;
        m.hall = (uint16_t)hall;
        m.model.kind = 1;
        m.model.num = (uint16_t)(2 + i % 4);
        csend(&a, &m);
        if (i % 20 == 19) simple(&b, HUB_KEEPALIVE);   /* (its acknowledgements, twice a second) */
        step(25);
    }
    n = model_sets(&b, a.card.id, &num);
    if (!(n >= 1 && n <= 8)) printf("fairness: %d roster sets from 400 ENTERs\n", n);
    CHECK(n >= 1 && n <= 8);   /* (MODEL's budget: the burst of 3 and one every 2 s) */
    CHECK(count(&a, HUB_INSTANCE) == 400 && in_hall(&a) == hall);   /* (it started over each time, at its own cost) */
    step(3000);
    pose(&a, hub_hall_spawns[0].x, 0, hub_hall_spawns[0].z);
    step(1000);
    clear(&b);
    for (i = 0; i < 200; i++) {   /* "in a menu" on and off with every pose, 20 a second */
        memset(&m, 0, sizeof(m));
        m.type = HUB_POSE;
        m.time = (uint32_t)now;
        m.pose.x = (int16_t)(hub_hall_spawns[0].x * 16); m.pose.z = (int16_t)(hub_hall_spawns[0].z * 16);
        m.pose.flags = i & 1 ? 0 : HUB_PF_MENU;
        m.pose.seq = (uint16_t)(5000 + i);
        csend(&a, &m);
        if (i % 10 == 9) simple(&b, HUB_KEEPALIVE);
        step(50);
    }
    n = model_sets(&b, a.card.id, &num);
    if (!(n >= 2 && n <= 22)) printf("fairness: %d roster sets from 200 menu flags\n", n);
    CHECK(n >= 2 && n <= 22);
    step(1000);
    r = last(&b, HUB_ROSTER);   /* (the last state arrives) */
    CHECK(r != NULL);
    for (i = 0, k = -1; r && i < r->n; i++) if (!memcmp(r->e.roster[i].id, a.card.id, 16)) k = r->e.roster[i].flags & HUB_RF_BUSY;
    CHECK(k == 0);

    /* parked sessions: one hall of 4 and 5 sessions, all taken. Nobody gives way before idle_timeout; then the one idle
       longest does, in the hall for a newcomer to the hall, anywhere for a new session; never one whose player moves */
    cf = base();
    cf.max_players = 5; cf.halls = 1; cf.halls_min = 1; cf.players_per_hall = 4; cf.idle_timeout = 60;
    start(&cf);
    for (i = 0; i < 8; i++) { char nm[16]; snprintf(nm, sizeof(nm), "P%d", i); mkclient(&c[i], 230 + i, 9600, nm); }
    for (i = 0; i < 4; i++) {
        CHECK(connect_c(&c[i]) == HUB_WELCOME);
        enter(&c[i], 0);
        pose(&c[i], hub_hall_spawns[i].x, 0, hub_hall_spawns[i].z);
    }
    step(1000);
    CHECK(connect_c(&c[4]) == HUB_WELCOME);
    clear(&c[4]);
    enter(&c[4], 0);
    CHECK((r = first(&c[4], HUB_FAIL)) && r->code == HUB_E_HALLS_FULL);
    CHECK(connect_c(&c[5]) == HUB_ERROR && c[5].err == HUB_E_FULL);
    for (k = 0; k < 61; k++) {   /* c0..c2 walk a step a second, c3 stands (its game sends the same pose and keepalives) */
        for (i = 0; i < 4; i++) pose(&c[i], hub_hall_spawns[i].x + (i < 3 ? k & 1 : 0), 0, hub_hall_spawns[i].z);
        step(1000);
    }
    clear(&c[3]);
    clear(&c[4]);
    enter(&c[4], 0);
    CHECK(in_hall(&c[4]) == 1);
    CHECK((r = first(&c[3], HUB_BYE)) && r->reason == HUB_B_TIMEOUT);
    c[3].live = 0;
    pose(&c[4], hub_hall_spawns[3].x, 0, hub_hall_spawns[3].z);
    c[5].nonce++;
    CHECK(connect_c(&c[5]) == HUB_WELCOME);   /* (c3's session is free) */
    clear(&c[5]);
    enter(&c[5], 0);
    CHECK((r = first(&c[5], HUB_FAIL)) && r->code == HUB_E_HALLS_FULL);   /* (everyone in the hall moved within the minute) */
    CHECK(connect_c(&c[6]) == HUB_ERROR && c[6].err == HUB_E_FULL);
    for (k = 0; k < 61; k++) {   /* now c2 stands too, and c5 waits without a hall */
        for (i = 0; i < 5; i++) if (i != 3) pose(&c[i], hub_hall_spawns[i == 4 ? 3 : i].x + (i != 2 ? k & 1 : 0), 0, hub_hall_spawns[i == 4 ? 3 : i].z);
        step(1000);
    }
    clear(&c[2]);
    clear(&c[5]);
    c[6].nonce++;
    CHECK(connect_c(&c[6]) == HUB_WELCOME);   /* a new session: c2, idle longest, gave way */
    CHECK((r = first(&c[2], HUB_BYE)) && r->reason == HUB_B_TIMEOUT && !first(&c[5], HUB_BYE));
    c[2].live = 0;
    c[2].nonce++;
    CHECK(connect_c(&c[2]) == HUB_ERROR && c[2].err == HUB_E_FULL);   /* c2's game comes back at once: it pushes nobody out in turn */
    CHECK(!first(&c[5], HUB_BYE) && hub_stats()->sessions == 5);
    CHECK(connect_c(&c[7]) == HUB_WELCOME);   /* (another newcomer does: c5, idle without a hall) */
    CHECK((r = first(&c[5], HUB_BYE)) && r->reason == HUB_B_TIMEOUT);
    c[5].live = 0;
    CHECK(hub_stats()->sessions == 5 && hub_stats()->players_in_halls == 3);

    /* invites: three identities of one address share twice proposals_per_min; another address has its own */
    cf = base();
    cf.proposals_per_min = 6; cf.pending_per_target = 32;
    start(&cf);
    mkclient(&v, 240, 9700, "Target");
    mkclient(&o, 242, 9700, "Other");
    CHECK(connect_c(&v) == HUB_WELCOME && connect_c(&o) == HUB_WELCOME);
    for (k = 0; k < 3; k++) {
        mkclient(&x[k], 241, 9700 + k, "Again");
        CHECK(connect_c(&x[k]) == HUB_WELCOME);
        for (i = 0; i < 6; i++) {
            memset(&m, 0, sizeof(m));
            m.type = HUB_PROPOSE; m.cid = (uint32_t)(100 + 10 * k + i); m.kind = HUB_K_INVITE; memcpy(m.id, v.card.id, 16);
            csend(&x[k], &m);
        }
    }
    CHECK(rate_fails(&x[0]) == 0 && rate_fails(&x[1]) == 0 && rate_fails(&x[2]) == 6);
    CHECK(count(&v, HUB_PROPOSAL_IN) == 2);
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSE; m.cid = 200; m.kind = HUB_K_INVITE; memcpy(m.id, v.card.id, 16);
    csend(&o, &m);
    CHECK(rate_fails(&o) == 0 && count(&v, HUB_PROPOSAL_IN) == 3);
    CHECK(amp_bad == 0);
}

int hub_server_tests(void)   /* (stdout unbuffered: FAIL lines survive a crash) */
{
    FILE* nul = fopen("/dev/null", "w");
    hub_log = nul;
    setvbuf(stdout, NULL, _IONBF, 0);
    test_handshake();
    test_halls();
    test_hall_policy();
    test_poses();
    test_list();
    test_proposals();
    test_moderation();
    test_budgets();
    test_paths();
    test_hello_slots();
    test_handoff_burst();
    test_full_queue();
    test_models();
    test_fairness();
    test_config();
    test_log();
    hub_log = nul;
    hub_free();
    fclose(nul);
    hub_log = NULL;
    return fails;
}
