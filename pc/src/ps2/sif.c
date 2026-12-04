/*
 * The IOP side on the host: the sound driver's memory and its calls. On the PS2 the EE reached the
 * driver over SIF (DMA into IOP memory, RPCs); here the decomp calls it directly (ps2_snddrv.c,
 * ps2_sg_sd.c under TARGET_PC): iop_write copies sound data from its host address into the
 * driver's memory, iop_rpc_dispatch runs a command buffer (audio/snd_iop.c), iop_read returns the
 * status block. The driver's memory keeps its 2 MB of IOP addresses: they are offsets the driver's
 * protocol hands back and forth (bank buffers, the status block, the address table), not host
 * addresses.
 */
#include "ps2_platform.h"
#include <string.h>
#include <stdio.h>

#define IOP_RAM_SIZE (2 * 1024 * 1024)
uint8_t iop_ram[IOP_RAM_SIZE];
static uint32_t iop_heap_top = 0x020000;  /* heap: 0x20000-0xFFFFF; 0x100000+ belongs to the sound driver */

int iop_rpc_dispatch(u_int server, u_int fno, void* send, int ssize, void* receive, int rsize);
void snd_iop_status(uint32_t iop_addr);

void* iop_ptr(uint32_t iop_addr) { return &iop_ram[iop_addr & (IOP_RAM_SIZE - 1)]; }

/* an IOP heap block (an IOP address; -1: none left) */
int iop_alloc(uint32_t size)
{
    uint32_t a = (iop_heap_top + 63) & ~63u;
    if (a + size > IOP_RAM_SIZE) { host_log("sif: IOP heap exhausted\n"); return -1; }
    iop_heap_top = a + size;
    return (int)a;
}

/* size cut at the end of IOP memory (a sound file's size from the disc or a mod: the copy stays in iop_ram) */
static uint32_t iop_size(uint32_t iop_addr, uint32_t size)
{
    uint32_t room = IOP_RAM_SIZE - (iop_addr & (IOP_RAM_SIZE - 1));
    if (size <= room) return size;
    static int warned;
    if (!warned++) host_log("sif: a transfer of %u bytes at IOP 0x%X runs past IOP memory: cut to %u\n", size, iop_addr, room);
    return room;
}

void iop_write(uint32_t iop_addr, const void* src, uint32_t size) { memcpy(iop_ptr(iop_addr), src, iop_size(iop_addr, size)); }

void iop_read(void* dst, uint32_t iop_addr, uint32_t size)
{
    snd_iop_status(iop_addr);   /* the sound driver's status block: brought up to date */
    memcpy(dst, iop_ptr(iop_addr), iop_size(iop_addr, size));
}

/* the boot sequence (ps2_dummy.c) and the transfer waits (ps2_sg_sd.c): nothing to do */
void sceSifInitRpc(u_int mode) { (void)mode; }
int  sceSifRebootIop(const char* img) { (void)img; return 1; }
int  sceSifSyncIop(void) { return 1; }
int  sceSifInitIopHeap(void) { return 0; }
int  sceSifLoadModule(const char* name, int args, const char* argp) { (void)args; (void)argp; host_log("sif: load module %s\n", name); return 0; }
int  sceFsReset(void) { return 0; }
int  sceSifDmaStat(u_int id) { (void)id; return -1; /* completed */ }
