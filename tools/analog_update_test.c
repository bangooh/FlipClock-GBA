/* Compare 12 hours of partial updates and discontinuous jumps to full renders.
 * cc -O2 -std=c11 -fno-strict-aliasing -DHOST_BUILD -DFLIPCLOCK_PROFILE -Isrc \
 *    src/analog.c tools/analog_update_test.c -o /tmp/analog-test
 * For direct comparison to v1.0.2, add -DANALOG_BASELINE and link its analog.o
 * compiled with -Danalog_face=baseline_face -Dpalette_analog=baseline_palette.
 */
#include "screens.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifdef ANALOG_BASELINE
extern void baseline_face(u8 *, const DateTime *);
#else
#define baseline_face analog_face
#endif

enum { N = SCREEN_W * SCREEN_H };
static _Alignas(4) u8 scr[N], pages[2][N], expected[N], mask[N];
unsigned fc_analog_bytes;

static void render(int t, int bp, int full)
{
    DateTime d = {2026, 12, 29, t / 3600 % 24, t / 60 % 60, t % 60};
    baseline_face(expected, &d);
    if (full) {
        /* A different view can overwrite the scratch buffer and this page. */
        memset(scr, 0xaa, N);
        memset(pages[bp], 0xcc, N);
    }
    fc_analog_bytes = 0;
    analog_update(scr, pages[bp], &d, bp, full);
    if (full) {
        assert(!memcmp(expected, scr, N));
        assert(!fc_analog_bytes);
        for (int i = 0; i < N; ++i)
            if (mask[i]) scr[i] = 201;
        memcpy(pages[bp], scr, N);
    } else {
#ifdef FLIPCLOCK_PROFILE
        assert(fc_analog_bytes > 0 && fc_analog_bytes < N && fc_analog_bytes % 4 == 0);
#endif
    }
    /* Model background labels right outside the circle on every side. */
    for (int i = 0; i < N; ++i)
        if (mask[i]) expected[i] = 201;
    assert(!memcmp(expected, scr, N));
    assert(!memcmp(expected, pages[bp], N));
}

int main(void)
{
    for (int i = 0; i < N; ++i) {
        int x = i % SCREEN_W - PLACE_X, y = i / SCREEN_W - PLACE_Y;
        mask[i] = x*x + y*y > PLACE_RADIUS * (PLACE_RADIUS + 1);
    }
    render(43198, 0, 1);
    render(43199, 1, 1);
    unsigned total = 0, peak = 0;
    for (int t = 0; t < 43200; ++t) {
        render(t, t & 1, 0);
        total += fc_analog_bytes;
        if (peak < fc_analog_bytes) peak = fc_analog_bytes;
    }
    puts("PASS 43,200 alternating-page ticks with identical dial and unchanged labels");
#ifdef FLIPCLOCK_PROFILE
    printf("Partial VRAM writes per tick in bytes: average %.2f, peak %u\n", total / 43200.0, peak);
#endif
    unsigned seed = 1;
    for (int i = 0; i < 4096; ++i) {
        seed = seed * 1664525u + 1013904223u;
        render((int)(seed % 86400), (int)(seed >> 31), i % 31 == 0);
    }
    puts("PASS 4,096 jumps with intermittent full refreshes and arbitrary page order");
    return 0;
}
