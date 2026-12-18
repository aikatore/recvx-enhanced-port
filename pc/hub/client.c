/* recvx-hub-client: the hub's operator and test client (docs/HUB.md 2.6, 7.2).
     recvx-hub-client 127.0.0.1[:PORT] status            the metrics (Prometheus text; only from the hub machine)
     recvx-hub-client 127.0.0.1[:PORT] status-json       the same and the halls as one JSON object on one line
     recvx-hub-client 127.0.0.1[:PORT] oper "COMMAND"    ban ID HOURS [ip], unban ID, hide ID HOURS, unhide ID, kick ID, find NAME, bans
                                                         (a hub with oper_secret: RECVX_HUB_OPER_SECRET=it in the environment)
     recvx-hub-client HOST[:PORT] hello                  health check: a HELLO round trip (exit 0: a CHALLENGE came back)
     recvx-hub-client HOST[:PORT] load N [SECS]          N fake players in one process: handshake, ENTER, POSE at pose_hz
                                                         walking a ring; prints sessions lost and the end-to-end pose age
                                                         (one player's POSE until another sees it in POSES), p50/p99/max
     recvx-hub-client HOST[:PORT] list SECS [COOP_VERSION]  a viewer of the public game list (no ENTER): asks for page 1
                                                         every second and prints a line "list: T total: ..." whenever it
                                                         changes (as a game of that co-op version sees it; default 63)
   Linux. */
#define _GNU_SOURCE
#include "../src/net/hub_proto.h"
#include "../src/net/hub_hall.h"
#include "../src/net/coop_proto.h"   /* (COOP_VERSION: the list viewer's default) */
#include "../src/net/rdv_proto.h"
#include "monocypher.h"
#include <arpa/inet.h>
#include <errno.h>
#include <math.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static struct sockaddr_in hub;
static int parse_host(const char* s)
{
    char host[256];
    int port = HUB_DEFAULT_PORT;
    const char* c = strrchr(s, ':');
    struct addrinfo hints, *r;
    snprintf(host, sizeof(host), "%.*s", c ? (int)(c - s) : (int)strlen(s), s);
    if (c) port = atoi(c + 1);
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (port < 1 || port > 65535 || getaddrinfo(host, NULL, &hints, &r)) return 0;
    hub = *(struct sockaddr_in*)r->ai_addr;
    hub.sin_port = htons((uint16_t)port);
    freeaddrinfo(r);
    return 1;
}
static int udp(void)
{
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) { perror("socket"); exit(1); }
    return fd;
}
static void tx(int fd, const uint8_t* b, int n) { sendto(fd, b, n, 0, (struct sockaddr*)&hub, sizeof(hub)); }
static int rx(int fd, uint8_t* b, int cap, int wait_ms)
{
    struct pollfd p = { fd, POLLIN, 0 };
    if (wait_ms && poll(&p, 1, wait_ms) <= 0) return -1;
    return (int)recv(fd, b, cap, MSG_DONTWAIT);
}

/* ---------------------------------------------------------------- status, oper, hello */
static int text_cmd(int type, const char* text, int json)
{
    static char js[65536];
    uint8_t b[HUB_DGRAM_MAX + 1];
    HubMsg m;
    int fd = udp(), n, got = 0, parts = 0, have[64] = { 0 }, tries;
    for (tries = 0; tries < 3 && !got; tries++) {
        uint64_t start = now_ms();
        memset(&m, 0, sizeof(m));
        m.type = type;
        m.text = (const uint8_t*)text;
        m.text_len = (int)strlen(text);
        if (!(n = hub_build(b, sizeof(b), &m, NULL))) { fprintf(stderr, "command too long\n"); return 2; }
        tx(fd, b, n);
        while (now_ms() - start < 500 && (n = rx(fd, b, sizeof(b), 100)) != -2) {
            if (n < 0 || hub_parse(b, n, &m, NULL) != type) continue;
            if (!json) { fwrite(m.text, 1, m.text_len, stdout); if (type == HUB_OPER) putchar('\n'); got = 1; start = now_ms() - 400; continue; }
            if (m.text_len < 5 || m.text[0] != 'J') continue;
            {
                int idx = m.text[1] | m.text[2] << 8, cnt = m.text[3] | m.text[4] << 8, per = HUB_TEXT_MAX - 5;
                if (idx >= cnt || cnt > 64 || (idx + 1) * per > (int)sizeof(js)) continue;
                memcpy(js + idx * per, m.text + 5, m.text_len - 5);
                if (!have[idx]) { have[idx] = 1; parts++; }
                if (idx == cnt - 1) js[idx * per + m.text_len - 5] = 0;
                if (parts == cnt) { puts(js); got = 1; break; }
            }
        }
    }
    if (!got) fprintf(stderr, "no answer (STATUS and OPER are answered only from the hub machine: 127.0.0.1)\n");
    return !got;
}

static int hello(void)
{
    uint8_t b[HUB_DGRAM_MAX + 1];
    HubMsg m;
    int fd = udp(), n, tries;
    for (tries = 0; tries < 5; tries++) {
        uint64_t t0 = now_ms();
        memset(&m, 0, sizeof(m));
        m.type = HUB_HELLO;
        m.nonce = (uint32_t)t0 | 1;
        tx(fd, b, hub_build(b, sizeof(b), &m, NULL));
        while ((n = rx(fd, b, sizeof(b), 1000)) >= 0) {
            int t = hub_parse(b, n, &m, NULL);
            if (t == HUB_CHALLENGE) {
                char hex[65];
                int i;
                for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", m.spk[i]);
                printf("ok: CHALLENGE in %llu ms, static key index %d: %s\n", (unsigned long long)(now_ms() - t0), m.key_index, hex);
                return 0;
            }
            if (t == HUB_ERROR) { printf("ERROR %d (hub protocol %d)\n", m.code, m.version); return 1; }
        }
    }
    fprintf(stderr, "no answer\n");
    return 1;
}

/* ---------------------------------------------------------------- load: N fake players */
enum { F_HELLO, F_AUTH, F_ENTER, F_WALK, F_LOST };
typedef struct Fake {
    int fd, state, hall, slot;
    uint8_t isk[64], ipk[32], esk[32], epk[32], hsk[32], hpk[32];
    HubKeys k;
    uint32_t sid, nonce, rseq, rx_ack, enter_rseq;
    uint64_t ctr, rx_top, rx_win, rx_bits, sent_ms, last_rx, enter_ms;
    uint16_t seq;
    uint64_t pose_ms[256];      /* send time of pose seq & 255 */
    double ang, r;
    int spawn;
} Fake;
static Fake* fk;
static int nfk;
static int by_slot[257][32];   /* hall, slot -> fake index + 1 */
static uint32_t* lat;           /* end-to-end ages (ms) */
static size_t nlat, caplat;
static unsigned long long poses_rx, lost, errors;
static int lister, lister_ver = COOP_VERSION;   /* list: the one fake is a viewer of the game list (no ENTER), of that co-op version */
static char last_list[2048];

static void fake_send(Fake* f, HubMsg* m, uint64_t now)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal s = { f->k.cs, f->sid, ++f->ctr, 0 };
    int n;
    m->ack = f->rx_ack;
    m->ack_bits = (uint32_t)(f->rx_bits >> 1);
    if ((n = hub_build(b, sizeof(b), m, &s))) tx(f->fd, b, n);
    f->sent_ms = now;
}

static void fake_hello(Fake* f, uint64_t now)
{
    HubMsg m;
    uint8_t b[HUB_HELLO_LEN];
    memset(&m, 0, sizeof(m));
    m.type = HUB_HELLO;
    m.nonce = f->nonce;
    tx(f->fd, b, hub_build(b, sizeof(b), &m, NULL));
    f->sent_ms = now;
    f->state = F_HELLO;
}

static void fake_enter(Fake* f, uint64_t now)
{
    HubMsg m;
    memset(&m, 0, sizeof(m));
    m.type = HUB_ENTER;
    m.rseq = f->enter_rseq ? f->enter_rseq : (f->enter_rseq = ++f->rseq);   /* a resend keeps its rseq */
    fake_send(f, &m, now);
    f->enter_ms = now;
}

static void fake_input(Fake* f, const uint8_t* b, int n, uint64_t now)
{
    static HubMsg m;
    int t = hub_parse(b, n, &m, NULL);
    if (t == HUB_CHALLENGE && f->state == F_HELLO && m.nonce == f->nonce) {
        HubMsg a;
        uint8_t o[HUB_AUTH_LEN];
        HubSeal s = { 0 };
        if (!hub_client_keys(&f->k, f->esk, f->epk, m.spk, m.epk, m.cookie)) return;
        memset(&a, 0, sizeof(a));
        a.type = HUB_AUTH; a.nonce = f->nonce;
        memcpy(a.cookie, m.cookie, 16); memcpy(a.epk, f->epk, 32);
        memcpy(a.auth.ipk, f->ipk, 32); memcpy(a.auth.hpk, f->hpk, 32);
        snprintf(a.auth.name, sizeof(a.auth.name), "Load %d", (int)(f - fk));
        snprintf(a.auth.build, sizeof(a.auth.build), "load");
        a.auth.coop_ver = (uint16_t)lister_ver; a.auth.rdv_ver = RDV_VERSION;
        hub_auth_sign(&a, f->isk, m.epk, m.spk);
        s.key = f->k.cs;
        tx(f->fd, o, hub_build(o, sizeof(o), &a, &s));
        f->state = F_AUTH;
        f->sent_ms = now;
        return;
    }
    if (t == HUB_ERROR) { errors++; if (f->state >= F_ENTER) { f->state = F_LOST; lost++; } else fake_hello(f, now); return; }
    if (t < 0 || !m.sealed_only) return;
    {
        HubSeal s = { f->k.sc, 0, 0, 1 };
        if (hub_parse(b, n, &m, &s) != t || rdv_replayed(f->rx_top, f->rx_win, m.ctr + 1)) return;   /* (WELCOME is counter 0) */
        rdv_replay_mark(&f->rx_top, &f->rx_win, m.ctr + 1);
    }
    f->last_rx = now;
    if (m.rseq) {   /* acknowledge every reliable message (processed once) */
        uint32_t d = m.rseq - f->rx_ack - 1;
        if (m.rseq > f->rx_ack && d < 33) {
            f->rx_bits |= 1ull << d;
            while (f->rx_bits & 1) { f->rx_bits >>= 1; f->rx_ack++; }
        }
    }
    switch (t) {
    case HUB_WELCOME:
        if (f->state != F_AUTH) break;
        f->sid = m.sid;
        f->state = F_ENTER;
        if (lister) { f->state = F_WALK; break; }   /* (a viewer: no hall) */
        fake_enter(f, now);
        break;
    case HUB_LIST: {   /* (list) the page, printed when it changed: "name state used/max" per game */
        char t[2048];
        int k = snprintf(t, sizeof(t), "list: %u total:", m.total);
        for (int i = 0; i < m.n && k < (int)sizeof(t) - 64; i++)
            k += snprintf(t + k, sizeof(t) - (size_t)k, " [%.15s %s %d/%d]", m.e.games[i].name, m.e.games[i].state ? "game" : "lobby", m.e.games[i].used, m.e.games[i].max);
        if (strcmp(t, last_list)) { printf("%s\n", t); fflush(stdout); snprintf(last_list, sizeof(last_list), "%s", t); }
        break;
    }
    case HUB_INSTANCE:
        if (m.hall < 1 || m.hall > 256 || m.slot >= 32) break;
        f->hall = m.hall;
        f->slot = m.slot;
        by_slot[m.hall][m.slot] = (int)(f - fk) + 1;
        f->state = F_WALK;
        f->enter_rseq = 0;
        f->ang = 0;
        break;
    case HUB_FAIL:
        errors++;
        break;
    case HUB_BYE: f->state = F_LOST; lost++; break;
    case HUB_POSES: {
        int i;
        for (i = 0; i < m.n; i++) {
            int o = m.e.poses[i].slot < 32 && f->hall ? by_slot[f->hall][m.e.poses[i].slot] : 0;
            uint64_t sent;
            poses_rx++;
            if (!o) continue;
            sent = fk[o - 1].pose_ms[m.e.poses[i].pose.seq & 255];
            if (!sent || now < sent || now - sent > 60000) continue;
            if (nlat == caplat) { caplat = caplat ? 2 * caplat : 1 << 20; lat = realloc(lat, caplat * sizeof(*lat)); }
            lat[nlat++] = (uint32_t)(now - sent);
        }
        break;
    }
    }
}

static void fake_tick(Fake* f, uint64_t now, int pose_hz)
{
    if (f->state == F_LOST) return;
    if ((f->state == F_HELLO || f->state == F_AUTH) && now - f->sent_ms >= 500) { fake_hello(f, now); return; }
    if (f->state == F_ENTER && now - f->enter_ms >= 300) fake_enter(f, now);
    if (lister && f->state == F_WALK) {   /* (list) LIST_REQ every second; a KEEPALIVE between keeps the session */
        if (now - f->sent_ms >= 1000) {
            HubMsg m;
            memset(&m, 0, sizeof(m));
            m.type = HUB_LIST_REQ;
            m.req = (uint32_t)now | 1;
            fake_send(f, &m, now);
        }
        return;
    }
    if (f->state >= F_ENTER && f->last_rx && now - f->last_rx >= 9000) { f->state = F_LOST; lost++; return; }
    if (f->state == F_WALK && now - f->sent_ms >= (uint64_t)(1000 / pose_hz)) {
        /* walking a ring of radius 12 through its spawn point (where the first pose must be) at 20 units/s: inside the
           hall's bounds (hub_hall.h), under the speed check */
        HubMsg m;
        double dt = (now - f->sent_ms) / 1000.0;
        if (dt > 0.5) dt = 0.5;
        f->ang += 20.0 / 12.0 * dt;
        memset(&m, 0, sizeof(m));
        m.type = HUB_POSE;
        m.time = (uint32_t)now;
        m.pose.x = (int16_t)lrint((hub_hall_spawns[f->spawn].x + 12 - 12 * cos(f->ang)) * 16);
        m.pose.z = (int16_t)lrint((hub_hall_spawns[f->spawn].z + 12 * sin(f->ang)) * 16);
        m.pose.ay = (uint16_t)(f->ang * 65536 / (2 * M_PI));
        m.pose.flags = HUB_PF_MOVING;
        m.pose.seq = ++f->seq;
        f->pose_ms[f->seq & 255] = now;
        fake_send(f, &m, now);
    }
}

static int cmp_u32(const void* a, const void* b) { uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b; return x < y ? -1 : x > y; }

static int load(int n, int secs)
{
    uint64_t start = now_ms(), last_print = start;
    struct pollfd* p = calloc(n, sizeof(*p));
    int i, walking = 0;
    fk = calloc(n, sizeof(Fake));
    nfk = n;
    if (!fk || !p) return 1;
    for (i = 0; i < n; i++) {
        Fake* f = &fk[i];
        uint8_t seed[32];
        f->fd = udp();
        if (!rdv_random(seed, 32) || !rdv_random(f->esk, 32) || !rdv_random(f->hsk, 32) || !rdv_random(&f->nonce, 4)) return 1;
        hub_identity(seed, f->isk, f->ipk);
        crypto_x25519_public_key(f->epk, f->esk);
        crypto_x25519_public_key(f->hpk, f->hsk);
        f->spawn = i % HUB_HALL_NSPAWN;
        f->nonce |= 1;
        p[i].fd = f->fd;
        p[i].events = POLLIN;
        fake_hello(f, now_ms());
    }
    while (now_ms() - start < (uint64_t)secs * 1000) {
        uint64_t now;
        poll(p, n, 2);
        now = now_ms();
        for (i = 0; i < n; i++) {
            uint8_t b[HUB_DGRAM_MAX + 1];
            int k;
            if (p[i].revents & POLLIN)
                while ((k = rx(fk[i].fd, b, sizeof(b), 0)) >= 0) fake_input(&fk[i], b, k, now);
            fake_tick(&fk[i], now, 15);
        }
        if (now - last_print >= 10000) {
            for (i = 0, walking = 0; i < n; i++) walking += fk[i].state == F_WALK;
            fprintf(stderr, "load: %d of %d walking, %llu lost, %llu POSES entries\n", walking, n, lost, poses_rx);
            last_print = now;
        }
    }
    for (i = 0, walking = 0; i < n; i++) walking += fk[i].state == F_WALK;
    qsort(lat, nlat, sizeof(*lat), cmp_u32);
    if (!lister) printf("players %d walking %d lost %llu errors %llu poses_seen %llu age_p50_ms %u age_p99_ms %u age_max_ms %u\n", n, walking, lost, errors,
           poses_rx, nlat ? lat[nlat / 2] : 0, nlat ? lat[nlat * 99 / 100] : 0, nlat ? lat[nlat - 1] : 0);
    for (i = 0; i < n; i++) {   /* a clean goodbye */
        HubMsg m;
        if (fk[i].state != F_WALK) continue;
        memset(&m, 0, sizeof(m));
        m.type = HUB_BYE;
        fake_send(&fk[i], &m, now_ms());
    }
    return walking == n && !lost ? 0 : 1;
}

int main(int argc, char** argv)
{
    if (argc < 3 || !parse_host(argv[1])) {
        fprintf(stderr, "usage: recvx-hub-client HOST[:PORT] status|status-json|oper \"CMD\"|hello|load N [SECS]|list SECS [COOP_VERSION]\n");
        return 2;
    }
    if (!strcmp(argv[2], "status")) return text_cmd(HUB_STATUS, "", 0);
    if (!strcmp(argv[2], "status-json")) return text_cmd(HUB_STATUS, "json", 1);
    if (!strcmp(argv[2], "oper") && argc > 3) {   /* the hub's oper_secret, when it has one, goes first */
        static char t[HUB_OPER_MAX + 2];
        const char* sec = getenv("RECVX_HUB_OPER_SECRET");
        if (sec && *sec) { snprintf(t, sizeof(t), "%s %s", sec, argv[3]); return text_cmd(HUB_OPER, t, 0); }
        return text_cmd(HUB_OPER, argv[3], 0);
    }
    if (!strcmp(argv[2], "hello")) return hello();
    if (!strcmp(argv[2], "load") && argc > 3) return load(atoi(argv[3]), argc > 4 ? atoi(argv[4]) : 60);
    if (!strcmp(argv[2], "list") && argc > 3) { lister = 1; if (argc > 4) lister_ver = atoi(argv[4]); load(1, atoi(argv[3])); return 0; }
    fprintf(stderr, "unknown command %s\n", argv[2]);
    return 2;
}
