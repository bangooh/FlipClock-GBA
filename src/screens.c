#include "screens.h"
#include "map_data.h"
#include "zone_data.h"
#include <math.h>

u8 scr[SCREEN_W * SCREEN_H] __attribute__((aligned(4)));   /* shared with globe.c */

IWRAM_CODE static void present(u8 *page)
{
    u32 *d = (u32 *)page;
    const u32 *s = (const u32 *)scr;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++)
        d[i] = s[i];
}

static void fill(int x, int y, int w, int h, u8 c)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            if (xx >= 0 && xx < SCREEN_W && yy >= 0 && yy < SCREEN_H)
                scr[yy * SCREEN_W + xx] = c;
}

static void clear(void)
{
    u32 *p = (u32 *)scr;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++)
        p[i] = 0;
}

static void text(int x, int y, const char *s, int ramp) { draw_text(scr, SCREEN_W, x, y, s, ramp); }
static void text_r(int xr, int y, const char *s, int ramp) { text(xr - text_width(s), y, s, ramp); }

static char *fmt_offset(char *p, int off)
{
    *p++ = 'U'; *p++ = 'T'; *p++ = 'C';
    *p++ = off < 0 ? '-' : '+';
    if (off < 0) off = -off;
    p = put2(p, off / 60);
    *p++ = ':';
    p = put2(p, off % 60);
    *p = 0;
    return p;
}

/* millimetres -> "1.8M" / "-0.2M" */
static char *fmt_m(char *p, int mm)
{
    if (mm < 0) { *p++ = '-'; mm = -mm; }
    int d = (mm + 50) / 100;
    if (d >= 100) *p++ = (char)('0' + d / 100);
    *p++ = (char)('0' + d / 10 % 10);
    *p++ = '.';
    *p++ = (char)('0' + d % 10);
    *p++ = 'M';
    *p = 0;
    return p;
}

static const char *kind_tag(const City *c)
{
    return c->kind == KIND_SURF ? "SURF" : c->kind == KIND_FISH ? "FISH" : 0;
}

/* draw "7:09" in medium digits plus small AM/PM; returns end x */
static int med_time(int x, int y, int minutes, int mode12)
{
    char t[12];
    fmt_hm(t, minutes, mode12, 0);
    x = draw_med(scr, SCREEN_W, x, y, t, RAMP_TEXT);
    if (mode12)
        x = draw_text(scr, SCREEN_W, x + 2, y + 6, minutes >= 720 ? "PM" : "AM", RAMP_HINT);
    return x;
}

/* the same, ending at xr */
static void med_time_r(int xr, int y, int minutes, int mode12)
{
    char t[12];
    fmt_hm(t, minutes, mode12, 0);
    int w = med_width(t) + (mode12 ? 2 + text_width("PM") : 0);
    med_time(xr - w, y, minutes, mode12);
}

static void sun_icon(int x, int y, int up) { draw_sun_icon(scr, SCREEN_W, x, y, up); }

/* ------------------------------------------------------------ astro view */

static u8 moon_cache[61 * 61];
static int moon_cache_q = -1, moon_cache_s = -1;

static int astro_header(const AstroInfo *a)
{
    char t[24];
    /* header: city left, local time right; the name is shortened before it reaches
       the alarm (bell + time, or the bell alone) and the time */
    {
        int lm = a->local.hour * 60 + a->local.minute;
        int xr = 232;
        if (a->mode12) {
            const char *ap = lm >= 720 ? "PM" : "AM";
            text_r(xr, 6, ap, RAMP_HINT);
            xr -= text_width(ap) + 4;
        }
        fmt_hm(t, lm, a->mode12, 0);
        int tx = xr - med_width(t);
        draw_med(scr, SCREEN_W, tx, 1, t, RAMP_WHITE);
        if (a->dst) {                        /* small "DST" on the time's baseline, like AM / PM */
            tx -= text_width("DST") + 4;
            text(tx, 6, "DST", RAMP_HINT);
        }
        int lim = tx - 6;                    /* right edge free for the name and tags */
        int aw = 0;
        char at[12];
        if (g_alarm_min >= 0) {
            fmt_hm(at, g_alarm_min, a->mode12, 1);
            aw = 6 + 12 + text_width(at);
            if (text_width(a->city->name) + aw > lim - 8)
                aw = 14;                     /* no room: the bell alone, the name comes first */
        }
        int room = lim - 8 - aw, nw = text_width(a->city->name);
        draw_text_scroll(scr, SCREEN_W, 8, 6, room, a->city->name, RAMP_ACCENT);   /* long: scrolls */
        int name_end = 8 + (nw < room ? nw : room);
        const char *tag = kind_tag(a->city);
        if (tag && name_end + 5 + text_width(tag) + aw <= lim)
            name_end = draw_text(scr, SCREEN_W, name_end + 5, 6, tag, RAMP_HINT);
        if (aw > 14) draw_alarm_tag(scr, SCREEN_W, name_end + 6, 6, g_alarm_min, a->mode12);
        else if (aw) draw_bell(scr, SCREEN_W, name_end + 6, 6);
        return nw > room ? room : 0;
    }
}

enum { gx = 12, gy = 120, gh = 26, gw = TIDE_SAMPLES };

static int tide_y(const Tide *td, int x)
{
    int span = td->hmax - td->hmin;
    if (span < 1) span = 1;
    return gy + gh - 2 - (td->h[x] - td->hmin) * (gh - 4) / span;
}

static void astro_sky(const AstroInfo *a)
{
    char t[24];
    fill(8, 22, 224, 1, PAL_SEP);

    /* moon, cached because it only changes slowly */
    const int mr = 26, mcx = 44, mcy = 61;
    int south = a->city->lat < 0;
    if (moon_cache_q != a->moon_q || moon_cache_s != south) {
        for (int i = 0; i < 61 * 61; i++) moon_cache[i] = 0;
        draw_moon(moon_cache, 61, 30, 30, mr, a->moon_q, south);
        moon_cache_q = a->moon_q;
        moon_cache_s = south;
    }
    for (int y = 0; y < 61; y++)
        for (int xx = 0; xx < 61; xx++) {
            u8 v = moon_cache[y * 61 + xx];
            if (v) scr[(mcy - 30 + y) * SCREEN_W + mcx - 30 + xx] = v;
        }
    /* sun */
    if (a->sun.state == SUN_NORMAL) {
        /* two right-aligned columns: sunset ends at the right edge */
        const int r2 = 232, r1 = 232 - 78;
        text_r(r1, 27, "SUNRISE", RAMP_HINT);
        sun_icon(r1 - text_width("SUNRISE") - 15, 27, 1);   /* horizon on the text baseline */
        text_r(r2, 27, "SUNSET", RAMP_HINT);
        sun_icon(r2 - text_width("SUNSET") - 15, 27, 0);
        med_time_r(r1, 38, a->sun.rise, a->mode12);
        med_time_r(r2, 38, a->sun.set, a->mode12);
        int len = a->sun.set - a->sun.rise;
        if (len < 0) len += 1440;
        char *p = t;
        *p++ = (char)('0' + len / 600);
        *p++ = (char)('0' + len / 60 % 10);
        *p++ = 'H'; *p++ = ' ';
        p = put2(p, len % 60);
        *p++ = 'M';
        *p = 0;
        const char *dl = t[0] == '0' ? t + 1 : t;
        text_r(232, 57, dl, RAMP_TEXT);
        text_r(232 - text_width(dl), 57, "DAYLIGHT ", RAMP_HINT);
    } else {
        text_r(232, 36, a->sun.state == SUN_ALWAYS_UP ? "MIDNIGHT SUN" : "POLAR NIGHT", RAMP_TEXT);
        text_r(232, 50, a->sun.state == SUN_ALWAYS_UP ? "SUN DOES NOT SET" : "SUN DOES NOT RISE", RAMP_HINT);
    }

    /* moon text */
    text_r(232, 68, moon_phase_name(a->moon_q / 1000.0f), RAMP_ACCENT);
    /* moon age and lit part: "24.8 DAYS / 25%" */
    {
        int ag = (int)(a->moon_age * 10.0f + 0.5f), v = a->illum;
        char *p = t;
        if (ag >= 100) *p++ = (char)('0' + ag / 100);
        *p++ = (char)('0' + ag / 10 % 10);
        *p++ = '.';
        *p++ = (char)('0' + ag % 10);
        *p = 0;
        char pc[6];
        p = pc;
        if (v >= 100) *p++ = '1';
        if (v >= 10) *p++ = (char)('0' + (v / 10) % 10);
        *p++ = (char)('0' + v % 10);
        *p++ = '%';
        *p = 0;
        int xr = 232 - text_width(pc);
        text(xr, 79, pc, RAMP_TEXT);
        xr -= text_width(" / ");
        text(xr, 79, " / ", RAMP_HINT);
        xr -= text_width("DAYS");
        text(xr, 79, "DAYS", RAMP_HINT);
        xr -= 3 + text_width(t);
        text(xr, 79, t, RAMP_TEXT);
    }
    /* moonrise and moonset today on one line; "--" when it doesn't happen today */
    {
        int xr = 232;
        for (int k = 1; k >= 0; k--) {          /* grey moon icon, label, time: like the sun */
            int m = k ? a->moon_set : a->moon_rise;
            char mt[12];
            if (m >= 0) fmt_hm(mt, m, a->mode12, 1);
            else { mt[0] = '-'; mt[1] = '-'; mt[2] = 0; }
            text_r(xr, 90, mt, m >= 0 ? RAMP_TEXT : RAMP_HINT);
            xr -= text_width(mt) + 4;
            const char *lb = k ? "SET" : "RISE";
            text_r(xr, 90, lb, RAMP_HINT);
            xr -= text_width(lb) + 14;
            draw_moon_icon(scr, SCREEN_W, xr, 90, !k);   /* horizon on the text baseline */
            xr -= 8;
        }
    }
    fill(8, 103, 224, 1, PAL_SEP);
}

static void astro_graph(const AstroInfo *a)
{
    char t[24];
    const Tide *td = a->tide;

    if (a->sun.state == SUN_NORMAL) {
        int r = a->sun.rise * gw / 1440, s = a->sun.set * gw / 1440;
        for (int xx = 0; xx < gw; xx++) {
            int day = r < s ? (xx >= r && xx < s) : (xx >= r || xx < s);
            if (day) fill(gx + xx, gy, 1, gh, PAL_PANEL);
        }
    } else if (a->sun.state == SUN_ALWAYS_UP) {
        fill(gx, gy, gw, gh, PAL_PANEL);
    }
    for (int h = 0; h <= 24; h += 6) {
        int xx = gx + h * (gw - 1) / 24;
        for (int y = gy; y < gy + gh; y += 2) scr[y * SCREEN_W + xx] = PAL_GRID;
        char *p = t;
        if (h >= 10) *p++ = (char)('0' + h / 10);
        *p++ = (char)('0' + h % 10);
        *p = 0;
        int tw = text_width(t);
        int lx = xx - tw / 2;
        if (lx < gx) lx = gx;
        if (lx + tw > gx + gw) lx = gx + gw - tw;
        text(lx, gy + gh + 2, t, RAMP_HINT);
    }

    if (!a->city->coastal || !td) {
        const char *m = "INLAND CITY - NO SEA TIDE";
        text(gx + (gw - text_width(m)) / 2, gy + 7, m, RAMP_HINT);
    } else {
        for (int xx = 0; xx < gw; xx++) {
            int y0 = tide_y(td, xx);
            u8 bgc = scr[(gy + gh - 1) * SCREEN_W + gx + xx];
            u8 fc = bgc == PAL_PANEL ? PAL_TIDE_FILL_DAY : PAL_TIDE_FILL;
            for (int y = y0 + 1; y < gy + gh; y++) scr[y * SCREEN_W + gx + xx] = fc;
            scr[y0 * SCREEN_W + gx + xx] = PAL_TIDE_LINE;
        }
        for (int i = 0; i < td->n_ext; i++) {
            int ex = td->ext_min[i] * (gw - 1) / 1439;
            fill(gx + ex, tide_y(td, ex) - (td->ext_high[i] ? 1 : 0), 1, 2, PAL_CITY);
        }
    }
}

static void astro_events(const AstroInfo *a, int now_m)
{
    char t[24];
    int x;
    const Tide *td = a->tide;
    int real = a->city->coastal && td && td->real;
    x = draw_text(scr, SCREEN_W, 8, 107, "TIDE", RAMP_TEXT);
    if (a->city->coastal && td) {
        if (real) {
            /* current level, interpolated, with rising/falling arrow */
            int fx = now_m * (gw - 1) * 16 / 1439, i0 = fx >> 4, i1 = i0 + 1 < gw ? i0 + 1 : i0;
            int lvl = td->h[i0] + (td->h[i1] - td->h[i0]) * (fx & 15) / 16;
            fmt_m(t, lvl);
            x = draw_text(scr, SCREEN_W, x + 5, 107, t, RAMP_TEXT);
            int rising = td->h[i1] >= td->h[i0];
            int ax = x + 3, ay = 110;
            if (rising) { fill(ax + 2, ay, 1, 1, PAL_TIDE_LINE); fill(ax + 1, ay + 1, 3, 1, PAL_TIDE_LINE); fill(ax, ay + 2, 5, 1, PAL_TIDE_LINE); }
            else { fill(ax, ay, 5, 1, PAL_TIDE_LINE); fill(ax + 1, ay + 1, 3, 1, PAL_TIDE_LINE); fill(ax + 2, ay + 2, 1, 1, PAL_TIDE_LINE); }
            x = ax + 5;
        } else {
            x = draw_text(scr, SCREEN_W, x + 4, 107, "EST", RAMP_HINT);
        }
        /* next highs/lows today, right aligned, as many as fit */
        char ev[3][20];
        int evw[3], ne = 0;
        for (int i = 0; i < td->n_ext && ne < 3; i++) {
            if (td->ext_min[i] < now_m) continue;
            char *q = ev[ne];
            *q++ = td->ext_high[i] ? 'H' : 'L';
            *q++ = ' ';
            q = fmt_hm(q, td->ext_min[i], a->mode12, 0);
            if (real) { *q++ = ' '; fmt_m(q, td->ext_h[i]); }
            evw[ne] = text_width(ev[ne]);
            ne++;
        }
        int total = 0;
        for (int i = 0; i < ne; i++) total += evw[i] + (i ? 8 : 0);
        while (ne > 0 && 232 - total < x + 8) { total -= evw[ne - 1] + (ne > 1 ? 8 : 0); ne--; }
        if (ne) {
            int xr = 232 - total;
            for (int i = 0; i < ne; i++) {
                draw_text(scr, SCREEN_W, xr, 107, ev[i], RAMP_TEXT);
                draw_text(scr, SCREEN_W, xr, 107, ev[i][0] == 'H' ? "H" : "L", RAMP_ACCENT);
                xr += evw[i] + 8;
            }
        } else {
            const char *lv = td->range_pct >= 85 ? "SPRING TIDE" : td->range_pct <= 35 ? "NEAP TIDE" : "";
            text_r(232, 107, lv, RAMP_ACCENT);
        }
    }
}

#ifdef FLIPCLOCK_PROFILE
unsigned fc_astro_bytes;
#endif
static void astro_strip(u8 *page, int x, int y, int w, int h)
{
    int x0 = x & ~3, x1 = (x + w + 3) & ~3;
#ifdef FLIPCLOCK_PROFILE
    fc_astro_bytes += (x1 - x0) * h;
#endif
    for (int r = y; r < y + h; ++r) {
        const u32 *s = (const u32 *)(scr + r * SCREEN_W);
        u32 *d = (u32 *)(page + r * SCREEN_W);
        for (int i = x0 / 4; i < x1 / 4; ++i) d[i] = s[i];
    }
}

/* Keep the shared graph free of markers. Restore the hidden page's previous
 * column from it, then overlay the new marker on a pair of aligned words. */
static void astro_marker(u8 *page, const Tide *td, int old, int now)
{
    int x = gx + now * (gw - 1) / 1439;
    if (old >= 0) {
        int prev = gx + old * (gw - 1) / 1439;
        if (prev != x) astro_strip(page, prev - 1, gy - 2, 3, gh + 2);
    }
    int center = tide_y(td, x - gx), start = (x - 1) & ~3;
    for (int y = gy - 2; y < gy + gh; ++y) {
        int dot = y >= center - 1 && y <= center + 1;
        if ((y & 1) && !dot) continue;
        int pos = y * SCREEN_W + start;
        u32 words[2];
        const u32 *source = (const u32 *)(scr + pos);
        words[0] = source[0];
        words[1] = source[1];
        u8 *pixel = (u8 *)words + (x - start);
        pixel[0] = PAL_ACCENT;
        if (dot) pixel[-1] = pixel[1] = PAL_ACCENT;
        u32 *dest = (u32 *)(page + pos);
        dest[0] = words[0];
        dest[1] = words[1];
#ifdef FLIPCLOCK_PROFILE
        fc_astro_bytes += 8;
#endif
    }
}

static void astro_update(u8 *page, const AstroInfo *a, int old, int now, int *room, int lunar)
{
    int sea = a->city->coastal && a->tide;
    if (old >= 0 && lunar) {
        fill(0, 23, SCREEN_W, 80, PAL_BG);
        astro_sky(a);
        astro_strip(page, 0, 23, SCREEN_W, 80);
    }
    if (old < 0) {
        clear();
        *room = astro_header(a);
        astro_sky(a);
        astro_graph(a);
        astro_events(a, now);
        present(page);
#ifdef FLIPCLOCK_PROFILE
        fc_astro_bytes += SCREEN_W * SCREEN_H;
#endif
    } else if (old != now) {
        fill(0, 0, SCREEN_W, 22, PAL_BG);
        *room = astro_header(a);
        astro_strip(page, 0, 0, SCREEN_W, 22);
        if (sea) {
            fill(0, 107, SCREEN_W, 12, PAL_BG);
            astro_events(a, now);
            astro_strip(page, 0, 107, SCREEN_W, 12);
        }
    } else {
        if (*room) {
            fill(8, 6, *room, 12, PAL_BG);
            draw_text_scroll(scr, SCREEN_W, 8, 6, *room, a->city->name, RAMP_ACCENT);
            astro_strip(page, 8, 6, *room, 12);
        }
        return;
    }
    if (sea) astro_marker(page, a->tide, old, now);
}

void draw_astro(u8 *page, const AstroInfo *a)
{
    int room;
    astro_update(page, a, -1, a->local.hour * 60 + a->local.minute, &room, 0);
}

void draw_place_page(u8 *page, const AstroInfo *a, int frame, int bp, int analog, int reset)
{
    /* The location and day key the static background. The clock and lunar
     * panels use per-page stamps so neither can invalidate the tide graph. */
    static struct {
        const City *city;
        const Tide *tide;
        int day, offset, dst, mode12, alarm, analog, lunar[2];
        int minute[2], staged_min, room;
    } cache;
    int day = a->local.year * 400 + a->local.month * 32 + a->local.day;
    int now = a->local.hour * 60 + a->local.minute;
    int age = analog ? 0 : (int)(a->moon_age * 10.0f + 0.5f);
    int lunar = (age * 101 + a->illum) * 1000 + a->moon_q;
    if (reset || cache.city != a->city || cache.tide != a->tide || cache.day != day ||
        cache.offset != a->offset || cache.dst != a->dst || cache.mode12 != a->mode12 ||
        cache.alarm != g_alarm_min || cache.analog != analog) {
        cache.city = a->city; cache.tide = a->tide; cache.day = day;
        cache.offset = a->offset; cache.dst = a->dst; cache.mode12 = a->mode12;
        cache.alarm = g_alarm_min; cache.analog = analog;
        cache.minute[0] = cache.minute[1] = cache.staged_min = -1;
    }
    int prev = cache.minute[bp];
    /* After a time adjustment the staging area may contain a different minute. */
    if (now == prev && cache.staged_min != now) prev = -1;
    int moon_changed = cache.lunar[bp] != lunar;
    if (analog) analog_page(page, a, frame, bp, prev < 0, prev != now, moon_changed);
    else astro_update(page, a, prev, now, &cache.room, moon_changed);
    cache.lunar[bp] = lunar;
    cache.minute[bp] = cache.staged_min = now;
}

/* -------------------------------------------------------------- map view */

#define MAP_Y 16

static short term_y[MAP_W];   /* night boundary row per column (x4 subrows) */
static u8 night_below[MAP_W];
static s32 term_minute = -1;

IWRAM_CODE static void map_raster(u8 *dst, const u8 *land, const signed char *zone,
                                  const short *ty, const u8 *nb, int selq)
{
    for (int y = 0; y < MAP_H; y++) {
        u8 *row = dst + y * MAP_W;
        const u8 *lr = land + y * (MAP_W / 2);
        int y4 = y * 4 + 2;
        for (int x = 0; x < MAP_W; x++) {
            int cov = (lr[x >> 1] >> ((x & 1) * 4)) & 15;
            int d = y4 - ty[x];
            if (!nb[x]) d = -d;
            int night;
            if (d > 4) night = 1;
            else if (d < -4) night = 0;
            else night = (x + y) & 1; /* twilight dither */
            /* highlight land that actually uses the selected time zone */
            int band = cov > 2 && zone[y * MAP_W + x] == selq;
            int base = band ? (night ? RAMP_MAP_BAND_NIGHT : RAMP_MAP_BAND)
                            : (night ? RAMP_MAP_NIGHT : RAMP_MAP_DAY);
            row[x] = (u8)(base + cov);
        }
    }
}

static void update_terminator(s32 utc, float *sun_lat, float *sun_lon)
{
    subsolar_point(utc, sun_lat, sun_lon);
    if (term_minute == utc / 60) return;
    term_minute = utc / 60;
    float dec = *sun_lat;
    if (dec > -0.1f && dec < 0.1f) dec = dec < 0 ? -0.1f : 0.1f;
    float td = tanf(dec * 0.0174533f);
    /* evaluate every 4th column and interpolate (soft float is slow) */
    short knots[MAP_W / 4 + 1];
    for (int k = 0; k <= MAP_W / 4; k++) {
        float lon = -180.0f + k * 6.0f;
        float H = (lon - *sun_lon) * 0.0174533f;
        float lat = atanf(-cosf(H) / td) * 57.29578f;
        knots[k] = (short)((MAP_LAT_TOP - lat) / 1.5f * 4.0f);
    }
    for (int x = 0; x < MAP_W; x++) {
        int k = x / 4, f = x % 4;
        term_y[x] = (short)(knots[k] + (knots[k + 1] - knots[k]) * f / 4);
        night_below[x] = dec > 0; /* north lit: night is south of boundary */
    }
}

static int lon_x(float lon) { return (int)((lon + 180.0f) / 1.5f); }
static int lat_y(float lat) { return MAP_Y + (int)((MAP_LAT_TOP - lat) / 1.5f); }

void draw_map(u8 *page, const MapInfo *m)
{
    char t[24];
    clear();
    const City *sel = &cities[m->sel];
    const AstroInfo *a = m->sel_info;

    {
        int x = draw_text(scr, SCREEN_W, 8, 2, "<>", RAMP_TEXT);
        x = draw_text(scr, SCREEN_W, x + 3, 2, "ZONE", RAMP_HINT);
        x = draw_text(scr, SCREEN_W, x + 10, 2, "UP DOWN", RAMP_TEXT);
        draw_text(scr, SCREEN_W, x + 3, 2, "CITY", RAMP_HINT);
    }
    text_r(232, 2, "A OK", RAMP_HINT);

    float slat, slon;
    update_terminator(m->utc, &slat, &slon);
    /* highlight the selected time zone (15 degrees per hour) */
    int bc = sel->std_off / 15;   /* standard offset in 15-minute units */
    /* re-raster only when the night line or highlighted zone changes */
    static u8 map_cache[MAP_W * MAP_H] __attribute__((aligned(4)));
    static s32 cache_min = -1;
    static int cache_bc = -1000;
    if (cache_min != term_minute || cache_bc != bc) {
        map_raster(map_cache, map_land, map_zone, term_y, night_below, bc);
        cache_min = term_minute;
        cache_bc = bc;
    }
    {
        u32 *d = (u32 *)(scr + MAP_Y * SCREEN_W);
        const u32 *src = (const u32 *)map_cache;
        for (int i = 0; i < MAP_W * MAP_H / 4; i++) d[i] = src[i];
    }

    /* sun */
    int sx = lon_x(slon), sy = lat_y(slat);
    fill(sx - 1, sy - 2, 3, 5, PAL_SUN);
    fill(sx - 2, sy - 1, 5, 3, PAL_SUN);

    /* cities: those in the selected zone bright, others dim */
    for (int i = 0; i < NUM_CITIES; i++) {
        int cx = lon_x(cities[i].lon), cy = lat_y(cities[i].lat);
        int in = cities[i].std_off == sel->std_off;
        u8 col = cities[i].kind == KIND_CITY ? (in ? PAL_CITY : (u8)(RAMP_HINT + 9))
                                             : (in ? PAL_TIDE_LINE : PAL_TIDE_FILL_DAY);
        fill(cx, cy, 2, 2, col);
    }
    int cx = lon_x(sel->lon), cy = lat_y(sel->lat);
    for (int x = 0; x < MAP_W; x += 3) scr[(cy) * SCREEN_W + x] = PAL_SEP;
    for (int y = MAP_Y; y < MAP_Y + MAP_H; y += 3) scr[y * SCREEN_W + cx] = PAL_SEP;
    if (m->blink) {
        fill(cx - 3, cy - 3, 8, 1, PAL_ACCENT);
        fill(cx - 3, cy + 4, 8, 1, PAL_ACCENT);
        fill(cx - 3, cy - 3, 1, 8, PAL_ACCENT);
        fill(cx + 4, cy - 3, 1, 8, PAL_ACCENT);
    }
    fill(cx, cy, 2, 2, PAL_ACCENT);

    /* selected city details */
    const int iy = MAP_Y + MAP_H + 2;
    {
        int x = draw_text(scr, SCREEN_W, 8, iy + 1, sel->name, RAMP_ACCENT);
        int pos, cnt;
        city_zone_pos(m->sel, &pos, &cnt);
        if (kind_tag(sel)) x = draw_text(scr, SCREEN_W, x + 5, iy + 1, kind_tag(sel), RAMP_TEXT);
        if (cnt > 1) {
            char c3[8], *q = c3;
            if (pos >= 10) *q++ = (char)('0' + pos / 10);
            *q++ = (char)('0' + pos % 10);
            *q++ = '/';
            if (cnt >= 10) *q++ = (char)('0' + cnt / 10);
            *q++ = (char)('0' + cnt % 10);
            *q = 0;
            draw_text(scr, SCREEN_W, x + 6, iy + 1, c3, RAMP_HINT);
        }
    }
    {
        int lm = a->local.hour * 60 + a->local.minute;
        fmt_hm(t, lm, a->mode12, 1);
        text_r(232, iy + 1, t, RAMP_TEXT);
    }
    char *p = fmt_offset(t, a->offset);
    if (a->dst) { *p++ = ' '; *p++ = 'D'; *p++ = 'S'; *p++ = 'T'; *p = 0; }
    int x = draw_text(scr, SCREEN_W, 8, iy + 14, t, RAMP_TEXT);
    if (!sel->coastal)
        draw_text(scr, SCREEN_W, x + 8, iy + 14, "INLAND", RAMP_HINT);
    else if (sel->gauge >= 0) {
        const char *gn = gauges[sel->gauge].name;
        int room = 232 - (x + 8), gw = text_width(gn);
        if (text_width("GAUGE") + 4 + gw <= room) {
            x = draw_text(scr, SCREEN_W, x + 8, iy + 14, "GAUGE", RAMP_HINT);
            draw_text(scr, SCREEN_W, x + 4, iy + 14, gn, RAMP_TEXT);
        } else if (gw <= room) {
            draw_text(scr, SCREEN_W, x + 8, iy + 14, gn, RAMP_TEXT);
        } else {
            draw_text(scr, SCREEN_W, x + 8, iy + 14, "TIDE GAUGE", RAMP_HINT);
        }
    } else
        draw_text(scr, SCREEN_W, x + 8, iy + 14, "TIDE EST", RAMP_HINT);

    x = 8;
    if (a->sun.state == SUN_NORMAL) {
        x = draw_text(scr, SCREEN_W, x, iy + 28, "RISE ", RAMP_HINT);
        fmt_hm(t, a->sun.rise, a->mode12, 1);
        x = draw_text(scr, SCREEN_W, x, iy + 28, t, RAMP_TEXT);
        x = draw_text(scr, SCREEN_W, x + 8, iy + 28, "SET ", RAMP_HINT);
        fmt_hm(t, a->sun.set, a->mode12, 1);
        x = draw_text(scr, SCREEN_W, x, iy + 28, t, RAMP_TEXT);
    } else {
        x = draw_text(scr, SCREEN_W, x, iy + 28,
                      a->sun.state == SUN_ALWAYS_UP ? "MIDNIGHT SUN" : "POLAR NIGHT", RAMP_TEXT);
    }
    {
        char *q = t;
        int v = a->illum;
        if (v >= 100) *q++ = '1';
        if (v >= 10) *q++ = (char)('0' + (v / 10) % 10);
        *q++ = (char)('0' + v % 10);
        *q++ = '%';
        *q = 0;
        int w = text_width(t);
        if (x + 8 + w + 12 <= 232) {
            text_r(232, iy + 28, t, RAMP_TEXT);
            draw_moon(scr, SCREEN_W, 232 - w - 8, iy + 34, 5, a->moon_q, sel->lat < 0);
        }
    }
    present(page);
}

/* ------------------------------------------------------------- compute */

void astro_compute(AstroInfo *a, Tide *tide, int city, s32 utc, int mode12)
{
    /* one cache slot per Tide buffer, so the map cursor doesn't evict the
     * current city's results (tide_day costs a few frames of soft float) */
    static struct { Tide *tide; int city, key; SunTimes sun; int mrise, mset; } slot[2] = {{0, -1, -1, {0, 0, 0}, -1, -1},
                                                                                         {0, -1, -1, {0, 0, 0}, -1, -1}};
    const City *c = &cities[city];
    a->city = c;
    a->offset = city_offset(c, utc);
    a->dst = city_is_dst(c, utc);
    a->mode12 = mode12;
    secs_to_dt(utc + a->offset * 60, &a->local);
    int key = a->local.year * 400 + a->local.month * 32 + a->local.day + a->offset * 100000;
    int si = slot[0].tide == tide ? 0 : slot[1].tide == tide ? 1 : (slot[0].tide ? 1 : 0);
    if (slot[si].tide != tide || slot[si].city != city || slot[si].key != key) {
        sun_times(c, &a->local, a->offset, &slot[si].sun);
        moon_times(c, &a->local, a->offset, &slot[si].mrise, &slot[si].mset);
        DateTime noon = a->local;
        noon.hour = 12; noon.minute = 0; noon.second = 0;
        if (tide)
            tide_day(c, &a->local, a->offset, dt_to_secs(&noon) - a->offset * 60, tide);
        slot[si].tide = tide;
        slot[si].city = city;
        slot[si].key = key;
    }
    SunTimes c_sun = slot[si].sun;
    a->sun = c_sun;
    a->moon_rise = slot[si].mrise;
    a->moon_set = slot[si].mset;
    /* Phase and illumination share one UTC bucket. Age continues to advance. */
    static s32 m_key = (s32)0x80000000;
    static float m_age;
    static int phase, lit;
    s32 m_rem = utc % 600;
    if (m_rem < 0) m_rem += 600;
    if (m_key != (utc - m_rem) / 600) {
        float frac;
        m_age = moon_age(utc - m_rem, &frac);
        phase = (int)(frac * 1000.0f);
        if (phase > 999) phase = 999;
        lit = moon_illum_pct(frac);
        m_key = (utc - m_rem) / 600;
    }
    a->moon_age = m_age + (float)m_rem / 86400.0f;
    a->moon_q = phase;
    a->illum = lit;
    a->tide = tide;
}
