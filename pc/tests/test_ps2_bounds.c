/* Copies the emulated PS2 side makes with sizes from data (review 8 core P2-1, P2-2; built with AddressSanitizer on Linux):
   vif.c vu1_xgkick hands GIF tags in VU1 memory to the GS (a tag of more qwords than VU memory holds overflowed the
   static copy buffer of a wrapping tag); sif.c iop_write / iop_read copy into and out of the 2 MB of IOP memory. */
#include "ps2_platform.h"
#include "vu0.h"
#include <stdio.h>

VuState g_vu1 = { .mem_mask = 0x3FF };
static uint32_t got_qwc, got[4 * 2];
void gs_gif_transfer(int path, const uint32_t* d, uint32_t qwc) { (void)path; got_qwc = qwc; memcpy(got, d, sizeof got); }
void vu1_callms(int addr) { (void)addr; }
void host_log(const char* f, ...) { (void)f; }
#include "../src/ps2/vif.c"
int iop_rpc_dispatch(u_int server, u_int fno, void* send, int ssize, void* receive, int rsize) { (void)server; (void)fno; (void)send; (void)ssize; (void)receive; (void)rsize; return 0; }
void snd_iop_status(uint32_t iop_addr) { (void)iop_addr; }
#include "../src/ps2/sif.c"

#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
    g_vu1.mem[0].u[0] = 0x1234;
    g_vu1.mem[100].u[0] = 3 | 1u << 15;   /* NLOOP 3, EOP; PACKED, NREG 1: 3 qwords after it */
    g_vu1.mem[100].u[1] = 1u << 28;
    vu1_xgkick(g_vu1.mem, 100, 0x3FF);
    CHECK(got_qwc == 4 && got[0] == g_vu1.mem[100].u[0]);
    g_vu1.mem[1022].u[0] = 2 | 1u << 15;  /* wraps: the tag, 1023, then 0 */
    g_vu1.mem[1022].u[1] = 1u << 28;
    vu1_xgkick(g_vu1.mem, 1022, 0x3FF);
    CHECK(got_qwc == 3 && got[0] == g_vu1.mem[1022].u[0]);
    g_vu1.mem[1023].u[0] = 2000 | 1u << 15;   /* 2000 qwords: more than VU memory, cut to it, wrapped */
    g_vu1.mem[1023].u[1] = 1u << 28;
    vu1_xgkick(g_vu1.mem, 1023, 0x3FF);
    CHECK(got_qwc == 1024 && got[0] == g_vu1.mem[1023].u[0] && got[4] == 0x1234);
    {   /* a transfer past the end of IOP memory: cut there */
        static uint8_t src[64], dst[64];
        memset(src, 0x5A, sizeof src);
        memset(dst, 0, sizeof dst);
        iop_write(IOP_RAM_SIZE - 16, src, sizeof src);
        iop_read(dst, IOP_RAM_SIZE - 16, sizeof dst);
        CHECK(dst[15] == 0x5A && dst[16] == 0 && iop_ram[IOP_RAM_SIZE - 1] == 0x5A && iop_ram[0] == 0);
        iop_write(0x100000, src, 64);   /* (in range: whole) */
        CHECK(((uint8_t*)iop_ptr(0x100000))[63] == 0x5A);
    }
    printf("ps2 bounds: ok\n");
    return 0;
}
