/* ctest hub_sim (ASan + UBSan): the hub core (hub_server.c, included: its tables are checked) under 240 simulated
   clients doing what games and hostile clients do, in random order, with 3 % loss on the way to them: handshakes (new
   IDs and the same ID again), ENTER (auto, a number, NEW, nonsense), LEAVE, POSE (walking, now and then extremes), MODEL,
   PUBLISH/UNPUBLISH, LIST, HALLS, PROPOSE/REPLY/CANCEL, HANDOFF bursts, BYE, vanishing, zombies that acknowledge
   nothing, NAT rebinding (answering the probe or not), forged sources with the session's keys, junk; reloads with other
   hall numbers now and then. After every ~1000 steps the core's bookkeeping must hold: sessions, halls and their
   members, games and their hosts, proposals and both their sides, the counters, halls_min open; nothing to forged
   sources beyond what they sent. (Written for the stress test of 2026-12-16, /work/Projekte/recvx-hub-stress: its
   liveness part, argv[3] = 1, found the client's proposal ordering bugs; it reports client-side artifacts too, as these
   clients never resend, so it is off in ctest.)
   usage: sim_hub [STEPS [SEED [LIVENESS]]] */
#include "../hub/hub_server.c"
#include <math.h>

#define NC 240
static uint64_t now = 10000000;
static unsigned long long rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }
static long fails_n;
#define CHECK(c, ...) do { if (!(c)) { fails_n++; if (fails_n < 30) { printf("FAIL step %ld: ", step); printf(__VA_ARGS__); printf("\n"); } } } while (0)
static long step;

enum { C_OFF, C_HELLO, C_AUTH, C_LIVE };
typedef struct Cl {
    int st, zombie, rebind;
    RdvAddr a, a2;              /* a: where it sends from; a2: its NAT rebinding target */
    uint8_t seed[32], isk[64], ipk[32], esk[32], epk[32], hsk[32], hpk[32], id[16];
    uint32_t nonce, sid, rseq, rx_ack;
    uint64_t ctr, rx_top, rx_win, rx_bits;
    HubKeys k;
    int hall, slot, has_pose; double px, pz, ang; int spawn;
    uint32_t game_id;
    /* proposals */
    uint32_t out_cid, out_pid; uint64_t out_ms; int out_answered;   /* our open one */
    uint32_t in_pid[8]; uint64_t in_ms[8];                           /* incoming, not yet CLOSED */
    uint32_t acc_pid, early_closed;                                                 /* accepted (we may HANDOFF) */
    uint64_t live_ms;
} Cl;
static Cl cl[NC];
static uint32_t games_seen[64]; static int ngs;
static long long forged_in, forged_out;
static unsigned long long rx_msgs[64], tx_msgs[64];

static Cl* by_addr(const RdvAddr* to)
{
    int i = to->ip[2] * 256 + to->ip[3] - 1;
    if (to->ip[0] != 10 || i < 0 || i >= NC) return NULL;
    return &cl[i];
}
static void cl_ack(Cl* c, uint32_t r)
{
    uint32_t d = r - c->rx_ack - 1;
    if (r <= c->rx_ack || d >= 33) return;
    c->rx_bits |= 1ull << d;
    while (c->rx_bits & 1) { c->rx_bits >>= 1; c->rx_ack++; }
}
static void send_c(Cl* c, HubMsg* m, const RdvAddr* from);
static void in_add(Cl* c, uint32_t pid) { for (int i = 0; i < 8; i++) if (!c->in_pid[i]) { c->in_pid[i] = pid; c->in_ms[i] = now; return; } }
static void in_del(Cl* c, uint32_t pid) { for (int i = 0; i < 8; i++) if (c->in_pid[i] == pid) c->in_pid[i] = 0; }

static void cl_reset(Cl* c) { c->st = C_OFF; c->sid = 0; c->hall = 0; c->out_pid = c->out_cid = 0; memset(c->in_pid, 0, sizeof(c->in_pid)); c->acc_pid = 0; c->game_id = 0; }

static void deliver(const RdvAddr* to, const uint8_t* b, int n)
{
    Cl* c = by_addr(to);
    HubMsg m;
    int t;
    if (to->ip[0] == 203) { forged_out += n; return; }
    if (!c || (to->port != c->a.port && to->port != c->a2.port)) return;   /* (an old session's: that socket is gone) */
    if (rnd() % 100 < 3) return;   /* loss */
    t = b[6];
    if (t == HUB_CHALLENGE && c->st == C_HELLO) {
        HubMsg a;
        uint8_t o[HUB_AUTH_LEN];
        HubSeal s = { 0 };
        if (hub_parse(b, n, &m, NULL) != HUB_CHALLENGE || m.nonce != c->nonce) return;
        if (!hub_client_keys(&c->k, c->esk, c->epk, m.spk, m.epk, m.cookie)) return;
        memset(&a, 0, sizeof(a));
        a.type = HUB_AUTH; a.nonce = c->nonce;
        memcpy(a.cookie, m.cookie, 16); memcpy(a.epk, c->epk, 32);
        memcpy(a.auth.ipk, c->ipk, 32); memcpy(a.auth.hpk, c->hpk, 32);
        { static const char* nm[] = { "A", "Zzzzzzzzzzzzzzz", "Bob (x)", "a.b-c_d!?'+", "Player" }; snprintf(a.auth.name, sizeof(a.auth.name), "%s", nm[(c - cl) % 5]); }
        snprintf(a.auth.build, sizeof(a.auth.build), "sim");
        a.auth.coop_ver = 63; a.auth.rdv_ver = RDV_VERSION;
        hub_auth_sign(&a, c->isk, m.epk, m.spk);
        s.key = c->k.cs;
        c->st = C_AUTH;
        hub_input(&c->a, o, hub_build(o, sizeof(o), &a, &s), now);
        return;
    }
    if (t == HUB_ERROR) { if (c->st != C_OFF) cl_reset(c); return; }
    if (c->st < C_AUTH) return;
    {
        HubSeal s = { c->k.sc, 0, 0, 1 };
        if ((t = hub_parse(b, n, &m, &s)) < 0) { CHECK(0, "client %d: hub frame type %d does not parse (%d)", (int)(c - cl), b[6], t); return; }
        if (rdv_replayed(c->rx_top, c->rx_win, m.ctr + 1)) return;
        rdv_replay_mark(&c->rx_top, &c->rx_win, m.ctr + 1);
    }
    rx_msgs[t & 63]++;
    if (m.rseq) { uint32_t was = c->rx_ack; uint64_t bits = c->rx_bits; cl_ack(c, m.rseq);
        if (was == c->rx_ack && bits == c->rx_bits) { if (t != HUB_NOTICE || c->st != C_LIVE) return; } }   /* copy */
    if (c->zombie) return;
    switch (t) {
    case HUB_WELCOME: if (c->st == C_AUTH) { c->sid = m.sid; c->st = C_LIVE; c->live_ms = now; } break;
    case HUB_BYE: cl_reset(c); break;
    case HUB_INSTANCE: c->hall = m.hall; c->slot = m.slot; c->has_pose = 0; break;
    case HUB_PUBLISHED: if (m.game_id) { c->game_id = m.game_id; games_seen[ngs++ & 63] = m.game_id; } break;
    case HUB_LIST: for (int i = 0; i < m.n; i++) games_seen[ngs++ & 63] = m.e.games[i].game_id; break;
    case HUB_PROPOSAL_IN: in_add(c, m.pid); break;
    case HUB_RESULT:
        if (c->out_cid && m.cid == c->out_cid) {
            c->out_answered = 1;
            if (m.pid && m.pid == c->early_closed) { c->out_cid = c->out_pid = 0; c->early_closed = 0; break; }   /* (its CLOSED came first) */
            if (m.answer == HUB_A_ACCEPT) { c->out_pid = m.pid; c->acc_pid = m.pid; }
            else if (!m.pid) c->out_cid = 0;   /* refused up front: no CLOSED follows */
            else c->out_pid = m.pid;
        }
        break;
    case HUB_CLOSED:
        if (m.pid == c->out_pid) c->out_pid = c->out_cid = 0;
        else if (c->out_cid && !c->out_pid) c->early_closed = m.pid;
        if (m.pid == c->acc_pid) c->acc_pid = 0;
        in_del(c, m.pid);
        break;
    case HUB_FAIL:
        if (c->out_cid && m.detail == c->out_cid && !c->out_pid) c->out_cid = 0;
        if (m.code == HUB_E_HALL_FULL || m.code == HUB_E_HALLS_FULL) {}
        break;
    case HUB_KEEPALIVE:   /* a path probe (time = token) from the candidate address: echo it from there */
        if (c->rebind && m.time) { HubMsg k; memset(&k, 0, sizeof(k)); k.type = HUB_KEEPALIVE; k.echo = m.time; send_c(c, &k, &c->a2); }
        break;
    }
}

static void send_c(Cl* c, HubMsg* m, const RdvAddr* from)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal s = { c->k.cs, c->sid, ++c->ctr, 0 };
    int n;
    m->rseq = hub_reliable(m->type) ? ++c->rseq : 0;
    m->ack = c->rx_ack; m->ack_bits = (uint32_t)(c->rx_bits >> 1);
    if (c->zombie) m->ack = 0, m->ack_bits = 0;
    if (!(n = hub_build(b, sizeof(b), m, &s))) { c->rseq -= !!m->rseq; return; }
    tx_msgs[m->type & 63]++;
    hub_input(from ? from : &c->a, b, n, now);
}

static void hello(Cl* c)
{
    HubMsg m;
    uint8_t b[HUB_HELLO_LEN];
    cl_reset(c);
    if (rnd() % 4 == 0) rdv_random(c->seed, 32);   /* a new identity now and then; else the same ID again (a restart) */
    hub_identity(c->seed, c->isk, c->ipk);
    hub_id_of(c->ipk, c->id);
    rdv_random(c->esk, 32); rdv_random(c->hsk, 32); rdv_random(&c->nonce, 4);
    crypto_x25519_public_key(c->epk, c->esk);
    crypto_x25519_public_key(c->hpk, c->hsk);
    c->ctr = c->rx_top = c->rx_win = c->rx_bits = 0; c->rseq = c->rx_ack = 0;
    c->zombie = rnd() % 40 == 0;
    c->rebind = 0;
    c->a2.port = 0;
    c->a.port = (uint16_t)(30000 + (c->a.port + 7) % 30000);
    memset(&m, 0, sizeof(m));
    m.type = HUB_HELLO; m.nonce = c->nonce;
    c->st = C_HELLO;
    hub_input(&c->a, b, hub_build(b, sizeof(b), &m, NULL), now);
}

static void pose(Cl* c)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_POSE;
    m.time = (uint32_t)now;
    if (!c->has_pose) { c->spawn = rnd() % HUB_HALL_NSPAWN; c->ang = 0; c->has_pose = 1; }
    c->ang += 0.05;
    m.pose.x = (int16_t)lrint((hub_hall_spawns[c->spawn].x + 6 - 6 * cos(c->ang)) * 16);
    m.pose.y = (int16_t)lrint(hub_hall_spawns[c->spawn].y * 16);
    m.pose.z = (int16_t)lrint((hub_hall_spawns[c->spawn].z + 6 * sin(c->ang)) * 16);
    m.pose.flags = (uint8_t)(rnd() % 16 == 0 ? HUB_PF_MENU : HUB_PF_MOVING);
    m.pose.motion = (uint16_t)(rnd() % 600);
    if (rnd() % 20 == 0) {   /* hostile: extremes */
        static const int16_t ex[] = { 32767, -32768, 0, -1, 1, 16384 };
        m.pose.x = ex[rnd() % 6]; m.pose.y = ex[rnd() % 6]; m.pose.z = ex[rnd() % 6];
        m.pose.ay = (uint16_t)rnd(); m.pose.motion = (uint16_t)rnd(); m.pose.frame = (uint16_t)rnd(); m.pose.flags = (uint8_t)rnd(); m.pose.seq = (uint16_t)rnd();
    }
    send_c(c, &m, NULL);
}

static void act(Cl* c)
{
    HubMsg m;
    int r = (int)(rnd() % 1000);
    memset(&m, 0, sizeof(m));
    if (c->st == C_OFF) { if (r < 30) hello(c); return; }
    if (c->st != C_LIVE) { if (r < 5) hello(c); return; }   /* a lost CHALLENGE/WELCOME: again */
    if (r < 400) { if (c->hall) pose(c); else { m.type = HUB_KEEPALIVE; m.time = (uint32_t)now; send_c(c, &m, NULL); } return; }
    if (r < 430) {   /* ENTER: auto, a hall, NEW, nonsense */
        static const uint16_t h[] = { 0, 0, 0, 1, 2, 3, 5, 9, 0xFFFF, 300, 255, 256 };
        m.type = HUB_ENTER; m.hall = h[rnd() % 12];
        m.model.kind = (uint8_t)(rnd() % 2); m.model.num = m.model.kind ? (uint16_t)(1 + rnd() % 5) : 0;
        send_c(c, &m, NULL); return;
    }
    if (r < 440) { m.type = HUB_LEAVE; send_c(c, &m, NULL); c->hall = 0; return; }
    if (r < 470) { m.type = HUB_MODEL; m.model.kind = (uint8_t)(rnd() % 2); m.model.num = m.model.kind ? (uint16_t)(1 + rnd() % 6) : 0; send_c(c, &m, NULL); return; }
    if (r < 490) { m.type = HUB_PUBLISH; m.pub.max = 2; m.pub.used = (uint8_t)(1 + rnd() % 2); strcpy(m.pub.build, "sim"); m.pub.state = (uint8_t)(rnd() % 2); send_c(c, &m, NULL); return; }
    if (r < 495) { m.type = HUB_UNPUBLISH; send_c(c, &m, NULL); c->game_id = 0; return; }
    if (r < 520) { m.type = HUB_LIST_REQ; m.req = rnd(); m.page = (uint16_t)(rnd() % 3); send_c(c, &m, NULL); return; }
    if (r < 540) { m.type = HUB_HALLS_REQ; send_c(c, &m, NULL); return; }
    if (r < 600) {   /* PROPOSE (one open at a time, as the game) */
        if (c->out_cid && rnd() % 8) return;
        m.type = HUB_PROPOSE;
        m.cid = c->out_cid = rnd() | 1;
        c->out_pid = 0; c->out_ms = now; c->out_answered = 0;
        if (rnd() & 1) { m.kind = HUB_K_JOIN; m.game_id = ngs ? games_seen[rnd() % (ngs < 64 ? ngs : 64)] : 1; }
        else { m.kind = HUB_K_INVITE; memcpy(m.id, cl[rnd() % NC].id, 16); }
        send_c(c, &m, NULL); return;
    }
    if (r < 660) {   /* REPLY to an incoming one (or a stale/foreign pid) */
        int i = (int)(rnd() % 8);
        m.type = HUB_REPLY; m.pid = c->in_pid[i] ? c->in_pid[i] : rnd();
        m.answer = (uint8_t)(rnd() % 3 ? HUB_A_ACCEPT : HUB_A_DECLINE);
        if (rnd() % 3 == 0) return;   /* most are left to time out sometimes */
        send_c(c, &m, NULL); return;
    }
    if (r < 680) { m.type = HUB_CANCEL; m.cid = rnd() % 4 ? c->out_cid : rnd(); send_c(c, &m, NULL); return; }
    if (r < 720) {   /* HANDOFF (bursts) for an accepted one, or a stranger's pid */
        int k = rnd() % 5 == 0 ? 10 : 1;
        uint32_t pid = c->acc_pid ? c->acc_pid : c->in_pid[rnd() % 8];
        if (rnd() % 10 == 0) pid = rnd();
        while (k--) { memset(&m, 0, sizeof(m)); m.type = HUB_HANDOFF; m.pid = pid; rdv_random(m.blob, HUB_BLOB_LEN); send_c(c, &m, NULL); }
        return;
    }
    if (r < 723) { m.type = HUB_BYE; send_c(c, &m, NULL); cl_reset(c); return; }
    if (r < 726) { cl_reset(c); return; }   /* vanishes (the hub times it out) */
    if (r < 730) {   /* NAT rebinding: from another port (sometimes it answers the probe) */
        c->a2 = c->a; c->a2.port = (uint16_t)(c->a.port + 1 + rnd() % 3); c->rebind = rnd() % 2;
        m.type = HUB_KEEPALIVE; m.time = (uint32_t)now; send_c(c, &m, &c->a2);
        if (c->rebind) c->a = c->a2;   /* (it moved: from now on it sends from there) */
        return;
    }
    if (r < 740) {   /* forged source with the session's keys */
        RdvAddr f; uint8_t b[HUB_DGRAM_MAX]; HubSeal s = { c->k.cs, c->sid, ++c->ctr, 0 }; int n;
        memset(&f, 0, sizeof(f)); f.fam = 4; f.ip[0] = 203; f.ip[3] = (uint8_t)rnd(); f.port = (uint16_t)rnd();
        m.type = rnd() & 1 ? HUB_KEEPALIVE : HUB_POSE; m.time = (uint32_t)now;
        n = hub_build(b, sizeof(b), &m, &s);
        forged_in += n;
        hub_input(&f, b, n, now);
        return;
    }
    if (r < 750) {   /* garbage */
        RdvAddr f = c->a; uint8_t b[HUB_DGRAM_MAX + 1]; int n = (int)(rnd() % (HUB_DGRAM_MAX + 2));
        for (int i = 0; i < n; i++) b[i] = (uint8_t)rnd();
        if (n > 8 && rnd() % 2) { b[0] = 'C'; b[1] = 'V'; b[2] = 'X'; b[3] = 'H'; b[4] = 1; b[5] = 0; b[6] = (uint8_t)(rnd() % 64); b[7] = 0; }
        if (rnd() % 2) { f.ip[0] = 203; forged_in += n; }
        hub_input(&f, b, n, now);
        return;
    }
    m.type = HUB_KEEPALIVE; m.time = (uint32_t)now; send_c(c, &m, NULL);
}

/* the core's own bookkeeping */
static void invariants(void)
{
    int i, j, nsess = 0, ningames = 0, nprops = 0, inhalls = 0;
    for (i = 0; i < cfg.max_players; i++) {
        Sess* s = &ss[i];
        if (!s->sid) continue;
        nsess++;
        CHECK((int)(s->sid & 0xFFFF) == i + 1, "sid index");
        CHECK(s->nq >= 0 && s->nq <= QMAX, "nq %d", s->nq);
        for (j = 1; j < s->nq; j++) CHECK(s->q[j].rseq > s->q[j - 1].rseq, "queue order");
        if (s->hall) {
            CHECK(s->hall >= 1 && s->hall <= 256 && halls[s->hall].open, "session %d in a closed hall %d", i, s->hall);
            CHECK(s->slot >= 0 && s->slot < 32 && halls[s->hall].m[s->slot] == i + 1, "slot mismatch");
        }
        if (s->game) CHECK(games[s->game - 1].id && games[s->game - 1].sess == i, "game backlink");
        if (s->prop) CHECK(props[s->prop - 1].pid && props[s->prop - 1].from == i && props[s->prop - 1].from_sid == s->sid &&
                           props[s->prop - 1].state != P_HANDED, "prop backlink state %d", props[s->prop - 1].state);
    }
    CHECK(nsess == nss && (unsigned)nss == st.sessions, "session count %d %d %u", nsess, nss, st.sessions);
    for (i = 1; i <= 256; i++) {
        int c = 0;
        if (!halls[i].open) { CHECK(!halls[i].count, "closed hall %d with %d", i, halls[i].count); continue; }
        for (j = 0; j < 32; j++)
            if (halls[i].m[j]) { c++; CHECK(ss[halls[i].m[j] - 1].sid && ss[halls[i].m[j] - 1].hall == i && ss[halls[i].m[j] - 1].slot == j, "member stale"); }
        CHECK(c == halls[i].count, "hall %d count %d/%d", i, c, halls[i].count);
        inhalls += c;
    }
    CHECK((unsigned)inhalls == st.players_in_halls, "players_in_halls %d %u", inhalls, st.players_in_halls);
    { int nc; halls_open(&nc); CHECK(nc >= min_open(), "open halls %d below min", nc); }
    for (i = 0; i < cfg.max_games; i++)
        if (games[i].id) { ningames++; CHECK(ss[games[i].sess].sid && ss[games[i].sess].game == i + 1, "game owner gone"); }
    CHECK((unsigned)ningames == st.games, "games %d %u", ningames, st.games);
    for (i = 0; i < cfg.max_players; i++)
        if (props[i].pid) {
            nprops++;
            CHECK(ss[props[i].from].sid == props[i].from_sid && ss[props[i].to].sid == props[i].to_sid, "proposal with a gone side");
            CHECK(props[i].deadline <= now + (uint64_t)(cfg.handoff_timeout > cfg.proposal_timeout ? cfg.handoff_timeout : cfg.proposal_timeout) * 1000 + 1,
                  "deadline far");
        }
    CHECK((unsigned)nprops == st.proposals, "proposals %d %u", nprops, st.proposals);
}

/* nobody waits forever: an open proposal of a live client ends within the time-outs */
static void liveness(void)
{
    uint64_t lim = (uint64_t)(cfg.proposal_timeout + cfg.handoff_timeout + 30) * 1000;
    for (int i = 0; i < NC; i++) {
        Cl* c = &cl[i];
        Sess* sv = by_sid(c->sid);
        Prop* pp;
        if (c->st != C_LIVE || c->zombie) continue;
        if (!sv) { if (c->out_cid && now - c->out_ms > lim) c->out_cid = 0; for (int k = 0; k < 8; k++) if (c->in_pid[k] && now - c->in_ms[k] > lim) c->in_pid[k] = 0; continue; }   /* (its session ended unseen: a game reconnects) */
        if (c->out_cid && now - c->out_ms > lim && (pp = prop_by_pid(c->out_pid)) && pp->state == P_HANDED) c->out_ms = now;   /* (re-handoffs keep it open: by design) */
        if (c->out_cid && now - c->out_ms > lim) { pp = prop_by_pid(c->out_pid); CHECK(0, "client %d waits on its proposal %u ms (answered %d pid %08x; hub: prop %d state %d deadline in %lld, s->prop %d, nq %d; hub rx_ack %u, our rseq %u)", i, (unsigned)(now - c->out_ms), c->out_answered, c->out_pid, pp != NULL, pp ? pp->state : -1, pp ? (long long)pp->deadline - (long long)now : 0, sv->prop, sv->nq, sv->rx_ack, c->rseq); c->out_cid = 0; }
        for (int k = 0; k < 8; k++) {
            if (c->in_pid[k] && now - c->in_ms[k] > lim && (pp = prop_by_pid(c->in_pid[k])) && pp->state == P_HANDED) c->in_ms[k] = now;
            if (c->in_pid[k] && now - c->in_ms[k] > lim) { pp = prop_by_pid(c->in_pid[k]); CHECK(0, "client %d holds an incoming %08x for %u ms (hub: prop %d state %d, nq %d)", i, c->in_pid[k], (unsigned)(now - c->in_ms[k]), pp != NULL, pp ? pp->state : -1, sv->nq); c->in_pid[k] = 0; }
        }
    }
}

int main(int argc, char** argv)
{
    long steps = argc > 1 ? atol(argv[1]) : 300000;
    int live = argc > 3 && atoi(argv[3]);
    HubConfig c;
    uint8_t key[1][32] = { { 9 } };
    FILE* nul = fopen("/dev/null", "w");
    rng = argc > 2 ? strtoull(argv[2], 0, 0) : 88172645463325252ull;
    if (!rng) rng = 1;
    hub_log = nul;
    hub_defaults(&c);
    c.max_players = 200; c.max_games = 64; c.sessions_per_ip = 8; c.hello_per_sec = 1000; c.hello_total_per_sec = 100000;
    c.halls = 12; c.players_per_hall = 12; c.hall_fill = 10; c.halls_min = 5; c.halls_open_at = 80;
    c.switch_cooldown = 1; c.switches_per_min = 30; c.proposals_per_min = 60; c.proposal_timeout = 20; c.handoff_timeout = 30; c.decline_cooldown = 5;
    c.msgs_per_sec = 200; c.in_kbps = 64;
    hub_proc.start_ms = now; hub_proc.started_at = 1.8e9;
    if (!hub_init(&c, (const uint8_t(*)[32])key, 1, deliver, now)) { printf("init failed\n"); return 2; }
    for (int i = 0; i < NC; i++) {
        memset(&cl[i].a, 0, sizeof(RdvAddr));
        cl[i].a.fam = 4; cl[i].a.ip[0] = 10; cl[i].a.ip[2] = (uint8_t)((i + 1) >> 8); cl[i].a.ip[3] = (uint8_t)((i + 1) & 255);
        rdv_random(cl[i].seed, 32);
    }
    for (step = 0; step < steps; step++) {
        Cl* x = &cl[rnd() % NC];
        act(x);
        if (step % 8 == 0) { now += 1 + rnd() % 12; hub_tick(now); }
        if (step % 50000 == 0 && step) {   /* a reload with other numbers now and then (halls up and down) */
            HubConfig d = c;
            d.halls = 6 + (int)(rnd() % 10); d.players_per_hall = 4 + (int)(rnd() % 20); d.halls_min = 1 + (int)(rnd() % 8);
            d.halls_open_at = 30 + (int)(rnd() % 70);
            hub_reconfig(&d, now);
        }
        if (step % 997 == 0) invariants();
        if (live && step % 5003 == 0) liveness();
        if (step % 1000000 == 0 && step) {
            char t[4096]; hub_summary(t, sizeof(t));
            printf("step %ld t=%.0fs: %s\n", step, (now - 10000000) / 1000.0, t); fflush(stdout);
        }
    }
    invariants();
    {
        char t[16384];
        hub_summary(t, sizeof(t));
        printf("%s\n", t);
        printf("rx: welcome %llu instance %llu roster %llu poses %llu proposal_in %llu result %llu closed %llu handoff_in %llu fail %llu bye %llu\n",
               rx_msgs[HUB_WELCOME], rx_msgs[HUB_INSTANCE], rx_msgs[HUB_ROSTER], rx_msgs[HUB_POSES], rx_msgs[HUB_PROPOSAL_IN], rx_msgs[HUB_RESULT],
               rx_msgs[HUB_CLOSED], rx_msgs[HUB_HANDOFF_IN], rx_msgs[HUB_FAIL], rx_msgs[HUB_BYE]);
        printf("props by result:"); for (int i = 1; i < 11; i++) printf(" %llu", st.props[i]); printf("; handoffs %llu, switch ok %llu full %llu\n", st.handoffs, st.switch_ok, st.switch_full);
    }
    printf("sim_hub: %ld steps, %.0f s simulated; to forged sources %lld of %lld bytes; %ld failures\n", steps, (now - 10000000) / 1000.0, forged_out, forged_in, fails_n);
    hub_free();
    return fails_n || forged_out > forged_in;
}
