/* RECVX_GLIBC_COMPAT (Linux): definitions in the executable for glibc symbols newer than 2.34,
   so it does not need them from the system's glibc (docs/BUILDING.md "Running on older distributions (glibc)").
   - __isoc23_*: glibc 2.38 headers redirect scanf/strtol to these under C23 or _GNU_SOURCE
     (SDL, ImGui, miniupnpc); here they call the classic functions (no 0b prefix: unused).
   - strlcpy & co. (2.38): SDL uses them when the build system has them.
   - _dl_find_object (2.35): the static libgcc unwinder; the system's if it has one, else found through
     dl_iterate_phdr (native BioRand's module throws C++ exceptions inside itself, pc/biorand/capi.cpp).
   - arc4random (2.36): the static libstdc++'s std::random_device names it (native BioRand's module links libstdc++;
     nothing there calls it).
   Compiled as C11 without _GNU_SOURCE, so the calls below are not redirected themselves. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <link.h>
#include <sys/random.h>

#if __GLIBC_USE(C23_STRTOL)
#error "glibc_compat.c must be compiled without C23/_GNU_SOURCE (it would call itself)"
#endif

int __isoc23_sscanf(const char* s, const char* f, ...)
{
    va_list ap;
    int r;
    va_start(ap, f);
    r = vsscanf(s, f, ap);
    va_end(ap);
    return r;
}
int __isoc23_fscanf(FILE* fp, const char* f, ...)
{
    va_list ap;
    int r;
    va_start(ap, f);
    r = vfscanf(fp, f, ap);
    va_end(ap);
    return r;
}
int __isoc23_vsscanf(const char* s, const char* f, va_list ap) { return vsscanf(s, f, ap); }
long __isoc23_strtol(const char* s, char** e, int b) { return strtol(s, e, b); }
long long __isoc23_strtoll(const char* s, char** e, int b) { return strtoll(s, e, b); }
unsigned long __isoc23_strtoul(const char* s, char** e, int b) { return strtoul(s, e, b); }
unsigned long long __isoc23_strtoull(const char* s, char** e, int b) { return strtoull(s, e, b); }
long __isoc23_wcstol(const wchar_t* s, wchar_t** e, int b) { return wcstol(s, e, b); }

size_t strlcpy(char* d, const char* s, size_t n)
{
    size_t l = strlen(s);
    if (n) { size_t k = l < n - 1 ? l : n - 1; memcpy(d, s, k); d[k] = 0; }
    return l;
}
size_t strlcat(char* d, const char* s, size_t n)
{
    size_t dl = strnlen(d, n);
    return dl == n ? n + strlen(s) : dl + strlcpy(d + dl, s, n - dl);
}
size_t wcslcpy(wchar_t* d, const wchar_t* s, size_t n)
{
    size_t l = wcslen(s);
    if (n) { size_t k = l < n - 1 ? l : n - 1; wmemcpy(d, s, k); d[k] = 0; }
    return l;
}
size_t wcslcat(wchar_t* d, const wchar_t* s, size_t n)
{
    size_t dl = 0;
    while (dl < n && d[dl]) dl++;
    return dl == n ? n + wcslen(s) : dl + wcslcpy(d + dl, s, n - dl);
}

/* glibc < 2.35: the object holding pc and its PT_GNU_EH_FRAME, as glibc's own would give them (struct dl_find_object's
   first fields: flags, map start and end, link map, eh_frame; i386 also the GOT as eh_dbase, as libgcc's own
   dl_iterate_phdr search takes it: "On IA-32, _DYNAMIC is writable and GLIBC has relocated it"; elsewhere a reserved
   field, left 0) */
typedef struct { unsigned long long flags; void *start, *end, *map, *eh_frame, *dbase; } FindObj;
/* link.h's struct dl_phdr_info and dl_iterate_phdr (declared there only with _GNU_SOURCE; their first fields, as since 2.2.4) */
struct phdr_info { ElfW(Addr) dlpi_addr; const char* dlpi_name; const ElfW(Phdr)* dlpi_phdr; ElfW(Half) dlpi_phnum; };
extern int dl_iterate_phdr(int (*cb)(struct phdr_info* info, size_t size, void* ud), void* ud);
static int find_obj(struct phdr_info* info, size_t size, void* ud)
{
    FindObj* f = ud;
    uintptr_t pc = (uintptr_t)f->start, lo = UINTPTR_MAX, hi = 0;
    void* eh = NULL;
    int hit = 0;
    (void)size;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)* ph = &info->dlpi_phdr[i];
        uintptr_t a = info->dlpi_addr + ph->p_vaddr;
        if (ph->p_type == PT_GNU_EH_FRAME) eh = (void*)a;
#ifdef __i386__
        if (ph->p_type == PT_DYNAMIC)
            for (const ElfW(Dyn)* d = (const ElfW(Dyn)*)a; d->d_tag != DT_NULL; d++)
                if (d->d_tag == DT_PLTGOT) f->dbase = (void*)d->d_un.d_ptr;
#endif
        if (ph->p_type != PT_LOAD) continue;
        if (a < lo) lo = a;
        if (a + ph->p_memsz > hi) hi = a + ph->p_memsz;
        hit |= pc >= a && pc < a + ph->p_memsz;
    }
    if (!hit) { f->dbase = NULL; return 0; }
    f->start = (void*)lo, f->end = (void*)hi, f->eh_frame = eh, f->map = NULL;
    return 1;
}

extern void* dlvsym(void* handle, const char* name, const char* version);
int _dl_find_object(void* pc, void* result)
{
    static int (*sys)(void*, void*);
    static int looked;
    FindObj f = { 0, pc, NULL, NULL, NULL, NULL };
    if (!looked) { sys = (int (*)(void*, void*))dlvsym((void*)-1l /* RTLD_NEXT */, "_dl_find_object", "GLIBC_2.35"); looked = 1; }
    if (sys) return sys(pc, result);
    if (!dl_iterate_phdr(find_obj, &f) || !f.eh_frame) return -1;
    memcpy(result, &f, sizeof(f));
    return 0;
}

uint32_t arc4random(void)
{
    uint32_t v = 0;
    if (getrandom(&v, sizeof(v), 0) != (ssize_t)sizeof(v)) v ^= (uint32_t)(uintptr_t)&v;
    return v;
}
