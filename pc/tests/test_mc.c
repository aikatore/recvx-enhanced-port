/* Memory Card mode (pc/src/ps2/mc.c): a save is written to a temporary file renamed over it at the close, so
   - a process killed in a loop of saves (SIGKILL at random times) leaves the old or the new save, never a part of one;
   - a write that fails (the file size limit standing in for a full disk) keeps the old save and the close reports it;
   - a save the game would take (its sum right) that it cannot load (coop_save_valid: a room that does not exist) reads
     as a card error.
   Usage: test_mc <scratch folder> (made if missing; the test's files are deleted). Linux. */
#include "../src/ps2_platform.h"
#include "libmc.h"
#include "../src/host/savestore.h"
#include <SDL3/SDL.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
#define SAVE "/BASLUS-20184/SAVEDATA-00"

HostConfig g_config;
int save_native(void) { return 0; }
void coop_save_written(int slot) { (void)slot; }
const char* coop_save_valid(const unsigned char* r) { return r[9] > 9 ? "room unavailable" : NULL; }   /* (stg_no) */
void ps2_poll_interrupts(void) {}
void host_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }

static int sync_result(void) { int cmd, r = -99; sceMcSync(0, &cmd, &r); return r; }

/* a whole save: every byte k, its byte sum last (savestore_card_valid) */
static void make(unsigned char* d, int k)
{
    unsigned sum = 0;
    memset(d, k, SAVE_DATA_BYTES);
    for (int i = 0; i < SAVE_DATA_BYTES - 4; i++) sum += d[i];
    memcpy(d + SAVE_DATA_BYTES - 4, &sum, 4);
}

/* the save with bytes k, in 64-byte writes (the window a kill may hit); the close's result */
static int write_save(int k)
{
    unsigned char d[SAVE_DATA_BYTES];
    int fd, r = 0;
    make(d, k);
    sceMcOpen(0, 0, SAVE, 0x200 | 2);
    if ((fd = sync_result()) < 0) return fd;
    for (int at = 0; at < SAVE_DATA_BYTES; at += 64) {
        int n = SAVE_DATA_BYTES - at < 64 ? SAVE_DATA_BYTES - at : 64;
        sceMcWrite(fd, d + at, n);
        if (sync_result() != n) r = -1;
    }
    sceMcClose(fd);
    return sync_result() || r ? -1 : 0;
}

/* the save on disk: k when it is one whole save of bytes k, -1 anything else */
static int on_disk(const char* path)
{
    size_t len = 0;
    unsigned char* b = SDL_LoadFile(path, &len);
    int k = b && len == SAVE_DATA_BYTES && savestore_card_valid(b) ? b[0] : -1;
    for (size_t i = 0; k >= 0 && i < SAVE_DATA_BYTES - 4; i++) if (b[i] != k) k = -1;
    SDL_free(b);
    return k;
}

int main(int argc, char** argv)
{
    char path[1300], card[1200];
    unsigned char d[SAVE_DATA_BYTES];
    int torn = 0, kills = 0;
    if (argc < 2) { printf("usage: test_mc <scratch folder>\n"); return 2; }
    SDL_strlcpy(g_config.save_dir, argv[1], sizeof(g_config.save_dir));
    SDL_CreateDirectory(g_config.save_dir);
    SDL_snprintf(card, sizeof(card), "%s/card0/BASLUS-20184", g_config.save_dir);
    SDL_snprintf(path, sizeof(path), "%s/SAVEDATA-00", card);
    sceMcInit();
    sceMcMkdir(0, 0, "/BASLUS-20184");
    sync_result();
    CHECK(write_save(1) == 0 && on_disk(path) == 1);

    /* killed while saving, again and again: always a whole save */
    for (int round = 0; round < 40; round++) {
        pid_t p = fork();
        if (!p) { for (int k = 2;; k = k % 200 + 2) write_save(k); }
        usleep(2000 + (unsigned)(round * 7919 % 9000));
        kill(p, SIGKILL);
        waitpid(p, NULL, 0);
        kills++;
        if (on_disk(path) < 0) torn++;
    }
    printf("mc: %d kills while saving, %d torn saves\n", kills, torn);
    CHECK(torn == 0);
    {   /* (the killed writers' temporary files: hidden from the game's listing, deleted here) */
        char** names = SDL_GlobDirectory(card, ".SAVEDATA-00.*.tmp", 0, NULL);
        for (int i = 0; names && names[i]; i++) { char t[1400]; SDL_snprintf(t, sizeof(t), "%s/%s", card, names[i]); SDL_RemovePath(t); }
        SDL_free(names);
    }

    /* a write that fails: the old save stays, the close says so */
    CHECK(write_save(3) == 0 && on_disk(path) == 3);
    {
        pid_t p = fork();
        if (!p) {
            struct rlimit rl = { 1000, 1000 };
            signal(SIGXFSZ, SIG_IGN);
            setrlimit(RLIMIT_FSIZE, &rl);
            _exit(write_save(4) == 0 ? 1 : 0);
        }
        int st = 0;
        waitpid(p, &st, 0);
        CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0 && on_disk(path) == 3);
    }

    /* a save its sum lets through that names no room: a card error at its read; a good one reads whole */
    {
        int fd;
        make(d, 5);
        CHECK(write_save(5) == 0);
        sceMcOpen(0, 0, SAVE, 1);
        CHECK((fd = sync_result()) >= 0);
        sceMcRead(fd, d, SAVE_DATA_BYTES);
        CHECK(sync_result() == SAVE_DATA_BYTES);
        sceMcClose(fd);
        sync_result();
        CHECK(write_save(12) == 0 && on_disk(path) == 12);   /* (stg_no 12) */
        sceMcOpen(0, 0, SAVE, 1);
        CHECK((fd = sync_result()) >= 0);
        sceMcRead(fd, d, SAVE_DATA_BYTES);
        CHECK(sync_result() == -4);
        sceMcClose(fd);
        sync_result();
    }
    SDL_RemovePath(path);
    SDL_RemovePath(card);
    SDL_snprintf(card, sizeof(card), "%s/card0", g_config.save_dir);
    SDL_RemovePath(card);
    SDL_snprintf(card, sizeof(card), "%s/card1", g_config.save_dir);
    SDL_RemovePath(card);
    printf("mc: ok\n");
    return 0;
}
