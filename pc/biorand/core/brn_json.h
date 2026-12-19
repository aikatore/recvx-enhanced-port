/* Native BioRand (docs/BIORAND_INGAME.md "Native BioRand"): a small JSON reader and the writer's string
   escaping. Plain C99, no float or double anywhere: a number stays the text it was written as, and the caller reads
   it into fixed point (bj_fixed), so a value parses the same on every platform. The reader tolerates what a user's
   config may hold (a UTF-8 BOM, // and block comments, trailing commas); the files in the repo are strict JSON.
   One tree per parse, freed with bj_free; object members keep their order (and duplicates: bj_get finds the last). */
#ifndef BRN_JSON_H
#define BRN_JSON_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { BJ_NULL, BJ_BOOL, BJ_NUM, BJ_STR, BJ_ARR, BJ_OBJ };
typedef struct BjNode {
    int type;
    int b;                    /* BJ_BOOL */
    char* s;                  /* BJ_STR: the decoded UTF-8 text; BJ_NUM: the number's text as written */
    char* key;                /* a member of an object: its name */
    struct BjNode* kid;       /* BJ_ARR, BJ_OBJ: the first element */
    struct BjNode* next;      /* the next element of its parent */
    int n;                    /* BJ_ARR, BJ_OBJ: the element count */
} BjNode;

/* NULL and err (a line and the reason) on a malformed text; nesting deeper than 64 is refused */
BjNode* bj_parse(const char* text, size_t len, char* err, size_t errn);
void bj_free(BjNode* n);
const BjNode* bj_get(const BjNode* obj, const char* key);   /* an object's member, NULL none (or obj no object) */
const BjNode* bj_at(const BjNode* arr, int i);              /* an array's element i, NULL none */
const char* bj_str(const BjNode* n);                        /* a string's text, NULL for anything else */
/* a number's text as value * scale (scale a power of ten, at most 10000), rounded half away from zero: "0.25" at
   10000 is 2500, "-1.5" at 1 is -2. 0 and *v set, or -1 (no number, an exponent, out of int range) */
int bj_fixed(const BjNode* n, int scale, int* v);
/* the text of a fixed-point value: 2500 at 10000 is "0.25", 6000 "0.6", 10000 "1"; returns buf */
char* bj_fixed_text(int v, int scale, char* buf, size_t n);
/* s as a JSON string literal (quotes, \" \\ and control characters escaped; UTF-8 kept) appended at out[*len];
   0, or -1 when cap is too small (out stays terminated) */
int bj_put_str(char* out, size_t cap, size_t* len, const char* s);

#ifdef __cplusplus
}
#endif
#endif
