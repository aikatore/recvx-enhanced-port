/* The hub client (pc/src/net/hub_client.c) on a fake network and clock: deterministic.
     test_hub_client           ctest hub_client: handshake, loss, reorder, duplicates, a hub restart, NAT
                               rebinding, a stale session and cookie, version mismatch, hostile server values
     test_hub_client handoff   ctest hub_handoff: two clients, join request and invite end to end, a hub that
                               tampers with the blob, swaps a card or replays an old handoff
   The honest paths (basic, loss/reorder, a hub restart, NAT rebinding, join request, invite) run
   against M1a's real server core (pc/hub/hub_server.c) on the same fake network: client and
   server agree on the wire. The hostile cases play the hub with a small in-test server built on
   hub_proto.c (docs/HUB.md 3), so a test can make it lie. */
#include "../src/net/hub_client.h"
#include "../src/net/rdv_proto.h"
#include "../src/net/coop_proto.h"
#include "../src/net/hub_hall.h"
#include "../hub/hub_server.h"
#include "monocypher.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---------------------------------------------------------------- the fake platform */
static uint64_t clk = 100000;
static int quiet = 1, saves;
void host_log(const char* fmt, ...) { va_list a; if (quiet) return; va_start(a, fmt); vprintf(fmt, a); va_end(a); }
void settings_save_later(void) { saves++; }
uint32_t net_ms(void) { return (uint32_t)clk; }
int net_open(int port) { (void)port; return 1; }
int net_local_port(void) { return 40000; }
int net_recv(NetAddr* from, void* buf, int cap) { (void)from; (void)buf; (void)cap; return -1; }
int net_numeric_host(const char* s) { return strspn(s, "0123456789.") == strlen(s); }
int net_resolve(const char* host, int port, NetAddr* out)
{
    unsigned a, b, c, d;
    if (sscanf(host, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    out->ip = htonl(a << 24 | b << 16 | c << 8 | d);
    out->port = htons((uint16_t)port);
    return 1;
}
struct NetResolve { int state; NetAddr a; };
static struct NetResolve dns_job;
NetResolve* net_resolve_start(const char* host, int port) { (void)host; dns_job.state = 1; net_resolve("10.0.0.1", port, &dns_job.a); return &dns_job; }
int net_resolve_poll(NetResolve* r, NetAddr* out) { if (r->state > 0) *out = r->a; return r->state; }
void net_resolve_cancel(NetResolve* r) { (void)r; }

static NetAddr na(uint32_t ip, int port) { NetAddr a; a.ip = htonl(ip); a.port = htons((uint16_t)port); return a; }
static int same(const NetAddr* a, const NetAddr* b) { return a->ip == b->ip && a->port == b->port; }

/* Each test client talks to the hub at its own address (SRV[i], all the same fake hub), so the fake
   network knows who sent a datagram; the client's own address is CLI[i] (NAT rebinding: changed). */
#define NCLI 3                          /* (the privacy test's three; the others use ncli 2) */
static int ncli = 2;
static uint32_t cli_ip0 = 0xC0A80001;   /* the first client's address (the next ones follow) */
static NetAddr SRV[NCLI], CLI[NCLI];
static HubCli* cli[NCLI];

typedef struct { NetAddr from, to; uint8_t b[HUB_DGRAM_MAX]; int n; uint64_t at; } Pkt;
static Pkt q[4096];
static int nq;
static int loss_pct, dup_pct, reorder;   /* impairments of the network */
static uint32_t rnd = 12345;
static uint32_t prng(void) { rnd = rnd * 1103515245 + 12345; return rnd >> 8; }
static Pkt wire[20000];             /* every datagram that crossed the wire (wire_seen: what the hub could read) */
static int nwire;

static void enqueue(const NetAddr* from, const NetAddr* to, const void* b, int n)
{
    int copies = 1;
    if (nwire < 20000) { wire[nwire].from = *from; wire[nwire].to = *to; memcpy(wire[nwire].b, b, n); wire[nwire].n = n; nwire++; }
    if (loss_pct && (int)(prng() % 100) < loss_pct) return;
    if (dup_pct && (int)(prng() % 100) < dup_pct) copies = 2;
    while (copies-- && nq < 4096) {
        Pkt* p = &q[nq++];
        p->from = *from; p->to = *to; memcpy(p->b, b, n); p->n = n;
        p->at = clk + (reorder ? prng() % 120 : 0);   /* (reorder: up to 120 ms of random delay each) */
    }
}
static int wire_seen(const void* needle, int len)
{
    for (int i = 0; i < nwire; i++)
        for (int k = 0; k + len <= wire[i].n; k++) if (!memcmp(wire[i].b + k, needle, len)) return 1;
    return 0;
}

int net_send(const NetAddr* to, const void* buf, int len)
{
    for (int i = 0; i < ncli; i++) if (same(to, &SRV[i])) { enqueue(&CLI[i], to, buf, len); return 1; }
    return 0;
}

/* ---------------------------------------------------------------- the fake hub */
typedef struct { int used; uint32_t rseq; uint64_t t; HubMsg m; } SRq;
typedef struct {
    int used, via;                      /* via: which SRV the client talks to */
    NetAddr addr;
    uint32_t sid;
    HubKeys k;
    uint8_t epk[32];                    /* the client's eph key (a repeated AUTH: the same WELCOME) */
    HubCard card;
    char name[HUB_NAME_LEN];
    uint16_t coop_ver;
    uint64_t tx_ctr, rx_top, rx_win;
    uint32_t tx_rseq, rx_ack, rx_bits;
    SRq rq[32];
    int hall, slot, posed;
    HubPose pose;
    HubPublish pub;
    uint32_t game_id;
    uint64_t t_rx;
} Ses;
typedef struct { int used; uint32_t pid, cid; int kind, from, to, state; } SProp;   /* from/to: session indices; state 1 accepted */
static struct {
    uint8_t ssk[32], spk[32], esk[32], epk[32], secret[32];
    Ses s[8];
    SProp p[8];
    uint32_t next_pid, next_game;
    uint64_t t_poses;
    /* how it lies */
    int freeze_poses;                   /* POSE no longer taken (a ghost's poses lost) */
    int welcome_other_id, welcome_pph, err_version, err_cookie_once, ignore_all, mute_auth;
    int swap_card, tamper_blob, replay_blob;
    int closed_first;                   /* an accepted proposal's CLOSED reaches the proposer before its RESULT */
    uint8_t old_blob[HUB_BLOB_LEN];
    int have_old;
    uint32_t old_pid;
    int sessions_made, auths, enters, publishes, proposals, handoffs;
} H;

static void fake_init(void)
{
    memset(&H, 0, sizeof(H));
    rdv_random(H.ssk, 32); crypto_x25519_public_key(H.spk, H.ssk);
    rdv_random(H.esk, 32); crypto_x25519_public_key(H.epk, H.esk);
    rdv_random(H.secret, 32);
    H.welcome_pph = 32;
}
static void fake_restart(void)   /* a restart: new secret and eph key, no sessions; the static key stays */
{
    uint8_t ssk[32];
    memcpy(ssk, H.ssk, 32);
    fake_init();
    memcpy(H.ssk, ssk, 32);
    crypto_x25519_public_key(H.spk, H.ssk);
}

static void cookie_of(const NetAddr* a, uint8_t out[16])
{
    crypto_blake2b_keyed(out, 16, H.secret, 32, (const uint8_t*)a, sizeof(*a));
}

static void srv_raw(int via, const NetAddr* to, const uint8_t* b, int n) { if (n > 0) enqueue(&SRV[via], to, b, n); }

static void srv_sealed(Ses* s, HubMsg* m, uint32_t rseq)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal k = { s->k.sc, s->sid, ++s->tx_ctr, 1 };
    m->rseq = rseq;
    m->ack = s->rx_ack;
    m->ack_bits = s->rx_bits;
    srv_raw(s->via, &s->addr, b, hub_build(b, sizeof(b), m, &k));
}
static void srv_rel(Ses* s, HubMsg* m)
{
    for (int i = 0; i < 32; i++)
        if (!s->rq[i].used) {
            s->rq[i].used = 1; s->rq[i].rseq = ++s->tx_rseq; s->rq[i].t = clk; s->rq[i].m = *m;
            srv_sealed(s, &s->rq[i].m, s->rq[i].rseq);
            return;
        }
}
static void mk(HubMsg* m, int type) { memset(m, 0, sizeof(*m)); m->type = type; }

static void srv_error(int via, const NetAddr* to, int code, uint32_t nonce, int version)
{
    uint8_t b[HUB_ERROR_LEN];
    HubMsg m;
    int n;
    mk(&m, HUB_ERROR);
    m.code = (uint16_t)code;
    m.nonce = nonce;
    n = hub_build(b, sizeof(b), &m, NULL);
    if (version) { b[10] = (uint8_t)version; b[11] = 0; }   /* (the server's HUB_VERSION in the frozen layout) */
    srv_raw(via, to, b, n);
}

static int ses_of(const Ses* s) { return (int)(s - H.s); }

static void roster_to(Ses* to, Ses* who, int op)
{
    HubMsg m;
    mk(&m, HUB_ROSTER);
    m.n = 1;
    m.e.roster[0].slot = (uint8_t)who->slot;
    m.e.roster[0].op = (uint8_t)op;
    m.e.roster[0].coop_ver = who->coop_ver;
    memcpy(m.e.roster[0].id, who->card.id, 16);
    if (op == HUB_RO_SET) memcpy(m.e.roster[0].name, who->name, HUB_NAME_LEN);
    srv_rel(to, &m);
}

static SProp* prop_of(uint32_t pid) { for (int i = 0; i < 8; i++) if (H.p[i].used && H.p[i].pid == pid) return &H.p[i]; return NULL; }

static void on_client(Ses* s, HubMsg* m)
{
    HubMsg r;
    switch (m->type) {
    case HUB_ENTER: {
        int slot = 0;
        H.enters++;
        for (int i = 0; i < 8; i++) if (&H.s[i] != s && H.s[i].used && H.s[i].hall && H.s[i].slot == slot) { slot++; i = -1; }
        s->hall = 1; s->slot = slot; s->posed = 0;
        mk(&r, HUB_INSTANCE); r.hall = 1; r.slot = (uint8_t)slot; r.count = 1; r.hall_rev = HUB_HALL_REV;
        srv_rel(s, &r);
        for (int i = 0; i < 8; i++)
            if (H.s[i].used && H.s[i].hall) { roster_to(s, &H.s[i], HUB_RO_SET); if (&H.s[i] != s) roster_to(&H.s[i], s, HUB_RO_SET); }
        break;
    }
    case HUB_LEAVE:
        for (int i = 0; i < 8; i++) if (H.s[i].used && H.s[i].hall && &H.s[i] != s) roster_to(&H.s[i], s, HUB_RO_REMOVED);
        s->hall = 0;
        break;
    case HUB_POSE: if (!H.freeze_poses) { s->pose = m->pose; s->posed = 1; } break;
    case HUB_PUBLISH:
        H.publishes++;
        s->pub = m->pub;
        if (!s->game_id) s->game_id = ++H.next_game;
        mk(&r, HUB_PUBLISHED); r.game_id = s->game_id;
        srv_rel(s, &r);
        break;
    case HUB_UNPUBLISH: s->game_id = 0; break;
    case HUB_HALLS_REQ:
        mk(&r, HUB_HALLS); r.n = 1; r.halls = 8; r.capacity = 32; r.e.hall_list[0].hall = 1; r.e.hall_list[0].count = 2;
        srv_sealed(s, &r, 0);
        break;
    case HUB_LIST_REQ: {
        mk(&r, HUB_LIST); r.req = m->req; r.pages = 1;
        for (int i = 0; i < 8; i++)
            if (H.s[i].used && H.s[i].game_id && &H.s[i] != s) {
                HubGame* g = &r.e.games[r.n++];
                g->game_id = H.s[i].game_id; memcpy(g->host, H.s[i].card.id, 16); memcpy(g->name, H.s[i].name, HUB_NAME_LEN);
                g->coop_ver = H.s[i].pub.coop_ver; g->rdv_ver = H.s[i].pub.rdv_ver; memcpy(g->build, H.s[i].pub.build, HUB_BUILD_LEN);
                g->setup = H.s[i].pub.setup; g->used = H.s[i].pub.used; g->max = H.s[i].pub.max;
            }
        r.total = (uint16_t)r.n;
        srv_sealed(s, &r, 0);
        break;
    }
    case HUB_PROPOSE: {
        int to = -1;
        SProp* p = NULL;
        H.proposals++;
        for (int i = 0; i < 8; i++)
            if (H.s[i].used && &H.s[i] != s &&
                ((m->kind == HUB_K_JOIN && H.s[i].game_id == m->game_id) || (m->kind == HUB_K_INVITE && !memcmp(H.s[i].card.id, m->id, 16)))) to = i;
        for (int i = 0; i < 8 && !p; i++) if (!H.p[i].used) p = &H.p[i];
        if (to < 0 || !p) { mk(&r, HUB_FAIL); r.code = HUB_E_NO_GAME; r.detail = m->cid; srv_sealed(s, &r, 0); break; }
        p->used = 1; p->pid = ++H.next_pid + 0x1000; p->cid = m->cid; p->kind = m->kind; p->from = ses_of(s); p->to = to; p->state = 0;
        mk(&r, HUB_PROPOSAL_IN); r.pid = p->pid; r.kind = m->kind; memcpy(r.name, s->name, HUB_NAME_LEN); r.card = s->card;
        srv_rel(&H.s[to], &r);
        break;
    }
    case HUB_REPLY: {
        SProp* p = prop_of(m->pid);
        Ses* from;
        if (!p || p->to != ses_of(s) || p->state) break;
        from = &H.s[p->from];
        mk(&r, HUB_RESULT); r.cid = p->cid; r.pid = p->pid; r.answer = m->answer == HUB_A_ACCEPT ? HUB_A_ACCEPT : HUB_A_DECLINE;
        if (r.answer == HUB_A_ACCEPT) {
            r.card = s->card;
            if (H.swap_card) {   /* the hub's own card for the target: a valid card, but not the target's ID */
                uint8_t seed[32], sk[64], ipk[32], hpk[32];
                rdv_random(seed, 32); hub_identity(seed, sk, ipk); rdv_random(hpk, 32);
                hub_card_make(&r.card, sk, ipk, hpk);
            }
            p->state = 1;
            if (H.closed_first) {   /* (the RESULT lost and resent after the host left: CLOSED GONE first) */
                HubMsg x;
                mk(&x, HUB_CLOSED); x.pid = p->pid; x.answer = HUB_A_GONE;
                srv_rel(from, &x);
                p->used = 0;
            }
        } else p->used = 0;
        srv_rel(from, &r);
        break;
    }
    case HUB_CANCEL:
        for (int i = 0; i < 8; i++)
            if (H.p[i].used && H.p[i].from == ses_of(s) && H.p[i].cid == m->cid) {
                mk(&r, HUB_CLOSED); r.pid = H.p[i].pid; r.answer = HUB_A_CANCELLED;
                srv_rel(&H.s[H.p[i].to], &r);
                H.p[i].used = 0;
            }
        break;
    case HUB_HANDOFF: {
        SProp* p = prop_of(m->pid);
        int host, guest;
        if (!p || !p->state) break;
        host = p->kind == HUB_K_JOIN ? p->to : p->from;
        guest = p->kind == HUB_K_JOIN ? p->from : p->to;
        if (ses_of(s) != host) break;
        H.handoffs++;
        mk(&r, HUB_HANDOFF_IN); r.pid = p->pid; memcpy(r.blob, m->blob, HUB_BLOB_LEN);
        if (H.tamper_blob) r.blob[40] ^= 1;
        if (H.replay_blob && H.have_old) { memcpy(r.blob, H.old_blob, HUB_BLOB_LEN); }
        memcpy(H.old_blob, m->blob, HUB_BLOB_LEN); H.have_old = 1; H.old_pid = p->pid;
        srv_rel(&H.s[guest], &r);
        break;
    }
    }
}

static void srv_input(int via, const NetAddr* from, const uint8_t* b, int n)
{
    static HubMsg m;
    int t;
    if (H.ignore_all) return;
    t = hub_parse(b, n, &m, NULL);
    if (t == HUB_HELLO || (t == HUB_BAD_VERSION && n == HUB_HELLO_LEN)) {
        uint8_t o[HUB_CHALLENGE_LEN];
        HubMsg c;
        if (H.err_version || t == HUB_BAD_VERSION) { srv_error(via, from, HUB_E_VERSION, m.nonce, 2); return; }
        mk(&c, HUB_CHALLENGE);
        c.nonce = m.nonce;
        cookie_of(from, c.cookie);
        memcpy(c.epk, H.epk, 32);
        memcpy(c.spk, H.spk, 32);
        srv_raw(via, from, o, hub_build(o, sizeof(o), &c, NULL));
        return;
    }
    if (t == HUB_AUTH) {
        uint8_t ck[16], o[HUB_DGRAM_MAX];
        HubKeys k;
        HubSeal ks;
        Ses* s = NULL;
        HubMsg w;
        H.auths++;
        if (H.mute_auth) return;
        cookie_of(from, ck);
        if (H.err_cookie_once || crypto_verify16(ck, m.cookie)) { H.err_cookie_once = 0; srv_error(via, from, HUB_E_COOKIE, 0, 0); return; }
        if (!hub_server_keys(&k, H.ssk, H.spk, H.esk, H.epk, m.epk, m.cookie)) return;
        ks.key = k.cs; ks.sid = 0; ks.ctr = 0; ks.dir = 0;
        if (hub_parse(b, n, &m, &ks) != HUB_AUTH || !hub_auth_check(&m, H.epk, H.spk) || !hub_name_ok(m.auth.name)) return;
        for (int i = 0; i < 8; i++) if (H.s[i].used && !memcmp(H.s[i].epk, m.epk, 32)) s = &H.s[i];   /* (a repeat: the same WELCOME) */
        if (!s) {
            for (int i = 0; i < 8 && !s; i++) if (!H.s[i].used) s = &H.s[i];
            if (!s) return;
            memset(s, 0, sizeof(*s));
            s->used = 1; s->via = via; s->addr = *from; s->k = k; memcpy(s->epk, m.epk, 32);
            rdv_random(&s->sid, 4); s->sid |= 1;
            memcpy(s->card.ipk, m.auth.ipk, 32); memcpy(s->card.hpk, m.auth.hpk, 32); memcpy(s->card.sig, m.auth.card_sig, 64);
            hub_id_of(m.auth.ipk, s->card.id);
            memcpy(s->name, m.auth.name, HUB_NAME_LEN);
            s->coop_ver = m.auth.coop_ver;
            H.sessions_made++;
        }
        s->t_rx = clk;
        mk(&w, HUB_WELCOME);
        memcpy(w.id, s->card.id, 16);
        if (H.welcome_other_id) w.id[0] ^= 1;
        strcpy(w.build, "test");
        w.pose_hz = 15; w.poses_hz = 15; w.ghosts_k = 16; w.players_per_hall = (uint8_t)H.welcome_pph;
        ks.key = s->k.sc; ks.sid = s->sid; ks.ctr = 0; ks.dir = 1;
        srv_raw(via, from, o, hub_build(o, sizeof(o), &w, &ks));
        return;
    }
    if (t < 16 || !m.sealed_only) return;
    for (int i = 0; i < 8; i++) {
        Ses* s = &H.s[i];
        HubSeal ks;
        if (!s->used || s->sid != m.sid) continue;
        ks.key = s->k.cs; ks.sid = 0; ks.ctr = 0; ks.dir = 0;
        if (hub_parse(b, n, &m, &ks) < 16 || rdv_replayed(s->rx_top, s->rx_win, m.ctr)) return;
        rdv_replay_mark(&s->rx_top, &s->rx_win, m.ctr);
        s->addr = *from;   /* (NAT rebinding: a valid frame from a new address moves the session there) */
        s->via = via;
        s->t_rx = clk;
        for (int j = 0; j < 32; j++) {   /* acknowledgements */
            int32_t d = (int32_t)(s->rq[j].rseq - m.ack);
            if (s->rq[j].used && (d <= 0 || (d >= 2 && d <= 33 && (m.ack_bits >> (d - 2) & 1)))) s->rq[j].used = 0;
        }
        if (m.rseq) {
            int32_t d = (int32_t)(m.rseq - s->rx_ack);
            if (d <= 0 || d > 33) return;
            if (d >= 2) { if (s->rx_bits >> (d - 2) & 1) return; s->rx_bits |= 1u << (d - 2); }
            else { s->rx_ack++; while (s->rx_bits & 1) { s->rx_ack++; s->rx_bits >>= 1; } s->rx_bits >>= 1; }
        }
        if (m.type == HUB_KEEPALIVE && !m.rseq) {   /* answered: the acknowledgements and the round trip */
            HubMsg r;
            mk(&r, HUB_KEEPALIVE); r.time = (uint32_t)clk; r.echo = m.time;
            srv_sealed(s, &r, 0);
        }
        on_client(s, &m);
        return;
    }
    srv_error(via, from, HUB_E_SESSION, 0, 0);   /* (an unknown session: the hub restarted) */
}

static void srv_tick(void)
{
    for (int i = 0; i < 8; i++) {
        Ses* s = &H.s[i];
        if (!s->used) continue;
        for (int j = 0; j < 32; j++) if (s->rq[j].used && clk - s->rq[j].t >= 200) { s->rq[j].t = clk; srv_sealed(s, &s->rq[j].m, s->rq[j].rseq); }
    }
    if (clk - H.t_poses >= 66) {   /* POSES at 15 Hz to everyone in the hall */
        H.t_poses = clk;
        for (int i = 0; i < 8; i++) {
            HubMsg m;
            if (!H.s[i].used || !H.s[i].hall) continue;
            mk(&m, HUB_POSES); m.time = (uint32_t)clk;
            for (int j = 0; j < 8; j++)
                if (j != i && H.s[j].used && H.s[j].hall && H.s[j].posed) { m.e.poses[m.n].slot = (uint8_t)H.s[j].slot; m.e.poses[m.n].pose = H.s[j].pose; m.n++; }
            srv_sealed(&H.s[i], &m, 0);
        }
    }
}

/* ---------------------------------------------------------------- the real hub (pc/hub core) */
static int real;   /* set by a test before setup(): the honest tests talk to the real core */
static void real_send(const RdvAddr* to, const uint8_t* b, int n)
{
    NetAddr a;
    memcpy(&a.ip, to->ip, 4);
    a.port = htons(to->port);
    srv_raw(to->via, &a, b, n);
}
static int real_halls = 8, real_fill = 24;   /* (t_reenter: other halls before and after a restart) */
static void real_start(void)   /* (again: a restart, the same static key) */
{
    static const uint8_t key[1][32] = { { 5, 4, 3 } };
    HubConfig c;
    hub_defaults(&c);
    c.max_players = 64; c.sessions_per_ip = 64; c.hello_per_sec = 1000; c.decline_cooldown = 0;
    c.halls = real_halls; c.hall_fill = real_fill;
    hub_proc.started_at = 1.8e9;
    hub_proc.start_ms = clk;
    CHECK(hub_init(&c, key, 1, real_send, clk));
}
static void real_input(int via, const NetAddr* from, const uint8_t* b, int n)
{
    RdvAddr a;
    memset(&a, 0, sizeof(a));
    a.fam = 4;
    memcpy(a.ip, &from->ip, 4);
    a.port = ntohs(from->port);
    a.via = (uint8_t)via;
    hub_input(&a, b, n, clk);
}
/* the counters the honest tests read, from whichever hub runs */
static unsigned made(void) { return real ? (unsigned)hub_stats()->sessions_total : (unsigned)H.sessions_made; }
static unsigned publishes(void) { return real ? (unsigned)hub_stats()->published_total : (unsigned)H.publishes; }
static unsigned entered(void) { return real ? hub_stats()->players_in_halls : (unsigned)H.enters; }

/* ---------------------------------------------------------------- driving */
static void collect(void);
static int nev[NCLI];
static void deliver(void)
{
    int k = 0;
    Pkt now[4096];
    int nn = 0;
    for (int i = 0; i < nq; i++) if (q[i].at <= clk) now[nn++] = q[i]; else q[k++] = q[i];
    nq = k;
    if (reorder) for (int i = nn - 1; i > 0; i--) { int j = prng() % (i + 1); Pkt t = now[i]; now[i] = now[j]; now[j] = t; }
    for (int i = 0; i < nn; i++) {
        Pkt* p = &now[i];
        int c;
        for (c = 0; c < ncli; c++) if (same(&p->to, &SRV[c])) { if (real) real_input(c, &p->from, p->b, p->n); else srv_input(c, &p->from, p->b, p->n); break; }
        if (c < ncli) continue;
        for (c = 0; c < ncli; c++)
            if (same(&p->to, &CLI[c])) { HubCli* o = hubc_select(cli[c]); hubc_input(&p->from, p->b, p->n); hubc_select(o); break; }
    }
}

static void run(int ms)   /* time passes, frame by frame (16 ms) */
{
    for (uint64_t end = clk + ms; clk < end;) {
        clk += 16;
        for (int c = 0; c < ncli; c++) if (cli[c]) { HubCli* o = hubc_select(cli[c]); hubc_tick(clk); hubc_select(o); }
        hub_fake_tick(clk);
        if (real) hub_tick(clk); else srv_tick();
        deliver();
        deliver();
        collect();
    }
}

static void use(int c) { hubc_select(cli[c]); }

static void setup(void)
{
    char addr[32];
    for (int c = 0; c < ncli; c++) {
        if (cli[c]) hubc_free(cli[c]);
        cli[c] = hubc_new();
        SRV[c] = na(0x0A000001, 48400 + c);
        CLI[c] = na(cli_ip0 + c, 50000 + c);
    }
    nq = nwire = 0;
    memset(nev, 0, sizeof(nev));
    loss_pct = dup_pct = reorder = 0;
    g_hub.n_known = 0;   /* (every test a new install: no hub's key remembered, the fake hub draws a new one) */
    fake_init();
    if (real) real_start();
    for (int c = 0; c < ncli; c++) {
        uint8_t seed[32];
        char nm[16];
        use(c);
        rdv_random(seed, 32);
        hubc_test_seed(seed);
        snprintf(nm, sizeof(nm), c == 2 ? "Cid" : c ? "Bob" : "Ann");
        hubc_self(nm, 0x12, 0, "0.9.3");
        snprintf(addr, sizeof(addr), "10.0.0.1:%d", 48400 + c);
        CHECK(hubc_connect(addr, 0) == 0);
    }
    hubc_select(NULL);
}

/* the clients' events, kept here until a test takes them: drain = how many of `type` (the last one into out), taken out */
static HubEvent evlog[NCLI][256];
static void collect(void)
{
    for (int c = 0; c < ncli; c++) {
        HubCli* o = hubc_select(cli[c]);
        HubEvent e;
        while (hubc_event(&e)) if (nev[c] < 256) evlog[c][nev[c]++] = e;
        hubc_select(o);
    }
}
static int drain(int c, int type, HubEvent* out)
{
    int n = 0, k = 0;
    collect();
    for (int i = 0; i < nev[c]; i++)
        if (evlog[c][i].type == type) { n++; if (out) *out = evlog[c][i]; }
        else evlog[c][k++] = evlog[c][i];
    nev[c] = k;
    return n;
}

static HubPose pose_at(float x, float z, int seq)
{
    HubPose p;
    memset(&p, 0, sizeof(p));
    p.x = (int16_t)(x * 16); p.z = (int16_t)(z * 16); p.seq = (uint16_t)seq; p.motion = 3; p.frame = (uint16_t)(seq * 16);
    return p;
}

/* ---------------------------------------------------------------- hub_client */
static void t_basic(void)
{
    HubGhostView g[8];
    HubRosterView r[8];
    HubHallView hv[8];
    real = 1;
    setup();
    run(300);
    use(0); CHECK(hubc_state() == HUBC_READY);
    use(1); CHECK(hubc_state() == HUBC_READY);
    CHECK(made() == 2);
    for (int c = 0; c < 2; c++) { use(c); hubc_enter(HUB_HALL_AUTO, NULL); }
    run(300);
    use(0); CHECK(hubc_state() == HUBC_IN_HALL && hubc_hall() == 1);
    CHECK(hubc_roster(r, 8) == 2);
    CHECK(drain(0, HUBE_INSTANCE, NULL) == 1);
    /* B walks along x at 15 units a second from spawn point 0 (the hub checks the first pose there); A sees it
       interpolated, a little behind */
    for (int i = 0; i < 60; i++) { use(1); { HubPose p = pose_at(hub_hall_spawns[0].x + i, hub_hall_spawns[0].z, i + 1); hubc_pose(&p); } run(66); }
    use(0);
    CHECK(hubc_ghosts(g, 8, clk) == 1);
    CHECK(g[0].x > hub_hall_spawns[0].x + 50 && g[0].x < hub_hall_spawns[0].x + 60);   /* (now - delay: 100..250 ms behind the newest) */
    CHECK(g[0].motion == 3 && !strcmp(g[0].name, "Bob"));
    /* halls */
    use(0); hubc_halls_req(); run(100);
    CHECK(hubc_halls(hv, 8) == 5 && hv[0].hall == 1 && hv[0].count == 2 && hv[4].hall == 5 && !hv[4].count);   /* (halls_min: 5 open) */
    /* a locally hidden player is not drawn */
    use(1); { uint8_t id[16]; HubRosterView rv[2]; use(0); hubc_roster(rv, 2); memcpy(id, rv[rv[0].slot == 0 ? 1 : 0].id, 16);
        hub_set_mark(id, HUB_MARK_HIDE, 1); CHECK(hubc_ghosts(g, 8, clk) == 0); hub_set_mark(id, HUB_MARK_HIDE, 0); CHECK(hubc_ghosts(g, 8, clk) == 1); }
    /* leaving: B goes out of A's roster */
    use(1); hubc_leave(); run(400);
    use(0); CHECK(hubc_roster(r, 8) == 1);
    hubc_select(NULL);
}

/* loss, duplicates, reorder: reliable messages arrive exactly once, the session lives */
static void t_impaired(void)
{
    HubPublish p;
    real = 1;
    setup();
    loss_pct = 30; dup_pct = 30; reorder = 1;
    run(3000);
    use(0); CHECK(hubc_state() == HUBC_READY);
    memset(&p, 0, sizeof(p)); p.used = 1; p.max = 2;
    CHECK(hubc_publish(&p));
    hubc_enter(HUB_HALL_AUTO, NULL);
    run(5000);
    CHECK(hubc_state() == HUBC_IN_HALL);
    CHECK(publishes() == 1 && entered() >= 1);
    CHECK(drain(0, HUBE_PUBLISHED, NULL) == 1);   /* (once, whatever the copies) */
    CHECK(drain(0, HUBE_INSTANCE, NULL) == 1);
    loss_pct = dup_pct = reorder = 0;
    run(1000);
    CHECK(made() == 2);   /* (no reconnect was needed) */
    hubc_select(NULL);
}

static void t_restart(void)
{
    HubPublish p;
    HubEvent e;
    real = 1;
    setup();
    run(300);
    use(0);
    memset(&p, 0, sizeof(p)); p.used = 1; p.max = 2;
    hubc_publish(&p);
    hubc_enter(HUB_HALL_AUTO, NULL);
    use(1); hubc_enter(HUB_HALL_AUTO, NULL);
    run(300);
    use(1); { uint8_t id[16]; HubRosterView rv[2]; hubc_roster(rv, 2); memcpy(id, rv[rv[0].slot == 1 ? 1 : 0].id, 16); CHECK(hubc_invite(id) != 0); }
    run(100);
    drain(0, HUBE_PUBLISHED, NULL);
    if (real) { hub_free(); real_start(); } else fake_restart();
    {
        uint64_t t0 = clk;
        while (clk - t0 < 3000) { run(16); use(0); if (hubc_state() == HUBC_IN_HALL && entered()) break; }
        CHECK(clk - t0 <= 2500);   /* back within ~2 s (HUB.md 2.5: SUSPECT_MS + a handshake) */
    }
    run(500);
    use(0); CHECK(hubc_state() == HUBC_IN_HALL);
    CHECK(publishes() == 1);   /* PUBLISH again on the new hub */
    CHECK(drain(0, HUBE_RECONNECTED, NULL) == 1);
    CHECK(drain(1, HUBE_CLOSED, &e) == 1 && e.answer == HUB_A_SERVER);   /* B's open invite ended */
    hubc_select(NULL);
}

/* a hub stopped by SIGTERM (a systemd restart, an update): BYE B_SHUTDOWN to everyone, a new hub. The clients come back
   by themselves, as after a crash (HUB.md 2.5). Before, that BYE ended the client for good: every player stood in an
   empty hub ("The hub server ended the connection.") until they left it. A BYE for a session the hub ended (B_TIMEOUT)
   reconnects as well; B_NORMAL (replaced by a newer session of the same ID), B_KICKED, B_BANNED do not */
static void t_restart_term(void)
{
    real = 1;
    setup();
    run(300);
    for (int c = 0; c < 2; c++) { use(c); hubc_enter(HUB_HALL_AUTO, NULL); }
    run(300);
    hub_shutdown(0, clk);
    deliver();
    hub_free();
    real_start();
    {
        uint64_t t0 = clk;
        while (clk - t0 < 3000) { run(16); use(0); if (hubc_state() == HUBC_IN_HALL && entered()) break; }
        CHECK(clk - t0 <= 2500);
    }
    run(500);
    for (int c = 0; c < 2; c++) { use(c); CHECK(hubc_state() == HUBC_IN_HALL); }
    /* a kick ends it */
    {
        char o[256], hex[33] = "";
        HubRosterView rv[4];
        int n;
        use(1); n = hubc_roster(rv, 4);
        for (int i = 0; i < n; i++) if (!strcmp(rv[i].name, "Ann")) hub_id_hex(rv[i].id, hex);
        CHECK(hex[0]);
        snprintf(o, sizeof(o), "kick %s", hex);
        hub_oper(o, o, sizeof(o), clk);
        run(1000);
        use(0); CHECK(hubc_state() == HUBC_FAILED);
    }
    hubc_select(NULL);
}

/* a hub restart whose new configuration has fewer halls: the player whose hall is gone is placed automatically
   (its re-ENTER of the old number gets HALL_FULL; HUB.md 2.5) */
static void t_reenter(void)
{
    real = 1;
    real_halls = 2; real_fill = 1;   /* one per hall: A in hall 1, B in hall 2 */
    setup();
    run(300);
    use(0); hubc_enter(HUB_HALL_AUTO, NULL);
    run(200);
    use(1); hubc_enter(HUB_HALL_AUTO, NULL);
    run(300);
    use(0); CHECK(hubc_hall() == 1);
    use(1); CHECK(hubc_hall() == 2);
    real_halls = 1; real_fill = 24;
    hub_free();
    real_start();
    run(4000);
    use(0); CHECK(hubc_state() == HUBC_IN_HALL && hubc_hall() == 1);
    use(1); CHECK(hubc_state() == HUBC_IN_HALL && hubc_hall() == 1);
    CHECK(hub_stats()->players_in_halls == 2);
    real_halls = 8;
    hubc_select(NULL);
}

static void t_rebind(void)
{
    real = 1;
    setup();
    run(300);
    use(0); hubc_enter(HUB_HALL_AUTO, NULL);
    run(200);
    CLI[0] = na(0xC0A80063, 61000);   /* the NAT gave the client a new public address */
    run(2000);
    use(0); CHECK(hubc_state() == HUBC_IN_HALL);
    CHECK(made() == 2);   /* the same session (the core answered at the new address, or the client had given up) */
    hubc_select(NULL);
}

/* Bob's game at a frame of `step` ms for ms: a POSE handed at every frame (standing on spawn point 0), both clients
   and the hub ticked once a frame */
static void slow(int ms, int step)
{
    static int seq;
    for (uint64_t end = clk + ms; clk < end;) {
        HubPose p = pose_at(hub_hall_spawns[0].x, hub_hall_spawns[0].z, ++seq);
        clk += step;
        use(1); hubc_pose(&p); hubc_tick(clk);
        use(0); hubc_tick(clk);
        hubc_select(NULL);
        hub_tick(clk);
        deliver(); deliver(); collect();
    }
}
/* NAT rebinding (here: the game's socket changed, as after hosting) of a player in a hall whose game sends a POSE at
   every frame (15 frames a second or slower: a window in the background, a busy machine). The hub moves the session
   only on a KEEPALIVE echoing its probe; a client whose every frame went out as a POSE never sent one, so the session
   stayed at the old address and what the hub sent (an invite too) went there: "the invite did not land" */
static void t_rebind_posing(void)
{
    HubEvent e;
    HubRosterView rv[4];
    uint8_t bob[16];
    int n, step;
    for (step = 16; step <= 100; step += 21) {
        real = 1;
        setup();
        run(300);
        for (int c = 0; c < 2; c++) { use(c); hubc_enter(HUB_HALL_AUTO, NULL); }
        run(300);
        CLI[1] = na(0xC0A80001 + 1, 61001);   /* Bob's port changed */
        slow(1000, step);
        use(0); n = hubc_roster(rv, 4);
        for (int i = 0; i < n; i++) if (!strcmp(rv[i].name, "Bob")) memcpy(bob, rv[i].id, 16);
        CHECK(hubc_invite(bob) != 0);
        slow(1000, step);
        n = drain(1, HUBE_PROPOSAL, &e);
        if (n != 1) printf("FAIL rebind_posing: no invite with a frame of %d ms\n", step);
        CHECK(n == 1);
    }
    hubc_select(NULL);
}

static void t_stale(void)
{
    real = 0;
    /* a silent hub (it lost us without a word): reconnect after 10 s */
    setup();
    run(300);
    H.ignore_all = 1;
    run(10500);
    H.ignore_all = 0;
    run(1000);
    use(0); CHECK(hubc_state() == HUBC_READY);
    CHECK(H.sessions_made >= 3);
    /* a stale cookie: ERROR COOKIE, from the top */
    setup();
    H.err_cookie_once = 1;
    run(1500);
    use(0); CHECK(hubc_state() == HUBC_READY);
    /* a spoofed ERROR SESSION while the session lives: ignored (sealed frames keep coming) */
    setup();
    run(300);
    {
        int made = H.sessions_made;
        srv_error(0, &CLI[0], HUB_E_SESSION, 0, 0);
        run(3000);
        CHECK(H.sessions_made == made);
    }
    hubc_select(NULL);
}

static void t_version(void)
{
    uint32_t d;
    setup();
    H.err_version = 1;
    run(500);
    use(0);
    CHECK(hubc_state() == HUBC_FAILED && hubc_error(&d) == HUB_E_VERSION && hubc_hub_version() == 2);
    real = 0;
    /* no answer at all: "No reply" after 10 s */
    setup();
    H.ignore_all = 1;
    run(10500);
    use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUBC_E_NO_REPLY);
    hubc_select(NULL);
}

/* forged unauthenticated ERRORs (anyone on the path can send one from the hub's address): a single one ends neither a
   connect nor a session, the same code again REPEAT_MS later does; and an official hub's name in a build without pins
   refuses every key (fail closed) */
static void t_forged(void)
{
    real = 0;
    setup();
    H.mute_auth = 1;   /* (AUTH sent, no WELCOME: the client waits in CONNECTING) */
    run(300);
    srv_error(0, &CLI[0], HUB_E_BANNED, 0, 0);
    run(100);
    use(0); CHECK(hubc_state() == HUBC_CONNECTING);
    srv_error(0, &CLI[0], HUB_E_FULL, 0, 0);   /* (another code: counts from the start) */
    run(600);
    srv_error(0, &CLI[0], HUB_E_BANNED, 0, 0);
    run(100);
    use(0); CHECK(hubc_state() == HUBC_CONNECTING);
    run(500);
    srv_error(0, &CLI[0], HUB_E_BANNED, 0, 0);   /* the same again, later: the hub means it */
    run(100);
    use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUB_E_BANNED);
    /* ERROR SESSION while the hub is silent: one is not enough, a second one later is */
    setup();
    run(300);
    H.ignore_all = 1;
    srv_error(0, &CLI[0], HUB_E_SESSION, 0, 0);
    run(2500);
    use(0); CHECK(hubc_state() == HUBC_READY);
    srv_error(0, &CLI[0], HUB_E_SESSION, 0, 0);
    run(100);
    use(0); CHECK(hubc_state() == HUBC_CONNECTING);
    H.ignore_all = 0;
    run(1500);
    use(0); CHECK(hubc_state() == HUBC_READY);
    /* eu.cvxenhanced.de with the zero pins of this source tree: HUBC_E_KEY (the fake resolver: nothing leaves the test) */
    setup();
    use(0); CHECK(hubc_connect("eu.cvxenhanced.de", 48400) == 0);
    run(500);
    use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUBC_E_KEY);
    use(1); CHECK(hubc_state() == HUBC_READY);   /* (a custom hub: never pinned) */
    /* the same host written with a trailing dot or in capitals is the same host: pinned too */
    setup();
    use(0); CHECK(hubc_connect("EU.CVXenhanced.de.", 48400) == 0);
    use(1); CHECK(hubc_connect("us.cvxenhanced.de.:48401", 0) == 0);
    run(500);
    use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUBC_E_KEY);
    use(1); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUBC_E_KEY);
    /* a custom hub: the key of the first session is remembered (HUB.md 3.3). A restart with that key is the same hub;
       another key at that address is refused (detail 1) until the player takes the hub_key line out; another custom hub
       is not touched by it */
    {
        uint32_t d = 0;
        uint8_t first[32];
        setup();
        run(500);
        use(0); CHECK(hubc_state() == HUBC_READY);
        CHECK(g_hub.n_known == ncli && !strcmp(g_hub.known[0].host, "10.0.0.1:48400") && !memcmp(g_hub.known[0].pk, H.spk, 32));
        memcpy(first, H.spk, 32);
        fake_restart();
        for (int c = 0; c < ncli; c++) { use(c); hubc_close(0); CHECK(hubc_connect(c ? "10.0.0.1:48401" : "10.0.0.1.:48400", 0) == 0); }
        run(500);
        use(0); CHECK(hubc_state() == HUBC_READY && g_hub.n_known == ncli);
        rdv_random(H.ssk, 32);   /* someone else answers at that address */
        crypto_x25519_public_key(H.spk, H.ssk);
        memset(H.s, 0, sizeof(H.s));
        g_hub.n_known = 1;   /* (the second client's hub: not remembered yet) */
        for (int c = 0; c < ncli; c++) { use(c); hubc_close(0); CHECK(hubc_connect(c ? "10.0.0.1:48401" : "10.0.0.1:48400", 0) == 0); }
        run(500);
        use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(&d) == HUBC_E_KEY && d == 1);
        use(1); CHECK(hubc_state() == HUBC_READY);
        CHECK(g_hub.n_known == 2 && !memcmp(g_hub.known[0].pk, first, 32) && !memcmp(g_hub.known[1].pk, H.spk, 32));
        g_hub.n_known = 0;   /* the line removed: trusted anew */
        use(0); hubc_close(0); CHECK(hubc_connect("10.0.0.1:48400", 0) == 0);
        run(500);
        use(0); CHECK(hubc_state() == HUBC_READY && g_hub.n_known == 1 && !memcmp(g_hub.known[0].pk, H.spk, 32));
    }
    hubc_select(NULL);
}

/* a hostile hub's values (HUB.md 3.11): nothing indexes out of range, nothing it says is shown unchecked */
static void t_hostile(void)
{
    HubMsg m;
    HubRosterView r[40];
    HubGhostView g[40];
    HubGameView gv[16];
    HubHallView hv[8];
    Ses* s;
    int pages;
    setup();
    H.welcome_other_id = 1;
    run(500);
    use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUBC_E_BAD_HUB);
    setup();
    H.welcome_pph = 200;
    run(500);
    use(0); CHECK(hubc_state() == HUBC_FAILED && hubc_error(NULL) == HUBC_E_BAD_HUB);
    real = 0;

    setup();
    run(300);
    use(0); hubc_enter(HUB_HALL_AUTO, NULL);
    run(300);
    s = &H.s[0];
    for (int i = 0; i < 8; i++) if (H.s[i].used && H.s[i].via == 0) s = &H.s[i];
    /* ROSTER: a slot beyond players_per_hall, a zero ID, a bad name, a bad model */
    mk(&m, HUB_ROSTER); m.n = 4;
    m.e.roster[0].slot = 40; m.e.roster[0].op = HUB_RO_SET; m.e.roster[0].id[0] = 1; strcpy(m.e.roster[0].name, "X");
    m.e.roster[1].slot = 5; m.e.roster[1].op = HUB_RO_SET; strcpy(m.e.roster[1].name, "Zero");
    m.e.roster[2].slot = 6; m.e.roster[2].op = HUB_RO_SET; m.e.roster[2].id[0] = 2; strcpy(m.e.roster[2].name, " bad  name");
    m.e.roster[3].slot = 7; m.e.roster[3].op = HUB_RO_SET; m.e.roster[3].id[0] = 3; strcpy(m.e.roster[3].name, "Eve");
    m.e.roster[3].model.kind = 1; m.e.roster[3].model.num = 99;
    srv_rel(s, &m);
    H.welcome_pph = 32;
    run(300);
    use(0);
    {
        int n = hubc_roster(r, 40), seen6 = 0, seen7 = 0;
        CHECK(n == 3);   /* ourselves, slots 6 and 7 */
        for (int i = 0; i < n; i++) {
            if (r[i].slot == 6) { seen6 = 1; CHECK(!strcmp(r[i].name, "Player")); }
            if (r[i].slot == 7) { seen7 = 1; CHECK(r[i].model.kind == 0 && r[i].model.num == 0); }
        }
        CHECK(seen6 && seen7);
    }
    /* POSES: a slot not in the roster, a position outside the hall, a motion out of range */
    mk(&m, HUB_POSES); m.time = (uint32_t)clk; m.n = 3;
    m.e.poses[0].slot = 9; m.e.poses[0].pose = pose_at(1, 1, 1);
    m.e.poses[1].slot = 6; m.e.poses[1].pose = pose_at(2000, 0, 1);
    m.e.poses[2].slot = 7; m.e.poses[2].pose = pose_at(10, 10, 1); m.e.poses[2].pose.motion = 600; m.e.poses[2].pose.flags = 0xFF;
    srv_sealed(s, &m, 0);
    run(300);
    use(0);
    {
        int n = hubc_ghosts(g, 40, clk);
        CHECK(n == 1 && g[0].slot == 7 && g[0].motion == 0 && (g[0].flags & ~HUB_PF_ALL) == 0);
    }
    /* an older pose (seq) than the newest is ignored */
    mk(&m, HUB_POSES); m.time = (uint32_t)clk; m.n = 1; m.e.poses[0].slot = 7; m.e.poses[0].pose = pose_at(500, 500, 0xFFFF);
    srv_sealed(s, &m, 0);
    run(400);
    use(0); CHECK(hubc_ghosts(g, 40, clk) == 1 && g[0].x < 20);
    /* HALLS: not sorted, a count beyond the capacity: the whole answer dropped */
    mk(&m, HUB_HALLS); m.n = 2; m.capacity = 32; m.e.hall_list[0].hall = 3; m.e.hall_list[1].hall = 2;
    srv_sealed(s, &m, 0);
    mk(&m, HUB_HALLS); m.n = 1; m.capacity = 4; m.e.hall_list[0].hall = 1; m.e.hall_list[0].count = 9;
    srv_sealed(s, &m, 0);
    run(100);
    use(0); CHECK(hubc_halls(hv, 8) == 0);
    /* LIST: a stale req, zero game id, another COOP_VERSION, a muted host, one good */
    use(0); hubc_list(0);
    run(100);
    {
        uint8_t muted[16] = { 9 };
        hub_set_mark(muted, HUB_MARK_MUTE, 1);
        mk(&m, HUB_LIST); m.req = 1; m.pages = 1; m.n = 4;
        for (int i = 0; i < 4; i++) {
            HubGame* gm = &m.e.games[i];
            gm->game_id = 10 + i; gm->host[0] = (uint8_t)(20 + i); strcpy(gm->name, "Host"); strcpy(gm->build, "1");
            gm->coop_ver = COOP_VERSION; gm->rdv_ver = RDV_VERSION; gm->used = 1; gm->max = 2;
        }
        m.e.games[0].game_id = 0;
        m.e.games[1].coop_ver = COOP_VERSION + 1;
        memcpy(m.e.games[2].host, muted, 16);
        srv_sealed(s, &m, 0);
        run(100);
        use(0); CHECK(hubc_games(gv, 16, &pages) == 1 && gv[0].game_id == 13);
        hub_set_mark(muted, HUB_MARK_MUTE, 0);
    }
    /* PROPOSAL_IN with a card whose ID is not its key's hash: dropped (no prompt, no reply) */
    {
        uint8_t seed[32] = { 1 }, sk[64], ipk[32], hpk[32] = { 2 };
        HubPublish p;
        memset(&p, 0, sizeof(p)); p.used = 1; p.max = 2;
        use(0); hubc_publish(&p);
        run(100);
        drain(0, HUBE_PROPOSAL, NULL);
        hub_identity(seed, sk, ipk);
        mk(&m, HUB_PROPOSAL_IN); m.pid = 77; m.kind = HUB_K_JOIN; strcpy(m.name, "Mal");
        hub_card_make(&m.card, sk, ipk, hpk);
        m.card.id[0] ^= 1;
        srv_rel(s, &m);
        mk(&m, HUB_PROPOSAL_IN); m.pid = 78; m.kind = 7; strcpy(m.name, "Mal");   /* a kind out of range */
        hub_card_make(&m.card, sk, ipk, hpk);
        srv_rel(s, &m);
        run(300);
        CHECK(drain(0, HUBE_PROPOSAL, NULL) == 0);
        /* RESULT, CLOSED, HANDOFF_IN for proposals we never made: ignored */
        mk(&m, HUB_RESULT); m.cid = 5; m.pid = 5; m.answer = HUB_A_ACCEPT; srv_rel(s, &m);
        mk(&m, HUB_CLOSED); m.pid = 5; srv_rel(s, &m);
        mk(&m, HUB_HANDOFF_IN); m.pid = 5; srv_rel(s, &m);
        run(300);
        CHECK(drain(0, HUBE_RESULT, NULL) == 0 && drain(0, HUBE_CLOSED, NULL) == 0 && drain(0, HUBE_HANDOFF, NULL) == 0);
    }
    /* a reliable sequence far beyond the window: dropped, never acknowledged (resent later, then taken) */
    {
        HubMsg x;
        uint32_t keep = s->tx_rseq;
        mk(&x, HUB_NOTICE); x.code = HUB_N_RESTRICTED;
        s->tx_rseq += 100;
        srv_sealed(s, &x, s->tx_rseq);
        s->tx_rseq = keep;
        run(100);
        CHECK(!hubc_restricted());
        /* an acknowledgement of something we never sent: ignored (no crash, the session lives) */
        mk(&x, HUB_KEEPALIVE); x.time = 1;
        x.ack = 99999; x.ack_bits = 0xFFFFFFFF;
        {
            uint8_t b[HUB_DGRAM_MAX];
            HubSeal k = { s->k.sc, s->sid, ++s->tx_ctr, 1 };
            x.rseq = 0;
            srv_raw(s->via, &s->addr, b, hub_build(b, sizeof(b), &x, &k));
        }
        run(500);
        use(0); CHECK(hubc_state() == HUBC_IN_HALL);
    }
    /* a forged frame (bad tag) and a replayed one: dropped */
    {
        Pkt last;
        int found = 0;
        for (int i = nwire - 1; i >= 0 && !found; i--) if (same(&wire[i].to, &CLI[0]) && wire[i].n >= HUB_OVER) { last = wire[i]; found = 1; }
        CHECK(found);
        if (found) {
            use(0);
            hubc_input(&SRV[0], last.b, last.n);   /* (a replay) */
            last.b[last.n - 1] ^= 1;
            hubc_input(&SRV[0], last.b, last.n);
            CHECK(hubc_state() == HUBC_IN_HALL);
        }
    }
    /* every short or long size of a datagram from the hub: dropped without harm */
    {
        uint8_t b[HUB_DGRAM_MAX + 8];
        use(0);
        for (int n = 0; n <= HUB_DGRAM_MAX + 8; n += 7) { for (int i = 0; i < n; i++) b[i] = (uint8_t)prng(); if (n >= 8) memcpy(b, "CVXH\1\0", 6); hubc_input(&SRV[0], b, n); }
        CHECK(hubc_state() == HUBC_IN_HALL);
    }
    hubc_select(NULL);
}

static int len4(int mo) { return mo == 3 ? 4 : 0; }
static void t_interp(void)
{
    HubGhostView g[4];
    setup();
    run(300);
    real = 0;
    for (int c = 0; c < 2; c++) { use(c); hubc_enter(HUB_HALL_AUTO, NULL); }
    run(300);
    /* a jump of 100 units: no blend through the middle */
    for (int i = 0; i < 10; i++) { use(1); { HubPose p = pose_at(i < 5 ? 0 : 100, 30, i + 1); hubc_pose(&p); } run(66); }
    run(400);
    use(0); CHECK(hubc_ghosts(g, 4, clk) == 1 && (g[0].x < 1 || g[0].x > 99));
    /* frames beyond the motion's length (the game's check): 0 */
    hubc_motion_len = len4;
    CHECK(hubc_ghosts(g, 4, clk) == 1 && g[0].frame == 0);
    hubc_motion_len = NULL;
    /* lost: carried on at most 2 intervals, then held; after a second not drawn */
    for (int i = 0; i < 10; i++) { use(1); { HubPose p = pose_at(100 + i, 30, 20 + i); hubc_pose(&p); } run(66); }
    H.freeze_poses = 1;
    run(150);
    use(0);
    {
        float x0, x1;
        CHECK(hubc_ghosts(g, 4, clk) == 1); x0 = g[0].x;
        CHECK(hubc_ghosts(g, 4, clk + 300) == 1); x1 = g[0].x;
        CHECK(x1 >= x0 && x1 <= 109 + 2 * 1.0f + 0.5f);
        CHECK(hubc_ghosts(g, 4, clk + 1500) == 0);
    }
    hubc_select(NULL);
}

/* the fake players (RECVX_HUB_FAKE): in the hall, walking from their spawn points, drawn by a real client */
static void t_fakes(void)
{
    HubGhostView g[8], g2[8];
    HubRosterView r[8];
    setup();
    run(300);
    use(0); hubc_enter(HUB_HALL_AUTO, NULL);
    CHECK(hub_fake_start("10.0.0.1:48400", 0, 3) == 3);
    run(1000);
    use(0);
    CHECK(hubc_roster(r, 8) == 4);
    for (int i = 0; i < 4; i++) if (r[i].slot != H.s[0].slot) CHECK(!strncmp(r[i].name, "Fake 0", 6));
    CHECK(hubc_ghosts(g, 8, clk) == 3);
    real = 0;
    for (int i = 0; i < 8; i++)   /* each first pose at a spawn point (the hub's check: within 16 units) */
        if (H.s[i].used && !strncmp(H.s[i].name, "Fake", 4)) CHECK(H.s[i].posed);
    run(1000);
    use(0);
    CHECK(hubc_ghosts(g2, 8, clk) == 3);
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++)
        if (g[i].slot == g2[k].slot) CHECK(g[i].x != g2[k].x || g[i].z != g2[k].z);   /* walking */
    hub_fake_stop();
    hubc_select(NULL);
}

/* identity: drawn on the first contact and saved; mute/hide lists in recvx.ini */
static void t_identity(void)
{
    char buf[4096];
    uint8_t id[16], id2[16];
    FILE* f;
    memset(&g_hub, 0, sizeof(g_hub));
    saves = 0;
    CHECK(!hub_my_id(id));
    hubc_select(NULL);
    hubc_self("Me", 0, 0, "1");
    CHECK(hubc_connect("10.0.0.1:48400", 0) == 0);
    CHECK(saves == 1 && hub_my_id(id));
    hubc_close(0);
    hub_set_mark(id, HUB_MARK_MUTE, 1);
    hub_set_mark(id, HUB_MARK_HIDE, 1);
    CHECK(hub_marks(id) == (HUB_MARK_MUTE | HUB_MARK_HIDE));
    CHECK(hub_ini_line("hub_key", "my.hub:48400 000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f") && g_hub.n_known == 1);
    CHECK(hub_ini_line("hub_key", "my.hub:48400 ff0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f") && g_hub.n_known == 1);   /* (the first counts) */
    CHECK(hub_ini_line("hub_key", "my.hub:48400") && hub_ini_line("hub_key", "other.hub:1 zz") && g_hub.n_known == 1);   /* (broken: ignored) */
    f = tmpfile();
    hub_ini_write(f, 1);
    hub_ini_write(f, 0);
    rewind(f);
    memset(buf, 0, sizeof(buf));
    CHECK(fread(buf, 1, sizeof(buf) - 1, f) > 0);
    fclose(f);
    {
        uint8_t seed[32];
        char* line = strtok(buf, "\n");
        memcpy(seed, g_hub.seed, 32);
        memset(&g_hub, 0, sizeof(g_hub));
        while (line) { char k[64], v[128]; if (sscanf(line, "%63s = %127[^\r\n]", k, v) == 2) CHECK(hub_ini_line(k, v)); line = strtok(NULL, "\n"); }
        CHECK(!memcmp(seed, g_hub.seed, 32));
        CHECK(g_hub.n_known == 1 && !strcmp(g_hub.known[0].host, "my.hub:48400") && g_hub.known[0].pk[0] == 0 && g_hub.known[0].pk[31] == 0x1f);
        CHECK(hub_my_id(id2) && !memcmp(id, id2, 16));
        CHECK(hub_marks(id) == (HUB_MARK_MUTE | HUB_MARK_HIDE));
    }
    CHECK(!hub_ini_line("coop_name", "x"));
    CHECK(hub_ini_line("hub_mute", "zz") && g_hub.n_mute == 1);   /* (a broken line: taken as a hub key, ignored) */
    hub_set_mark(id, HUB_MARK_MUTE | HUB_MARK_HIDE, 0);
    CHECK(!hub_marks(id));
    memset(&g_hub, 0, sizeof(g_hub));
}

/* ---------------------------------------------------------------- hub_handoff */
static void ready_two(void)
{
    HubPublish p;
    setup();
    run(300);
    for (int c = 0; c < 2; c++) { use(c); hubc_enter(HUB_HALL_AUTO, NULL); }
    use(0);
    memset(&p, 0, sizeof(p)); p.used = 1; p.max = 2;
    CHECK(hubc_publish(&p));
    run(300);
    for (int c = 0; c < 2; c++) drain(c, HUBE_PUBLISHED, NULL);
}

static uint32_t join_until_accept(void)   /* B asks to join A's game, A accepts: the pid */
{
    HubGameView gv[4];
    HubEvent e;
    int pages;
    use(1); CHECK(hubc_list(0));
    run(200);
    use(1); CHECK(hubc_games(gv, 4, &pages) == 1);
    CHECK(hubc_propose_join(gv[0].game_id) != 0);
    run(200);
    CHECK(drain(0, HUBE_PROPOSAL, &e) == 1 && e.kind == HUB_K_JOIN && !strcmp(e.name, "Bob"));
    use(0); hubc_reply(e.pid, 1);
    run(200);
    return e.pid;
}

static void t_join(void)
{
    HubEvent e;
    uint32_t pid;
    const char* pw = "s3cret pass";
    real = 1;
    ready_two();
    pid = join_until_accept();
    CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_ACCEPT && e.pid == pid);
    use(0); CHECK(hubc_handoff(pid, "ABCD2345", pw));
    run(300);
    CHECK(drain(1, HUBE_HANDOFF, &e) == 1 && e.pid == pid && !strcmp(e.room, "ABCD2345") && !strcmp(e.password, pw));
    CHECK(!wire_seen(pw, (int)strlen(pw)) && !wire_seen("ABCD2345", 8));   /* the hub never saw them */
    /* a re-handoff with a new code: the newest */
    use(0); CHECK(hubc_handoff(pid, "WXYZ6789", ""));
    run(2300);   /* (the hub relays one HANDOFF_IN per proposal every 2 s: HUB.md 3.8) */
    CHECK(drain(1, HUBE_HANDOFF, &e) == 1 && !strcmp(e.room, "WXYZ6789") && !e.password[0]);
    /* a decline */
    use(1); hubc_cancel();
    run(200);
    {
        HubGameView gv[4];
        int pages;
        use(1); hubc_games(gv, 4, &pages);
        CHECK(hubc_propose_join(gv[0].game_id) != 0);
        run(200);
        CHECK(drain(0, HUBE_PROPOSAL, &e) == 1);
        use(0); hubc_reply(e.pid, 0);
        run(200);
        CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_DECLINE);
    }
    /* a muted proposer: declined without a prompt */
    {
        HubRosterView rv[4];
        HubGameView gv[4];
        int pages, n;
        use(0); n = hubc_roster(rv, 4);
        for (int i = 0; i < n; i++) if (strcmp(rv[i].name, "Ann")) hub_set_mark(rv[i].id, HUB_MARK_MUTE, 1);
        use(1); hubc_games(gv, 4, &pages);
        CHECK(hubc_propose_join(gv[0].game_id) != 0);
        run(300);
        CHECK(drain(0, HUBE_PROPOSAL, NULL) == 0);
        CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_DECLINE);
        for (int i = 0; i < n; i++) hub_set_mark(rv[i].id, HUB_MARK_MUTE, 0);
    }
    hubc_select(NULL);
}

static void t_invite(void)
{
    HubEvent e;
    HubRosterView rv[4];
    uint8_t bob[16];
    int n;
    real = 1;
    ready_two();
    use(0); n = hubc_roster(rv, 4);
    for (int i = 0; i < n; i++) if (!strcmp(rv[i].name, "Bob")) memcpy(bob, rv[i].id, 16);
    CHECK(hubc_invite(bob) != 0);
    run(200);
    CHECK(drain(1, HUBE_PROPOSAL, &e) == 1 && e.kind == HUB_K_INVITE && !strcmp(e.name, "Ann"));
    use(1); hubc_reply(e.pid, 1);
    run(200);
    CHECK(drain(0, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_ACCEPT && !memcmp(e.id, bob, 16));
    use(0); CHECK(hubc_handoff(e.pid, "QRST2345", "pw"));
    run(300);
    CHECK(drain(1, HUBE_HANDOFF, &e) == 1 && !strcmp(e.room, "QRST2345") && !strcmp(e.password, "pw"));
    hubc_select(NULL);
}

/* the hub as an attacker: it cannot read (t_join), alter, substitute or replay the handoff */
/* reliable messages arrive in any order: an accepted join's CLOSED before its RESULT ACCEPT (the RESULT lost, resent
   after the host left) still ends the proposal. Before, the CLOSED matched nothing (no pid yet), the late RESULT left
   the proposer "Waiting for the host's game..." for good, and every later request was refused (out still in use) */
static void t_closed_first(void)
{
    HubEvent e;
    real = 0;
    ready_two();
    H.closed_first = 1;
    join_until_accept();
    CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_ACCEPT);
    CHECK(drain(1, HUBE_CLOSED, &e) == 1 && e.answer == HUB_A_GONE);
    H.closed_first = 0;
    {   /* free to ask again */
        HubGameView gv[4];
        int pages;
        use(1); CHECK(hubc_games(gv, 4, &pages) == 1 && hubc_propose_join(gv[0].game_id) != 0);
    }
    hubc_select(NULL);
}

/* an accepted join whose CLOSED never comes (the hub drops it on a full queue, as it drops anything another player
   caused) and no handoff: over after ACCEPTED_MS (the hub's handoff_timeout is over by then), free to ask again. Before,
   "Waiting for the host's game..." stayed for the whole session and every later request was refused */
static void t_accepted_silent(void)
{
    HubEvent e;
    real = 0;
    ready_two();
    join_until_accept();
    CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_ACCEPT);
    run(120000);
    CHECK(drain(1, HUBE_CLOSED, NULL) == 0);   /* (not before the hub's own time) */
    run(12000);
    CHECK(drain(1, HUBE_CLOSED, &e) == 1 && e.answer == HUB_A_TIMEOUT);
    {
        HubGameView gv[4];
        int pages;
        use(1); CHECK(hubc_games(gv, 4, &pages) == 1 && hubc_propose_join(gv[0].game_id) != 0);
    }
    hubc_select(NULL);
}

static void t_tamper(void)
{
    HubEvent e;
    uint32_t pid;
    real = 0;
    /* a flipped bit in the blob */
    ready_two();
    H.tamper_blob = 1;
    pid = join_until_accept();
    drain(1, HUBE_RESULT, NULL);
    use(0); CHECK(hubc_handoff(pid, "ABCD2345", "x"));
    run(300);
    CHECK(drain(1, HUBE_HANDOFF, NULL) == 0 && drain(1, HUBE_BAD_HANDOFF, &e) == 1 && !e.room[0]);
    /* the hub's own card in RESULT (to take the host's place): the guest cancels */
    ready_two();
    H.swap_card = 1;
    join_until_accept();
    CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_CANCELLED);
    /* an old blob replayed into a new proposal: it does not open */
    ready_two();
    pid = join_until_accept();
    drain(1, HUBE_RESULT, NULL);
    use(0); hubc_handoff(pid, "ABCD2345", "x");
    run(300);
    CHECK(drain(1, HUBE_HANDOFF, NULL) == 1);
    use(1); hubc_cancel();
    run(200);
    H.replay_blob = 1;
    pid = join_until_accept();
    drain(1, HUBE_RESULT, NULL);
    use(0); hubc_handoff(pid, "WXYZ6789", "y");
    run(300);
    CHECK(drain(1, HUBE_HANDOFF, NULL) == 0 && drain(1, HUBE_BAD_HANDOFF, NULL) == 1);
    hubc_select(NULL);
}

/* ---------------------------------------------------------------- IP privacy (docs/HUB.md 5.2b, 4)
   Three players on three addresses in one hall with the real hub core: walking (POSES), the roster, halls, a listed
   game, a join request accepted with its handoff, an invite declined. Everything the hub sends to a client, the sealed
   frames as their plaintext (hub_tx_plain: before sealing) and the unsealed ones as they cross the wire, is scanned for
   the other clients' addresses: the 4 address bytes in either order, as text, and address + port as sockaddr bytes.
   And no datagram ever goes from one client to another: everything a client sends goes to the hub. */
static struct { NetAddr to; uint8_t b[HUB_DGRAM_MAX]; int n; } plain[20000];
static int nplain;
static void plain_out(const RdvAddr* to, const uint8_t* b, int n)
{
    if (nplain >= 20000 || n > HUB_DGRAM_MAX) return;
    memcpy(&plain[nplain].to.ip, to->ip, 4);
    plain[nplain].to.port = htons(to->port);
    memcpy(plain[nplain].b, b, n);
    plain[nplain++].n = n;
}
static int holds(const uint8_t* b, int n, const void* needle, int len)
{
    for (int k = 0; k + len <= n; k++) if (!memcmp(b + k, needle, len)) return 1;
    return 0;
}
/* a datagram to client `to` that carries another client's address */
static int leaks(int to, const uint8_t* b, int n)
{
    for (int c = 0; c < ncli; c++) {
        uint8_t ip[4], rev[4], sa[6];
        char txt[20];
        if (c == to) continue;
        memcpy(ip, &CLI[c].ip, 4);
        for (int i = 0; i < 4; i++) rev[i] = ip[3 - i];
        memcpy(sa, ip, 4); memcpy(sa + 4, &CLI[c].port, 2);
        snprintf(txt, sizeof(txt), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        if (holds(b, n, ip, 4) || holds(b, n, rev, 4) || holds(b, n, sa, 6) || holds(b, n, txt, (int)strlen(txt))) return 1;
    }
    return 0;
}
static void t_privacy(void)
{
    HubEvent e;
    HubRosterView rv[4];
    HubHallView hv[4];
    uint32_t pid;
    int n, scanned = 0, leaked = 0, direct = 0, to_hub = 0, posed = 0;
    real = 1;
    ncli = 3;
    cli_ip0 = 0xC6336410;   /* 198.51.100.16.. (distinct bytes: no chance match with a coordinate or a counter) */
    hub_tx_plain = plain_out;
    nplain = 0;
    ready_two();   /* (all three connect; Ann and Bob enter, Ann lists a game) */
    use(2); hubc_enter(HUB_HALL_AUTO, NULL);
    run(500);
    for (int s = 0; s < 60; s++) {   /* everyone walks, asks for the halls, the roster */
        for (int c = 0; c < 3; c++) {   /* (from a spawn point, as the hub wants the first pose; slowly) */
            HubPose p = pose_at(hub_hall_spawns[c].x + (float)(s % 8) * 0.5f, hub_hall_spawns[c].z, s);
            use(c); hubc_pose(&p);
        }
        if (s % 20 == 0) for (int c = 0; c < 3; c++) { use(c); hubc_halls_req(); }
        run(100);
    }
    use(2); n = hubc_roster(rv, 4);
    CHECK(n == 3);
    use(2); CHECK(hubc_halls(hv, 4) >= 1);
    { HubGhostView g[4]; use(2); posed = hubc_ghosts(g, 4, clk); CHECK(posed == 2); }
    pid = join_until_accept();   /* Bob asks to join Ann's game; Ann accepts and hands the room over */
    CHECK(drain(1, HUBE_RESULT, &e) == 1 && e.answer == HUB_A_ACCEPT);
    use(0); CHECK(hubc_handoff(pid, "ABCD2345", "pw"));
    run(400);
    CHECK(drain(1, HUBE_HANDOFF, NULL) == 1);
    use(0); n = hubc_roster(rv, 4);   /* Ann invites Cid, who declines */
    for (int i = 0; i < n; i++) if (!strcmp(rv[i].name, "Cid")) { CHECK(hubc_invite(rv[i].id) != 0); }
    run(300);
    CHECK(drain(2, HUBE_PROPOSAL, &e) == 1);
    use(2); hubc_reply(e.pid, 0);
    run(300);
    {   /* (the scan finds what it looks for: Bob's address in a frame to Ann, but not Ann's own) */
        uint8_t probe[12] = { 0 };
        memcpy(probe + 3, &CLI[1].ip, 4);
        CHECK(leaks(0, probe, 12) && !leaks(1, probe, 12));
    }
    for (int i = 0; i < nplain; i++)   /* the sealed frames' plaintext */
        for (int c = 0; c < ncli; c++)
            if (same(&plain[i].to, &CLI[c])) { scanned++; if (leaks(c, plain[i].b, plain[i].n)) { leaked++; printf("leak: plaintext %d to client %d, type %d\n", i, c, plain[i].b[6]); } }
    for (int i = 0; i < nwire; i++) {   /* the wire: unsealed frames to clients as they are; nothing between clients */
        int from_cli = -1, to_cli = -1;
        for (int c = 0; c < ncli; c++) { if (same(&wire[i].from, &CLI[c])) from_cli = c; if (same(&wire[i].to, &CLI[c])) to_cli = c; }
        if (from_cli >= 0 && to_cli >= 0) direct++;
        if (from_cli >= 0 && to_cli < 0) to_hub++;
        if (to_cli >= 0 && leaks(to_cli, wire[i].b, wire[i].n)) { leaked++; printf("leak: datagram %d to client %d\n", i, to_cli); }
    }
    printf("hub_privacy: %d plaintext frames to clients scanned (%d datagrams on the wire, %d from clients, all to the hub)\n", scanned, nwire, to_hub);
    CHECK(scanned > 300 && nplain < 20000 && nwire < 20000);   /* (the capture held everything) */
    CHECK(leaked == 0);
    CHECK(direct == 0);
    hub_tx_plain = NULL;
    ncli = 2;
    cli_ip0 = 0xC0A80001;
    hubc_select(NULL);
}

int main(int argc, char** argv)
{
    int handoff = argc > 1 && !strcmp(argv[1], "handoff");
    if (argc > 1 && !strcmp(argv[1], "privacy")) {
        t_privacy();
        for (int c = 0; c < NCLI; c++) if (cli[c]) hubc_free(cli[c]);
        hub_free();
        printf("hub_privacy: %s\n", fails ? "FAILED" : "ok");
        return fails != 0;
    }
    if (argc > 2 || getenv("HUB_TEST_VERBOSE")) quiet = 0;
    if (handoff) { t_join(); t_invite(); t_closed_first(); t_accepted_silent(); t_tamper(); }
    else { t_identity(); t_basic(); t_impaired(); t_restart(); t_restart_term(); t_reenter(); t_rebind(); t_rebind_posing(); t_stale(); t_version(); t_forged(); t_hostile(); t_interp(); t_fakes(); }
    for (int c = 0; c < NCLI; c++) if (cli[c]) hubc_free(cli[c]);
    hub_free();
    printf("%s: %s\n", handoff ? "hub_handoff" : "hub_client", fails ? "FAILED" : "ok");
    return fails != 0;
}
