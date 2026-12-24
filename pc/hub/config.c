/* recvx-hub settings: the config file (INI-style "key = value", # or ; comments) and the command
   line (--key value, the same names with '-'), one table for both, as recvx-server's
   (pc/server/config.c). recvx-hub.conf.example and docs/HUB.md 2.3 describe the keys. */
#include "hub_server.h"
#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { T_INT, T_BOOL, T_LEVEL, T_LISTEN, T_PATH, T_TEXT };
static const struct Key {
    const char* key;
    int type, off, lo, hi;
    const char* alias;      /* the older flag name (before the config file) */
    const char* help;
} keys[] = {
#define F(x) (int)offsetof(HubConfig, x)
    { "port", T_INT, F(port), 1, 65535, NULL, "UDP port (restart to change)" },
    { "listen", T_LISTEN, 0, 0, 0, NULL, "local IPv4 address(es) to listen on, comma-separated; 0.0.0.0 = all (restart to change)" },
    { "key_file", T_PATH, F(key_file), 0, 0, NULL, "the static X25519 secret(s), 1 or 2 lines of 64 hex, mode 0600 (restart to change)" },
    { "key_index", T_INT, F(key_index), 0, 1, NULL, "the line of key_file in use: 0 the first, 1 the second (a key rotation)" },
    { "ban_file", T_PATH, F(ban_file), 0, 0, NULL, "the persistent bans and hides (the only file the hub writes)" },
    { "region", T_INT, F(region), 0, 255, NULL, "sent in WELCOME and list entries (0 unknown, 1 EU, 2 US)" },
    { "max_players", T_INT, F(max_players), 1, 65535, NULL, "hub sessions at once (restart to change)" },
    { "halls", T_INT, F(halls), 1, 256, NULL, "the most hall instances open at once" },
    { "players_per_hall", T_INT, F(players_per_hall), 2, 32, NULL, "players per hall" },
    { "halls_min", T_INT, F(halls_min), 1, 256, NULL, "halls always open (clamped to halls)" },
    { "halls_open_at", T_INT, F(halls_open_at), 1, 100, NULL, "another hall opens when the players fill this % of the open halls' places" },
    { "hall_fill", T_INT, F(hall_fill), 1, 32, NULL, "automatic placement fills the fullest open hall up to this before the emptiest" },
    { "switches_per_min", T_INT, F(switches_per_min), 1, 60, NULL, "hall switches per session and minute" },
    { "switch_cooldown", T_INT, F(switch_cooldown), 0, 600, NULL, "seconds after an entry or switch before the next switch" },
    { "ghosts_k", T_INT, F(ghosts_k), 1, 32, NULL, "poses per POSES datagram: the nearest K of the hall" },
    { "pose_hz", T_INT, F(pose_hz), 5, 30, NULL, "the rate clients send POSE at (more than 1.5x is dropped)" },
    { "poses_hz", T_INT, F(poses_hz), 5, 30, NULL, "POSES per second to each client in a hall" },
    { "sessions_per_ip", T_INT, F(sessions_per_ip), 1, 1000, NULL, "hub sessions one IPv4 address may hold" },
    { "hello_per_sec", T_INT, F(hello_per_sec), 1, 1000, NULL, "per second (bursts of 2 s): AUTHs per address, other pre-session datagrams per address and port" },
    { "hello_total_per_sec", T_INT, F(hello_total_per_sec), 1, 1000000, NULL, "AUTHs with a valid cookie from all addresses per second" },
    { "msgs_per_sec", T_INT, F(msgs_per_sec), 10, 1000, NULL, "sealed datagrams per session and second (bursts of 2 s)" },
    { "in_kb_per_sec", T_INT, F(in_kbps), 1, 10000, NULL, "KB/s received per session" },
    { "out_kb_per_sec", T_INT, F(out_kbps), 4, 10000, NULL, "KB/s sent per session (POSES are trimmed to fit)" },
    { "total_out_kb_per_sec", T_INT, F(total_out_kbps), 0, 10000000, NULL, "all sent traffic, KB/s (0 = no limit)" },
    { "list_per_min", T_INT, F(list_per_min), 1, 1000, NULL, "LIST_REQ per session and minute" },
    { "proposals_per_min", T_INT, F(proposals_per_min), 1, 100, NULL, "join requests and invites a player sends per minute (all players of one address: twice that)" },
    { "pending_per_target", T_INT, F(pending_per_target), 1, 32, NULL, "open proposals one player or game can receive at once" },
    { "proposal_timeout", T_INT, F(proposal_timeout), 10, 600, NULL, "seconds an unanswered proposal stays open" },
    { "handoff_timeout", T_INT, F(handoff_timeout), 30, 600, NULL, "seconds after an accept for the hosting side's HANDOFF" },
    { "decline_cooldown", T_INT, F(decline_cooldown), 0, 3600, NULL, "seconds after a decline before the same proposer may ask the same target" },
    { "games_per_ip", T_INT, F(games_per_ip), 1, 100, NULL, "listed games per address" },
    { "max_games", T_INT, F(max_games), 1, 65535, NULL, "listed games at once" },
    { "session_timeout", T_INT, F(session_timeout), 5, 120, NULL, "seconds without an authenticated datagram before a session ends" },
    { "idle_timeout", T_INT, F(idle_timeout), 0, 86400, NULL, "with every place taken, seconds without a step or request before a player's place goes to a new one (0 = never)" },
    { "log_level", T_LEVEL, F(verbose), 0, 1, NULL, "normal or verbose" },
    { "verbose", T_BOOL, F(verbose), 0, 1, "debug", "yes = log_level verbose" },
    { "oper_secret", T_TEXT, F(oper_secret), 0, 0, NULL, "empty: OPER from 127.0.0.1 as it is; else every OPER starts with it and a space (RECVX_HUB_OPER_SECRET of recvx-hub-client)" },
    { "stats_interval", T_INT, F(stats_s), 0, 86400, NULL, "seconds between metrics lines in the log (0 = off)" },
#undef F
};
#define F2(x) (int)offsetof(HubConfig, x)
#define NKEYS (int)(sizeof(keys) / sizeof(keys[0]))

static int same_key(const char* a, const char* b)   /* '-' and '_' alike, case ignored */
{
    for (; *a && *b; a++, b++)
        if ((*a == '-' ? '_' : tolower((unsigned char)*a)) != (*b == '-' ? '_' : tolower((unsigned char)*b))) return 0;
    return !*a && !*b;
}

static const struct Key* find(const char* k)
{
    int i;
    for (i = 0; i < NKEYS; i++)
        if (same_key(k, keys[i].key) || (keys[i].alias && same_key(k, keys[i].alias))) return &keys[i];
    return NULL;
}

int hub_config_is_bool(const char* key) { const struct Key* k = find(key); return k && k->type == T_BOOL; }

static int ipv4(const char* s, uint8_t out[4])
{
    int i;
    for (i = 0; i < 4; i++) {
        char* e;
        long v;
        if (!isdigit((unsigned char)*s)) return 0;
        v = strtol(s, &e, 10);
        if (v > 255 || e - s > 3 || *e != (i < 3 ? '.' : 0)) return 0;
        out[i] = (uint8_t)v;
        s = e + (i < 3);
    }
    return 1;
}

int hub_config_set(HubConfig* c, const char* key, const char* val, char* msg, int cap)
{
    const struct Key* k = find(key);
    int* p;
    if (!k) { snprintf(msg, cap, "unknown key '%s'", key); return -1; }
    p = (int*)((char*)c + k->off);
    if (k->type == T_BOOL) {
        if (!val || !strcmp(val, "1") || !strcmp(val, "yes") || !strcmp(val, "true") || !strcmp(val, "on")) *p = 1;
        else if (!strcmp(val, "0") || !strcmp(val, "no") || !strcmp(val, "false") || !strcmp(val, "off")) *p = 0;
        else { snprintf(msg, cap, "%s: '%s' is not yes or no", k->key, val); return 0; }
        return 1;
    }
    if (k->type == T_PATH || k->type == T_TEXT) {   /* a path relative: to the config file's directory; empty: next to it (main.c) */
        char* d = (char*)c + k->off;
        int max = k->type == T_PATH ? HUB_PATH_MAX : HUB_SECRET_MAX;
        if (val && (int)strlen(val) >= max) { snprintf(msg, cap, "%s: longer than %d bytes", k->key, max - 1); return 0; }
        memset(d, 0, max);
        if (val) memcpy(d, val, strlen(val));
        return 1;
    }
    if (!val || !*val) { snprintf(msg, cap, "%s: a value is missing", k->key); return 0; }
    if (k->type == T_LEVEL) {
        if (!strcmp(val, "normal")) *p = 0;
        else if (!strcmp(val, "verbose") || !strcmp(val, "debug")) *p = 1;
        else { snprintf(msg, cap, "%s: '%s' is not normal or verbose", k->key, val); return 0; }
        return 1;
    }
    if (k->type == T_LISTEN) {   /* "a.b.c.d[, a.b.c.d ...]": all checked before any is taken */
        HubConfig t = *c;
        const char* s = val;
        t.nlisten = 0;
        while (*s) {
            char one[32];
            int n = (int)strcspn(s, ", \t");
            if (n == 0) { s++; continue; }
            snprintf(one, sizeof(one), "%.*s", n < 31 ? n : 31, s);
            if (t.nlisten == HUB_LISTEN_MAX) { snprintf(msg, cap, "%s: at most %d addresses", k->key, HUB_LISTEN_MAX); return 0; }
            if (strchr(one, ':')) { snprintf(msg, cap, "%s: '%s': IPv6 is not supported yet (IPv4 only)", k->key, one); return 0; }
            if (n > 15 || !ipv4(one, t.listen[t.nlisten])) { snprintf(msg, cap, "%s: '%s' is not an IPv4 address", k->key, one); return 0; }
            t.nlisten++;
            s += n;
        }
        if (!t.nlisten) { snprintf(msg, cap, "%s: no address", k->key); return 0; }
        {   /* 0.0.0.0 among them: all */
            int i;
            for (i = 0; i < t.nlisten; i++)
                if (!memcmp(t.listen[i], "\0\0\0\0", 4)) t.nlisten = 0;
        }
        c->nlisten = t.nlisten;
        memcpy(c->listen, t.listen, sizeof(c->listen));
        return 1;
    }
    {
        char* e;
        long v;
        errno = 0;
        v = strtol(val, &e, 10);
        if (e == val || *e || errno) { snprintf(msg, cap, "%s: '%s' is not a whole number", k->key, val); return 0; }
        if (v < k->lo || v > k->hi) { snprintf(msg, cap, "%s: %ld is out of range (%d..%d)", k->key, v, k->lo, k->hi); return 0; }
        *p = (int)v;
        return 1;
    }
}

int hub_config_text(HubConfig* c, const char* text, const char* src, int* warnings, FILE* log)
{
    int line = 0, errs = 0;
    const char* s = text;
    if (!log) log = stderr;
    if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;   /* a UTF-8 BOM (Windows editors) */
    while (*s) {
        char buf[512], msg[160], *key, *val, *eq, *end;
        int n = (int)strcspn(s, "\n"), r;
        line++;
        if (n >= (int)sizeof(buf)) { fprintf(log, "%s:%d: error: line too long\n", src, line); errs++; s += n + (s[n] != 0); continue; }
        memcpy(buf, s, n);
        buf[n] = 0;
        s += n + (s[n] != 0);
        buf[strcspn(buf, "#;")] = 0;   /* comments (no value contains # or ;) */
        end = buf + strlen(buf);
        for (key = buf; isspace((unsigned char)*key); key++) ;
        while (end > key && isspace((unsigned char)end[-1])) *--end = 0;
        if (!*key) continue;
        if (*key == '[') continue;     /* a section header: there are no sections, ignored */
        if (!(eq = strchr(key, '='))) { fprintf(log, "%s:%d: error: expected key = value: %s\n", src, line, key); errs++; continue; }
        for (val = eq + 1; isspace((unsigned char)*val); val++) ;
        while (eq > key && isspace((unsigned char)eq[-1])) eq--;
        *eq = 0;
        r = hub_config_set(c, key, val, msg, sizeof(msg));
        if (r < 0) { fprintf(log, "%s:%d: warning: %s, ignored\n", src, line, msg); if (warnings) ++*warnings; }
        else if (!r) { fprintf(log, "%s:%d: error: %s\n", src, line, msg); errs++; }
    }
    return errs;
}

int hub_config_file(HubConfig* c, const char* path, int* warnings, FILE* log)
{
    FILE* f = fopen(path, "rb");
    char* text;
    long n;
    int errs;
    if (!log) log = stderr;
    if (!f) { fprintf(log, "%s: cannot read: %s\n", path, strerror(errno)); return -1; }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    if (n < 0 || n > 1 << 20) { fclose(f); fprintf(log, "%s: not a config file (size)\n", path); return -1; }
    rewind(f);
    text = malloc(n + 1);
    if (!text || fread(text, 1, n, f) != (size_t)n) { free(text); fclose(f); fprintf(log, "%s: cannot read\n", path); return -1; }
    fclose(f);
    text[n] = 0;
    if ((long)strlen(text) != n) { free(text); fprintf(log, "%s: not a text file\n", path); return -1; }
    errs = hub_config_text(c, text, path, warnings, log);
    free(text);
    return errs;
}

void hub_config_help(FILE* f)
{
    HubConfig d;
    int i;
    hub_defaults(&d);
    for (i = 0; i < NKEYS; i++) {
        char flag[40], def[24];
        int k;
        snprintf(flag, sizeof(flag), "--%s", keys[i].key);
        for (k = 0; flag[k]; k++) if (flag[k] == '_') flag[k] = '-';
        if (keys[i].type == T_LISTEN) snprintf(def, sizeof(def), "0.0.0.0");
        else if (keys[i].type == T_LEVEL) snprintf(def, sizeof(def), "normal");
        else if (keys[i].type == T_BOOL) snprintf(def, sizeof(def), "no");
        else if (keys[i].type == T_TEXT) snprintf(def, sizeof(def), "empty");
        else if (keys[i].type == T_PATH) snprintf(def, sizeof(def), "%s", keys[i].off == F2(key_file) ? "key" : "bans");
        else snprintf(def, sizeof(def), "%d", *(int*)((char*)&d + keys[i].off));
        fprintf(f, "  %-26s %-24s %s (default %s)\n", flag, keys[i].key, keys[i].help, def);
    }
}
