/* --dev object placer: the catalogue and the placements file (docs/DEV_PLACEMENTS.md). The models
   are loaded and drawn by pc/glue/placer_glue.c, edited in the F2 window (overlay.cpp). */
#include "placer.h"
#include "fileio.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PlacerState g_placer = { .sel = -1 };

/* Sources (rooms without enemies, so their texture lists follow the objects directly). The item box's
   body and the typewriter are pieces of the room model (each room has its own copy); the box's lid
   is an object record that opens. Item ids: as in the inventory (the F2 item list shows the names).
   The herbs are the potted plants as rooms show them: a herb pickup's item model is the plant with
   its pot (node 1 the plant, node 2 the pot), the same model in every room (only the picture differs
   by colour), with no object record beside it; no room has a mixed-herb pickup. Keys stay as they
   were (existing files keep loading). The blue herb planter is object id 774, the same model and
   picture in RM_6030, RM_7090, RM_9030 (and hidden in RM_9140); examined while poisoned it cures,
   without limit (docs/DEV_PLACEMENTS.md). For PLK_OBJ, `item` is the record's object id. */
const PlacerDef placer_defs[] = {
    { "item_box",     "Item Box",         1080, PLK_PIECE, { 50, -1 }, 4, 0 },
    { "typewriter",   "Typewriter",       1080, PLK_PIECE, { 35, 36, 43, 45, 47, 48, -1 }, -1, 0 },
    { "green_herb",   "Green Herb Pot",   1080, PLK_ITEM, { 6 }, -1, 21 },
    { "red_herb",     "Red Herb Pot",     3190, PLK_ITEM, { 3 }, -1, 22 },
    { "blue_herb",    "Blue Herb Pot",    3190, PLK_ITEM, { 5 }, -1, 23 },
    { "blue_herb_bed", "Blue Herb Planter", 7090, PLK_OBJ, { 9 }, -1, 774 },
    { "handgun_ammo", "Handgun Bullets",  1080, PLK_ITEM, { 5 }, -1, 12 },
    { "first_aid",    "First Aid Spray",  3040, PLK_ITEM, { 1 }, -1, 20 },
    { "ink_ribbon",   "Ink Ribbon",       1080, PLK_ITEM, { 3 }, -1, 31 },
    /* the co-op hub's props (docs/HUB.md 6.5): the palace office's desk (RM_1090 node 4 with its subtree: the computer,
       the papers, the pens and the chair behind it; front +z, 20 x 13 x 14), a row of four lockers of the training facility's
       locker room (RM_3050 node 34, the grey metal ones along its south wall; front +z, 20 x 18 x 6.4; its single locker,
       node 59, stands open and empty) */
    { "office_desk", "Office Desk",       1090, PLK_PIECE, { 4, -1 }, -1, 0 },
    { "locker",       "Lockers",          3050, PLK_PIECE, { 34, -1 }, -1, 0 },
};
#define NDEFS ((int)(sizeof(placer_defs) / sizeof(placer_defs[0])))

int placer_types(void) { return NDEFS; }
const char* placer_type_name(int t) { return t >= 0 && t < NDEFS ? placer_defs[t].name : "?"; }
const char* placer_type_key(int t) { return t >= 0 && t < NDEFS ? placer_defs[t].key : "?"; }
int placer_type_item(int t) { return t >= 0 && t < NDEFS && placer_defs[t].kind == PLK_ITEM ? placer_defs[t].item : 0; }
int placer_type_find(const char* key)
{
    for (int t = 0; t < NDEFS; t++) if (!strcmp(placer_defs[t].key, key)) return t;
    return -1;
}
const char* placer_type_source(int t, char* buf, int n)
{
    const PlacerDef* d;
    int k = 0;
    if (t < 0 || t >= NDEFS) return "";
    d = &placer_defs[t];
    if (d->kind != PLK_PIECE) k = snprintf(buf, n, "RM_%04d %s record %d", d->room, d->kind == PLK_OBJ ? "object" : "item", d->rec[0]);
    else {
        k = snprintf(buf, n, "RM_%04d room model node", d->room);
        for (int i = 0; i < 8 && d->rec[i] >= 0 && k < n; i++) k += snprintf(buf + k, n - k, "%s%d", i ? "," : " ", d->rec[i]);
    }
    if (d->kind == PLK_OBJ && d->item && k < n) k += snprintf(buf + k, n - k, " (id %d)", d->item);
    if (d->lid >= 0 && k < n) snprintf(buf + k, n - k, " + object record %d", d->lid);
    return buf;
}

/* ---------------------------------------------------------------- the file: one line per entry, key=value */
static float deg(int a) { return (float)((a & 0xFFFF) > 32767 ? (a & 0xFFFF) - 65536 : (a & 0xFFFF)) * 360.0f / 65536.0f; }

static int format_entry(char* b, int n, const Placement* p)
{
    char t[PL_TEXT];
    memcpy(t, p->text, PL_TEXT);
    placer_text_clean(t);
    return snprintf(b, n, "type=%s stage=%d room=%d case=%d player=%d x=%.2f y=%.2f z=%.2f ax=%d ay=%d az=%d "
                    "ax_deg=%.1f ay_deg=%.1f az_deg=%.1f floor=%d file=RM_%d%02d%d.RDX%s%s%s\n",
                    placer_type_key(p->type), p->stg, p->rom, p->rcase, p->ply, p->pos[0], p->pos[1], p->pos[2],
                    p->ang[0], p->ang[1], p->ang[2], deg(p->ang[0]), deg(p->ang[1]), deg(p->ang[2]), p->flr, p->stg, p->rom, p->rcase,
                    *t ? " text=\"" : "", t, *t ? "\"" : "");
}

void placer_text_clean(char* t)
{
    int i, k = 0, n = 0;
    for (i = 0; t[i] && i < PL_TEXT - 1; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c < 0x20 || c == 0x7F || c == '"') continue;
        if ((c & 0xC0) != 0x80 && n++ == PL_TEXT_LEN) break;   /* a letter's first byte */
        t[k++] = (char)c;
    }
    if (k) {   /* the last letter whole or not at all (the byte limit) */
        int j = k - 1;
        unsigned char c;
        while (j > 0 && ((unsigned char)t[j] & 0xC0) == 0x80) j--;
        c = (unsigned char)t[j];
        if (k - j < (c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1)) k = j;
    }
    t[k] = 0;
}

int placer_format(char* buf, int cap)
{
    int k = 0, t, i;
    char src[96];
#define PUT(...) do { if (k < cap) k += snprintf(buf + k, cap - k, __VA_ARGS__); } while (0)
    PUT("; recvx-enhanced-port dev placements, format 1 (docs/DEV_PLACEMENTS.md)\n");
    PUT("; one line per object: position in game units (y up), angles in game units (65536 = 360 degrees,\n");
    PUT("; njRotateXYZ order; ay 0 faces -z) and in degrees, floor = bhCheckFloorNum(y)\n");
    for (t = 0; t < NDEFS; t++) {
        PUT("; %-13s %s: %s", placer_type_key(t), placer_type_name(t), placer_type_source(t, src, sizeof(src)));
        if (placer_type_item(t)) PUT(", item %d", placer_type_item(t));
        if (g_placer.type_state[t] == 1)
            PUT(", extent x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f", g_placer.type_min[t][0], g_placer.type_max[t][0],
                g_placer.type_min[t][1], g_placer.type_max[t][1], g_placer.type_min[t][2], g_placer.type_max[t][2]);
        PUT("\n");
    }
    for (i = 0; i < PL_MAX; i++)
        if (g_placer.p[i].used && k < cap) k += format_entry(buf + k, cap - k, &g_placer.p[i]);
#undef PUT
    return k < cap ? k : cap - 1;
}

int placer_parse_line(const char* line, Placement* out)
{
    char key[16], val[48];
    const char* s = line;
    int n, have = 0;
    memset(out, 0, sizeof(*out));
    out->type = -1;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == ';' || *s == '#' || !*s) return 0;
    for (;;) {
        n = 0;
        if (sscanf(s, " %15[^= \t\r\n]=%n", key, &n) != 1 || !n) break;
        s += n;
        if (*s == '"') {   /* text="..." (spaces in it) */
            const char* e = strchr(s + 1, '"');
            int k = e ? (int)(e - s - 1) : 0;
            if (!e) break;
            if (!strcmp(key, "text")) {
                if (k >= PL_TEXT) k = PL_TEXT - 1;
                memcpy(out->text, s + 1, k);
                out->text[k] = 0;
                placer_text_clean(out->text);
            }
            s = e + 1;
            continue;
        }
        if (sscanf(s, "%47s%n", val, &n) != 1) break;
        s += n;
        if (!strcmp(key, "type")) out->type = placer_type_find(val);
        else if (!strcmp(key, "stage")) out->stg = atoi(val), have |= 1;
        else if (!strcmp(key, "room")) out->rom = atoi(val), have |= 2;
        else if (!strcmp(key, "case")) out->rcase = atoi(val);
        else if (!strcmp(key, "player")) out->ply = atoi(val);
        else if (!strcmp(key, "x")) out->pos[0] = (float)atof(val), have |= 4;
        else if (!strcmp(key, "y")) out->pos[1] = (float)atof(val);
        else if (!strcmp(key, "z")) out->pos[2] = (float)atof(val), have |= 8;
        else if (!strcmp(key, "ax")) out->ang[0] = atoi(val);
        else if (!strcmp(key, "ay")) out->ang[1] = atoi(val);
        else if (!strcmp(key, "az")) out->ang[2] = atoi(val);
        else if (!strcmp(key, "floor")) out->flr = atoi(val);
    }
    if (out->type < 0 || have != 15) return 0;
    out->used = 1;
    return 1;
}

int placer_load(const char* path)
{
    FILE* f = pc_fopen(path, "r");
    char line[512];
    int n = 0, i = 0;
    Placement p;
    if (!f) return -1;
    memset(g_placer.p, 0, sizeof(g_placer.p));
    while (fgets(line, sizeof(line), f) && i < PL_MAX)
        if (placer_parse_line(line, &p)) { g_placer.p[i++] = p; n++; }
    fclose(f);
    g_placer.sel = -1;
    return n;
}

static int fill(FILE* f, void* ud)
{
    char* buf = (char*)ud;
    return fputs(buf, f) < 0 ? -1 : 0;
}

int placer_save(const char* path)
{
    int cap = PL_MAX * 256 + 4096, r;
    char* buf = (char*)malloc(cap);
    if (!buf) return -1;
    placer_format(buf, cap);
    r = pc_save_file(path, "w", fill, buf);
    free(buf);
    return r;
}
