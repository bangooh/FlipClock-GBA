/* Indexed Mode 4 station clock. The dial and ticks are static in ROM.
 * Only the three hands and the tip of the seconds hand are rasterized. */
#include "screens.h"
#include "cos_table.h"

enum { BLACK = ANALOG_BLACK, WHITE = BLACK + 31, ON_WHITE = 48, ON_BLACK = 80 };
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

enum {
    DIAL_ROWS = 2 * PLACE_RADIUS + 1,
    DIAL_WORDS = (DIAL_ROWS + 3) / 4,
    LEFT = PLACE_X - PLACE_RADIUS,
    TOP = PLACE_Y - PLACE_RADIUS
};
_Static_assert(LEFT % 4 == 0 && SCREEN_W % 4 == 0, "Dial must be word aligned");
_Static_assert(LEFT >= 0 && LEFT + 4 * DIAL_WORDS <= SCREEN_W &&
               TOP >= 0 && TOP + DIAL_ROWS <= SCREEN_H, "Dial outside the screen");
#include "analog_dial.h"

/* [lo, hi) are 32-bit word offsets from the dial's left edge for one row.
 * The empty interval has lo > hi so the union works even on an empty row. */
typedef struct { u8 lo, hi; } Span;

static inline void include_span(Span *bounds, int y, int x0, int x1)
{
    Span *s = &bounds[PLACE_RADIUS + y];
    int lo = (PLACE_RADIUS + x0) / 4;
    int hi = (PLACE_RADIUS + x1) / 4 + 1;
    if (lo < s->lo) s->lo = (u8)lo;
    if (hi > s->hi) s->hi = (u8)hi;
}

/* Full-screen composition is only required on entry or a layout change. */
IWRAM_CODE static void face(u8 *buf)
{
    const u32 black = BLACK * 0x01010101u;
    u32 *dst = (u32 *)buf;
    for (int y = 0; y < SCREEN_H; y++, dst += SCREEN_W / 4) {
        int i = 0;
        if (y >= TOP && y < TOP + DIAL_ROWS) {
            for (; i < LEFT / 4; ++i) dst[i] = black;
            for (int j = 0; j < DIAL_WORDS; ++j) dst[i++] = dial[y - TOP][j];
        }
        for (; i < SCREEN_W / 4; ++i) dst[i] = black;
    }
}

/* A square-ended radial stroke. Distances are signed pixels along the hand.
 * Rasterize the narrow bounding box in local coordinates using Q14 steps. */
IWRAM_CODE static void stroke(u8 *center, Span *bounds, int dx, int dy, int from, int to,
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
        int first = xmax + 1, last = x0 - 1;
        int along = x0 * dx + y * dy, across = x0 * dy - y * dx;
        for (int x = x0; x <= xmax; ++x, along += dx, across += dy) {
            int cover = margin - mag(across);
            if (cover <= 0 || along <= start || along >= end) {
                if (first <= last) break; /* a stroke is convex */
                continue;
            }
            if (x < first) first = x;
            last = x;
            cover = lesser(cover, lesser(along - start, end - along));
            int opacity = lesser(31, cover >> 9);
            if (red)
                row[x] = (u8)((row[x] < BLACK + 16 ? ON_BLACK : ON_WHITE) + opacity);
            else
                row[x] = (u8)lesser(row[x], WHITE - opacity);
        }
        if (first <= last) include_span(bounds, y, first, last);
    }
}

/* Red disc with a 6.5-pixel radius. Keep the centre at subpixel precision
 * to avoid a wobble when it moves round the dial. */
IWRAM_CODE static void seconds_dot(u8 *center, Span *bounds, int dx, int dy)
{
    int cx = (dx * 41 + 512) >> 10, cy = (dy * 41 + 512) >> 10;
    int ix = cx >> 4, iy = cy >> 4;
    for (int y = iy - 7; y <= iy + 7; ++y) {
        int first = ix + 8, last = ix - 8;
        int v = 16 * y - cy;
        for (int x = ix - 7; x <= ix + 7; ++x) {
            int u = 16 * x - cx;
            int d = u * u + v * v;
            if (d >= 112 * 112) continue;
            if (x < first) first = x;
            last = x;
            u8 *p = center + y * SCREEN_W + x;
            if (d <= 96 * 96 || *p >= ON_WHITE) *p = ON_WHITE + 31;
            else {
                int alpha = ((112 * 112 - d) * 31) / (112 * 112 - 96 * 96);
                *p = (u8)((*p < BLACK + 16 ? ON_BLACK : ON_WHITE) + alpha);
            }
        }
        if (first <= last) include_span(bounds, y, first, last);
    }
}

static void hands(u8 *buf, const DateTime *local, Span *bounds)
{
    enum { TURN = 1024 * 256 };
    u8 *center = buf + PLACE_Y * SCREEN_W + PLACE_X;
    for (int i = 0; i < DIAL_ROWS; ++i)
        bounds[i] = (Span){DIAL_WORDS, 0};

    /* One sample for all three hands and the right-hand digital display. */
    int s = local->second, m = local->minute * 60 + s;
    int h = (local->hour % 12) * 3600 + m;
    int ah = (h * (TURN / 16) + 1350) / 2700;
    int am = (m * TURN + 1800) / 3600;
    int as = (s * TURN + 30) / 60;
    stroke(center, bounds, cosine(ah + 3 * TURN / 4), -cosine(ah), -15, 42, ONE * 7 / 2, 0);
    stroke(center, bounds, cosine(am + 3 * TURN / 4), -cosine(am), -16, 61, ONE * 5 / 2, 0);
    int dx = cosine(as + 3 * TURN / 4), dy = -cosine(as);
    stroke(center, bounds, dx, dy, -22, 41, ONE * 13 / 16, 1);
    seconds_dot(center, bounds, dx, dy);
}

void analog_face(u8 *buf, const DateTime *local)
{
    Span unused[DIAL_ROWS];
    face(buf);
    hands(buf, local, unused);
}

/* The shared staging buffer holds the last rendering. The hidden VRAM page
 * usually holds the one before that. They need different sets of old spans. */
typedef struct {
    Span page[2][DIAL_ROWS];
    int last;
} HandHistory;
#ifndef HOST_BUILD
__attribute__((section(".clockram"), aligned(4)))
#endif
static HandHistory history;

#ifdef FLIPCLOCK_PROFILE
extern unsigned fc_analog_bytes;
#endif

/* The caller initializes both pages with full draws before reusing them.
 * On a full draw it also composites the sidebar and presents the whole page.
 * A partial update stays within the dial (longest hand 61 px, radius 68). */
IWRAM_CODE void analog_update(u8 *buf, u8 *page, const DateTime *local, int bp, int full)
{
    Span *target = history.page[bp];
    if (full) {
        face(buf);
        hands(buf, local, target);
    } else {
        u32 *src = (u32 *)(buf + TOP * SCREEN_W + LEFT);
        Span *old = history.page[history.last];
        for (int r = 0; r < DIAL_ROWS; ++r) {
            u32 *row = src + r * (SCREEN_W / 4);
            for (int x = old[r].lo; x < old[r].hi; ++x) row[x] = dial[r][x];
        }
        Span next[DIAL_ROWS];
        hands(buf, local, next);
        volatile u32 *dst = (volatile u32 *)(page + TOP * SCREEN_W + LEFT);
        for (int r = 0; r < DIAL_ROWS; ++r) {
            int lo = lesser(target[r].lo, next[r].lo);
            int hi = target[r].hi > next[r].hi ? target[r].hi : next[r].hi;
            target[r] = next[r];
            if (lo >= hi) continue;
            int offset = r * (SCREEN_W / 4);
            for (int x = lo; x < hi; ++x) dst[offset + x] = src[offset + x];
#ifdef FLIPCLOCK_PROFILE
            fc_analog_bytes += 4 * (hi - lo);
#endif
        }
    }
    history.last = bp;
}
