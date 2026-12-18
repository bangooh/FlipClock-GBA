/* Analog station clock. All geometry is rasterized into the shared Mode 4
 * staging buffer, so no bitmap, separate hand sprites or extra RAM is needed. */
#include "screens.h"
#include "cos_table.h"

enum { BLACK = 16, WHITE = BLACK + 31, ON_WHITE = 48, ON_BLACK = 80 };
enum { ONE = 1 << 14, HALF = ONE / 2 };

/* The same 96 slots as the cards. The second hand crosses both white and
 * black, so keep a red blend ramp for each background. */
void palette_analog(u16 *pal)
{
    for (int i = 0; i < 32; ++i) {
        pal[BLACK + i] = (u16)(i * 0x421);
        pal[ON_WHITE + i] = (u16)(31 + (31 - i) * 0x420);
        pal[ON_BLACK + i] = (u16)i;
    }
}

/* A quarter-step at the rim of a 68-pixel dial is visible. Interpolate
 * between the existing 1024 cosine entries using 8 fractional bits. */
static int cosine(int angle)
{
    int k = angle >> 8;
    int c = cos1024[k & 1023];
    return c + (((cos1024[(k + 1) & 1023] - c) * (angle & 255) + 128) >> 8);
}

static inline int mag(int v) { return v < 0 ? -v : v; }
static inline int lesser(int a, int b) { return a < b ? a : b; }

/* Fill from the centre to the rim. Only pixels on the circumference need
 * a coverage calculation. cx is word-aligned, as is every complete row. */
IWRAM_CODE static void face(u8 *buf)
{
    const int r = PLACE_RADIUS;
    const u32 white4 = WHITE * 0x01010101u;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; ++i)
        ((u32 *)buf)[i] = BLACK * 0x01010101u;

    int edge = r;
    for (int y = 0; y <= r; ++y) {
        u8 *up = buf + (PLACE_Y - y) * SCREEN_W + PLACE_X;
        u8 *down = buf + (PLACE_Y + y) * SCREEN_W + PLACE_X;
        int rr = r * r - y * y;
        while (edge * edge > rr + r) --edge;
        int x = edge;
        for (; x >= 0 && x * x > rr - r; --x) {
            int shade = ((rr + r - x * x) * 31 + r) / (2 * r);
            up[-x] = up[x] = down[-x] = down[x] = (u8)(BLACK + shade);
        }
        if (x < 0) continue;
        int n = x / 4;
        for (int i = -n; i < n; ++i) {
            ((u32 *)up)[i] = white4;
            ((u32 *)down)[i] = white4;
        }
        for (int i = n * 4; i <= x; ++i)
            up[-i] = up[i] = down[-i] = down[i] = WHITE;
    }
}

/* A square-ended radial stroke. Distances are signed pixels along the hand.
 * Rasterize the narrow bounding box in local coordinates using Q14 steps. */
IWRAM_CODE static void stroke(u8 *center, int dx, int dy, int from, int to,
                              int half_width, int red)
{
    int x0 = lesser(dx * from, dx * to);
    int y0 = lesser(dy * from, dy * to);
    int margin = half_width + HALF;
    int xmax = (x0 + mag(dx * (to - from)) + margin) >> 14;
    int ymax = (y0 + mag(dy * (to - from)) + margin) >> 14;
    x0 = (x0 - margin) >> 14;
    y0 = (y0 - margin) >> 14;
    int start = from * ONE - HALF, end = to * ONE + HALF;
    for (int y = y0; y <= ymax; ++y) {
        u8 *row = center + y * SCREEN_W;
        int along = x0 * dx + y * dy, across = x0 * dy - y * dx;
        for (int x = x0; x <= xmax; ++x, along += dx, across += dy) {
            int cover = margin - mag(across);
            if (cover <= 0) continue;
            cover = lesser(cover, lesser(along - start, end - along));
            if (cover <= 0) continue;
            int opacity = lesser(31, cover >> 9);
            if (red)
                row[x] = (u8)((row[x] < BLACK + 16 ? ON_BLACK : ON_WHITE) + opacity);
            else
                row[x] = (u8)lesser(row[x], WHITE - opacity);
        }
    }
}

/* Red disc with a 6.5-pixel radius. Keep the centre at subpixel precision
 * to avoid a wobble when it moves round the dial. */
IWRAM_CODE static void seconds_dot(u8 *center, int dx, int dy)
{
    int cx = (dx * 41 + 512) >> 10, cy = (dy * 41 + 512) >> 10;
    int ix = cx >> 4, iy = cy >> 4;
    for (int y = iy - 7; y <= iy + 7; ++y) {
        int v = 16 * y - cy;
        for (int x = ix - 7; x <= ix + 7; ++x) {
            int u = 16 * x - cx;
            int d = u * u + v * v;
            if (d >= 112 * 112) continue;
            u8 *p = center + y * SCREEN_W + x;
            if (d <= 96 * 96 || *p >= ON_WHITE) *p = ON_WHITE + 31;
            else {
                int alpha = ((112 * 112 - d) * 31) / (112 * 112 - 96 * 96);
                *p = (u8)((*p < BLACK + 16 ? ON_BLACK : ON_WHITE) + alpha);
            }
        }
    }
}

void analog_face(u8 *buf, const DateTime *local)
{
    enum { TURN = 1024 * 256 };
    face(buf);
    u8 *center = buf + PLACE_Y * SCREEN_W + PLACE_X;
    for (int n = 0; n < 60; ++n) {
        int a = (n * TURN + 30) / 60;
        int major = n % 5 == 0;
        stroke(center, cosine(a + 3 * TURN / 4), -cosine(a),
               major ? 48 : 58, 63, major ? ONE * 9 / 4 : ONE * 7 / 8, 0);
    }

    /* One sample for all three hands and the right-hand digital display. */
    int s = local->second, m = local->minute * 60 + s;
    int h = (local->hour % 12) * 3600 + m;
    int ah = (h * (TURN / 16) + 1350) / 2700;
    int am = (m * TURN + 1800) / 3600;
    int as = (s * TURN + 30) / 60;
    stroke(center, cosine(ah + 3 * TURN / 4), -cosine(ah), -15, 42, ONE * 7 / 2, 0);
    stroke(center, cosine(am + 3 * TURN / 4), -cosine(am), -16, 61, ONE * 5 / 2, 0);
    int dx = cosine(as + 3 * TURN / 4), dy = -cosine(as);
    stroke(center, dx, dy, -22, 41, ONE * 13 / 16, 1);
    seconds_dot(center, dx, dy);
}
