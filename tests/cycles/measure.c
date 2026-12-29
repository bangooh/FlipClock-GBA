/* mGBA only. This replaces main in a temporary instrumented build.
 * The release startup, allocator, display mode, ROM wait states and ARM/Thumb
 * flags are retained. Disable IRQs and omit input, RTC, sound and flash I/O. */
#include "app.h"

extern volatile u16 key_irq_prev;
extern volatile u16 key_latch;
extern void profile_select(float lat, int half);
#define TM0       (*(volatile u16 *)0x04000100)
#define TM1       (*(volatile u16 *)0x04000104)
#define TM0_CTRL  (*(volatile u16 *)0x04000102)
#define TM1_CTRL  (*(volatile u16 *)0x04000106)
#define BENCH_MAGIC 0xF17C0102u
volatile u32 bench_out[32];

static __attribute__((noinline)) u32 ticks(void)
{
    unsigned h, l;
    do {
        h = TM1;
        l = TM0;
    } while (h != TM1);
    return (h << 16) | l;
}

static void record(int *k, u32 start, unsigned n)
{
    const u32 end = ticks();
    bench_out[(*k)++] = end - start;
    bench_out[(*k)++] = n;
}

static void place_tick(AstroInfo *a, int analog, int i)
{
    int bp = i & 1;
    u8 *page = bp ? VRAM_PAGE1 : VRAM_PAGE0;
    g_frame = 100 + i * 2;
    g_scrolling = 0;
#if BENCH_NEW
    draw_place_page(page, a, g_frame, bp, analog, i == 0);
#else
    if (analog) draw_analog(page, a, g_frame);
    else draw_astro(page, a);
#endif
}

static void info_tick(InfoState *st, InfoState *old, int i)
{
    int bp = i & 1;
    u8 *page = bp ? VRAM_PAGE1 : VRAM_PAGE0;
    st->dt.second = 15 + i;
#if BENCH_NEW
    draw_info_update(page, st, &old[bp]);
#else
    if (!info_equal(st, &old[bp])) {
        draw_info(page, st);
        old[bp] = *st;
    }
#endif
}

int main(void)
{
    /* Keep regular code and data linked. Benchmark builds only run on mGBA
       with no keys held. */
    if (!(REG_KEYINPUT & KEY_START)) return regular_main();
    REG_IME = 0;
    REG_WAITCNT = 0x4317;
    REG_DISPCNT = 0x0080;
    init_palette(PAL_BG_MEM);
    clear_page(VRAM_PAGE0);
    clear_page(VRAM_PAGE1);
    REG_DISPCNT = 0x0404;
    TM0_CTRL = 0;
    TM1_CTRL = 0;
    TM0 = TM1 = 0;
    TM1_CTRL = 0x84;  /* cascade */
    TM0_CTRL = 0x80;  /* CPU clock */

    /* Check that the cascaded pair counts one hardware frame in cycles. */
    while (REG_VCOUNT != 160) {}
    u32 frame_start = ticks();
    while (REG_VCOUNT == 160) {}
    while (REG_VCOUNT != 160) {}
    u32 frame_cycles = ticks() - frame_start;
    if (frame_cycles < 280796 || frame_cycles > 280996) {
        bench_out[0] = frame_cycles;
        return 1;
    }

    int k = 1;
    u32 start;
    const int n = 40;
    const int seoul = 586, puerto = 48;
    const s32 utc = dt_to_secs(&(DateTime){2026,12,29,3,14,15});
    AstroInfo a;
    astro_compute(&a, &tide_cur, seoul, utc, 0);
    if (a.local.hour != 12 || a.local.minute != 14) return 2;
    start = ticks();
    for (int i = 0; i < 2; ++i) {
        a.local.second = 15 + i;
        place_tick(&a, 1, i);
    }
    record(&k, start, 2);
    start = ticks();
    for (int i = 2; i < n + 2; ++i) {
        a.local.second = 15 + i;
        place_tick(&a, 1, i);
    }
    record(&k, start, n);

    InfoState old[2] = {0};
    old[0].dt.year = old[1].dt.year = -1;
    InfoState st = { .dt = a.local, .has_rtc = 1, .alarm_min = -1, .now_min = -1,
        .bar_q = -1, .city = a.city->name, .weekday = weekday(2026,12,29),
        .rise = a.sun.rise, .set = a.sun.set, .sun_state = a.sun.state,
        .moon_q = a.moon_q, .illum = a.illum };
    info_tick(&st, old, 0);
    info_tick(&st, old, 1);
    start = ticks();
    info_tick(&st, old, 2);
    record(&k, start, 1);
    start = ticks();
    for (int i = 3; i < n + 3; ++i) info_tick(&st, old, i);
    record(&k, start, n);

    /* Warm both the static geometry and the old projection's rim cache. */
    profile_select(0, 0);
    for (int half = 0; half <= 1; ++half) {
        start = ticks();
        for (int i = 34; i <= 41; ++i) profile_select((float)i, half);
        record(&k, start, 8);
    }

    /* Puerto Escondido at 10:14 AM. An alarm narrows the city window,
       causing the longest built-in name to scroll. */
    astro_compute(&a, &tide_cur, puerto, utc + 13 * 3600, 1);
    g_alarm_min = 7 * 60;
    if (!a.tide || !a.tide->real) return 3;
    place_tick(&a, 0, 0);
    place_tick(&a, 0, 1);
    if (!g_scrolling) return 4;
    start = ticks();
    for (int i = 2; i < n + 2; ++i) place_tick(&a, 0, i);
    record(&k, start, n);
    /* Use the wider 24-hour header without an alarm for minute changes. */
    a.mode12 = 0;
    g_alarm_min = -1;
    a.local.minute = 10;
    place_tick(&a, 0, 0);
    place_tick(&a, 0, 1);
    if (g_scrolling) return 5;
    start = ticks();
    for (int i = 2; i < n + 2; ++i) {
        a.local.minute = 9 + i;
        place_tick(&a, 0, i);
    }
    record(&k, start, n);

    start = ticks();
    for (int i = 0; i < 60; ++i) build_face(face_mem[0], i, AMPM_NONE, 0);
    record(&k, start, 60);
    start = ticks();
    for (int i = 0; i < 60; ++i) draw_card_digit(VRAM_PAGE1, CARD1_X, 1, i % 10);
    record(&k, start, 60);

    astro_compute(&a, &tide_cur, seoul, utc, 0);
    start = ticks();
    for (int i = 1; i <= n; ++i) astro_compute(&a, &tide_cur, seoul, utc + i, 0);
    record(&k, start, n);
    bench_out[0] = BENCH_MAGIC;
    for (;;) __asm__ volatile("nop");
}
