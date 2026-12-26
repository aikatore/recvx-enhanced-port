/*
 * --log[=file]: everything written to stdout/stderr (the game's own printf diagnostics and
 * the port's messages) is copied to a log file, each line prefixed with the time since start.
 * A fatal signal (segfault, abort) appends a backtrace to the log before the process dies.
 * Always, also without --log: a crash writes recvx-crash.log (the current directory, where --log puts
 * recvx.log): the version, the signal or exception, the backtrace and the port's last messages
 * (host_log keeps the last LAST_N in memory), a few KB players can attach to a bug report.
 * Linux: each thread that may crash calls crash_thread_init for an alternate signal stack of its own
 * (a stack overflow has none left to run the handler on); the handler writes the signal, the address
 * and the thread with write() alone first, then the backtrace and the last messages.
 */
#ifndef _WIN32
#define _GNU_SOURCE   /* REG_EIP */
#endif
#ifdef _WIN32
#define GetThreadId win_GetThreadId   /* the PS2 kernel shim declares its own */
#define CreateThread win_CreateThread
#include <windows.h>
#include <io.h>
#undef GetThreadId
#undef CreateThread
#endif
#include "../ps2_platform.h"
#include <SDL3/SDL.h>
#include "coop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

#define LAST_N 48                       /* host_log lines kept for the crash report */
#define LAST_W 200
static char last[LAST_N][LAST_W];
static SDL_AtomicInt last_n;
static const char crash_path[] = "recvx-crash.log";
#if defined(_WIN64) || defined(__ANDROID__) || (!defined(_WIN32) && UINTPTR_MAX > 0xFFFFFFFFu)
static char crash_head[256];
#else
static char crash_head[128];
#endif

/* the home folder (crash_init: HOME, Windows USERPROFILE): its name is the user's, often a real name, so the kept lines
   say "~" for it. Windows: any case, either slash. Paths elsewhere (another drive, /run/media/NAME) stay as they are. */
static char home[256];
static size_t home_n;
static void home_init(void)
{
#ifdef _WIN32
    const char* h = SDL_getenv("USERPROFILE");
#else
    const char* h = SDL_getenv("HOME");
#endif
    if (h && strlen(h) > 1 && strlen(h) < sizeof(home)) home_n = SDL_strlcpy(home, h, sizeof(home));
    while (home_n > 1 && (home[home_n - 1] == '/' || home[home_n - 1] == '\\')) home_n--;
}
static int home_at(const char* s)
{
    size_t i;
    for (i = 0; i < home_n; i++)
#ifdef _WIN32
        if (SDL_tolower((unsigned char)s[i]) != SDL_tolower((unsigned char)home[i]) && !((s[i] == '/' || s[i] == '\\') && (home[i] == '/' || home[i] == '\\'))) return 0;
#else
        if (s[i] != home[i]) return 0;
#endif
    return home_n && !SDL_isalnum((unsigned char)s[i]);   /* (/home/ann, not /home/anna) */
}

/* host.c host_log: every message, also with --quiet (best effort across threads: each takes a slot of its own);
   the home folder as "~" and IPv4 addresses masked, so the report can be posted publicly (pc/src/net/net.c); the co-op
   server's name kept */
const char* net_mask_addrs(const char* text, const char* const* hosts, const char* const* keep, char* out, int cap);
void log_keep(const char* fmt, va_list ap)
{
    char t[LAST_W], srv[sizeof(g_coop.server)];
    const char* keep[] = { srv, NULL };
    int i = SDL_AddAtomicInt(&last_n, 1) % LAST_N;
    memcpy(srv, (const void*)g_coop.server, sizeof(srv));   /* another thread may be editing it: a bounded copy */
    srv[sizeof(srv) - 1] = 0;
    SDL_vsnprintf(t, sizeof(t), fmt, ap);
    for (char *r = t, *w = t;;)
        if (home_at(r)) { *w++ = '~'; r += home_n; }
        else if (!(*w++ = *r++)) break;
    net_mask_addrs(t, NULL, keep, last[i], LAST_W);
}

/* test aid, game thread: RECVX_TEST_CRASH="stack" (a stack overflow) or "null" (a write through a null
   pointer) or "heap" (a byte past a block: only a sanitizer build stops there) or "exit" (host_fatal on the game thread
   while the main thread draws: must end with exit code 1 and no crash) at frame hand-off n ("stack:n", default 100), to check the crash report */
static __attribute__((noinline)) int overflow(volatile char* p)
{
    volatile char b[4096];
    b[0] = *p;
    return b[0] == 42 ? 0 : overflow(b) + b[1];   /* (never 42: c is 0) */
}
void crash_test(unsigned hand)
{
    static const char* how = (const char*)-1;
    const char* at;
    if (how == (const char*)-1) how = SDL_getenv("RECVX_TEST_CRASH");
    if (!how || hand < ((at = SDL_strchr(how, ':')) ? (unsigned)SDL_atoi(at + 1) : 100u)) return;
    host_log("test: crash (%s) at hand-off %u\n", how, hand);
    if (!SDL_strncmp(how, "stack", 5)) { volatile char c = 0; overflow(&c); }
    if (!SDL_strncmp(how, "heap", 4)) { volatile char* b = SDL_malloc(32); if (b) b[32] = 1; SDL_free((void*)b); how = NULL; return; }
    if (!SDL_strncmp(how, "exit", 4)) host_fatal("Test: the game ends itself.");
    *(volatile int*)(uintptr_t)SDL_atoi("0") = 1;
}

/* the kept lines, oldest first, through `out` (async-signal-safe on Linux: write) */
static void last_dump(void (*out)(void*, const char*, size_t), void* ud)
{
    int n = SDL_GetAtomicInt(&last_n), k;
    out(ud, "\nlast messages:\n", 16);
    for (k = n > LAST_N ? n - LAST_N : 0; k < n; k++) {
        const char* l = last[k % LAST_N];
        size_t len = strlen(l);
        out(ud, l, len);
        if (!len || l[len - 1] != '\n') out(ud, "\n", 1);
    }
}
#ifndef _WIN32
#ifdef __APPLE__
#ifdef RECVX_IOS
#define APPLE_OS "iOS"
#else
#define APPLE_OS "macOS"
#endif
#include <sys/ucontext.h>
#include <pthread.h>
#endif
#ifdef __ANDROID__
#include <unistd.h>
/* Android: stdout and stderr go nowhere, the console is logcat (tag recvx, line by line); the backtrace is the
   frame chain from the signal's context (bionic's backtrace() is API 33; the unwinder faulted in the handler under
   qemu), as libmain.so offsets; after the report the system's handler (debuggerd: the tombstone, a symbolized backtrace
   in logcat) takes the signal */
#include <android/log.h>
#include <dlfcn.h>
static void console_write(const char* p, size_t n)
{
    static char line[1024];   /* (the tee thread's, and the exit's drain after it) */
    static size_t len;
    for (size_t i = 0; i < n; i++) {
        if (p[i] != '\n' && len < sizeof(line) - 1) { line[len++] = p[i]; continue; }
        line[len] = 0;
        __android_log_write(ANDROID_LOG_INFO, "recvx", line);
        len = 0;
        if (p[i] != '\n') line[len++] = p[i];
    }
}
#endif
#if defined(__ANDROID__) || defined(__APPLE__)   /* (macOS: backtrace() stops at the handler's own stack) */
static const ucontext_t* crash_uc;   /* on_fatal's context */
/* the faulting pc, the link register, then the frame records {next fp, return address} while they lie above sp on this
   stack (arm64 code keeps its frame pointer; x86_64 emulator builds give the pc and what passes for a chain) */
static int backtrace(void** at, int max)
{
    const ucontext_t* uc = crash_uc;
    uintptr_t fp, sp;
    int n = 0;
    if (!uc || max < 2) return 0;
#if defined(__APPLE__)
    fp = (uintptr_t)uc->uc_mcontext->__ss.__fp; sp = (uintptr_t)uc->uc_mcontext->__ss.__sp;
    at[n++] = (void*)(uintptr_t)uc->uc_mcontext->__ss.__pc;
    at[n++] = (void*)(uintptr_t)uc->uc_mcontext->__ss.__lr;
#elif defined(__aarch64__)
    fp = uc->uc_mcontext.regs[29]; sp = uc->uc_mcontext.sp;
    at[n++] = (void*)uc->uc_mcontext.pc;
    at[n++] = (void*)uc->uc_mcontext.regs[30];
#else
    fp = uc->uc_mcontext.gregs[REG_RBP]; sp = uc->uc_mcontext.gregs[REG_RSP];
    at[n++] = (void*)uc->uc_mcontext.gregs[REG_RIP];
#endif
    while (n < max && fp >= sp && fp - sp < (8u << 20) && !(fp & 7)) {
        uintptr_t next = ((const uintptr_t*)fp)[0];
        if (next <= fp) break;   /* (the outermost record: no caller, its return address is junk) */
        at[n++] = (void*)((const uintptr_t*)fp)[1];
        fp = next;
    }
    return n;
}
#endif
#ifdef __ANDROID__
/* one line a frame: the address, and the library and offset (llvm-addr2line -f -e libmain.so <offset>) */
static void backtrace_lines(void* const* at, int n, int fd)
{
    for (int i = 0; i < n; i++) {
        Dl_info di;
        char line[400];
        int len;
        if (dladdr(at[i], &di) && di.dli_fname)
            len = SDL_snprintf(line, sizeof(line), "  %p %s+0x%lx\n", at[i], SDL_strrchr(di.dli_fname, '/') ? SDL_strrchr(di.dli_fname, '/') + 1 : di.dli_fname,
                               (unsigned long)((uintptr_t)at[i] - (uintptr_t)di.dli_fbase));
        else len = SDL_snprintf(line, sizeof(line), "  %p\n", at[i]);
        if (len > 0) (void)!write(fd, line, (size_t)len);
    }
}
static struct sigaction crash_prev[32];   /* the handlers before ours (debuggerd's) */
#else
#include <dlfcn.h>
#ifndef __APPLE__
#include <execinfo.h>
#endif
#define console_write(p, n) write_all(console_fd, p, n)
#endif
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/syscall.h>
#ifndef __APPLE__   /* (sys/ucontext.h, above) */
#include <ucontext.h>
#endif
#include <unistd.h>

static int log_fd = -1, console_fd = 2, pipe_rd = -1;
static uint64_t t0;

static void write_all(int fd, const char* p, size_t n)
{
    while (n) { ssize_t k = write(fd, p, n); if (k <= 0) return; p += k; n -= (size_t)k; }
}

static int SDLCALL tee_thread(void* ud)
{
    char buf[4096], stamp[32];
    int at_line_start = 1;
    (void)ud;
    for (;;) {
        ssize_t n = read(pipe_rd, buf, sizeof(buf));
        if (n <= 0) break;
        console_write(buf, (size_t)n);
        for (ssize_t i = 0; i < n;) {
            ssize_t j = i;
            if (at_line_start) {
                double t = (SDL_GetTicksNS() - t0) / 1e9;
                int len = SDL_snprintf(stamp, sizeof(stamp), "[%9.3f] ", t);
                write_all(log_fd, stamp, (size_t)len);
                at_line_start = 0;
            }
            while (j < n && buf[j] != '\n') j++;
            if (j < n) { j++; at_line_start = 1; }
            write_all(log_fd, buf + i, (size_t)(j - i));
            i = j;
        }
    }
    return 0;
}

static void out_fd(void* fd, const char* p, size_t n) { write_all(*(int*)fd, p, n); }

/* async-signal-safe text: s, or v in base 10 / 16, appended at p */
static char* put_s(char* p, const char* s) { while (*s) *p++ = *s++; return p; }
static char* put_u(char* p, unsigned long v, unsigned base)
{
    char t[24];
    int n = 0;
    do t[n++] = "0123456789abcdef"[v % base]; while (v /= base);
    while (n) *p++ = t[--n];
    return p;
}

#ifndef __ANDROID__
/* one line a frame, as glibc's backtrace_symbols_fd writes it, but the file's name without its folders (the program's path
   has the user's name in it): name(symbol+0xoffset) [0xaddress]; without a symbol the offset in the file. No stdio, as
   the rest of the handler. */
static void backtrace_lines(void* const* at, int n, int fd)
{
    for (int i = 0; i < n; i++) {
        Dl_info di;
        char line[400], *p = line;
        if (dladdr(at[i], &di) && di.dli_fname) {
            const char* s = strrchr(di.dli_fname, '/');
            size_t len = strlen(s = s ? s + 1 : di.dli_fname);
            memcpy(p, s, len > 128 ? 128 : len);
            p = put_s(p + (len > 128 ? 128 : len), "(");
            if (di.dli_sname && strlen(di.dli_sname) < 128) p = put_u(put_s(put_s(p, di.dli_sname), "+0x"), (unsigned long)((uintptr_t)at[i] - (uintptr_t)di.dli_saddr), 16);
            else p = put_u(put_s(p, "+0x"), (unsigned long)((uintptr_t)at[i] - (uintptr_t)di.dli_fbase), 16);
            p = put_s(p, ") ");
        }
        p = put_s(put_u(put_s(p, "[0x"), (unsigned long)(uintptr_t)at[i], 16), "]\n");
        write_all(fd, line, (size_t)(p - line));
    }
}
#endif

/* what the game printed just before is still in the pipe (the tee thread dies with the process): into the log and the
   console now (async-signal-safe: the crash handler's too) */
static void drain(void)
{
    char buf[4096];
    ssize_t n;
    if (pipe_rd < 0 || log_fd < 0) return;
    fcntl(pipe_rd, F_SETFL, fcntl(pipe_rd, F_GETFL) | O_NONBLOCK);
    while ((n = read(pipe_rd, buf, sizeof(buf))) > 0) { write_all(log_fd, buf, (size_t)n); console_write(buf, (size_t)n); }
}

static void on_fatal(int sig, siginfo_t* si, void* uc)
{
    static int entered;
    void* frames[64];
    int n, fd;
#ifdef __APPLE__
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);
#else
    long tid = syscall(SYS_gettid);
#endif
    char msg[256], *p = msg;
    if (__atomic_exchange_n(&entered, 1, __ATOMIC_ACQ_REL)) for (;;) pause();   /* another thread is writing the report; the process ends with it */
#if defined(__ANDROID__) || defined(__APPLE__)
    crash_uc = uc;
#endif
    /* first what write() alone can give: the signal, the address, the thread */
    p = put_s(p, "\nfatal signal "); p = put_u(p, (unsigned)sig, 10);
    p = put_s(p, sig == SIGSEGV ? " (segmentation fault)" : sig == SIGABRT ? " (abort)" : sig == SIGBUS ? " (bus error)" : sig == SIGFPE ? " (arithmetic)" : sig == SIGILL ? " (illegal instruction)" : " (signal)");
    p = put_s(p, ", address 0x"); p = put_u(p, (unsigned long)si->si_addr, 16);
#if defined(__i386__)
    p = put_s(p, ", eip 0x"); p = put_u(p, (unsigned long)((ucontext_t*)uc)->uc_mcontext.gregs[REG_EIP], 16);
#elif defined(__x86_64__)
    p = put_s(p, ", rip 0x"); p = put_u(p, (unsigned long)((ucontext_t*)uc)->uc_mcontext.gregs[REG_RIP], 16);
#elif defined(__APPLE__)   /* (arm64) */
    p = put_s(p, ", pc 0x"); p = put_u(p, (unsigned long)((ucontext_t*)uc)->uc_mcontext->__ss.__pc, 16);
#elif defined(__aarch64__)
    p = put_s(p, ", pc 0x"); p = put_u(p, (unsigned long)((ucontext_t*)uc)->uc_mcontext.pc, 16);
#else
    (void)uc;
#endif
    p = put_s(p, ", thread "); p = put_u(p, (unsigned long)tid, 10);
#ifdef __APPLE__
    p = put_s(p, pthread_main_np() ? " (main)\n" : "\n");
#else
    p = put_s(p, tid == getpid() ? " (main)\n" : "\n");
#endif
    drain();   /* (the game's last lines before the report, not after it) */
    write_all(console_fd, msg, (size_t)(p - msg));
    if (log_fd >= 0) write_all(log_fd, msg, (size_t)(p - msg));
    if ((fd = open(crash_path, O_WRONLY | O_CREAT | O_TRUNC, 0644)) >= 0) {
        write_all(fd, crash_head, strlen(crash_head));
        write_all(fd, msg + 1, (size_t)(p - msg) - 1);
        fsync(fd);
    }
    /* then the backtrace (backtrace() was primed at start: no library loading here) and the last messages */
    n = backtrace(frames, 64);
    write_all(console_fd, "backtrace:\n", 11);
    backtrace_lines(frames, n, console_fd);
    if (log_fd >= 0) { write_all(log_fd, "backtrace:\n", 11); backtrace_lines(frames, n, log_fd); fsync(log_fd); }
    if (fd >= 0) {
        write_all(fd, "backtrace:\n", 11);
        backtrace_lines(frames, n, fd);
        last_dump(out_fd, &fd);
        fsync(fd);
        close(fd);
        write_all(console_fd, "crash report written to recvx-crash.log\n", 41);
    }
#ifdef __ANDROID__
    sigaction(sig, &crash_prev[sig], NULL);
#else
    signal(sig, SIG_DFL);
#endif
    raise(sig);
}

/* each thread that may crash (the main thread through crash_init): an own stack for the handler, so
   stack overflows are reported too; freed when the thread ends */
static pthread_key_t altstack_key;
static void altstack_free(void* p)
{
    stack_t ss = { .ss_flags = SS_DISABLE };
    sigaltstack(&ss, NULL);
    free(p);
}
void crash_thread_init(void)
{
    stack_t ss = { .ss_size = 64 * 1024 };
    if (!(ss.ss_sp = malloc(ss.ss_size))) return;
    if (sigaltstack(&ss, NULL)) { free(ss.ss_sp); return; }
    pthread_setspecific(altstack_key, ss.ss_sp);
}

/* exit(): what the game printed just before is still in the pipe (the tee thread dies
   with the process) - copy it now and say that the process exited */
static void on_exit_drain(void)
{
    static const char msg[] = "\nprocess exiting (exit() called)\n";
    fflush(stdout); fflush(stderr);
    if (pipe_rd < 0 || log_fd < 0) return;
    drain();
    write_all(log_fd, msg, sizeof(msg) - 1);
    fsync(log_fd);
}

/* main(), always: the crash report's handler */
void crash_init(const char* version)
{
    struct sigaction sa;
    void* f;
    static const int sigs[] = { SIGSEGV, SIGABRT, SIGFPE, SIGBUS, SIGILL, SIGTRAP };
#ifdef __ANDROID__
    {
        Dl_info di;
        SDL_snprintf(crash_head, sizeof(crash_head), "recvx-enhanced-port %s crashed (Android, libmain.so at %p; offsets: llvm-addr2line -f -e libmain.so)\n",
                     version, dladdr((void*)crash_init, &di) ? di.dli_fbase : NULL);
    }
#elif defined(__APPLE__)
    {
        Dl_info di;
        SDL_snprintf(crash_head, sizeof(crash_head), "recvx-enhanced-port %s crashed (" APPLE_OS " arm64, image at %p; atos -arch arm64 -o recvx -l <image> <address>)\n",
                     version, dladdr((void*)crash_init, &di) ? di.dli_fbase : NULL);
    }
#elif UINTPTR_MAX > 0xFFFFFFFFu   /* a PIE, loaded anywhere: rip minus the image's base is what addr2line takes */
    {
        Dl_info di;
        SDL_snprintf(crash_head, sizeof(crash_head), "recvx-enhanced-port %s crashed (Linux x86_64, image at %p; rip - image: addr2line -f -e recvx; "
                     "backtrace lines: their +0x offsets)\n", version, dladdr((void*)crash_init, &di) ? di.dli_fbase : NULL);
    }
#else
    SDL_snprintf(crash_head, sizeof(crash_head), "recvx-enhanced-port %s crashed (Linux; addresses: addr2line -f -e recvx)\n", version);
#endif
    home_init();
    pthread_key_create(&altstack_key, altstack_free);
    crash_thread_init();
    backtrace(&f, 1);   /* loads what backtrace needs now, not in the handler */
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fatal;
    sa.sa_flags = SA_ONSTACK | SA_SIGINFO;
#ifdef __ANDROID__
    for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) sigaction(sigs[i], &sa, &crash_prev[sigs[i]]);
#else
    for (unsigned i = 0; i < sizeof(sigs) / sizeof(sigs[0]); i++) sigaction(sigs[i], &sa, NULL);
#endif
}

void log_start(const char* path)
{
    int p[2];
    t0 = SDL_GetTicksNS();
    /* (update.c update_relaunch: the restart after an update goes on in the same log) */
    log_fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC | (SDL_getenv("RECVX_LOG_APPEND") ? O_APPEND : O_TRUNC), 0644);
    if (log_fd < 0) { fprintf(stderr, "log: cannot write %s\n", path); return; }
#ifdef __APPLE__
    if (pipe(p) != 0 || fcntl(p[0], F_SETFD, FD_CLOEXEC) || fcntl(p[1], F_SETFD, FD_CLOEXEC)) {
#else
    if (pipe2(p, O_CLOEXEC) != 0) {
#endif
        close(log_fd); log_fd = -1; return; }
    fflush(stdout); fflush(stderr);
    console_fd = fcntl(2, F_DUPFD_CLOEXEC, 0);
    pipe_rd = p[0];
    dup2(p[1], 1);
    dup2(p[1], 2);
    close(p[1]);
    SDL_DetachThread(SDL_CreateThread(tee_thread, "log", NULL));
    atexit(on_exit_drain);
    host_log("log: writing %s\n", path);
}
#else
/* 32-bit: fixed image base (no ASLR): addresses map to functions with i686-w64-mingw32-addr2line -f -e recvx.exe;
   the Windows build keeps frame pointers (pc/CMakeLists.txt), so EBP (x64: RBP) is the frame chain */
static void out_handle(void* h, const char* p, size_t n) { DWORD w; WriteFile((HANDLE)h, p, (DWORD)n, &w, NULL); }

#if defined(_WIN64) && defined(__aarch64__)   /* FP (x29) is the frame chain, as RBP on x64 */
#define CRASH_HEAD_ARCH "aarch64"
#define CRASH_WIN "arm64"
#define CRASH_FRAME(c) ((uint64_t*)(c)->Fp)
#define CRASH_FMT "\nfatal exception 0x%08lX at 0x%016llX (sp 0x%016llX), frame chain:"
#define CRASH_PC_SP(c) (unsigned long long)(c)->Pc, (unsigned long long)(c)->Sp
#define CRASH_FMT_RET " 0x%016llX"
#define CRASH_RET(x) (unsigned long long)(x)
typedef uint64_t crash_word;
#elif defined(_WIN64)
#define CRASH_HEAD_ARCH "x86_64"
#define CRASH_WIN "x64"
#define CRASH_FRAME(c) ((uint64_t*)(c)->Rbp)
#define CRASH_FMT "\nfatal exception 0x%08lX at 0x%016llX (rsp 0x%016llX), frame chain:"
#define CRASH_PC_SP(c) (unsigned long long)(c)->Rip, (unsigned long long)(c)->Rsp
#define CRASH_FMT_RET " 0x%016llX"
#define CRASH_RET(x) (unsigned long long)(x)
typedef uint64_t crash_word;
#else
#define CRASH_HEAD_ARCH "i686"
#define CRASH_FRAME(c) ((uint32_t*)(c)->Ebp)
#define CRASH_FMT "\nfatal exception 0x%08lX at 0x%08lX (esp 0x%08lX), frame chain:"
#define CRASH_PC_SP(c) (unsigned long)(c)->Eip, (unsigned long)(c)->Esp
#define CRASH_FMT_RET " 0x%08X"
#define CRASH_RET(x) (x)
typedef uint32_t crash_word;
#endif

/* the report from the stack buffer through WriteFile (no stdio or heap: a crash may hold their locks) */
static void report(DWORD code, const CONTEXT* c)
{
    static LONG entered;
    crash_word* fp = CRASH_FRAME(c);
    char msg[512];
    int len;
    HANDLE f, err = GetStdHandle(STD_ERROR_HANDLE);
    if (InterlockedExchange(&entered, 1)) for (;;) Sleep(INFINITE);   /* another thread is writing the report */
    len = snprintf(msg, sizeof(msg), CRASH_FMT, code, CRASH_PC_SP(c));
    for (int i = 0; i < 32 && fp && !IsBadReadPtr(fp, 2 * sizeof(*fp)) && len < (int)sizeof(msg) - 16; i++, fp = (crash_word*)fp[0])
        len += snprintf(msg + len, sizeof(msg) - len, CRASH_FMT_RET, CRASH_RET(fp[1]));
    msg[len++] = '\n';
    out_handle(err, msg, (size_t)len);
    f = CreateFileA(crash_path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        out_handle(f, crash_head, strlen(crash_head));
        out_handle(f, msg + 1, (size_t)len - 1);
        last_dump(out_handle, f);
        FlushFileBuffers(f);
        CloseHandle(f);
        out_handle(err, "crash report written to recvx-crash.log\n", 41);
    }
}

static LONG WINAPI on_fatal(EXCEPTION_POINTERS* ep)
{
    report(ep->ExceptionRecord->ExceptionCode, ep->ContextRecord);
    return EXCEPTION_CONTINUE_SEARCH;
}

/* abort(), assert, std::terminate: SIGABRT, which never reaches the filter; reported as STATUS_FATAL_APP_EXIT at the handler */
static void on_abort(int sig)
{
    CONTEXT c;
    (void)sig;
    RtlCaptureContext(&c);
    report(0x40000015, &c);
}

void crash_thread_init(void)   /* (the filter runs on the faulting thread): room for it after a stack overflow */
{
    ULONG keep = 32768;
    SetThreadStackGuarantee(&keep);
}

/* main(), always: the crash report's handler */
void crash_init(const char* version)
{
#ifdef _WIN64   /* relocated anywhere (ASLR): an address minus the image's base plus 0x140000000 is what addr2line takes */
    snprintf(crash_head, sizeof(crash_head), "recvx-enhanced-port %s crashed (Windows " CRASH_WIN ", image at 0x%llX; addresses - image + 0x140000000: "
             CRASH_HEAD_ARCH "-w64-mingw32-addr2line -f -e recvx.exe)\n", version, (unsigned long long)(uintptr_t)GetModuleHandleW(NULL));
#else
    snprintf(crash_head, sizeof(crash_head), "recvx-enhanced-port %s crashed (Windows; addresses: " CRASH_HEAD_ARCH "-w64-mingw32-addr2line -f -e recvx.exe)\n", version);
#endif
    home_init();
    SetUnhandledExceptionFilter(on_fatal);
    signal(SIGABRT, on_abort);
    crash_thread_init();
}

void log_start(const char* path)
{
    wchar_t w[1024];   /* the path is UTF-8 (fileio.h) */
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024) || !_wfreopen(w, SDL_getenv("RECVX_LOG_APPEND") ? L"a" : L"w", stdout)) return;
    setvbuf(stdout, NULL, _IONBF, 0);
    _dup2(_fileno(stdout), 2);
    host_log("log: writing %s\n", path);
}
#endif
