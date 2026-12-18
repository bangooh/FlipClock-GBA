/* Check the actual dial, then verify that compositing place data cannot
 * overwrite any part of it, including its antialiased perimeter. */
#include "screens.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static _Alignas(4) u8 face[SCREEN_W * SCREEN_H], page[SCREEN_W * SCREEN_H];
static u16 pal[256];

int main(void)
{
    init_palette(pal);
    palette_analog(pal);
    DateTime d = {2026, 12, 18, 11, 59, 0};
    for (int s = 0; s < 60; ++s) {
        d.second = s;
        analog_face(face, &d);
        double angle = s * 6.283185307179586 / 60;
        int x = PLACE_X + (int)lround(41 * sin(angle));
        int y = PLACE_Y - (int)lround(41 * cos(angle));
        assert(pal[face[y * SCREEN_W + x]] == 31);
        assert(pal[face[0]] == 0);
        int white = 0;
        for (int p = 0; p < SCREEN_W * SCREEN_H; ++p)
            white += pal[face[p]] == 0x7fff;
        assert(white > 11000);
    }
    g_alarm_min = 23 * 60 + 59;
    s32 utc = dt_to_secs(&d);
    for (int i = 0; i < NUM_CITIES; ++i) {
        AstroInfo a;
        Tide tide;
        astro_compute(&a, &tide, i, utc, 0);
        a.local = d;
        a.dst = 1;  /* exercise the widest possible time row */
        a.illum = 100;
        a.sun.state = SUN_NORMAL;
        a.sun.rise = 11 * 60 + 55;
        a.sun.set = 23 * 60 + 55;
        for (int mode = 0; mode < 2; ++mode) {
            a.mode12 = mode;
            draw_analog(page, &a, 120);
            globe_name(page, 260);
            for (int y = -PLACE_RADIUS; y <= PLACE_RADIUS; ++y)
                for (int x = -PLACE_RADIUS; x <= PLACE_RADIUS; ++x) {
                    if (x*x + y*y > PLACE_RADIUS * (PLACE_RADIUS + 1)) continue;
                    int p = (PLACE_Y + y) * SCREEN_W + PLACE_X + x;
                    assert(page[p] == face[p]);
                }
        }
    }
    printf("PASS all 60 seconds, %d places, 12/24-hour modes with DST and alarm\n", NUM_CITIES);
    return 0;
}
