/* recvx-hub: the co-op hub server (docs/HUB.md). UDP, IPv4. Settings: defaults < config file <
   RECVX_HUB_PORT < command line; SIGHUP reads the file again (all but port, listen, key_file,
   max_players, max_games; the key file is read again, and key_index applied). On disk only the key file
   (read, or made at the first start, or by --new-key) and the ban file (written by atomic rename).
   SIGTERM: everyone gets a BYE, then it stops. --keys / --new-key: the key file only (a rotation from the
   server manager, HUB.md 3.3), the hub need not run. Linux. */
#define _GNU_SOURCE
#include "hub_server.h"
#include "monocypher.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef RECVX_RELEASE
#define RECVX_RELEASE RECVX_VERSION
#endif

static int socks[HUB_LISTEN_MAX], nsocks;
static volatile sig_atomic_t quit, reload;
static char key_path[512], ban_path[512];

static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void send_to(const RdvAddr* to, const uint8_t* buf, int n)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    memcpy(&a.sin_addr, to->ip, 4);
    a.sin_port = htons(to->port);
    if (sendto(socks[to->via < nsocks ? to->via : 0], buf, n, MSG_DONTWAIT, (struct sockaddr*)&a, sizeof(a)) != n) hub_proc.send_failed++;
}

/* the core's log to stdout without blocking (as recvx-server) */
static void flush_log(void)
{
    int n;
    const char* p = hub_log_pending(&n);
    while (n > 0) {
        ssize_t w = send(1, p, n, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (w < 0 && errno == ENOTSOCK) {
            struct pollfd q = { 1, POLLOUT, 0 };
            if (poll(&q, 1, 0) != 1 || !(q.revents & POLLOUT)) return;
            w = write(1, p, n < 4096 ? n : 4096);
        }
        if (w <= 0) return;
        hub_log_done((int)w);
        p = hub_log_pending(&n);
    }
}

static void usage(FILE* f)
{
    fprintf(f, "recvx-hub " RECVX_VERSION ": the co-op hub server (docs/HUB.md)\n"
               "usage: recvx-hub [--config PATH] [-v] [--KEY VALUE ...]\n"
               "  --config PATH              the config file (default %s if it exists)\n"
               "  -v, --verbose              log sessions, halls and proposals too\n"
               "  -h, --help                 this text\n"
               "  --version                  print the version\n"
               "  --keys                     print the public keys of key_file (index, key, in use / next) and exit\n"
               "  --new-key                  make the next key: the line of key_file not in use (key_index) gets a\n"
               "                             fresh key (added, or replacing the old next key); then as --keys\n"
               "Every config key is also a flag (flags override the file):\n", HUB_CONFIG_PATH);
    hub_config_help(f);
}

static void on_signal(int s)
{
    if (s == SIGHUP) reload = 1;
    else quit = 1;
}

static int load(HubConfig* c, int argc, char** argv, const char** path)
{
    const char* env = getenv("RECVX_HUB_PORT");
    char msg[160];
    int i, errs = 0, warn = 0;
    hub_defaults(c);
    *path = NULL;
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--config") && i + 1 < argc) *path = argv[++i];
        else if (!strncmp(argv[i], "--config=", 9)) *path = argv[i] + 9;
    if (*path) errs += hub_config_file(c, *path, &warn, stderr) != 0;
    else if (access(HUB_CONFIG_PATH, F_OK) == 0) {
        *path = HUB_CONFIG_PATH;
        errs += hub_config_file(c, *path, &warn, stderr) != 0;
    }
    if (env && hub_config_set(c, "port", env, msg, sizeof(msg)) != 1) { fprintf(stderr, "RECVX_HUB_PORT: %s\n", msg); errs++; }
    for (i = 1; i < argc; i++) {
        char key[64];
        const char* a = argv[i];
        const char* val = NULL;
        int r;
        if (!strcmp(a, "--config")) { i++; continue; }
        if (!strncmp(a, "--config=", 9)) continue;
        if (!strcmp(a, "-v")) { c->verbose = 1; continue; }
        if (strncmp(a, "--", 2) || !a[2]) { fprintf(stderr, "unknown argument '%s' (--help)\n", a); errs++; continue; }
        snprintf(key, sizeof(key), "%.*s", (int)strcspn(a + 2, "="), a + 2);
        if (a[2 + strlen(key)] == '=') val = a + 3 + strlen(key);
        else if (!hub_config_is_bool(key)) {
            if (i + 1 >= argc) { fprintf(stderr, "%s: a value is missing\n", a); errs++; continue; }
            val = argv[++i];
        }
        r = hub_config_set(c, key, val, msg, sizeof(msg));
        if (r < 0) { fprintf(stderr, "unknown option %s (--help)\n", a); errs++; }
        else if (!r) { fprintf(stderr, "%s\n", msg); errs++; }
    }
    return errs;
}

/* key_file and ban_file: relative names (and the defaults "key", "bans") next to the config file */
static void resolve(char* out, const char* name, const char* dflt, const char* cfgpath)
{
    const char* n = name[0] ? name : dflt;
    const char* slash = cfgpath ? strrchr(cfgpath, '/') : NULL;
    if (n[0] == '/' || !cfgpath) snprintf(out, 512, "%s", n);
    else if (!slash) snprintf(out, 512, "%s", n);
    else snprintf(out, 512, "%.*s/%s", (int)(slash - cfgpath), cfgpath, n);
}

static int hexval(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static void hex32(const uint8_t b[32], char out[65]) { int i; for (i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", b[i]); }

/* the static key(s): 1 or 2 lines of 64 hex, mode 0600 (else refused); missing: made now when `make` */
static int read_keys(uint8_t keys[2][32], int make)
{
    struct stat sb;
    FILE* f;
    char line[256];
    int n = 0;
    if (make && stat(key_path, &sb) != 0 && errno == ENOENT) {
        uint8_t pk[32];
        char hex[65];
        int fd, i;
        if (!rdv_random(keys[0], 32)) { fprintf(stderr, "no randomness for the key\n"); return 0; }
        fd = open(key_path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", keys[0][i]);
        hex[64] = '\n';
        if (fd < 0 || write(fd, hex, 65) != 65 || fsync(fd) != 0) { fprintf(stderr, "%s: cannot write the new key: %s\n", key_path, strerror(errno)); if (fd >= 0) close(fd); return 0; }
        close(fd);
        crypto_wipe(hex, sizeof(hex));
        crypto_x25519_public_key(pk, keys[0]);
        for (i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", pk[i]);
        hex[64] = 0;
        hub_logf("recvx-hub: made a new key in %s; its public key (index 0, for pinning in the game): %s", key_path, hex);
        return 1;
    }
    if (stat(key_path, &sb) != 0 || (sb.st_mode & 077)) {
        fprintf(stderr, "%s: %s\n", key_path, errno && stat(key_path, &sb) ? strerror(errno) : "must not be readable by group or others (chmod 600)");
        return 0;
    }
    if (!(f = fopen(key_path, "r"))) { fprintf(stderr, "%s: %s\n", key_path, strerror(errno)); return 0; }
    while (n < 3 && fgets(line, sizeof(line), f)) {
        int i, ok = 1;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        if (strlen(line) != 64 || n == 2) ok = 0;
        for (i = 0; ok && i < 32; i++) {
            int a = hexval(line[2 * i]), b = hexval(line[2 * i + 1]);
            if (a < 0 || b < 0) ok = 0; else keys[n][i] = (uint8_t)(a << 4 | b);
        }
        crypto_wipe(line, sizeof(line));
        if (!ok) { fclose(f); fprintf(stderr, "%s: 1 or 2 lines of 64 hex digits expected\n", key_path); return 0; }
        n++;
    }
    fclose(f);
    if (!n) fprintf(stderr, "%s: no key in it\n", key_path);
    return n;
}

/* --keys: the public keys, one line each: "index N: HEX (in use|next)" (the server manager reads them) */
static void print_keys(const uint8_t keys[2][32], int n, int in_use)
{
    int i;
    for (i = 0; i < n; i++) {
        uint8_t pk[32];
        char hex[65];
        crypto_x25519_public_key(pk, keys[i]);
        hex32(pk, hex);
        printf("index %d: %s (%s)\n", i, hex, i == in_use ? "in use" : "next");
    }
}

/* --new-key: the line not in use gets a fresh key; written to a temporary file (0600, fsync) and renamed */
static int new_key(uint8_t keys[2][32], int in_use)
{
    char tmp[600], text[2 * 65];
    int fd, i, ok;
    if (!rdv_random(keys[1 - in_use], 32)) { fprintf(stderr, "no randomness for the key\n"); return 0; }
    for (i = 0; i < 2; i++) { hex32(keys[i], text + 65 * i); text[65 * i + 64] = '\n'; }
    snprintf(tmp, sizeof(tmp), "%s.new", key_path);
    unlink(tmp);
    fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    ok = fd >= 0 && write(fd, text, sizeof(text)) == (ssize_t)sizeof(text) && fsync(fd) == 0;
    if (fd >= 0) ok &= close(fd) == 0;
    crypto_wipe(text, sizeof(text));
    if (!ok || rename(tmp, key_path) != 0) { fprintf(stderr, "%s: cannot write the new key: %s\n", key_path, strerror(errno)); unlink(tmp); return 0; }
    return 2;
}

static void read_bans(void)
{
    FILE* f = fopen(ban_path, "r");
    static char text[1 << 22];
    size_t n;
    int bad;
    if (!f) return;
    n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    text[n] = 0;
    if ((bad = hub_bans_load(text))) hub_logf("recvx-hub: %s: %d bad lines skipped", ban_path, bad);
}

static void write_bans(void)   /* atomic: a temporary file, fsync, rename */
{
    static char text[1 << 22];
    char tmp[600];
    int n = hub_bans_text(text, sizeof(text)), fd;
    if (n < 0) { hub_logf("recvx-hub: too many bans to write"); return; }
    snprintf(tmp, sizeof(tmp), "%s.tmp", ban_path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0 || write(fd, text, n) != n || fsync(fd) != 0 || close(fd) != 0 || rename(tmp, ban_path) != 0) {
        hub_logf("recvx-hub: cannot write %s: %s", ban_path, strerror(errno));
        return;
    }
    hub_bans_saved();
}

static int open_sockets(const HubConfig* c)
{
    int i, n = c->nlisten ? c->nlisten : 1;
    for (i = 0; i < n; i++) {
        struct sockaddr_in a;
        uint64_t until = now_ms() + 10000;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        if (c->nlisten) memcpy(&a.sin_addr, c->listen[i], 4);
        a.sin_port = htons((uint16_t)c->port);
        socks[i] = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, IPPROTO_UDP);
        /* 48400 lies in Linux's ephemeral range: an outgoing socket may hold it for a moment (HUB.md 2.2) */
        while (socks[i] >= 0 && bind(socks[i], (struct sockaddr*)&a, sizeof(a)) != 0) {
            struct timespec t = { 0, 250000000 };
            if (errno != EADDRINUSE || now_ms() >= until) {
                fprintf(stderr, "cannot listen on %s:%d (UDP): %s\n", inet_ntoa(a.sin_addr), c->port, strerror(errno));
                return 0;
            }
            nanosleep(&t, NULL);
        }
        if (socks[i] < 0) { perror("socket"); return 0; }
        nsocks = i + 1;
    }
    return 1;
}

static void log_key_in_use(const uint8_t keys[2][32], int i)
{
    uint8_t pk[32];
    char hex[65];
    crypto_x25519_public_key(pk, keys[i]);
    hex32(pk, hex);
    hub_logf("recvx-hub: static key index %d in use: %s", i, hex);
}

static void describe(const HubConfig* c, const char* path, const char* what)
{
    hub_logf("recvx-hub " RECVX_VERSION ": %s: protocol %d, config %s, port %d, up to %d players (%d per address), %d halls of %d (%d open, another at %d%%, fill %d), "
             "switches %d/min with %d s cooldown, %d ghosts at %d Hz, budgets %d msgs/s, in %d KB/s, out %d KB/s, total out %d KB/s, "
             "session time-out %d s, log %s", what, HUB_VERSION, path ? path : "none", c->port, c->max_players, c->sessions_per_ip, c->halls,
             c->players_per_hall, c->halls_min < c->halls ? c->halls_min : c->halls, c->halls_open_at, c->hall_fill, c->switches_per_min,
             c->switch_cooldown, c->ghosts_k, c->poses_hz, c->msgs_per_sec, c->in_kbps, c->out_kbps, c->total_out_kbps, c->session_timeout, c->verbose ? "verbose" : "normal");
}

static void proc_info(void)
{
    struct rusage u;
    FILE* f;
    long pages = 0, rss = 0;
    hub_proc.uptime_s = (now_ms() - hub_proc.start_ms) / 1000.0;
    if (getrusage(RUSAGE_SELF, &u) == 0) {
        hub_proc.cpu_user_s = u.ru_utime.tv_sec + u.ru_utime.tv_usec / 1e6;
        hub_proc.cpu_sys_s = u.ru_stime.tv_sec + u.ru_stime.tv_usec / 1e6;
        hub_proc.rss_kb = u.ru_maxrss;
    }
    if ((f = fopen("/proc/self/statm", "r"))) {
        if (fscanf(f, "%ld %ld", &pages, &rss) == 2) hub_proc.rss_kb = rss * (sysconf(_SC_PAGESIZE) / 1024);
        fclose(f);
    }
}

int main(int argc, char** argv)
{
    HubConfig c;
    const char* path;
    uint8_t keys[2][32];
    int i, nk, keycmd = 0;
    uint64_t last_tick = 0, last_sec = 0, last_stats;
    struct timespec wall;
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(stdout); return 0; }
        else if (!strcmp(argv[i], "--version")) { puts("recvx-hub " RECVX_VERSION); return 0; }
        else if (!strcmp(argv[i], "--keys") || !strcmp(argv[i], "--new-key")) {   /* (taken out: no config key of that name) */
            keycmd = argv[i][2] == 'k' ? 1 : 2;
            memmove(argv + i, argv + i + 1, (size_t)(argc - i) * sizeof(*argv));
            argc--; i--;
        }
    if (load(&c, argc, argv, &path)) { fprintf(stderr, "recvx-hub: not started (configuration errors above)\n"); return 2; }
    if (keycmd) {   /* no hub: the key file only (made when missing, as at a first start) */
        resolve(key_path, c.key_file, "key", path);
        nk = read_keys(keys, 1);
        flush_log();
        if (nk && c.key_index >= nk) { fprintf(stderr, "%s: key_index %d but only %d key(s)\n", key_path, c.key_index, nk); nk = 0; }
        if (nk && keycmd == 2) nk = new_key(keys, c.key_index);
        if (nk) print_keys((const uint8_t(*)[32])keys, nk, c.key_index);
        crypto_wipe(keys, sizeof(keys));
        return nk ? 0 : 1;
    }
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    resolve(key_path, c.key_file, "key", path);
    resolve(ban_path, c.ban_file, "bans", path);
    clock_gettime(CLOCK_REALTIME, &wall);
    hub_proc.version = RECVX_RELEASE;
    hub_proc.started_at = (double)wall.tv_sec;
    hub_proc.start_ms = now_ms();
    if (!(nk = read_keys(keys, 1))) { flush_log(); return 1; }
    if (c.key_index >= nk) { fprintf(stderr, "%s: key_index %d but only %d key(s) (recvx-hub --new-key makes the next one)\n", key_path, c.key_index, nk); return 1; }
    log_key_in_use(keys, c.key_index);
    if (!hub_init(&c, (const uint8_t(*)[32])keys, nk, send_to, now_ms())) { fprintf(stderr, "out of memory or no randomness\n"); return 1; }
    crypto_wipe(keys, sizeof(keys));
    read_bans();
    if (!open_sockets(&c)) return 1;
    describe(&c, path, "started");
    flush_log();
    proc_info();
    last_stats = now_ms();
    while (!quit) {
        struct pollfd p[HUB_LISTEN_MAX];
        uint64_t now;
        for (i = 0; i < nsocks; i++) { p[i].fd = socks[i]; p[i].events = POLLIN; p[i].revents = 0; }
        if (poll(p, nsocks, 5) > 0)
            for (i = 0; i < nsocks; i++) {
                int k;
                if (!(p[i].revents & POLLIN)) continue;
                for (k = 0; k < 256; k++) {   /* a batch, then the timers */
                    uint8_t buf[HUB_DGRAM_MAX + 1];
                    struct sockaddr_in f;
                    socklen_t fl = sizeof(f);
                    RdvAddr from;
                    int n = (int)recvfrom(socks[i], buf, sizeof(buf), MSG_DONTWAIT, (struct sockaddr*)&f, &fl);
                    if (n < 0) break;
                    memset(&from, 0, sizeof(from));
                    from.fam = 4;
                    memcpy(from.ip, &f.sin_addr, 4);
                    from.port = ntohs(f.sin_port);
                    from.via = (uint8_t)i;
                    hub_input(&from, buf, n > HUB_DGRAM_MAX ? HUB_DGRAM_MAX + 1 : n, now_ms());
                }
            }
        now = now_ms();
        if (now - last_tick >= 5) { hub_tick(now); last_tick = now; }
        if (now - last_sec >= 1000) {
            proc_info();
            if (hub_bans_dirty()) write_bans();
            last_sec = now;
        }
        if (c.stats_s > 0 && now - last_stats >= (uint64_t)c.stats_s * 1000) {
            char t[2048];
            hub_summary(t, sizeof(t));
            hub_logf("stats: %s", t);
            last_stats = now;
        }
        flush_log();
        if (reload) {   /* SIGHUP: the file again; a bad file keeps the running settings */
            HubConfig n;
            const char* np2;
            reload = 0;
            if (load(&n, argc, argv, &np2)) { hub_logf("recvx-hub: reload failed (errors on stderr), the settings stay as they were"); continue; }
            if (n.port != c.port || n.nlisten != c.nlisten || memcmp(n.listen, c.listen, sizeof(c.listen)) || n.max_players != c.max_players ||
                n.max_games != c.max_games || strcmp(n.key_file, c.key_file))
                hub_logf("recvx-hub: port, listen, key_file, max_players and max_games keep their values until a restart");
            n.port = c.port; n.nlisten = c.nlisten; memcpy(n.listen, c.listen, sizeof(c.listen)); n.max_players = c.max_players;
            n.max_games = c.max_games; memcpy(n.key_file, c.key_file, sizeof(n.key_file));
            {   /* the key file again (a next key made by --new-key), key_index applied; a bad file keeps the keys */
                uint8_t k2[2][32];
                int n2 = read_keys(k2, 0);
                if (n2 && n.key_index < n2 && hub_set_keys((const uint8_t(*)[32])k2, n2, n.key_index)) {
                    if (n.key_index != c.key_index) log_key_in_use(k2, n.key_index);
                } else {
                    hub_logf("recvx-hub: key_index %d: the key file has no such key, the keys stay as they were", n.key_index);
                    n.key_index = c.key_index;
                }
                crypto_wipe(k2, sizeof(k2));
            }
            c = n;
            resolve(ban_path, c.ban_file, "bans", np2);
            hub_reconfig(&c, now_ms());
            describe(&c, np2, "reloaded");
        }
    }
    hub_shutdown(0, now_ms());   /* a BYE to everyone: clients reconnect at once (HUB.md 2.5) */
    if (hub_bans_dirty()) write_bans();
    hub_logf("recvx-hub: stopped");
    flush_log();
    hub_free();
    return 0;
}
