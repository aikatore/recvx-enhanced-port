/* PC_SLOT's side table (pc/src/ps2/memory.c, 64-bit builds): a NULL cell (a read of a never-written slot) is dropped by
   a rebuild, written cells survive it, and pc_slot_tidy rebuilds once tombstones and new cells pass a quarter. Also
   ps2_dma_addr's constants: the EE scratchpad's addresses pass as they are (an unregistered pointer is fatal). */
#include "../src/ps2/memory.c"
#undef NDEBUG
#include <assert.h>
#define SLOT(base, off) (*(void**)pc_slot_cell((const char*)(base) + (off)))   /* (PC_SLOT: pc_prelude.h is not in this TU) */
#include <stdarg.h>

void host_fatal(const char* fmt, ...) { va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); abort(); }
void host_log(const char* fmt, ...) { (void)fmt; }

int main(void)
{
    static int area[40000];
    uint32_t i, used;
    assert(SLOT(area, 0) == NULL);   /* a read: a NULL cell for now */
    SLOT(area, 4) = &area[1];
    assert(slot_fresh == 2);
    pc_slot_compact();
    assert(slot_kept == 1 && slot_fresh == 0);   /* the NULL cell dropped */
    assert(SLOT(area, 4) == &area[1] && slot_fresh == 0);
    for (i = 2; i < 30000; i++) SLOT(area, 4 * i) = &area[i];
    pc_slot_clear(&area[2], 4 * (30000 - 2));   /* 29998 tombstones */
    pc_slot_tidy();
    for (i = used = 0; i < SLOT_CELLS; i++) used += slot_tab[i].key != NULL;
    assert(used == 1 && slot_tombs == 0 && SLOT(area, 4) == &area[1]);
    for (i = 0; i < 1000; i++) (void)SLOT(area, 4 * (i + 2));   /* reads under the threshold: kept until a rebuild */
    pc_slot_tidy();
    assert(slot_fresh == 1000);
    ps2_spr_base = 0x12340000;   /* (not one of the constants) */
    assert(ps2_dma_addr((void*)(uintptr_t)0x70003E80u) == 0x70003E80u);
    assert(ps2_dma_addr((void*)(uintptr_t)0xF0000000u) == 0xF0000000u);   /* (the SPR bit on 0x70000000: the emulated path) */
    assert(ps2_dma_addr((void*)(uintptr_t)0x80000010u) == 0x80000010u);
    printf("slot: ok\n");
    return 0;
}
