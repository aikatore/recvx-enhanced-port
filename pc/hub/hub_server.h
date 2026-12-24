/* recvx-hub core (docs/HUB.md section 2): sessions, halls, presence and interest management,
   the public game list, proposals and the handoff relay, moderation, budgets, metrics, the config
   file. No sockets, no clock and no files of its own: main.c feeds datagrams, the time and the
   key, and writes the ban file the core hands it; pc/tests/test_hub_server.c does the same. */
#ifndef RECVX_HUB_SERVER_H
#define RECVX_HUB_SERVER_H
#include "../src/net/hub_proto.h"
#include "../src/net/rdv_proto.h"
#include <stdio.h>

#define HUB_LISTEN_MAX 8
#define HUB_CONFIG_PATH "/etc/recvx-hub.conf"
#define HUB_PATH_MAX 256
#define HUB_SECRET_MAX 64

typedef struct HubConfig {
    /* the config file keys (hub_config_*; recvx-hub.conf.example explains each; HUB.md 2.3) */
    int port, nlisten;
    uint8_t listen[HUB_LISTEN_MAX][4];
    char key_file[HUB_PATH_MAX], ban_file[HUB_PATH_MAX];   /* empty: next to the config file (main.c) */
    int key_index;          /* the line of key_file in use: 0 or 1 (rotation, HUB.md 3.3) */
    int region, max_players;
    int halls, players_per_hall, hall_fill, switches_per_min, switch_cooldown;
    int halls_min, halls_open_at;   /* (M6) halls always open (clamped to halls); open one more at this % of the open places */
    int ghosts_k, pose_hz, poses_hz;
    int sessions_per_ip, hello_per_sec, hello_total_per_sec, msgs_per_sec, in_kbps, out_kbps, total_out_kbps;
    int list_per_min, proposals_per_min, pending_per_target, proposal_timeout, handoff_timeout, decline_cooldown;
    int games_per_ip, max_games, session_timeout;
    int idle_timeout;       /* with every place taken, a session without a sign of its player for this long gives way (0 = never) */
    int verbose, stats_s;
    char oper_secret[HUB_SECRET_MAX];   /* empty: none (OPER from 127.0.0.1 alone, HUB.md 2.6) */
} HubConfig;
void hub_defaults(HubConfig* c);

/* config file / command line (config.c), as recvx-server's: the number of errors (printed, as
   the warnings for unknown keys, to `log`; NULL: stderr) */
int hub_config_text(HubConfig* c, const char* text, const char* source, int* warnings, FILE* log);
int hub_config_file(HubConfig* c, const char* path, int* warnings, FILE* log);   /* -1: cannot read it */
int hub_config_set(HubConfig* c, const char* key, const char* val, char* msg, int cap);   /* 1 ok, 0 bad value, -1 unknown */
int hub_config_is_bool(const char* key);
void hub_config_help(FILE* f);

/* filled by main.c once a second */
typedef struct HubProc {
    double uptime_s, cpu_user_s, cpu_sys_s; long rss_kb; unsigned long long send_failed;
    const char* version;    /* the release version (status-json, WELCOME's build) */
    double started_at;      /* unix seconds at start_ms */
    uint64_t start_ms;      /* the monotonic clock at the start */
} HubProc;
extern HubProc hub_proc;

typedef void (*HubSend)(const RdvAddr* to, const uint8_t* buf, int n);
/* keys: the static X25519 secret(s) of key_file (index 0, optionally 1); c->key_index the one in use.
   0: out of memory, no randomness, or key_index not below nkeys */
int hub_init(const HubConfig* c, const uint8_t keys[][32], int nkeys, HubSend send, uint64_t now);
/* SIGHUP (main.c reads key_file again): the keys and the index in use from now on; sessions keep the keys
   they made. 0 (nothing changed): key_index not below nkeys */
int hub_set_keys(const uint8_t keys[][32], int nkeys, int key_index);
void hub_reconfig(const HubConfig* c, uint64_t now);   /* SIGHUP: all but port, listen, key_file, max_players */
void hub_free(void);
void hub_input(const RdvAddr* from, const uint8_t* buf, int n, uint64_t now);
void hub_tick(uint64_t now);                           /* often (every few ms): POSES, resends, time-outs */
/* test aid (pc/tests/test_hub_client.c privacy): every sealed datagram to a client, as plaintext before it is sealed
   (WELCOME too); NULL (the default) in recvx-hub */
extern HubSend hub_tx_plain;
void hub_shutdown(int seconds, uint64_t now);          /* NOTICE N_SHUTDOWN to everyone (SIGTERM), BYE when 0 */

/* the ban file (lines "ban|hide ID-hex expiry-unix [ip-hash]", HUB.md 3.10): load the text at
   start (errors counted, bad lines skipped), and the text to write when hub_bans_dirty() (main.c
   writes it by atomic rename, then calls hub_bans_saved) */
int hub_bans_load(const char* text);
int hub_bans_dirty(void);
int hub_bans_text(char* out, int cap);
void hub_bans_saved(void);
/* an operator command (OPER, HUB.md 2.6): the answer text */
int hub_oper(const char* cmd, char* out, int cap, uint64_t now);

typedef struct HubStats {
    unsigned long long hellos, auths, sessions_total, dgrams_in, dgrams_out, bytes_in, bytes_out, poses_bytes;
    unsigned long long drop_hello_rate, drop_msg_rate, drop_in_bw, drop_out_bw, drop_total_bw, drop_invalid, drop_auth,
        drop_replay, drop_cookie, drop_banned, drop_busy, drop_pose_bounds, drop_pose_speed, drop_reserved;
    unsigned long long model_held;   /* MODEL over its budget: held, the last applied later (counted per message held) */
    unsigned long long halls_full, switch_ok, switch_full, switch_rate;
    unsigned long long props[11];   /* proposals by result (HUB_A_*; 0 unused) */
    unsigned long long handoffs, published_total, log_suppressed, kicked, ended[5];   /* ended by BYE reason */
    unsigned sessions, players_in_halls, halls_open, games, proposals, waiting_full;
    double poses_rate;              /* POSES bytes/s over the last ~10 s */
} HubStats;
const HubStats* hub_stats(void);
int hub_status_text(char* out, int cap);               /* "name value" lines (Prometheus text) */
int hub_status_json(char* out, int cap, uint64_t now); /* one JSON object (HUB.md 2.6); 0 when it does not fit */
int hub_summary(char* out, int cap);                   /* one log line */

/* test hooks: the cookie this hub gives address a now; the static public key of index i */
void hub_test_cookie(const RdvAddr* a, uint64_t now, uint8_t out[16]);
void hub_static_pk(int i, uint8_t out[32]);
/* The log, as recvx-server's: hub_log set (tests) writes at once, else a bounded buffer main.c
   drains between batches without blocking */
extern FILE* hub_log;
void hub_logf(const char* fmt, ...);
const char* hub_log_pending(int* n);
void hub_log_done(int n);
#endif
