/* ctest hub_fuzz (ASan + UBSan): the hub protocol and server core against hostile input, both
   directions. Client to server: mutated clear datagrams (HELLO, AUTH, STATUS, OPER), and sealed
   messages of every type with random fields and mutated plaintext, sealed with real session keys
   so they reach the core's logic; the core's time moves on in between (time-outs, POSES,
   resends). Server to client: every type with random fields and mutated frames through
   hub_parse with the key, as a game parses them. Every clear reply is checked against the
   amplification rule; sealed datagrams also come from forged sources (never answered with more bytes than they sent)
   and from another port of the session, whose probe token is echoed now and then (NAT rebinding). libFuzzer-ready:
   LLVMFuzzerTestOneInput takes one datagram. */
#include "../hub/hub_server.h"
#include "../src/net/hub_hall.h"
#include "monocypher.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t now = 5000000;
static unsigned long long rng = 88172645463325252ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }
static int last_in, amp_bad;
static uint8_t got[HUB_DGRAM_MAX];
static int got_n;
static uint32_t last_pid, last_game;   /* seen in the hub's answers: proposals and games the fuzzer can then answer / ask */
static void seen(const RdvAddr* to, const uint8_t* b, int n);
static long long forged_in, forged_out;   /* bytes from / to the forged sources (203.0.113.200+): out never above in */
static uint32_t tok[8];                    /* the last path probe token each session's other port got (echoed: a move) */
static void cap(const RdvAddr* to, const uint8_t* b, int n)
{
    int t = b[6];
    if ((t == HUB_CHALLENGE || t == HUB_ERROR) && n > last_in) amp_bad++;
    if (to->ip[3] >= 200) forged_out += n;
    if (t == HUB_KEEPALIVE && to->port > 40000 && to->ip[3] < 200) seen(to, b, n);
    if (n <= HUB_DGRAM_MAX && (t == HUB_CHALLENGE || t == HUB_WELCOME)) { memcpy(got, b, n); got_n = n; }
    if (t == HUB_PROPOSAL_IN || t == HUB_RESULT || t == HUB_PUBLISHED) seen(to, b, n);
}
static void input(const RdvAddr* a, const uint8_t* b, int n) { last_in = n; hub_input(a, b, n, now); }

typedef struct { RdvAddr a; uint8_t isk[64], ipk[32], esk[32], epk[32]; HubKeys k; uint32_t sid; uint64_t ctr; uint32_t rseq; } C;
static C cl[8];
static void seen(const RdvAddr* to, const uint8_t* b, int n)
{
    int i;
    for (i = 0; i < 8; i++)
        if (cl[i].sid && !memcmp(cl[i].a.ip, to->ip, 4)) {
            HubMsg m;
            HubSeal s = { cl[i].k.sc, 0, 0, 1 };
            if (hub_parse(b, n, &m, &s) <= 0) return;
            if (m.type == HUB_KEEPALIVE) { tok[i] = m.time; return; }
            if (m.pid) last_pid = m.pid;
            if (m.game_id) last_game = m.game_id;
            return;
        }
}

static void addr(RdvAddr* a, int i) { memset(a, 0, sizeof(*a)); a->fam = 4; a->ip[0] = 203; a->ip[1] = 0; a->ip[2] = 113; a->ip[3] = (uint8_t)(1 + i); a->port = 40000; }

static void handshake(C* c, int i)
{
    uint8_t b[HUB_DGRAM_MAX], seed[32];
    HubMsg m, r;
    HubSeal s = { 0 };
    int n;
    memset(c, 0, sizeof(*c));
    addr(&c->a, i);
    memset(seed, i + 1, 32);
    hub_identity(seed, c->isk, c->ipk);
    memset(c->esk, 0x40 + i, 32);
    c->esk[0] ^= (uint8_t)rnd();
    crypto_x25519_public_key(c->epk, c->esk);
    memset(&m, 0, sizeof(m));
    m.type = HUB_HELLO;
    got_n = 0;
    input(&c->a, b, hub_build(b, sizeof(b), &m, NULL));
    if (hub_parse(got, got_n, &r, NULL) != HUB_CHALLENGE) return;
    hub_client_keys(&c->k, c->esk, c->epk, r.spk, r.epk, r.cookie);
    memset(&m, 0, sizeof(m));
    m.type = HUB_AUTH;
    memcpy(m.cookie, r.cookie, 16); memcpy(m.epk, c->epk, 32); memcpy(m.auth.ipk, c->ipk, 32);
    snprintf(m.auth.name, sizeof(m.auth.name), "F%d", i); strcpy(m.auth.build, "fuzz"); m.auth.coop_ver = 63; m.auth.rdv_ver = RDV_VERSION;
    hub_auth_sign(&m, c->isk, r.epk, r.spk);
    s.key = c->k.cs;
    n = hub_build(b, sizeof(b), &m, &s);
    got_n = 0;
    input(&c->a, b, n);
    if (got_n && hub_parse(got, got_n, &r, NULL) == HUB_WELCOME) c->sid = r.sid;
}

/* a message of type t with random fields (strings and counts kept so it builds) */
static void random_msg(HubMsg* m, int t)
{
    uint8_t* p = (uint8_t*)m;
    size_t i;
    for (i = 0; i < sizeof(*m); i++) p[i] = (uint8_t)rnd();
    m->type = t;
    m->text = NULL;
    m->text_len = 0;
    m->n = (int)(rnd() % 40);
    if (t == HUB_ROSTER && (m->n < 1 || m->n > 12)) m->n = 1 + m->n % 12;
    if (t == HUB_LIST && m->n > 12) m->n %= 13;
    if (t == HUB_POSES && m->n > 32) m->n %= 33;
    if (t == HUB_HALLS) m->n = (int)(rnd() % 257);
    if (rnd() & 1) {   /* plausible values more often: past the validators into the logic */
        m->hall = (uint16_t)(rnd() % 5 ? rnd() % 4 : 0xFFFF);
        m->eflags = 0; m->lflags = 0; m->pub.flags = 0;
        m->model.kind = (uint8_t)(rnd() % 2); m->model.num = m->model.kind; m->model.key[0] = 0;
        m->pose.x = (int16_t)(hub_hall_spawns[rnd() % HUB_HALL_NSPAWN].x * 16 + (int)(rnd() % 64) - 32);
        m->pose.y = 0;
        m->pose.z = (int16_t)(hub_hall_spawns[rnd() % HUB_HALL_NSPAWN].z * 16 + (int)(rnd() % 64) - 32);
        m->pose.motion = (uint16_t)(rnd() % 600);
        m->pub.max = 2; m->pub.used = 1; m->pub.state = 0; strcpy(m->pub.build, "x"); memset(&m->pub.setup, 0, sizeof(m->pub.setup));
        m->kind = (uint8_t)(1 + rnd() % 2);
        m->answer = (uint8_t)(1 + rnd() % 2);
        if (rnd() & 1) hub_id_of(cl[rnd() % 8].ipk, m->id);
        if (rnd() & 1) m->pid = last_pid;
        if (rnd() & 1) m->game_id = last_game;
        m->page = (uint16_t)(rnd() % 3);
    }
}

static const int ctypes[] = { HUB_KEEPALIVE, HUB_POSE, HUB_ENTER, HUB_LEAVE, HUB_MODEL, HUB_POSE, HUB_HALLS_REQ, HUB_PUBLISH, HUB_UNPUBLISH,
                              HUB_LIST_REQ, HUB_PROPOSE, HUB_REPLY, HUB_CANCEL, HUB_HANDOFF, HUB_ROSTER, HUB_POSES, HUB_FAIL };
static const int stypes[] = { HUB_WELCOME, HUB_KEEPALIVE, HUB_BYE, HUB_FAIL, HUB_NOTICE, HUB_INSTANCE, HUB_ROSTER, HUB_POSES, HUB_HALLS,
                              HUB_PUBLISHED, HUB_LIST, HUB_PROPOSAL_IN, HUB_RESULT, HUB_CLOSED, HUB_HANDOFF_IN };

/* one datagram from outside (libFuzzer's entry, and the mutation loop's) */
int LLVMFuzzerTestOneInput(const uint8_t* d, size_t n)
{
    static int up;
    RdvAddr a;
    if (!up) {
        HubConfig c;
        uint8_t key[1][32] = { { 7 } };
        hub_defaults(&c);
        c.max_players = 32; c.max_games = 32; c.sessions_per_ip = 32; c.hello_per_sec = 1000000; c.msgs_per_sec = 1000; c.hello_total_per_sec = 1000000;
        c.halls = 3; c.players_per_hall = 4;
        hub_init(&c, (const uint8_t(*)[32])key, 1, cap, now);
        up = 1;
    }
    addr(&a, (int)(n % 8));
    if (n % 5 == 0) a.ip[0] = 127;   /* STATUS / OPER */
    input(&a, d, n > HUB_DGRAM_MAX + 1 ? HUB_DGRAM_MAX + 1 : (int)n);
    return 0;
}

int main(int argc, char** argv)
{
    long iters = argc > 1 ? atol(argv[1]) : 300000, i;   /* argv[2]: another seed (long runs) */
    FILE* nul = fopen("/dev/null", "w");
    uint8_t b[HUB_DGRAM_MAX + 8], key[32];
    hub_log = nul;
    if (argc > 2) rng = strtoull(argv[2], NULL, 0) | 1;
    LLVMFuzzerTestOneInput((const uint8_t*)"", 0);
    memset(key, 3, 32);
    for (i = 0; i < iters; i++) {
        int mode = (int)(rnd() % 10), n, j;
        HubMsg m, r;
        if (i % 300 == 0)   /* (sessions end: BYE, kicks, time-outs) */
            for (j = 0; j < 8; j++) handshake(&cl[j], j);
        if (i % 50 == 0) { now += 1 + rnd() % 400; hub_tick(now); }
        if (mode < 2) {   /* a clear datagram, mutated */
            static const int ct[] = { HUB_HELLO, HUB_AUTH, HUB_STATUS, HUB_OPER, HUB_CHALLENGE, HUB_ERROR };
            static char t[220];
            HubSeal s = { key, 0, 0, 0 };
            random_msg(&m, ct[rnd() % 6]);
            if (m.type == HUB_OPER || m.type == HUB_STATUS) {
                static const char* cmds[] = { "bans", "find F1", "kick ", "ban ", "hide ", "unban ", "json", "", "ban 0011223344556677 1 ip" };

                char hex[33];
                hub_id_hex(cl[rnd() % 8].ipk, hex);
                snprintf(t, sizeof(t), "%s%s %u", cmds[rnd() % 9], rnd() & 1 ? hex : "zz", rnd() % 3);
                m.text = (const uint8_t*)t;
                m.text_len = (int)strlen(t);
            }
            n = hub_build(b, sizeof(b), &m, &s);
            if (!n) n = (int)(rnd() % 400);
            for (j = (int)(rnd() % 4); j > 0; j--) b[rnd() % (n ? n : 1)] ^= (uint8_t)rnd();
            LLVMFuzzerTestOneInput(b, (size_t)n);
        } else if (mode < 8) {   /* a sealed message from a session, plaintext mutated, sealed properly */
            C* c = &cl[rnd() % 8];
            HubSeal s = { c->k.cs, c->sid, ++c->ctr, 0 };
            RdvAddr from = c->a;
            int path = (int)(rnd() % 16);   /* 0: a forged source (the session's holder can forge); 1: another port of its own */
            random_msg(&m, ctypes[rnd() % (sizeof(ctypes) / sizeof(ctypes[0]))]);
            if (rnd() % 256 == 0) m.type = HUB_BYE;
            if (path == 0) { from.ip[3] = (uint8_t)(200 + (c - cl)); from.port = 7; }
            if (path == 1) {   /* NAT rebinding: the probe's token comes back from there now and then (the session moves) */
                from.port = (uint16_t)(40001 + rnd() % 2);
                if (rnd() % 4 == 0) { random_msg(&m, HUB_KEEPALIVE); m.echo = tok[c - cl]; }
            }
            m.rseq = hub_reliable(m.type) ? ++c->rseq : 0;
            if (rnd() % 8 == 0) m.rseq = rnd() % 64;
            n = hub_build(b, sizeof(b), &m, NULL);
            if (!n) continue;
            for (j = (int)(rnd() % 3); j > 0; j--) b[HUB_SEAL_HDR + rnd() % (n - HUB_SEAL_HDR - HUB_TAG)] ^= (uint8_t)rnd();
            hub_seal_frame(b, n, &s, rnd() % 64, rnd());
            if (rnd() % 16 == 0) b[rnd() % n] ^= 1;   /* sometimes a broken seal */
            last_in = n;
            if (path == 0) forged_in += n;
            hub_input(&from, b, n, now);
        } else {   /* server to client: what a game parses */
            HubSeal s = { key, rnd(), rnd(), 1 };
            random_msg(&m, stypes[rnd() % (sizeof(stypes) / sizeof(stypes[0]))]);
            n = hub_build(b, sizeof(b), &m, NULL);
            if (!n) continue;
            for (j = (int)(rnd() % 3); j > 0; j--) b[HUB_SEAL_HDR + rnd() % (n - HUB_SEAL_HDR - HUB_TAG)] ^= (uint8_t)rnd();
            hub_seal_frame(b, n, &s, 0, 0);
            if (rnd() % 4 == 0) n = (int)(rnd() % (HUB_DGRAM_MAX + 4));
            if (hub_parse(b, n, &r, &s) > 0) {   /* what a client checks next must hold for anything that parsed */
                if (r.type == HUB_ROSTER && (r.n < 1 || r.n > 12)) amp_bad++;
                if (r.type == HUB_POSES && r.n > 32) amp_bad++;
                if (r.type == HUB_HALLS && r.n > 256) amp_bad++;
                if (r.type == HUB_LIST && r.n > 12) amp_bad++;
                hub_model_ok(&r.model);
                hub_name_ok(r.name);
                if (r.type == HUB_PROPOSAL_IN || r.type == HUB_RESULT) hub_card_check(&r.card);
            }
            hub_parse(b, n, &r, NULL);
        }
    }
    {
        char t[16384];
        hub_status_json(t, sizeof(t), now);
        hub_summary(t, sizeof(t));
        printf("%s\n", t);
    }
    if (forged_out > forged_in) amp_bad++;
    printf("fuzz_hub: %ld inputs, %u sessions, %llu dropped invalid, %llu auth; to forged sources %lld of %lld bytes; amplification/bounds violations %d\n",
           iters, hub_stats()->sessions, hub_stats()->drop_invalid, hub_stats()->drop_auth, forged_out, forged_in, amp_bad);
    hub_free();
    fclose(nul);
    return amp_bad != 0;
}
