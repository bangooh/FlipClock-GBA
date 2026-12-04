/* PC preview of the globe view */
#include <stdio.h>
#include <string.h>
#include "screens.h"
static u8 page[SCREEN_W * SCREEN_H];
static u16 pal[256];
static void save(const char *name)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        u16 c = pal[page[i]];
        unsigned char rgb[3] = {(c & 31) << 3, ((c >> 5) & 31) << 3, ((c >> 10) & 31) << 3};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
static int find(const char *n) { for (int i = 0; i < NUM_CITIES; i++) if (!strcmp(cities[i].name, n)) return i; return 0; }
int main(void)
{
    init_palette(pal);
    palette_globe(pal);
    static Tide tide;
    struct { const char *c; int h, m; } cases[] = {{"SEOUL", 14, 8}, {"MOSCOW", 21, 0}, {"ANCHORAGE", 9, 0}, {"SYDNEY", 14, 0}};
    for (int i = 0; i < 4; i++) {
        DateTime u = {2026, 12, 3, cases[i].h, cases[i].m, 0};
        s32 utc = dt_to_secs(&u);
        AstroInfo a;
        astro_compute(&a, &tide, find(cases[i].c), utc, i == 2);
        globe_set_options(0, 0); globe_begin(&a, utc, 0);
        while (!globe_step()) ;
        globe_begin(&a, utc, 100000); while (!globe_step()) ; globe_begin(&a, utc + 60, 200000);
        while (!globe_step()) ;
        globe_present(page, 0);
        char fn[32]; sprintf(fn, "globe_%d.ppm", i); save(fn);
    }
    return 0;
}
