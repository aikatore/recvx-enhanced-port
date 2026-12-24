/* Mod packs: the selected pack's folder and its mod.ini (modpack.h). pack_select runs on the game thread (at the start
   and the title menu); the rest is read on any thread: a field is rewritten only when it changes. */
#include "modpack.h"
#include "fileio.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void host_log(const char* fmt, ...);

static const struct { const char* key; unsigned bh; } behaviours[] = {
    { "rifle_ammo_stack", BH_RIFLE_STACK }, { "nosferatu_cure", BH_NOSFERATU }, { "box_key_items", BH_BOX_KEYS },
    { "script_weapon_skip", BH_ARMS_SKIP }, { "start_kit", BH_START_KIT },
};

static char* trim(char* s)
{
    char* e = s + strlen(s);
    while (*s == ' ' || *s == '\t') s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

/* a number of the line: digits only, at most max; -1 else */
static long lock_num(const char* s, int base, long max)
{
    char* e;
    long v;
    if (!*s || !SDL_isxdigit((unsigned char)*s)) return -1;
    v = strtol(s, &e, base);
    return *e || v > max ? -1 : v;
}

/* a [locks] line ("1040:1" = "key 84 463 717"); 0 added, -1 malformed or the table full */
static int lock_line(char* key, char* v, ModIni* m)
{
    PackLock k;
    char *w[5], *c = strchr(key, ':');
    long rdt, trig, a, b = 0, h = 0;
    int n = 0;
    memset(&k, 0, sizeof(k));
    for (char* t = SDL_strtok_r(v, " \t", &v); t && n < 5; t = SDL_strtok_r(NULL, " \t", &v)) w[n++] = t;
    if (!c || c - key != 4 || !n || m->nlocks >= PACK_LOCKS) return -1;
    *c = 0;
    if ((rdt = lock_num(key, 16, 0xFFFF)) < 0x1000 || (trig = lock_num(c + 1, 10, 254)) < 0) return -1;
    a = n > 1 ? lock_num(w[1], 10, 1023) : -1;
    if (!strcmp(w[0], "blocked") && n == 1) k.kind = LK_BLOCKED;
    else if ((!strcmp(w[0], "side") || !strcmp(w[0], "unlock")) && n == 2 && a >= 1) k.kind = w[0][0] == 's' ? LK_SIDE : LK_UNLOCK, k.flag = (uint16_t)a;
    else if (!strcmp(w[0], "key") && n == 4 && a >= 1 && a <= 255 && (b = lock_num(w[2], 10, 1023)) >= 1 && (h = lock_num(w[3], 10, 1023)) >= 0)
        k.kind = LK_KEY, k.item = (uint8_t)a, k.flag = (uint16_t)b, k.hold = (uint16_t)h;
    else return -1;
    k.rdt = (uint16_t)rdt, k.trig = (uint8_t)trig;
    m->locks[m->nlocks++] = k;
    return 0;
}

int modini_parse(const char* text, size_t n, ModIni* m)
{
    enum { S_NONE, S_MOD, S_BH, S_RUN, S_LOCKS, S_SKIP } sec = S_NONE;
    const char *p = text, *end = text + n;
    int bad = 0;
    memset(m, 0, sizeof(*m));
    memset(m->opt, -1, sizeof(m->opt));
    if (n >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;   /* (a BOM) */
    while (p < end) {
        const char *line = p, *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = (size_t)((nl ? nl : end) - p);
        char buf[512], *l, *v, *x;
        p = nl ? nl + 1 : end;
        if (len >= sizeof(buf)) { bad++; continue; }
        memcpy(buf, line, len);
        buf[len] = 0;
        if ((x = strchr(buf, ';'))) *x = 0;
        l = trim(buf);
        if (!*l || *l == '#') continue;
        if (*l == '[') {
            if (!(x = strchr(l, ']')) || *trim(x + 1)) { bad++; sec = S_SKIP; continue; }
            *x = 0;
            l = trim(l + 1);
            sec = !SDL_strcasecmp(l, "mod") ? S_MOD : !SDL_strcasecmp(l, "behaviours") ? S_BH : !SDL_strcasecmp(l, "run") ? S_RUN
                : !SDL_strcasecmp(l, "locks") ? S_LOCKS : S_SKIP;
            continue;
        }
        if (!(v = strchr(l, '=')) || v == l || sec == S_NONE) { bad++; continue; }
        *v = 0;
        l = trim(l);
        v = trim(v + 1);
        if (sec == S_LOCKS) {
            if (lock_line(l, v, m)) bad++;
        } else if (sec == S_BH) {
            for (size_t i = 0; i < SDL_arraysize(behaviours); i++)
                if (!SDL_strcasecmp(l, behaviours[i].key)) {
                    if (strcmp(v, "0") && strcmp(v, "1")) bad++;
                    else if (*v == '1') m->behaviours |= behaviours[i].bh;
                    else m->behaviours &= ~behaviours[i].bh;
                }
        } else if (sec == S_MOD) {
            if (!SDL_strcasecmp(l, "name")) SDL_strlcpy(m->name, v, sizeof(m->name));
            else if (!SDL_strcasecmp(l, "kind")) SDL_strlcpy(m->kind, v, sizeof(m->kind));
            else if (!SDL_strcasecmp(l, "disc")) SDL_strlcpy(m->disc, v, sizeof(m->disc));
            else if (!SDL_strcasecmp(l, "ignore")) SDL_strlcpy(m->ignore, v, sizeof(m->ignore));
        } else if (sec == S_RUN) {
            char* e;
            int look = brn_looks_line(&m->looks, &m->looks_each, l, v);
            if (look) bad += look < 0;
            else if (!SDL_strcasecmp(l, "generator")) SDL_strlcpy(m->generator, v, sizeof(m->generator));
            else if (!SDL_strcasecmp(l, "config")) SDL_strlcpy(m->config, v, sizeof(m->config));
            else if (!SDL_strcasecmp(l, "rooms_size")) {
                unsigned long long s = strtoull(v, &e, 10);
                if (!*v || *e || *v == '-') bad++;
                else m->rooms_size = s;
            } else if (!SDL_strcasecmp(l, "seed")) {
                unsigned long long s = strtoull(v, &e, 10);
                if (!*v || *e || *v == '-' || s > 0xFFFFFFFFull) bad++;
                else m->seed = (uint32_t)s, m->run = 1;
            } else if (!SDL_strcasecmp(l, "gold_lugers")) {
                long r = strtol(v, &e, 10);
                if (!*v || *e || r < 1 || r > 255) bad++;
                else m->gold_lugers = (int)r;
            } else if ((x = strstr(l, "_seed")) && !x[5]) {   /* appearance_seed, ... */
                static const char* const what[RUN_SEEDS] = { "appearance", "cast", "enemies", "voices" };
                unsigned long long s = strtoull(v, &e, 10);
                *x = 0;
                for (int i = 0; i < RUN_SEEDS; i++)
                    if (!SDL_strcasecmp(l, what[i])) {
                        if (!*v || *e || *v == '-' || s > 0x7FFFFFFFull) bad++;
                        else m->seed_of[i] = (uint32_t)s, m->have_seed |= 1u << i;
                    }
            } else if (!SDL_strcasecmp(l, "enemies_selection")) {
                int k = !SDL_strcasecmp(v, "mild") ? 0 : !SDL_strcasecmp(v, "wild") ? 1 : !SDL_strcasecmp(v, "custom") ? 2 : -1;
                if (k < 0) bad++;
                else m->opt[RUN_SELECTION] = (signed char)k;
            } else if (!SDL_strcasecmp(l, "enemies_extra")) {
                long r = strtol(v, &e, 10);
                if (!*v || *e || r < 0 || r > 8) bad++;
                else m->opt[RUN_EXTRA] = (signed char)r;
            } else if (!SDL_strcasecmp(l, "enemy_rates")) {
                if (v[strspn(v, "0123456789.:v ")] || strlen(v) >= sizeof(m->enemy_rates)) bad++;
                else SDL_strlcpy(m->enemy_rates, v, sizeof(m->enemy_rates));
            } else if (!SDL_strcasecmp(l, "cast_monsters")) {
                if (strcmp(v, "0") && strcmp(v, "1")) bad++;
                else m->opt[RUN_MONSTERS] = (signed char)(*v - '0');
            } else if (!SDL_strcasecmp(l, "enemies") || !SDL_strcasecmp(l, "cast") || !SDL_strcasecmp(l, "voices") || !SDL_strcasecmp(l, "appearance")) {
                int i = l[0] == 'e' || l[0] == 'E' ? RUN_ENEMIES : l[0] == 'c' || l[0] == 'C' ? RUN_CAST : l[0] == 'v' || l[0] == 'V' ? RUN_VOICES : RUN_APPEARANCE;
                if (strcmp(v, "0") && strcmp(v, "1")) bad++;
                else m->opt[i] = (signed char)(*v - '0');
            } else if (!SDL_strcasecmp(l, "id")) {
                unsigned long long s = strtoull(v, &e, 16);
                if (!*v || *e || *v == '-' || strlen(v) > 16) bad++;
                else m->id = s, m->run = 1;
            }
        }
    }
    brn_looks_draw(&m->looks, 0, m->look);
    return bad;
}

static struct {
    char dir[1100];
    ModIni ini;
    int (*playing)(void);
} pk;

void pack_select(const char* dir, const char* defaults, int (*playing)(void))
{
    char path[1200];
    ModIni m;
    FILE* f;
    memset(&m, 0, sizeof(m));
    memset(m.opt, -1, sizeof(m.opt));
    if (dir) {
        snprintf(path, sizeof(path), "%s/mod.ini", dir);
        if ((f = pc_fopen(path, "rb"))) {
            char* t = malloc(64 << 10);
            size_t n = t ? fread(t, 1, 64 << 10, f) : 0;
            int bad = modini_parse(t ? t : "", n, &m);
            fclose(f);
            free(t);
            host_log("mods: %s: %s%s, behaviours %#x%s\n", path, m.name[0] ? m.name : "(no name)", m.run ? " (generated)" : "", m.behaviours,
                     bad ? ", some lines not understood" : "");
        } else if (defaults) modini_parse(defaults, strlen(defaults), &m);
    }
    pk.playing = playing;
    if (memcmp(&pk.ini, &m, sizeof(m))) pk.ini = m;
    if (strcmp(pk.dir, dir ? dir : "")) SDL_strlcpy(pk.dir, dir ? dir : "", sizeof(pk.dir));
}

const char* pack_path(void) { return pk.dir[0] ? pk.dir : NULL; }
const char* pack_dir(void) { return pk.dir[0] && pk.playing && pk.playing() ? pk.dir : NULL; }
int pack_behaviour(unsigned bh) { return (pk.ini.behaviours & bh) && pack_dir(); }
const ModIni* pack_ini(void) { return &pk.ini; }

int pack_serves(const char* name)
{
    const char* s = pk.ini.ignore;
    size_t n = strlen(name);
    while (*s) {
        size_t k;
        s += strspn(s, ", \t");
        k = strcspn(s, ", \t");
        if (k == n && !SDL_strncasecmp(s, name, n)) return 0;
        s += k;
    }
    return 1;
}
