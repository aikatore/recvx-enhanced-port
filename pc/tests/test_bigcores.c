/* bigcores.h: the core mask on made-up phones (capacities as the kernel gives them, 1024 the fastest) */
#include "../src/host/bigcores.h"
#include <stdio.h>
static int fails;
static void check(const char* name, int n, const long* cap, unsigned long want)
{
    unsigned long m = big_cores_mask(cap, n);
    int k = __builtin_popcountl(m), ok = m == want && (!m || k >= 4);   /* (never fewer than four for the two threads) */
    printf("%-34s mask %#04lx, %d of %d cores%s\n", name, m, k, n, ok ? "" : "  WRONG");
    fails += !ok;
}
#define C(name, want, ...) do { const long c[] = { __VA_ARGS__ }; check(name, (int)(sizeof(c) / sizeof(c[0])), c, want); } while (0)
int main(void)
{
    C("4+4 (Snapdragon 7s Gen 2)", 0xF0, 439, 439, 439, 439, 1024, 1024, 1024, 1024);
    C("4+4, big ones first", 0x0F, 1024, 1024, 1024, 1024, 439, 439, 439, 439);
    C("4+3+1 (Snapdragon 8 Gen 1)", 0xF0, 325, 325, 325, 325, 828, 828, 828, 1024);
    C("1+3+4, prime first", 0x0F, 1024, 870, 870, 870, 250, 250, 250, 250);
    C("3+4+1 (Snapdragon 8 Gen 2)", 0xF8, 325, 325, 325, 828, 828, 828, 828, 1024);
    C("2+5+1 (Snapdragon 8 Gen 3)", 0xFC, 280, 280, 780, 780, 780, 780, 780, 1024);
    C("4+2+2 (Tensor)", 0xF0, 160, 160, 160, 160, 500, 500, 1024, 1024);
    C("6+2 (Helio G99, Snapdragon 695)", 0, 380, 380, 380, 380, 380, 380, 1024, 1024);
    C("6+2, all big (Snapdragon 8 Elite)", 0, 800, 800, 800, 800, 800, 800, 1024, 1024);
    C("6+1+1", 0, 300, 300, 300, 300, 300, 300, 900, 1024);
    C("4+1", 0, 300, 300, 300, 300, 1024);
    C("8 the same", 0, 1024, 1024, 1024, 1024, 1024, 1024, 1024, 1024);
    C("4 the same", 0, 1024, 1024, 1024, 1024);
    C("2+2", 0, 500, 500, 1024, 1024);
    /* the kernel took cores away (offline, or not in the app's core set) */
    if (!big_cores_enough(0xF0) || !big_cores_enough(0xF8) || big_cores_enough(0x70) || big_cores_enough(0x80) || big_cores_enough(0)) { printf("big_cores_enough WRONG\n"); fails++; }
    return fails != 0;
}
