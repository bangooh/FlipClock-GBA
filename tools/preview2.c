/* PC preview of astro view, map picker and clock info line */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "screens.h"

static u8 page[SCREEN_W * SCREEN_H];
static u16 pal[256];
static u8 fa[FACE_SIZE], fb[FACE_SIZE];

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

int main(int argc, char **argv)
{
    init_palette(pal);
    DateTime u = {2026, 12, 3, 3, 52, 30};   /* 11:52 in KL */
    s32 utc = dt_to_secs(&u);
    static Tide tide;
    AstroInfo a;
    const char *names[] = {"SAINT MALO", "PIPELINE OAHU", "PORT KLANG", "JAKARTA", "BUSAN", "BELLS BEACH"};
    for (int i = 0; i < 6; i++) {
        astro_compute(&a, &tide, find(names[i]), utc, i == 1);
        draw_astro(page, &a);
        char fn[40]; sprintf(fn, "astro_%d.ppm", i); save(fn);
        
    }
    const char *mn[] = {"CHERATING", "MAVERICKS", "AUCKLAND"};
    for (int i = 0; i < 3; i++) {
        AstroInfo sel; astro_compute(&sel, &tide, find(mn[i]), utc, 0);
        MapInfo m = {find(mn[i]), utc, 1, &sel};
        draw_map(page, &m);
        char fn[40]; sprintf(fn, "map_%d.ppm", i); save(fn);
    }
    /* clock with new info line */
    astro_compute(&a, &tide, find("KUALA LUMPUR"), utc, 0);
    clear_page(page);
    build_face(fa, a.local.hour, AMPM_NONE, 0);
    build_face(fb, a.local.minute, AMPM_NONE, 0);
    draw_card(page, CARD0_X, fa, fa, -1);
    draw_card(page, CARD1_X, fb, fb, -1);
    InfoState st = {0};
    st.dt = a.local; st.weekday = weekday(a.local.year, a.local.month, a.local.day); st.has_rtc = 1;
    st.city = a.city->name; st.rise = a.sun.rise; st.set = a.sun.set; st.sun_state = a.sun.state;
    st.moon_q = a.moon_q; st.illum = a.illum;
    draw_info(page, &st); save("clock_info.ppm");
    st.show_hint = 1; draw_info(page, &st); save("clock_hint.ppm");
    return 0;
}
