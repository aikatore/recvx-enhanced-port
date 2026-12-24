/* BioRand's spoiler log, read (spoiler.h). The lines (BioRand 3.3, ItemRandomiser.cs, DoorRandomiser.cs,
   EnemyRandomiser.cs; indented with spaces):
     BioRand 3.3.2 (7955765)                     Seed: R840-...   Player: 0 Claire   Scenario: A
     Creating segment from 1000 to 6000:         (door randomizer: a segment; its rooms are the Connected lines')
       Connected 40C0:1 [EmblemCard] to 5020:2 (locked #129)    ([...]: the keys that door asks for; a door each way,
                                                                 SpDoor: B's "(locked": opens from A's side,
                                                                 "(always)": no way back)
     4011:1 -> null                              (the dead ends after the segments: no segment of their own)
     Placing key item (EmblemCard x1) in A160:6  (the original is not in the log: BioRand's rdt.json has it)
     ------------ checkpoint ------------        (the key items' next part)
     Replaced 8170:7 [BlueHerb x1] with 8170:7 [M1P x1]
     Swapped 8170:7 [BlueHerb x1] with 3020:4 [M1P x1]    (shuffled: the spot is the first)
     8170:7 [M1P x1] placed at 8171:7            (a linked spot: the same item)
     Adding CombatKnife x1                       (the start inventory, under "Randomizing Inventory")
     1010 shall have Zombie / Randomizing room 1010 with enemy: Zombie
   Anything else is skipped, so a newer BioRand's extra lines do no harm. */
#include "spoiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spoiler_data.inc"

int spoiler_item_id(const char* name)
{
    for (int i = 0; i < (int)(sizeof(br_names) / sizeof(br_names[0])); i++)
        if (br_names[i][0] && !strcmp(br_names[i], name)) return i;
    return -1;
}

const char* spoiler_item_name(int id) { return id >= 0 && id < (int)(sizeof(br_names) / sizeof(br_names[0])) ? br_names[id] : ""; }

int spoiler_room_stage(unsigned short c) { return (c >> 12) - 1; }
int spoiler_room_room(unsigned short c) { return c >> 4 & 0xFF; }
int spoiler_room_variant(unsigned short c) { return c & 0xF; }

static int hexd(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* "A1A0" at s (4 hex digits, not followed by one): the code, -1 */
static int code_at(const char* s)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        int d = hexd(s[i]);
        if (d < 0) return -1;
        v = v << 4 | d;
    }
    return hexd(s[4]) >= 0 || v < 0x1000 ? -1 : v;
}

/* "A160:6" at *p: room and spot, *p past it; 0 not one */
static int spot_at(const char** p, int* room, int* spot)
{
    const char* s = *p;
    char* e;
    long n;
    if ((*room = code_at(s)) < 0 || s[4] != ':' || s[5] < '0' || s[5] > '9') return 0;
    n = strtol(s + 5, &e, 10);
    if (n > 255) return 0;
    *spot = (int)n;
    *p = e;
    return 1;
}

/* "Name x12" up to the closing c: name, count; *p past c; 0 not one */
static int item_at(const char** p, char c, char* name, int* n)
{
    const char *s = *p, *end = strchr(s, c), *x;
    if (!end) return 0;
    for (x = end; x > s && x[-1] != 'x'; x--) {}
    if (x <= s + 1 || x[-2] != ' ') return 0;
    snprintf(name, SP_NAME, "%.*s", (int)(x - 2 - s), s);
    *n = atoi(x);
    *p = end + 1;
    return 1;
}

static int find_item(Spoiler* sp, int room, int spot)
{
    for (int i = 0; i < sp->nitem; i++)
        if (sp->item[i].room == room && sp->item[i].spot == spot) return i;
    return -1;
}

static int orig(int room, int spot, int* n)
{
    for (int i = 0; i < (int)(sizeof(br_orig) / sizeof(br_orig[0])); i++)
        if (br_orig[i].room == room && br_orig[i].id == spot) { *n = br_orig[i].amount; return br_orig[i].type; }
    return -1;
}

/* the spot's entry (made: its original from the log's [..] or else rdt.json's) and its new item */
static SpItem* put(Spoiler* sp, int room, int spot, const char* old_name, int old_n, const char* new_name, int new_n)
{
    int i = find_item(sp, room, spot);
    SpItem* it;
    if (i < 0) {
        if (sp->nitem >= SP_ITEMS) { sp->truncated = 1; return NULL; }
        it = &sp->item[i = sp->nitem++];
        memset(it, 0, sizeof(*it));
        it->room = (unsigned short)room;
        it->spot = (unsigned char)spot;
        it->part = -1;
        if (old_name) {
            snprintf(it->old_name, SP_NAME, "%s", old_name);
            it->old_id = (short)spoiler_item_id(old_name);
            it->old_n = (unsigned short)old_n;
        } else {
            int n = 0, id = orig(room, spot, &n);
            it->old_id = (short)id;
            it->old_n = (unsigned short)n;
            snprintf(it->old_name, SP_NAME, "%s", spoiler_item_name(id));
        }
    }
    it = &sp->item[i];
    snprintf(it->new_name, SP_NAME, "%s", new_name);
    it->new_id = (short)spoiler_item_id(new_name);
    it->new_n = (unsigned short)new_n;
    return it;
}

static SpRoom* room_of(Spoiler* sp, int code)
{
    for (int i = 0; i < sp->nroom; i++)
        if (sp->room[i].code == code) return &sp->room[i];
    if (sp->nroom >= SP_ROOMS) { sp->truncated = 1; return NULL; }
    memset(&sp->room[sp->nroom], 0, sizeof(sp->room[0]));
    sp->room[sp->nroom].code = (unsigned short)code;
    sp->room[sp->nroom].seg = -1;
    return &sp->room[sp->nroom++];
}

/* a room of segment s (the Connected lines): its first segment, but a segment's start room is that segment's
   (it ends the one before, as its last door's target) */
static void seg_room(Spoiler* sp, int code, int s)
{
    SpRoom* r = room_of(sp, code);
    if (r && (r->seg < 0 || sp->seg[s].from == code)) r->seg = (signed char)s;
}

/* the item names of "A, B, C" (list up to end) into need (each once, max) */
static void need_list(short* need, int* n, int max, const char* list, const char* end)
{
    char nm[SP_NAME];
    while (list < end) {
        const char* c = memchr(list, ',', (size_t)(end - list));
        int id, k;
        if (!c) c = end;
        while (*list == ' ') list++;
        snprintf(nm, sizeof(nm), "%.*s", (int)(c - list), list);
        id = spoiler_item_id(nm);
        for (k = 0; k < *n && need[k] != id; k++) {}
        if (id >= 0 && k == *n && *n < max) need[(*n)++] = (short)id;
        list = c + 1;
    }
}
static void need(SpSeg* g, const char* list, const char* end) { need_list(g->need, &g->nneed, SP_NEED, list, end); }

/* a door from room from (its id door) to room to (arriving at entr), of segment seg; s: its side of the line, "[keys]" */
static SpDoor* add_door(Spoiler* sp, int from, int door, int to, int entr, int seg, const char* s)
{
    const char *k = strchr(s, '['), *ke = k ? strchr(k, ']') : NULL;
    int n = 0;
    SpDoor* d;
    if (sp->ndoor >= SP_DOORS) { sp->truncated = 1; return NULL; }
    d = &sp->door[sp->ndoor++];
    memset(d, 0, sizeof(*d));
    d->from = (unsigned short)from;
    d->to = (unsigned short)to;
    d->door = (unsigned char)door;
    d->entr = (unsigned char)entr;
    d->seg = (signed char)seg;
    if (ke) need_list(d->need, &n, SP_DNEED, k + 1, ke);
    d->nneed = (unsigned char)n;
    room_of(sp, from);
    room_of(sp, to);
    return d;
}

static int by_spot(const void* a, const void* b)
{
    const SpItem *x = a, *y = b;
    return x->room != y->room ? x->room - y->room : x->spot - y->spot;
}
static int by_code(const void* a, const void* b) { return ((const SpRoom*)a)->code - ((const SpRoom*)b)->code; }

int spoiler_parse(const char* text, size_t n, Spoiler* sp)
{
    const char *p = text, *end = text + n;
    int seg = -1, inv = 0, part = 0, first = 1;
    char line[512], a[SP_NAME], b[SP_NAME];
    memset(sp, 0, sizeof(*sp));
    for (; p < end; first = 0) {
        const char *e = memchr(p, '\n', (size_t)(end - p)), *l;
        int room, spot, room2, spot2, na, nb;
        if (!e) e = end;
        snprintf(line, sizeof(line), "%.*s", (int)(e - p), p);   /* (a longer line is cut: none of ours is) */
        p = e + 1;
        line[strcspn(line, "\r")] = 0;
        l = line + strspn(line, " \t");
        if (first) {
            if (!strncmp(l, "\xEF\xBB\xBF", 3)) l += 3;   /* (a BOM) */
            if (strncmp(l, "BioRand ", 8)) return -1;
            snprintf(sp->version, sizeof(sp->version), "%s", l + 8);
            continue;
        }
        if (!strncmp(l, "Seed: ", 6)) snprintf(sp->seed, sizeof(sp->seed), "%s", l + 6);
        else if (!strncmp(l, "Player: ", 8)) snprintf(sp->player, sizeof(sp->player), "%s", l + 8 + strspn(l + 8, "0123456789 "));
        else if (!strncmp(l, "Scenario: ", 10)) snprintf(sp->scenario, sizeof(sp->scenario), "%s", l + 10);
        else if (!strncmp(l, "Creating segment from ", 22)) {
            int f = code_at(l + 22), t = strlen(l) > 30 ? code_at(l + 30) : -1;
            if (sp->nseg >= SP_SEGS || f < 0) { seg = -1; sp->truncated |= sp->nseg >= SP_SEGS; continue; }
            seg = sp->nseg++;
            sp->seg[seg].from = (unsigned short)f;
            sp->seg[seg].to = (unsigned short)(t < 0 ? 0 : t);
        } else if (!strncmp(l, "Connected ", 10)) {
            const char *q = l + 10, *k, *ke, *to;
            char as[256];
            SpDoor* d;
            if (!spot_at(&q, &room, &spot)) continue;
            to = strstr(q, " to ");
            if (seg >= 0 && (k = strchr(q, '[')) && (ke = strchr(k, ']')) && (!to || k < to)) need(&sp->seg[seg], k + 1, ke);
            if (!to) continue;
            snprintf(as, sizeof(as), "%.*s", (int)(to - q), q);   /* (A's side: its keys, a lock) */
            q = to + 4;
            if (!spot_at(&q, &room2, &spot2)) continue;
            /* a door to itself: BioRand's lock of a door it left unconnected (the dead ends after "-> null"); the
               game has no such lock, the door leads back into its room: shown, no way anywhere */
            if (room == room2 && spot == spot2) {
                if ((d = add_door(sp, room, spot, room, spot, -1, as))) d->flags |= SPD_SELF;
                continue;
            }
            if (seg < 0) continue;
            seg_room(sp, room, seg);
            seg_room(sp, room2, seg);
            /* the doors: A's to B, and B's back to A unless B's side is locked for good ("(always)"); B's side
               "(locked #N)": it opens from A's side first */
            if (!strstr(as, "(always)")) add_door(sp, room, spot, room2, spot2, seg, as);
            if (!strstr(q, "(always)") && (d = add_door(sp, room2, spot2, room, spot, seg, q)) && strstr(q, "(locked")) d->flags |= SPD_OTHER_SIDE;
        } else if (strstr(l, " -> null")) seg = -1;
        else if (!strncmp(l, "Randomizing Inventory", 21)) inv = 1;
        else if (!strncmp(l, "Randomizing enemies", 19) || !strncmp(l, "Randomizing Items", 17)) inv = 0;
        else if (inv && !strncmp(l, "Adding ", 7)) {
            const char* q = l + 7;
            char nm[SP_NAME];
            int c;
            if (sp->ninv >= SP_INV) { sp->truncated = 1; continue; }
            if (sscanf(q, "%27s x%d", nm, &c) != 2) continue;
            snprintf(sp->inv[sp->ninv].name, SP_NAME, "%s", nm);
            sp->inv[sp->ninv].id = (short)spoiler_item_id(nm);
            sp->inv[sp->ninv].n = (unsigned short)c;
            sp->ninv++;
        } else if (!strncmp(l, "Placing key item (", 18)) {
            const char* q = l + 18;
            SpItem* it;
            if (!item_at(&q, ')', b, &nb) || strncmp(q, " in ", 4)) continue;
            q += 4;
            if (!spot_at(&q, &room, &spot) || !(it = put(sp, room, spot, NULL, 0, b, nb))) continue;
            it->key = 1;
            it->part = (signed char)(part < 127 ? part : 127);
            if (sp->parts < part + 1) sp->parts = part + 1;
        } else if (strstr(l, "--- checkpoint ---")) part++;
        else if (!strncmp(l, "Replaced ", 9) || !strncmp(l, "Swapped ", 8)) {
            const char* q = l + (l[0] == 'R' ? 9 : 8);
            if (!spot_at(&q, &room, &spot) || strncmp(q, " [", 2)) continue;
            q += 2;
            if (!item_at(&q, ']', a, &na) || strncmp(q, " with ", 6)) continue;
            q += 6;
            if (!spot_at(&q, &room2, &spot2) || strncmp(q, " [", 2)) continue;
            q += 2;
            if (!item_at(&q, ']', b, &nb)) continue;
            put(sp, room, spot, a, na, b, nb);
        } else if (spot_at(&l, &room, &spot) && !strncmp(l, " [", 2)) {   /* linked: "8170:7 [M1P x1] placed at 8171:7" */
            const char* q = l + 2;
            SpItem *it, *src;
            int si;
            if (!item_at(&q, ']', b, &nb) || strncmp(q, " placed at ", 11)) continue;
            q += 11;
            if (!spot_at(&q, &room2, &spot2) || !(it = put(sp, room2, spot2, NULL, 0, b, nb))) continue;
            if ((si = find_item(sp, room, spot)) >= 0 && (src = &sp->item[si]) != it) { it->key = src->key; it->part = src->part; }
        } else {
            int c = code_at(l);
            SpRoom* r;
            const char* q;
            if (c >= 0 && !strncmp(l + 4, " shall have ", 12)) q = l + 16;
            else if (!strncmp(l, "Randomizing room ", 17) && (c = code_at(l + 17)) >= 0 && !strncmp(l + 21, " with enemy: ", 13)) q = l + 34;
            else continue;
            if ((r = room_of(sp, c))) snprintf(r->enemy, SP_NAME, "%s", q);
        }
    }
    if (first) return -1;   /* (empty) */
    for (int i = 0; i < sp->nitem; i++) room_of(sp, sp->item[i].room);
    qsort(sp->item, (size_t)sp->nitem, sizeof(sp->item[0]), by_spot);
    qsort(sp->room, (size_t)sp->nroom, sizeof(sp->room[0]), by_code);
    return 0;
}

const SpRoom* spoiler_room(const Spoiler* sp, unsigned short code)
{
    int lo = 0, hi = sp->nroom - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (sp->room[m].code == code) return &sp->room[m];
        if (sp->room[m].code < code) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}

int spoiler_has_doors(const Spoiler* sp) { return sp->nseg > 0; }

static int room_idx(const Spoiler* sp, unsigned short code)
{
    const SpRoom* r = spoiler_room(sp, code);
    return r ? (int)(r - sp->room) : -1;
}

/* ---------------------------------------------------------------- the door map's layout (spoiler.h) */
static int node_of(SpLayout* l, int r, int g)   /* room r's node in group g, made when new; -1 */
{
    int i;
    if (r < 0) return -1;
    for (i = 0; i < l->n; i++) if (l->room[i] == r && l->grp[i] == g) return i;
    if (i >= SP_NODES) return -1;   /* (a log naming its rooms in more segments than BioRand's one, or two for an end room) */
    l->room[i] = (short)r; l->grp[i] = (signed char)g; l->n++;
    return i;
}

static int other_end(const SpLayout* l, int d, int i)   /* the node at door d's other end from node i, -1 */
{
    return l->dn[d][0] == i ? l->dn[d][1] : l->dn[d][1] == i ? l->dn[d][0] : -1;
}

void spoiler_layout(const Spoiler* sp, SpLayout* l)
{
    enum { PX = SP_NODE_W + SP_GAP_X, PY = SP_NODE_H + SP_GAP_Y };
    int col[SP_NODES], pos[SP_NODES], q[SP_NODES], m[SP_NODES], gw[SP_SEGS + 1], gh[SP_SEGS + 1];
    float key[SP_NODES];
    int n, i, j, k, d, g, area = 0, maxw = 0, rowmax, sx = 0, sy = 0, rowh = 0;
    memset(l, 0, sizeof(*l));
    /* the nodes: a door's two rooms in its segment (so a segment's end room is in it and, as its start, in the next);
       a room whose doors all lead back into it (after the segments) in its segment, else in the rooms of none */
    for (d = 0; d < sp->ndoor; d++) {
        const SpDoor* e = &sp->door[d];
        l->dn[d][0] = l->dn[d][1] = -1;
        if (e->flags & SPD_SELF || e->seg < 0 || e->seg >= sp->nseg) continue;
        l->dn[d][0] = (short)node_of(l, room_idx(sp, e->from), e->seg);
        l->dn[d][1] = (short)node_of(l, room_idx(sp, e->to), e->seg);
    }
    for (d = 0; d < sp->ndoor; d++)
        if ((i = room_idx(sp, sp->door[d].from)) >= 0) {
            for (j = 0; j < l->n && l->room[j] != i; j++) {}
            if (j == l->n) node_of(l, i, sp->room[i].seg >= 0 && sp->room[i].seg < sp->nseg ? sp->room[i].seg : sp->nseg);
        }
    n = l->n;
    for (i = 0; i < n; i++) col[i] = -1;
    for (g = 0; g <= sp->nseg; g++) {
        int nq = 0, ncol = 0, c, s, *b = l->box[g];
        for (;;) {   /* the columns, breadth first from the segment's start room; a node not reached starts the next ones */
            int st = -1, h = nq;
            for (i = 0; !nq && g < sp->nseg && i < n && st < 0; i++) if (l->grp[i] == g && sp->room[l->room[i]].code == sp->seg[g].from) st = i;
            for (i = 0; i < n && st < 0; i++) if (l->grp[i] == g && col[i] < 0) st = i;
            if (st < 0) break;
            col[st] = ncol; q[nq++] = st;
            while (h < nq)
                for (i = q[h++], d = 0; d < sp->ndoor; d++)
                    if ((j = other_end(l, d, i)) >= 0 && col[j] < 0) { col[j] = col[i] + 1; q[nq++] = j; }
            for (i = 0; i < nq; i++) if (col[q[i]] >= ncol) ncol = col[q[i]] + 1;
        }
        for (c = 0; c < ncol; c++) for (i = k = 0; i < nq; i++) if (col[q[i]] == c) pos[q[i]] = k++;
        for (s = 0; s < 6; s++) {   /* each column ordered by its neighbours' places in the column before (then after, back) */
            int dir = s & 1 ? -1 : 1;
            for (c = dir > 0 ? 1 : ncol - 2; c >= 0 && c < ncol; c += dir) {
                for (i = k = 0; i < nq; i++) {
                    int r = q[i], cnt = 0;
                    float sum = 0;
                    if (col[r] != c) continue;
                    for (d = 0; d < sp->ndoor; d++)
                        if ((j = other_end(l, d, r)) >= 0 && col[j] == c - dir) { sum += (float)pos[j]; cnt++; }
                    key[r] = cnt ? sum / (float)cnt : (float)pos[r];
                    m[k++] = r;
                }
                for (i = 1; i < k; i++) {   /* (insertion sort: by key, then the place it had) */
                    int t = m[i], a = i;
                    for (; a > 0 && (key[m[a - 1]] > key[t] || (key[m[a - 1]] == key[t] && pos[m[a - 1]] > pos[t])); a--) m[a] = m[a - 1];
                    m[a] = t;
                }
                for (i = 0; i < k; i++) pos[m[i]] = i;
            }
        }
        b[0] = b[1] = 0x7FFFFFFF; b[2] = b[3] = -0x7FFFFFFF;
        for (i = 0; i < nq; i++) {   /* each column centred on the group's middle */
            int r = q[i], cnt = 0;
            for (j = 0; j < nq; j++) cnt += col[q[j]] == col[r];
            l->x[r] = col[r] * PX;
            l->y[r] = pos[r] * PY - (cnt - 1) * PY / 2;
            if (l->x[r] < b[0]) b[0] = l->x[r];
            if (l->y[r] < b[1]) b[1] = l->y[r];
            if (l->x[r] + SP_NODE_W > b[2]) b[2] = l->x[r] + SP_NODE_W;
            if (l->y[r] + SP_NODE_H > b[3]) b[3] = l->y[r] + SP_NODE_H;
        }
        if (!nq) { b[0] = 1; b[2] = 0; continue; }
        gw[g] = b[2] - b[0]; gh[g] = b[3] - b[1];
        area += (gw[g] + SP_GROUP_GAP) * (gh[g] + SP_GROUP_GAP);
        if (gw[g] > maxw) maxw = gw[g];
    }
    for (rowmax = 1; rowmax * rowmax < 2 * area; rowmax++) {}   /* the rows: about twice as wide as the map is high */
    if (rowmax < maxw) rowmax = maxw;
    for (g = 0; g <= sp->nseg; g++) {   /* the groups in order, left to right, a new row when one is full */
        int* b = l->box[g], dx, dy;
        if (b[0] > b[2]) continue;
        if (sx && sx + gw[g] > rowmax) { sx = 0; sy += rowh + SP_GROUP_GAP; rowh = 0; }
        dx = sx - b[0]; dy = sy - b[1];
        for (i = 0; i < n; i++) if (l->grp[i] == g) { l->x[i] += dx; l->y[i] += dy; }
        b[0] += dx; b[2] += dx; b[1] += dy; b[3] += dy;
        sx += gw[g] + SP_GROUP_GAP;
        if (gh[g] > rowh) rowh = gh[g];
        if (b[2] > l->w) l->w = b[2];
        if (b[3] > l->h) l->h = b[3];
    }
    for (g = sp->nseg + 1; g <= SP_SEGS; g++) l->box[g][0] = 1;   /* (none) */
}

/* breadth first over the rooms: via[] the door that reached each first; a second pass with the ways back that open
   from the other side (the first may not find one without them) */
int spoiler_route(const Spoiler* sp, unsigned short a, unsigned short b, short* path, int max)
{
    short via[SP_ROOMS];
    int q[SP_ROOMS], ia = room_idx(sp, a), ib = room_idx(sp, b), pass, i, n;
    if (ia < 0 || ib < 0) return -1;
    if (ia == ib) return 0;
    for (pass = 0; pass < 2; pass++) {
        int h = 0, t = 0;
        for (i = 0; i < sp->nroom; i++) via[i] = -2;
        via[ia] = -1;
        q[t++] = ia;
        while (h < t && via[ib] == -2) {
            int r = q[h++];
            for (int d = 0; d < sp->ndoor; d++) {
                const SpDoor* e = &sp->door[d];
                int j;
                if (e->from != sp->room[r].code || (e->flags & SPD_SELF) || (!pass && (e->flags & SPD_OTHER_SIDE)) || (j = room_idx(sp, e->to)) < 0 || via[j] != -2) continue;
                via[j] = (short)d;
                q[t++] = j;
            }
        }
        if (via[ib] == -2) continue;
        for (n = 0, i = ib; via[i] >= 0; i = room_idx(sp, sp->door[via[i]].from)) n++;
        if (n > max) return -1;
        for (i = ib, t = n; via[i] >= 0; i = room_idx(sp, sp->door[via[i]].from)) path[--t] = via[i];
        return n;
    }
    return -1;
}
