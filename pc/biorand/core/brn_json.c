/* Native BioRand: the JSON reader (brn_json.h). A recursive descent over the text with a depth limit; every node and
   string is its own malloc (a definition or config holds a few hundred). */
#include "brn_json.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char* p; const char* end; int line; char* err; size_t errn; int failed; } P;

static void fail(P* p, const char* why)
{
    if (!p->failed && p->err && p->errn) snprintf(p->err, p->errn, "line %d: %s", p->line, why);
    p->failed = 1;
}

/* white space and comments */
static void skip(P* p)
{
    while (p->p < p->end) {
        char c = *p->p;
        if (c == '\n') { p->line++; p->p++; }
        else if (c == ' ' || c == '\t' || c == '\r') p->p++;
        else if (c == '/' && p->p + 1 < p->end && p->p[1] == '/') { while (p->p < p->end && *p->p != '\n') p->p++; }
        else if (c == '/' && p->p + 1 < p->end && p->p[1] == '*') {
            p->p += 2;
            while (p->p + 1 < p->end && !(p->p[0] == '*' && p->p[1] == '/')) { if (*p->p == '\n') p->line++; p->p++; }
            if (p->p + 1 >= p->end) { fail(p, "unterminated comment"); p->p = p->end; return; }
            p->p += 2;
        } else break;
    }
}

static BjNode* node(P* p, int type)
{
    BjNode* n = calloc(1, sizeof(*n));
    if (!n) fail(p, "out of memory");
    else n->type = type;
    return n;
}

static int hex4(const char* s, unsigned* v)
{
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        *v = *v * 16 + (c >= '0' && c <= '9' ? (unsigned)(c - '0') : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10) : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10) : 99);
        if (*v > 0xFFFF) return -1;
    }
    return 0;
}
static size_t utf8(unsigned c, char* o)
{
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | (c >> 6 & 63)); o[2] = (char)(0x80 | (c & 63)); return 3; }
    o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | (c >> 12 & 63)); o[2] = (char)(0x80 | (c >> 6 & 63)); o[3] = (char)(0x80 | (c & 63));
    return 4;
}

/* a string literal at p->p (on its opening quote): the decoded text (never longer than the literal) */
static char* string(P* p)
{
    const char* s = ++p->p;
    char* out, *o;
    while (p->p < p->end && *p->p != '"' && *p->p != '\n') { if (*p->p == '\\' && p->p + 1 < p->end) p->p++; p->p++; }
    if (p->p >= p->end || *p->p != '"') { fail(p, "unterminated string"); return NULL; }
    out = o = malloc((size_t)(p->p - s) + 1);
    if (!out) { fail(p, "out of memory"); return NULL; }
    for (const char* q = s; q < p->p; q++) {
        unsigned c, lo;
        if ((unsigned char)*q < 0x20) { fail(p, "control character in a string"); free(out); return NULL; }
        if (*q != '\\') { *o++ = *q; continue; }
        switch (*++q) {
        case '"': *o++ = '"'; break;
        case '\\': *o++ = '\\'; break;
        case '/': *o++ = '/'; break;
        case 'b': *o++ = '\b'; break;
        case 'f': *o++ = '\f'; break;
        case 'n': *o++ = '\n'; break;
        case 'r': *o++ = '\r'; break;
        case 't': *o++ = '\t'; break;
        case 'u':
            if (p->p - q < 5 || hex4(q + 1, &c)) { fail(p, "bad \\u escape"); free(out); return NULL; }
            q += 4;
            if (c >= 0xD800 && c < 0xDC00 && p->p - q >= 7 && q[1] == '\\' && q[2] == 'u' && !hex4(q + 3, &lo) && lo >= 0xDC00 && lo < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                q += 6;
            } else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;   /* (a lone surrogate) */
            o += utf8(c, o);   /* (at most 4 bytes for the 6 or 12 read) */
            break;
        default: fail(p, "bad escape"); free(out); return NULL;
        }
    }
    *o = 0;
    p->p++;
    return out;
}

static BjNode* value(P* p, int depth);

static BjNode* list(P* p, int depth, int obj)
{
    BjNode* n = node(p, obj ? BJ_OBJ : BJ_ARR), **tail;
    char close = obj ? '}' : ']';
    if (!n) return NULL;
    tail = &n->kid;
    p->p++;
    for (;;) {
        char* key = NULL;
        BjNode* v;
        skip(p);
        if (p->p < p->end && *p->p == close) { p->p++; return n; }   /* (empty, or after a trailing comma) */
        if (obj) {
            if (p->p >= p->end || *p->p != '"') { fail(p, "a member name expected"); break; }
            if (!(key = string(p))) break;
            skip(p);
            if (p->p >= p->end || *p->p != ':') { free(key); fail(p, "':' expected"); break; }
            p->p++;
        }
        if (!(v = value(p, depth + 1))) { free(key); break; }
        v->key = key;
        *tail = v;
        tail = &v->next;
        n->n++;
        skip(p);
        if (p->p < p->end && *p->p == ',') { p->p++; continue; }
        if (p->p < p->end && *p->p == close) { p->p++; return n; }
        fail(p, obj ? "',' or '}' expected" : "',' or ']' expected");
        break;
    }
    bj_free(n);
    return NULL;
}

static int word(P* p, const char* w)
{
    size_t k = strlen(w);
    if ((size_t)(p->end - p->p) < k || memcmp(p->p, w, k)) return 0;
    p->p += k;
    return 1;
}

static BjNode* value(P* p, int depth)
{
    BjNode* n;
    skip(p);
    if (p->failed) return NULL;
    if (depth > 64) { fail(p, "nested too deep"); return NULL; }
    if (p->p >= p->end) { fail(p, "a value expected"); return NULL; }
    switch (*p->p) {
    case '{': return list(p, depth, 1);
    case '[': return list(p, depth, 0);
    case '"': {
        char* s = string(p);
        if (!s) return NULL;
        if (!(n = node(p, BJ_STR))) { free(s); return NULL; }
        n->s = s;
        return n;
    }
    }
    if (word(p, "true") || word(p, "false")) {
        if ((n = node(p, BJ_BOOL))) n->b = p->p[-1] == 'e' && p->p[-2] == 'u';
        return n;
    }
    if (word(p, "null")) return node(p, BJ_NULL);
    {   /* a number: -?digits(.digits)?([eE][+-]?digits)?, kept as text */
        const char* s = p->p;
        if (p->p < p->end && *p->p == '-') p->p++;
        if (p->p >= p->end || *p->p < '0' || *p->p > '9') { p->p = s; fail(p, "a value expected"); return NULL; }
        while (p->p < p->end && *p->p >= '0' && *p->p <= '9') p->p++;
        if (p->p < p->end && *p->p == '.') {
            p->p++;
            if (p->p >= p->end || *p->p < '0' || *p->p > '9') { fail(p, "a digit expected"); return NULL; }
            while (p->p < p->end && *p->p >= '0' && *p->p <= '9') p->p++;
        }
        if (p->p < p->end && (*p->p == 'e' || *p->p == 'E')) {
            p->p++;
            if (p->p < p->end && (*p->p == '+' || *p->p == '-')) p->p++;
            if (p->p >= p->end || *p->p < '0' || *p->p > '9') { fail(p, "a digit expected"); return NULL; }
            while (p->p < p->end && *p->p >= '0' && *p->p <= '9') p->p++;
        }
        if (!(n = node(p, BJ_NUM))) return NULL;
        if (!(n->s = malloc((size_t)(p->p - s) + 1))) { free(n); fail(p, "out of memory"); return NULL; }
        memcpy(n->s, s, (size_t)(p->p - s));
        n->s[p->p - s] = 0;
        return n;
    }
}

BjNode* bj_parse(const char* text, size_t len, char* err, size_t errn)
{
    P p = { text, text + len, 1, err, errn, 0 };
    BjNode* n;
    if (err && errn) err[0] = 0;
    if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) p.p += 3;   /* (a BOM) */
    n = value(&p, 0);
    skip(&p);
    if (n && p.p < p.end) { fail(&p, "text after the value"); bj_free(n); return NULL; }
    return n;
}

void bj_free(BjNode* n)
{
    while (n) {
        BjNode* next = n->next;
        bj_free(n->kid);
        free(n->s);
        free(n->key);
        free(n);
        n = next;
    }
}

const BjNode* bj_get(const BjNode* obj, const char* key)
{
    const BjNode* hit = NULL;
    if (!obj || obj->type != BJ_OBJ) return NULL;
    for (const BjNode* k = obj->kid; k; k = k->next) if (!strcmp(k->key, key)) hit = k;
    return hit;
}

const BjNode* bj_at(const BjNode* arr, int i)
{
    const BjNode* k;
    if (!arr || arr->type != BJ_ARR || i < 0) return NULL;
    for (k = arr->kid; k && i; k = k->next) i--;
    return k;
}

const char* bj_str(const BjNode* n) { return n && n->type == BJ_STR ? n->s : NULL; }

int bj_fixed(const BjNode* n, int scale, int* v)
{
    const char* s;
    long long whole = 0, frac = 0;
    int neg = 0, digits = 0, round = 0;
    if (!n || n->type != BJ_NUM || scale < 1) return -1;
    s = n->s;
    if (*s == '-') { neg = 1; s++; }
    for (; *s >= '0' && *s <= '9'; s++) { whole = whole * 10 + (*s - '0'); if (whole > 0x7FFFFFFF) return -1; }
    for (int k = scale; k > 1; k /= 10) digits++;
    if (*s == '.') {
        int i = 0;
        for (s++; *s >= '0' && *s <= '9'; s++, i++) {
            if (i < digits) frac = frac * 10 + (*s - '0');
            else if (i == digits) round = *s >= '5';
        }
        for (; i < digits; i++) frac *= 10;
    }
    if (*s) return -1;   /* (an exponent) */
    whole = whole * scale + frac + round;
    if (whole > 0x7FFFFFFF) return -1;
    *v = (int)(neg ? -whole : whole);
    return 0;
}

char* bj_fixed_text(int v, int scale, char* buf, size_t n)
{
    long long a = v < 0 ? -(long long)v : v;
    int digits = 0, k;
    char frac[12];
    for (k = scale; k > 1; k /= 10) digits++;
    if (scale < 1 || digits == 0 || a % scale == 0) { snprintf(buf, n, "%s%lld", v < 0 ? "-" : "", scale > 1 ? a / scale : a); return buf; }
    if (digits > 9) digits = 9;   /* (an int scale has at most 9) */
    {
        long long r = a % scale;
        for (k = digits - 1; k >= 0; k--, r /= 10) frac[k] = (char)('0' + r % 10);
        frac[digits] = 0;
    }
    for (k = digits; k > 1 && frac[k - 1] == '0'; k--) frac[k - 1] = 0;
    snprintf(buf, n, "%s%lld.%s", v < 0 ? "-" : "", a / scale, frac);
    return buf;
}

int bj_put_str(char* out, size_t cap, size_t* len, const char* s)
{
    size_t l = *len;
#define PUT(c) do { if (l + 1 >= cap) { out[*len] = 0; return -1; } out[l++] = (char)(c); } while (0)
    PUT('"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { PUT('\\'); PUT(c); }
        else if (c == '\n') { PUT('\\'); PUT('n'); }
        else if (c == '\t') { PUT('\\'); PUT('t'); }
        else if (c < 0x20) { static const char h[] = "0123456789abcdef"; PUT('\\'); PUT('u'); PUT('0'); PUT('0'); PUT(h[c >> 4]); PUT(h[c & 15]); }
        else PUT(c);
    }
    PUT('"');
#undef PUT
    out[l] = 0;
    *len = l;
    return 0;
}
