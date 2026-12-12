/* The touch d-pad's direction (touch_dpad_dir, pc/src/host/touch.h; TM_DPAD screens): the 8 directions at their sector's
   centre and 20 degrees to either side, at half the stick's travel, at it and with the finger 2x and 3x past it (the
   sectors must stay 45 degrees wide however far the finger slides), and nothing inside a third of the travel. */
#include "../src/host/touch.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
    /* clockwise from up (screen y grows down): 1 up, 2 right, 4 down, 8 left */
    static const unsigned want[8] = { 1, 1 | 2, 2, 2 | 4, 4, 4 | 8, 8, 8 | 1 };
    static const float dist[4] = { 0.5f, 1, 2, 3 };
    const float pi = 3.14159265f;
    for (int k = 0; k < 8; k++)
        for (int d = 0; d < 4; d++)
            for (int off = -20; off <= 20; off += 20) {
                float a = (k * 45 + off) * pi / 180;
                unsigned got = touch_dpad_dir(dist[d] * sinf(a), -dist[d] * cosf(a));
                if (got != want[k]) printf("dir %d at %.1fx travel, %+d deg: got %u\n", k, dist[d], off, got);
                CHECK(got == want[k]);
            }
    CHECK(touch_dpad_dir(0, 0) == 0);
    CHECK(touch_dpad_dir(0.3f, 0) == 0);
    printf("touch d-pad ok\n");
    return 0;
}
