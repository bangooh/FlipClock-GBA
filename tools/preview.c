/* PC preview: renders sample frames to PPM so the layout can be checked
 * without hardware. Build: cc -DHOST_BUILD -I../src preview.c ../src/render.c */
#include <stdio.h>
#include "render.h"

static u8 page[SCREEN_W * SCREEN_H];
static u16 pal[256];
static u8 fo[2][FACE_SIZE], fn[2][FACE_SIZE];

static void save(const char *name)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        u16 c = pal[page[i]];
        unsigned char rgb[3] = {(unsigned char)((c & 31) << 3), (unsigned char)(((c >> 5) & 31) << 3),
                                (unsigned char)(((c >> 10) & 31) << 3)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

int main(void)
{
    init_palette(pal);
    InfoState st = {{2026, 12, 3, 11, 59, 42}, 4, 1, 0, 0, 1, 0};

    build_face(fo[0], 11, AMPM_NONE, 0);
    build_face(fo[1], 59, AMPM_NONE, 0);
    build_face(fn[0], 12, AMPM_NONE, 0);
    build_face(fn[1], 0, AMPM_NONE, 0);

    clear_page(page);
    draw_card(page, CARD0_X, fo[0], fo[0], -1);
    draw_card(page, CARD1_X, fo[1], fo[1], -1);
    draw_info(page, &st);
    save("f_static.ppm");

    int frames[] = {3, 7, 11, 15};
    for (int i = 0; i < 4; i++) {
        clear_page(page);
        draw_card(page, CARD0_X, fo[0], fn[0], frames[i]);
        draw_card(page, CARD1_X, fo[1], fn[1], frames[i]);
        st.show_hint = 0;
        st.dt.second = 59;
        draw_info(page, &st);
        char name[32];
        sprintf(name, "f_anim%d.ppm", i);
        save(name);
    }

    /* 12h + set mode */
    build_face(fn[0], 7, AMPM_PM, 1);
    build_face(fn[1], 5, AMPM_NONE, 0);
    st.set_mode = 1;
    st.set_field = 3;
    st.mode12 = 1;
    clear_page(page);
    draw_card(page, CARD0_X, fn[0], fn[0], -1);
    draw_card(page, CARD1_X, fn[1], fn[1], -1);
    draw_info(page, &st);
    save("f_set.ppm");

    st.set_mode = 0;
    st.has_rtc = 0;
    st.dt.second = 13;
    draw_info(page, &st);
    save("f_nortc.ppm");
    return 0;
}
