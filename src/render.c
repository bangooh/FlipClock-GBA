#include "render.h"
#include "font_data.h"
#include "moon_data.h"
#include <math.h>

/* ------------------------------------------------------------------ palette */

static void build_luts(void);

static u16 rgb15(int r, int g, int b)
{
    return (u16)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

static void ramp(u16 *pal, int base, const int from[3], const int to[3])
{
    for (int i = 0; i < 16; i++) {
        int r = from[0] + (to[0] - from[0]) * i / 15;
        int g = from[1] + (to[1] - from[1]) * i / 15;
        int b = from[2] + (to[2] - from[2]) * i / 15;
        pal[base + i] = rgb15(r, g, b);
    }
}

/* card ramps 16..111 are borrowed by the globe view for translucent clouds */
static u16 card_pal[96], ampm_pal[16];
void palette_cards(u16 *pal)
{
    for (int i = 0; i < 96; i++) pal[RAMP_TOP + i] = card_pal[i];
    for (int i = 0; i < 16; i++) pal[RAMP_AMPM + i] = ampm_pal[i];
}

/* map view colours (slots 176..239, shared with the globe view) */
void palette_map(u16 *pal)
{
    static const int ocean[3] = {18, 32, 50}, land[3] = {92, 108, 88};
    static const int ocean_n[3] = {9, 14, 26}, land_n[3] = {38, 44, 42};
    static const int ocean_b[3] = {18, 32, 50}, land_b[3] = {226, 170, 86};
    static const int ocean_bn[3] = {9, 14, 26}, land_bn[3] = {124, 90, 48};
    ramp(pal, RAMP_MAP_DAY, ocean, land);
    ramp(pal, RAMP_MAP_NIGHT, ocean_n, land_n);
    ramp(pal, RAMP_MAP_BAND, ocean_b, land_b);
    ramp(pal, RAMP_MAP_BAND_NIGHT, ocean_bn, land_bn);
}

static void build_glyph_lut(void);

void init_palette(u16 *pal)
{
    static const int bg[3] = {14, 14, 17};
    static const int top[3] = {46, 46, 50}, top_txt[3] = {238, 234, 224};
    static const int bot[3] = {38, 38, 42}, bot_txt[3] = {226, 222, 212};
    static const int top1[3] = {34, 34, 37}, top1_txt[3] = {182, 178, 170};
    static const int top2[3] = {24, 24, 27}, top2_txt[3] = {128, 125, 119};
    static const int bot1[3] = {30, 30, 33}, bot1_txt[3] = {176, 172, 165};
    static const int bot2[3] = {22, 22, 25}, bot2_txt[3] = {122, 119, 113};
    static const int text[3] = {165, 165, 172};
    static const int accent[3] = {255, 152, 40};
    static const int ampm[3] = {150, 150, 158};
    static const int hint[3] = {88, 88, 95};
    static const int moon[3] = {244, 244, 242};

    for (int i = 0; i < 256; i++)
        pal[i] = 0;
    pal[PAL_BG] = rgb15(bg[0], bg[1], bg[2]);
    pal[PAL_HINGE] = rgb15(5, 5, 6);
    pal[PAL_BAR_TRACK] = rgb15(32, 32, 36);
    pal[PAL_BAR_FILL] = rgb15(120, 120, 128);
    pal[PAL_ACCENT] = rgb15(accent[0], accent[1], accent[2]);
    ramp(pal, RAMP_TOP, top, top_txt);
    ramp(pal, RAMP_BOT, bot, bot_txt);
    ramp(pal, RAMP_TOP_D1, top1, top1_txt);
    ramp(pal, RAMP_TOP_D2, top2, top2_txt);
    ramp(pal, RAMP_BOT_D1, bot1, bot1_txt);
    ramp(pal, RAMP_BOT_D2, bot2, bot2_txt);
    for (int i = 0; i < 96; i++) card_pal[i] = pal[RAMP_TOP + i];
    ramp(pal, RAMP_TEXT, bg, text);
    ramp(pal, RAMP_ACCENT, bg, accent);
    ramp(pal, RAMP_AMPM, top, ampm);
    for (int i = 0; i < 16; i++) ampm_pal[i] = pal[RAMP_AMPM + i];
    ramp(pal, RAMP_HINT, bg, hint);
    palette_map(pal);
    ramp(pal, RAMP_MOON, bg, moon);
    pal[PAL_PANEL] = rgb15(24, 24, 30);
    pal[PAL_TIDE_FILL] = rgb15(22, 48, 74);
    pal[PAL_TIDE_FILL_DAY] = rgb15(30, 64, 96);
    pal[PAL_TIDE_LINE] = rgb15(96, 176, 232);
    pal[PAL_GRID] = rgb15(44, 44, 52);
    pal[PAL_SUN] = rgb15(255, 204, 64);
    pal[PAL_CITY] = rgb15(210, 210, 220);
    pal[PAL_SEP] = rgb15(36, 36, 44);
    build_glyph_lut();
    pal[PAL_RED] = rgb15(222, 52, 44);
    pal[PAL_REF] = rgb15(255, 255, 255);
    pal[PAL_RED_DK] = rgb15(118, 30, 28);
    build_luts();
}

/* -------------------------------------------------------------- small text */

static u8 glyph_lut[128];
static int glyph_index(char c) { return glyph_lut[(u8)c & 127] - 1; }

int text_width(const char *s)
{
    int w = 0;
    for (; *s; s++) {
        int g = glyph_index(*s);
        if (g >= 0)
            w += small_w[g] + 1;
    }
    return w > 0 ? w - 1 : 0;
}

/* s cut to fit maxw pixels, ending in "..." when shortened (two buffers, so two can be in use) */
const char *fit_text(const char *s, int maxw)
{
    static char buf[2][40];
    static int k;
    if (text_width(s) <= maxw) return s;
    char *b = buf[k ^= 1];
    int n = 0;
    while (s[n] && n < 32) { b[n] = s[n]; n++; }
    for (; n > 0; n--) {
        int m = n;
        while (m > 0 && b[m - 1] == ' ') m--;      /* no space before the dots */
        b[m] = '.'; b[m + 1] = '.'; b[m + 2] = '.'; b[m + 3] = 0;
        if (text_width(b) <= maxw) return b;
    }
    return "...";
}

/* a name in a window w wide from x: whole if it fits, else scrolling left in a loop
 * (still 1.5 s, then 30 px a second, a gap, round again). g_scrolling is set when it moves. */
int g_frame, g_scrolling, g_info_scroll;
int draw_text_scroll(u8 *buf, int stride, int x, int y, int w, const char *s, int ramp)
{
    int tw = text_width(s);
    if (tw <= w) return draw_text(buf, stride, x, y, s, ramp);
    const int hold = 90, gap = 24, len = tw + gap;
    int t = g_frame % (hold + 2 * len);
    int off = t < hold ? 0 : (t - hold) / 2;
    int c0 = text_clip0, c1 = text_clip1;
    text_clip0 = x; text_clip1 = x + w;
    draw_text(buf, stride, x - off, y, s, ramp);
    draw_text(buf, stride, x - off + len, y, s, ramp);
    text_clip0 = c0; text_clip1 = c1;
    g_scrolling = 1;
    return x + w;
}

/* character -> glyph index + 1 (0 = none), built once */
static void build_glyph_lut(void)
{
    for (int i = 0; SMALL_CHARS[i]; i++)
        glyph_lut[(u8)SMALL_CHARS[i] & 127] = (u8)(i + 1);
}

/* draw into an 8-bit buffer (not VRAM: uses byte writes); ARM code in IWRAM,
   it is the hot loop of every text screen */
int text_clip0 = 0, text_clip1 = 1 << 20;   /* columns text may write to: [clip0, clip1) */

IWRAM_CODE int draw_text(u8 *buf, int stride, int x, int y, const char *s, int ramp_base)
{
    int lo = text_clip0 > 0 ? text_clip0 : 0, hi = text_clip1 < stride ? text_clip1 : stride;
    for (; *s; s++) {
        int g = glyph_lut[(u8)*s & 127] - 1;
        if (g < 0)
            continue;
        int w = small_w[g];
        const u8 *px = &small_px[small_off[g]];
        int x0 = x < lo ? lo - x : 0, x1 = x + w > hi ? hi - x : w;
        u8 *row = buf + y * stride + x;
        for (int yy = 0; yy < SMALL_H; yy++, row += stride, px += w)
            for (int xx = x0; xx < x1; xx++) {
                int c = px[xx];
                if (c) row[xx] = (u8)(ramp_base + c);
            }
        x += w + 1;
    }
    return x;
}

static int med_index(char c)
{
    for (int i = 0; MED_CHARS[i]; i++)
        if (MED_CHARS[i] == c)
            return i;
    return -1;
}

int med_width(const char *s)
{
    int w = 0;
    for (; *s; s++) {
        int g = med_index(*s);
        if (g >= 0)
            w += med_w[g] + 1;
    }
    return w > 0 ? w - 1 : 0;
}

int draw_med(u8 *buf, int stride, int x, int y, const char *s, int ramp_base)
{
    for (; *s; s++) {
        int g = med_index(*s);
        if (g < 0)
            continue;
        int w = med_w[g];
        const u8 *px = &med_px[med_off[g]];
        for (int yy = 0; yy < MED_H; yy++)
            for (int xx = 0; xx < w; xx++) {
                int c = px[yy * w + xx];
                if (c)
                    buf[(y + yy) * stride + x + xx] = (u8)(ramp_base + c);
            }
        x += w + 1;
    }
    return x;
}

/* "07:09", or "7:09" + (pad ? " AM" : "") in 12h mode */
char *fmt_hm(char *p, int minutes, int mode12, int ampm)
{
    int h = minutes / 60, m = minutes % 60;
    if (mode12) {
        int pm = h >= 12;
        h %= 12;
        if (h == 0) h = 12;
        if (h >= 10) *p++ = '1';
        *p++ = (char)('0' + h % 10);
        *p++ = ':';
        p = put2(p, m);
        if (ampm) {
            *p++ = ' ';
            *p++ = pm ? 'P' : 'A';
            *p++ = 'M';
        }
    } else {
        p = put2(p, h);
        *p++ = ':';
        p = put2(p, m);
    }
    *p = 0;
    return p;
}

/* ------------------------------------------------------------------- moon */

static int isqrt(int v)
{
    int r = 0, b = 1 << 30;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return r;
}

/* maria: darker patches, in units of r/16 (x, y, radius) */

/* Moon from the NASA CGI Moon Kit near-side albedo, lit with the Lommel-Seeliger
 * law (the Moon's flat-looking disc and bright limb); 2x2 samples per pixel.
 * Seen from the southern hemisphere the face is turned 180 degrees. */
void draw_moon(u8 *buf, int stride, int cx, int cy, int r, int frac_q, int south)
{
    /* frac_q: lunation fraction * 1000. Sun direction: x right, z towards us */
    float e = 6.2831853f * frac_q / 1000.0f;
    int sx = (int)(sinf(e) * 4096.0f), sz = (int)(-cosf(e) * 4096.0f);
    if (south) sx = -sx;
    int R = r * 4 + 2;                       /* radius in quarter pixels */
    int R2 = R * R;
    int kR = (1 << 16) / R;                  /* reciprocal, so the loop has one divide per pixel */
    for (int py = -r; py <= r; py++) {
        for (int px = -r; px <= r; px++) {
            /* rim coverage from 2x2 samples; light from the pixel centre */
            int n = 0;
            for (int sy = -1; sy <= 1; sy += 2)
                for (int sxs = -1; sxs <= 1; sxs += 2) {
                    int xs = 4 * px + sxs, ys = 4 * py + sy;
                    if (xs * xs + ys * ys < R2) n++;
                }
            if (!n) continue;
            int xs = 4 * px, ys = 4 * py, d2 = xs * xs + ys * ys;
            if (d2 > R2 - 1) d2 = R2 - 1;
            int z = isqrt(R2 - d2);
            int tx = south ? -xs : xs, ty = south ? -ys : ys;
            int u = ((tx + R) * MOON_TEX * kR) >> 17, v = ((ty + R) * MOON_TEX * kR) >> 17;
            if (u > MOON_TEX - 1) u = MOON_TEX - 1;
            if (v > MOON_TEX - 1) v = MOON_TEX - 1;
            if (u < 0) u = 0;
            if (v < 0) v = 0;
            int alb = moon_tex[v * MOON_TEX + u];
            if (!alb) alb = 120;
            int mu0 = (int)(((long long)(xs * sx + z * sz) * kR) >> 16);   /* Q12 */
            int mu = (z * 4096 * kR) >> 16;
            int lit = 0;
            if (mu0 > 0) lit = mu0 * 8192 / (mu0 + mu);                  /* Lommel-Seeliger x2, Q12 */
            int val = (alb * (lit > 4096 ? 4096 : lit) >> 12) + alb / 40;  /* + earthshine */
            int vv = (val * 15 + 127) / 255;
            if (vv > 15) vv = 15;
            if (vv < 1) vv = 1;
            if (n < 4 && vv > 1) vv = (vv * n + (4 - n)) / 4;                /* soft rim */
            buf[(cy + py) * stride + cx + px] = (u8)(RAMP_MOON + vv);
        }
    }
}

/* ------------------------------------------------------------------- faces */

static int corner_cut(int x, int y)
{
    /* rounded corner radius 6 at the four outer corners and a small notch at
     * the hinge so the card reads as two flaps */
    const int r = 6;
    int dx = -1, dy = -1;
    if (x < r) dx = r - 1 - x;
    else if (x >= CARD_W - r) dx = x - (CARD_W - r);
    if (y < r) dy = r - 1 - y;
    else if (y >= CARD_H - r) dy = y - (CARD_H - r);
    if (dx >= 0 && dy >= 0 && dx * dx + dy * dy > (r - 1) * (r - 1) + 2)
        return 1;
    return 0;
}

void build_face(u8 *face, int value, int ampm, int no_leading_zero)
{
    int d0 = (value / 10) % 10, d1 = value % 10;
    const int digit_y = (CARD_H - BIG_H) / 2;

    for (int y = 0; y < CARD_H; y++) {
        int base = y < CARD_HALF ? RAMP_TOP : RAMP_BOT;
        for (int x = 0; x < CARD_W; x++) {
            u8 v;
            if (corner_cut(x, y))
                v = PAL_BG;
            else
                v = (u8)base;
            face[y * CARD_W + x] = v;
        }
    }

    int single = no_leading_zero && d0 == 0;
    int x0 = single ? (CARD_W - BIG_W) / 2 : (CARD_W - 2 * BIG_W) / 2;
    for (int n = single ? 1 : 0; n < 2; n++) {
        const u8 *g = big_digits[n == 0 ? d0 : d1];
        int gx = single ? x0 : x0 + n * BIG_W;
        for (int y = 0; y < BIG_H; y++) {
            int fy = digit_y + y;
            int base = fy < CARD_HALF ? RAMP_TOP : RAMP_BOT;
            for (int x = 0; x < BIG_W; x++) {
                int c = g[y * BIG_W + x];
                if (c)
                    face[fy * CARD_W + gx + x] = (u8)(base + c);
            }
        }
    }

    if (ampm == AMPM_AM || ampm == AMPM_PM)
        draw_text(face, CARD_W, 8, 6, ampm == AMPM_AM ? "AM" : "PM", RAMP_AMPM);
    else if (ampm != AMPM_NONE) {            /* unit under the digits, on the lower flap */
        const char *u = ampm == CARD_HOURS ? "HOURS" : "MINUTES";
        draw_text(face, CARD_W, (CARD_W - text_width(u)) / 2, digit_y + BIG_H - 1, u, RAMP_AMPM);
    }

    /* hinge: dark split line through the middle with side notches */
    for (int x = 0; x < CARD_W; x++) {
        face[(CARD_HALF - 1) * CARD_W + x] = PAL_HINGE;
        face[CARD_HALF * CARD_W + x] = PAL_HINGE;
    }
    for (int y = CARD_HALF - 3; y <= CARD_HALF + 2; y++) {
        face[y * CARD_W + 0] = PAL_BG;
        face[y * CARD_W + 1] = PAL_BG;
        face[y * CARD_W + CARD_W - 1] = PAL_BG;
        face[y * CARD_W + CARD_W - 2] = PAL_BG;
    }
}

/* ------------------------------------------------------------- card blit */

/* flap height table (x256): cos(i * 10 deg), i = 0..8 */
static const u16 cos_tab[9] = {256, 252, 241, 222, 196, 165, 128, 88, 44};

static u8 shade_lut[3][256];
static u32 inv_tab[CARD_HALF + 1];

static void build_luts(void)
{
    for (int s = 0; s < 3; s++)
        for (int i = 0; i < 256; i++) {
            int v = i;
            if (s > 0) {
                if (i >= RAMP_TOP && i < RAMP_TOP + 16)
                    v = (s == 1 ? RAMP_TOP_D1 : RAMP_TOP_D2) + (i - RAMP_TOP);
                else if (i >= RAMP_BOT && i < RAMP_BOT + 16)
                    v = (s == 1 ? RAMP_BOT_D1 : RAMP_BOT_D2) + (i - RAMP_BOT);
                else if (i >= RAMP_AMPM && i < RAMP_AMPM + 16)
                    v = (s == 1 ? RAMP_TOP_D1 : RAMP_TOP_D2) + (i - RAMP_AMPM) / 2;
            }
            shade_lut[s][i] = (u8)v;
        }
    for (int i = 1; i <= CARD_HALF; i++)
        inv_tab[i] = ((u32)CARD_HALF << 16) / (u32)i;
}

IWRAM_CODE static void copy_row(u32 *dst, const u32 *src)
{
    for (int i = 0; i < CARD_W / 4; i++)
        dst[i] = src[i];
}

IWRAM_CODE static void copy_row_lut(u32 *dst, const u32 *src, const u8 *lut)
{
    for (int i = 0; i < CARD_W / 4; i++) {
        u32 s = src[i];
        dst[i] = (u32)lut[s & 0xff] | ((u32)lut[(s >> 8) & 0xff] << 8) |
                 ((u32)lut[(s >> 16) & 0xff] << 16) | ((u32)lut[s >> 24] << 24);
    }
}

/* frame < 0: static new face. 0..ANIM_FRAMES-1: flipping from old to new. */
IWRAM_CODE void draw_card(u8 *page, int x, const u8 *old_face, const u8 *new_face, int frame)
{
    u8 *dst0 = page + CARD_Y * SCREEN_W + x;
    const int half = CARD_HALF;

    if (frame < 0 || frame >= ANIM_FRAMES) {
        for (int y = 0; y < CARD_H; y++)
            copy_row((u32 *)(dst0 + y * SCREEN_W), (const u32 *)(new_face + y * CARD_W));
        return;
    }

    const int phase_len = ANIM_FRAMES / 2;
    if (frame < phase_len) {
        /* phase 1: old top flap folds down towards the hinge, revealing new top */
        int fh = (half * cos_tab[frame]) >> 8;
        if (fh < 1) fh = 1;
        u32 inv = inv_tab[fh];
        const u8 *lut = shade_lut[frame < phase_len / 2 ? 1 : 2];
        int start = half - fh;
        for (int y = 0; y < half; y++) {
            u32 *d = (u32 *)(dst0 + y * SCREEN_W);
            if (y < start) {
                /* revealed new top, darker just above the falling flap */
                copy_row_lut(d, (const u32 *)(new_face + y * CARD_W),
                             shade_lut[y >= start - 6 ? 2 : 1]);
            } else {
                int src = (int)(((u32)(y - start) * inv) >> 16);
                if (src >= half) src = half - 1;
                copy_row_lut(d, (const u32 *)(old_face + src * CARD_W), lut);
            }
        }
        for (int y = half; y < CARD_H; y++)
            copy_row((u32 *)(dst0 + y * SCREEN_W), (const u32 *)(old_face + y * CARD_W));
    } else {
        /* phase 2: new bottom flap swings down from the hinge over old bottom */
        int f = frame - phase_len;
        int fh = (half * cos_tab[8 - f]) >> 8;
        if (fh < 1) fh = 1;
        u32 inv = inv_tab[fh];
        const u8 *lut = shade_lut[f < phase_len / 2 ? 2 : 1];
        for (int y = 0; y < half; y++)
            copy_row((u32 *)(dst0 + y * SCREEN_W), (const u32 *)(new_face + y * CARD_W));
        for (int y = half; y < CARD_H; y++) {
            u32 *d = (u32 *)(dst0 + y * SCREEN_W);
            int k = y - half;
            if (k < fh) {
                int src = half + (int)(((u32)k * inv) >> 16);
                if (src >= CARD_H) src = CARD_H - 1;
                copy_row_lut(d, (const u32 *)(new_face + src * CARD_W), lut);
            } else {
                /* old bottom, shadowed right under the swinging flap */
                copy_row_lut(d, (const u32 *)(old_face + y * CARD_W),
                             shade_lut[k < fh + 6 ? 2 : 1]);
            }
        }
    }
}

/* one digit of a static card straight into the page, for the stopwatch's
   hundredths: pos 0 = tens, 1 = ones. The rest of the card is already there. */
IWRAM_CODE void draw_card_digit(u8 *page, int x, int pos, int d)
{
    const u8 *g = big_digits[d];
    const int gx = (CARD_W - 2 * BIG_W) / 2 + pos * BIG_W, dy0 = (CARD_H - BIG_H) / 2;
    for (int y = 0; y < BIG_H; y++) {
        int fy = dy0 + y;
        u16 *dst = (u16 *)(page + (CARD_Y + fy) * SCREEN_W + x + gx);
        if (fy == CARD_HALF - 1 || fy == CARD_HALF) {
            for (int i = 0; i < BIG_W / 2; i++) dst[i] = (u16)(PAL_HINGE | (PAL_HINGE << 8));
            continue;
        }
        const u8 *gr = g + y * BIG_W;
        int base = fy < CARD_HALF ? RAMP_TOP : RAMP_BOT;
        for (int i = 0; i < BIG_W / 2; i++)
            dst[i] = (u16)((base + gr[2 * i]) | ((base + gr[2 * i + 1]) << 8));
    }
}

/* ------------------------------------------------------------- info line */

static u8 info_buf[INFO_H * SCREEN_W] __attribute__((aligned(4)));

static char *put_n(char *p, int v)
{
    char t[8];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}

char *put2(char *p, int v);

char *fmt_clock(char *p, int s)
{
    if (s >= 3600) {
        p = put_n(p, s / 3600);
        *p++ = ':';
        p = put2(p, s / 60 % 60);
    } else {
        p = put2(p, s / 60);
    }
    *p++ = ':';
    p = put2(p, s % 60);
    *p = 0;
    return p;
}

char *fmt_dur(char *p, int s)
{
    if (s % 60) return fmt_clock(p, s);
    int h = s / 3600, m = s / 60 % 60;
    if (h) {
        p = put_n(p, h);
        *p++ = 'H';
        *p = 0;
        if (!m) return p;
        *p++ = ' ';
    }
    p = put_n(p, m);
    const char *u = " MIN";
    while (*u) *p++ = *u++;
    *p = 0;
    return p;
}

char *put2(char *p, int v)
{
    *p++ = (char)('0' + (v / 10) % 10);
    *p++ = (char)('0' + v % 10);
    return p;
}

/* alarm on: a bell and the alarm time, from (x, y); returns the end x */
int g_alarm_min = -1;
int g_dst_now;
int g_utc_now;
/* half sun on the horizon with a small up / down arrow (11 x 9) */
static void horizon_icon(u8 *buf, int stride, int x, int y, int up, int grey);
void draw_sun_icon(u8 *buf, int stride, int x, int y, int up) { horizon_icon(buf, stride, x, y, up, 0); }
void draw_moon_icon(u8 *buf, int stride, int x, int y, int up) { horizon_icon(buf, stride, x, y, up, 1); }

static void horizon_icon(u8 *buf, int stride, int x, int y, int up, int grey)
{
    static const char *const rows[2][9] = {
        {"    ###    ", "     #     ", "           ", "           ", "    ...    ", "   .....   ",
         "  .......  ", "  .......  ", "-----------"},
        {"     #     ", "    ###    ", "           ", "           ", "    ...    ", "   .....   ",
         "  .......  ", "  .......  ", "-----------"}};
    for (int yy = 0; yy < 9; yy++)
        for (int xx = 0; xx < 11; xx++) {
            char c = rows[up ? 1 : 0][yy][xx];
            if (c != ' ')
                buf[(y + yy) * stride + x + xx] = c == '-' ? PAL_SEP
                                                : grey ? (u8)(RAMP_TEXT + (c == '#' ? 13 : 9))
                                                : c == '#' ? PAL_ACCENT : PAL_SUN;
        }
}

void draw_bell(u8 *buf, int stride, int x, int y)
{
    static const char *bell[9] = {"   ##   ", "  ####  ", " ###### ", " ###### ", " ###### ",
                                  "########", "########", "        ", "   ##   "};
    for (int yy = 0; yy < 9; yy++)
        for (int xx = 0; xx < 8; xx++)
            if (bell[yy][xx] == '#') buf[(y + 1 + yy) * stride + x + xx] = RAMP_HINT + 11;
}

int draw_alarm_tag(u8 *buf, int stride, int x, int y, int alarm_min, int mode12)
{
    draw_bell(buf, stride, x, y);
    char t[12];
    fmt_hm(t, alarm_min, mode12, 1);
    return draw_text(buf, stride, x + 12, y, t, RAMP_HINT);
}

static const char *const WEEKDAYS[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};

void draw_info(u8 *page, const InfoState *st)
{
    g_info_scroll = 0;   /* no city scroll on timer, alarm, or stopwatch cards */
    g_info_scroll = 0;
    for (int i = 0; i < INFO_H * SCREEN_W; i++)
        info_buf[i] = PAL_BG;

    const int bar_y = 2, line1 = 10, line2 = 27;
    const int left = CARD0_X, right = CARD1_X + CARD_W;

    /* top strip above the cards: alarm bell and time */
    for (int i = 0; i < TOP_H * SCREEN_W; i++)
        info_buf[i] = PAL_BG;
    if (st->alarm_min >= 0) draw_alarm_tag(info_buf, SCREEN_W, left, 0, st->alarm_min, st->mode12);
    if (st->dst_tag && st->now_min < 0)
        draw_text(info_buf, SCREEN_W, right - text_width("DST"), 0, "DST", RAMP_TEXT);
    if (st->now_min >= 0) {
        char t[12];
        fmt_hm(t, st->now_min, st->mode12, 1);
        draw_text(info_buf, SCREEN_W, right - text_width(t), 0, t, RAMP_WHITE);
        if (st->dst_tag)                     /* daylight saving time: "DST" before the time */
            draw_text(info_buf, SCREEN_W, right - text_width(t) - 5 - text_width("DST"), 0, "DST", RAMP_HINT);
    }
    {
        u32 *dst = (u32 *)page;
        const u32 *src = (const u32 *)info_buf;
        for (int i = 0; i < TOP_H * SCREEN_W / 4; i++) dst[i] = src[i];
    }
    for (int i = 0; i < TOP_H * SCREEN_W; i++)
        info_buf[i] = PAL_BG;

    if (st->custom) {
        if (st->set_mode) {
            int cx = st->set_field == 3 ? CARD0_X : CARD1_X;
            for (int y = bar_y; y < bar_y + 2; y++)
                for (int x = cx; x < cx + CARD_W; x++)
                    info_buf[y * SCREEN_W + x] = PAL_ACCENT;
        } else if (st->bar_q >= 0) {
            int fill = (right - left) * st->bar_q / 1000;
            for (int y = bar_y; y < bar_y + 2; y++)
                for (int x = left; x < right; x++)
                    info_buf[y * SCREEN_W + x] = (u8)(x - left < fill ? PAL_BAR_FILL : PAL_BAR_TRACK);
        }
        draw_text(info_buf, SCREEN_W, left, line1, st->l1, st->flash ? RAMP_ACCENT : RAMP_HINT);
        draw_text(info_buf, SCREEN_W, right - text_width(st->r1), line1, st->r1, st->r1_ramp ? st->r1_ramp : RAMP_TEXT);
        draw_text(info_buf, SCREEN_W, (SCREEN_W - text_width(st->l2)) / 2, line2, st->l2, RAMP_HINT);
        goto copy;
    }

    if (!st->set_mode) {
        /* seconds progress bar */
        int fill = (right - left) * st->dt.second / 59;
        for (int y = bar_y; y < bar_y + 2; y++)
            for (int x = left; x < right; x++)
                info_buf[y * SCREEN_W + x] = (u8)(x - left < fill ? PAL_BAR_FILL : PAL_BAR_TRACK);
    } else {
        /* underline the card being edited */
        int cx = st->set_field == 3 ? CARD0_X : st->set_field == 4 ? CARD1_X : -1;
        if (cx >= 0)
            for (int y = bar_y; y < bar_y + 2; y++)
                for (int x = cx; x < cx + CARD_W; x++)
                    info_buf[y * SCREEN_W + x] = PAL_ACCENT;
    }

    /* date: YYYY.MM.DD WEEKDAY, edited field in accent colour */
    char part[8];
    int x = left;
    int fields[3] = {st->dt.year, st->dt.month, st->dt.day};
    for (int i = 0; i < 3; i++) {
        char *p = part;
        if (i == 0) {
            p = put2(p, fields[0] / 100);
            p = put2(p, fields[0] % 100);
        } else {
            p = put2(p, fields[i]);
        }
        *p = 0;
        int hl = st->set_mode && st->set_field == i;
        x = draw_text(info_buf, SCREEN_W, x, line1, part, hl ? RAMP_ACCENT : RAMP_WHITE);
        if (i < 2)
            x = draw_text(info_buf, SCREEN_W, x, line1, ".", RAMP_WHITE);
    }
    x = draw_text(info_buf, SCREEN_W, x + 6, line1, WEEKDAYS[st->weekday], RAMP_WHITE);

    /* right side: city, or status */
    const char *rtxt = st->city;
    int rramp = RAMP_ACCENT;
    if (st->set_mode) {
        rtxt = "SET TIME";
        rramp = RAMP_ACCENT;
    } else if (!st->has_rtc && (st->dt.second & 1)) {
        rtxt = "NO RTC";
        rramp = RAMP_TEXT;
    }
    {   /* a long name scrolls in the room left by the date */
        int avail = right - x - 10;
        g_info_scroll = text_width(rtxt) > avail;
        if (g_info_scroll) draw_text_scroll(info_buf, SCREEN_W, right - avail, line1, avail, rtxt, rramp);
        else draw_text(info_buf, SCREEN_W, right - text_width(rtxt), line1, rtxt, rramp);
    }

    if (st->set_mode) {
        const char *h = "B CANCEL   A SAVE";
        draw_text(info_buf, SCREEN_W, (SCREEN_W - text_width(h)) / 2, line2, h, RAMP_HINT);
    } else if (st->show_hint) {
        const char *h = st->show_hint == 1 ? "< > CITY      L/R VIEW" : "SELECT MODE      START OPTION";
        draw_text(info_buf, SCREEN_W, (SCREEN_W - text_width(h)) / 2, line2, h, RAMP_HINT);
    } else if (st->l2[0]) {
        draw_text(info_buf, SCREEN_W, left, line2, st->l2, RAMP_TEXT);
    } else {
        char t[16];
        int xx = left;
        if (st->sun_state == 1) {
            draw_text(info_buf, SCREEN_W, xx, line2, "MIDNIGHT SUN", RAMP_TEXT);
        } else if (st->sun_state == 2) {
            draw_text(info_buf, SCREEN_W, xx, line2, "POLAR NIGHT", RAMP_TEXT);
        } else {
            xx = draw_text(info_buf, SCREEN_W, xx, line2, "RISE ", RAMP_HINT);
            fmt_hm(t, st->rise, st->mode12, 1);
            xx = draw_text(info_buf, SCREEN_W, xx, line2, t, RAMP_TEXT);
            xx = draw_text(info_buf, SCREEN_W, xx + 8, line2, "SET ", RAMP_HINT);
            fmt_hm(t, st->set, st->mode12, 1);
            draw_text(info_buf, SCREEN_W, xx, line2, t, RAMP_TEXT);
        }
        char *p = t;
        int v = st->illum;
        if (v >= 100) *p++ = '1';
        if (v >= 10) *p++ = (char)('0' + (v / 10) % 10);
        *p++ = (char)('0' + v % 10);
        *p++ = '%';
        *p = 0;
        int tw = text_width(t);
        draw_text(info_buf, SCREEN_W, right - tw, line2, t, RAMP_TEXT);
        draw_moon(info_buf, SCREEN_W, right - tw - 10, line2 + 6, 5, st->moon_q, st->south);
    }

copy:;
    u32 *dst = (u32 *)(page + INFO_Y * SCREEN_W);
    const u32 *src = (const u32 *)info_buf;
    for (int i = 0; i < INFO_H * SCREEN_W / 4; i++)
        dst[i] = src[i];
}

void clear_page(u8 *page)
{
    u32 *p = (u32 *)page;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++)
        p[i] = 0; /* PAL_BG == 0 */
}
