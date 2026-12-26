/* A CHD of the game's disc written out as an ISO (chd.h chd_to_iso), and the conversion remembered (g_chd_iso).
   Reading the game from a CHD decodes every hunk it touches (a few hundred microseconds per seek; ~35 MB/s in a row on one
   core): the ISO is read as it is. The title offers this once (glue/chd_menu.c), SETTINGS > GAMEPLAY any time. */
#include "chd.h"
#include "../host/fileio.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#define XXH_INLINE_ALL
#include "xxhash.h"

ChdIsoMap g_chd_iso;

#define CHUNK (8u << 20)   /* bytes per round: the decoders' parts of it, then written and hashed */
#define PAR 8              /* decoder threads at most (each its own reader: chd.c shares the hunk map) */

typedef struct { FILE* f; int64_t off; size_t n; uint8_t* dst; int ok; } Part;
static int SDLCALL part_read(void* p) { Part* q = p; q->ok = pc_disc_read(q->f, q->off, q->dst, q->n); return 0; }

static void set64(int64_t* p, int64_t v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }

int chd_to_iso(const char* chd, const char* iso, ChdIsoJob* j, char* err, int en)
{
    FILE *r[PAR] = { NULL }, *out = NULL, *back = NULL;
    char tmp[1100], dir[1100];
    uint8_t* buf = NULL;
    uint64_t* hash = NULL;
    int64_t size, avail, off;
    int n = SDL_GetNumLogicalCPUCores() - 2, rc = CHD_ISO_FAIL, ok = 1, k;   /* (two cores left: the game's and the audio's) */
    const char* s = strrchr(iso, '/'), *b = strrchr(iso, '\\');
    n = n < 1 ? 1 : n > PAR ? PAR : n;
    err[0] = 0;
    set64(&j->done, 0); set64(&j->total, 0); __atomic_store_n(&j->stage, 0, __ATOMIC_RELEASE);
    if (!(r[0] = pc_disc_open(chd, err, en))) return CHD_ISO_FAIL;
    if (!pc_disc_is_chd(r[0]) || (size = pc_disc_size(r[0])) <= 0) { snprintf(err, en, "not a CHD disc image"); goto end; }
    if (b > s) s = b;
    if (snprintf(tmp, sizeof(tmp), "%s.part", iso) >= (int)sizeof(tmp)) { snprintf(err, en, "the ISO's path is too long"); goto end; }
    snprintf(dir, sizeof(dir), "%.*s", s ? (int)(s - iso) : 1, s ? iso : ".");   /* (shorter than tmp) */
    avail = pc_disk_free(dir);
    if (avail >= 0 && avail < size + (16 << 20)) {   /* (16 MB to spare: recvx.ini, the log) */
        j->need = size; j->avail = avail;
        snprintf(err, en, "%s: %lld bytes free, the ISO needs %lld", dir, (long long)avail, (long long)size);
        rc = CHD_ISO_SPACE;
        goto end;
    }
    for (k = 1; k < n; k++)
        if (!(r[k] = pc_disc_open(chd, err, en))) { n = k; err[0] = 0; break; }   /* (fewer decoders) */
    if (!(buf = malloc(CHUNK)) || !(hash = malloc(((size_t)(size / CHUNK) + 1) * sizeof(*hash)))) { snprintf(err, en, "out of memory"); goto end; }
    if (!(out = pc_fopen(tmp, "wb"))) { snprintf(err, en, "cannot write %s", tmp); goto end; }
    set64(&j->total, 2 * size);
    for (off = 0; ok && off < size; off += CHUNK) {   /* write: each chunk decoded by n threads, in parts of whole sectors */
        size_t len = size - off < CHUNK ? (size_t)(size - off) : CHUNK, per = (len / 2048 + n - 1) / n * 2048;
        SDL_Thread* t[PAR] = { NULL };
        Part q[PAR];
        if (__atomic_load_n(&j->cancel, __ATOMIC_ACQUIRE)) { rc = CHD_ISO_CANCELLED; ok = 0; break; }
        for (k = 0; k < n; k++) {
            size_t a = per * k < len ? per * k : len, e = a + per < len ? a + per : len;
            q[k] = (Part){ r[k], off + (int64_t)a, e - a, buf + a, 0 };
            if (k) t[k] = SDL_CreateThread(part_read, "chd2iso", &q[k]);
        }
        part_read(&q[0]);
        for (k = 1; k < n; k++) {
            if (t[k]) SDL_WaitThread(t[k], NULL);
            else part_read(&q[k]);   /* (no thread: here) */
            ok &= q[k].ok;
        }
        if (!(ok &= q[0].ok)) { snprintf(err, en, "the CHD is unreadable at sector %lld", (long long)(off / 2048)); break; }
        if (fwrite(buf, 1, len, out) != len) { snprintf(err, en, "cannot write %s (disk full?)", tmp); ok = 0; break; }
        hash[off / CHUNK] = XXH3_64bits(buf, len);
        set64(&j->done, off + (int64_t)len);
    }
    if (ok && fflush(out)) { snprintf(err, en, "cannot write %s (disk full?)", tmp); ok = 0; }
    __atomic_store_n(&j->stage, 1, __ATOMIC_RELEASE);
    if (ok && !(back = pc_fopen(tmp, "rb"))) { snprintf(err, en, "cannot read %s back", tmp); ok = 0; }
    for (off = 0; ok && off < size; off += CHUNK) {   /* read back: every chunk as it was hashed */
        size_t len = size - off < CHUNK ? (size_t)(size - off) : CHUNK;
        if (__atomic_load_n(&j->cancel, __ATOMIC_ACQUIRE)) { rc = CHD_ISO_CANCELLED; ok = 0; break; }
        if (fread(buf, 1, len, back) != len || XXH3_64bits(buf, len) != hash[off / CHUNK]) {
            snprintf(err, en, "%s differs from the CHD at sector %lld", tmp, (long long)(off / 2048));
            ok = 0;
        }
        set64(&j->done, size + off + (int64_t)len);
    }
    if (ok && fgetc(back) != EOF) { snprintf(err, en, "%s is longer than the CHD's data", tmp); ok = 0; }
    if (back) fclose(back);
    if (pc_replace_file(out, ok, tmp, iso) == 0) rc = CHD_ISO_OK;   /* (flushed to the disk, renamed; else the .part deleted) */
    else if (ok) snprintf(err, en, "cannot finish %s", iso);
    out = NULL;
end:
    if (out) fclose(out);
    for (k = 0; k < PAR; k++) pc_disc_close(r[k]);
    free(buf);
    free(hash);
    return rc;
}

int chd_iso_id(const char* path, int64_t* size, int64_t* mtime)
{
    SDL_PathInfo pi;
    FILE* f;
    if (SDL_GetPathInfo(path, &pi) && pi.type == SDL_PATHTYPE_FILE) { *size = (int64_t)pi.size; *mtime = (int64_t)pi.modify_time; return 1; }
    if (!(f = pc_fopen(path, "rb"))) return 0;   /* (a content:// URI: the size only) */
    *size = !fseeko(f, 0, SEEK_END) ? (int64_t)ftello(f) : -1;
    *mtime = 0;
    fclose(f);
    return *size >= 0;
}

const char* chd_iso_mapped(const char* chd)
{
    int64_t size, mtime, isz, im;
    if (!chd[0] || !g_chd_iso.chd[0] || !g_chd_iso.iso[0] || strcmp(chd, g_chd_iso.chd)) return NULL;
    if (!chd_iso_id(chd, &size, &mtime) || size != g_chd_iso.chd_size || mtime != g_chd_iso.chd_mtime) return NULL;   /* (another CHD there now) */
    if (!chd_iso_id(g_chd_iso.iso, &isz, &im) || isz != g_chd_iso.iso_size) return NULL;   /* (the ISO gone or changed) */
    return g_chd_iso.iso;
}

int chd_iso_path(const char* chd, char* out, size_t n)
{
    char name[512];
#ifdef RECVX_IOS   /* (relative: the app's folder has another path after an update) */
    char* cwd = NULL;
#else
    char* cwd = SDL_GetCurrentDirectory();   /* the data folder (host.c home_dir; Android: the app's folder), with its separator */
#endif
    const char* s = strrchr(chd, '/'), *b = strrchr(chd, '\\');
    size_t m = 0, l;
    if (b > s) s = b;
    for (s = s ? s + 1 : chd; *s && m < sizeof(name) - 1; s++) {   /* its file name, %XX decoded (a content:// URI's last part) */
        int c = (unsigned char)*s;
        if (c == '%' && SDL_isxdigit(s[1]) && SDL_isxdigit(s[2])) { char h[3] = { s[1], s[2], 0 }; c = (int)strtol(h, NULL, 16); s += 2; }
        if (c == '/' || c == ':') { m = 0; continue; }   /* (a URI's "primary:Download/x.chd": after its last folder) */
        name[m++] = strchr("\\*?\"<>|", c) || c < 32 ? '_' : (char)c;
    }
    name[m] = 0;
    l = strlen(name);
    if (l > 4 && !SDL_strcasecmp(name + l - 4, ".chd")) name[l -= 4] = 0;
    m = (size_t)snprintf(out, n, "%sdisc/%s.iso", cwd ? cwd : "", l ? name : "disc");
    SDL_free(cwd);
    return m < n;
}

ChdIsoJob g_chd_iso_job;
static struct { SDL_Thread* t; int end, rc; char chd[1024], iso[1100], err[300]; } th;

static int SDLCALL th_run(void* p)
{
    (void)p;
    th.rc = chd_to_iso(th.chd, th.iso, &g_chd_iso_job, th.err, sizeof(th.err));
    __atomic_store_n(&th.end, 1, __ATOMIC_RELEASE);
    return 0;
}

/* the .part of a conversion that was killed or crashed (several GB) goes: at startup (host.c) and before a conversion.
   Not while ours runs, and not one written within the last minute (another instance of the game converting) */
void chd_iso_sweep(void)
{
    char dir[1100], p[1400], **l, *cwd;
    int n, i;
    SDL_PathInfo pi;
    SDL_Time now;
    if (th.t || !SDL_GetCurrentTime(&now)) return;
    cwd = SDL_GetCurrentDirectory();   /* (chd_iso_path's folder) */
    i = snprintf(dir, sizeof(dir), "%sdisc", cwd ? cwd : "");
    SDL_free(cwd);
    if (i >= (int)sizeof(dir) || !(l = SDL_GlobDirectory(dir, "*.iso.part", 0, &n))) return;
    for (i = 0; i < n; i++)
        if (snprintf(p, sizeof(p), "%s/%s", dir, l[i]) < (int)sizeof(p) && SDL_GetPathInfo(p, &pi) && pi.type == SDL_PATHTYPE_FILE &&
            now - pi.modify_time > SDL_SECONDS_TO_NS(60))
            SDL_RemovePath(p);
    SDL_free(l);
}

int chd_iso_begin(const char* chd)
{
    char dir[1100], base[1024], *s;
    int k;
    if (th.t) return 0;
    chd_iso_sweep();
    memset(&g_chd_iso_job, 0, sizeof(g_chd_iso_job));
    th.end = 0; th.rc = CHD_ISO_FAIL; th.err[0] = 0;
    SDL_strlcpy(th.chd, chd, sizeof(th.chd));
    /* (g_chd_iso.iso's size: a longer path would be remembered cut) */
    if (strlen(chd) >= sizeof(th.chd) || !chd_iso_path(chd, base, sizeof(base))) { SDL_strlcpy(th.err, "the path is too long", sizeof(th.err)); th.end = 1; return 1; }
    SDL_strlcpy(th.iso, base, sizeof(th.iso));
    base[strlen(base) - 4] = 0;   /* (".iso" off) */
    for (k = 2; SDL_GetPathInfo(th.iso, NULL) && strcmp(th.iso, g_chd_iso.iso); k++)   /* another CHD's ISO of that name stays: "X (2).iso" */
        if (k > 99 || snprintf(th.iso, sizeof(g_chd_iso.iso), "%s (%d).iso", base, k) >= (int)sizeof(g_chd_iso.iso)) {
            SDL_strlcpy(th.err, "the path is too long", sizeof(th.err)); th.end = 1; return 1;
        }
    SDL_strlcpy(dir, th.iso, sizeof(dir));
    if ((s = strrchr(dir, '/'))) { *s = 0; SDL_CreateDirectory(dir); }
    if (!(th.t = SDL_CreateThread(th_run, "chd2iso", NULL))) { SDL_strlcpy(th.err, SDL_GetError(), sizeof(th.err)); th.end = 1; }
    return 1;
}

int chd_iso_end(char* err, int en)
{
    int64_t size, mtime, isz, im;
    if (!__atomic_load_n(&th.end, __ATOMIC_ACQUIRE)) return CHD_ISO_RUNNING;
    if (th.t) SDL_WaitThread(th.t, NULL);
    th.t = NULL; th.end = 0;
    SDL_strlcpy(err, th.rc == CHD_ISO_OK ? th.iso : th.err, en);
    if (th.rc == CHD_ISO_OK && chd_iso_id(th.chd, &size, &mtime) && chd_iso_id(th.iso, &isz, &im)) {   /* remembered (recvx.ini) */
        SDL_strlcpy(g_chd_iso.chd, th.chd, sizeof(g_chd_iso.chd));
        SDL_strlcpy(g_chd_iso.iso, th.iso, sizeof(g_chd_iso.iso));
        g_chd_iso.chd_size = size; g_chd_iso.chd_mtime = mtime; g_chd_iso.iso_size = isz;
    }
    return th.rc;
}

void chd_iso_stop(void)
{
    if (!th.t) return;
    __atomic_store_n(&g_chd_iso_job.cancel, 1, __ATOMIC_RELEASE);
    SDL_WaitThread(th.t, NULL);
    th.t = NULL; th.end = 0;
}
