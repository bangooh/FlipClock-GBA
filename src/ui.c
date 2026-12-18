/* Menu, saved-city list, city search with an on-screen keyboard, alarm / timer
 * settings and the ring timer. Everything is drawn into scr, then copied. */
#include "app.h"
#ifdef FLIPCLOCK_FLASH1M
#include "flash1m.h"
#endif
#include "cos_table.h"

extern u8 scr[SCREEN_W * SCREEN_H];

static void present(u8 *page)
{
    u32 *d = (u32 *)page;
    const u32 *s = (const u32 *)scr;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++)
        d[i] = s[i];
}

static void clear(void)
{
    u32 *p = (u32 *)scr;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++)
        p[i] = 0;
}

static void fill(int x, int y, int w, int h, u8 c)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            if (xx >= 0 && xx < SCREEN_W && yy >= 0 && yy < SCREEN_H)
                scr[yy * SCREEN_W + xx] = c;
}

static void frame_rect(int x, int y, int w, int h, u8 c)
{
    fill(x, y, w, 1, c);
    fill(x, y + h - 1, w, 1, c);
    fill(x, y, 1, h, c);
    fill(x + w - 1, y, 1, h, c);
}

static int text(int x, int y, const char *s, int ramp)
{
    return draw_text(scr, SCREEN_W, x, y, s, ramp);
}

static void text_r(int xr, int y, const char *s, int ramp)
{
    draw_text(scr, SCREEN_W, xr - text_width(s), y, s, ramp);
}

static void text_c(int y, const char *s, int ramp)
{
    draw_text(scr, SCREEN_W, (SCREEN_W - text_width(s)) / 2, y, s, ramp);
}

static void header(const char *title, const char *right)
{
    text(8, 3, title, RAMP_ACCENT);
    if (right) text_r(232, 3, right, RAMP_HINT);
    fill(8, 17, 224, 1, PAL_SEP);
}

static char *put_int(char *p, int v)
{
    char t[12];
    int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

/* "UTC+5:30" */
static void fmt_utc(char *p, int off)
{
    p = put_str(p, "UTC");
    *p++ = off < 0 ? '-' : '+';
    if (off < 0) off = -off;
    p = put_int(p, off / 60);
    if (off % 60) { *p++ = ':'; p = put2(p, off % 60); }
    *p = 0;
}

/* ------------------------------------------------------------------ menu */

void ui_draw_menu(u8 *page, const Settings *s, int sel, const char *rtc_note)
{
    static const char *const label[MI_COUNT] = {"CITIES", "SET TIME AND DATE", "TIME FORMAT",
                                                "HOME TIME ZONE", "DAYLIGHT SAVING",
                                                "CLOUDS", "AURORA"};
    clear();
    header("MENU", 0);
    for (int i = 0; i < MI_COUNT; i++) {
        int y = 23 + i * 15, on = i == sel;
        if (on) text(8, y, ">", RAMP_ACCENT);
        text(20, y, label[i], on ? RAMP_ACCENT : RAMP_TEXT);
        char v[28];
        v[0] = 0;
        switch (i) {
        case MI_CITIES: { char *p = put_int(v, s->n); put_str(p, " / 10"); break; }
        case MI_FORMAT: put_str(v, s->mode12 ? "12H" : "24H"); break;
        case MI_HOME: put_str(v, cities[s->home].name); break;
        case MI_DST: put_str(v, s->dst_off ? "OFF" : "AUTO"); break;
        case MI_CLOUDS: put_str(v, s->clouds ? "ON" : "OFF"); break;
        case MI_AURORA: put_str(v, s->aurora ? "ON" : "OFF"); break;
        }
        /* long home names: shortened with "..." clear of the label */
        int room = 232 - (20 + text_width(label[i])) - 8;
        if (i == MI_HOME && text_width(v) > room) draw_text_scroll(scr, SCREEN_W, 232 - room, y, room, v, RAMP_TEXT);
        else text_r(232, y, v, RAMP_TEXT);
    }
    /* version: a row under the options that the cursor skips */
    text(20, 23 + MI_COUNT * 15, "VERSION", RAMP_HINT);
    text_r(232, 23 + MI_COUNT * 15, "1.0.2", RAMP_HINT);
#ifdef FLIPCLOCK_FLASH1M
    if (fc_status != FC_OK) {
        const char *failure = fc_status == FC_FOREIGN ? "SAVE AREA IN USE" :
            fc_status == FC_NO_CHIP ? "FLASH 1M NOT FOUND" : "SAVE FAILED";
        text_c(146, failure, RAMP_ACCENT);
    } else
#endif
    if (rtc_note) text_c(146, rtc_note, RAMP_ACCENT);
    else text_c(146, "A SELECT   B BACK", RAMP_HINT);
    /* credit, small and dimmer than the hints */
    {
        const char *cr = "BANGOO 2026";
        int x0 = 232 - text_width(cr), y0 = 3;     /* right-aligned on the MENU title line */
        text(x0, y0, cr, RAMP_HINT);
        for (int y = y0; y < y0 + 12; y++)
            for (int x = x0; x < x0 + text_width(cr); x++) {
                u8 *q = &scr[y * SCREEN_W + x];
                if (*q > RAMP_HINT && *q < RAMP_HINT + 16) *q = (u8)(RAMP_HINT + (*q - RAMP_HINT) * 9 / 16);
            }
    }
    present(page);
}

/* ----------------------------------------------------------- saved cities */

void ui_draw_cities(u8 *page, const Settings *s, int sel, int popup, int psel, int moving, s32 utc)
{
    char t[28];
    clear();
    {
        char *p = put_str(t, "CITIES ");
        p = put_int(p, s->n);
        put_str(p, "/10");
    }
    header(t, moving ? "UP DOWN MOVE  A DONE" : "B BACK  A EDIT");
    int rows = s->n + (s->n < MAX_SAVED);
    for (int i = 0; i < rows; i++) {
        int y = 21 + i * 12, on = i == sel;
        if (i == s->n) {
            text(20, y, "+ ADD CITY", on ? RAMP_ACCENT : RAMP_HINT);
        } else {
            const City *c = &cities[s->list[i]];
            if (on) text(8, y, moving ? "=" : ">", RAMP_ACCENT);
            DateTime d;
            secs_to_dt(utc + city_offset(c, utc) * 60, &d);
            fmt_hm(t, d.hour * 60 + d.minute, s->mode12, 1);
            text_r(232, y, t, RAMP_TEXT);
            int dst = city_is_dst(c, utc), rw = text_width(t) + (dst ? 5 + text_width("DST") : 0);
            if (dst) text_r(232 - text_width(t) - 5, y, "DST", RAMP_HINT);
            int room = 232 - rw - 8 - 7 - 20;
            int x = on ? draw_text_scroll(scr, SCREEN_W, 20, y, room, c->name, RAMP_ACCENT)   /* the chosen row scrolls */
                       : text(20, y, fit_text(c->name, room), RAMP_TEXT);
            if (on && text_width(c->name) < room) x = 20 + text_width(c->name);
            if (i == s->cur) fill(x + 4, y + 5, 3, 3, PAL_ACCENT);   /* the city on the clock */
        }
    }
    if (popup) {
        static const char *const it[3] = {"MOVE", "DELETE", "CANCEL"};
        int bx = 70, by = 50, bw = 100, bh = 60;
        fill(bx, by, bw, bh, PAL_BG);
        frame_rect(bx, by, bw, bh, PAL_ACCENT);
        for (int i = 0; i < 3; i++) {
            int y = by + 8 + i * 16;
            if (i == psel) text(bx + 10, y, ">", RAMP_ACCENT);
            text(bx + 24, y, it[i], i == psel ? RAMP_ACCENT : RAMP_TEXT);
        }
    }
    present(page);
}

/* ---------------------------------------------------------------- search */

const char *const KB_ROWS[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};

int kb_row_len(int r)
{
    if (r == 3) return 2;
    int n = 0;
    while (KB_ROWS[r][n]) n++;
    return n;
}

static int contains(const char *name, const char *q)
{
    if (!*q) return 1;
    for (; *name; name++) {
        const char *a = name, *b = q;
        while (*a && *b && *a == *b) { a++; b++; }
        if (!*b) return 1;
    }
    return 0;
}

static int starts(const char *name, const char *q)
{
    while (*q && *name == *q) { name++; q++; }
    return !*q;
}

/* matching places: names that start with the query first, then the rest,
 * each group in alphabetical order */
int ui_search(const char *q, short *out, int max)
{
    int n = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < NUM_CITIES && n < max; k++) {
            int i = city_alpha[k];
            int st = starts(cities[i].name, q);
            if (pass == 0 ? st : (!st && contains(cities[i].name, q))) out[n++] = (short)i;
        }
    return n;
}

#define RES_Y 38
#define RES_ROWS 3
#define KB_Y 84

static void key_box(int x, int y, int w, int on)
{
    frame_rect(x, y, w, 17, on ? PAL_ACCENT : PAL_SEP);
}

void ui_draw_search(u8 *page, const Settings *s, const char *q, const short *res, int nres,
                    int rsel, int rtop, int focus, int kr, int kc, const char *msg, int home)
{
    char t[28];
    clear();
    header(home ? "HOME TIME ZONE" : "ADD CITY", msg ? msg : home ? "B BACK  A SET" : "A ADD  B BACK");
    int x = text(8, 21, "FIND ", RAMP_HINT);
    x = text(x, 21, q, RAMP_TEXT);
    fill(x + 1, 31, 7, 1, PAL_ACCENT);               /* cursor */
    {
        char *p = put_int(t, nres);
        put_str(p, nres == 1 ? " PLACE" : " PLACES");
        text_r(232, 21, t, RAMP_HINT);
    }
    for (int i = 0; i < RES_ROWS && rtop + i < nres; i++) {
        int k = rtop + i, y = RES_Y + i * 14, on = focus == 1 && k == rsel;
        const City *c = &cities[res[k]];
        int saved = 0;
        if (home) saved = res[k] == s->home;
        else for (int j = 0; j < s->n; j++) if (s->list[j] == res[k]) saved = 1;
        if (on) text(8, y, ">", RAMP_ACCENT);
        int dst = city_is_dst(c, g_utc_now);        /* the offset in use now */
        fmt_utc(t, city_offset(c, g_utc_now));
        int rw;
        if (saved) { const char *sv = home ? "HOME" : "SAVED"; text_r(232, y, sv, RAMP_HINT); rw = text_width(sv); }
        else {
            text_r(232, y, t, RAMP_HINT);
            rw = text_width(t);
            if (dst) { text_r(232 - text_width(t) - 5, y, "DST", RAMP_HINT); rw += 5 + text_width("DST"); }
        }
        if (on) draw_text_scroll(scr, SCREEN_W, 20, y, 232 - rw - 8 - 20, c->name, RAMP_ACCENT);
        else text(20, y, fit_text(c->name, 232 - rw - 8 - 20), saved ? RAMP_HINT : RAMP_TEXT);
    }
    if (nres > RES_ROWS) {                            /* scroll marks */
        if (rtop > 0) text(226, RES_Y - 4, "-", RAMP_HINT);
        if (rtop + RES_ROWS < nres) text(226, RES_Y + RES_ROWS * 14 - 6, "-", RAMP_HINT);
    }
    /* keyboard */
    for (int r = 0; r < 3; r++) {
        int n = kb_row_len(r), x0 = 10 + r * 11;
        for (int i = 0; i < n; i++) {
            int kx = x0 + i * 22, ky = KB_Y + r * 19;
            int on = focus == 0 && kr == r && kc == i;
            key_box(kx, ky, 20, on);
            char ch[2] = {KB_ROWS[r][i], 0};
            text(kx + (20 - text_width(ch)) / 2, ky + 3, ch, on ? RAMP_ACCENT : RAMP_TEXT);
        }
    }
    {
        int ky = KB_Y + 3 * 19, on0 = focus == 0 && kr == 3 && kc == 0, on1 = focus == 0 && kr == 3 && kc == 1;
        key_box(43, ky, 86, on0);
        text(43 + (86 - text_width("SPACE")) / 2, ky + 3, "SPACE", on0 ? RAMP_ACCENT : RAMP_TEXT);
        key_box(133, ky, 64, on1);
        text(133 + (64 - text_width("DEL")) / 2, ky + 3, "DEL", on1 ? RAMP_ACCENT : RAMP_TEXT);
    }
    present(page);
}

/* ---------------------------------------------------------- alarm / timer */

/* SELECT: choose alarm or timer */
/* a question box over the flip cards, written into the page (scr is free there) */
void ui_popup(u8 *page, const char *title, const char *keys)
{
    enum { BX = 24, BY = 50, BW = 192, BH = 52 };
    u8 *b = scr;
    for (int i = 0; i < BW * BH; i++) b[i] = PAL_BG;
    for (int x = 0; x < BW; x++) b[x] = b[(BH - 1) * BW + x] = PAL_ACCENT;
    for (int y = 0; y < BH; y++) b[y * BW] = b[y * BW + BW - 1] = PAL_ACCENT;
    draw_text(b, BW, (BW - text_width(title)) / 2, 10, title, RAMP_ACCENT);
    draw_text(b, BW, (BW - text_width(keys)) / 2, 30, keys, RAMP_TEXT);
    for (int y = 0; y < BH; y++) {
        u32 *d = (u32 *)(page + (BY + y) * SCREEN_W + BX);
        const u32 *src = (const u32 *)(b + y * BW);
        for (int i = 0; i < BW / 4; i++) d[i] = src[i];
    }
}

/* SELECT: the four modes. cur = the mode in use (marked), now = local minutes */
void ui_draw_select(u8 *page, const Settings *s, int sel, int cur, int now_min, int sw_state, int t_left)
{
    static const char *const name[4] = {"CLOCK", "ALARM", "TIMER", "STOPWATCH"};
    (void)cur;
    char v[20];
    clear();
    header("MODE", 0);
    for (int i = 0; i < 4; i++) {
        int y = 30 + i * 24, on = i == sel;
        if (on) text(8, y, ">", RAMP_ACCENT);
        text(20, y, name[i], on ? RAMP_ACCENT : RAMP_TEXT);
        int r = RAMP_TEXT;
        v[0] = 0;
        if (i == 0) {
            fmt_hm(v, now_min, s->mode12, 1);
            r = RAMP_WHITE;
            if (g_dst_now) text_r(232 - text_width(v) - 5, y, "DST", RAMP_HINT);
        } else if (i == 1) {
            fmt_hm(v, s->alarm_h * 60 + s->alarm_m, s->mode12, 1);
            text_r(232, y, s->alarm_on ? "ON" : "OFF", s->alarm_on ? RAMP_ACCENT : RAMP_HINT);
            text_r(232 - text_width("OFF") - 8, y, v, s->alarm_on ? RAMP_TEXT : RAMP_HINT);
            continue;
        } else if (i == 2) {
            fmt_dur(v, t_left >= 0 ? t_left : timer_total(s));
            if (t_left >= 0) {                  /* running: what is left */
                char *p = v;
                while (*p) p++;
                const char *l = " LEFT";
                while (*l) *p++ = *l++;
                *p = 0;
            }
        } else if (sw_state) {
            const char *st = sw_state == 1 ? "RUNNING" : sw_state == 2 ? "PAUSED" : "STOPPED";
            int k = 0;
            while (st[k]) { v[k] = st[k]; k++; }
            v[k] = 0;
        }
        text_r(232, y, v, r);
    }
    text_c(146, sel == 1 ? "< > ON/OFF   B CANCEL   A OK" : "B CANCEL   A OK", RAMP_HINT);
    present(page);
}

/* ring timer: the remaining time is a sector that shrinks clockwise from 12 */
#define RCX 78
#define RCY 82
#define RR 62

/* timer page palette (slots 16..95): two-colour ramps for antialiased edges */
enum { T_BG_RED = 16, T_DK_RED = 32, T_RED_BLK = 48, T_DK_BLK = 64, T_BG_DK = 80 };

void palette_timer(u16 *pal)
{
    static const u8 bg[3] = {14, 14, 17}, red[3] = {222, 52, 44}, dk[3] = {118, 30, 28}, blk[3] = {5, 5, 6};
    static const u8 *const pairs[5][2] = {{bg, red}, {dk, red}, {red, blk}, {dk, blk}, {bg, dk}};
    for (int r = 0; r < 5; r++)
        for (int i = 0; i < 16; i++) {
            int c[3];
            for (int k = 0; k < 3; k++)
                c[k] = pairs[r][0][k] + (pairs[r][1][k] - pairs[r][0][k]) * i / 15;
            pal[16 + r * 16 + i] = (u16)((c[0] >> 3) | ((c[1] >> 3) << 5) | ((c[2] >> 3) << 10));
        }
}

static inline int clamp16(int v) { return v < 0 ? 0 : v > 16 ? 16 : v; }

/* antialiased radial segment r0..r1 at angle a (0..1023), drawn over the background */
static void tick(int a, int r0, int r1, int ramp)
{
    int sn = cos1024[(a - 256) & 1023], cs = cos1024[a & 1023];
    int x0 = (sn * r0) >> 14, y0 = (cs * r0) >> 14, x1 = (sn * r1) >> 14, y1 = (cs * r1) >> 14;
    int xa = (x0 < x1 ? x0 : x1) - 2, xb = (x0 > x1 ? x0 : x1) + 2;
    int ya = (y0 < y1 ? y0 : y1) - 2, yb = (y0 > y1 ? y0 : y1) + 2;
    for (int yu = ya; yu <= yb; yu++)
        for (int x = xa; x <= xb; x++) {
            int along = (sn * x + cs * yu) >> 10;              /* x16 */
            int across = (sn * yu - cs * x) >> 10;
            if (across < 0) across = -across;
            int c = clamp16(20 - across);                       /* ~1.25 px wide */
            int e0 = clamp16(along - r0 * 16 + 8), e1 = clamp16(r1 * 16 + 8 - along);
            if (e0 < c) c = e0;
            if (e1 < c) c = e1;
            if (c <= 0) continue;
            u8 *px = &scr[(RCY - yu) * SCREEN_W + RCX + x];
            int v = ramp + (c > 15 ? 15 : c);
            if (*px == PAL_BG || (*px > ramp && *px < v) || *px < 16) *px = (u8)v;
        }
}

/* the dial body: disc, sector, hand, hub and track; ARM code in IWRAM (fast) */
IWRAM_CODE static void ring_raster(int a, int sn, int cs, int bs, int bc, int span, int show, int full, int hand, int hours, int done)
{
    const int R = RR - 4, R2 = R * R, KR = 8 * 65536 / R, KT = 8 * 65536 / RR;
    const int B_DK = hours && !done;                   /* what lies outside the red sector */
    for (int y = -R - 1; y <= R + 1; y++) {
        int yu = -y;
        u8 *row = scr + (RCY + y) * SCREEN_W + RCX;
        for (int x = -R - 1; x <= R + 1; x++) {
            int rr = x * x + y * y;
            /* disc edge coverage, x16 (distance to the rim ~ (R^2 - r^2) / 2R) */
            int cd = rr <= R2 - 2 * R ? 16 : rr >= R2 + 2 * R ? 0 : clamp16((((R2 - rr) * KR) >> 16) + 8);
            if (!cd) continue;
            /* sector coverage, x16: right of the 12 o'clock line, and before the hand */
            int sec = 0;
            if (show && span > 0) {
                if (full) sec = 16;
                else {
                    /* a wedge under half a turn is the overlap of two half-planes; past
                       half a turn, the red is everything but the small wedge from the
                       hand back to 12. The half-planes' far edges would leave a seam
                       through the centre, so the side away from the wedge's bisector
                       is settled outright */
                    int c1 = clamp16(x * 16 + 8);
                    int c2 = clamp16(((sn * yu - cs * x) >> 10) + 8);
                    int away = bs * x + bc * yu < 0;
                    if (a <= 512) sec = away ? 0 : (c1 < c2 ? c1 : c2);
                    else sec = away ? 16 : (c1 > c2 ? c1 : c2);
                }
            }
            /* black: hand along the sector edge, and the round hub */
            int k = 0;
            if (hand && (sn * x + cs * yu) > 0) {
                int d = (sn * yu - cs * x) >> 10;
                if (d < 0) d = -d;
                k = clamp16(22 - d);
            }
            if (rr < 36) {                                 /* hub radius ~4.5 px */
                int kh = clamp16((((20 - rr) * 1820) >> 10) + 8);
                if (kh > k) k = kh;
            }
            int under_red = sec >= 8;
            u8 v;
            if (k > 0) {
                if (under_red) v = (u8)(T_RED_BLK + (k > 15 ? 15 : k));
                else if (B_DK) v = (u8)(T_DK_BLK + (k > 15 ? 15 : k));
                else v = k >= 8 ? PAL_HINGE : PAL_BG;
            } else if (cd < 16) {
                if (under_red) v = (u8)(T_BG_RED + (cd > 15 ? 15 : cd));
                else if (B_DK) v = (u8)(T_BG_DK + (cd > 15 ? 15 : cd));
                else v = PAL_BG;
            } else if (B_DK) {
                v = (u8)(T_DK_RED + (sec > 15 ? 15 : sec));
            } else {
                v = sec ? (u8)(T_BG_RED + (sec > 15 ? 15 : sec)) : PAL_BG;
            }
            row[x] = v;
        }
    }
    /* track around the dial, antialiased with the hint ramp */
    for (int y = -RR - 3; y <= RR + 3; y++)
        for (int x = -RR - 3; x <= RR + 3; x++) {
            int rr = x * x + y * y, e = rr - RR * RR;
            if (e > 4 * RR || e < -4 * RR) continue;
            int d = (e * KT) >> 16;                            /* (r - RR) x16 */
            if (d < 0) d = -d;
            int c = clamp16(24 - d);
            if (c > 0) scr[(RCY + y) * SCREEN_W + RCX + x] = (u8)(RAMP_HINT + ((c * 5) >> 4));
        }
}

void ui_draw_timer_ring(u8 *page, int remain, int total, int paused, int done, int blink, int mode12,
                        const DateTime *now, int confirm, const char *ends)
{
    char t[24];
    clear();
    /* one turn = 60 minutes, like a kitchen time timer. Over an hour, the full
       hours are a darker disc under the red sector of the current hour */
    int hours = remain > 3600 ? (remain - 1) / 3600 : 0;
    int part = remain - hours * 3600;
    int span = done ? 2048 : (int)((long long)part * 2048 / 3600);
    int a = span >> 1;
    int show = !done || blink;                         /* red drawn at all */
    int full = span >= 2048;
    int hand = !done && span > 0 && span < 2048;
    int sn = cos1024[(a - 256) & 1023], cs = cos1024[a & 1023];
    int b = a <= 512 ? a >> 1 : (a + 1024) >> 1;      /* bisector of the smaller wedge */
    ring_raster(a, sn, cs, cos1024[(b - 256) & 1023], cos1024[b & 1023], span, show, full, hand, hours, done);
    for (int m = 0; m < 60; m++)                       /* minute ticks: every 5th longer, 15th white */
        tick(m * 1024 / 60, RR + 3, m % 5 ? RR + 4 : RR + 7, m % 15 ? (m % 5 ? RAMP_HINT : RAMP_TEXT) : RAMP_WHITE);
    /* white reference line at 12 o'clock: start and end of the time */
    for (int y = RCY - RR - 7; y <= RCY - 5; y++) scr[y * SCREEN_W + RCX] = PAL_REF;
    /* right column: time left, state, hints */
    fmt_clock(t, remain);
    if (med_width(t) > 232 - 150) {          /* 10 h or more: H:MM, clear of the ring */
        char *p = t;
        int h = remain / 3600, m = remain / 60 % 60;
        if (h >= 10) *p++ = (char)('0' + h / 10);
        *p++ = (char)('0' + h % 10);
        *p++ = ':';
        *p++ = (char)('0' + m / 10);
        *p++ = (char)('0' + m % 10);
        *p = 0;
    }
    draw_med(scr, SCREEN_W, 232 - med_width(t), 60, t, done && !blink ? RAMP_HINT : RAMP_WHITE);
    const char *st = done ? "TIME UP" : paused ? "PAUSED" : "RUNNING";
    text_r(232, 84, st, done || paused ? RAMP_ACCENT : RAMP_HINT);
    if (ends && ends[0])                     /* "ENDS 15:12" while running, clear of the ring */
        text_r(232, 97, text_width(ends) > 232 - 152 ? ends + 5 : ends, RAMP_TEXT);
    text_r(232, 24, "TIMER", RAMP_ACCENT);
    fmt_dur(t, total);
    text_r(232, 39, t, RAMP_TEXT);
    if (g_alarm_min >= 0) draw_alarm_tag(scr, SCREEN_W, 8, 0, g_alarm_min, mode12);
    if (now) {
        fmt_hm(t, now->hour * 60 + now->minute, mode12, 1);   /* current time, top right */
        text_r(232, 0, t, RAMP_WHITE);
        if (g_dst_now) text_r(232 - text_width(t) - 5, 0, "DST", RAMP_HINT);
    }
    /* key on the left, action on the right */
    static const char *const key[3] = {"A", "B", "L R"};
    const char *act[3] = {done ? "AGAIN" : paused ? "RESUME" : "PAUSE", done ? "EXIT" : "STOP", "VIEW"};
    for (int i = 0; i < 3; i++) {
        text(156, 118 + i * 14, key[i], RAMP_HINT);
        text_r(232, 118 + i * 14, act[i], RAMP_HINT);
    }
    if (confirm) {
        int bx = 40, by = 52, bw = 160, bh = 52;
        fill(bx, by, bw, bh, PAL_BG);
        frame_rect(bx, by, bw, bh, PAL_ACCENT);
        text(bx + (bw - text_width("STOP THE TIMER")) / 2, by + 10, "STOP THE TIMER", RAMP_ACCENT);
        text(bx + (bw - text_width("B NO   A YES")) / 2, by + 30, "B NO   A YES", RAMP_TEXT);
    }
    present(page);
}

/* view change: the clock views as tabs, the new one lit, and how far the
 * Earth render has come. Drawn straight into the page (scr may be busy). */
void ui_draw_transition(u8 *page, int view, int progress)
{
    static u8 band[SCREEN_W * 26] __attribute__((aligned(4)));
    static const char *const names[] = {
        [VIEW_ANALOG] = "ANALOG", [VIEW_GLOBE] = "EARTH",
        [VIEW_CLOCK] = "CLOCK", [VIEW_ASTRO] = "MOON"
    };
    for (int i = 0; i < SCREEN_W * 26; i++) band[i] = PAL_BG;
    int gap = 7;
    int w = text_width("L") + text_width("R") + (CLOCK_VIEW_COUNT + 1) * (gap + 1);
    for (int i = 0; i < CLOCK_VIEW_COUNT; i++) w += text_width(names[clock_views[i]]);
    int x = (SCREEN_W - w) / 2;
    x = draw_text(band, SCREEN_W, x, 0, "L", RAMP_HINT) + gap;
    for (int i = 0; i < CLOCK_VIEW_COUNT; i++) {
        int id = clock_views[i];
        int x0 = x;
        x = draw_text(band, SCREEN_W, x, 0, names[id], id == view ? RAMP_ACCENT : RAMP_HINT);
        if (id == view) for (int xx = x0; xx < x - 1; xx++) band[15 * SCREEN_W + xx] = PAL_ACCENT;
        x += gap;
    }
    draw_text(band, SCREEN_W, x, 0, "R", RAMP_HINT);
    if (progress >= 0) {                              /* thin bar under the tabs */
        int bx = 60, bw = 120, f = bw * progress / 100;
        for (int xx = 0; xx < bw; xx++) {
            band[23 * SCREEN_W + bx + xx] = xx < f ? PAL_BAR_FILL : PAL_BAR_TRACK;
            band[24 * SCREEN_W + bx + xx] = xx < f ? PAL_BAR_FILL : PAL_BAR_TRACK;
        }
    }
    u32 *p = (u32 *)page;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++) p[i] = 0;
    u32 *d = (u32 *)(page + 66 * SCREEN_W);
    const u32 *src = (const u32 *)band;
    for (int i = 0; i < SCREEN_W * 26 / 4; i++) d[i] = src[i];
}
