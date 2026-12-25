#ifndef _WIN32
#define _GNU_SOURCE
#endif
/*
 * PS2 address-space setup.
 *
 * Memory model (docs/ARCHITECTURE.md "Data model and memory"): the executable is linked at 0x30000000 so that
 * the EE's uncached / uncached-accelerated aliases (addr|0x20000000,
 * addr|0x30000000) are identities on every game object, and DMA tags can hold
 * plain 31-bit host addresses. The 16 KB scratchpad is mapped at its real EE
 * address, 0x70000000, or, when another program holds that, at a free address the
 * same rules hold for (spr_usable); the game reaches it through ps2_spr_base.
 */
#ifdef _WIN32
/* the PS2 kernel shim declares its own GetThreadId/CreateThread */
#define GetThreadId win_GetThreadId
#define CreateThread win_CreateThread
#include <windows.h>
#undef GetThreadId
#undef CreateThread
#endif
#include "ps2_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/mman.h>
#ifdef __APPLE__
#include <mach-o/loader.h>
extern const struct mach_header_64 _mh_execute_header;   /* the program's own image (the linker's symbol) */
#else
#include <link.h>
#endif
#include <unistd.h>
#include <pthread.h>
#endif

Ps2FakeRegs ps2_regs;

#ifndef __APPLE__
#ifdef __ANDROID__
/* Android: the game is libmain.so in the app's process (the executable is app_process): our image is the object
   that holds ps2_regs */
static int not_self(const struct dl_phdr_info* info)
{
    for (int i = 0; i < info->dlpi_phnum; i++)
        if (info->dlpi_phdr[i].p_type == PT_LOAD && (uintptr_t)&ps2_regs - (info->dlpi_addr + info->dlpi_phdr[i].p_vaddr) < info->dlpi_phdr[i].p_memsz) return 0;
    return 1;
}
#define NOT_SELF(info) not_self(info)
#else
#define NOT_SELF(info) (info->dlpi_name && info->dlpi_name[0]) /* main executable only */
#endif
#endif

/* (Apple: the constants and literals are linked into the writable data, pc/CMakeLists.txt: code-signed pages can't be made
   writable) */
#if !defined(_WIN32) && !defined(__APPLE__)
/* The decomp writes into string literals (no MMU protection on the EE). Make the
   executable's read-only data writable. */
static int unprotect_cb(struct dl_phdr_info* info, size_t sz, void* data)
{
    (void)sz; (void)data;
    if (NOT_SELF(info)) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)* ph = &info->dlpi_phdr[i];
#if UINTPTR_MAX > 0xFFFFFFFFu   /* (64-bit, a PIE: the data with relocations, made read-only after them, too) */
        if ((ph->p_type == PT_LOAD && !(ph->p_flags & PF_W) && !(ph->p_flags & PF_X)) || ph->p_type == PT_GNU_RELRO) {
#else
        if (ph->p_type == PT_LOAD && !(ph->p_flags & PF_W) && !(ph->p_flags & PF_X)) {
#endif
            uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
            uintptr_t a = (info->dlpi_addr + ph->p_vaddr) & ~(page - 1);
            uintptr_t e = info->dlpi_addr + ph->p_vaddr + ph->p_memsz;
            if (mprotect((void*)a, e - a, PROT_READ | PROT_WRITE) != 0) perror("mprotect(rodata)");
        }
    }
    return 1;
}
#endif

#ifdef __APPLE__
static void dma_image(void)   /* the data segments of the program's image */
{
    const struct mach_header_64* h = &_mh_execute_header;
    const struct load_command* lc = (const struct load_command*)(h + 1);
    uintptr_t slide = 0;
    for (uint32_t i = 0; i < h->ncmds; i++, lc = (const struct load_command*)((const char*)lc + lc->cmdsize)) {
        const struct segment_command_64* s = (const struct segment_command_64*)lc;
        if (lc->cmd != LC_SEGMENT_64) continue;
        if (!strcmp(s->segname, SEG_TEXT)) slide = (uintptr_t)h - s->vmaddr;   /* (the first segment with memory) */
        else if ((s->initprot & PROT_WRITE) && s->vmsize && !ps2_dma_region((void*)(s->vmaddr + slide), (uint32_t)s->vmsize))
            host_fatal("Cannot map game memory for the DMA.");
    }
}
#elif UINTPTR_MAX > 0xFFFFFFFFu && !defined(_WIN32)
static int dma_image_cb(struct dl_phdr_info* info, size_t sz, void* data)
{
    (void)sz; (void)data;
    if (NOT_SELF(info)) return 0;
    for (int i = 0; i < info->dlpi_phnum; i++)
        if (info->dlpi_phdr[i].p_type == PT_LOAD &&
            !ps2_dma_region((void*)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr), (uint32_t)info->dlpi_phdr[i].p_memsz))
            host_fatal("Cannot map game memory for the DMA.");
    return 1;
}
#endif

uintptr_t ps2_spr_base = PS2_SPR_EE;
#if UINTPTR_MAX > 0xFFFFFFFFu && !defined(_WIN32)
/* 64-bit: the scratchpad anywhere, 16 KB aligned. Nothing there needs a 32-bit address: the game reaches it through
   ps2_spr_base, the DMA by its EE address (ps2_dma_addr, ps2_dma_ptr). Apple's systems keep the low 4 GB unmapped, so it
   always is there; elsewhere a test aid (RECVX_SPR_FORCE=high) */
static void spr_high(void)
{
    void* p = NULL;
    if (posix_memalign(&p, PS2_SPR_SIZE, PS2_SPR_SIZE)) host_fatal("Cannot reserve game memory (16 KB).");
    memset(p, 0, PS2_SPR_SIZE);
    ps2_spr_base = (uintptr_t)p;
}
#endif
#ifdef __APPLE__
void ps2_memory_report(void) {}
#else
static char spr_who[512];   /* why the scratchpad moved: what holds 0x70000000 ("" unknown) */

/* What holds the scratchpad's EE address: on Windows usually a DLL another program injects, an overlay
   or an antivirus, so the player knows what to close */
static void spr_owner(void)
{
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((void*)(uintptr_t)PS2_SPR_EE, &mbi, sizeof(mbi)) && mbi.Type == MEM_IMAGE)
        GetModuleFileNameA((HMODULE)mbi.AllocationBase, spr_who, sizeof(spr_who));
#else
    FILE* f = fopen("/proc/self/maps", "r");
    char line[600];
    unsigned long a, e;
    while (f && fgets(line, sizeof(line), f))
        if (sscanf(line, "%lx-%lx", &a, &e) == 2 && a < PS2_SPR_EE + PS2_SPR_SIZE && e > PS2_SPR_EE) {
            char* p = strchr(line, '/');
            if (p) { p[strcspn(p, "\n")] = 0; snprintf(spr_who, sizeof(spr_who), "%s", p); }
            break;
        }
    if (f) fclose(f);
#endif
}

/* 16 KB at exactly a: read-write, or (guard) reserved without access. 0: something is there */
static int spr_map(uint32_t a, int guard)
{
#ifdef _WIN32
    void* p = VirtualAlloc((void*)(uintptr_t)a, PS2_SPR_SIZE, guard ? MEM_RESERVE : MEM_RESERVE | MEM_COMMIT, guard ? PAGE_NOACCESS : PAGE_READWRITE);
    if (p && p != (void*)(uintptr_t)a) { VirtualFree(p, 0, MEM_RELEASE); p = NULL; }   /* (rounded down to 64 KB) */
#else
    void* p = mmap((void*)(uintptr_t)a, PS2_SPR_SIZE, guard ? PROT_NONE : PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | (guard ? MAP_NORESERVE : 0), -1, 0);
    if (p == MAP_FAILED) p = NULL;
    else if (p != (void*)(uintptr_t)a) { munmap(p, PS2_SPR_SIZE); p = NULL; }   /* (a kernel before 4.17 takes it as a hint) */
#endif
    return p != NULL;
}

/* A scratchpad address the game's address handling keeps working with (docs/ARCHITECTURE.md "Data model
   and memory"): 16 KB aligned (SPR_ADDR ORs the offset in; ps2_dma_ptr and the DMA chains keep addr & 0x3FFF),
   not below 0x10000000 (ps2_dma_ptr: a physical address), not in the game's window 0x3xxxxxxx, and below
   0x7FFF0000 as 0x70000000: its pointers stay positive 32-bit ints (int and 64-bit long casts, offsets) */
static int spr_usable(uint32_t a)
{
#if UINTPTR_MAX > 0xFFFFFFFFu
    if (a < 0x40000000u) return 0;   /* (64-bit: 0x10000000..0x3FFFFFFF are the DMA handles, ps2_dma_region/ps2_dma_alloc) */
#endif
    return !(a & (PS2_SPR_SIZE - 1)) && a >= 0x10000000u && a >> 28 != 3 && a <= 0x7FFF0000u - PS2_SPR_SIZE;
}

/* the scratchpad at a, if a is usable and free; its SPR-bit alias a | 0x80000000 (what `ptr | 0x80000000` makes
   for the DMA) reserved, so no ps2_dma_alloc block, which ps2_dma_ptr checks first, can lie there */
static int spr_place(uint32_t a)
{
    if (!spr_usable(a) || !spr_map(a, 0)) return 0;
    spr_map(a | 0x80000000u, 1);   /* (taken: then by something that is not a DMA block) */
    ps2_spr_base = a;
    return 1;
}

/* the scratchpad: at 0x70000000, else the first free 64 KB step (Windows' allocation granularity) in
   0x7xxxxxxx (where even the EE's address arithmetic is unchanged), then 0x4..0x6xxxxxxx, then 0x1..0x2xxxxxxx.
   Test aids: RECVX_SPR_FORCE=any skips 0x70000000, =<address> takes exactly that one, =high (64-bit) one above 4 GB; RECVX_SPR_BLOCK[=bytes]
   first takes 0x70000000 (no access, 64 KB) as an injected DLL would */
static void spr_init(void)
{
    static const uint32_t from[] = { 0x70010000u, 0x40000000u, 0x10000000u }, to[] = { 0x7FFF0000u, 0x70000000u, 0x30000000u };
#if defined(__ANDROID__) || UINTPTR_MAX > 0xFFFFFFFFu
    /* (64-bit: the DMA handles are 0x10000000..0x3FFFFFFF (ps2_dma_region, ps2_dma_alloc): a scratchpad there would
       read as one of them; Android: also ART's heap there, and its boot image usually holds 0x70000000) */
#define SPR_RANGES 2
#else
#define SPR_RANGES 3
#endif
    const char* force = getenv("RECVX_SPR_FORCE");
    const char* block = getenv("RECVX_SPR_BLOCK");
    if (block) {
        uint32_t n = (uint32_t)strtoul(block, NULL, 0);
        n = n ? (n + 0xFFFFu) & ~0xFFFFu : 0x10000u;
#ifdef _WIN32
        VirtualAlloc((void*)(uintptr_t)PS2_SPR_EE, n, MEM_RESERVE, PAGE_NOACCESS);
#else
        mmap((void*)(uintptr_t)PS2_SPR_EE, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
#endif
    }
    if (!force && spr_map(PS2_SPR_EE, 0)) return;
#if UINTPTR_MAX > 0xFFFFFFFFu && !defined(_WIN32)
    if (force && !strcmp(force, "high")) { snprintf(spr_who, sizeof(spr_who), "RECVX_SPR_FORCE"); spr_high(); return; }
#endif
    if (force) snprintf(spr_who, sizeof(spr_who), "RECVX_SPR_FORCE");
    else spr_owner();
    if (force && strcmp(force, "any")) {
        uint32_t a = (uint32_t)strtoul(force, NULL, 0);
        if (!spr_place(a)) host_fatal("RECVX_SPR_FORCE=%s: not a free scratchpad address.", force);
        return;
    }
    for (int i = 0; i < SPR_RANGES; i++)
        for (uint32_t a = from[i]; a < to[i]; a += 0x10000u)
            if (spr_place(a)) return;
    if (spr_who[0]) host_fatal("Cannot reserve game memory at 0x%08X: it is used by\n%s\n\nand no other place is free. Close the program that adds it (an overlay or antivirus), or restart the computer.", PS2_SPR_EE, spr_who);
    host_fatal("Cannot reserve game memory (16 KB) at 0x%08X or anywhere else. Restart the computer and try again.", PS2_SPR_EE);
}

void ps2_memory_report(void)
{
    if (ps2_spr_base != PS2_SPR_EE)
        host_log("scratchpad at 0x%08llX: 0x%08X is used by %s\n", (unsigned long long)ps2_spr_base, PS2_SPR_EE, spr_who[0] ? spr_who : "a mapping without a name");
}

#endif

void ps2_memory_init(void)
{
#ifdef _WIN32
    spr_init();
    {   /* the decomp writes into string literals: make the image's read-only data sections writable */
        uint8_t* base = (uint8_t*)GetModuleHandleA(NULL);
        IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
        IMAGE_SECTION_HEADER* sh = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++, sh++) {
            DWORD old, ch = sh->Characteristics;
            if (!(ch & IMAGE_SCN_MEM_READ) || (ch & (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_EXECUTE))) continue;
            if (!VirtualProtect(base + sh->VirtualAddress, sh->Misc.VirtualSize, PAGE_READWRITE, &old))
                host_fatal("Cannot access game memory (%.8s).", (const char*)sh->Name);
        }
    }
#elif defined(__APPLE__)
    spr_high();
#else
    spr_init();
    dl_iterate_phdr(unprotect_cb, NULL);
#endif
#if UINTPTR_MAX == 0xFFFFFFFFu   /* 64-bit: no window (DMA addresses are handles: ps2_dma_addr) */
    {
        extern char ps2_window_probe;
        uintptr_t end = 0;
#ifdef _WIN32
        uint8_t* base = (uint8_t*)GetModuleHandleA(NULL);
        IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
        IMAGE_SECTION_HEADER* sh = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; i++, sh++)   /* not .reloc, .debug_*, nor the resources */
            if (!(sh->Characteristics & IMAGE_SCN_MEM_DISCARDABLE) && memcmp(sh->Name, ".rsrc", 6) && (uintptr_t)base + sh->VirtualAddress + sh->Misc.VirtualSize > end)
                end = (uintptr_t)base + sh->VirtualAddress + sh->Misc.VirtualSize;
#else
        extern char _end;
        end = (uintptr_t)&_end;
#endif
        if (((uintptr_t)&ps2_window_probe & 0x30000000u) != 0x30000000u)
            host_fatal("This game build has an invalid memory layout.");
        /* all static game memory (room arena, texture heap, ...) must lie in the window: the budgets
           in pc_prelude.h share the 256 MB up to 0x40000000 (docs/modding/ROOM_FORMAT.md "Limits and budgets") */
        if (end > 0x40000000u)
            host_fatal("This game build exceeds its memory limit (0x%08X).", (unsigned)end);
    }
#else
    {   /* the image (its static game memory: the room arena, the heaps, the packet buffers) gets DMA addresses */
#ifdef _WIN32
        uint8_t* base = (uint8_t*)GetModuleHandleA(NULL);
        IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
        if (!ps2_dma_region(base, nt->OptionalHeader.SizeOfImage)) host_fatal("Cannot map game memory for the DMA.");
#elif defined(__APPLE__)
        dma_image();
#else
        dl_iterate_phdr(dma_image_cb, NULL);
#endif
    }
#endif
}
char ps2_window_probe;

#if UINTPTR_MAX > 0xFFFFFFFFu
/* the calling thread's stack gets DMA addresses (the game thread: packets built in locals) */
void ps2_dma_thread_stack(void)
{
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION mbi;
    NT_TIB* tib = (NT_TIB*)NtCurrentTeb();
    if (!VirtualQuery(&mbi, &mbi, sizeof(mbi)) || !ps2_dma_region(mbi.AllocationBase, (uint32_t)((uintptr_t)tib->StackBase - (uintptr_t)mbi.AllocationBase)))
        host_fatal("Cannot map the game thread's stack for the DMA.");
#elif defined(__APPLE__)
    size_t n = pthread_get_stacksize_np(pthread_self());
    if (!ps2_dma_region((char*)pthread_get_stackaddr_np(pthread_self()) - n, (uint32_t)n))   /* (the address is the top) */
        host_fatal("Cannot map the game thread's stack for the DMA.");
#else
    pthread_attr_t at;
    void* lo;
    size_t n;
    if (pthread_getattr_np(pthread_self(), &at) || pthread_attr_getstack(&at, &lo, &n) || !ps2_dma_region(lo, (uint32_t)n))
        host_fatal("Cannot map the game thread's stack for the DMA.");
    pthread_attr_destroy(&at);
#endif
}
#endif

/* blocks of host memory outside the window that DMA reads (textures of our own: lang_glue.c), above the window
   (never a physical PS2 address below 0x10000000), which ps2_dma_ptr passes through as host pointers. One per
   slot; a new one replaces the slot's last. 64-bit: anywhere, slot k's DMA addresses are the handles
   0x30000000 + k * 16 MB (DMA_BLK_EE). */
#define DMA_SLOTS 16   /* (the plates, a file page, a font per language: lang_glue.c) */
#if UINTPTR_MAX == 0xFFFFFFFFu
static struct { uint32_t base, len; } dma_host[DMA_SLOTS];
#define DMA_BLK_HOST(i) ((void*)(uintptr_t)dma_host[i].base)
#else
static struct { uint32_t base, len; void* host; } dma_host[DMA_SLOTS];
#define DMA_BLK_EE(i) (0x30000000u + ((uint32_t)(i) << 24))
#define DMA_BLK_HOST(i) (dma_host[i].host)
#endif
static void dma_unmap(void* p, uint32_t len)
{
#ifdef _WIN32
    (void)len;
    VirtualFree(p, 0, MEM_RELEASE);
#else
    munmap(p, len);
#endif
}
void* ps2_dma_alloc(int slot, uint32_t len)
{
    void* p;
    if (slot < 0 || slot >= DMA_SLOTS) return NULL;
    if (dma_host[slot].base) {
        uint32_t n = dma_host[slot].len;
        dma_host[slot].len = 0;
        dma_unmap(DMA_BLK_HOST(slot), n);
        dma_host[slot].base = 0;
    }
    if (!len) return NULL;
#if UINTPTR_MAX > 0xFFFFFFFFu
    if (len > 1u << 24) return NULL;   /* (its handle range) */
#endif
#ifdef _WIN32
    p = VirtualAlloc(NULL, len, MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN, PAGE_READWRITE);
#else
    p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) p = NULL;
#endif
#if UINTPTR_MAX == 0xFFFFFFFFu
    if (p && (uintptr_t)p < 0x40000000u) { dma_unmap(p, len); p = NULL; }   /* (it would read as a PS2 address) */
    if (!p) return NULL;
    dma_host[slot].base = (uint32_t)(uintptr_t)p;
#else
    if (!p) return NULL;
    dma_host[slot].base = DMA_BLK_EE(slot);
    dma_host[slot].host = p;
#endif
    dma_host[slot].len = len;
    return p;
}

#if UINTPTR_MAX > 0xFFFFFFFFu
static void* dma_region_ptr(uint32_t addr);
#endif
/* DMA MADR/TADR/ADDR field -> host pointer */
void* ps2_dma_ptr(uint32_t addr)
{
#if UINTPTR_MAX == 0xFFFFFFFFu
    for (int i = 0; i < DMA_SLOTS; i++) if (addr - dma_host[i].base < dma_host[i].len) return (void*)(uintptr_t)addr;
#else
    for (int i = 0; i < DMA_SLOTS; i++) if (addr - dma_host[i].base < dma_host[i].len) return (char*)dma_host[i].host + (addr - dma_host[i].base);
#endif
    if (addr & 0x80000000u) return (void*)(uintptr_t)(ps2_spr_base | (addr & (PS2_SPR_SIZE - 1)));   /* SPR bit */
    if ((addr & 0xF0000000u) == PS2_SPR_EE) return (void*)(uintptr_t)(ps2_spr_base | (addr & (PS2_SPR_SIZE - 1)));   /* an EE scratchpad address */
#if UINTPTR_MAX > 0xFFFFFFFFu
    {   /* a handle of ps2_dma_addr */
        void* p = dma_region_ptr(addr);
        if (p) return p;
    }
#endif
#if UINTPTR_MAX == 0xFFFFFFFFu
    if (addr < 0x10000000u) addr |= 0x30000000u; /* physical address (masked with 0x0FFFFFFF) */
    return (void*)(uintptr_t)addr;
#else
    host_fatal("DMA address 0x%08X is not in any DMA region.", (unsigned)addr);
    return NULL;
#endif
}

#if UINTPTR_MAX > 0xFFFFFFFFu
/* 64-bit (docs/ARCHITECTURE.md "64-bit: pointers in the game's data").
   DMA addresses: a DMA tag has 32 bits for an address, the emulated path (RECVX_NATIVE3D=0) walks chains of them.
   There is no address window on 64-bit, so a host pointer the game hands the DMA (PS2_DMA_ADDR) becomes a handle:
   the regions registered here (the image's data, the heaps, the game thread's stack: ps2_dma_region) get handle
   ranges from 0x10000000 up, 16-byte steps kept (a quadword's address is a quadword's handle). The scratchpad's
   handle is its EE address, the ps2_dma_alloc blocks' are 0x30000000 + k * 16 MB; an EE scratchpad address given as
   a constant (0x70000000, the SPR bit) is one already. Anything else is fatal where it is converted. */
static struct { uintptr_t host; uint32_t len, ee; } dma_reg[16];
static int dma_reg_n;
static uint32_t dma_reg_next = 0x10000000u;
int ps2_dma_region(const void* p, uint32_t len)   /* 0: no handle range left */
{
    uint32_t a = dma_reg_next + ((uint32_t)(uintptr_t)p & 15u);
    if (dma_reg_n == 16 || (uint64_t)a + len > 0x30000000u) return 0;   /* (0x3xxxxxxx and up: physical aliases, the scratchpad) */
    dma_reg[dma_reg_n].host = (uintptr_t)p; dma_reg[dma_reg_n].len = len; dma_reg[dma_reg_n].ee = a;
    dma_reg_n++;
    dma_reg_next = (a + len + 15u) & ~15u;
    return 1;
}
static void* dma_region_ptr(uint32_t addr)
{
    for (int i = 0; i < dma_reg_n; i++)
        if (addr - dma_reg[i].ee < dma_reg[i].len) return (void*)(dma_reg[i].host + (addr - dma_reg[i].ee));
    return NULL;
}
uint32_t ps2_dma_addr(const void* p)
{
    uintptr_t a = (uintptr_t)p;
    for (int i = 0; i < dma_reg_n; i++)
        if (a - dma_reg[i].host < dma_reg[i].len) return dma_reg[i].ee + (uint32_t)(a - dma_reg[i].host);
    if (a - ps2_spr_base < PS2_SPR_SIZE) return PS2_SPR_EE | (uint32_t)(a & (PS2_SPR_SIZE - 1));
    for (int i = 0; i < DMA_SLOTS; i++)
        if (a - (uintptr_t)dma_host[i].host < dma_host[i].len) return dma_host[i].base + (uint32_t)(a - (uintptr_t)dma_host[i].host);
    if (a <= 0xFFFFFFFFu) {   /* an EE scratchpad address as a constant: 0x70000000 + off, the SPR bit (+ 0x70000000) + off */
        uint32_t e = (uint32_t)a & ~(0x80000000u | (PS2_SPR_SIZE - 1));
        if (e == PS2_SPR_EE || (e == 0 && (a & 0x80000000u))) return (uint32_t)a;
    }
    host_fatal("DMA from memory without a DMA address (%p).", p);   /* (a host pointer below 4 GB too: it would alias a handle) */
    return 0;
}

/* PC_SLOT's cells (pc_prelude.h): the pointer kept in a 4-byte slot of an untyped work area (or a texture name's
   texaddr), by the slot's address. Open addressing; pc_slot_clear (the allocators of such areas, the model
   conversions of disc64.c) removes the cells of what it clears, so a later area at the same address starts with NULL
   pointers as the PS2's calloc'd work did. A removed cell stays as a tombstone (no other cell moves: a cell PC_SLOT
   handed out stays valid while an allocator runs in the same expression) until pc_slot_compact rebuilds the table: at
   a room change, and at the start of a game frame (pc_slot_tidy, main.c) once tombstones and fresh cells pass a
   quarter of it. A miss makes a cell too (PC_SLOT is an lvalue: a read cannot be told from a write), so a NULL test of
   a never-written slot leaves a NULL cell; the rebuild drops every NULL cell (the same as none). The game thread only.
   ponytail: one fixed table of 64K cells (1 MB); grow it if a room ever fills it. */
#define SLOT_CELLS 65536u
#define SLOT_TOMB ((const void*)1)
static struct { const void* key; void* val; } slot_tab[SLOT_CELLS];
static uint32_t slot_tombs, slot_fresh, slot_kept;
static uint32_t slot_hash(const void* k) { return (uint32_t)(((uintptr_t)k >> 2) * 0x9E3779B97F4A7C15ull >> 48) & (SLOT_CELLS - 1); }
void** pc_slot_cell(const void* slot)
{
    uint32_t h = slot_hash(slot), n, free_at = SLOT_CELLS;
    for (n = 0; n < SLOT_CELLS; n++, h = (h + 1) & (SLOT_CELLS - 1)) {
        if (slot_tab[h].key == slot) return &slot_tab[h].val;
        if (slot_tab[h].key == SLOT_TOMB) { if (free_at == SLOT_CELLS) free_at = h; continue; }
        if (!slot_tab[h].key) { if (free_at == SLOT_CELLS) free_at = h; break; }
    }
    if (free_at == SLOT_CELLS) host_fatal("Too many pointers in work areas.");
    if (slot_tab[free_at].key == SLOT_TOMB) slot_tombs--;
    slot_fresh++;
    slot_tab[free_at].key = slot;
    slot_tab[free_at].val = NULL;
    return &slot_tab[free_at].val;
}
void pc_slot_clear(const void* p, size_t n)
{
    const char* a = (const char*)((uintptr_t)p & ~(uintptr_t)3);
    for (; a < (const char*)p + n; a += 4) {
        uint32_t h = slot_hash(a), k;
        for (k = 0; k < SLOT_CELLS && slot_tab[h].key; k++, h = (h + 1) & (SLOT_CELLS - 1))
            if (slot_tab[h].key == a) { slot_tab[h].key = SLOT_TOMB; slot_tab[h].val = NULL; slot_tombs++; break; }
    }
}
void pc_slot_compact(void)
{
    static struct { const void* key; void* val; } live[SLOT_CELLS];
    uint32_t n = 0, i;
    if (!slot_tombs && !slot_fresh) return;
    for (i = 0; i < SLOT_CELLS; i++)
        if (slot_tab[i].key && slot_tab[i].key != SLOT_TOMB && slot_tab[i].val) { live[n].key = slot_tab[i].key; live[n++].val = slot_tab[i].val; }
    memset(slot_tab, 0, sizeof(slot_tab));
    slot_tombs = 0;
    for (i = 0; i < n; i++) *pc_slot_cell(live[i].key) = live[i].val;
    slot_fresh = 0;
    slot_kept = n;
}
void pc_slot_tidy(void)
{
    static int said;
    uint32_t t = slot_tombs, f = slot_fresh;
    if (t + f <= SLOT_CELLS / 4) return;
    pc_slot_compact();
    if (said++ < 4) host_log("slot: table rebuilt at a frame start (%u tombstones, %u new cells): %u cells kept\n", t, f, slot_kept);
}
#endif
