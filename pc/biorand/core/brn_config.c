/* Native BioRand: the option definition and configuration values (brn_config.h). */
#include "brn_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* text_of(const BjNode* o, const char* key) { const char* s = bj_str(bj_get(o, key)); return s ? s : ""; }
static int fractional(const BjNode* n) { return n && n->type == BJ_NUM && strchr(n->s, '.'); }

static int fixed_or(const BjNode* o, const char* key, int scale, int dflt, int* v)
{
    const BjNode* n = bj_get(o, key);
    if (!n) { *v = dflt; return 0; }
    return bj_fixed(n, scale, v);
}

/* a value (fixed point) to its step index, clamped and snapped (half up) */
static int index_of(const BrnItem* it, int v)
{
    long long d = (long long)v - it->min;
    if (d <= 0) return 0;
    d = (d + it->step / 2) / it->step;
    return d >= it->count ? it->count - 1 : (int)d;
}

static int item_load(BrnItem* it, const BjNode* o, char* err, size_t errn)
{
    const char* t = text_of(o, "type");
    const BjNode* def = bj_get(o, "default");
    it->id = text_of(o, "id");
    it->label = text_of(o, "label");
    it->desc = text_of(o, "description");
    if (!it->id[0]) { snprintf(err, errn, "an item without an id"); return -1; }
    if (!strcmp(t, "switch")) {
        it->type = BRN_SWITCH;
        it->count = 2;
        if (!def || def->type != BJ_BOOL) { snprintf(err, errn, "%s: the default is no true/false", it->id); return -1; }
        it->def = def->b;
    } else if (!strcmp(t, "dropdown")) {
        const BjNode* opts = bj_get(o, "options");
        it->type = BRN_DROPDOWN;
        if (!opts || opts->type != BJ_ARR || opts->n < 1 || opts->n > 16) { snprintf(err, errn, "%s: 1 to 16 options needed", it->id); return -1; }
        for (it->count = 0; it->count < opts->n; it->count++)
            if (!(it->opt[it->count] = bj_str(bj_at(opts, it->count)))) { snprintf(err, errn, "%s: an option is no string", it->id); return -1; }
        for (it->def = 0; it->def < it->count && (!bj_str(def) || strcmp(it->opt[it->def], bj_str(def))); it->def++) {}
        if (it->def == it->count) { snprintf(err, errn, "%s: the default is no option", it->id); return -1; }
    } else if (!strcmp(t, "range") || !strcmp(t, "percent")) {
        int max, d;
        it->type = t[0] == 'r' ? BRN_RANGE : BRN_PERCENT;
        it->scale = it->type == BRN_PERCENT || fractional(bj_get(o, "min")) || fractional(bj_get(o, "max")) || fractional(bj_get(o, "step"))
                    || fractional(def) ? 10000 : 1;
        if (fixed_or(o, "min", it->scale, 0, &it->min) || fixed_or(o, "max", it->scale, it->scale, &max)
            || fixed_or(o, "step", it->scale, it->type == BRN_PERCENT ? 100 : 1, &it->step) || bj_fixed(def, it->scale, &d)) {
            snprintf(err, errn, "%s: min, max, step or default is no plain number", it->id);
            return -1;
        }
        if (it->step <= 0 || max < it->min || (max - it->min) % it->step) { snprintf(err, errn, "%s: max is not min plus whole steps", it->id); return -1; }
        it->count = (max - it->min) / it->step + 1;
        if (d < it->min || d > max || (d - it->min) % it->step) { snprintf(err, errn, "%s: the default is off the range or step", it->id); return -1; }
        it->def = (d - it->min) / it->step;
    } else {
        snprintf(err, errn, "%s: unknown type \"%s\"", it->id, t);
        return -1;
    }
    if (!it->scale) it->scale = 1;
    return 0;
}

int brn_def_load(BrnDef* d, const char* json, size_t len, char* err, size_t errn)
{
    const BjNode* pages, *req;
    memset(d, 0, sizeof(*d));
    if (!(d->root = bj_parse(json, len, err, errn))) return -1;
    pages = bj_get(d->root, "pages");
    req = bj_get(bj_get(d->root, "internal"), "requires");
    if (!pages || pages->type != BJ_ARR || pages->n < 1 || pages->n > BRN_PAGES) { snprintf(err, errn, "1 to %d pages needed", BRN_PAGES); goto bad; }
    for (const BjNode* p = pages->kid; p; p = p->next, d->npages++) {
        d->page[d->npages] = text_of(p, "label");
        for (const BjNode* g = bj_get(p, "groups") ? bj_get(p, "groups")->kid : NULL; g; g = g->next) {
            int first = 1;
            for (const BjNode* i = bj_get(g, "items") ? bj_get(g, "items")->kid : NULL; i; i = i->next) {
                BrnItem* it = &d->item[d->n];
                if (d->n >= BRN_ITEMS) { snprintf(err, errn, "more than %d items", BRN_ITEMS); goto bad; }
                if (item_load(it, i, err, errn)) goto bad;
                if (brn_def_find(d, it->id) >= 0) { snprintf(err, errn, "%s: the id is there twice", it->id); goto bad; }
                it->page = d->npages;
                it->group = text_of(g, "label");
                it->first = first;
                it->needs = bj_str(bj_get(req, it->id));
                first = 0;
                d->n++;
            }
        }
    }
    for (int i = 0; i < d->n; i++) {   /* (a rule names a switch) */
        int k = d->item[i].needs ? brn_def_find(d, d->item[i].needs) : 0;
        if (k < 0 || (d->item[i].needs && d->item[k].type != BRN_SWITCH)) { snprintf(err, errn, "%s: requires no switch", d->item[i].id); goto bad; }
    }
    return 0;
bad:
    brn_def_free(d);
    return -1;
}

void brn_def_free(BrnDef* d)
{
    bj_free(d->root);
    memset(d, 0, sizeof(*d));
}

int brn_def_find(const BrnDef* d, const char* id)
{
    for (int i = 0; i < d->n; i++) if (!strcmp(d->item[i].id, id)) return i;
    return -1;
}

void brn_cfg_defaults(const BrnDef* d, int* v)
{
    for (int i = 0; i < d->n; i++) v[i] = d->item[i].def;
}

void brn_cfg_read(const BrnDef* d, const BjNode* cfg, int* v)
{
    brn_cfg_defaults(d, v);
    for (int i = 0; i < d->n; i++) {
        const BrnItem* it = &d->item[i];
        const BjNode* n = bj_get(cfg, it->id);
        int x;
        if (!n) continue;
        if (it->type == BRN_SWITCH && n->type == BJ_BOOL) v[i] = n->b;
        else if (it->type == BRN_DROPDOWN && n->type == BJ_STR) {
            for (x = 0; x < it->count; x++) if (!strcmp(it->opt[x], n->s)) v[i] = x;
        } else if ((it->type == BRN_RANGE || it->type == BRN_PERCENT) && !bj_fixed(n, it->scale, &x)) v[i] = index_of(it, x);
    }
}

static int cmp_id(const void* a, const void* b) { return strcmp((*(const BrnItem* const*)a)->id, (*(const BrnItem* const*)b)->id); }

int brn_cfg_write(const BrnDef* d, const int* v, char* out, size_t cap)
{
    const BrnItem* sorted[BRN_ITEMS];
    size_t len = 0;
    char num[24];
    if (cap < 3) return -1;
    for (int i = 0; i < d->n; i++) sorted[i] = &d->item[i];
    qsort(sorted, (size_t)d->n, sizeof(sorted[0]), cmp_id);   /* (ids are unique: the order is total) */
    out[len++] = '{';
    for (int k = 0; k < d->n; k++) {
        const BrnItem* it = sorted[k];
        int x = v[it - d->item];
        const char* val;
        if (k) { if (len + 1 >= cap) return -1; out[len++] = ','; }
        out[len] = 0;
        if (bj_put_str(out, cap, &len, it->id) || len + 1 >= cap) return -1;
        out[len++] = ':';
        out[len] = 0;
        if (x < 0) x = 0;
        if (x >= it->count) x = it->count - 1;
        if (it->type == BRN_DROPDOWN) { if (bj_put_str(out, cap, &len, it->opt[x])) return -1; continue; }
        val = it->type == BRN_SWITCH ? (x ? "true" : "false") : bj_fixed_text(it->min + x * it->step, it->scale, num, sizeof(num));
        if (len + strlen(val) >= cap) return -1;
        memcpy(out + len, val, strlen(val));
        len += strlen(val);
    }
    if (len + 2 > cap) return -1;
    out[len++] = '}';
    out[len] = 0;
    return (int)len;
}

const char* brn_cfg_text(const BrnItem* it, int v, char* buf, size_t n)
{
    char num[24];
    if (v < 0) v = 0;
    if (v >= it->count) v = it->count - 1;
    if (it->type == BRN_SWITCH) snprintf(buf, n, "%s", v ? "On" : "Off");
    else if (it->type == BRN_DROPDOWN) snprintf(buf, n, "%s", it->opt[v]);
    else if (it->type == BRN_PERCENT) snprintf(buf, n, "%s%%", bj_fixed_text(it->min + v * it->step, 100, num, sizeof(num)));   /* (permyriad as percent: 2500 is 25) */
    else snprintf(buf, n, "%s", bj_fixed_text(it->min + v * it->step, it->scale, num, sizeof(num)));
    return buf;
}

/* ---------------------------------------------------------------- run codes */
static const char B32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static int b32_of(int c)
{
    const char* p;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    return c && (p = strchr(B32, c)) ? (int)(p - B32) : -1;
}
static unsigned code_check(unsigned seed, const char* version, const unsigned char* p, int n)   /* FNV-1a, folded to 16 bits */
{
    unsigned h = 2166136261u;
    for (int i = 0; i < 4; i++) h = (h ^ (seed >> i * 8 & 0xFF)) * 16777619u;
    for (; *version; version++) h = (h ^ (unsigned char)*version) * 16777619u;
    for (int i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return (h ^ h >> 16) & 0xFFFF;
}
static int put_varint(unsigned char* p, int n, unsigned x)
{
    for (; x >= 0x80; x >>= 7) p[n++] = (unsigned char)(x | 0x80);
    p[n++] = (unsigned char)x;
    return n;
}

int brn_code_write(const BrnDef* d, unsigned seed, const int* v, const char* version, char* out, size_t cap)
{
    unsigned char p[BRN_ITEMS * 6 + 2];   /* (an index in 1 byte, a value in 5) */
    unsigned acc = 0, sum;
    int n = 0, last = 0, bits = 0, len;
    for (int i = 0; i < d->n; i++) {
        if (v[i] == d->item[i].def) continue;
        n = put_varint(p, n, (unsigned)(i - last));
        n = put_varint(p, n, (unsigned)v[i]);
        last = i;
    }
    sum = code_check(seed, version, p, n);
    p[n++] = (unsigned char)(sum >> 8);
    p[n++] = (unsigned char)sum;
    len = snprintf(out, cap, "%u-%s-", seed, version);
    if (len < 0 || (size_t)len + ((size_t)n * 8 + 4) / 5 >= cap) return -1;
    for (int i = 0; i < n; i++)
        for (acc = acc << 8 | p[i], bits += 8; bits >= 5; bits -= 5) out[len++] = B32[acc >> (bits - 5) & 31];
    if (bits) out[len++] = B32[acc << (5 - bits) & 31];
    out[len] = 0;
    return len;
}

static int get_varint(const unsigned char* p, int n, int* i, unsigned* x)
{
    *x = 0;
    for (int s = 0; *i < n && s < 28; s += 7) {
        unsigned char c = p[(*i)++];
        *x |= (unsigned)(c & 0x7F) << s;
        if (!(c & 0x80)) return 0;
    }
    return -1;
}

int brn_code_read(const BrnDef* d, const char* code, const char* version, unsigned* seed, int* v, char* ver, size_t vern)
{
    unsigned char p[BRN_CODE_MAX];
    char of[24];
    int out[BRN_ITEMS], n = 0, bits = 0, k = 0, i, at = 0;
    unsigned acc = 0;
    unsigned long long s = 0;
    while (*code == ' ' || *code == '\t' || *code == '\r' || *code == '\n') code++;
    for (i = 0; *code >= '0' && *code <= '9' && i < 10; i++) s = s * 10 + (unsigned)(*code++ - '0');
    if (!i || *code++ != '-' || s > 0xFFFFFFFFu) return -1;
    for (; *code && *code != '-' && k < (int)sizeof(of) - 1; k++) {
        if (!((*code >= '0' && *code <= '9') || *code == '.')) return -1;
        of[k] = *code++;
    }
    of[k] = 0;
    if (!k || *code++ != '-') return -1;
    if (strcmp(of, version)) { if (ver) snprintf(ver, vern, "%s", of); return -2; }
    for (; *code && *code != ' ' && *code != '\t' && *code != '\r' && *code != '\n'; code++) {
        int c = b32_of((unsigned char)*code);
        if (c < 0 || n >= (int)sizeof(p)) return -1;
        acc = acc << 5 | (unsigned)c;
        if ((bits += 5) >= 8) p[n++] = (unsigned char)(acc >> (bits -= 8));
    }
    if (n < 2 || bits >= 5 || (acc & ((1u << bits) - 1)) || (n -= 2, code_check((unsigned)s, version, p, n) != (unsigned)(p[n] << 8 | p[n + 1]))) return -1;
    brn_cfg_defaults(d, out);
    for (i = 0; i < n;) {
        unsigned gap, x;
        if (get_varint(p, n, &i, &gap) || get_varint(p, n, &i, &x)) return -1;
        if (gap >= (unsigned)(d->n - at) || x >= (unsigned)d->item[at + (int)gap].count) return -1;
        out[at += (int)gap] = (int)x;
    }
    memcpy(v, out, sizeof(out[0]) * (size_t)d->n);
    *seed = (unsigned)s;
    return 0;
}
