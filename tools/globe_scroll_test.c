/* Framebuffer regression: build with HOST_BUILD, linking render/screens/astro/tide/globe.
 * Define BASELINE only against the pre-fix sources to demonstrate the old bug. */
#include "screens.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { X = 152, Y = 43, W = 80, H = 12 };
static _Alignas(4) u8 page[2][SCREEN_W * SCREEN_H];
static u16 pal[256];

static void present(u8 *p, int frame)
{
#ifdef BASELINE
    (void)frame;
    globe_present(p);
#else
    globe_present(p, frame);
#endif
}
static void scroll(u8 *p, int frame)
{
#ifdef BASELINE
    g_frame = frame;
    globe_name(p);
#else
    globe_name(p, frame);
#endif
}
static void grab(u8 *b, const u8 *p)
{
    for (int i = 0; i < H; i++) memcpy(b + i * W, p + (Y + i) * SCREEN_W + X, W);
}
static void render(const AstroInfo *a, s32 utc, int vframe)
{
    globe_begin(a, utc, vframe);
    int steps = 0;
    while (!globe_step()) { ++steps; assert(steps < 1000); }
}
static int orange(const u8 *b)
{
    int n = 0;
    for (int i = 0; i < W * H; i++) n += b[i] > RAMP_ACCENT && b[i] < RAMP_ACCENT + 16;
    return n;
}
static void dump(const char *prefix, const char *tag, u8 *p)
{
    if (!prefix) return;
    char name[128];
    snprintf(name, sizeof name, "%s-%s.ppm", prefix, tag);
    FILE *fp = fopen(name, "wb");
    assert(fp);
    fprintf(fp, "P6 %d %d 255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        u16 c = pal[p[i]];
        fputc((c & 31) * 255 / 31, fp);
        fputc(((c >> 5) & 31) * 255 / 31, fp);
        fputc(((c >> 10) & 31) * 255 / 31, fp);
    }
    fclose(fp);
}
int main(int argc,char **argv)
{
    init_palette(pal); palette_globe(pal);
    int city = 0, short_city = -1;
    for (int i = 0; i < NUM_CITIES; i++) {
        if (text_width(cities[i].name) > text_width(cities[city].name)) city = i;
        if (!strcmp(cities[i].name,"SEOUL")) short_city = i;
    }
    assert(short_city >= 0 && text_width(cities[city].name) > W);
    const s32 utc = dt_to_secs(&(DateTime){2026,12,4,4,8,0});
    AstroInfo a, seoul;
    astro_compute(&a, NULL, city, utc, 0);
    astro_compute(&seoul, NULL, short_city, utc, 0);
    render(&a, utc, 0); present(page[0], 0);
    const int cycle = 90 + 2 * (text_width(a.city->name) + 24);
    int phase_mismatches = 0, cases = 0;
    const int phases[] = {0, 1, 89, 90, 119, 120, 121, 122, 153, cycle-1, cycle, cycle+1};
    u8 first[W*H], expected[W*H], turning[W*H], settled[W*H];
    for (unsigned i = 0; i < sizeof phases / sizeof *phases; i++) {
        const int frame = phases[i], next = (i + 1) & 1;
        render(&a, utc, 1000 + i);
        present(page[next], frame);
        grab(first, page[next]);
        if (frame == 121) dump(argc > 1 ? argv[1] : NULL,"odd-flip",page[next]);
        scroll(page[next], frame & ~1);
        grab(expected, page[next]);
        if (frame == 121) dump(argc > 1 ? argv[1] : NULL,"correct-phase",page[next]);
        phase_mismatches += !!memcmp(first,expected,sizeof first);
        ++cases;
    }
    render(&seoul, utc, 2000);
    assert(globe_animating());
    present(page[1], 121);
    scroll(page[1], 120);
    grab(turning, page[1]);
    render(&seoul, utc, 2500);
    assert(!globe_animating());
    present(page[0], 121);
    grab(settled,page[0]);
    assert(orange(settled) > 0);
    scroll(page[0],120);
    grab(expected,page[0]);
    assert(!memcmp(expected,settled,sizeof expected));
    printf("%s (%d px), %d phases, mismatches=%d, stale name pixels during turn=%d\n",
        a.city->name,text_width(a.city->name),cases,phase_mismatches,orange(turning));
#ifdef BASELINE
    assert(phase_mismatches > 0 && orange(turning) > 0);
#else
    assert(phase_mismatches == 0 && orange(turning) == 0);
#endif
}
