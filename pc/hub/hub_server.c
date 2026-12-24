/* recvx-hub core (hub_server.h, docs/HUB.md section 2): the handshake, sealed sessions with
   their reliability, halls (placement, switching, full handling), interest management, the
   roster, the public list, proposals and the handoff relay, moderation, budgets, metrics. */
#include "hub_server.h"
#include "../src/net/hub_hall.h"
#include "monocypher.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

FILE* hub_log;
HubProc hub_proc;

#define QMAX 64                 /* reliable messages a session holds: WIN in flight, the rest wait */
#define WIN 32                  /* unacknowledged at once (HUB.md 3.5) */
#define PRE_N 4096              /* address buckets per table (pre_of, addr_ok) */
#define HANDOFF_GAP_MS 2000     /* at most one HANDOFF_IN per proposal this often (the newest held meanwhile) */
#define PROBE_GAP_MS 100        /* path validation: at most one probe to a candidate address this often */
#define DECL_N 1024             /* recent declines (decline_cooldown) */
#define HALL_CLOSE_MS 60000     /* an empty hall closes after this */
#define POSE_STALE_MS 5000      /* a member without a pose this long is in nobody's POSES */
#define WAIT_FULL_MS 40000      /* a session told HALLS_FULL counts as waiting this long (the client repeats every 30 s) */
#define IDLE_N 64               /* players that gave way lately (idle_end) */
#define ROSTER_GAP_MS 500       /* a member's changed entry goes to its hall at most this often (roster_changed) */
#define SPEED 720               /* 45 units/s in 1/16 units (running is 31.6) */
#define ALLOW 960               /* the 60-unit allowance per 5 s (stairs, respawn) */
#define SPAWN_R 256             /* the first pose within 16 units of a spawn point */

typedef struct Rel { uint32_t rseq, tag; uint64_t first_ms, sent_ms; int len, type; uint8_t* b; } Rel;   /* b: the plaintext frame */

typedef struct Sess {
    uint32_t sid;               /* 0: free. The low 16 bits are the index + 1 (lookup), the high 16 random */
    RdvAddr addr;
    uint8_t cs[32], sc[32], epk[32];
    HubCard card;
    char name[HUB_NAME_LEN], build[HUB_BUILD_LEN];
    uint16_t coop_ver; uint8_t rdv_ver, plat, restricted;
    uint64_t tx_ctr, rx_top, rx_win, last_rx, last_tx, created;
    /* reliability (HUB.md 3.5) */
    uint32_t tx_rseq, rx_ack;
    uint64_t rx_bits;           /* bit j: rx_ack + 1 + j received (bit 0 never) */
    int ack_due, nq;
    Rel q[QMAX];                /* by rseq */
    double rtt;
    uint32_t peer_time;         /* the last KEEPALIVE time from the client (echoed) */
    /* budgets */
    double t_msg, t_in, t_out, t_pose, t_list, t_prop, t_model;
    uint64_t f_msg, f_in, f_out, f_pose, f_list, f_prop, f_model, halls_req_ms;
    int model_pend;             /* a MODEL over its budget: model_next waits (the last one wins), model_apply */
    HubModel model_next;
    uint64_t act_ms;            /* the last sign of a player: a move, a request (idle_end) */
    uint64_t roster_ms;         /* the hall last heard of a change (roster_changed) ... */
    int roster_due;             /* ... and another one waits */
    /* presence */
    int hall, slot, has_pose, menu;
    HubModel model;
    HubPose pose;
    uint64_t pose_ms, allow_ms, fail_start, switch_ms, switch_win, full_ms;
    double t_dist;              /* the speed budget, 1/16 units */
    int pose_fails, switches;
    uint32_t dirty;             /* roster slots this member still has to hear about */
    int game, prop;             /* its listed game, its open proposal as proposer: index + 1 */
    /* path validation (NAT rebinding): an authentic datagram from another address only makes it a candidate; the
       session moves there once a KEEPALIVE from it echoes cand_tok, which only went to the candidate (path_new) */
    RdvAddr cand;
    uint32_t cand_tok;
    double cand_credit;         /* bytes the candidate sent, not yet answered: what it may get back (no reflection) */
    uint64_t cand_ms;
} Sess;

typedef struct Hall { int open, closing, count, m[32]; uint64_t empty_ms, next_ms, opened_ms; double bytes, rate; } Hall;
typedef struct Game { uint32_t id; int sess; HubPublish p; uint64_t listed_ms; } Game;
enum { P_PENDING = 1, P_ACCEPTED, P_HANDED };
typedef struct Prop {
    uint32_t pid, cid, game_id, from_sid, to_sid; int kind, state, from, to; uint64_t deadline;
    uint64_t ho_ms; int ho_pend; uint8_t ho_blob[HUB_BLOB_LEN];   /* the handoff relay's pace (handoff_flush) */
} Prop;
typedef struct Pre { uint8_t ip[4]; uint16_t port; double tok; uint64_t last, err_ms; } Pre;
typedef struct Bucket { double tok; uint64_t last; } Bucket;
typedef struct Decl { uint8_t from[16], to[16]; uint64_t until; } Decl;
typedef struct Idle { uint8_t id[16]; uint64_t until; } Idle;
typedef struct Ban { int hide; uint8_t id[16]; int64_t expiry; int has_ip; uint8_t iph[16]; } Ban;

static HubConfig cfg;
static HubSend out;
static Sess* ss;
static int nss;                 /* sessions in use */
static Hall halls[257];         /* by number 1..256 */
static Game* games;
static Prop* props;
static Pre pres[PRE_N];
static Bucket auth_ip[PRE_N], prop_ip[PRE_N];   /* per address (addr_ok): its AUTHs, its players' proposals */
static Decl decls[DECL_N];
static int ndecl;
static Idle idles[IDLE_N];
static int idle_at;
static Ban* bans;
static int nbans, bans_cap, bans_dirty;
static double all_hello, all_out;
static uint64_t all_hello_f, all_out_f;
static uint8_t secret[32], skeys[2][32], pkeys[2][32];
static uint8_t ipsalt[16];   /* keys the address hashes of bans: kept in the ban file, so a key rotation keeps them */
static int nkeys, kidx;
static struct { uint32_t minute; uint8_t sk[32], pk[32]; } eph[2];
static HubStats st;
static uint64_t last_sec, rate_ms, rate_bytes;
static double log_tokens;
static uint64_t log_fill, log_held;
static uint64_t cur;            /* now, for the log */

const HubStats* hub_stats(void) { return &st; }

/* ---------------------------------------------------------------- the log (as recvx-server's):
   normal: starts, limits, bans; verbose also sessions and proposals. Never keys, names beyond the
   operator's own commands, handoffs; IDs as their first 4 hex at the normal level; addresses only
   verbose and only as /24. One budget of 20 lines a second, bursts of 200. */
static char logq[65536];
static int logq_n;
static void vlog(const char* fmt, va_list a)
{
    char line[1024];
    int n = vsnprintf(line, sizeof(line) - 1, fmt, a);
    if (n < 0) return;
    if (n > (int)sizeof(line) - 2) n = sizeof(line) - 2;
    line[n++] = '\n';
    if (hub_log) { fwrite(line, 1, n, hub_log); fflush(hub_log); return; }
    if (logq_n + n > (int)sizeof(logq)) { st.log_suppressed++; return; }
    memcpy(logq + logq_n, line, n);
    logq_n += n;
}
void hub_logf(const char* fmt, ...) { va_list a; va_start(a, fmt); vlog(fmt, a); va_end(a); }
const char* hub_log_pending(int* n) { *n = logq_n; return logq; }
void hub_log_done(int n)
{
    if (n <= 0) return;
    if (n > logq_n) n = logq_n;
    memmove(logq, logq + n, logq_n - n);
    logq_n -= n;
}
static void ev(int verbose, const char* fmt, ...)
{
    va_list a;
    if (verbose && !cfg.verbose) return;
    log_tokens += (cur - log_fill) * 20 / 1000.0;
    if (log_tokens > 200) log_tokens = 200;
    log_fill = cur;
    if (log_tokens < 1) { log_held++; st.log_suppressed++; return; }
    log_tokens -= 1;
    if (log_held) { hub_logf("(%llu log lines held back: too many events)", (unsigned long long)log_held); log_held = 0; }
    va_start(a, fmt);
    vlog(fmt, a);
    va_end(a);
}
#define V(...) ev(1, __VA_ARGS__)
#define LOG(...) ev(0, __VA_ARGS__)
static const char* idshort(const uint8_t id[16])   /* the first 4 hex: enough to follow a line, not to target a player */
{
    static char s[2][8];
    static int k;
    k ^= 1;
    snprintf(s[k], sizeof(s[k]), "%02x%02x", id[0], id[1]);
    return s[k];
}
static const char* anon(const RdvAddr* a)
{
    static char s[2][32];
    static int k;
    k ^= 1;
    snprintf(s[k], sizeof(s[k]), "%u.%u.%u.x", a->ip[0], a->ip[1], a->ip[2]);
    return s[k];
}
#define WHO(a) cfg.verbose ? " from " : "", cfg.verbose ? anon(a) : ""

/* ---------------------------------------------------------------- helpers */
static double bucket(double v, uint64_t* at, uint64_t now, double rate, double capv)
{
    v += (double)(now - *at) * rate / 1000.0;
    *at = now;
    return v > capv ? capv : v;
}
static int same_addr(const RdvAddr* a, const RdvAddr* b) { return a->port == b->port && !memcmp(a->ip, b->ip, 4); }
static int64_t unix_s(uint64_t now) { return (int64_t)(hub_proc.started_at + ((double)now - (double)hub_proc.start_ms) / 1000.0); }
static void ip_hash(const RdvAddr* a, uint8_t out16[16])   /* keyed with the ban file's salt: never the address itself on disk */
{
    uint8_t m[12 + 4];
    memcpy(m, "recvx hub ip", 12);
    memcpy(m + 12, a->ip, 4);
    crypto_blake2b_keyed(out16, 16, ipsalt, 16, m, sizeof(m));
}

static void send_raw(const RdvAddr* to, const uint8_t* b, int n)
{
    st.dgrams_out++;
    st.bytes_out += n;
    out(to, b, n);
}

/* a bucket's index for an address (and port, 0: any): keyed with the per-run secret, so nobody can aim at another's */
static uint32_t slot_of(const RdvAddr* a, uint16_t port)
{
    uint8_t m[6], h[2];
    memcpy(m, a->ip, 4);
    m[4] = (uint8_t)port; m[5] = (uint8_t)(port >> 8);
    crypto_blake2b_keyed(h, 2, secret, 32, m, 6);
    return ((uint32_t)h[0] | (uint32_t)h[1] << 8) % PRE_N;
}
/* the pre-session budget (HELLO, ERROR answers, sealed datagrams from an address that is not the session's own):
   hello_per_sec, bursts of 2 s, per address and port, so datagrams forged in a player's address do not use up what its
   game's port gets. All of these cost a hash or a MAC and get at most one reply of their own size, so another address in
   the bucket simply takes it over, full: a flood of forged sources fills no bucket a real player then finds empty */
static Pre* pre_of(const RdvAddr* a, uint64_t now)
{
    Pre* e = &pres[slot_of(a, a->port)];
    if (!e->last || e->port != a->port || memcmp(e->ip, a->ip, 4)) {
        memset(e, 0, sizeof(*e));
        memcpy(e->ip, a->ip, 4);
        e->port = a->port;
        e->tok = 2.0 * cfg.hello_per_sec;
        e->last = now;
    }
    return e;
}
static int pre_ok(const RdvAddr* a, uint64_t now)
{
    Pre* e = pre_of(a, now);
    e->tok = bucket(e->tok, &e->last, now, cfg.hello_per_sec, 2.0 * cfg.hello_per_sec);
    if (e->tok < 1) { st.drop_hello_rate++; return 0; }
    e->tok -= 1;
    return 1;
}
/* a budget of an address that proved itself (a valid cookie, a session), whatever its ports: a second, capv saved.
   Addresses whose bucket collides share it */
static int addr_ok(Bucket* tab, const RdvAddr* a, double rate, double capv, uint64_t now)
{
    Bucket* e = &tab[slot_of(a, 0)];
    if (!e->last) { e->tok = capv; e->last = now; }
    e->tok = bucket(e->tok, &e->last, now, rate, capv);
    if (e->tok < 1) return 0;
    e->tok -= 1;
    return 1;
}
/* an AUTH whose cookie holds: its address's hello_per_sec (apart from the HELLOs anyone can forge in its name), then the
   total of all addresses. A forged source cannot have a cookie, so spoofed datagrams lock nobody out */
static int auth_ok(const RdvAddr* a, uint64_t now)
{
    if (!addr_ok(auth_ip, a, cfg.hello_per_sec, 2.0 * cfg.hello_per_sec, now)) { st.drop_hello_rate++; return 0; }
    all_hello = bucket(all_hello, &all_hello_f, now, cfg.hello_total_per_sec, 2.0 * cfg.hello_total_per_sec);
    if (all_hello < 1) { st.drop_hello_rate++; return 0; }
    all_hello -= 1;
    return 1;
}
/* ERROR: at most once a second per address and only to a datagram at least as large (24 <= every request) */
static void send_error(const RdvAddr* to, int code, uint32_t detail, uint32_t nonce, uint64_t now)
{
    Pre* e = pre_of(to, now);
    HubMsg m;
    uint8_t b[HUB_ERROR_LEN];
    int n;
    if (e->err_ms && now - e->err_ms < 1000) return;
    e->err_ms = now;
    memset(&m, 0, sizeof(m));
    m.type = HUB_ERROR; m.code = (uint16_t)code; m.detail = detail; m.nonce = nonce;
    if ((n = hub_build(b, sizeof(b), &m, NULL))) send_raw(to, b, n);
}

static void eph_now(uint64_t now)   /* the server's ephemeral key of this minute (and the last) */
{
    uint32_t mi = (uint32_t)(now / 60000);
    if (eph[0].minute == mi && eph[0].minute) return;
    eph[1] = eph[0];
    eph[0].minute = mi;
    if (!rdv_random(eph[0].sk, 32)) memcpy(eph[0].sk, eph[1].sk, 32);   /* (never: checked at start) */
    crypto_x25519_public_key(eph[0].pk, eph[0].sk);
}

/* ---------------------------------------------------------------- sending */
static uint64_t cur_now;
static Sess* by_sid(uint32_t sid)
{
    uint32_t i = (sid & 0xFFFF) - 1;
    return sid && i < (uint32_t)cfg.max_players && ss[i].sid == sid ? &ss[i] : NULL;
}
static int idx(const Sess* s) { return (int)(s - ss); }

HubSend hub_tx_plain;
static void seal_to(Sess* s, const RdvAddr* to, uint8_t* b, int n)
{
    HubSeal k = { s->sc, s->sid, ++s->tx_ctr, 1 };
    if (hub_tx_plain) hub_tx_plain(to, b, n);
    hub_seal_frame(b, n, &k, s->rx_ack, (uint32_t)(s->rx_bits >> 1));
    send_raw(to, b, n);
}
static void seal_send(Sess* s, uint8_t* b, int n, uint64_t now)
{
    seal_to(s, &s->addr, b, n);
    s->last_tx = now;
    s->ack_due = 0;
    s->t_out -= n;
    all_out -= n;
}

static void sess_end(Sess* s, int bye, uint64_t now, const char* why);

/* what another session's doing sends to s (proposals to it, their ends, handoffs, roster changes): on a full queue
   dropped, never the end of s (or one player could flood another off the hub). RESULT is not among them: it answers
   s's own PROPOSE (one per proposal, which s makes at its own rate), and a dropped one left the proposer waiting for
   good; on a full queue it ends s as its other answers do (the client reconnects, its request ends there). A
   PROPOSAL_IN that would be dropped is refused up front (on_propose: BUSY), so the proposer never waits for nothing */
static int foreign(int t) { return t == HUB_PROPOSAL_IN || t == HUB_CLOSED || t == HUB_HANDOFF_IN || t == HUB_ROSTER; }
/* one message: unreliable at once; reliable into the queue (sent now when inside the window).
   tag: the pid of a HANDOFF_IN (its acknowledgement closes the proposal). 0: the session ended
   (its queue overflowed with its own answers: a client that acknowledges nothing) or is ending */
static int msg(Sess* s, HubMsg* m, uint32_t tag, uint64_t now)
{
    uint8_t b[HUB_DGRAM_MAX];
    int n;
    if (!s->sid) return 0;
    if (hub_reliable(m->type) && s->nq == QMAX) {   /* (before a sequence number is used: no gap the client would wait on) */
        if (foreign(m->type)) { st.drop_out_bw++; return 1; }
        sess_end(s, HUB_B_TIMEOUT, now, "no acknowledgements");
        return 0;
    }
    m->rseq = hub_reliable(m->type) ? ++s->tx_rseq : 0;
    if (!(n = hub_build(b, sizeof(b), m, NULL))) return 1;
    if (!m->rseq) { seal_send(s, b, n, now); return 1; }
    {
        Rel* r = &s->q[s->nq++];
        memset(r, 0, sizeof(*r));
        r->rseq = m->rseq; r->tag = tag; r->len = n; r->type = m->type;
        r->b = malloc(n);
        if (!r->b) { s->nq--; return 1; }
        memcpy(r->b, b, n);
        if (r->rseq < s->q[0].rseq + WIN) {
            r->first_ms = r->sent_ms = now;
            memcpy(b, r->b, n);
            seal_send(s, b, n, now);
        }
    }
    return 1;
}
static void fail(Sess* s, int code, uint32_t ref, uint64_t now)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_FAIL; m.code = (uint16_t)code; m.detail = ref;
    msg(s, &m, 0, now);
}
static void notice(Sess* s, int code, uint32_t arg, uint64_t now)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_NOTICE; m.code = (uint16_t)code; m.detail = arg;
    msg(s, &m, 0, now);
}

/* ---------------------------------------------------------------- halls */
static int pph(void) { return cfg.players_per_hall; }
static int fill_to(void) { return cfg.hall_fill < cfg.players_per_hall ? cfg.hall_fill : cfg.players_per_hall; }
static int halls_open(int* nonclosing)
{
    int i, n = 0, nc = 0;
    for (i = 1; i <= 256; i++)
        if (halls[i].open) { n++; nc += !halls[i].closing; }
    if (nonclosing) *nonclosing = nc;
    return n;
}
static int new_hall_number(void)   /* a number another hall can open with now (lowest first), or 0 */
{
    int i, nc;
    halls_open(&nc);
    if (nc >= cfg.halls) return 0;
    for (i = 1; i <= cfg.halls; i++)
        if (!halls[i].open) return i;
    return 0;
}
static void roster_dirty_all(Hall* h, int slot, int except)   /* every member hears about slot */
{
    int i;
    for (i = 0; i < 32; i++)
        if (h->m[i] && h->m[i] - 1 != except) ss[h->m[i] - 1].dirty |= 1u << slot;
}
static void hall_leave(Sess* s, uint64_t now)
{
    Hall* h;
    if (!s->hall) return;
    h = &halls[s->hall];
    h->m[s->slot] = 0;
    h->count--;
    st.players_in_halls--;
    roster_dirty_all(h, s->slot, -1);
    if (!h->count) h->empty_ms = now;
    s->hall = 0;
    s->dirty = 0;
    s->has_pose = 0;
    s->roster_due = 0;
}
/* (M6, HUB.md 2.4) players never open halls, the hub does: halls_min stay open (clamped to `halls`), and one more
   opens whenever the players in the halls open to newcomers fill halls_open_at percent of their places together (the
   total, not every hall: placement fills the fullest hall first, so a per-hall rule would wait on halls nobody is
   sent to). crowded(-1): the same without one (empty) hall, the test before an extra hall closes, so a hall that
   would open again at once stays */
static int min_open(void) { return cfg.halls_min < cfg.halls ? cfg.halls_min : cfg.halls; }
static int open_nc(void) { int nc; halls_open(&nc); return nc; }
static int crowded(int extra)
{
    int i, nc = extra, p = 0;
    for (i = 1; i <= 256; i++)
        if (halls[i].open && !halls[i].closing) { nc++; p += halls[i].count; }
    return p * 100 >= cfg.halls_open_at * nc * pph();
}
static void hall_open(int num, uint64_t now)
{
    Hall* h = &halls[num];
    memset(h, 0, sizeof(*h));
    h->open = 1;
    h->opened_ms = h->next_ms = h->empty_ms = now;
    V("hall %d opened", num);
}
static void halls_balance(uint64_t now)
{
    int num;
    while ((num = new_hall_number()) && (open_nc() < min_open() || crowded(0))) hall_open(num, now);
}
static int auto_hall(int except)   /* D9 placement (HUB.md 2.4); 0: every hall full */
{
    int i, best = 0;
    for (i = 1; i <= 256; i++) {   /* the fullest open hall below hall_fill */
        Hall* h = &halls[i];
        if (i == except || !h->open || h->closing || h->count >= fill_to()) continue;
        if (!best || h->count > halls[best].count) best = i;
    }
    if (best) return best;
    for (i = 1; i <= 256; i++) {   /* the emptiest with a free place */
        Hall* h = &halls[i];
        if (i == except || !h->open || h->closing || h->count >= pph()) continue;
        if (!best || h->count < halls[best].count) best = i;
    }
    return best;
}
/* s starts over in its hall: INSTANCE, the whole roster, its next pose at a spawn point */
static void hall_start(Sess* s, uint64_t now)
{
    Hall* h = &halls[s->hall];
    HubMsg m;
    int i;
    s->has_pose = 0;
    s->pose_fails = 0;
    s->dirty = 0;
    for (i = 0; i < 32; i++)
        if (h->m[i] && i != s->slot) s->dirty |= 1u << i;
    memset(&m, 0, sizeof(m));
    m.type = HUB_INSTANCE; m.hall = (uint16_t)s->hall; m.slot = (uint8_t)s->slot; m.count = (uint8_t)h->count; m.hall_rev = HUB_HALL_REV;
    msg(s, &m, 0, now);
    s->dirty |= 1u << s->slot;   /* itself too: the client sees its own entry (name, model as the hub has them) */
}
static void hall_enter(Sess* s, int num, uint64_t now)
{
    Hall* h = &halls[num];
    int slot;
    for (slot = 0; h->m[slot]; slot++) ;   /* count < players_per_hall: a slot below it is free */
    h->m[slot] = idx(s) + 1;
    h->count++;
    st.players_in_halls++;
    s->hall = num;
    s->slot = slot;
    s->full_ms = 0;
    roster_dirty_all(h, slot, idx(s));   /* the others hear of this slot */
    hall_start(s, now);
}

/* the roster entry of slot i of hall h */
static void roster_ent(Hall* h, int i, HubRosterEnt* e)
{
    memset(e, 0, sizeof(*e));
    e->slot = (uint8_t)i;
    if (!h->m[i]) { e->op = HUB_RO_REMOVED; return; }
    {
        Sess* o = &ss[h->m[i] - 1];
        e->op = HUB_RO_SET;
        e->flags = (o->restricted ? HUB_RF_HIDDEN : 0) | (o->game && games[o->game - 1].p.used < games[o->game - 1].p.max ? HUB_RF_HOSTING : 0) |
                   (o->menu ? HUB_RF_BUSY : 0);
        e->plat = o->plat;
        e->coop_ver = o->coop_ver;
        memcpy(e->id, o->card.id, 16);
        if (!o->restricted) memcpy(e->name, o->name, HUB_NAME_LEN);
        e->model = o->model;
    }
}
static void roster_flush(Sess* s, uint64_t now)   /* the dirty slots as ROSTER messages (state, not history) */
{
    Hall* h = &halls[s->hall];
    while (s->dirty && s->nq < QMAX - 8) {   /* room left for events */
        HubMsg m;
        int i;
        memset(&m, 0, sizeof(m));
        m.type = HUB_ROSTER;
        for (i = 0; i < 32 && m.n < HUB_ROSTER_MAX; i++)
            if (s->dirty & 1u << i) { roster_ent(h, i, &m.e.roster[m.n++]); s->dirty &= ~(1u << i); }
        if (!msg(s, &m, 0, now)) return;
    }
}
/* name/model/flags of s changed: the hall hears it, at once or, when it heard of s within ROSTER_GAP_MS, once that is over
   (sess_tick; the entry is state: the last one counts), so no request a client repeats floods a hall with updates */
static void roster_changed(Sess* s)
{
    if (!s->hall) return;
    if (s->roster_ms && cur_now - s->roster_ms < ROSTER_GAP_MS) { s->roster_due = 1; return; }
    s->roster_due = 0;
    s->roster_ms = cur_now;
    roster_dirty_all(&halls[s->hall], s->slot, -1);
}

/* a look change (MODEL, HUB.md 3.6) goes to every member of the hall as a reliable ROSTER entry, so it has a budget of
   its own besides msgs_per_sec: MODEL_RATE a second, bursts of MODEL_BURST. One over it is not dropped but held (the
   last one wins) and applied when the budget refilled (sess_tick): a player browsing looks costs the hall at most one
   roster update every 2 s, and the look it ends on always arrives. (The game itself sends its look once, when the
   locker's choice is confirmed, and at most one every 3 s: hub_glue.c own_look.) The look an ENTER into its own hall
   brings costs the same budget (on_enter) */
#define MODEL_RATE 0.5
#define MODEL_BURST 3.0
static void model_apply(Sess* s, uint64_t now)
{
    if (!s->model_pend) return;
    s->t_model = bucket(s->t_model, &s->f_model, now, MODEL_RATE, MODEL_BURST);
    if (s->t_model < 1) return;
    s->t_model -= 1;
    s->model_pend = 0;
    if (!memcmp(&s->model, &s->model_next, sizeof(s->model))) return;
    s->model = s->model_next;
    roster_changed(s);
}

/* ---------------------------------------------------------------- games and proposals */
static void prop_close(Prop* p, int reason, uint64_t now);
static void game_unlist(Sess* s)
{
    Game* g;
    int i;
    if (!s->game) return;
    g = &games[s->game - 1];
    for (i = 0; i < cfg.max_players; i++)   /* join requests to it: the game is gone */
        if (props[i].pid && props[i].kind == HUB_K_JOIN && props[i].game_id == g->id && props[i].state == P_PENDING) prop_close(&props[i], HUB_A_GONE, cur_now);
    memset(g, 0, sizeof(*g));
    s->game = 0;
    st.games--;
    roster_changed(s);
}

static void result(Sess* to, const Prop* p, int answer, const HubCard* card, uint64_t now)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_RESULT; m.cid = p->cid; m.pid = p->pid; m.answer = (uint8_t)answer;
    if (card) m.card = *card;
    msg(to, &m, 0, now);
}
static void closed(Sess* to, uint32_t pid, int reason, uint64_t now)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_CLOSED; m.pid = pid; m.answer = (uint8_t)reason;
    msg(to, &m, 0, now);
}
static Sess* side(int i, uint32_t sid) { Sess* s = &ss[i]; return s->sid == sid ? s : NULL; }
/* end a proposal: the proposer gets a RESULT first while it has none (pending), both a CLOSED */
static void prop_close(Prop* p, int reason, uint64_t now)
{
    Sess* a = side(p->from, p->from_sid);
    Sess* b = side(p->to, p->to_sid);
    Prop c = *p;
    memset(p, 0, sizeof(*p));   /* first: the messages below may end a session, which looks here again */
    st.proposals--;
    if (c.state == P_HANDED) reason = HUB_A_ACCEPT;   /* a handed proposal ends as accepted, whoever leaves (counted at the handoff) */
    else st.props[reason < 11 ? reason : 0]++;
    if (a && a->prop == (int)(p - props) + 1) a->prop = 0;
    V("proposal %08x closed (%d)", c.pid, reason);
    if (a) {
        if (c.state == P_PENDING) result(a, &c, reason, NULL, now);
        closed(a, c.pid, reason, now);
    }
    if (b) closed(b, c.pid, reason, now);
}
static Prop* prop_by_pid(uint32_t pid)
{
    int i;
    for (i = 0; pid && i < cfg.max_players; i++)   /* ponytail: a scan (proposals are rare); a pid index if they are not */
        if (props[i].pid == pid) return &props[i];
    return NULL;
}
static int pending_for(int target)
{
    int i, n = 0;
    for (i = 0; i < cfg.max_players; i++)
        if (props[i].pid && props[i].to == target && props[i].to_sid == ss[target].sid && props[i].state == P_PENDING) n++;
    return n;
}
static int declined(const uint8_t from[16], const uint8_t to[16], uint64_t now)
{
    int i;
    for (i = 0; i < ndecl; i++)
        if (decls[i].until > now && !memcmp(decls[i].from, from, 16) && !memcmp(decls[i].to, to, 16)) return 1;
    return 0;
}

/* ---------------------------------------------------------------- sessions */
static void sess_end(Sess* s, int bye, uint64_t now, const char* why)
{
    int i;
    uint32_t sid;
    if (!s->sid) return;
    if (bye >= 0) {
        HubMsg m;
        memset(&m, 0, sizeof(m));
        m.type = HUB_BYE; m.reason = (uint16_t)bye;
        msg(s, &m, 0, now);
    }
    st.ended[bye >= 0 && bye < 5 ? bye : 0]++;
    V("session %s ended: %s", idshort(s->card.id), why);
    sid = s->sid;
    s->sid = 0;   /* ending: nothing below sends to it (side() misses it, msg() refuses), nor ends it a second time */
    hall_leave(s, now);
    game_unlist(s);
    for (i = 0; i < cfg.max_players; i++) {
        Prop* p = &props[i];
        if (!p->pid) continue;
        if ((p->from == idx(s) && p->from_sid == sid) || (p->to == idx(s) && p->to_sid == sid)) {
            prop_close(p, HUB_A_GONE, now);
        }
    }
    for (i = 0; i < s->nq; i++) free(s->q[i].b);
    crypto_wipe(s, sizeof(*s));
    nss--;
    st.sessions = nss;
}

/* every place taken (a hall's, or max_players): for the player `id` the session idle longest gives its own up, once
   nothing came from its player for idle_timeout (0: never): no step, no request, only the client's keepalives and the same
   pose. Not one with a game listed or a proposal open: it waits for others. Its index, -1 none. BYE TIMEOUT: a game still
   there connects again by itself and waits for a free place; for idle_timeout it pushes nobody out in turn (its ID is
   kept here), or one newcomer sent every idle player through a reconnect, one after the other */
static int idle_end(int in_hall, const uint8_t id[16], uint64_t now)
{
    int i, best = -1;
    for (i = 0; i < IDLE_N; i++)
        if (idles[i].until > now && !memcmp(idles[i].id, id, 16)) return -1;
    for (i = 0; cfg.idle_timeout && i < cfg.max_players; i++) {
        const Sess* s = &ss[i];
        if (!s->sid || s->game || s->prop || now - s->act_ms < (uint64_t)cfg.idle_timeout * 1000) continue;
        if (in_hall && (!s->hall || halls[s->hall].closing || halls[s->hall].count > pph())) continue;   /* (its place would not be free) */
        if (best < 0 || s->act_ms < ss[best].act_ms) best = i;
    }
    if (best >= 0) {
        memcpy(idles[idle_at].id, ss[best].card.id, 16);
        idles[idle_at].until = now + (uint64_t)cfg.idle_timeout * 1000;
        idle_at = (idle_at + 1) % IDLE_N;
        sess_end(&ss[best], HUB_B_TIMEOUT, now, "idle, its place was needed");
    }
    return best;
}

static void acked(Sess* s, uint32_t ack, uint32_t bits, uint64_t now)
{
    int i, k = 0;
    if (ack > s->tx_rseq) return;   /* an acknowledgement of what was never sent: ignored (a forged one kept a queue empty) */
    for (i = 0; i < s->nq; i++) {
        Rel* r = &s->q[i];
        uint32_t d = r->rseq - ack - 2;
        if (r->rseq <= ack || (r->rseq >= ack + 2 && d < 32 && (bits >> d & 1))) {
            if (r->sent_ms && r->sent_ms == r->first_ms) {   /* sent once: a clean round trip */
                double t = (double)(now - r->sent_ms);
                s->rtt = s->rtt ? 0.875 * s->rtt + 0.125 * t : t;
            }
            if (r->type == HUB_HANDOFF_IN) {   /* the guest has the handoff (HUB.md 3.8) */
                Prop* p = prop_by_pid(r->tag);
                if (p && p->state == P_ACCEPTED) {
                    Sess* a = side(p->from, p->from_sid);
                    /* kept open for handoff_timeout more, for a re-handoff; then CLOSED ACCEPT to both (or at
                       once when either side leaves: the guest does, to join). The proposer is free again now. */
                    p->state = P_HANDED;
                    st.props[HUB_A_ACCEPT]++;
                    if (a && a->prop == (int)(p - props) + 1) a->prop = 0;
                }
            }
            if (r->type == HUB_HANDOFF_IN) {   /* (each handoff, a re-handoff too, restarts the wait) */
                Prop* p = prop_by_pid(r->tag);
                if (p && p->state == P_HANDED) p->deadline = now + (uint64_t)cfg.handoff_timeout * 1000;
            }
            free(r->b);
            continue;
        }
        s->q[k++] = *r;
    }
    s->nq = k;
}

/* a reliable rseq received: 1 new (process it), 0 a duplicate or beyond the window */
static int rx_new(Sess* s, uint32_t r)
{
    uint32_t d = r - s->rx_ack - 1;
    if (r <= s->rx_ack || d >= 33) return 0;
    if (s->rx_bits >> d & 1) return 0;
    s->rx_bits |= 1ull << d;
    while (s->rx_bits & 1) { s->rx_bits >>= 1; s->rx_ack++; }
    return 1;
}

/* ---------------------------------------------------------------- bans */
static Ban* ban_find(int hide, const uint8_t id[16], const uint8_t* iph, int64_t t)
{
    int i;
    for (i = 0; i < nbans; i++) {
        Ban* b = &bans[i];
        if (b->hide != hide || b->expiry <= t) continue;
        if (!memcmp(b->id, id, 16) || (iph && b->has_ip && !memcmp(b->iph, iph, 16))) return b;
    }
    return NULL;
}
static int ban_add(int hide, const uint8_t id[16], int64_t expiry, const uint8_t* iph)
{
    Ban* b = NULL;
    int i;
    for (i = 0; i < nbans; i++)
        if (bans[i].hide == hide && !memcmp(bans[i].id, id, 16)) b = &bans[i];
    if (!b) {
        if (nbans == bans_cap) {
            int nc = bans_cap ? 2 * bans_cap : 64;
            Ban* n = nbans < 1000000 ? realloc(bans, nc * sizeof(Ban)) : NULL;
            if (!n) return 0;
            bans = n;
            bans_cap = nc;
        }
        b = &bans[nbans++];
        memset(b, 0, sizeof(*b));
        b->hide = hide;
        memcpy(b->id, id, 16);
    }
    b->expiry = expiry;
    if (iph) { b->has_ip = 1; memcpy(b->iph, iph, 16); }
    bans_dirty = 1;
    return 1;
}
static int ban_del(int hide, const uint8_t id[16])
{
    int i, n = 0;
    for (i = 0; i < nbans; i++)
        if (bans[i].hide == hide && !memcmp(bans[i].id, id, 16)) { bans[i--] = bans[--nbans]; n++; }
    if (n) bans_dirty = 1;
    return n;
}
int hub_bans_load(const char* t)
{
    int bad = 0;
    while (*t) {
        char line[200], kind[8], idh[40], iph[40];
        long long exp;
        uint8_t id[16], ih[16];
        int n = (int)strcspn(t, "\n"), k;
        snprintf(line, sizeof(line), "%.*s", n < 199 ? n : 199, t);
        t += n + (t[n] != 0);
        if (!line[0] || line[0] == '#') continue;
        if (sscanf(line, "salt %39s", idh) == 1) { if (hub_id_parse(idh, ih)) memcpy(ipsalt, ih, 16); else bad++; continue; }
        iph[0] = 0;
        k = sscanf(line, "%7s %39s %lld %39s", kind, idh, &exp, iph);
        if (k < 3 || (strcmp(kind, "ban") && strcmp(kind, "hide")) || !hub_id_parse(idh, id) || (k == 4 && !hub_id_parse(iph, ih))) { bad++; continue; }
        if (!ban_add(!strcmp(kind, "hide"), id, exp, k == 4 ? ih : NULL)) bad++;
    }
    bans_dirty = 0;
    return bad;
}
int hub_bans_dirty(void) { return bans_dirty; }
void hub_bans_saved(void) { bans_dirty = 0; }
int hub_bans_text(char* o, int cap)
{
    int i, k = 0;
    char salt[33];
    hub_id_hex(ipsalt, salt);
    k += snprintf(o, cap, "# recvx-hub bans: ban|hide ID expiry-unix [ip-hash] (written by the hub)\nsalt %s\n", salt);
    for (i = 0; i < nbans && k < cap; i++) {
        char id[33], ih[33];
        hub_id_hex(bans[i].id, id);
        hub_id_hex(bans[i].iph, ih);
        k += snprintf(o + k, cap - k, "%s %s %lld%s%s\n", bans[i].hide ? "hide" : "ban", id, (long long)bans[i].expiry,
                      bans[i].has_ip ? " " : "", bans[i].has_ip ? ih : "");
    }
    return k < cap ? k : -1;
}

/* ---------------------------------------------------------------- handshake */
static void on_hello(const RdvAddr* from, const HubMsg* q, uint64_t now)
{
    HubMsg m;
    uint8_t b[HUB_CHALLENGE_LEN];
    int n;
    st.hellos++;
    eph_now(now);
    memset(&m, 0, sizeof(m));
    m.type = HUB_CHALLENGE;
    m.nonce = q->nonce;
    rdv_cookie(secret, from, (uint32_t)(now / 60000), m.cookie);
    memcpy(m.epk, eph[0].pk, 32);
    m.key_index = (uint8_t)kidx;
    memcpy(m.spk, pkeys[kidx], 32);
    if ((n = hub_build(b, sizeof(b), &m, NULL))) send_raw(from, b, n);
}

static void welcome(Sess* s, uint64_t now)
{
    HubMsg m;
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal k = { s->sc, s->sid, 0, 1 };
    int n;
    memset(&m, 0, sizeof(m));
    m.type = HUB_WELCOME;
    memcpy(m.id, s->card.id, 16);
    snprintf(m.build, sizeof(m.build), "%.11s", hub_proc.version && hub_build_ok(hub_proc.version) ? hub_proc.version : "0");
    m.region = (uint8_t)cfg.region; m.pose_hz = (uint8_t)cfg.pose_hz; m.poses_hz = (uint8_t)cfg.poses_hz; m.ghosts_k = (uint8_t)cfg.ghosts_k;
    m.players_per_hall = (uint8_t)cfg.players_per_hall; m.wflags = s->restricted ? HUB_WF_RESTRICTED : 0;
    if (hub_tx_plain && (n = hub_build(b, sizeof(b), &m, NULL))) hub_tx_plain(&s->addr, b, n);
    if ((n = hub_build(b, sizeof(b), &m, &k))) send_raw(&s->addr, b, n);
}

static void on_auth(const RdvAddr* from, const uint8_t* buf, int n, HubMsg* q, uint64_t now)
{
    uint8_t ck[16], iph[16], id[16];
    HubKeys keys;
    HubSeal k = { 0 };
    const uint8_t* epk = NULL;
    int i, same_ip = 0, free_i = -1;
    Ban* ban;
    st.auths++;
    eph_now(now);
    for (i = 0; i < 2 && !epk; i++) {   /* the cookie of this or the previous minute picks the ephemeral key */
        uint32_t mi = (uint32_t)(now / 60000) - i;
        rdv_cookie(secret, from, mi, ck);
        if (!crypto_verify16(ck, q->cookie) && (eph[0].minute == mi || eph[1].minute == mi)) epk = eph[0].minute == mi ? eph[0].sk : eph[1].sk;
    }
    if (!epk) { st.drop_cookie++; send_error(from, HUB_E_COOKIE, 0, q->nonce, now); V("AUTH with a stale cookie%s%s", WHO(from)); return; }
    if (!auth_ok(from, now)) return;   /* (the cookie first: only an address that got the CHALLENGE pays, and the total) */
    for (i = 0; i < cfg.max_players; i++)   /* a repeated AUTH (its WELCOME was lost): the same WELCOME */
        if (ss[i].sid && !crypto_verify32(ss[i].epk, q->epk)) {   /* ponytail: a scan, AUTH is rate-limited; an index if it shows */
            HubMsg r;
            k.key = ss[i].cs;   /* the same cookie gave the same keys: it opens with the session's */
            if (same_addr(&ss[i].addr, from) && hub_parse(buf, n, &r, &k) == HUB_AUTH) welcome(&ss[i], now);
            else st.drop_auth++;
            return;
        }
    {
        uint8_t spk_e[32];
        crypto_x25519_public_key(spk_e, epk);
        if (!hub_server_keys(&keys, skeys[kidx], pkeys[kidx], epk, spk_e, q->epk, q->cookie)) { st.drop_auth++; send_error(from, HUB_E_AUTH, 0, q->nonce, now); return; }
        k.key = keys.cs;
        if (hub_parse(buf, n, q, &k) != HUB_AUTH) { st.drop_auth++; crypto_wipe(&keys, sizeof(keys)); send_error(from, HUB_E_AUTH, 0, q->nonce, now); return; }
        if (!hub_auth_check(q, spk_e, pkeys[kidx])) { st.drop_auth++; crypto_wipe(&keys, sizeof(keys)); send_error(from, HUB_E_AUTH, 0, q->nonce, now); return; }
        hub_id_of(q->auth.ipk, id);
        ip_hash(from, iph);
        if ((ban = ban_find(0, id, iph, unix_s(now)))) {   /* (after the signature: only the ID's owner learns of its ban) */
            st.drop_banned++;
            crypto_wipe(&keys, sizeof(keys));
            send_error(from, HUB_E_BANNED, (uint32_t)(ban->expiry - unix_s(now)), q->nonce, now);
            V("a banned player %s%s%s", idshort(id), WHO(from));
            return;
        }
    }
    if (!hub_name_ok(q->auth.name)) { crypto_wipe(&keys, sizeof(keys)); send_error(from, HUB_E_NAME, 0, q->nonce, now); return; }
    if (!hub_build_ok(q->auth.build)) { st.drop_invalid++; crypto_wipe(&keys, sizeof(keys)); send_error(from, HUB_E_AUTH, 0, q->nonce, now); return; }
    for (i = 0; i < cfg.max_players; i++)   /* the same ID again (a restart of the game): the old session goes */
        if (ss[i].sid && !memcmp(ss[i].card.id, id, 16)) sess_end(&ss[i], HUB_B_NORMAL, now, "replaced by a new session");
    for (i = 0; i < cfg.max_players; i++) {
        if (!ss[i].sid) { if (free_i < 0) free_i = i; continue; }
        if (!memcmp(ss[i].addr.ip, from->ip, 4)) same_ip++;
    }
    if (free_i < 0 && same_ip < cfg.sessions_per_ip) free_i = idle_end(0, id, now);
    if (free_i < 0 || same_ip >= cfg.sessions_per_ip) {
        st.drop_busy++;
        crypto_wipe(&keys, sizeof(keys));
        send_error(from, HUB_E_FULL, free_i < 0 ? (uint32_t)cfg.max_players : (uint32_t)cfg.sessions_per_ip, q->nonce, now);
        LOG("limit: %s%s%s", free_i < 0 ? "max_players reached" : "sessions_per_ip reached", WHO(from));
        return;
    }
    {
        Sess* s = &ss[free_i];
        uint16_t rnd = 0;
        memset(s, 0, sizeof(*s));
        do { if (!rdv_random(&rnd, 2)) rnd = (uint16_t)now; } while (!rnd);
        s->sid = (uint32_t)rnd << 16 | (uint32_t)(free_i + 1);   /* ponytail: 16 random bits + the index; the MAC protects it anyway */
        s->addr = *from;
        memcpy(s->cs, keys.cs, 32);
        memcpy(s->sc, keys.sc, 32);
        crypto_wipe(&keys, sizeof(keys));
        memcpy(s->epk, q->epk, 32);
        memcpy(s->card.id, id, 16);
        memcpy(s->card.ipk, q->auth.ipk, 32);
        memcpy(s->card.hpk, q->auth.hpk, 32);
        memcpy(s->card.sig, q->auth.card_sig, 64);
        memcpy(s->name, q->auth.name, HUB_NAME_LEN);
        memcpy(s->build, q->auth.build, HUB_BUILD_LEN);
        s->coop_ver = q->auth.coop_ver; s->rdv_ver = q->auth.rdv_ver; s->plat = q->auth.plat;
        s->restricted = ban_find(1, id, iph, unix_s(now)) != NULL;
        s->last_rx = s->last_tx = s->created = s->act_ms = now;
        s->t_msg = 2.0 * cfg.msgs_per_sec; s->t_in = 2048.0 * cfg.in_kbps; s->t_out = 2048.0 * cfg.out_kbps; s->t_pose = 1.5 * cfg.pose_hz;
        s->t_list = cfg.list_per_min; s->t_prop = cfg.proposals_per_min; s->t_model = MODEL_BURST;
        s->f_msg = s->f_in = s->f_out = s->f_pose = s->f_list = s->f_prop = s->f_model = now;
        nss++;
        st.sessions = nss;
        st.sessions_total++;
        V("session %s (%s) started%s%s", idshort(id), s->restricted ? "restricted" : "normal", WHO(from));
        welcome(s, now);
    }
}

/* ---------------------------------------------------------------- presence */
static int in_bounds(const HubPose* p)
{
    int i, m = HUB_HALL_MARGIN * 16;
    for (i = 0; i < HUB_HALL_NBOX; i++) {
        const HubBox* b = &hub_hall_boxes[i];
        if (p->x >= b->x0 * 16 - m && p->x <= b->x1 * 16 + m && p->z >= b->z0 * 16 - m && p->z <= b->z1 * 16 + m &&
            p->y >= b->y0 * 16 - m && p->y <= b->y1 * 16 + m) return 1;
    }
    return 0;
}
static int64_t dist2(int x0, int y0, int z0, int x1, int y1, int z1)
{
    int64_t dx = x1 - x0, dy = y1 - y0, dz = z1 - z0;
    return dx * dx + dy * dy + dz * dz;
}
static int isqrt64(int64_t v) { int64_t r = 0, b = 1ll << 40; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (int)r; }

static void pose_fail(Sess* s, int speed, uint64_t now)
{
    if (speed) st.drop_pose_speed++; else st.drop_pose_bounds++;
    if (now - s->fail_start >= 60000) { s->fail_start = now; s->pose_fails = 0; }
    if (++s->pose_fails >= 50) {
        LOG("session %s kicked: 50 bad poses in a minute", idshort(s->card.id));
        st.kicked++;
        sess_end(s, HUB_B_KICKED, now, "bad poses");
    }
}

static void on_pose(Sess* s, HubMsg* q, uint64_t now)
{
    HubPose p = q->pose;
    s->t_pose = bucket(s->t_pose, &s->f_pose, now, 1.5 * cfg.pose_hz, 1.5 * cfg.pose_hz);
    if (s->t_pose < 1) { st.drop_msg_rate++; return; }
    s->t_pose -= 1;
    if (!s->hall) return;
    p.flags &= HUB_PF_ALL;
    p.emote = 0;
    if (!in_bounds(&p) || p.motion >= HUB_MOTION_MAX) { pose_fail(s, 0, now); return; }
    if (!s->has_pose) {   /* the first pose after an entry: at a spawn point */
        int i, ok = 0;
        for (i = 0; i < HUB_HALL_NSPAWN; i++)
            if (dist2(p.x, p.y, p.z, hub_hall_spawns[i].x * 16, hub_hall_spawns[i].y * 16, hub_hall_spawns[i].z * 16) <= (int64_t)SPAWN_R * SPAWN_R) ok = 1;
        if (!ok) { pose_fail(s, 0, now); return; }
        s->t_dist = SPEED;
        s->f_pose = now;
    } else {
        /* the speed check as a distance budget: 45 units/s of server time, at most one second
           saved (so poses that arrive bunched after a network hiccup pass, a teleport does not),
           plus one 60-unit allowance per 5 s */
        int d = isqrt64(dist2(s->pose.x, s->pose.y, s->pose.z, p.x, p.y, p.z));
        s->t_dist += (double)(now - s->pose_ms) * SPEED / 1000.0;
        if (s->t_dist > SPEED) s->t_dist = SPEED;
        if (d <= s->t_dist) s->t_dist -= d;
        else if (d <= ALLOW && now - s->allow_ms >= 5000) s->allow_ms = now;
        else { pose_fail(s, 1, now); return; }
    }
    if (!s->has_pose || p.x != s->pose.x || p.y != s->pose.y || p.z != s->pose.z || p.ay != s->pose.ay) s->act_ms = now;
    if (!!(p.flags & HUB_PF_MENU) != s->menu) { s->menu = !!(p.flags & HUB_PF_MENU); roster_changed(s); }
    s->pose = p;
    s->pose_ms = now;
    s->has_pose = 1;
}

static void on_enter(Sess* s, HubMsg* q, uint64_t now)
{
    int target = q->hall, was = s->hall;
    if (!hub_model_ok(&q->model)) { st.drop_invalid++; return; }
    if (was && target == was) {   /* its own hall again (a refresh: the game's pose jumped). It alone starts over and hears
                                     the roster again, at its own cost; the others keep its entry, and a new look in it
                                     goes the way of a MODEL (its budget, or a repeated ENTER told the whole hall each time) */
        if (memcmp(&s->model, &q->model, sizeof(s->model))) {
            s->model_next = q->model;
            s->model_pend = 1;
            model_apply(s, now);
            if (s->model_pend) st.model_held++;
        }
        hall_start(s, now);
        return;
    }
    s->model = q->model;
    if (was) {   /* a switch (HUB.md 2.4) */
        uint64_t cd = (uint64_t)cfg.switch_cooldown * 1000;
        if (now - s->switch_win >= 60000) { s->switch_win = now; s->switches = 0; }
        if (now - s->switch_ms < cd) { st.switch_rate++; fail(s, HUB_E_RATE, (uint32_t)((cd - (now - s->switch_ms) + 999) / 1000), now); return; }
        if (s->switches >= cfg.switches_per_min) {
            st.switch_rate++;
            fail(s, HUB_E_RATE, (uint32_t)((60000 - (now - s->switch_win) + 999) / 1000), now);
            return;
        }
    }
    if (target == HUB_HALL_NEW) {   /* (M6) an older game's NEW HALL: players no longer open halls. Entering, it is
                                       automatic placement; a switch is refused with HALLS_FULL, which that game shows as
                                       "No new hall can open now." (the player stays where it is) */
        if (was) { st.switch_full++; fail(s, HUB_E_HALLS_FULL, (uint32_t)(cfg.halls * cfg.players_per_hall), now); return; }
        target = HUB_HALL_AUTO;
    }
    halls_balance(now);   /* (the tick keeps the threshold; this spares a newcomer the wait for it) */
    if (target == HUB_HALL_AUTO) {
        target = auto_hall(was);
        if (!target && !was && idle_end(1, s->card.id, now) >= 0) target = auto_hall(0);
    }
    else if (target > 256 || !halls[target].open || halls[target].closing || halls[target].count >= pph()) {
        if (was) st.switch_full++;
        fail(s, HUB_E_HALL_FULL, 0, now);
        return;
    }
    if (!target) {
        st.halls_full++;
        if (was) st.switch_full++;
        else s->full_ms = now;
        fail(s, HUB_E_HALLS_FULL, (uint32_t)(cfg.halls * cfg.players_per_hall), now);
        return;
    }
    if (was) { st.switch_ok++; s->switches++; hall_leave(s, now); }
    s->switch_ms = now;
    hall_enter(s, target, now);
    V("session %s in hall %d", idshort(s->card.id), target);
}

static void on_halls_req(Sess* s, uint64_t now)
{
    HubMsg m;
    int i;
    if (s->halls_req_ms && now - s->halls_req_ms < 1000) { st.drop_msg_rate++; return; }
    s->halls_req_ms = now;
    memset(&m, 0, sizeof(m));
    m.type = HUB_HALLS;
    m.halls = (uint16_t)cfg.halls;
    m.capacity = (uint8_t)cfg.players_per_hall;
    /* hflags 0: its flag 1 (a new hall can open) was for NEW HALL, which players no longer have (M6) */
    for (i = 1; i <= 256; i++)
        if (halls[i].open) {
            HubHallEnt* e = &m.e.hall_list[m.n++];
            e->hall = (uint16_t)i;
            e->count = (uint8_t)halls[i].count;
            e->flags = (halls[i].count >= pph() ? HUB_HF_FULL : 0) | (halls[i].closing ? HUB_HF_CLOSING : 0);
        }
    msg(s, &m, 0, now);
}

/* every member of hall h: the K nearest others' newest poses, trimmed to the out budget */
static void send_poses(Hall* h, uint64_t now)
{
    int i, j;
    for (i = 0; i < 32; i++) {
        Sess* s;
        HubMsg m;
        int64_t d[32];
        int c[32], nc = 0, k, fit;
        if (!h->m[i]) continue;
        s = &ss[h->m[i] - 1];
        for (j = 0; j < 32; j++) {
            Sess* o;
            if (j == i || !h->m[j]) continue;
            o = &ss[h->m[j] - 1];
            if (!o->has_pose || now - o->pose_ms >= POSE_STALE_MS) continue;
            d[j] = s->has_pose ? dist2(s->pose.x, s->pose.y, s->pose.z, o->pose.x, o->pose.y, o->pose.z)
                               : dist2(0, 0, 0, o->pose.x, o->pose.y, o->pose.z);
            for (k = nc++; k > 0 && (d[c[k - 1]] > d[j]); k--) c[k] = c[k - 1];   /* by distance, ties by slot (stable) */
            c[k] = j;
        }
        if (nc > cfg.ghosts_k) nc = cfg.ghosts_k;
        s->t_out = bucket(s->t_out, &s->f_out, now, 1024.0 * cfg.out_kbps, 2048.0 * cfg.out_kbps);
        fit = (int)((s->t_out - HUB_OVER - HUB_POSES_HDR) / HUB_POSES_ENT);
        if (fit < nc) { st.drop_out_bw++; nc = fit < 0 ? 0 : fit; if (!nc) continue; }
        if (cfg.total_out_kbps) {
            all_out = bucket(all_out, &all_out_f, now, 1024.0 * cfg.total_out_kbps, 2048.0 * cfg.total_out_kbps);
            fit = (int)((all_out - HUB_OVER - HUB_POSES_HDR) / HUB_POSES_ENT);
            if (fit < nc) { st.drop_total_bw++; nc = fit < 0 ? 0 : fit; if (!nc) continue; }
        }
        memset(&m, 0, sizeof(m));
        m.type = HUB_POSES;
        m.time = (uint32_t)now;
        m.n = nc;
        for (k = 0; k < nc; k++) {
            Sess* o = &ss[h->m[c[k]] - 1];
            uint64_t age = (now - o->pose_ms) / 4;
            m.e.poses[k].slot = (uint8_t)c[k];
            m.e.poses[k].age = (uint8_t)(age > 255 ? 255 : age);
            m.e.poses[k].pose = o->pose;
        }
        msg(s, &m, 0, now);
        st.poses_bytes += hub_size(HUB_POSES, nc);
        h->bytes += hub_size(HUB_POSES, nc);
    }
}

/* ---------------------------------------------------------------- list */
static int listable(const Game* g, const Sess* viewer)
{
    const Sess* host = &ss[g->sess];
    return g->id && host != viewer && !host->restricted && g->p.used < g->p.max && g->p.coop_ver == viewer->coop_ver &&
           g->p.rdv_ver == viewer->rdv_ver;
}
static int game_taken(uint32_t id, int except)
{
    int k;
    for (k = 0; k < cfg.max_games; k++)
        if (k != except && games[k].id == id) return 1;
    return 0;
}
static void on_publish(Sess* s, HubMsg* q, uint64_t now)
{
    HubMsg m;
    Game* g;
    int i, same_ip = 0;
    memset(&m, 0, sizeof(m));
    m.type = HUB_PUBLISHED;
    if (!hub_setup_ok(&q->pub.setup) || q->pub.max != 2 || q->pub.used < 1 || q->pub.used > q->pub.max || q->pub.state > 1 ||
        !hub_build_ok(q->pub.build)) { st.drop_invalid++; return; }
    if (s->restricted) { m.result = HUB_E_RESTRICTED; msg(s, &m, 0, now); return; }
    if (!s->game) {
        for (i = 0; i < cfg.max_games; i++)
            if (games[i].id && !memcmp(ss[games[i].sess].addr.ip, s->addr.ip, 4)) same_ip++;
        if (same_ip >= cfg.games_per_ip) { m.result = HUB_E_TOO_MANY; msg(s, &m, 0, now); return; }
        for (i = 0; i < cfg.max_games && games[i].id; i++) ;
        if (i == cfg.max_games) { m.result = HUB_E_FULL; msg(s, &m, 0, now); return; }
        g = &games[i];
        memset(g, 0, sizeof(*g));
        do {   /* ponytail: random ids, unique among the listed; "not reused within an hour" holds by chance (2^-32) */
            if (!rdv_random(&g->id, 4)) g->id = (uint32_t)now * 2654435761u;
        } while (!g->id || game_taken(g->id, i));
        g->sess = idx(s);
        g->listed_ms = now;
        s->game = i + 1;
        st.games++;
        st.published_total++;
        V("session %s listed a game", idshort(s->card.id));
    }
    g = &games[s->game - 1];
    g->p = q->pub;
    g->p.coop_ver = s->coop_ver;   /* the versions it said at AUTH: one truth */
    g->p.rdv_ver = s->rdv_ver;
    roster_changed(s);
    m.game_id = g->id;
    msg(s, &m, 0, now);
}

static int newest_first(const void* a, const void* b)   /* by listed_ms, newest first; ties by slot (a stable order) */
{
    const Game *x = &games[*(const int*)a], *y = &games[*(const int*)b];
    return x->listed_ms != y->listed_ms ? (x->listed_ms < y->listed_ms ? 1 : -1) : *(const int*)a - *(const int*)b;
}
static void on_list_req(Sess* s, HubMsg* q, uint64_t now)
{
    static HubMsg m;   /* (large: the entries) */
    static int idxs[65536];   /* (max_games <= 65535) */
    int i, total = 0, pages, first;
    s->t_list = bucket(s->t_list, &s->f_list, now, cfg.list_per_min / 60.0, cfg.list_per_min);
    if (s->t_list < 1) { st.drop_msg_rate++; return; }
    s->t_list -= 1;
    memset(&m, 0, sizeof(m));
    m.type = HUB_LIST;
    m.req = q->req;
    m.page = q->page;
    for (i = 0; i < cfg.max_games; i++)
        if (listable(&games[i], s)) idxs[total++] = i;
    qsort(idxs, total, sizeof(int), newest_first);   /* (an insertion sort was O(games^2) a request) */
    if (total > 4096) total = 4096;   /* ponytail: the newest 4096 listable games are pageable; more is far beyond a hub's size */
    pages = (total + HUB_LIST_MAX - 1) / HUB_LIST_MAX;
    m.pages = (uint16_t)pages;
    m.total = (uint16_t)(total > 65535 ? 65535 : total);
    first = q->page * HUB_LIST_MAX;
    for (i = first; i < total && m.n < HUB_LIST_MAX; i++) {
        Game* g = &games[idxs[i]];
        HubGame* e = &m.e.games[m.n++];
        Sess* h = &ss[g->sess];
        uint64_t age = (now - g->listed_ms) / 1000;
        e->game_id = g->id;
        memcpy(e->host, h->card.id, 16);
        memcpy(e->name, h->name, HUB_NAME_LEN);
        e->coop_ver = g->p.coop_ver; e->rdv_ver = g->p.rdv_ver; e->plat = g->p.plat;
        memcpy(e->build, g->p.build, HUB_BUILD_LEN);
        e->setup = g->p.setup;
        e->used = g->p.used; e->max = g->p.max; e->state = g->p.state;
        e->age = (uint16_t)(age > 65535 ? 65535 : age);
        e->region = (uint8_t)cfg.region;
    }
    msg(s, &m, 0, now);
}

/* ---------------------------------------------------------------- proposals (HUB.md 3.8) */
static void on_propose(Sess* s, HubMsg* q, uint64_t now)
{
    Prop pr, *p;
    Sess* t = NULL;
    HubMsg m;
    int i;
    memset(&pr, 0, sizeof(pr));
    pr.cid = q->cid;
    if (q->kind != HUB_K_JOIN && q->kind != HUB_K_INVITE) { st.drop_invalid++; return; }
    if (s->restricted) { result(s, &pr, HUB_A_RESTRICTED, NULL, now); return; }
    s->t_prop = bucket(s->t_prop, &s->f_prop, now, cfg.proposals_per_min / 60.0, cfg.proposals_per_min);
    if (s->t_prop < 1) { fail(s, HUB_E_RATE, q->cid, now); return; }
    /* (and twice that for all players of its address together: a new session or a new ID is no new budget) */
    if (!addr_ok(prop_ip, &s->addr, 2 * cfg.proposals_per_min / 60.0, 2 * cfg.proposals_per_min, now)) { fail(s, HUB_E_RATE, q->cid, now); return; }
    s->t_prop -= 1;
    if (s->prop) { result(s, &pr, HUB_A_BUSY, NULL, now); return; }
    if (q->kind == HUB_K_JOIN) {
        Game* g = NULL;
        for (i = 0; i < cfg.max_games; i++)
            if (q->game_id && games[i].id == q->game_id) g = &games[i];
        if (!g || g->sess == idx(s) || ss[g->sess].restricted) { fail(s, HUB_E_NO_GAME, q->cid, now); return; }
        if (g->p.used >= g->p.max) { result(s, &pr, HUB_A_FULL, NULL, now); return; }
        t = &ss[g->sess];
        pr.game_id = g->id;
    } else {
        for (i = 0; i < cfg.max_players && !t; i++)   /* ponytail: a scan by ID (invites are rare) */
            if (ss[i].sid && !memcmp(ss[i].card.id, q->id, 16)) t = &ss[i];
        if (!t || t == s) { result(s, &pr, HUB_A_GONE, NULL, now); return; }
    }
    if (t->coop_ver != s->coop_ver || t->rdv_ver != s->rdv_ver) { result(s, &pr, HUB_A_INCOMPATIBLE, NULL, now); return; }
    if (declined(s->card.id, t->card.id, now) || pending_for(idx(t)) >= cfg.pending_per_target || t->nq == QMAX) {   /* (a full
                                                    queue: its PROPOSAL_IN would be dropped, msg; the proposer is told now) */
        result(s, &pr, HUB_A_BUSY, NULL, now);
        return;
    }
    for (i = 0; i < cfg.max_players && props[i].pid; i++) ;
    if (i == cfg.max_players) { result(s, &pr, HUB_A_BUSY, NULL, now); return; }
    p = &props[i];
    *p = pr;
    do { if (!rdv_random(&p->pid, 4)) p->pid = (uint32_t)(now * 2654435761u); } while (!p->pid || prop_by_pid(p->pid) != p);
    p->kind = q->kind;
    p->state = P_PENDING;
    p->from = idx(s); p->from_sid = s->sid;
    p->to = idx(t); p->to_sid = t->sid;
    p->deadline = now + (uint64_t)cfg.proposal_timeout * 1000;
    s->prop = i + 1;
    st.proposals++;
    V("proposal %08x (%s) from %s to %s", p->pid, p->kind == HUB_K_JOIN ? "join" : "invite", idshort(s->card.id), idshort(t->card.id));
    memset(&m, 0, sizeof(m));
    m.type = HUB_PROPOSAL_IN;
    m.pid = p->pid; m.kind = (uint8_t)p->kind; m.plat = s->plat;
    memcpy(m.name, s->name, HUB_NAME_LEN);
    m.card = s->card;
    if (p->kind == HUB_K_INVITE && s->game) { m.pflags = 1; m.setup = games[s->game - 1].p.setup; }
    msg(t, &m, 0, now);
}

static void on_reply(Sess* s, HubMsg* q, uint64_t now)
{
    Prop* p = prop_by_pid(q->pid);
    Sess* a;
    if (!p || p->to != idx(s) || p->to_sid != s->sid || p->state != P_PENDING) { fail(s, HUB_E_NOT_YOURS, q->pid, now); return; }
    a = side(p->from, p->from_sid);
    if (q->answer != HUB_A_ACCEPT) {
        Decl* d = &decls[ndecl < DECL_N ? ndecl++ : (int)(now % DECL_N)];   /* full: one replaced */
        if (a) memcpy(d->from, a->card.id, 16);
        memcpy(d->to, s->card.id, 16);
        d->until = now + (uint64_t)cfg.decline_cooldown * 1000;
        prop_close(p, HUB_A_DECLINE, now);
        return;
    }
    p->state = P_ACCEPTED;
    p->deadline = now + (uint64_t)cfg.handoff_timeout * 1000;
    if (a) result(a, p, HUB_A_ACCEPT, &s->card, now);
}

static void on_cancel(Sess* s, HubMsg* q, uint64_t now)
{
    Prop* p = s->prop ? &props[s->prop - 1] : NULL;
    if (!p || p->cid != q->cid || p->from_sid != s->sid) return;
    prop_close(p, HUB_A_CANCELLED, now);
}

/* the newest HANDOFF of a proposal to its guest: at most one every HANDOFF_GAP_MS and never while the guest has not
   acknowledged the last (a host sending HANDOFFs in a burst cannot fill the guest's queue); one held meanwhile is
   replaced by a newer one (the newest room code wins, as the guest takes it) and goes from hub_tick */
static void handoff_flush(Prop* p, uint64_t now)
{
    Sess* guest = p->kind == HUB_K_JOIN ? side(p->from, p->from_sid) : side(p->to, p->to_sid);
    HubMsg m;
    int i;
    if (!p->ho_pend) return;
    if (!guest) { p->ho_pend = 0; return; }
    if (p->ho_ms && now - p->ho_ms < HANDOFF_GAP_MS) return;
    for (i = 0; i < guest->nq; i++)
        if (guest->q[i].type == HUB_HANDOFF_IN && guest->q[i].tag == p->pid) return;
    p->ho_pend = 0;
    p->ho_ms = now;
    st.handoffs++;
    memset(&m, 0, sizeof(m));
    m.type = HUB_HANDOFF_IN;
    m.pid = p->pid;
    memcpy(m.blob, p->ho_blob, HUB_BLOB_LEN);   /* passed unchanged: the hub cannot read it */
    msg(guest, &m, p->pid, now);
}
static void on_handoff(Sess* s, HubMsg* q, uint64_t now)
{
    Prop* p = prop_by_pid(q->pid);
    int host_is_target = p && p->kind == HUB_K_JOIN;
    if (!p || (p->state != P_ACCEPTED && p->state != P_HANDED) ||
        (host_is_target ? p->to != idx(s) || p->to_sid != s->sid : p->from != idx(s) || p->from_sid != s->sid)) {
        fail(s, HUB_E_NOT_YOURS, q->pid, now);
        return;
    }
    memcpy(p->ho_blob, q->blob, HUB_BLOB_LEN);
    p->ho_pend = 1;
    handoff_flush(p, now);
}

/* ---------------------------------------------------------------- input */
/* an authentic datagram from an address that is not the session's (NAT rebinding, or its holder forging another
   source: it has the keys). The session does not move on that alone, or one datagram would point everything the hub
   sends (POSES, LIST, resends) at a victim, and free the holder's own address of the per-address limits. The address
   becomes the candidate: it gets a probe, a KEEPALIVE whose time is a random token, plus a copy of an acknowledged
   reliable sequence (a client acknowledges copies at once, so its next datagram is a KEEPALIVE echoing the token).
   The session moves when a KEEPALIVE from the candidate echoes it. Until then the candidate gets no more bytes than
   it sent, and at most one probe every PROBE_GAP_MS; everything else still goes to the session's own address */
static void path_new(Sess* s, const RdvAddr* from, int t, HubMsg* q, int n, uint64_t now)
{
    HubMsg m;
    uint8_t b[HUB_DGRAM_MAX];
    int k1 = hub_size(HUB_KEEPALIVE, 0), k2 = hub_size(HUB_NOTICE, 0);
    if (!s->cand_tok || !same_addr(&s->cand, from)) {
        s->cand = *from;
        s->cand_credit = 0;
        s->cand_ms = 0;
        do { if (!rdv_random(&s->cand_tok, 4)) s->cand_tok = (uint32_t)now * 2654435761u ^ s->sid; } while (!s->cand_tok);
    } else if (t == HUB_KEEPALIVE && q->echo == s->cand_tok) {
        V("session %s moved (NAT rebinding)%s%s", idshort(s->card.id), WHO(from));
        s->addr = *from;
        s->cand_tok = 0;
        q->echo = 0;   /* (no round trip time from it) */
        return;
    }
    s->cand_credit += n;
    if (s->cand_credit > 4.0 * (k1 + k2)) s->cand_credit = 4.0 * (k1 + k2);
    if (s->cand_credit < k1 + k2 || (s->cand_ms && now - s->cand_ms < PROBE_GAP_MS)) return;
    s->cand_credit -= k1 + k2;
    s->cand_ms = now;
    memset(&m, 0, sizeof(m));
    m.type = HUB_KEEPALIVE;
    m.time = s->cand_tok;
    m.echo = s->peer_time;
    if ((n = hub_build(b, sizeof(b), &m, NULL))) seal_to(s, from, b, n);
    memset(&m, 0, sizeof(m));
    m.type = HUB_NOTICE;
    m.rseq = (s->nq ? s->q[0].rseq : s->tx_rseq + 1) - 1;   /* below the oldest unacknowledged: the client has it */
    if (!m.rseq) m.rseq = 0x80000000u;                      /* (none sent yet: one far behind, a copy as well) */
    if ((n = hub_build(b, sizeof(b), &m, NULL))) seal_to(s, from, b, n);
}

static void on_sealed(const RdvAddr* from, const uint8_t* buf, int n, HubMsg* q, uint64_t now)
{
    Sess* s = by_sid(q->sid);
    HubSeal k;
    int t;
    if (!s) {   /* unknown or expired (a hub restart): the client reconnects */
        st.drop_auth++;
        if (pre_ok(from, now)) send_error(from, HUB_E_SESSION, 0, 0, now);
        return;
    }
    if (!same_addr(&s->addr, from) && !pre_ok(from, now)) return;   /* another address pays its own budget for the crypto */
    k = (HubSeal){ s->cs, 0, 0, 0 };
    t = hub_parse(buf, n, q, &k);
    if (t == HUB_BAD_SEAL) { st.drop_auth++; return; }
    if (rdv_replayed(s->rx_top, s->rx_win, q->ctr)) { st.drop_replay++; return; }
    if (t < 0) { st.drop_invalid++; return; }
    rdv_replay_mark(&s->rx_top, &s->rx_win, q->ctr);
    /* authentic from here: budgets (spoofed traffic never drains them) */
    s->t_msg = bucket(s->t_msg, &s->f_msg, now, cfg.msgs_per_sec, 2.0 * cfg.msgs_per_sec);
    s->t_in = bucket(s->t_in, &s->f_in, now, 1024.0 * cfg.in_kbps, 2048.0 * cfg.in_kbps);
    if (s->t_msg < 1) { st.drop_msg_rate++; return; }
    if (s->t_in < n) { st.drop_in_bw++; return; }
    s->t_msg -= 1;
    s->t_in -= n;
    if (!same_addr(&s->addr, from)) path_new(s, from, t, q, n, now);
    s->last_rx = now;
    acked(s, q->ack, q->ack_bits, now);
    if (!s->sid) return;
    if (hub_reserved(t)) { st.drop_reserved++; return; }
    if (q->rseq) {
        if (!hub_reliable(t)) { st.drop_invalid++; return; }
        s->ack_due = 1;
        if (!rx_new(s, q->rseq)) return;   /* a duplicate: acknowledged again, not done again */
        s->act_ms = now;   /* (a request: its player did something) */
    } else if (hub_reliable(t)) { st.drop_invalid++; return; }
    switch (t) {
    case HUB_KEEPALIVE:
        s->peer_time = q->time;
        if (q->echo) { double r = (double)((uint32_t)now - q->echo); if (r >= 0 && r < 10000) s->rtt = s->rtt ? 0.875 * s->rtt + 0.125 * r : r; }
        break;
    case HUB_BYE: sess_end(s, -1, now, "left"); break;
    case HUB_ENTER: on_enter(s, q, now); break;
    case HUB_LEAVE: hall_leave(s, now); break;
    case HUB_MODEL:
        if (!hub_model_ok(&q->model)) { st.drop_invalid++; break; }
        s->model_next = q->model;
        s->model_pend = 1;
        model_apply(s, now);
        if (s->model_pend) st.model_held++;
        break;
    case HUB_POSE: on_pose(s, q, now); break;
    case HUB_HALLS_REQ: on_halls_req(s, now); break;
    case HUB_PUBLISH: on_publish(s, q, now); break;
    case HUB_UNPUBLISH: game_unlist(s); break;
    case HUB_LIST_REQ: on_list_req(s, q, now); break;
    case HUB_PROPOSE: on_propose(s, q, now); break;
    case HUB_REPLY: on_reply(s, q, now); break;
    case HUB_CANCEL: on_cancel(s, q, now); break;
    case HUB_HANDOFF: on_handoff(s, q, now); break;
    default: st.drop_invalid++; break;   /* server-to-client types */
    }
}

static void status_reply(const RdvAddr* from, const HubMsg* q, uint64_t now);
static void oper_reply(const RdvAddr* from, const HubMsg* q, uint64_t now);

void hub_input(const RdvAddr* from, const uint8_t* buf, int n, uint64_t now)
{
    static HubMsg q;   /* (large) */
    int t;
    cur = cur_now = now;
    st.dgrams_in++;
    st.bytes_in += n;
    t = hub_parse(buf, n, &q, NULL);
    if (t == HUB_BAD_VERSION && n >= HUB_ERROR_LEN && buf[6] == HUB_HELLO) {   /* another HUB_VERSION: told at once (frozen ERROR) */
        if (pre_ok(from, now)) send_error(from, HUB_E_VERSION, 0, n >= 12 ? (uint32_t)(buf[8] | buf[9] << 8 | buf[10] << 16 | (uint32_t)buf[11] << 24) : 0, now);
        V("a client of hub protocol %d%s%s", buf[4] | buf[5] << 8, WHO(from));
        return;
    }
    if (t < 0) { st.drop_invalid++; return; }
    if (hub_reserved(t) && !by_sid(q.sid)) { st.drop_reserved++; return; }
    switch (t) {
    case HUB_HELLO: if (pre_ok(from, now)) on_hello(from, &q, now); return;
    case HUB_AUTH: on_auth(from, buf, n, &q, now); return;   /* (charged there, after its cookie) */
    case HUB_STATUS: if (from->ip[0] == 127) status_reply(from, &q, now); return;   /* this machine only: no amplification */
    case HUB_OPER: if (from->ip[0] == 127) oper_reply(from, &q, now); return;
    case HUB_CHALLENGE: case HUB_ERROR: st.drop_invalid++; return;
    }
    on_sealed(from, buf, n, &q, now);
}

/* ---------------------------------------------------------------- time */
static void sess_tick(Sess* s, uint64_t now)
{
    int i;
    model_apply(s, now);   /* (a look held back by its budget: now, once a token came) */
    double rto = s->rtt ? 2 * s->rtt : 300;
    if (rto < 150) rto = 150;
    if (rto > 1000) rto = 1000;
    if (now - s->last_rx >= (uint64_t)cfg.session_timeout * 1000) { sess_end(s, HUB_B_TIMEOUT, now, "timed out"); return; }
    if (s->roster_due) roster_changed(s);
    if (s->hall && s->dirty) roster_flush(s, now);
    for (i = 0; i < s->nq && s->sid; i++) {
        Rel* r = &s->q[i];
        uint8_t b[HUB_DGRAM_MAX];
        if (r->rseq >= s->q[0].rseq + WIN) break;
        if (r->first_ms && now - r->first_ms >= 10000) { sess_end(s, HUB_B_TIMEOUT, now, "no acknowledgement for 10 s"); return; }
        if (r->sent_ms && now - r->sent_ms < rto) continue;
        if (!r->first_ms) r->first_ms = now;
        r->sent_ms = now;
        memcpy(b, r->b, r->len);
        seal_send(s, b, r->len, now);
    }
    if (s->sid && (s->ack_due || now - s->last_tx >= 1000)) {
        HubMsg m;
        memset(&m, 0, sizeof(m));
        m.type = HUB_KEEPALIVE;
        m.time = (uint32_t)now;
        m.echo = s->peer_time;
        msg(s, &m, 0, now);
    }
}

void hub_tick(uint64_t now)
{
    int i;
    cur = cur_now = now;
    eph_now(now);
    for (i = 256; i >= 1; i--) {   /* (from the top: of the extras whose 60 s end in one tick, the highest numbers close) */
        Hall* h = &halls[i];
        if (!h->open) continue;
        if (!h->count && (h->closing || (now - h->empty_ms >= HALL_CLOSE_MS && open_nc() > min_open() && !crowded(-1)))) {
            h->open = 0;
            V("hall %d closed", i);
            continue;
        }
        if (now >= h->next_ms) {
            uint64_t per = 1000 / cfg.poses_hz;
            send_poses(h, now);
            h->next_ms = now - h->next_ms < per ? h->next_ms + per : now + per;
        }
    }
    for (i = 0; i < cfg.max_players; i++)
        if (ss[i].sid) sess_tick(&ss[i], now);
    halls_balance(now);
    for (i = 0; i < cfg.max_players; i++) {   /* held handoffs, proposal time-outs */
        Prop* p = &props[i];
        if (p->pid) handoff_flush(p, now);
        if (!p->pid || now < p->deadline) continue;
        prop_close(p, HUB_A_TIMEOUT, now);   /* (a handed one: CLOSED ACCEPT) */
    }
    if (now - last_sec >= 1000) {   /* once a second: rates, waiting sessions, expired bans */
        double dt = last_sec ? (now - last_sec) / 1000.0 : 1;
        int64_t u = unix_s(now);
        last_sec = now;
        st.halls_open = halls_open(NULL);
        st.waiting_full = 0;
        for (i = 0; i < cfg.max_players; i++)
            if (ss[i].sid && !ss[i].hall && ss[i].full_ms && now - ss[i].full_ms < WAIT_FULL_MS) st.waiting_full++;
        for (i = 1; i <= 256; i++) {
            halls[i].rate = 0.7 * halls[i].rate + 0.3 * halls[i].bytes / dt;
            halls[i].bytes = 0;
        }
        if (now - rate_ms >= 10000) {
            st.poses_rate = rate_ms ? (st.poses_bytes - rate_bytes) * 1000.0 / (now - rate_ms) : 0;
            rate_ms = now;
            rate_bytes = st.poses_bytes;
        }
        for (i = 0; i < nbans; i++)
            if (bans[i].expiry <= u) { bans[i--] = bans[--nbans]; bans_dirty = 1; }
    }
}

void hub_shutdown(int seconds, uint64_t now)
{
    int i;
    cur = cur_now = now;
    for (i = 0; i < cfg.max_players; i++) {
        if (!ss[i].sid) continue;
        if (seconds > 0) notice(&ss[i], HUB_N_SHUTDOWN, (uint32_t)seconds, now);
        else sess_end(&ss[i], HUB_B_SHUTDOWN, now, "shutdown");
    }
}

/* ---------------------------------------------------------------- start, reload */
void hub_defaults(HubConfig* c)
{
    memset(c, 0, sizeof(*c));
    c->port = HUB_DEFAULT_PORT;
    c->max_players = 2048;
    c->halls = 8; c->players_per_hall = 32; c->hall_fill = 24; c->halls_min = 5; c->halls_open_at = 80; c->switches_per_min = 4; c->switch_cooldown = 10;
    c->ghosts_k = 16; c->pose_hz = 15; c->poses_hz = 15;
    c->sessions_per_ip = 4; c->hello_per_sec = 10; c->hello_total_per_sec = 2000; c->msgs_per_sec = 40;
    c->in_kbps = 8; c->out_kbps = 24; c->total_out_kbps = 25600;
    c->list_per_min = 30; c->proposals_per_min = 6; c->pending_per_target = 4; c->proposal_timeout = 60;
    c->handoff_timeout = 120; c->decline_cooldown = 120; c->games_per_ip = 2; c->max_games = 4096; c->session_timeout = 10;
    c->idle_timeout = 600;
    c->stats_s = 3600;
}

void hub_reconfig(const HubConfig* c, uint64_t now)
{
    int i, keep = cfg.max_players, keep_g = cfg.max_games;
    cur = cur_now = now;
    cfg = *c;
    cfg.max_players = keep;   /* the tables' sizes: a restart */
    cfg.max_games = keep_g;
    for (i = 1; i <= 256; i++) {   /* a lower `halls` closes the surplus to newcomers; a raise opens them again */
        Hall* h = &halls[i];
        int was = h->closing;
        if (!h->open) continue;
        h->closing = i > cfg.halls;
        if (h->closing && !was) {
            int j;
            for (j = 0; j < 32; j++)
                if (h->m[j]) notice(&ss[h->m[j] - 1], HUB_N_HALL_CLOSING, (uint32_t)i, now);
        }
    }
    halls_balance(now);   /* a raised halls_min or halls, a lowered threshold or players_per_hall */
}

int hub_init(const HubConfig* c, const uint8_t keys[][32], int nk, HubSend send, uint64_t now)
{
    hub_free();
    cfg = *c;
    out = send;
    cur = cur_now = now;
    ss = calloc(cfg.max_players, sizeof(Sess));
    props = calloc(cfg.max_players, sizeof(Prop));
    games = calloc(cfg.max_games, sizeof(Game));
    if (!ss || !props || !games || !rdv_random(secret, 32) || !rdv_random(ipsalt, 16) || !hub_set_keys(keys, nk, c->key_index)) { hub_free(); return 0; }
    memset(eph, 0, sizeof(eph));
    eph_now(now);
    eph[1] = eph[0];
    all_hello = 2.0 * cfg.hello_total_per_sec;
    all_out = 2048.0 * cfg.total_out_kbps;
    all_hello_f = all_out_f = now;
    log_tokens = 200;
    log_fill = now;
    halls_balance(now);   /* halls_min open from the start */
    return 1;
}

int hub_set_keys(const uint8_t keys[][32], int nk, int key_index)
{
    int i;
    if (nk < 1 || nk > 2 || key_index < 0 || key_index >= nk) return 0;
    crypto_wipe(skeys, sizeof(skeys));
    memset(pkeys, 0, sizeof(pkeys));
    nkeys = nk;
    kidx = key_index;   /* the other one is the next key of a rotation: CHALLENGE only ever offers kidx */
    for (i = 0; i < nk; i++) { memcpy(skeys[i], keys[i], 32); crypto_x25519_public_key(pkeys[i], skeys[i]); }
    return 1;
}

void hub_free(void)
{
    int i;
    if (ss)
        for (i = 0; i < cfg.max_players; i++)
            if (ss[i].sid) { int k; for (k = 0; k < ss[i].nq; k++) free(ss[i].q[k].b); }
    free(ss); free(props); free(games); free(bans);
    ss = NULL; props = NULL; games = NULL; bans = NULL;
    nss = nbans = bans_cap = bans_dirty = ndecl = 0;
    memset(halls, 0, sizeof(halls));
    memset(pres, 0, sizeof(pres));
    memset(auth_ip, 0, sizeof(auth_ip));
    memset(idles, 0, sizeof(idles));
    memset(prop_ip, 0, sizeof(prop_ip));
    memset(&st, 0, sizeof(st));
    last_sec = rate_ms = rate_bytes = 0;
    crypto_wipe(secret, 32);
    crypto_wipe(skeys, sizeof(skeys));
    crypto_wipe(ipsalt, sizeof(ipsalt));
    crypto_wipe(eph, sizeof(eph));
}

void hub_test_cookie(const RdvAddr* a, uint64_t now, uint8_t out16[16]) { rdv_cookie(secret, a, (uint32_t)(now / 60000), out16); }
void hub_static_pk(int i, uint8_t o[32]) { memcpy(o, pkeys[i < 0 ? kidx : i], 32); }

/* ---------------------------------------------------------------- operator (OPER, HUB.md 2.6) */
static Sess* online(const char* arg, uint8_t id[16], int* ok)   /* a full ID (online or not), or the first 8 hex of an online one */
{
    int i, n = 0;
    Sess* hit = NULL;
    *ok = 0;
    if (hub_id_parse(arg, id)) {
        *ok = 1;
        for (i = 0; i < cfg.max_players; i++)
            if (ss[i].sid && !memcmp(ss[i].card.id, id, 16)) return &ss[i];
        return NULL;
    }
    if (strlen(arg) != 8) return NULL;
    for (i = 0; i < cfg.max_players; i++) {
        char h[33];
        if (!ss[i].sid) continue;
        hub_id_hex(ss[i].card.id, h);
        if (!strncasecmp(h, arg, 8)) { hit = &ss[i]; n++; }
    }
    if (n != 1) return NULL;
    memcpy(id, hit->card.id, 16);
    *ok = 1;
    return hit;
}

int hub_oper(const char* cmd, char* o, int cap, uint64_t now)
{
    char verb[16] = "", a1[64] = "", a2[32] = "", a3[16] = "";
    uint8_t id[16];
    int ok, n;
    Sess* s;
    cur = cur_now = now;
    n = sscanf(cmd, "%15s %63s %31s %15s", verb, a1, a2, a3);
    if (n < 1) return snprintf(o, cap, "commands: ban ID HOURS [ip], unban ID, hide ID HOURS, unhide ID, kick ID, find NAME, bans");
    if (!strcmp(verb, "bans")) {
        int i, k = 0;
        k += snprintf(o + k, cap - k, "%d entries", nbans);
        for (i = 0; i < nbans && k < cap - 100; i++) {
            char h[33];
            hub_id_hex(bans[i].id, h);
            k += snprintf(o + k, cap - k, "\n%s %s %lld s left%s", bans[i].hide ? "hide" : "ban", h, (long long)(bans[i].expiry - unix_s(now)),
                          bans[i].has_ip ? " (+ address)" : "");
        }
        return k < cap ? k : cap - 1;
    }
    if (!strcmp(verb, "find")) {   /* the rest of the line: a name may have spaces */
        const char* name = cmd + strspn(cmd, " ") + 4;
        int i, k = 0, hits = 0;
        name += strspn(name, " ");
        for (i = 0; i < cfg.max_players && k < cap - 60; i++)
            if (ss[i].sid && !strcmp(ss[i].name, name)) {
                char h[33], suf[5];
                hub_id_hex(ss[i].card.id, h);
                hub_id_suffix(ss[i].card.id, suf);
                k += snprintf(o + k, cap - k, "%s%s #%s%s", hits++ ? "\n" : "", h, suf, ss[i].hall ? " (in a hall)" : "");
            }
        if (!hits) k = snprintf(o, cap, "nobody online is called '%s'", name);
        return k;
    }
    s = online(a1, id, &ok);
    if (!ok) return snprintf(o, cap, "%s: '%s' is not an ID (32 hex, or the first 8 of one online)", verb, a1);
    if (!strcmp(verb, "ban") || !strcmp(verb, "hide")) {
        char* e;
        double h = strtod(a2, &e);
        int64_t exp;
        uint8_t iph[16];
        int with_ip = !strcmp(a3, "ip"), hide = verb[0] == 'h';
        if (e == a2 || *e || h <= 0 || h > 24 * 3650) return snprintf(o, cap, "%s: HOURS must be a number above 0 (up to 10 years)", verb);
        if (with_ip && (hide || !s)) return snprintf(o, cap, "%s: 'ip' needs a ban of a player online now", verb);
        if (with_ip) ip_hash(&s->addr, iph);
        exp = unix_s(now) + (int64_t)(h * 3600);
        if (!ban_add(hide, id, exp, with_ip ? iph : NULL)) return snprintf(o, cap, "%s: out of memory", verb);
        LOG("operator: %s %s for %.1f h%s", verb, idshort(id), h, with_ip ? " with its address" : "");
        if (s && !hide) { st.kicked++; sess_end(s, HUB_B_BANNED, now, "banned"); }
        else if (s && hide && !s->restricted) {
            s->restricted = 1;
            game_unlist(s);
            roster_changed(s);
            notice(s, HUB_N_RESTRICTED, 0, now);
        }
        return snprintf(o, cap, "%s %s for %.1f h%s%s", hide ? "hidden" : "banned", a1, h, with_ip ? " with its address" : "", s ? " (was online)" : "");
    }
    if (!strcmp(verb, "unban") || !strcmp(verb, "unhide")) {
        int hide = verb[2] == 'h', k = ban_del(hide, id);
        if (hide && s && s->restricted) { s->restricted = 0; roster_changed(s); }   /* (WELCOME's flag stays until it reconnects) */
        LOG("operator: %s %s", verb, idshort(id));
        return snprintf(o, cap, k ? "%s %s: done" : "%s %s: there was no entry", verb, a1);
    }
    if (!strcmp(verb, "kick")) {
        if (!s) return snprintf(o, cap, "kick: %s is not online", a1);
        LOG("operator: kick %s", idshort(id));
        st.kicked++;
        sess_end(s, HUB_B_KICKED, now, "kicked");
        return snprintf(o, cap, "kicked %s", a1);
    }
    return snprintf(o, cap, "unknown command '%s' (ban, unban, hide, unhide, kick, find, bans)", verb);
}

static void oper_reply(const RdvAddr* from, const HubMsg* q, uint64_t now)
{
    char cmd[HUB_OPER_MAX + 1], ans[HUB_TEXT_MAX];
    HubMsg m;
    uint8_t b[HUB_DGRAM_MAX];
    int n, sl = (int)strlen(cfg.oper_secret);
    memcpy(cmd, q->text, q->text_len);
    cmd[q->text_len] = 0;
    /* oper_secret: 127.0.0.1 alone is not enough when something on this machine relays UDP (a proxy, a tunnel) */
    if (sl && (q->text_len <= sl || cmd[sl] != ' ' || memcmp(cmd, cfg.oper_secret, sl))) {
        LOG("operator: an OPER without the operator secret refused");
        n = snprintf(ans, sizeof(ans), "refused: this hub needs its operator secret (oper_secret)");
    } else n = hub_oper(cmd + (sl ? sl + 1 : 0), ans, sizeof(ans), now);
    memset(&m, 0, sizeof(m));
    m.type = HUB_OPER;
    m.text = (const uint8_t*)ans;
    m.text_len = n < 0 ? 0 : n >= (int)sizeof(ans) ? (int)sizeof(ans) - 1 : n;
    if ((n = hub_build(b, sizeof(b), &m, NULL))) send_raw(from, b, n);
}

/* ---------------------------------------------------------------- metrics */
typedef struct Metric { const char* name; const char* key; const char* label; double v; int dec; } Metric;
#define METRICS_MAX 64
static const char* const ans_name[11] = { "", "accept", "decline", "busy", "timeout", "cancelled", "gone", "full", "incompatible", "restricted", "server" };
static int metrics(Metric* m)
{
    int n = 0, i;
#define M(nm, k, l, val, d) (m[n].name = nm, m[n].key = k, m[n].label = l, m[n].v = (double)(val), m[n].dec = d, n++)
    M("recvxhub_uptime_seconds", NULL, NULL, hub_proc.uptime_s, 0);
    M("recvxhub_cpu_seconds_total", "mode", "user", hub_proc.cpu_user_s, 3);
    M("recvxhub_cpu_seconds_total", "mode", "system", hub_proc.cpu_sys_s, 3);
    M("recvxhub_resident_memory_bytes", NULL, NULL, hub_proc.rss_kb * 1024.0, 0);
    M("recvxhub_sessions", NULL, NULL, st.sessions, 0);
    M("recvxhub_sessions_total", NULL, NULL, st.sessions_total, 0);
    M("recvxhub_sessions_ended_total", "why", "left", st.ended[0], 0);
    M("recvxhub_sessions_ended_total", "why", "banned", st.ended[1], 0);
    M("recvxhub_sessions_ended_total", "why", "kicked", st.ended[2], 0);
    M("recvxhub_sessions_ended_total", "why", "timeout", st.ended[3], 0);
    M("recvxhub_sessions_ended_total", "why", "shutdown", st.ended[4], 0);
    M("recvxhub_halls_open", NULL, NULL, st.halls_open, 0);
    M("recvxhub_halls_max", NULL, NULL, cfg.halls, 0);
    M("recvxhub_hall_capacity", NULL, NULL, cfg.players_per_hall, 0);
    M("recvxhub_players_in_halls", NULL, NULL, st.players_in_halls, 0);
    M("recvxhub_waiting_full", NULL, NULL, st.waiting_full, 0);
    M("recvxhub_halls_full_total", NULL, NULL, st.halls_full, 0);
    M("recvxhub_hall_switches_total", "result", "ok", st.switch_ok, 0);
    M("recvxhub_hall_switches_total", "result", "full", st.switch_full, 0);
    M("recvxhub_hall_switches_total", "result", "rate", st.switch_rate, 0);
    M("recvxhub_games_listed", NULL, NULL, st.games, 0);
    M("recvxhub_games_published_total", NULL, NULL, st.published_total, 0);
    M("recvxhub_proposals_open", NULL, NULL, st.proposals, 0);
    for (i = 1; i < 11; i++) M("recvxhub_proposals_total", "result", ans_name[i], st.props[i], 0);
    M("recvxhub_handoffs_total", NULL, NULL, st.handoffs, 0);
    M("recvxhub_models_held_total", NULL, NULL, st.model_held, 0);   /* (looks over their budget: held, the last applied later) */
    M("recvxhub_poses_bytes_total", NULL, NULL, st.poses_bytes, 0);
    M("recvxhub_poses_bytes_per_second", NULL, NULL, st.poses_rate, 0);
    M("recvxhub_datagrams_total", "dir", "in", st.dgrams_in, 0);
    M("recvxhub_datagrams_total", "dir", "out", st.dgrams_out, 0);
    M("recvxhub_bytes_total", "dir", "in", st.bytes_in, 0);
    M("recvxhub_bytes_total", "dir", "out", st.bytes_out, 0);
    M("recvxhub_drops_total", "reason", "hello_rate", st.drop_hello_rate, 0);
    M("recvxhub_drops_total", "reason", "msg_rate", st.drop_msg_rate, 0);
    M("recvxhub_drops_total", "reason", "in_bw", st.drop_in_bw, 0);
    M("recvxhub_drops_total", "reason", "out_bw", st.drop_out_bw, 0);
    M("recvxhub_drops_total", "reason", "total_bw", st.drop_total_bw, 0);
    M("recvxhub_drops_total", "reason", "invalid", st.drop_invalid, 0);
    M("recvxhub_drops_total", "reason", "auth", st.drop_auth, 0);
    M("recvxhub_drops_total", "reason", "replay", st.drop_replay, 0);
    M("recvxhub_drops_total", "reason", "cookie", st.drop_cookie, 0);
    M("recvxhub_drops_total", "reason", "banned", st.drop_banned, 0);
    M("recvxhub_drops_total", "reason", "busy", st.drop_busy, 0);
    M("recvxhub_drops_total", "reason", "pose_bounds", st.drop_pose_bounds, 0);
    M("recvxhub_drops_total", "reason", "pose_speed", st.drop_pose_speed, 0);
    M("recvxhub_drops_total", "reason", "reserved", st.drop_reserved, 0);
    M("recvxhub_kicked_total", NULL, NULL, st.kicked, 0);
    M("recvxhub_log_lines_held_back_total", NULL, NULL, st.log_suppressed, 0);
    M("recvxhub_send_failures_total", NULL, NULL, hub_proc.send_failed, 0);
#undef M
    return n;
}

#define P(...) (k += snprintf(o + k, k < cap ? cap - k : 0, __VA_ARGS__))
int hub_status_text(char* o, int cap)
{
    Metric m[METRICS_MAX];
    int k = 0, i, nm = metrics(m);
    for (i = 0; i < nm; i++)
        if (m[i].key) P("%s{%s=\"%s\"} %.*f\n", m[i].name, m[i].key, m[i].label, m[i].dec, m[i].v);
        else P("%s %.*f\n", m[i].name, m[i].dec, m[i].v);
    for (i = 1; i <= 256; i++)
        if (halls[i].open) P("recvxhub_hall_players{hall=\"%d\"} %d\nrecvxhub_hall_pose_bytes_per_second{hall=\"%d\"} %.0f\n", i, halls[i].count, i, halls[i].rate);
    return k < cap ? k : cap - 1;
}

int hub_status_json(char* o, int cap, uint64_t now)
{
    Metric m[METRICS_MAX];
    int k = 0, i, nm = metrics(m), listed = 0, k2;
    P("{\"version\":\"%s\",\"started_at\":%.0f,\"uptime_s\":%.0f,\"sessions\":%u,\"players_in_halls\":%u,\"halls_open\":%u,\"halls_max\":%d,"
      "\"hall_capacity\":%d,\"hall_list\":[", hub_proc.version ? hub_proc.version : "", hub_proc.started_at, hub_proc.uptime_s, st.sessions,
      st.players_in_halls, st.halls_open, cfg.halls, cfg.players_per_hall);
    for (i = 1; i <= 256; i++)
        if (halls[i].open)
            P("%s{\"hall\":%d,\"players\":%d,\"full\":%s,\"closing\":%s,\"age_s\":%llu,\"pose_bps\":%.0f}", listed++ ? "," : "", i, halls[i].count,
              halls[i].count >= pph() ? "true" : "false", halls[i].closing ? "true" : "false", (unsigned long long)(now - halls[i].opened_ms) / 1000,
              halls[i].rate);
    P("],\"waiting_full\":%u,\"games\":%u,\"proposals\":%u,\"counters\":{", st.waiting_full, st.games, st.proposals);
    for (i = 0; i < nm; i++) {
        int first = !i || strcmp(m[i].name, m[i - 1].name), last = i == nm - 1 || strcmp(m[i].name, m[i + 1].name);
        if (first) P("%s\"%s\":%s", i ? "," : "", m[i].name, m[i].key ? "{" : "");
        if (m[i].key) P("%s\"%s\":%.*f%s", first ? "" : ",", m[i].label, m[i].dec, m[i].v, last ? "}" : "");
        else P("%.*f", m[i].dec, m[i].v);
    }
    for (k2 = 0; k2 < 2; k2++) {
        P(k2 ? "}},\"drops\":{" : ",\"drops\":{");
        for (i = 0, listed = 0; i < nm; i++)
            if (!strcmp(m[i].name, "recvxhub_drops_total")) P("%s\"%s\":%.0f", listed++ ? "," : "", m[i].label, m[i].v);
    }
    P("}}");
    return k < cap ? k : 0;
}

int hub_summary(char* o, int cap)
{
    int k = 0, i, first = 1;
    double up = hub_proc.uptime_s > 0 ? hub_proc.uptime_s : 1, cpu = hub_proc.cpu_user_s + hub_proc.cpu_sys_s;
    P("up %.0f s, cpu %.2f s (%.2f%%), rss %.1f MB | sessions %u | halls %u/%d (", hub_proc.uptime_s, cpu, 100 * cpu / up, hub_proc.rss_kb / 1024.0,
      st.sessions, st.halls_open, cfg.halls);
    for (i = 1; i <= 256; i++)
        if (halls[i].open) { P("%s%d", first ? "" : "+", halls[i].count); first = 0; }
    P(" of %d) | waiting %u, all full %llu | switches %llu ok, %llu full, %llu rate | games %u | proposals %u open, %llu accepted, %llu declined, "
      "%llu timed out | handoffs %llu | POSES %.1f KB/s | drops: hello %llu, msg %llu, in %llu, out %llu, total %llu, invalid %llu, auth %llu, "
      "replay %llu, cookie %llu, banned %llu, busy %llu, bounds %llu, speed %llu, reserved %llu",
      cfg.players_per_hall, st.waiting_full, st.halls_full, st.switch_ok, st.switch_full, st.switch_rate, st.games, st.proposals,
      st.props[HUB_A_ACCEPT], st.props[HUB_A_DECLINE], st.props[HUB_A_TIMEOUT], st.handoffs, st.poses_rate / 1024, st.drop_hello_rate,
      st.drop_msg_rate, st.drop_in_bw, st.drop_out_bw, st.drop_total_bw, st.drop_invalid, st.drop_auth, st.drop_replay, st.drop_cookie,
      st.drop_banned, st.drop_busy, st.drop_pose_bounds, st.drop_pose_speed, st.drop_reserved);
    if (hub_proc.send_failed) P(" | send failures %llu", hub_proc.send_failed);
    if (st.log_suppressed) P(" | log lines held back %llu", st.log_suppressed);
    return k < cap ? k : cap - 1;
}
#undef P

/* STATUS "" (text) or "json": in datagrams, json as parts 'J', index, count (u16 LE), as recvx-server */
static void status_reply(const RdvAddr* from, const HubMsg* q, uint64_t now)
{
    static char js[65536];
    uint8_t b[HUB_DGRAM_MAX], part[HUB_TEXT_MAX];
    HubMsg m;
    int n, len, at = 0;
    if (q->text_len == 4 && !memcmp(q->text, "json", 4)) {
        int per = (int)sizeof(part) - 5, cnt, i;
        len = hub_status_json(js, sizeof(js), now);
        cnt = (len + per - 1) / per;
        for (i = 0; i < cnt; i++) {
            int l2 = len - i * per < per ? len - i * per : per;
            part[0] = 'J'; part[1] = (uint8_t)i; part[2] = (uint8_t)(i >> 8); part[3] = (uint8_t)cnt; part[4] = (uint8_t)(cnt >> 8);
            memcpy(part + 5, js + i * per, l2);
            memset(&m, 0, sizeof(m));
            m.type = HUB_STATUS; m.text = part; m.text_len = 5 + l2;
            if ((n = hub_build(b, sizeof(b), &m, NULL))) send_raw(from, b, n);
        }
        return;
    }
    len = hub_status_text(js, sizeof(js));
    while (at < len) {
        int p = len - at;
        if (p > HUB_TEXT_MAX) {
            p = HUB_TEXT_MAX;
            while (p > 1 && js[at + p - 1] != '\n') p--;
        }
        memset(&m, 0, sizeof(m));
        m.type = HUB_STATUS; m.text = (const uint8_t*)js + at; m.text_len = p;
        if ((n = hub_build(b, sizeof(b), &m, NULL))) send_raw(from, b, n);
        at += p;
    }
}
