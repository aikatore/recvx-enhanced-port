/* Co-op hub, client side (hub_client.h, docs/HUB.md 3, 4, 5.3, 7.1). The hub is trusted for
   availability only: every field it sends is checked (HUB.md 3.11) before anything indexes with
   it, cards are checked whatever the hub says, and the handoff is sealed between the two games. */
#include "hub_client.h"
#include "rdv_proto.h"
#include "coop_proto.h"
#include "hub_hall.h"
#include "monocypher.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);
void settings_save_later(void);   /* (settings.h: recvx.ini written soon, on the main thread) */

#define RETRY_MS 500                    /* HELLO / AUTH until answered (HUB.md 3.3) */
#define GIVE_UP_MS 10000
#define KA_MS 1000                      /* KEEPALIVE when nothing else went for this long (3.5) */
#define SILENT_MS 10000                 /* nothing authenticated from the hub for this long: it lost us (2.5): reconnect */
#define UNACKED_MS 10000                /* a reliable message unacknowledged this long ends the session (3.5) */
#define RQ_MAX 32                       /* unacknowledged reliable messages per direction (3.5) */
#define HIST 16                         /* poses kept per ghost (5.3, as CoopPoseHist) */
#define IN_MAX 32                       /* proposals to us kept at once (pending_per_target <= 32) */
#define SUSPECT_MS 1500                 /* an ERROR SESSION, another one, and nothing sealed since: the session is gone (reconnect) */
#define REPEAT_MS 500                   /* an unauthenticated ERROR counts only when it comes again at least this much later */
#define ACCEPTED_MS 130000              /* our accepted proposal without a word (handoff or CLOSED) this long: over (the hub's
                                           handoff_timeout is 120 s; its CLOSED is dropped when our queue is full, 2.4) */
#define FULL_RETRY_MS 30000             /* ENTER again while every hall is full (2.4), + up to 5 s of spread */
#define EU_HOST "eu.cvxenhanced.de"     /* (coop.h COOP_EU_SERVER / COOP_US_SERVER: their hubs' keys are pinned) */
#define US_HOST "us.cvxenhanced.de"

/* ghosts only inside the hall's walkable area (hub_hall.h, HUB.md 6.4) plus the server's margin */
static int in_hall(float x, float y, float z)
{
    for (int i = 0; i < HUB_HALL_NBOX; i++) {
        const HubBox* b = &hub_hall_boxes[i];
        if (x >= b->x0 - HUB_HALL_MARGIN && x <= b->x1 + HUB_HALL_MARGIN && z >= b->z0 - HUB_HALL_MARGIN && z <= b->z1 + HUB_HALL_MARGIN &&
            y >= b->y0 - HUB_HALL_MARGIN && y <= b->y1 + HUB_HALL_MARGIN) return 1;
    }
    return 0;
}

HubLocal g_hub = {
#ifdef RECVX_MOBILE
    .drawn = 8,                         /* (HUB.md 5.11: lower on Android until the tablet gate says otherwise) */
#else
    .drawn = 16,
#endif
};
int (*hubc_motion_len)(int motion);

typedef struct Sample { HubPose p; int64_t t; } Sample;   /* t: when the hub took it, on our clock (ms) */
typedef struct Member {
    int on;                             /* in the roster */
    uint32_t rseq;                      /* the reliable sequence of the last ROSTER op applied (a late older one is ignored) */
    HubRosterEnt e;                     /* as checked: name "Player" when hidden or invalid, model Claire when invalid */
    Sample h[HIST];
    int nh;                             /* samples in h (newest at nh - 1) */
} Member;
typedef struct Prop {                   /* a proposal to us (in) or ours (out) */
    int used, state;                    /* state: 0 open, 1 accepted (waiting for / sending the handoff) */
    uint32_t pid, cid;
    int kind;
    uint64_t t;                         /* when it came (a bound on how long it is kept) */
    HubCard peer;                       /* the other side's card, checked */
    uint8_t want[16];                   /* out: the ID the card must have (the target, or the game's host) */
    uint32_t early_pid; int early_ans;  /* out: a CLOSED that came before our RESULT (reliable messages arrive in any
                                           order: a lost RESULT ACCEPT resent after the CLOSED of a host that left) */
} Prop;
typedef struct Rq { int used; uint32_t rseq; uint64_t t_first, t_sent; HubMsg m; } Rq;

struct HubCli {
    int st, err, hub_ver, restricted, own_socket, reconnect;
    uint32_t err_detail;
    uint64_t now, t_start, t_sent, t_tx, t_rx, t_suspect, t_err;
    int suspect_n, err_code;            /* ERROR SESSIONs since t_suspect; a connect ERROR seen once at t_err (cli_input) */
    /* where */
    char host[128];
    int port, pin;                      /* pin: 0 none, 1 EU, 2 US */
    NetAddr srv;
    NetResolve* dns;
    /* who */
    char name[HUB_NAME_LEN], build[HUB_BUILD_LEN];
    uint8_t plat, caps;
    uint8_t seed[32];
    int own_seed;                       /* seed set by hubc_test_seed (else g_hub.seed) */
    uint8_t isk[64], ipk[32], id[16];   /* identity (isk wiped at close) */
    uint8_t hsk[32], hpk[32];           /* handoff key of this hub session */
    HubCard card;
    /* handshake */
    uint32_t nonce;
    uint8_t esk[32], epk[32], cookie[16], s_epk[32], s_spk[32];
    HubKeys k;
    uint8_t auth[HUB_AUTH_LEN];
    int auth_n;
    /* session */
    uint32_t sid;
    uint64_t tx_ctr, rx_top, rx_win;
    uint8_t pose_hz, poses_hz, ghosts_k, pph, region;
    uint32_t ka_echo;                   /* the last KEEPALIVE time the hub sent (echoed) */
    int ka_reply;                       /* a KEEPALIVE came: ours goes at the next tick, a POSE or not (its echo is the
                                           hub's path validation, HUB.md 3.5) */
    int rtt;                            /* ms, smoothed (0: none yet) */
    uint32_t tx_rseq, rx_ack, rx_bits;  /* reliable: ours sent, theirs received (ack + bits of ack+2..ack+33) */
    int ack_due;
    Rq rq[RQ_MAX];
    /* presence */
    int hall, slot, entering, want_hall, in_hall_wanted;
    int reentering;                     /* the ENTER after a reconnect (its old hall's number): refused, the automatic choice */
    uint32_t inst_rseq;                 /* INSTANCE's reliable sequence: ROSTER ops older than it are the old hall's */
    uint64_t t_full;                    /* ENTER again at this time (every hall full), 0 none */
    HubModel model;
    HubPose pose;                       /* ours, latest */
    int have_pose;
    uint16_t pose_seq;
    uint64_t t_pose;
    Member mem[32];
    int64_t clk_off;                    /* our clock - the hub's (the lowest seen, so the least delayed POSES) */
    uint64_t t_off;
    int have_off;
    float jitter;                       /* ms, smoothed |delay - lowest delay| */
    /* halls */
    HubHallView halls[HUB_HALLS_MAX];
    int n_halls, halls_cap, halls_new;  /* the last HALLS' capacity (players per hall) and its flag 1 (a new hall can open) */
    uint64_t t_halls;
    /* list */
    HubGame games[HUB_LIST_MAX];
    int n_games, pages;
    uint32_t list_req;
    uint64_t t_list;
    /* publishing */
    HubPublish pub;
    int published, pub_dirty;
    uint64_t t_pub;
    /* proposals */
    Prop out;
    uint32_t next_cid;
    Prop in[IN_MAX];
    /* events */
    HubEvent ev[32];
    int ev_r, ev_n;
};

static HubCli game_cli;
static HubCli* cur = &game_cli;
static HubCli* all[64] = { &game_cli };   /* every client hubc_input may hand a datagram to */

/* ---------------------------------------------------------------- small things */
static int is_zero(const uint8_t* b, int n) { int z = 0; while (n--) z |= *b++; return !z; }
static int same_host(const char* a, const char* b)   /* ASCII, case ignored (DNS names) */
{
    for (; *a && *b; a++, b++) if ((*a | 32) != (*b | 32)) return 0;
    return !*a && !*b;
}
/* a Custom hub in g_hub.known: its "host:port" in lower case (0: too long to keep), its entry (-1: none yet) */
static int known_name(const HubCli* c, char o[HUB_KNOWN_HOST])
{
    int n = snprintf(o, HUB_KNOWN_HOST, "%s:%d", c->host, c->port);
    if (n < 0 || n >= HUB_KNOWN_HOST || strpbrk(o, " \t\r\n")) return 0;
    for (; *o; o++) if (*o >= 'A' && *o <= 'Z') *o |= 32;
    return 1;
}
static int known_find(const char* name)
{
    for (int i = 0; i < g_hub.n_known; i++) if (!strcmp(g_hub.known[i].host, name)) return i;
    return -1;
}
/* official hubs: the pinned keys (hub_pin_ok). A Custom hub: the key remembered from our first session with it, if any */
static int key_ok(const HubCli* c, int index, const uint8_t spk[32])
{
    char nm[HUB_KNOWN_HOST];
    int i;
    if (c->pin) return hub_pin_ok(c->pin == 1 ? HUB_EU_PK : HUB_US_PK, index, spk);
    i = known_name(c, nm) ? known_find(nm) : -1;
    return i < 0 || !crypto_verify32(g_hub.known[i].pk, spk);
}
/* our first session with a Custom hub stands (its WELCOME opened with the keys made from s_spk: it holds that key):
   remembered from here on */
static void known_add(const HubCli* c)
{
    char nm[HUB_KNOWN_HOST];
    if (c->pin || !known_name(c, nm) || known_find(nm) >= 0) return;
    if (g_hub.n_known == HUB_KNOWN_MAX) memmove(&g_hub.known[0], &g_hub.known[1], (size_t)--g_hub.n_known * sizeof(g_hub.known[0]));
    memcpy(g_hub.known[g_hub.n_known].host, nm, sizeof(nm));
    memcpy(g_hub.known[g_hub.n_known++].pk, c->s_spk, 32);
    host_log("hub: the key of %s is remembered (hub_key in recvx.ini)\n", nm);
    settings_save_later();
}

static void push_ev(HubCli* c, const HubEvent* e)
{
    if (c->ev_n == 32) { c->ev_r = (c->ev_r + 1) & 31; c->ev_n--; }   /* (the oldest goes: nobody read them) */
    c->ev[(c->ev_r + c->ev_n++) & 31] = *e;
}
static void ev_simple(HubCli* c, int type, int code, uint32_t detail)
{
    HubEvent e;
    memset(&e, 0, sizeof(e));
    e.type = type;
    e.code = code;
    e.detail = detail;
    push_ev(c, &e);
}

static void forget_session(HubCli* c)
{
    crypto_wipe(c->esk, 32);
    crypto_wipe(&c->k, sizeof(c->k));
    crypto_wipe(c->auth, sizeof(c->auth));
    c->sid = 0;
    c->t_suspect = 0;
    c->suspect_n = c->err_code = 0;
    c->tx_ctr = c->rx_top = c->rx_win = 0;
    c->tx_rseq = c->rx_ack = c->rx_bits = 0;
    c->ack_due = 0;
    memset(c->rq, 0, sizeof(c->rq));
    memset(c->mem, 0, sizeof(c->mem));
    c->hall = 0;
    c->have_off = 0;
    c->n_halls = c->n_games = 0;
}

static void fail(HubCli* c, int code, uint32_t detail)
{
    if (c->st == HUBC_FAILED) return;
    forget_session(c);
    crypto_wipe(c->isk, 64);
    crypto_wipe(c->hsk, 32);
    if (c->dns) { net_resolve_cancel(c->dns); c->dns = NULL; }
    c->st = HUBC_FAILED;
    c->err = code;
    c->err_detail = detail;
    host_log("hub: failed (%d, %u)\n", code, (unsigned)detail);
}

/* ---------------------------------------------------------------- sending */
static void send_raw(HubCli* c, const uint8_t* b, int n)
{
    if (n > 0) { net_send(&c->srv, b, n); c->t_tx = c->now; }
}

/* a sealed message now, with our acknowledgements; rseq 0 unreliable */
static void send_sealed(HubCli* c, HubMsg* m, uint32_t rseq)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal s = { c->k.cs, c->sid, ++c->tx_ctr, 0 };
    m->rseq = rseq;
    m->ack = c->rx_ack;
    m->ack_bits = c->rx_bits;
    send_raw(c, b, hub_build(b, sizeof(b), m, &s));
    c->ack_due = 0;
}

/* a reliable message: kept until acknowledged, resent (3.5). 0: the window is full (dropped: the callers'
   messages are each complete in themselves and the UI tries again) */
static int send_rel(HubCli* c, HubMsg* m)
{
    for (int i = 0; i < RQ_MAX; i++)
        if (!c->rq[i].used) {
            Rq* q = &c->rq[i];
            q->used = 1;
            q->rseq = ++c->tx_rseq;
            q->t_first = q->t_sent = c->now;
            q->m = *m;
            send_sealed(c, &q->m, q->rseq);
            return 1;
        }
    host_log("hub: reliable window full, type %d dropped\n", m->type);
    return 0;
}

static void msg(HubMsg* m, int type) { memset(m, 0, sizeof(*m)); m->type = type; }

/* ---------------------------------------------------------------- handshake (HUB.md 3.3) */
static void send_hello(HubCli* c)
{
    uint8_t b[HUB_HELLO_LEN];
    HubMsg m;
    msg(&m, HUB_HELLO);
    m.nonce = c->nonce;
    send_raw(c, b, hub_build(b, sizeof(b), &m, NULL));
    c->t_sent = c->now;
}

/* from the top: new ephemeral and handoff keys (fresh per hub session), HELLO */
static void begin(HubCli* c)
{
    const uint8_t* seed = c->own_seed ? c->seed : g_hub.seed;
    forget_session(c);
    if (is_zero(seed, 32)) {   /* the first hub contact: draw the identity, written at once (HUB.md 3.4) */
        if (c->own_seed || !rdv_random(g_hub.seed, 32)) { fail(c, HUBC_E_RANDOM, 0); return; }
        settings_save_later();
    }
    if (!rdv_random(c->esk, 32) || !rdv_random(c->hsk, 32) || !rdv_random(&c->nonce, 4)) { fail(c, HUBC_E_RANDOM, 0); return; }
    hub_identity(seed, c->isk, c->ipk);
    hub_id_of(c->ipk, c->id);
    crypto_x25519_public_key(c->epk, c->esk);
    crypto_x25519_public_key(c->hpk, c->hsk);
    hub_card_make(&c->card, c->isk, c->ipk, c->hpk);
    c->st = HUBC_CONNECTING;
    c->auth_n = 0;
    c->err_code = 0;
    c->t_start = c->now;
    send_hello(c);
}

static void on_challenge(HubCli* c, const HubMsg* m)
{
    HubMsg a;
    if (c->auth_n || m->nonce != c->nonce) return;   /* (one CHALLENGE per HELLO round: a later one is a copy) */
    if (!key_ok(c, m->key_index, m->spk)) {
        if (!c->pin) host_log("hub: %s:%d offers another key than the one remembered. If its operator changed the key: close the game and delete the line \"hub_key = %s:%d ...\" from recvx.ini\n", c->host, c->port, c->host, c->port);
        fail(c, HUBC_E_KEY, !c->pin);
        return;
    }
    memcpy(c->cookie, m->cookie, 16);
    memcpy(c->s_epk, m->epk, 32);
    memcpy(c->s_spk, m->spk, 32);
    if (!hub_client_keys(&c->k, c->esk, c->epk, c->s_spk, c->s_epk, c->cookie)) { fail(c, HUBC_E_KEY, 0); return; }
    msg(&a, HUB_AUTH);
    memcpy(a.cookie, c->cookie, 16);
    memcpy(a.epk, c->epk, 32);
    a.nonce = c->nonce;
    memcpy(a.auth.ipk, c->ipk, 32);
    memcpy(a.auth.hpk, c->hpk, 32);
    memcpy(a.auth.name, c->name, HUB_NAME_LEN);
    a.auth.coop_ver = COOP_VERSION;
    a.auth.rdv_ver = RDV_VERSION;
    a.auth.plat = c->plat;
    a.auth.caps = c->caps;
    memcpy(a.auth.build, c->build, HUB_BUILD_LEN);
    hub_auth_sign(&a, c->isk, c->s_epk, c->s_spk);
    {
        HubSeal s = { c->k.cs, 0, 0, 0 };
        c->auth_n = hub_build(c->auth, sizeof(c->auth), &a, &s);
    }
    crypto_wipe(&a, sizeof(a));
    send_raw(c, c->auth, c->auth_n);   /* (resent unchanged: the hub answers a repeat with the same WELCOME) */
    c->t_sent = c->now;
}

static void resend_presence(HubCli* c);

static void on_welcome(HubCli* c, const HubMsg* m)
{
    if (crypto_verify16(m->id, c->id)) { fail(c, HUBC_E_BAD_HUB, 0); return; }   /* (3.11: the hub must name us) */
    if (!m->sid || !m->pose_hz || !m->poses_hz || !m->ghosts_k || m->players_per_hall < 2 || m->players_per_hall > 32) {
        fail(c, HUBC_E_BAD_HUB, 1);   /* (hostile or broken values: nothing sane to run on) */
        return;
    }
    known_add(c);
    c->sid = m->sid;
    c->pose_hz = m->pose_hz > 30 ? 30 : m->pose_hz;
    c->poses_hz = m->poses_hz > 30 ? 30 : m->poses_hz;
    c->ghosts_k = m->ghosts_k > 32 ? 32 : m->ghosts_k;
    c->pph = m->players_per_hall;
    c->region = m->region;
    c->restricted = m->wflags & HUB_WF_RESTRICTED;
    c->st = HUBC_READY;
    c->t_rx = c->now;
    crypto_wipe(c->esk, 32);
    host_log("hub: connected (session of %s)\n", c->reconnect ? "a reconnect" : "a connect");
    resend_presence(c);   /* (an ENTER asked for during the handshake; after a reconnect: ENTER and PUBLISH again) */
    if (c->reconnect) ev_simple(c, HUBE_RECONNECTED, 0, 0);
    c->reconnect = 0;
}

/* the hub restarted or lost us (ERROR SESSION, silence, an unacknowledged message): a new handshake; then ENTER
   and PUBLISH again (resend_presence). Open proposals end here (HUB.md 2.5: CLOSED R_SERVER on the client side) */
static void reconnect(HubCli* c)
{
    HubEvent e;
    if (c->out.used) {
        memset(&e, 0, sizeof(e));
        e.type = HUBE_CLOSED; e.pid = c->out.pid; e.cid = c->out.cid; e.answer = HUB_A_SERVER;
        push_ev(c, &e);
    }
    for (int i = 0; i < IN_MAX; i++)
        if (c->in[i].used) {
            memset(&e, 0, sizeof(e));
            e.type = HUBE_CLOSED; e.pid = c->in[i].pid; e.answer = HUB_A_SERVER;
            push_ev(c, &e);
        }
    memset(&c->out, 0, sizeof(c->out));
    memset(c->in, 0, sizeof(c->in));
    if (c->hall || c->entering) c->in_hall_wanted = 1;
    c->entering = 0;
    c->reconnect = 1;
    host_log("hub: reconnecting\n");
    begin(c);
}

static void send_enter(HubCli* c, int hall)
{
    HubMsg m;
    msg(&m, HUB_ENTER);
    m.hall = (uint16_t)hall;
    m.model = c->model;
    if (send_rel(c, &m)) c->entering = 1;
}

static void send_publish(HubCli* c)
{
    HubMsg m;
    msg(&m, HUB_PUBLISH);
    m.pub = c->pub;
    if (send_rel(c, &m)) { c->pub_dirty = 0; c->t_pub = c->now; }
}

static void resend_presence(HubCli* c)
{
    if (c->in_hall_wanted) {   /* its hall again (a hub restart: the players of a hall regroup); that one full or not
                                  there any more: the automatic choice (on_fail, HUB.md 2.5) */
        send_enter(c, c->want_hall);
        c->reentering = c->want_hall != HUB_HALL_AUTO && c->want_hall != HUB_HALL_NEW;
    }
    c->in_hall_wanted = 0;
    if (c->published) send_publish(c);
}

/* ---------------------------------------------------------------- reliability (HUB.md 3.5) */
static void on_acks(HubCli* c, uint32_t ack, uint32_t bits)
{
    if ((int32_t)(ack - c->tx_rseq) > 0) return;   /* (acknowledges what we never sent: ignored) */
    for (int i = 0; i < RQ_MAX; i++) {
        Rq* q = &c->rq[i];
        int32_t d;
        if (!q->used) continue;
        d = (int32_t)(q->rseq - ack);
        if (d <= 0 || (d >= 2 && d <= 33 && (bits >> (d - 2) & 1))) {
            if (q->t_sent == q->t_first) {   /* (a sample only from a message sent once) */
                int r = (int)(c->now - q->t_sent);
                c->rtt = c->rtt ? (c->rtt * 7 + r) / 8 : r;
            }
            q->used = 0;
        }
    }
}

/* a reliable sequence from the hub: 1 new (deliver it), 0 a copy or beyond the window (drop) */
static int rx_rel(HubCli* c, uint32_t rseq)
{
    int32_t d = (int32_t)(rseq - c->rx_ack);
    c->ack_due = 1;   /* (copies too: our acknowledgement may have been lost) */
    if (d <= 0 || d > 33) return 0;
    if (d >= 2) {
        if (c->rx_bits >> (d - 2) & 1) return 0;
        c->rx_bits |= 1u << (d - 2);
        return 1;
    }
    c->rx_ack++;   /* d == 1: contiguous; then every marked one after it */
    while (c->rx_bits & 1) { c->rx_ack++; c->rx_bits >>= 1; }
    c->rx_bits >>= 1;
    return 1;
}

/* ---------------------------------------------------------------- presence (HUB.md 3.6, 3.11, 5.3) */
static const char* PLAYER = "Player";

static void check_roster(HubCli* c, HubRosterEnt* e)
{
    (void)c;
    if ((e->flags & HUB_RF_HIDDEN) || !hub_name_ok(e->name)) { memset(e->name, 0, sizeof(e->name)); strcpy(e->name, PLAYER); }
    if (!hub_model_ok(&e->model)) memset(&e->model, 0, sizeof(e->model));   /* the default Claire */
}

static void on_roster(HubCli* c, const HubMsg* m, uint32_t rseq)
{
    if (!c->hall && !c->entering) return;   /* (a late one after LEAVE) */
    if (rseq && (int32_t)(rseq - c->inst_rseq) < 0) return;   /* the old hall's (a switch): sent before INSTANCE */
    for (int i = 0; i < m->n && i < HUB_ROSTER_MAX; i++) {
        HubRosterEnt e = m->e.roster[i];
        Member* p;
        if (e.slot >= 32) continue;   /* (not players_per_hall: a reload of the hub may raise it after our WELCOME) */
        p = &c->mem[e.slot];
        if (p->rseq && (int32_t)(rseq - p->rseq) < 0) continue;   /* (delivered in any order: an older op than the one applied) */
        if (e.op == HUB_RO_REMOVED) { p->on = 0; p->nh = 0; p->rseq = rseq; continue; }
        if (e.op != HUB_RO_SET || is_zero(e.id, 16)) continue;
        check_roster(c, &e);
        if (!p->on || memcmp(p->e.id, e.id, 16)) p->nh = 0;   /* another player in the slot: no poses carry over */
        p->on = 1;
        p->e = e;
        p->rseq = rseq;
    }
}

static float wrap16(float d) { while (d > 32768) d -= 65536; while (d < -32768) d += 65536; return d; }

static void on_poses(HubCli* c, const HubMsg* m)
{
    int64_t d = (int64_t)c->now - (int64_t)m->time;
    if (!c->hall) return;
    /* the clock map: the lowest delay seen, let rise 1 ms a second (clock drift); jitter: the delay above it */
    if (!c->have_off || d < c->clk_off) { c->clk_off = d; c->t_off = c->now; c->have_off = 1; }
    else if (c->now - c->t_off >= 1000) { c->clk_off++; c->t_off = c->now; }
    c->jitter += ((float)(d - c->clk_off) - c->jitter) / 16;
    for (int i = 0; i < m->n && i < HUB_POSES_MAX; i++) {
        const HubPosesEnt* e = &m->e.poses[i];
        Member* p;
        Sample s;
        if (e->slot >= 32 || !(p = &c->mem[e->slot])->on) continue;
        if (p->nh && (int16_t)(e->pose.seq - p->h[p->nh - 1].p.seq) <= 0) continue;   /* older than the newest kept */
        s.p = e->pose;
        s.p.flags &= HUB_PF_ALL;
        s.p.emote = 0;
        if (s.p.motion >= HUB_MOTION_MAX) { s.p.motion = 0; s.p.frame = 0; }
        s.t = (int64_t)m->time - (int64_t)e->age * 4 + c->clk_off;
        if (p->nh == HIST) { memmove(p->h, p->h + 1, (HIST - 1) * sizeof(Sample)); p->nh--; }
        p->h[p->nh++] = s;
    }
}

static void on_instance(HubCli* c, const HubMsg* m, uint32_t rseq)
{
    if (m->slot >= 32 || !m->hall || m->hall == HUB_HALL_NEW) return;   /* (slot: as on_roster) */
    if (m->hall_rev != HUB_HALL_REV) { fail(c, HUB_E_HALL, m->hall_rev); return; }
    for (int s = 0; s < 32; s++)   /* a switch: the old hall's members go; ROSTER ops newer than this INSTANCE (delivered
                                      before it: any order) are the new hall's and stay */
        if (c->mem[s].rseq && (int32_t)(c->mem[s].rseq - rseq) < 0) memset(&c->mem[s], 0, sizeof(c->mem[s]));
    c->inst_rseq = rseq;
    c->hall = m->hall;
    c->want_hall = m->hall;
    c->slot = m->slot;
    c->entering = 0;
    c->reentering = 0;
    c->t_full = 0;
    c->st = HUBC_IN_HALL;
    c->have_off = 0;
    {
        HubEvent e;
        memset(&e, 0, sizeof(e));
        e.type = HUBE_INSTANCE;
        e.hall = m->hall;
        push_ev(c, &e);
    }
}

static void on_halls(HubCli* c, const HubMsg* m)
{
    int prev = 0;
    if (m->n > HUB_HALLS_MAX || m->capacity > 32) return;
    for (int i = 0; i < m->n; i++)   /* sorted, no hall 0, counts within the capacity: else the whole answer goes */
        if (m->e.hall_list[i].hall <= prev || m->e.hall_list[i].hall == HUB_HALL_NEW || m->e.hall_list[i].count > m->capacity) return;
        else prev = m->e.hall_list[i].hall;
    for (int i = 0; i < m->n; i++) {
        c->halls[i].hall = m->e.hall_list[i].hall;
        c->halls[i].count = m->e.hall_list[i].count;
        c->halls[i].full = m->e.hall_list[i].flags & HUB_HF_FULL || m->e.hall_list[i].count == m->capacity;
        c->halls[i].closing = (m->e.hall_list[i].flags & HUB_HF_CLOSING) != 0;
    }
    c->n_halls = m->n;
    c->halls_cap = m->capacity;
    c->halls_new = m->hflags & 1;
    ev_simple(c, HUBE_HALLS, 0, 0);
}

/* ---------------------------------------------------------------- list and proposals (HUB.md 3.7, 3.8) */
static void on_list(HubCli* c, const HubMsg* m)
{
    int k = 0;
    if (m->req != c->list_req || m->n > HUB_LIST_MAX) return;
    for (int i = 0; i < m->n; i++) {
        HubGame g = m->e.games[i];
        if (!g.game_id || is_zero(g.host, 16) || !memcmp(g.host, c->id, 16)) continue;
        if (g.coop_ver != COOP_VERSION || g.rdv_ver != RDV_VERSION) continue;   /* only compatible games (3.11) */
        if (hub_marks(g.host)) continue;   /* muted and hidden hosts' games are not listed (3.10) */
        if (!hub_name_ok(g.name)) { memset(g.name, 0, sizeof(g.name)); strcpy(g.name, PLAYER); }
        if (!hub_build_ok(g.build)) { memset(g.build, 0, sizeof(g.build)); strcpy(g.build, "?"); }
        if (g.used > g.max || g.max != 2) continue;
        c->games[k++] = g;   /* (setup values out of range stay: the screen shows "?") */
    }
    c->n_games = k;
    c->pages = m->pages;
    ev_simple(c, HUBE_LIST, 0, 0);
}

static Prop* find_in(HubCli* c, uint32_t pid)
{
    for (int i = 0; i < IN_MAX; i++) if (c->in[i].used && c->in[i].pid == pid) return &c->in[i];
    return NULL;
}

static void send_reply(HubCli* c, uint32_t pid, int answer)
{
    HubMsg m;
    msg(&m, HUB_REPLY);
    m.pid = pid;
    m.answer = (uint8_t)answer;
    send_rel(c, &m);
}

static void on_proposal(HubCli* c, const HubMsg* m)
{
    HubEvent e;
    Prop* p = NULL;
    if (!m->pid || (m->kind != HUB_K_JOIN && m->kind != HUB_K_INVITE) || find_in(c, m->pid)) return;
    if (!hub_card_check(&m->card) || !memcmp(m->card.id, c->id, 16)) return;   /* (3.4: whatever the hub says) */
    if (m->kind == HUB_K_JOIN && !c->published) { send_reply(c, m->pid, HUB_A_DECLINE); return; }   /* (no game of ours) */
    if (hub_marks(m->card.id)) { send_reply(c, m->pid, HUB_A_DECLINE); return; }   /* muted / hidden: declined silently */
    for (int i = 0; i < IN_MAX && !p; i++) if (!c->in[i].used) p = &c->in[i];
    if (!p) { send_reply(c, m->pid, HUB_A_DECLINE); return; }
    memset(p, 0, sizeof(*p));
    p->used = 1;
    p->pid = m->pid;
    p->kind = m->kind;
    p->t = c->now;
    p->peer = m->card;
    memset(&e, 0, sizeof(e));
    e.type = HUBE_PROPOSAL;
    e.pid = m->pid;
    e.kind = m->kind;
    e.plat = m->plat;
    memcpy(e.id, m->card.id, 16);
    if (hub_name_ok(m->name)) memcpy(e.name, m->name, HUB_NAME_LEN); else strcpy(e.name, PLAYER);
    e.has_setup = (m->pflags & 1) && m->kind == HUB_K_INVITE;
    if (e.has_setup) e.setup = m->setup;   /* (out of range values: "?" on the screen) */
    push_ev(c, &e);
}

static void on_closed(HubCli* c, const HubMsg* m);
static void on_result(HubCli* c, const HubMsg* m)
{
    HubEvent e;
    int answer = m->answer;
    if (!c->out.used || c->out.state || m->cid != c->out.cid || !m->pid) return;
    if (answer == HUB_A_ACCEPT && (!hub_card_check(&m->card) || crypto_verify16(m->card.id, c->out.want))) {
        HubMsg x;   /* (the hub put another player's card in: we do not go on with it) */
        msg(&x, HUB_CANCEL);
        x.cid = c->out.cid;
        send_rel(c, &x);
        answer = HUB_A_CANCELLED;
    }
    c->out.pid = m->pid;
    memset(&e, 0, sizeof(e));
    e.type = HUBE_RESULT;
    e.cid = m->cid;
    e.pid = m->pid;
    e.kind = c->out.kind;
    e.answer = answer >= HUB_A_ACCEPT && answer <= HUB_A_SERVER ? answer : HUB_A_DECLINE;
    memcpy(e.id, c->out.want, 16);
    push_ev(c, &e);
    if (e.answer == HUB_A_ACCEPT) { c->out.state = 1; c->out.peer = m->card; c->out.t = c->now; }
    else memset(&c->out, 0, sizeof(c->out));
    if (c->out.used && c->out.early_pid == m->pid) {   /* its CLOSED came first: it ends now (else we waited for good) */
        static HubMsg x;
        memset(&x, 0, sizeof(x));
        x.pid = m->pid;
        x.answer = (uint8_t)c->out.early_ans;
        on_closed(c, &x);
    }
}

static void on_closed(HubCli* c, const HubMsg* m)
{
    HubEvent e;
    Prop* p = find_in(c, m->pid);
    if (c->out.used && m->pid && m->pid == c->out.pid) memset(&c->out, 0, sizeof(c->out));
    else if (p) memset(p, 0, sizeof(*p));
    else {
        if (c->out.used && !c->out.pid && m->pid) { c->out.early_pid = m->pid; c->out.early_ans = m->answer; }   /* (maybe ours) */
        return;
    }
    memset(&e, 0, sizeof(e));
    e.type = HUBE_CLOSED;
    e.pid = m->pid;
    e.answer = m->answer >= HUB_A_ACCEPT && m->answer <= HUB_A_SERVER ? m->answer : HUB_A_GONE;
    push_ev(c, &e);
}

/* the guest's side: our accepted join (out, kind 1) or an invite we accepted (in, kind 2) */
static void on_handoff_in(HubCli* c, const HubMsg* m)
{
    HubEvent e;
    HubHandoff h;
    const HubCard* host;
    Prop* p = find_in(c, m->pid);
    if (c->out.used && c->out.state && c->out.kind == HUB_K_JOIN && m->pid == c->out.pid) { host = &c->out.peer; c->out.t = c->now; }
    else if (p && p->state && p->kind == HUB_K_INVITE) host = &p->peer;
    else return;
    memset(&e, 0, sizeof(e));
    e.pid = m->pid;
    memcpy(e.id, host->id, 16);
    if (hub_handoff_open(&h, m->blob, c->hsk, host, &c->card, m->pid) && h.rdv_ver == RDV_VERSION && h.coop_ver == COOP_VERSION &&
        rdv_code_norm(h.code, e.room)) {
        e.type = HUBE_HANDOFF;
        memcpy(e.password, h.password, HUB_PW_LEN);
        e.password[HUB_PW_LEN - 1] = 0;
    } else e.type = HUBE_BAD_HANDOFF;
    crypto_wipe(&h, sizeof(h));
    push_ev(c, &e);
    crypto_wipe(&e, sizeof(e));
}

/* ---------------------------------------------------------------- receiving */
static void on_sealed(HubCli* c, const HubMsg* m)
{
    int fresh = 1;
    c->t_rx = c->now;
    c->t_suspect = 0;
    c->suspect_n = 0;
    on_acks(c, m->ack, m->ack_bits);
    if (m->rseq) {
        if (!hub_reliable(m->type)) return;   /* (an unreliable type with a sequence: malformed) */
        fresh = rx_rel(c, m->rseq);
    } else if (hub_reliable(m->type)) return;
    if (!fresh) return;
    switch (m->type) {
    case HUB_KEEPALIVE:
        c->ka_echo = m->time;
        c->ka_reply = 1;
        if (m->echo) { int r = (int)((uint32_t)c->now - m->echo); if (r >= 0 && r < 10000) c->rtt = c->rtt ? (c->rtt * 7 + r) / 8 : r; }
        break;
    case HUB_BYE:   /* a hub that stops (SIGTERM: a restart, an update) or ended our session (no acknowledgements): back as
                       after a crash (2.5); a kick, a ban, a newer session of our ID: over */
        if (m->reason == HUB_B_SHUTDOWN || m->reason == HUB_B_TIMEOUT) { host_log("hub: BYE %d\n", m->reason); reconnect(c); }
        else fail(c, HUBC_E_BYE, (uint32_t)m->reason << 16 | (m->detail > 65535 ? 65535 : m->detail));
        break;
    case HUB_FAIL:
        if (m->code == HUB_E_HALL_FULL && c->entering && c->reentering && !c->hall) {   /* the old hall after a reconnect: placed */
            c->reentering = 0;
            c->want_hall = HUB_HALL_AUTO;
            send_enter(c, HUB_HALL_AUTO);
        } else if (m->code == HUB_E_HALLS_FULL && c->entering && !c->hall) {   /* every hall full: ENTER again in 30 s (+ up to 5 s) */
            uint32_t r = 0;
            rdv_random(&r, sizeof(r));
            c->entering = 0;
            c->t_full = c->now + FULL_RETRY_MS + r % 5001;
        } else if (c->entering && (m->code == HUB_E_HALL_FULL || m->code == HUB_E_RATE || m->code == HUB_E_HALLS_FULL)) c->entering = 0;
        if (c->out.used && !c->out.state && m->detail == c->out.cid) memset(&c->out, 0, sizeof(c->out));   /* (our PROPOSE refused) */
        ev_simple(c, HUBE_FAIL, m->code, m->detail);
        break;
    case HUB_NOTICE:
        if (m->code == HUB_N_RESTRICTED) c->restricted = 1;
        ev_simple(c, HUBE_NOTICE, m->code, m->detail);
        break;
    case HUB_INSTANCE: on_instance(c, m, m->rseq); break;
    case HUB_ROSTER: on_roster(c, m, m->rseq); break;
    case HUB_POSES: on_poses(c, m); break;
    case HUB_HALLS: on_halls(c, m); break;
    case HUB_PUBLISHED: {
        HubEvent e;
        memset(&e, 0, sizeof(e));
        e.type = HUBE_PUBLISHED;
        e.game_id = m->game_id;
        e.code = m->result;
        if (m->result) c->published = 0;
        push_ev(c, &e);
        break;
    }
    case HUB_LIST: on_list(c, m); break;
    case HUB_PROPOSAL_IN: on_proposal(c, m); break;
    case HUB_RESULT: on_result(c, m); break;
    case HUB_CLOSED: on_closed(c, m); break;
    case HUB_HANDOFF_IN: on_handoff_in(c, m); break;
    default: break;   /* (types of later versions, reserved ones: ignored) */
    }
}

/* one datagram from the hub's address: 1 it was this client's */
static int cli_input(HubCli* c, const uint8_t* b, int n)
{
    static HubMsg m;   /* (large; game thread only) */
    int t;
    if (c->st != HUBC_CONNECTING && c->st != HUBC_READY && c->st != HUBC_IN_HALL) return 0;
    t = hub_parse(b, n, &m, NULL);
    if (t == HUB_CHALLENGE) {
        if (m.nonce != c->nonce) return 0;
        if (c->st == HUBC_CONNECTING) on_challenge(c, &m);
        return 1;
    }
    if (t == HUB_ERROR) {   /* (its layout is frozen: parsed whatever HUB_VERSION it carries) */
        if (c->st == HUBC_CONNECTING) {
            if (m.nonce ? m.nonce != c->nonce : !c->auth_n) return 0;   /* (0: the answer to an AUTH) */
            if (m.code == HUB_E_COOKIE) begin(c);   /* stale: from the top */
            else if (m.code == HUB_E_VERSION) { c->hub_ver = m.version; fail(c, HUB_E_VERSION, m.version); }
            else if (m.code < HUB_E_VERSION || m.code > HUB_E_HALLS_FULL || m.code == HUB_E_SESSION) return 1;
            else if (m.nonce || m.code == HUB_E_AUTH) fail(c, m.code, m.detail);
            /* an answer to our AUTH (nonce 0) carries nothing an on-path forger could not copy: BANNED, FULL, NAME... end
               the connect only when the same code comes again REPEAT_MS later (the hub answers every resent AUTH, at most
               once a second), so one forged datagram cannot */
            else if (c->err_code == m.code && c->now - c->t_err >= REPEAT_MS) fail(c, m.code, m.detail);
            else if (c->err_code != m.code) { c->err_code = m.code; c->t_err = c->now; }
        } else if (!m.nonce && m.code == HUB_E_SESSION) {
            if (!c->t_suspect) { c->t_suspect = c->now; c->suspect_n = 1; }
            else if (c->now - c->t_suspect >= REPEAT_MS) c->suspect_n = 2;
        }
        /* (the hub restarted, 2.5; or someone spoofs its address: the ERROR is not authenticated. So it only
           counts when it comes again REPEAT_MS later and no sealed datagram follows for SUSPECT_MS: tick reconnects
           then. Clients sharing one address all see it; only the one whose session is gone stops hearing the hub) */
        return 1;
    }
    if (t < 0 || !m.sealed_only || !c->sid || m.sid != c->sid) {
        if (t == HUB_WELCOME && c->st == HUBC_CONNECTING && c->auth_n) {   /* the session id is new: the keys tell */
            HubSeal s = { c->k.sc, 0, 0, 1 };
            if (hub_parse(b, n, &m, &s) == HUB_WELCOME && m.ctr == 0) { on_welcome(c, &m); return 1; }
        }
        return 0;
    }
    {
        HubSeal s = { c->k.sc, 0, 0, 1 };
        if (hub_parse(b, n, &m, &s) < 16 || rdv_replayed(c->rx_top, c->rx_win, m.ctr)) return 1;   /* (forged, replayed: dropped) */
        rdv_replay_mark(&c->rx_top, &c->rx_win, m.ctr);
        on_sealed(c, &m);
    }
    return 1;
}

int hubc_input(const NetAddr* from, const uint8_t* b, int n)
{
    uint32_t magic;
    int ours = 0;
    if (n < 4) return 0;
    memcpy(&magic, b, 4);
    if (magic != HUB_MAGIC) return 0;   /* (the bytes "CVXH": as RDV_MAGIC, little-endian on every host we build for) */
    for (int i = 0; i < 64; i++)
        if (all[i] && all[i]->st != HUBC_OFF && all[i]->srv.ip == from->ip && all[i]->srv.port == from->port) {
            ours = 1;
            cli_input(all[i], b, n);   /* (each checks the nonce or session id itself) */
        }
    return ours;
}

/* ---------------------------------------------------------------- the clock */
static void tick(HubCli* c, uint64_t now)
{
    HubMsg m;
    c->now = now;
    if (c->st == HUBC_CONNECTING && c->dns) {   /* the hub's name, on net.c's resolver thread */
        int r = net_resolve_poll(c->dns, &c->srv);
        if (r < 0) { c->dns = NULL; fail(c, HUBC_E_RESOLVE, 0); }
        else if (r > 0) { c->dns = NULL; begin(c); }
        else if (now - c->t_start > GIVE_UP_MS) { net_resolve_cancel(c->dns); c->dns = NULL; fail(c, HUBC_E_RESOLVE, 1); }
        return;
    }
    if (c->st == HUBC_CONNECTING) {
        if (now - c->t_start > GIVE_UP_MS) { fail(c, HUBC_E_NO_REPLY, 0); return; }
        if (now - c->t_sent >= RETRY_MS) {
            if (c->auth_n) { send_raw(c, c->auth, c->auth_n); c->t_sent = now; }
            else send_hello(c);
        }
        return;
    }
    if (c->st != HUBC_READY && c->st != HUBC_IN_HALL) return;
    if (now - c->t_rx > SILENT_MS || (c->suspect_n == 2 && now - c->t_suspect >= SUSPECT_MS)) { reconnect(c); return; }
    for (int i = 0; i < RQ_MAX; i++) {   /* resends after max(2 x RTT, 150 ms), at most 1 s */
        Rq* q = &c->rq[i];
        int rto = c->rtt * 2 < 150 ? 150 : c->rtt * 2 > 1000 ? 1000 : c->rtt * 2;
        if (!q->used) continue;
        if (now - q->t_first > UNACKED_MS) { reconnect(c); return; }
        if (now - q->t_sent >= (uint64_t)rto) { q->t_sent = now; send_sealed(c, &q->m, q->rseq); }
    }
    if (c->t_full && now >= c->t_full) { c->t_full = 0; send_enter(c, c->want_hall); }
    if (c->published && c->pub_dirty && now - c->t_pub >= 1000) send_publish(c);
    if (c->st == HUBC_IN_HALL && c->have_pose && now - c->t_pose >= 1000u / c->pose_hz) {
        msg(&m, HUB_POSE);
        m.time = (uint32_t)now;
        m.pose = c->pose;
        m.pose.seq = ++c->pose_seq;
        c->t_pose = now;
        send_sealed(c, &m, 0);
    }
    if (c->out.used && c->out.state && now - c->out.t > ACCEPTED_MS) {   /* (else "Waiting for ..." for good, and no new request) */
        HubEvent e;
        memset(&e, 0, sizeof(e));
        e.type = HUBE_CLOSED; e.pid = c->out.pid; e.answer = HUB_A_TIMEOUT;
        memset(&c->out, 0, sizeof(c->out));
        push_ev(c, &e);
    }
    for (int i = 0; i < IN_MAX; i++)   /* (a bound: the hub closes them long before) */
        if (c->in[i].used && now - c->in[i].t > 1200000) memset(&c->in[i], 0, sizeof(c->in[i]));
    /* (ka_reply: a POSE carries our acknowledgements but no echo. After our address changed (a new socket once a game we
       hosted ended, a NAT rebinding) the hub moves the session only on a KEEPALIVE echoing its probe; a game at 15 frames
       a second or slower sends a POSE at every tick, so without this it never answered one, the session stayed at the
       old address and everything the hub sent, an invite too, went there) */
    if (c->ack_due || c->ka_reply || now - c->t_tx >= KA_MS) {
        msg(&m, HUB_KEEPALIVE);
        m.time = (uint32_t)now;
        m.echo = c->ka_echo;
        send_sealed(c, &m, 0);
        c->ka_reply = 0;
    }
}

/* ---------------------------------------------------------------- the API */
HubCli* hubc_new(void)
{
    HubCli* c = calloc(1, sizeof(HubCli));
    if (!c) return NULL;
    c->own_socket = 0;
    for (int i = 1; i < 64; i++) if (!all[i]) { all[i] = c; return c; }
    free(c);
    return NULL;
}
HubCli* hubc_select(HubCli* c) { HubCli* o = cur; cur = c ? c : &game_cli; return o; }
void hubc_free(HubCli* c)
{
    HubCli* o;
    if (!c || c == &game_cli) return;
    o = hubc_select(c);
    hubc_close(0);
    hubc_select(o == c ? NULL : o);
    for (int i = 1; i < 64; i++) if (all[i] == c) all[i] = NULL;
    crypto_wipe(c, sizeof(*c));
    free(c);
}
void hubc_test_seed(const uint8_t seed[32]) { cur->own_seed = seed != NULL; if (seed) memcpy(cur->seed, seed, 32); }

void hubc_self(const char* name, int plat, int caps, const char* build)
{
    memset(cur->name, 0, sizeof(cur->name));
    memset(cur->build, 0, sizeof(cur->build));
    snprintf(cur->name, sizeof(cur->name), "%s", name && hub_name_ok(name) ? name : PLAYER);
    snprintf(cur->build, sizeof(cur->build), "%s", build && hub_build_ok(build) ? build : "0");
    cur->plat = (uint8_t)plat;
    cur->caps = (uint8_t)(caps & COOP_CAPS_ALL);
}

int hubc_connect(const char* host, int port)
{
    HubCli* c = cur;
    char h[128];
    const char* colon;
    hubc_close(0);
    if (!host || !*host || strlen(host) >= sizeof(h)) return -1;
    snprintf(h, sizeof(h), "%s", host);
    if ((colon = strrchr(h, ':'))) { port = atoi(colon + 1); h[colon - h] = 0; }
    if (port <= 0 || port > 65535) port = HUB_DEFAULT_PORT;
    while (h[0] && h[strlen(h) - 1] == '.') h[strlen(h) - 1] = 0;   /* ("eu.cvxenhanced.de." is the same host: the same pin) */
    if (!h[0]) return -1;
    if (c == &game_cli && !c->name[0]) hubc_self(NULL, 0, 0, NULL);
    snprintf(c->host, sizeof(c->host), "%s", h);
    c->port = port;
    c->pin = same_host(h, EU_HOST) ? 1 : same_host(h, US_HOST) ? 2 : 0;
    if (c == &game_cli) c->own_socket = 1;
    c->now = net_ms();
    c->t_start = c->now;
    if (!net_local_port() && net_open(0) != 1) { fail(c, HUBC_E_SOCKET, 0); return -1; }
    c->st = HUBC_CONNECTING;
    if (net_numeric_host(h) && net_resolve(h, port, &c->srv)) begin(c);   /* (digits: no DNS) */
    else if (!(c->dns = net_resolve_start(h, port))) { fail(c, HUBC_E_RESOLVE, 0); return -1; }
    if (c == &game_cli && getenv("RECVX_HUB_FAKE")) hub_fake_start(h, port, atoi(getenv("RECVX_HUB_FAKE")));   /* (test aid) */
    return 0;
}

void hubc_own_socket(int on) { cur->own_socket = on; }

void hubc_tick(uint64_t now_ms)
{
    if (cur->own_socket && cur->st != HUBC_OFF && cur->st != HUBC_FAILED) {
        uint8_t b[HUB_DGRAM_MAX + 64];
        NetAddr from;
        int n;
        for (int i = 0; i < 256 && (n = net_recv(&from, b, sizeof(b))) >= 0; i++) hubc_input(&from, b, n);
    }
    tick(cur, now_ms);
    if (cur == &game_cli) hub_fake_tick(now_ms);
}

void hubc_close(int reason)
{
    HubCli* c = cur;
    if (c == &game_cli) hub_fake_stop();
    if ((c->st == HUBC_READY || c->st == HUBC_IN_HALL) && c->sid) {
        HubMsg m;
        msg(&m, HUB_BYE);
        m.reason = (uint16_t)reason;
        send_sealed(c, &m, 0);
        send_sealed(c, &m, 0);   /* (twice: one may be lost; the hub's timeout covers the rest) */
    }
    if (c->dns) net_resolve_cancel(c->dns);
    {
        int own = c->own_socket, own_seed = c->own_seed;
        uint8_t seed[32];
        char name[HUB_NAME_LEN], build[HUB_BUILD_LEN];
        uint8_t plat = c->plat, caps = c->caps;
        memcpy(seed, c->seed, 32);
        memcpy(name, c->name, sizeof(name));
        memcpy(build, c->build, sizeof(build));
        crypto_wipe(c, sizeof(*c));   /* every key, the handoffs' passwords in the events */
        c->own_socket = own;
        c->own_seed = own_seed;
        memcpy(c->seed, seed, 32);
        crypto_wipe(seed, 32);
        memcpy(c->name, name, sizeof(name));
        memcpy(c->build, build, sizeof(build));
        c->plat = plat;
        c->caps = caps;
    }
}

int hubc_state(void) { return cur->st; }
int hubc_error(uint32_t* detail) { if (detail) *detail = cur->err_detail; return cur->st == HUBC_FAILED ? cur->err : 0; }
int hubc_hub_version(void) { return cur->hub_ver; }
int hubc_restricted(void) { return cur->restricted; }
int hubc_hall(void) { return cur->hall; }
static int live(void) { return cur->st == HUBC_READY || cur->st == HUBC_IN_HALL; }

void hubc_halls_req(void)
{
    HubMsg m;
    if (!live() || (cur->t_halls && cur->now - cur->t_halls < 1000)) return;
    msg(&m, HUB_HALLS_REQ);
    send_sealed(cur, &m, 0);
    cur->t_halls = cur->now;
}
int hubc_halls(HubHallView* out, int max)
{
    int n = cur->n_halls < max ? cur->n_halls : max;
    if (n > 0) memcpy(out, cur->halls, n * sizeof(*out));
    return n > 0 ? n : 0;
}
int hubc_halls_cap(int* can_new) { if (can_new) *can_new = cur->halls_new; return cur->halls_cap; }

void hubc_enter(int hall, const HubModel* m)
{
    HubCli* c = cur;
    if (hall != HUB_HALL_AUTO && hall != HUB_HALL_NEW && (hall < 1 || hall > HUB_HALLS_MAX)) return;
    if (m && hub_model_ok(m)) c->model = *m; else memset(&c->model, 0, sizeof(c->model));
    c->want_hall = hall;
    c->t_full = 0;
    c->reentering = 0;
    if (live()) send_enter(c, hall);
    else c->in_hall_wanted = 1;   /* (after the handshake) */
}

void hubc_leave(void)
{
    HubCli* c = cur;
    HubMsg m;
    c->in_hall_wanted = c->entering = 0;
    c->t_full = 0;
    if (!live()) return;
    if (c->hall) { msg(&m, HUB_LEAVE); send_rel(c, &m); }
    c->hall = 0;
    memset(c->mem, 0, sizeof(c->mem));
    c->st = HUBC_READY;
}

void hubc_model(const HubModel* mo)
{
    HubMsg m;
    if (!mo || !hub_model_ok(mo)) return;
    cur->model = *mo;
    if (!cur->hall) return;
    msg(&m, HUB_MODEL);
    m.model = *mo;
    send_rel(cur, &m);
}

void hubc_pose(const HubPose* p)
{
    cur->pose = *p;
    cur->pose.flags &= HUB_PF_ALL;
    cur->pose.emote = 0;
    if (cur->pose.motion >= HUB_MOTION_MAX) cur->pose.motion = 0;
    cur->have_pose = 1;
}

/* one ghost at time t (HUB.md 5.3): 0 when it is not to be drawn. Linear between the two samples around t (position,
   ay the shortest way, frame within one motion); past the newest carried on for at most 2 intervals, then held; across
   a motion change or a jump over 20 units no blend: each sample is shown as it is from its time on */
static int ghost_at(HubCli* c, const Member* p, int64_t t, HubGhostView* g)
{
    const Sample *a, *b;
    int interval = 1000 / c->poses_hz, len, i;
    float f, dx, dy, dz;
    if (!p->nh || t - p->h[p->nh - 1].t > 1000) return 0;   /* nothing for a second: not among the K nearest, or gone */
    for (i = p->nh - 1; i >= 0 && p->h[i].t > t; i--) {}
    if (i < 0) { a = b = &p->h[0]; }   /* (before the oldest) */
    else if (i < p->nh - 1) { a = &p->h[i]; b = &p->h[i + 1]; }
    else if (p->nh >= 2) { a = &p->h[i - 1]; b = &p->h[i]; if (t > b->t + 2 * interval) t = b->t + 2 * interval; }
    else a = b = &p->h[i];
    f = b->t > a->t ? (float)(t - a->t) / (float)(b->t - a->t) : 1;
    if (f < 0) f = 0;
    dx = (b->p.x - a->p.x) / 16.0f; dy = (b->p.y - a->p.y) / 16.0f; dz = (b->p.z - a->p.z) / 16.0f;
    if (a->p.motion != b->p.motion || dx * dx + dy * dy + dz * dz > 20 * 20) { if (f >= 1) a = b; f = 0; }
    g->x = a->p.x / 16.0f + dx * f;
    g->y = a->p.y / 16.0f + dy * f;
    g->z = a->p.z / 16.0f + dz * f;
    g->ay = a->p.ay + wrap16((float)b->p.ay - (float)a->p.ay) * f;
    while (g->ay < 0) g->ay += 65536;
    while (g->ay >= 65536) g->ay -= 65536;
    g->motion = a->p.motion;
    g->frame = (a->p.frame + ((float)b->p.frame - (float)a->p.frame) * f) / 16.0f;
    g->flags = (f >= 0.5f ? b : a)->p.flags;
    if (!in_hall(g->x, g->y, g->z)) return 0;   /* (hidden for that pose: 3.11) */
    len = hubc_motion_len ? hubc_motion_len(g->motion) : -1;
    if (!len) { g->motion = 0; g->frame = 0; }
    else if (len > 0 && (g->frame < 0 || g->frame >= len)) g->frame = 0;
    return 1;
}

int hubc_ghosts(HubGhostView* out, int max, uint64_t now_ms)
{
    HubCli* c = cur;
    int n = 0;
    float delay;
    if (c->st != HUBC_IN_HALL || max <= 0) return 0;
    delay = 2000.0f / c->poses_hz + c->jitter;   /* 2 POSES intervals + the jitter, 100..250 ms */
    if (delay < 100) delay = 100;
    if (delay > 250) delay = 250;
    for (int s = 0; s < 32; s++) {
        const Member* p = &c->mem[s];
        HubGhostView g;
        if (!p->on || s == c->slot || (hub_marks(p->e.id) & HUB_MARK_HIDE)) continue;
        memset(&g, 0, sizeof(g));
        if (!ghost_at(c, p, (int64_t)now_ms - (int64_t)delay, &g)) continue;
        g.slot = s;
        g.rflags = p->e.flags;
        g.model = p->e.model;
        memcpy(g.name, p->e.name, HUB_NAME_LEN);
        memcpy(g.id, p->e.id, 16);
        {
            float dx = g.x - c->pose.x / 16.0f, dy = g.y - c->pose.y / 16.0f, dz = g.z - c->pose.z / 16.0f;
            g.dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }
        /* nearest first: insertion into the sorted output, the farthest falls off */
        {
            int i = n < max ? n++ : max;
            if (i == max && !(g.dist < out[max - 1].dist)) continue;
            if (i == max) i = max - 1;
            while (i > 0 && out[i - 1].dist > g.dist) { out[i] = out[i - 1]; i--; }
            out[i] = g;
        }
    }
    return n;
}

int hubc_roster(HubRosterView* out, int max)
{
    int n = 0;
    for (int s = 0; s < 32 && n < max; s++) {
        const Member* p = &cur->mem[s];
        if (!p->on) continue;
        out[n].slot = s;
        out[n].flags = p->e.flags;
        out[n].plat = p->e.plat;
        out[n].coop_ver = p->e.coop_ver;
        memcpy(out[n].id, p->e.id, 16);
        memcpy(out[n].name, p->e.name, HUB_NAME_LEN);
        out[n].model = p->e.model;
        out[n].marks = hub_marks(p->e.id);
        n++;
    }
    return n;
}

int hubc_list(int page)
{
    HubMsg m;
    if (!live() || (cur->t_list && cur->now - cur->t_list < 1000) || page < 0 || page > 65535) return 0;
    msg(&m, HUB_LIST_REQ);
    m.req = ++cur->list_req;
    m.page = (uint16_t)page;
    send_sealed(cur, &m, 0);
    cur->t_list = cur->now;
    return 1;
}
int hubc_games(HubGameView* out, int max, int* pages)
{
    int n = cur->n_games < max ? cur->n_games : max;
    if (n > 0) memcpy(out, cur->games, n * sizeof(*out));
    if (pages) *pages = cur->pages;
    return n > 0 ? n : 0;
}

static int propose(int kind, uint32_t game_id, const uint8_t id[16])
{
    HubCli* c = cur;
    HubMsg m;
    if (!live() || c->restricted || c->out.used) return 0;
    msg(&m, HUB_PROPOSE);
    m.cid = ++c->next_cid ? c->next_cid : ++c->next_cid;
    m.kind = (uint8_t)kind;
    m.game_id = game_id;
    if (kind == HUB_K_INVITE) memcpy(m.id, id, 16);
    if (!send_rel(c, &m)) return 0;
    memset(&c->out, 0, sizeof(c->out));
    c->out.used = 1;
    c->out.cid = m.cid;
    c->out.kind = kind;
    c->out.t = c->now;
    memcpy(c->out.want, id, 16);   /* the card in RESULT must be this player's */
    return (int)m.cid;
}
int hubc_propose_join(uint32_t game_id)
{
    for (int i = 0; i < cur->n_games; i++)   /* (only a game of the last list: its host's ID checks the answer's card) */
        if (cur->games[i].game_id == game_id && game_id) return propose(HUB_K_JOIN, game_id, cur->games[i].host);
    return 0;
}
int hubc_invite(const uint8_t id[16])
{
    if (is_zero(id, 16) || !memcmp(id, cur->id, 16)) return 0;
    return propose(HUB_K_INVITE, 0, id);
}
void hubc_cancel(void)
{
    HubMsg m;
    if (!cur->out.used) return;
    if (live()) { msg(&m, HUB_CANCEL); m.cid = cur->out.cid; send_rel(cur, &m); }
    memset(&cur->out, 0, sizeof(cur->out));
}

void hubc_reply(uint32_t pid, int accept)
{
    Prop* p = find_in(cur, pid);
    if (!p || p->state || !live()) return;
    send_reply(cur, pid, accept ? HUB_A_ACCEPT : HUB_A_DECLINE);
    if (accept) { p->state = 1; p->t = cur->now; }
    else memset(p, 0, sizeof(*p));
}

int hubc_publish(const HubPublish* g)
{
    HubCli* c = cur;
    HubPublish p = *g;
    if (!live() || c->restricted || !hub_setup_ok(&p.setup) || p.max != 2 || p.used < 1 || p.used > p.max || p.state > 1) return 0;
    p.coop_ver = COOP_VERSION;
    p.rdv_ver = RDV_VERSION;
    p.plat = c->plat;
    memcpy(p.build, c->build, HUB_BUILD_LEN);
    p.flags = 0;
    if (c->published && !memcmp(&p, &c->pub, sizeof(p))) return 1;
    c->pub = p;
    c->pub_dirty = 1;
    if (!c->published || c->now - c->t_pub >= 1000) { c->published = 1; send_publish(c); }   /* (else in a second: tick) */
    return 1;
}
void hubc_unpublish(void)
{
    HubMsg m;
    if (!cur->published) return;
    cur->published = cur->pub_dirty = 0;
    if (live()) { msg(&m, HUB_UNPUBLISH); send_rel(cur, &m); }
}

int hubc_handoff(uint32_t pid, const char code[8], const char* password)
{
    HubCli* c = cur;
    const HubCard* guest = NULL;
    Prop* p = find_in(c, pid);
    HubHandoff h;
    HubMsg m;
    char norm[RDV_CODE_LEN + 1], cc[9];
    if (p && p->state && p->kind == HUB_K_JOIN) guest = &p->peer;   /* a join request we accepted: we host */
    else if (c->out.used && c->out.state && c->out.kind == HUB_K_INVITE && c->out.pid == pid) { guest = &c->out.peer; c->out.t = c->now; }   /* our
                                                    invite, accepted (each handoff restarts the hub's wait: ACCEPTED_MS too) */
    memcpy(cc, code, 8);
    cc[8] = 0;
    if (!guest || !live() || !rdv_code_norm(cc, norm) || (password && strlen(password) >= HUB_PW_LEN)) return 0;
    memset(&h, 0, sizeof(h));
    h.kind = 1;
    h.rdv_ver = RDV_VERSION;
    h.coop_ver = COOP_VERSION;
    memcpy(h.code, norm, 9);
    if (password && *password) { h.flags = HUB_PW_FLAG; snprintf(h.password, sizeof(h.password), "%s", password); }
    msg(&m, HUB_HANDOFF);
    m.pid = pid;
    if (!hub_handoff_seal(m.blob, &h, c->hsk, &c->card, guest, pid)) { crypto_wipe(&h, sizeof(h)); return 0; }
    crypto_wipe(&h, sizeof(h));
    return send_rel(c, &m);
}

int hubc_event(HubEvent* ev)
{
    if (!cur->ev_n) return 0;
    *ev = cur->ev[cur->ev_r];
    crypto_wipe(&cur->ev[cur->ev_r], sizeof(HubEvent));
    cur->ev_r = (cur->ev_r + 1) & 31;
    cur->ev_n--;
    return 1;
}

/* ---------------------------------------------------------------- fake players (test aid, HUB.md 7.1) */
#define FAKES_MAX 32
static HubCli* fakes[FAKES_MAX];
static int n_fakes;
static uint64_t t_fakes;

int hub_fake_start(const char* host, int port, int n)
{
    HubCli* o = cur;
    int made = 0;
    hub_fake_stop();
    if (n > FAKES_MAX) n = FAKES_MAX;
    for (int i = 0; i < n; i++) {
        HubCli* c = hubc_new();
        uint8_t seed[32];
        char name[HUB_NAME_LEN];
        HubModel m;
        if (!c) break;
        fakes[n_fakes++] = c;
        hubc_select(c);
        if (!rdv_random(seed, 32)) break;
        hubc_test_seed(seed);   /* (a throwaway identity: never written to recvx.ini) */
        crypto_wipe(seed, 32);
        snprintf(name, sizeof(name), "Fake %02d", (i + 1) % 100);
        hubc_self(name, o->plat, 0, o->build[0] ? o->build : "0");
        if (hubc_connect(host, port)) continue;
        {   /* a spread of looks in turn: Claire, the player looks 2..6 (6 the Dreamcast Steve: an import, Claire without it),
               a catalogue entry, and an import no game has (the viewer's fallback: Claire) */
            static const HubModel looks[8] = { { 0, 0, "" }, { 1, 2, "" }, { 1, 3, "" }, { 1, 4, "" }, { 1, 5, "" }, { 1, 6, "" },
                                               { 2, 8, "Alfred Ashford" }, { 3, 0, "import:none/missing" } };
            m = looks[i % 8];
        }
        hubc_enter(HUB_HALL_AUTO, &m);
        made++;
    }
    hubc_select(o == &game_cli ? NULL : o);
    host_log("hub: %d fake players\n", made);
    return made;
}

/* what the fakes do besides walking (M3's screens; test aid, docs/ARCHITECTURE.md): RECVX_HUB_FAKE_ACT="ms:what,..." at ms
   after they started: pubN (the first N fakes list a game each, their setups spread over the enumerations), invite (fake
   01, inviteK fake K, invites the game's player), unpub (they unlist); RECVX_HUB_FAKE_ANSWER=accept|decline: how they answer the game
   player's invites (else they leave them to time out). Called with fake i selected. */
static void fake_act(int i, uint64_t t)
{
    static const char* act = (const char*)-1;
    static uint64_t done;               /* the last action's time taken */
    HubEvent e;
    const char* ans = getenv("RECVX_HUB_FAKE_ANSWER");
    if (act == (const char*)-1) act = getenv("RECVX_HUB_FAKE_ACT");
    while (hubc_event(&e))
        if (e.type == HUBE_PROPOSAL && ans && (!strcmp(ans, "accept") || !strcmp(ans, "decline"))) hubc_reply(e.pid, !strcmp(ans, "accept"));
    for (const char* a = act; a && *a; a = strchr(a, ',') ? strchr(a, ',') + 1 : NULL) {
        uint64_t at = strtoull(a, NULL, 10);
        const char* w = strchr(a, ':');
        if (!w || at <= done || at > t) continue;
        w++;
        if (!strncmp(w, "pub", 3) && i < atoi(w + 3)) {
            HubPublish g;
            memset(&g, 0, sizeof(g));
            g.setup.game_type = (uint8_t)(i % 2);
            g.setup.difficulty = (uint8_t)(i % 3);
            g.setup.changes = (uint8_t)(i * 2 % 7);
            g.setup.extra = (uint8_t)(i % 4);
            g.setup.rando = (uint8_t)(i % 4);
            g.used = 1; g.max = 2; g.state = (uint8_t)(i % 2);
            hubc_publish(&g);
        } else if (!strncmp(w, "unpub", 5)) hubc_unpublish();
        else if (!strncmp(w, "invite", 6) && i == (atoi(w + 6) > 0 ? atoi(w + 6) - 1 : 0)) {   /* (inviteK: fake K) */
            uint8_t id[16];
            if (hub_my_id(id)) hubc_invite(id);   /* (the game's identity: g_hub's) */
        }
        if (i == n_fakes - 1) done = at;   /* (every fake saw it) */
    }
}

/* RECVX_HUB_FAKE_STILL=1 (test aid): the fakes stand on their spawn points (a ghost to face: M3's ghost menu) */
static int fake_still(void) { static int v = -1; if (v < 0) v = getenv("RECVX_HUB_FAKE_STILL") && *getenv("RECVX_HUB_FAKE_STILL") == '1'; return v; }

/* each fake walks a circle of 12 units through its spawn point (inside the hall's bounds, hub_hall.h) (where the hub's spawn check wants the first pose),
   at 15 units a second (walking: below the hub's speed limit), the walk motion's frames running on */
void hub_fake_tick(uint64_t now)
{
    HubCli* o = cur;
    if (!n_fakes) return;
    if (!t_fakes) t_fakes = now;
    for (int i = 0; i < n_fakes; i++) {
        const HubSpawn* sp = &hub_hall_spawns[i % HUB_HALL_NSPAWN];
        float r = 12, th = now - t_fakes < 100u * (unsigned)(i + 1) || fake_still() ? 0   /* (its first poses at its spawn point) */
                                : (float)(now - t_fakes - 100u * (unsigned)(i + 1)) / 1000.0f * 15 / r;   /* radians: speed / radius */
        HubPose p;
        hubc_select(fakes[i]);
        memset(&p, 0, sizeof(p));
        p.x = (int16_t)((sp->x + r - r * cosf(th)) * 16);
        p.y = (int16_t)(sp->y * 16);
        p.z = (int16_t)((sp->z + r * sinf(th)) * 16);
        p.ay = (uint16_t)((int)(th * 65536 / 6.2831853f) & 0xFFFF);
        p.flags = th > 0 ? HUB_PF_MOVING : 0;
        p.frame = (uint16_t)((now / 33) % 32 * 16);
        hubc_pose(&p);
        tick(fakes[i], now);
        fake_act(i, now - t_fakes);
    }
    hubc_select(o == &game_cli ? NULL : o);
}

void hub_fake_stop(void)
{
    for (int i = 0; i < n_fakes; i++) hubc_free(fakes[i]);
    n_fakes = 0;
    t_fakes = 0;
}

/* ---------------------------------------------------------------- identity and local lists */
int hub_my_id(uint8_t id[16])
{
    uint8_t sk[64], pk[32];
    if (is_zero(g_hub.seed, 32)) return 0;
    hub_identity(g_hub.seed, sk, pk);
    crypto_wipe(sk, 64);
    hub_id_of(pk, id);
    return 1;
}

static int find_mark(uint8_t (*list)[16], int n, const uint8_t id[16])
{
    for (int i = 0; i < n; i++) if (!memcmp(list[i], id, 16)) return i;
    return -1;
}
int hub_marks(const uint8_t id[16])
{
    return (find_mark(g_hub.mute, g_hub.n_mute, id) >= 0 ? HUB_MARK_MUTE : 0) | (find_mark(g_hub.hide, g_hub.n_hide, id) >= 0 ? HUB_MARK_HIDE : 0);
}
static int set_in(uint8_t (*list)[16], int* n, const uint8_t id[16], int on)
{
    int i = find_mark(list, *n, id);
    if (on && i < 0 && *n < HUB_MARKS_MAX) { memcpy(list[(*n)++], id, 16); return 1; }
    if (!on && i >= 0) { memmove(list[i], list[i + 1], (size_t)(*n - i - 1) * 16); (*n)--; return 1; }
    return 0;
}
void hub_set_mark(const uint8_t id[16], int mark, int on)
{
    int ch = 0;
    if (mark & HUB_MARK_MUTE) ch |= set_in(g_hub.mute, &g_hub.n_mute, id, on);
    if (mark & HUB_MARK_HIDE) ch |= set_in(g_hub.hide, &g_hub.n_hide, id, on);
    if (ch) settings_save_later();
}

static int unhex(const char* s, uint8_t* out, int n)
{
    for (int i = 0; i < 2 * n; i++) {
        int c = s[i], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return 0;
        out[i / 2] = (uint8_t)(i & 1 ? out[i / 2] | v : v << 4);
    }
    return s[2 * n] == 0 || s[2 * n] == ' ' || s[2 * n] == '\r' || s[2 * n] == '\n';
}
int hub_ini_line(const char* key, const char* val)
{
    uint8_t b[32];
    if (!strcmp(key, "hub_identity")) { if (unhex(val, b, 32)) memcpy(g_hub.seed, b, 32); crypto_wipe(b, 32); return 1; }
    if (!strcmp(key, "hub_mute")) { if (unhex(val, b, 16)) set_in(g_hub.mute, &g_hub.n_mute, b, 1); return 1; }
    if (!strcmp(key, "hub_hide")) { if (unhex(val, b, 16)) set_in(g_hub.hide, &g_hub.n_hide, b, 1); return 1; }
    if (!strcmp(key, "hub_key")) {   /* "host:port" and the key (the first line of a host counts) */
        const char* sp = strchr(val, ' ');
        char nm[HUB_KNOWN_HOST];
        if (sp && sp > val && sp - val < HUB_KNOWN_HOST && unhex(sp + 1, b, 32) && g_hub.n_known < HUB_KNOWN_MAX) {
            snprintf(nm, sizeof(nm), "%.*s", (int)(sp - val), val);
            if (known_find(nm) < 0) {
                memcpy(g_hub.known[g_hub.n_known].host, nm, sizeof(nm));
                memcpy(g_hub.known[g_hub.n_known++].pk, b, 32);
            }
        }
        return 1;
    }
    return 0;
}
static void hex(FILE* f, const uint8_t* b, int n) { for (int i = 0; i < n; i++) fprintf(f, "%02x", b[i]); }
void hub_ini_write(FILE* f, int key)
{
    if (key) {
        if (!is_zero(g_hub.seed, 32)) { fprintf(f, "hub_identity = "); hex(f, g_hub.seed, 32); fprintf(f, "\n"); }   /* (never sent: HUB.md 3.4) */
        return;
    }
    for (int i = 0; i < g_hub.n_mute; i++) { fprintf(f, "hub_mute = "); hex(f, g_hub.mute[i], 16); fprintf(f, "\n"); }
    for (int i = 0; i < g_hub.n_hide; i++) { fprintf(f, "hub_hide = "); hex(f, g_hub.hide[i], 16); fprintf(f, "\n"); }
    for (int i = 0; i < g_hub.n_known; i++) { fprintf(f, "hub_key = %s ", g_hub.known[i].host); hex(f, g_hub.known[i].pk, 32); fprintf(f, "\n"); }   /* (public keys) */
}
