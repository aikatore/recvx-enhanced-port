/* The smallest .cvxm the loader takes, built in memory for the tests (test_parsers.c, fuzz_parsers.c); needs put16/put32
   (little-endian stores) defined before it. */
#include <stdint.h>
#include <string.h>

#define BODY 80   /* the MLB's offsets count from here: 60 (chunk size) + 4, its 16-byte header */
enum { TL = 0, NAMES = 8, NAME = 20, OBJS = 32, MODEL = 144, VL = 176, PL = 336, CSZ = 16 + 382, TOFF = 512, SOFF = 912, SIZE = SOFF + 3 * 44 };
/* the smallest model the loader takes: 2 objects, the pelvis's mesh of 3 vertices and one strip, a 4-bit 4x4 texture */
static void mk_cvxm(uint8_t* f)
{
    uint8_t* b = f + BODY;
    float r = -1.0f;
    memset(f, 0, SIZE);
    memcpy(f, "RXIM", 4); put32(f + 4, 3); put32(f + 8, 60); put32(f + 12, TOFF); put32(f + 16, SOFF); put32(f + 20, 3); put32(f + 24, 2);
    memset(f + 28, 255, 5);
    put32(f + 60, CSZ);
    memcpy(f + 64, "MDL\xbc", 4); put16(f + 68, 16); put16(f + 70, 2); put32(f + 72, TL); put32(f + 76, OBJS);
    put32(b + TL, NAMES); put32(b + TL + 4, 1);
    put32(b + NAMES, NAME);
    memcpy(b + NAME, "imp00", 6);
    put32(b + OBJS + 4, 0xFFFFFFFFu); put32(b + OBJS + 44, OBJS + 0x34); put32(b + OBJS + 48, 0xFFFFFFFFu);
    put32(b + OBJS + 0x34 + 4, MODEL); put32(b + OBJS + 0x34 + 44, 0xFFFFFFFFu); put32(b + OBJS + 0x34 + 48, 0xFFFFFFFFu);
    put32(b + MODEL, VL); put32(b + MODEL + 4, PL); memcpy(b + MODEL + 20, &r, 4);
    b[VL] = 51; put16(b + VL + 2, (60 + 3 * 32) / 4); put16(b + VL + 6, 3);
    {   /* material, texture 0, one strip (Uvh) of the 3 vertices, the end */
        static const uint8_t pl[46] = { 0x13, 0x25, 4, 0, 1, 2, 3, 4, 5, 6, 7, 8, 0x08, 0x04, 0x00, 0x40,
            0x42, 0x12, 11, 0, 1, 0, 3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0xFF, 0, 0, 0 };
        memcpy(b + PL, pl, sizeof(pl));
    }
    put32(f + 64 + CSZ, 0xFFFFFFFFu);
    {   /* the TIM2 chunk: header 0x100 (the picture header at 0x80), 8 bytes of pixels, a 16-entry CLUT */
        uint8_t* a = f + TOFF + 32;
        put32(f + TOFF, 0x324D4954u); put32(f + TOFF + 4, 0x100 + 8 + 64);
        put32(a + 0x84, 64); put32(a + 0x88, 8); a[0x93] = 4; put16(a + 0x94, 4); put16(a + 0x96, 4);
        put32(a + 0x100 + 8 + 64, 0xFFFFFFFFu);
    }
    for (int v = 0; v < 3; v++) { float w = 1; f[SOFF + 44 * v + 24] = 1; memcpy(f + SOFF + 44 * v + 28, &w, 4); }
}

