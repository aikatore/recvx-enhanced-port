/* 64-bit: the disc's formats with pointer fields converted on load into the native structs (docs/ARCHITECTURE.md
 * "64-bit: pointers in the game's data"; the 32-bit layouts: pc_disc32.h). The 32-bit build relocates them in place
 * (binfunc.c, room.c bhSetRoom) and compiles none of this.
 *
 * Ninja models, texture lists and motions (bhMlbBinRealize, bhMnbBinRealize: every disc and import path goes through
 * them): the objects, models, meshsets, texture list and names, and the motion's key pointers become one native block
 * (conv_take); the data they point to (vertex and polygon chunks, keys, names) stays where it is. A block lives as long
 * as the bytes it was made from: a later realize whose source overlaps them frees it, or, made from the same address
 * with the same size (the same file read there again), writes over it, so pointers into it stay valid as the
 * relocated bytes did. The room header's cut table
 * becomes a native one in a buffer kept from room to room; its light and event camera tables are read in place (their
 * pointer fields are never used and keep the disc's 32 bits: types.h LGT_WORK, CAM_KEYF_WORK). */
#include "../../decomp/include/ps2/veronica/prog/types.h"
#include "../../decomp/include/ps2/veronica/prog/binfunc.h"
#include "pc_disc32.h"
#include <stdlib.h>
#include <string.h>

#ifndef PC_ILP32
void host_log(const char* fmt, ...);
void host_fatal(const char* fmt, ...);

/* ---------------------------------------------------------------- the blocks */
typedef struct { const unsigned char *lo, *hi; void* blk; size_t len; } Conv;
static Conv* conv;
static int nconv, capconv;
static size_t conv_bytes;   /* all blocks (a sanity bound, logged once over 256 MB) */

static void conv_free(int i)
{
    pc_slot_clear(conv[i].blk, conv[i].len);   /* (the texture names' texaddr cells) */
    free(conv[i].blk);
    conv_bytes -= conv[i].len;
    conv[i] = conv[--nconv];
}

/* a zeroed native block of len bytes for what was read from [lo, hi) */
static void* conv_take(const void* lo, const void* hi, size_t len)
{
    const unsigned char *l = lo, *h = hi;
    void* blk = NULL;
    for (int i = 0; i < nconv; )
        if (conv[i].lo < h && l < conv[i].hi) {
            if (!blk && conv[i].lo == l && conv[i].len == len) {   /* the same again: in place */
                blk = conv[i].blk;
                conv[i].hi = h;
                pc_slot_clear(blk, len);
                memset(blk, 0, len);
                i++;
            } else conv_free(i);
        } else i++;
    if (blk) return blk;
    if (!(blk = calloc(1, len ? len : 1))) host_fatal("Out of memory (models).");
    pc_slot_clear(blk, len);
    if (nconv == capconv && !(conv = realloc(conv, (capconv = capconv ? 2 * capconv : 256) * sizeof(*conv))))
        host_fatal("Out of memory (models).");
    conv[nconv++] = (Conv){ l, h, blk, len };
    if ((conv_bytes += len) > (256u << 20)) {
        static int said;
        if (!said++) host_log("disc64: %u MB of converted models\n", (unsigned)(conv_bytes >> 20));
    }
    return blk;
}

#define DOFF(o, base) ((uint32_t)(o) == 0xFFFFFFFFu ? NULL : (void*)((unsigned char*)(base) + (uint32_t)(o)))
#define HI(p, n) do { const unsigned char* e_ = (const unsigned char*)(p) + (n); if (e_ > hi) hi = e_; } while (0)

/* ---------------------------------------------------------------- MLB (binfunc.c bhMlbBinRealize) */
int bhMlbBinRealize(void* bin_datP, ML_WORK* mlwP)
{
    unsigned char* hed = bin_datP;
    unsigned int status = ((char*)bin_datP)[3];   /* (sign-extended as the original) */
    unsigned int obj_num = ((unsigned short*)bin_datP)[3];
    int tex_off = ((int*)bin_datP)[2], obj_off = ((int*)bin_datP)[3];
    unsigned char* dat = hed + ((unsigned short*)bin_datP)[2];
    const unsigned char* hi = dat;
    const NJS_CNK_OBJECT32* so = NULL;
    const NJS_TEXLIST32* stl = NULL;
    uint32_t* mo = NULL;   /* the distinct models' offsets, in object order */
    unsigned int nmo = 0, nms = 0, ntex = 0, i, k;
    size_t at, len, o_mdl, o_ms, o_tl, o_tn, msz = (status & 0x80) ? sizeof(NJS_CNK_MODEL) : sizeof(NJS_MODEL);
    unsigned char* blk;

    mlwP->flg = 0;
    mlwP->obj_num = 0;
    mlwP->datP = bin_datP;
    mlwP->objP = NULL;
    mlwP->texP = NULL;
    mlwP->owP = NULL;
    HI(hed, 16);
    if (obj_off != -1) {
        so = (const NJS_CNK_OBJECT32*)(dat + obj_off);
        HI(so, (size_t)obj_num * sizeof(*so));
        if (obj_num && !(mo = malloc(obj_num * sizeof(*mo)))) host_fatal("Out of memory (models).");
        for (i = 0; i < obj_num; i++) {
            if (so[i].model == 0xFFFFFFFFu) continue;
            for (k = 0; k < nmo && mo[k] != so[i].model; k++);
            if (k < nmo) continue;
            mo[nmo++] = so[i].model;
            if (status & 0x80) HI(dat + so[i].model, sizeof(NJS_CNK_MODEL32));
            else {
                const NJS_MODEL32* m = (const NJS_MODEL32*)(dat + so[i].model);
                HI(m, sizeof(*m));
                if (m->meshsets != 0xFFFFFFFFu) { nms += m->nbMeshset; HI(dat + m->meshsets, m->nbMeshset * sizeof(NJS_MESHSET32)); }
            }
        }
    }
    if (tex_off != -1) {
        stl = (const NJS_TEXLIST32*)(dat + tex_off);
        HI(stl, sizeof(*stl));
        ntex = stl->nbTexture;
        HI(dat + stl->textures, (size_t)ntex * sizeof(NJS_TEXNAME32));
    }
    at = (size_t)obj_num * sizeof(NJS_CNK_OBJECT);
    o_mdl = at; at += nmo * msz;
    o_ms = at;  at += nms * sizeof(NJS_MESHSET);
    o_tl = at;  at += stl ? sizeof(NJS_TEXLIST) : 0;
    o_tn = at;  at += (size_t)ntex * sizeof(NJS_TEXNAME);
    len = at;
    blk = conv_take(hed, hi, len);

    if (so) {
        NJS_CNK_OBJECT* obj = (NJS_CNK_OBJECT*)blk;
        NJS_MESHSET* ms = (NJS_MESHSET*)(blk + o_ms);
        mlwP->flg = status;
        mlwP->obj_num = obj_num;
        mlwP->objP = obj;
        for (k = 0; k < nmo; k++) {   /* the models (bhCnkBinRealize, bhBscBinRealize) */
            void* nm = blk + o_mdl + k * msz;
            if (status & 0x80) {
                const NJS_CNK_MODEL32* s = (const NJS_CNK_MODEL32*)(dat + mo[k]);
                NJS_CNK_MODEL* d = nm;
                memcpy(&d->center, s->center, sizeof(d->center) + sizeof(d->r));
                if (s->r < 0) {
                    d->r = -s->r;
                    d->vlist = s->vlist == 0xFFFFFFFFu ? (Sint32*)(intptr_t)-1 : (Sint32*)(dat + s->vlist);
                    d->plist = s->plist == 0xFFFFFFFFu ? (Sint16*)(intptr_t)-1 : (Sint16*)(dat + s->plist);
                } else {   /* (the original: relocated already) */
                    d->vlist = (Sint32*)(uintptr_t)s->vlist;
                    d->plist = (Sint16*)(uintptr_t)s->plist;
                }
            } else {
                const NJS_MODEL32* s = (const NJS_MODEL32*)(dat + mo[k]);
                NJS_MODEL* d = nm;
                d->nbPoint = s->nbPoint & ~0x80000000;
                d->nbMeshset = s->nbMeshset;
                d->nbMat = s->nbMat;
                memcpy(&d->center, s->center, sizeof(d->center) + sizeof(d->r));
                d->points = (NJS_POINT3*)(s->points == 0xFFFFFFFFu ? (void*)(intptr_t)-1 : dat + s->points);
                d->normals = (NJS_VECTOR*)(s->normals == 0xFFFFFFFFu ? (void*)(intptr_t)-1 : dat + s->normals);
                d->mats = (NJS_MATERIAL*)(s->mats == 0xFFFFFFFFu ? (void*)(intptr_t)-1 : dat + s->mats);
                if (s->meshsets == 0xFFFFFFFFu) { d->meshsets = (NJS_MESHSET*)(intptr_t)-1; continue; }
                d->meshsets = ms;
                for (i = 0; i < s->nbMeshset; i++, ms++) {
                    const NJS_MESHSET32* sm = (const NJS_MESHSET32*)(dat + s->meshsets) + i;
                    ms->type_matId = sm->type_matId;
                    ms->nbMesh = sm->nbMesh;
                    ms->meshes = (Sint16*)(sm->meshes == 0xFFFFFFFFu ? (void*)(intptr_t)-1 : dat + sm->meshes);
                    ms->attrs = DOFF(sm->attrs, dat);
                    ms->normals = DOFF(sm->normals, dat);
                    ms->vertcolor = DOFF(sm->vertcolor, dat);
                    ms->vertuv = DOFF(sm->vertuv, dat);
                }
            }
        }
        for (i = 0; i < obj_num; i++, obj++) {   /* the objects: child and sibling into the array */
            const NJS_CNK_OBJECT32* s = &so[i];
            obj->evalflags = s->evalflags;
            memcpy(obj->pos, s->pos, sizeof(obj->pos) + sizeof(obj->ang) + sizeof(obj->scl));
            for (int c = 0; c < 2; c++) {
                uint32_t o = c ? s->sibling : s->child, j = (o - (uint32_t)obj_off) / sizeof(*so);
                NJS_CNK_OBJECT* t = NULL;
                if (o != 0xFFFFFFFFu) {
                    if (o < (uint32_t)obj_off || j >= obj_num || (o - (uint32_t)obj_off) % sizeof(*so))
                        host_fatal("A model's object links outside its objects (0x%X).", (unsigned)o);
                    t = (NJS_CNK_OBJECT*)blk + j;
                }
                if (c) obj->sibling = t; else obj->child = t;
            }
            obj->model = NULL;
            if (s->model != 0xFFFFFFFFu) {
                for (k = 0; mo[k] != s->model; k++);
                obj->model = (NJS_CNK_MODEL*)(blk + o_mdl + k * msz);
            }
        }
    }
    if (stl) {
        NJS_TEXLIST* tl = (NJS_TEXLIST*)(blk + o_tl);
        NJS_TEXNAME* tn = (NJS_TEXNAME*)(blk + o_tn);
        const NJS_TEXNAME32* s = (const NJS_TEXNAME32*)(dat + stl->textures);
        mlwP->texP = tl;
        tl->textures = tn;
        tl->nbTexture = ntex;
        for (i = 0; i < ntex; i++) {   /* texaddr: the disc's word until the texture is loaded (PC_SLOT then) */
            tn[i].filename = dat + s[i].filename;
            tn[i].attr = s[i].attr;
            tn[i].texaddr = s[i].texaddr;
        }
    }
    free(mo);
    return 1;
}

/* the models are converted with their objects (bhMlbBinRealize); nothing calls these alone */
int bhBscBinRealize(NJS_MODEL* mdlP, uintptr_t dat_off) { (void)mdlP; (void)dat_off; host_fatal("bhBscBinRealize alone"); return 0; }
int bhCnkBinRealize(NJS_CNK_MODEL* mdlP, uintptr_t dat_off) { (void)mdlP; (void)dat_off; host_fatal("bhCnkBinRealize alone"); return 0; }

/* Objects past a model's array (Motion.c MTN_POS, MTN_ANG: a motion with more objects than its model): the 32-bit
   build sets them in the model file's bytes after its object array, at its 32-bit stride, and reads there what it
   relocated in place - so does this one. Of those bytes the converted models hold copies of their centre and radius:
   pc_obj_past_sync (bhSetMotion, after each motion) copies what the past objects' position and angle words cover of
   them. A model's vertex and polygon chunks are read from the file bytes on every build. */
static struct { ML_WORK* mlwP; int hi; } past[8];
static int npast;
void pc_obj_past_sync(void);
static unsigned char* obj32(const ML_WORK* mlwP)
{
    unsigned char* hed = mlwP->datP;
    return hed + ((unsigned short*)hed)[2] + ((int*)hed)[3];
}
float* pc_obj_past(ML_WORK* mlwP, int k, int ang)
{
    NJS_CNK_OBJECT32* o = (NJS_CNK_OBJECT32*)obj32(mlwP) + k;
    int i;
    for (i = 0; i < npast && past[i].mlwP != mlwP; i++) {}
    if (i == npast) {
        if (npast == 8) pc_obj_past_sync();   /* (makes room) */
        i = npast++;
        past[i].mlwP = mlwP; past[i].hi = k;
    }
    if (k > past[i].hi) past[i].hi = k;
    return ang ? (float*)o->ang : o->pos;
}
void pc_obj_past_sync(void)
{
    for (int i = 0; i < npast; i++) {
        ML_WORK* mlwP = past[i].mlwP;
        const NJS_CNK_OBJECT32* so = (const NJS_CNK_OBJECT32*)obj32(mlwP);
        const unsigned char* dat = (const unsigned char*)mlwP->datP + ((unsigned short*)mlwP->datP)[2];
        if (!(mlwP->flg & 0x80)) continue;   /* (basic models: none such) */
        for (unsigned int n = 0; n < mlwP->obj_num; n++) {
            const unsigned char* m = so[n].model == 0xFFFFFFFFu ? NULL : dat + so[n].model;
            unsigned char* d = mlwP->objP[n].model ? (unsigned char*)&mlwP->objP[n].model->center : NULL;
            if (!m || !d) continue;
            for (int k = mlwP->obj_num; k <= past[i].hi; k++) {   /* the past objects' position and angle words */
                const unsigned char *lo = (const unsigned char*)so[k].pos, *hi = (const unsigned char*)(so[k].ang + 3);
                const unsigned char *a = m + offsetof(NJS_CNK_MODEL32, center), *b = m + sizeof(NJS_CNK_MODEL32);
                if (lo > a) a = lo;
                if (hi < b) b = hi;
                if (a < b) memcpy(d + (a - (m + offsetof(NJS_CNK_MODEL32, center))), a, (size_t)(b - a));
            }
        }
    }
    npast = 0;
}

/* ---------------------------------------------------------------- MNB (binfunc.c bhMnbBinRealize) */
int bhMnbBinRealize(void* bin_datP, MN_WORK* mnwP)
{
    unsigned char* top = (unsigned char*)bin_datP + ((unsigned short*)bin_datP)[2];
    const NJS_MOTION32* mtn = (const NJS_MOTION32*)(top + ((int*)bin_datP)[2]);
    const NJS_MDATA2_MOD32* s = (const NJS_MDATA2_MOD32*)(top + mtn->mdata);
    unsigned int n = ((unsigned short*)bin_datP)[3], i;
    const unsigned char* hi = (const unsigned char*)(mtn + 1);
    NJS_MDATA2_MOD* d;
    HI(s, (size_t)n * sizeof(*s));
    d = conv_take(bin_datP, hi, (size_t)n * sizeof(*d));
    mnwP->flg = ((char*)bin_datP)[3];
    mnwP->obj_num = n;
    mnwP->frm_num = mtn->nbFrame;
    mnwP->datP = bin_datP;
    mnwP->md2P = d;
    mnwP->atrP = ((int*)bin_datP)[3] != -1 ? (unsigned short*)(top + ((int*)bin_datP)[3]) : NULL;
    for (i = 0; i < n; i++) {
        d[i].p[0] = DOFF(s[i].p[0], top);
        d[i].p[1] = DOFF(s[i].p[1], top);
    }
    return 1;
}

/* a realized motion's key pointer table where it lies in the disc's data (Motion.c pc_patch_key: the reads one key
   past an array run into it) */
unsigned char* pc_mnb_md2(const MN_WORK* mnwP)
{
    unsigned char* b = mnwP->datP;
    unsigned char* top = b + ((unsigned short*)b)[2];
    return top + ((const NJS_MOTION32*)(top + ((int*)b)[2]))->mdata;
}

/* ---------------------------------------------------------------- the room file's header (room.c bhSetRoom) */
_Static_assert(offsetof(ROM_WORK, grand) + sizeof(((ROM_WORK*)0)->grand) - offsetof(ROM_WORK, cut_n) == offsetof(ROM_WORK32, mdl) - offsetof(ROM_WORK32, cut_n), "ROM_WORK cut_n..grand");
_Static_assert(offsetof(ROM_WORK, amb_b) + sizeof(((ROM_WORK*)0)->amb_b) - offsetof(ROM_WORK, fog) == sizeof(ROM_WORK32) - offsetof(ROM_WORK32, fog), "ROM_WORK fog..amb_b");
_Static_assert(sizeof(CUT_WORK) - offsetof(CUT_WORK, cx) == CUT_WORK32_SIZE - 8 && offsetof(CUT_WORK, cuttp) == 8, "CUT_WORK");
_Static_assert(sizeof(LGT_WORK) == LGT_WORK32_SIZE && sizeof(EVC_WORK) == 0x808, "the light and event camera tables are read in place");

/* the room's cuts, kept from room to room (grown as needed) */
static CUT_WORK* cuts(int n)
{
    static CUT_WORK* buf;
    static int cap;
    if (n > cap) {
        free(buf);
        if (!(buf = malloc(n * sizeof(*buf)))) host_fatal("Out of memory (room).");
        cap = n;
    }
    memset(buf, 0, n * sizeof(*buf));
    return buf;
}

/* the header at hdr into rom: offsets from base (sys->rdtp) as pointers, the cut table native */
void pc_rom_convert(ROM_WORK* rom, unsigned char* base, const unsigned char* hdr)
{
    const ROM_WORK32* s = (const ROM_WORK32*)hdr;
    const uint32_t* w = &s->cutp;
    void** d = (void**)&rom->cutp;
    CUT_WORK* cp;
    pc_slot_compact();   /* (a statement of its own: no PC_SLOT cell is held now) */
    for (int i = 0; i < 16; i++) d[i] = base + w[i];
    for (int i = 0; i < 16; i++) (&rom->dmp00)[i] = (unsigned char*)(uintptr_t)s->dmp[i];   /* (not offsets: as they are) */
    memcpy(&rom->cut_n, &s->cut_n, offsetof(ROM_WORK32, mdl) - offsetof(ROM_WORK32, cut_n));
    memset(&rom->mdl, 0, sizeof(rom->mdl));
    memcpy(rom->fog, s->fog, sizeof(ROM_WORK32) - offsetof(ROM_WORK32, fog));
    cp = rom->cutp = cuts(rom->cut_n > 0 ? rom->cut_n : 1);
    for (int i = 0; i < rom->cut_n; i++, cp++) {
        const unsigned char* c = base + s->cutp + i * CUT_WORK32_SIZE;
        memcpy(cp, c, 4);
        cp->cuttp = (CUT_WRK*)(base + *(const uint32_t*)(c + CUT_WORK32_CUTTP));
        memcpy(&cp->cx, c + 8, CUT_WORK32_SIZE - 8);
    }
}
#endif
