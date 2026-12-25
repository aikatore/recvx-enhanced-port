/* The cores the game and render threads are kept on (android.c android_big_cores), from the cores' capacities: all but the
   slowest kind. Only where those are at least four, so the two threads never have to share one or two cores: a phone with
   one prime and three big cores beside its little ones gets the four; two big cores beside six little ones, or cores that
   are all the same: no mask (0), the scheduler's choice. tests/test_bigcores.c */
#pragma once
static inline unsigned long big_cores_mask(const long* cap, int n)
{
    unsigned long m = 0;
    long lo = cap[0];
    int k = 0;
    for (int i = 1; i < n; i++) if (cap[i] < lo) lo = cap[i];
    for (int i = 0; i < n; i++) if (cap[i] > lo) { m |= 1ul << i; k++; }
    return k < 4 ? 0 : m;
}
