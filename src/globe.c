/* Earth view: orthographic globe centred on the selected place, lit by the
 * real sun position, with city lights on the night side. */
#include "screens.h"
#include "globe_data.h"
#include "globe_relief.h"
#include "globe_fx.h"
#include "cos_table.h"
#define cos1024_q(a) cos1024[(a) & 1023]
#include <math.h>
#ifdef HOST_BUILD
#include <stdio.h>
#endif

#define GX PLACE_X
#define GY PLACE_Y
#define GR PLACE_RADIUS
#define GN 14700                      /* > pi * 68^2 */

/* palette slots 176..239 (64 colours) */
enum { G_DAY = 176, G_DIM = 192, G_NIGHT = 208, G_AUR = 221, G_GLOW = 224,
       C_CLOUD = 232, C_CLOUD_G = 233, C_CLOUD_T = 234, C_CLOUD_N = 235,
       C_SNOW = 236, C_SNOW_S = 237, C_ICE = 238, C_GLINT = 239,
       /* translucent cloud layers, borrowed from the clock card ramps (16..111) */
       G_SH2 = 16, G_SH1 = 32,      /* sphere shading: 2/3 and 1/3 of the way from day to dim */
       CB1 = 48, CB2 = 64,          /* lit terrain under thin / medium cloud */
       NT = 80,                     /* night: the day texture in faint moonlight (16) */
       CS1 = 96, CS2 = 99,
       SN_N = 102,                  /* snow at night, 6 tones by ground cover and relief */
       G_PIN_HI = 108, G_PIN_SH = 109, G_PIN_C = 110, G_PIN_SHADOW = 111,   /* map pin shading */
       /* neutral grey snow / sea-ice tones, borrowed from the AM/PM ramp (144..159) */
       SN_L = 144, SN_D = 152, SN_I = 156 };       /* snow, snow-shade, ice under cloud (3 each) */

static void build_rim(void);
static void rim_normals(void);
static int rim_n = -1;
static int c_ee[3], c_en[3], c_ec[3];

/* Projection tables in ROM: for every whole degree of latitude, the texture
 * row/column and surface normal of each disk pixel with the centre on the
 * prime meridian. Any longitude is the same picture turned about the pole:
 * a column shift for the texture and the sun turned the other way. */
#define PROJ_LATS 181
static short span_x0[2 * GR + 1], span_n[2 * GR + 1], span_i0[2 * GR + 1];
static int proj_np;                    /* disk pixels */
static const u8 *P_row;
static const u16 *P_col;
static const signed char (*P_nrm)[3];
/* built at run time into EWRAM (about 88 KB) for the current whole latitude */
EWRAM_BSS static u8 h_row[GN]; EWRAM_BSS static u16 h_col[GN]; EWRAM_BSS static signed char h_nrm[GN][3];
__attribute__((unused)) static int proj_blk(void) { return (proj_np * 6 + 7) & ~3; }
static float c_lat = 1000, c_lon = 1000;

extern u8 scr[SCREEN_W * SCREEN_H];

/* optional effects, switched from the menu */
static int opt_clouds, opt_aurora;
void globe_set_options(int clouds, int aurora)
{
    opt_clouds = clouds;
    opt_aurora = aurora;
}

#ifdef DBG_LOOPS
volatile u32 dbg_t[10];
#define TCLK() ((u32)(*(volatile u16 *)0x04000100) | ((u32)(*(volatile u16 *)0x04000104) << 16))
#define TMARK(i) dbg_t[i] = TCLK()
#else
#define TMARK(i)
#endif

static u16 rgb(int r, int g, int b) { return (u16)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)); }

static u16 gpal_cache[256];          /* uses slots 16..111 and 176..239 */
static int gpal_ready;

__attribute__((unused)) static u16 mix(const int a[3], const int c[3], int k)   /* k/16 of c over a */
{
    return rgb(a[0] + (c[0] - a[0]) * k / 16, a[1] + (c[1] - a[1]) * k / 16, a[2] + (c[2] - a[2]) * k / 16);
}

static void build_gpal(void)
{
    u16 *hi = gpal_cache, *lo __attribute__((unused)) = gpal_cache;
    int day[16][3], dim[16][3], night[13][3];
    for (int i = 0; i < 16; i++) {
        static const unsigned char sea[4][3] = {     /* brighter blue sea: coast .. deep */
            {52, 106, 164}, {40, 96, 158}, {34, 86, 148}, {30, 76, 136}};
        const unsigned char *c = i >= 12 ? sea[i - 12] : globe_day_rgb[i];
        day[i][0] = c[0]; day[i][1] = c[1]; day[i][2] = c[2];
        dim[i][0] = c[0] * 62 / 100; dim[i][1] = c[1] * 64 / 100; dim[i][2] = c[2] * 70 / 100 + 6;
        hi[G_DAY + i] = rgb(day[i][0], day[i][1], day[i][2]);
        hi[G_DIM + i] = rgb(dim[i][0], dim[i][1], dim[i][2]);
        hi[G_SH2 + i] = rgb((day[i][0] * 2 + dim[i][0]) / 3, (day[i][1] * 2 + dim[i][1]) / 3, (day[i][2] * 2 + dim[i][2]) / 3);
        hi[G_SH1 + i] = rgb((day[i][0] + dim[i][0] * 2) / 3, (day[i][1] + dim[i][1] * 2) / 3, (day[i][2] + dim[i][2] * 2) / 3);
    }
    /* night: 0 sea, 1 land, 2 bright land / snow, 3..12 city lights, 13..15 aurora */
    static const int n0[3][3] = {{7, 10, 22}, {14, 16, 22}, {48, 52, 62}};   /* deep-night sea, land; snow */
    for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) night[i][k] = n0[i][k];
    for (int i = 0; i < 10; i++) {
        float t = (i + 1) / 10.0f, k = t * t;
        night[3 + i][0] = (int)(70 + 185 * k); night[3 + i][1] = (int)(62 + 146 * k); night[3 + i][2] = (int)(48 + 74 * k);
    }
    for (int i = 0; i < 13; i++) hi[G_NIGHT + i] = rgb(night[i][0], night[i][1], night[i][2]);
    hi[G_AUR + 0] = rgb(30, 110, 70);
    hi[G_AUR + 1] = rgb(60, 200, 120);
    hi[G_AUR + 2] = rgb(150, 255, 180);
    for (int i = 0; i < 8; i++) {                       /* atmosphere rim */
        int l = i * 15 / 7;
        hi[G_GLOW + i] = rgb(8 + 70 * l / 15, 10 + 130 * l / 15, 18 + 237 * l / 15);
    }
    /* clouds: neutral white/grey; snow and ice: blue-tinted, so they read differently */
    static const int cw[3] = {244, 244, 244}, cg[3] = {176, 178, 184}, ct[3] = {118, 120, 132}, cn[3] = {34, 38, 50};
    static const int sn[3][3] = {{206, 224, 246}, {150, 172, 200}, {178, 204, 228}};
    hi[C_CLOUD] = rgb(cw[0], cw[1], cw[2]);
    hi[C_CLOUD_G] = rgb(cg[0], cg[1], cg[2]);
    hi[C_CLOUD_T] = rgb(ct[0], ct[1], ct[2]);
    hi[C_CLOUD_N] = rgb(cn[0], cn[1], cn[2]);
    hi[C_SNOW] = rgb(sn[0][0], sn[0][1], sn[0][2]);
    hi[C_SNOW_S] = rgb(sn[1][0], sn[1][1], sn[1][2]);
    hi[C_ICE] = rgb(sn[2][0], sn[2][1], sn[2][2]);
    hi[C_GLINT] = rgb(222, 232, 240);
    /* snow under forest canopy reads dark grey, open snow and ice sheets near white */
    static const u8 snl[8] = {92, 112, 134, 156, 178, 200, 222, 242};
    static const u8 sni[4] = {140, 162, 184, 204};      /* sea ice: duller than land snow */
    for (int i = 0; i < 8; i++) hi[SN_L + i] = rgb(snl[i], snl[i], snl[i]);
    for (int i = 0; i < 4; i++) {
        int g = 72 + i * 18;
        hi[SN_D + i] = rgb(g, g, g + 2);
        hi[SN_I + i] = rgb(sni[i], sni[i], sni[i] + 2);
    }
    /* translucent cloud: thin = 6/16, medium = 11/16 of the cloud colour over the ground */
    for (int i = 0; i < 16; i++) {
        lo[CB1 + i] = mix(day[i], cw, 6);
        lo[CB2 + i] = mix(day[i], cw, 11);
    }
    lo[G_PIN_HI] = rgb(255, 190, 110);                  /* pin: highlight, shade, hole, ground shadow */
    lo[G_PIN_SH] = rgb(204, 102, 20);
    lo[G_PIN_C] = rgb(128, 54, 8);
    lo[G_PIN_SHADOW] = rgb(8, 8, 10);
    for (int i = 0; i < 6; i++) {                       /* night snow: faint, blue-grey */
        int g = 22 + i * 8;
        lo[SN_N + i] = rgb(g * 9 / 10, g * 19 / 20, g + 8);
    }
    for (int i = 0; i < 16; i++)                        /* terrain at night, blue-tinted; sea darker */
        lo[NT + i] = i >= 12 ? rgb(day[i][0] * 9 / 100 + 1, day[i][1] * 13 / 100 + 2, day[i][2] * 24 / 100 + 6)
                             : rgb(day[i][0] * 22 / 100 + 4, day[i][1] * 24 / 100 + 5, day[i][2] * 28 / 100 + 9);
    for (int i = 0; i < 3; i++) {
        lo[CS1 + i] = mix(sn[i], i == 1 ? ct : cw, 6);
        lo[CS2 + i] = mix(sn[i], i == 1 ? ct : cw, 11);
    }
    gpal_ready = 1;
}

void palette_globe(u16 *pal)
{
    if (!gpal_ready) build_gpal();
    for (int i = 16; i < 112; i++) pal[i] = gpal_cache[i];
    for (int i = 144; i < 160; i++) pal[i] = gpal_cache[i];
    for (int i = 176; i < 240; i++) pal[i] = gpal_cache[i];
}

__attribute__((unused)) static int isqrt32(u32 v)
{
    u32 r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return (int)r;
}

static u16 recip16[1025];          /* 65536 / i, for division-free atan */
static short xq[2 * GR + 1];        /* screen offset -> Q14 */

static inline __attribute__((always_inline)) int isqrt_fast(u32 v)
{
    u32 r = 0, b = 1u << 28;
    while (b > v) b >>= 2;
    while (b) {
        if (v >= r + b) { v -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return (int)r;
}

/* one projected pixel: texture row/col and normal for screen offset (x, y), Q14 */
static inline __attribute__((always_inline)) void proj_pxz(int x, int y, int z, const int *ec, const int *ee, const int *en,
                                                        const u16 *rc, const unsigned char *asr, const unsigned short *at,
                                                        u8 *rows, u16 *cols, signed char (*nrm)[3], int n)
{
    int P0 = (int)(((s32)z * ec[0] + (s32)x * ee[0] + (s32)y * en[0]) >> 14);
    int P1 = (int)(((s32)z * ec[1] + (s32)x * ee[1] + (s32)y * en[1]) >> 14);
    int P2 = (int)(((s32)z * ec[2] + (s32)x * ee[2] + (s32)y * en[2]) >> 14);
    int pz = P2 > 16384 ? 16384 : P2 < -16384 ? -16384 : P2;
    rows[n] = asr[(pz + 16384) >> 5];
    int ax = P0 < 0 ? -P0 : P0, ay = P1 < 0 ? -P1 : P1, ang;
    if (ax >= ay) {
        int i = ax >> 4;
        int t = i ? (ay * rc[i]) >> 10 : 0;
        ang = at[t > 1024 ? 1024 : t];
    } else {
        int i = ay >> 4;
        int t = i ? (ax * rc[i]) >> 10 : 0;
        ang = 90 * 64 - at[t > 1024 ? 1024 : t];
    }
    if (P0 < 0) ang = 180 * 64 - ang;
    if (P1 < 0) ang = -ang;
    int col = ((ang + 180 * 64) * 1365) >> 16;   /* /48 */
    cols[n] = (u16)(col > GTEX_W - 1 ? GTEX_W - 1 : col < 0 ? 0 : col);
    int v0 = P0 >> 7, v1 = P1 >> 7, v2 = P2 >> 7;
    nrm[n][0] = (signed char)(v0 > 127 ? 127 : v0 < -127 ? -127 : v0);
    nrm[n][1] = (signed char)(v1 > 127 ? 127 : v1 < -127 ? -127 : v1);
    nrm[n][2] = (signed char)(v2 > 127 ? 127 : v2 < -127 ? -127 : v2);
}

static inline __attribute__((always_inline)) void proj_px(int x, int y, const int *ec, const int *ee, const int *en,
                                                       const u16 *rc, const unsigned char *asr, const unsigned short *at,
                                                       u8 *rows, u16 *cols, signed char (*nrm)[3], int n)
{
    s32 r2 = x * x + y * y;
    if (r2 > 16384 * 16384) r2 = 16384 * 16384;
    proj_pxz(x, y, isqrt_fast((u32)(16384 * 16384 - r2)), ec, ee, en, rc, asr, at, rows, cols, nrm, n);
}

/* sphere depth of the half-resolution pixels: the same for every view */
#define ZQ_N ((GR + 1) * (GR + 1) + 64)
static u16 zq[ZQ_N];
static int zq_ready;

/* half resolution for the turn animation: only the pixels the 2x2 render reads
   (even rows and columns of each span), into the same layout */
__attribute__((unused)) IWRAM_CODE static void build_rows_half(const int *ec, const int *ee, const int *en, const short *xqt,
                                       const u16 *rc, const unsigned char *asr, const unsigned short *at,
                                       u8 *rows, u16 *cols, signed char (*nrm)[3], const short *sn,
                                       const short *si0, int r0, int r1)
{
    int k = 0;
    for (int r = 0; r < r0; r += 2) k += (sn[r] + 1) >> 1;
    for (int r = r0; r < r1; r += 2) {
        int dy = r - GR, w = (sn[r] - 1) >> 1, n = si0[r];
        int y = -xqt[dy + GR];
        for (int i = 0; i < sn[r]; i += 2, k++) {
            int x = xqt[i - w + GR];
            if (!zq_ready) {
                s32 r2 = x * x + y * y;
                if (r2 > 16384 * 16384) r2 = 16384 * 16384;
                zq[k] = (u16)isqrt_fast((u32)(16384 * 16384 - r2));
            }
            proj_pxz(x, y, zq[k], ec, ee, en, rc, asr, at, rows, cols, nrm, n + i);
        }
    }
    if (r1 > 2 * GR) zq_ready = 1;
}

/* inner loop of the projection: ARM code in IWRAM, no calls, no divides */
__attribute__((unused)) IWRAM_CODE static int build_rows(const int *ec, const int *ee, const int *en, const short *xqt,
                                  const u16 *rc, const unsigned char *asr, const unsigned short *at,
                                  u8 *rows, u16 *cols, signed char (*nrm)[3], short *sx0, short *sn, short *si0,
                                  int dy0, int dy1, int n)
{
    for (int dy = dy0; dy < dy1; dy++) {
        int w = isqrt_fast((u32)(GR * GR - dy * dy));
        sx0[dy + GR] = (short)(GX - w);
        sn[dy + GR] = (short)(2 * w + 1);
        si0[dy + GR] = (short)n;
        int y = -xqt[dy + GR];
        for (int dx = -w; dx <= w; dx++) {
            proj_px(xqt[dx + GR], y, ec, ee, en, rc, asr, at, rows, cols, nrm, n);
            n++;
        }
    }
    return n;
}

static void set_view(float lat, float lon);
__attribute__((unused)) static void build_projection(float lat, float lon)
{
    set_view(lat, lon);
}

/* view basis for a centre (lat, lon): c_ec towards us, c_ee east, c_en north */
static void set_view(float lat, float lon)
{
    static int ready;
    if (!ready) {
        recip16[0] = 0;
        for (int i = 1; i <= 1024; i++) recip16[i] = (u16)(i == 1 ? 65535 : 65536 / i);
        for (int d = -GR; d <= GR; d++) xq[d + GR] = (short)(d * 16384 / GR);
        ready = 1;
    }
    float la = lat * 0.0174533f, lo = lon * 0.0174533f;
    int ec[3] = {(int)(cosf(la) * cosf(lo) * 16384), (int)(cosf(la) * sinf(lo) * 16384), (int)(sinf(la) * 16384)};
    int ee[3] = {(int)(-sinf(lo) * 16384), (int)(cosf(lo) * 16384), 0};
    int en[3] = {(int)(-sinf(la) * cosf(lo) * 16384), (int)(-sinf(la) * sinf(lo) * 16384), (int)(cosf(la) * 16384)};
    for (int k = 0; k < 3; k++) { c_ee[k] = ee[k]; c_en[k] = en[k]; c_ec[k] = ec[k]; }
    if (rim_n < 0) build_rim();
    rim_normals();
}

static void spans_init(void)
{
    if (proj_np) return;
    int n = 0;
    for (int dy = -GR; dy <= GR; dy++) {
        int w = isqrt32((u32)(GR * GR - dy * dy));
        span_x0[dy + GR] = (short)(GX - w);
        span_n[dy + GR] = (short)(2 * w + 1);
        span_i0[dy + GR] = (short)n;
        n += 2 * w + 1;
    }
    proj_np = n;
}

/* point the shader at the table for this latitude: built when the whole
   latitude changes (longitude is a column shift). While turning only the
   pixels the half-resolution render reads are built. */
static void proj_select(float lat, int half)
{
    spans_init();
    int li = (int)(lat + (lat < 0 ? -0.5f : 0.5f)) + 90;
    if (li < 0) li = 0;
    if (li > PROJ_LATS - 1) li = PROJ_LATS - 1;
    static int built = -1, built_half;
    if (built != li || (built_half && !half)) {
        int s0 = c_ee[0], s1 = c_ee[1], s2 = c_ee[2], e0 = c_en[0], e1 = c_en[1], e2 = c_en[2], q0 = c_ec[0], q1 = c_ec[1], q2 = c_ec[2];
        set_view((float)(li - 90), 0);
        if (half)
            build_rows_half(c_ec, c_ee, c_en, xq, recip16, asin_row, atan64, h_row, h_col, h_nrm, span_n, span_i0, 0, 2 * GR + 1);
        else
            build_rows(c_ec, c_ee, c_en, xq, recip16, asin_row, atan64, h_row, h_col, h_nrm, span_x0, span_n, span_i0, -GR, GR + 1, 0);
        c_ee[0] = s0; c_ee[1] = s1; c_ee[2] = s2; c_en[0] = e0; c_en[1] = e1; c_en[2] = e2; c_ec[0] = q0; c_ec[1] = q1; c_ec[2] = q2;
        rim_normals();
        built = li; built_half = half;
    }
    P_row = h_row; P_col = h_col; P_nrm = (const signed char (*)[3])h_nrm;
}

#ifdef HOST_BUILD
/* tools: write the tables (rows, pad, cols, normals, pad per latitude) */
int globe_proj_dump(void *out_file)
{
    spans_init();
    int blk = proj_blk();
    static u8 buf[GN * 6 + 8];
    for (int li = 0; li < PROJ_LATS; li++) {
        set_view((float)(li - 90), 0);
        build_rows(c_ec, c_ee, c_en, xq, recip16, asin_row, atan64, h_row, h_col, h_nrm, span_x0, span_n, span_i0, -GR, GR + 1, 0);
        for (int i = 0; i < blk; i++) buf[i] = 0;
        int o = 0;
        for (int i = 0; i < proj_np; i++) buf[o++] = h_row[i];
        o = (o + 1) & ~1;
        for (int i = 0; i < proj_np; i++) { buf[o++] = (u8)(h_col[i] & 255); buf[o++] = (u8)(h_col[i] >> 8); }
        for (int i = 0; i < proj_np; i++) for (int k = 0; k < 3; k++) buf[o++] = (u8)h_nrm[i][k];
        fwrite(buf, 1, blk, (FILE *)out_file);
    }
    return blk;
}
#endif

/* atmosphere rim: precomputed once as (offset, colour) pairs */
/* Atmosphere rim. The blue limb is sunlight scattered by the air, so its
 * brightness follows how much sun that part of the limb gets: bright on the
 * day side, fading a little past the terminator, only faint airglow at night.
 * Pixels outside the disk (glow) and the outermost disk pixels (haze). */
/* rim geometry is precomputed (tools/gen_sky.py) */
#define rim_off rim_off_c
#define rim_lv rim_lv_c
static signed char rim_n3[RIM_N][3];/* limb normal in Earth frame, Q7 */
static void build_rim(void) { rim_n = RIM_N; }

/* screen direction of each rim pixel from the centre, Q7 (fixed: computed once) */
static signed char rim_uv[RIM_N][2];

IWRAM_CODE static void rim_norm_fast(int n, const u16 *off, signed char (*out)[3], const int *ee,
                                     const int *en, const u16 *rc)
{
    (void)off; (void)rc;
    for (int i = 0; i < n; i++) {
        int ux = rim_uv[i][0], uy = rim_uv[i][1];
        for (int k = 0; k < 3; k++) {
            int v = (ux * ee[k] + uy * en[k]) >> 14;
            out[i][k] = (signed char)(v > 127 ? 127 : v < -127 ? -127 : v);
        }
    }
}

static void rim_normals(void)
{
    static int uv_ready;
    if (!uv_ready) {
        for (int i = 0; i < rim_n; i++) {
            int o = rim_off[i];
            int y = o / SCREEN_W, x = o - y * SCREEN_W;
            int dx = x - GX, dy = y - GY;
            int r = isqrt32((u32)(dx * dx + dy * dy));
            if (!r) r = 1;
            rim_uv[i][0] = (signed char)(dx * 127 / r);
            rim_uv[i][1] = (signed char)(-dy * 127 / r);     /* screen up = north */
        }
        uv_ready = 1;
    }
    rim_norm_fast(rim_n, rim_off, rim_n3, c_ee, c_en, recip16);
}

/* texel byte (day colour | lights << 4) -> night palette offset */
static u8 night_lut[256];
static void build_night_lut(void)
{
    for (int t = 0; t < 256; t++) {
        int day = t & 15, l = t >> 4, v;
        if (l >= 2) v = 3 + (l - 2) * 9 / 13;             /* city lights 3..12 */
        else if (day >= 12) v = l ? 1 : 0;                 /* sea (12..15) */
        else v = day <= 4 ? 2 : 1;                          /* land: bright or normal */
        night_lut[t] = (u8)v;
    }
}

static const u8 BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

typedef struct {
    const u8 *tex, *cloud, *snow, *rows, *nl, *relief;
    const u16 *cols;
    const signed char (*nrm)[3];
    const short *x0, *cnt;
    const u16 *cloud_off;            /* drift of the current variation, texels per row */
    const u16 *cloud_off1;           /* drift of the next variation */
    const u8 *cl0, *cl1;             /* current / next cloud variation */
    int sh0, sh1;                    /* nibble shift for each */
    const short *bias;               /* growth/decay field, 33 x 17 grid, x16 */
    int sx, sy, sz;                  /* sun, stored frame, Q7 */
    int pn[2][3];                    /* geomagnetic poles, stored frame, Q7 */
    int col_off;                     /* spin animation, texels (>= 0) */
    int cw;                          /* cloud morph A->B, 0..16 */
    int lvN, lvS;                    /* season levels */
    int shc, shr;                    /* cloud shadow offset, texels */
    const signed char *snowb;        /* daily snow bias per 11 deg cell, levels */
    int clouds, aurora, fx;          /* options; fx = either needs the cloud texture */
    int aur_on, a_out_lo, a_in_lo, a_in_hi, a_out_hi, a_boost;
    int gx, gy, gr2, ginv;           /* glint centre on screen, radius^2, 65536*16/r^2 */
} ShadeCtx;

static u8 cell_c[GTEX_W], frac_c[GTEX_W], cell_r[GTEX_H], frac_r[GTEX_H];

/* cloud density 0..15 at a texture cell: cross-fade of two variations plus
 * a smooth regional bias that makes areas grow or clear over the day */
#define CLOUD_AT(c, row, col, out) do { \
        int _c1 = (col) + c->cloud_off1[row] - c->cloud_off[row]; \
        if (_c1 < 0) _c1 += GTEX_W; \
        if (_c1 >= GTEX_W) _c1 -= GTEX_W; \
        int _a = (c->cl0[(row) * GTEX_W + (col)] >> c->sh0) & 15, _b = (c->cl1[(row) * GTEX_W + _c1] >> c->sh1) & 15; \
        int _bias = c->bias[cell_r[row] * 33 + cell_c[col]]; \
        int _d = ((_a * (16 - c->cw) + _b * c->cw) + _bias) >> 4; \
        (out) = _d < 0 ? 0 : _d > 15 ? 15 : _d; } while (0)
/* thresholds on Q7.Q7 dot products (unit = 16129) */
#define AUR_OUT_HI 15362   /* cos 17.8 deg */
#define AUR_IN_HI  15272   /* cos 18.8 */
#define AUR_IN_LO  15113   /* cos 20.3 */
#define AUR_OUT_LO 14999   /* cos 21.6 */

IWRAM_CODE static void shade_fx(u8 *dst, const ShadeCtx *c, const short *i0, int r0, int r1, int step)
{
    for (int r = r0; r < r1; r += step) {
        int y = GY - GR + r;
        u8 *row = dst + y * SCREEN_W;
        int xs = c->x0[r], cnt = c->cnt[r];
        const u8 *by = &BAYER[(y & 3) << 2];
        for (int i = 0; i < cnt; i += step) {
            int n = i0[r] + i;
            int x = xs + i;
            int tr = c->rows[n];
            int tc = c->cols[n] + c->col_off;
            if (tc >= GTEX_W) tc -= GTEX_W;
            if (tc >= GTEX_W) tc -= GTEX_W;
            int ti = tr * GTEX_W + tc;
            int t = c->tex[ti], day = t & 15;
            const signed char *nv = c->nrm[n];
            int d = nv[0] * c->sx + nv[1] * c->sy + nv[2] * c->sz;
            int b = by[x & 3];

            int snowy = 0, sdep = 0;
            if (tr < 80 || tr > 160) {                  /* poleward of 30 deg */
                int sr = (c->snow[ti >> 1] >> ((ti & 1) << 2)) & 15;
                sdep = (tr < GTEX_H / 2 ? c->lvN : c->lvS) + c->snowb[cell_r[tr] * 33 + cell_c[tc]] - sr;
                snowy = sr && sdep >= 0;
            }
            int sea = day >= 12;

            int cc = 0, cb = 0, lev = 0;
            if (c->fx) {
                cc = tc + c->cloud_off[tr];
                if (cc >= GTEX_W) cc -= GTEX_W;
                cb = c->cloud[tr * GTEX_W + cc];
            }
            if (c->clouds) {
                int dens;
                CLOUD_AT(c, tr, cc, dens);
                /* cloud opacity 0 clear, 1 thin, 2 medium, 3 opaque; dithered between steps */
                lev = (dens - 5) * 5;
                lev = lev <= 0 ? 0 : (lev + b) >> 4;
                if (lev > 3) lev = 3;
            }

            u8 v;
            if (d > 600) {
                /* sphere shading: 4 light levels by sun angle (Lambert), dithered between */
                int lvl = (((d - 600) * 69) >> 14) + b;
                lvl = lvl >> 4;
                if (lvl > 3) lvl = 3;
                int rv = (c->relief[ti >> 1] >> ((ti & 1) << 2)) & 15;
                v = (u8)((lvl == 3 ? G_DAY : lvl == 2 ? G_SH2 : lvl == 1 ? G_SH1 : G_DIM) + day);
                if (snowy) {
                    if (sea) {
                        /* pack ice: duller than snow on land; floes break up at the
                           edge, dark leads (cracks) cross the interior */
                        if (sdep < 2) {
                            if (rv >= 7 - sdep * 3) v = (u8)(SN_I + (rv >= 12));
                        } else if (rv == 0) {
                            v = (u8)(G_DIM + day);
                        } else {
                            int k = (sdep >> 2) + (rv >= 10) - (rv < 4) - (lvl < 2);
                            v = (u8)(SN_I + (k < 0 ? 0 : k > 3 ? 3 : k));
                        }
                    } else {
                        /* land: tone from ground cover and relief (forest = darker) */
                        int k = rv - (sdep == 0);
                        k -= 3 - lvl;
                        v = k < 0 ? (u8)(SN_D + 3) : (u8)(SN_L + (k > 7 ? 7 : k));
                    }
                }
                if (lev == 0) {
                    if (c->clouds) {
                    /* cloud shadow, offset away from the sun */
                    int sr2 = tr + c->shr, sc = cc + c->shc;
                    if (sr2 < 0) sr2 = 0;
                    if (sr2 >= GTEX_H) sr2 = GTEX_H - 1;
                    if (sc < 0) sc += GTEX_W;
                    if (sc >= GTEX_W) sc -= GTEX_W;
                    int d2 = (c->cl0[sr2 * GTEX_W + sc] >> c->sh0) & 15;
                    if (d2 >= 10) v = snowy ? (u8)(SN_D + 2) : (u8)(G_DIM + day);
                    }
                } else if (lev == 3) {
                    v = d > 1200 ? C_CLOUD : C_CLOUD_T;
                } else if (snowy) {             /* ground shows through: v is a snow slot */
                    v = (u8)((lev == 1 ? CS1 : CS2) + (v >= SN_I ? 2 : v >= SN_D ? 1 : 0));
                } else {
                    if (d > 1200) v = (u8)((lev == 1 ? CB1 : CB2) + day);
                    else if (b < (lev == 1 ? 6 : 12)) v = C_CLOUD_T;   /* twilight: dithered grey */
                }
            } else {
                /* night: terrain and relief stay visible in faint light, fading deeper
                   towards the point opposite the sun */
                int base = NT + day;
                if (snowy && !sea) {
                    int rv = (c->relief[ti >> 1] >> ((ti & 1) << 2)) & 15;
                    base = SN_N + (rv > 5 ? 5 : rv);
                }
                int nightv = base;
                if ((t >> 4) >= 2) {
                    /* city lights as fine points: brightness becomes dot density;
                       the hash is tied to the texture so dots turn with the Earth */
                    int l = t >> 4;
                    u32 hh = (u32)tr * 0x9E37u ^ (u32)tc * 0x85EBu;
                    hh ^= hh >> 7;
                    hh ^= hh >> 3;
                    if ((int)(hh & 15) < l - 1) {
                        int lv = 5 + (l - 2) * 7 / 13 + ((hh >> 4) & 1);
                        nightv = G_NIGHT + (lv > 12 ? 12 : lv);
                    }
                }
                int twi = d > -3000 && (((d + 3000) * 73) >> 14) > b;   /* twilight blend */
                if (lev == 3) v = d > -900 ? C_CLOUD_T : C_CLOUD_N;
                else if (twi) {
                    if (snowy) v = lev ? (u8)((lev == 1 ? CS1 : CS2) + 1) : (u8)(sea ? SN_D : SN_D + ((sdep + (b >> 2)) >> 3 > 1 ? 1 : (sdep + (b >> 2)) >> 3));
                    else v = (lev && b < (lev == 1 ? 6 : 12)) ? C_CLOUD_T : (u8)(G_DIM + day);
                } else
                    v = (u8)(lev && b < (lev == 1 ? 6 : 12) ? C_CLOUD_N : nightv);
                /* aurora ovals on the dark side */
                if (c->aurora && d < -1500 && c->aur_on && (tr < 60 || tr > 180)) {   /* poleward of 45 deg */
                    for (int k = 0; k < 2; k++) {
                        int a = nv[0] * c->pn[k][0] + nv[1] * c->pn[k][1] + nv[2] * c->pn[k][2];
                        if (a > c->a_out_lo && a < c->a_out_hi) {
                            int mott = (cb >> 4) + ((cb & 15) >> 1) + c->a_boost;
                            if (a > c->a_in_lo && a < c->a_in_hi) {
                                if (mott > 12) v = G_AUR + 2;
                                else if (mott > 7) v = G_AUR + 1;
                                else if (b < 10) v = G_AUR;
                            } else if (mott > 9 && b < 6) v = G_AUR;
                        }
                    }
                }
            }
            row[x] = v;
            if (step == 2) {
                row[x + 1] = v;
                if (r + 1 <= 2 * GR) { row[x + SCREEN_W] = v; row[x + 1 + SCREEN_W] = v; }
            }
        }
    }
}

/* scrolling city name column: x, width (even, for 16-bit writes), top row */
#define NM_X 152
#define NM_W 80
#define NM_Y 43
#define NM_H 12                             /* SMALL_H: one line of the small font */
static u8 nm_bg[NM_W * NM_H], nm_bg_pend[NM_W * NM_H];
static const char *nm_name, *nm_pend;

static const char *const WDAY[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char *const MON[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                    "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

static void tr(int y, const char *s, int ramp) { draw_text(scr, SCREEN_W, 232 - text_width(s), y, s, ramp); }

/* ------------------------------------------------------------ sky */
#define SKY_K 222                    /* camera ~3.4 Earth radii away: 68 px ~ 17 deg */
#define SGW (SCREEN_W / 4 + 1)       /* Milky Way sampled every 4 px, interpolated */
#define SGH (SCREEN_H / 4 + 1)
static u8 sg_row[SGW * SGH], sg_col[SGW * SGH], sg_val[SGW * SGH];
#define faint faint_c

/* direction of every grid point as Earth-fixed lon/lat cells (1.5 deg).
 * ARM code in IWRAM, no calls, no divides (atan via reciprocal table). */
IWRAM_CODE static void sky_rows(const int *ec, const int *ee, const int *en, const u16 *rc,
                                const unsigned short *at, u8 *rows, u8 *cols, int gy0, int gy1)
{
    for (int gy = gy0; gy < gy1; gy++)
        for (int gx = 0; gx < SGW; gx++) {
            int dx = gx * 4 - GX, dy = GY - gy * 4;
            int D0 = (-ec[0] * SKY_K + dx * ee[0] + dy * en[0]) >> 8;
            int D1 = (-ec[1] * SKY_K + dx * ee[1] + dy * en[1]) >> 8;
            int D2 = (-ec[2] * SKY_K + dx * ee[2] + dy * en[2]) >> 8;
            int ax = D0 < 0 ? -D0 : D0, ay = D1 < 0 ? -D1 : D1, ang;
            if (!ax && !ay) ang = 0;
            else if (ax >= ay) { int i = ax >> 6; int t = i ? (ay * rc[i]) >> 12 : 0; ang = at[t > 1024 ? 1024 : t]; }
            else { int i = ay >> 6; int t = i ? (ax * rc[i]) >> 12 : 0; ang = 90 * 64 - at[t > 1024 ? 1024 : t]; }
            if (D0 < 0) ang = 180 * 64 - ang;
            if (D1 < 0) ang = -ang;
            int col = ((ang + 180 * 64) * 683) >> 16;              /* /96 -> 1.5 deg */
            int h = isqrt_fast((u32)(D0 * D0) + (u32)(D1 * D1));
            int az = D2 < 0 ? -D2 : D2, lat;
            if (!h && !az) lat = 0;
            else if (h >= az) { int i = h >> 6; int t = i ? (az * rc[i]) >> 12 : 0; lat = at[t > 1024 ? 1024 : t]; }
            else { int i = az >> 6; int t = i ? (h * rc[i]) >> 12 : 0; lat = 90 * 64 - at[t > 1024 ? 1024 : t]; }
            if (D2 < 0) lat = -lat;
            int row = ((90 * 64 - lat) * 683) >> 16;
            int i = gy * SGW + gx;
            rows[i] = (u8)(row > 119 ? 119 : row < 0 ? 0 : row);
            cols[i] = (u8)(col > 239 ? 239 : col < 0 ? 0 : col);
        }
}

/* Milky Way: bilinear between grid samples, per-pixel ordered dither, faint
 * two-tone like the earlier look (no blocky cells). Skips the globe. */
IWRAM_CODE static void sky_paint(u8 *dst, const u8 *val, int y0, int y1, const short *sx0, const short *sn)
{
    for (int y = y0; y < y1; y++) {
        int gy = y >> 2, fy = y & 3;
        const u8 *a = val + gy * SGW, *b = a + SGW;
        int gr = y - (GY - GR);
        int sk0 = 999, sk1 = -1;
        if (gr >= 0 && gr <= 2 * GR) {                       /* skip the globe (rim drawn later) */
            sk0 = sx0[gr] - 3; sk1 = sx0[gr] + sn[gr] + 3;
        }
        u8 *row = dst + y * SCREEN_W;
        const u8 *by = &BAYER[(y & 3) << 2];
        for (int x = 0; x < SCREEN_W; x++) {
            if (x >= sk0 && x < sk1) { x = sk1 - 1; continue; }
            int gx = x >> 2, fx = x & 3;
            int t = a[gx] * (4 - fx) + a[gx + 1] * fx, u = b[gx] * (4 - fx) + b[gx + 1] * fx;
            int v = t * (4 - fy) + u * fy;                    /* 0..240 */
            int q = v - 56;                                   /* faint halo stays dark */
            if (q <= 0) continue;
            q = q * 5 >> 4;                                   /* 0..57 = level*16, max level 3.5 */
            int lv = (q >> 4) + ((q & 15) > by[x & 3]);
            if (lv) row[x] = (u8)(RAMP_TEXT + lv);
        }
    }
}

static void build_sky(void)
{
    (void)0;   /* grid rows are built progressively by the render job */
}

/* project a celestial unit vector (Q14) to the screen; 0 if not visible */
static int sky_project(const short *u, int cs, int sn, int *px, int *py)
{
    s32 vx = (u[0] * cs - u[1] * sn) >> 14, vy = (u[0] * sn + u[1] * cs) >> 14, vz = u[2];
    s32 dz = -((vx * c_ec[0] + vy * c_ec[1] + vz * c_ec[2]) >> 14);
    if (dz < 3000) return 0;
    s32 ex = (vx * c_ee[0] + vy * c_ee[1] + vz * c_ee[2]) >> 14;
    s32 ny = (vx * c_en[0] + vy * c_en[1] + vz * c_en[2]) >> 14;
    int x = GX + ex * SKY_K / dz, y = GY - ny * SKY_K / dz;
    if (x < 1 || x >= SCREEN_W - 1 || y < 1 || y >= SCREEN_H - 1) return 0;
    int ddx = x - GX, ddy = y - GY;
    if (ddx * ddx + ddy * ddy < (GR + 3) * (GR + 3)) return 0;   /* behind the Earth */
    *px = x; *py = y;
    return 1;
}

/* low-precision Moon (about 0.3 deg): equatorial unit vector, Q14 */
static void moon_dir(s32 utc, short *out)
{
    double T = (UTC_DAYS2000(utc) - 0.5) / 36525.0;
#define S(a) sinf((float)(fmod(a, 360.0) * 0.017453292519943))
    double lam = 218.32 + 481267.881 * T + 6.29 * S(135.0 + 477198.87 * T) - 1.27 * S(259.3 - 413335.36 * T)
               + 0.66 * S(235.7 + 890534.22 * T) + 0.21 * S(269.9 + 954397.74 * T)
               - 0.19 * S(357.5 + 35999.05 * T) - 0.11 * S(186.5 + 966404.03 * T);
    double bet = 5.13 * S(93.3 + 483202.02 * T) + 0.28 * S(228.2 + 960400.89 * T)
               - 0.28 * S(318.3 + 6003.15 * T) - 0.17 * S(217.6 - 407332.21 * T);
#undef S
    float l = (float)(fmod(lam, 360.0) * 0.017453292519943), b = (float)(bet * 0.017453292519943);
    const float ce = 0.917482f, se = 0.397777f;
    float x = cosf(b) * cosf(l), y = ce * cosf(b) * sinf(l) - se * sinf(b), z = se * cosf(b) * sinf(l) + ce * sinf(b);
    out[0] = (short)(x * 16384); out[1] = (short)(y * 16384); out[2] = (short)(z * 16384);
}

/* --------------------------------------------------------- animation */
#define SPIN_FRAMES 70
static float anim_lat0, anim_lon0;   /* where the turn starts */
static int anim_t0 = -1;             /* frame the turn started, -1 = none */

int globe_animating(void) { return anim_t0 != -1; }

#define CLOUD_PERIOD 2.5f           /* days per cloud variation cross-fade */
static float cloud_speed[GTEX_H];    /* deg/day eastward, per texture row */

/* Climatological zonal-mean wind near cloud level (~700 hPa), from typical
 * reanalysis values; profiles precomputed in globe_fx.h. Winter hemisphere
 * westerlies about 30% stronger. */
static void update_wind(int doy)
{
    float wn = cosf(6.2831853f * (doy - 15) / 365.0f);
    float ws = cosf(6.2831853f * (doy - 197) / 365.0f);
    for (int r = 0; r < GTEX_H; r++) {
        float u = wind_trade[r] + wind_nh[r] * (1 + 0.3f * wn) + wind_sh[r] * (1 + 0.3f * ws) + wind_polar[r];
        cloud_speed[r] = u * wind_degday[r];
    }
}

/* ------------------------------------------------------- render job */
static struct {
    int active, phase, row, lowres, prep, pn;
    ShadeCtx c;
    AstroInfo a;
    Tide tide_copy;
    int cs, sn;                      /* celestial -> stored frame rotation, Q14 */
    float Rx, Ry, Sz;
    short moon[3];
    int sx, sy, sz, mw_shift;
} J;
static u16 cloud_off[GTEX_H], cloud_off1[GTEX_H];

int globe_busy(void) { return J.active; }

/* rough share of the current render done, 0..100 (for the view-change screen) */
int globe_progress(void)
{
    if (!J.active) return 100;
    switch (J.phase) {
    case -3: return J.row * 20 / (2 * GR + 1);
    case -2: return J.row * 30 / (2 * GR + 1);
    case -1: return 30 + J.row * 10 / SGH;
    case 0: return 40 + J.row * 10 / SCREEN_H;
    case 1: return 50;
    case 2: return 52 + J.row * 43 / (2 * GR + 1);
    default: return 96;
    }
}
void globe_abort(void) { J.active = 0; }

void globe_begin(const AstroInfo *a, s32 utc, int vframe)
{
#ifdef DBG_LOOPS
    static int tinit;
    if (!tinit) {
        *(volatile u16 *)0x04000106 = 0x84; *(volatile u16 *)0x04000102 = 0x80;
        tinit = 1;
    }
    for (int i = 0; i < 9; i++) dbg_t[i] = 0;
    u32 tb = TCLK();
#endif
    if (a->city->lat != c_lat || a->city->lon != c_lon) {
        int had = c_lat < 999;
        if (had) {
            /* turn along the great circle from where the view is now */
            anim_lat0 = anim_t0 >= 0 ? anim_lat0 : c_lat;   /* (a new city mid-turn: start over from the old start) */
            anim_lon0 = anim_t0 >= 0 ? anim_lon0 : c_lon;
            anim_t0 = vframe;
        }
        c_lat = a->city->lat;
        c_lon = a->city->lon;
        if (!had) {
            set_view(c_lat, c_lon);
            build_sky();
            J.prep = 1;              /* sky grid rows still to build */
            J.row = 0; J.pn = 0;
        }
    }
    float vlat = c_lat, vlon = c_lon;   /* view centre this frame */
    int turning = 0;
    if (anim_t0 >= 0) {
        float p = (vframe - anim_t0) / (float)SPIN_FRAMES;
        if (p >= 1 || p < 0) {
            anim_t0 = -1;            /* arrived */
            set_view(c_lat, c_lon);
            build_sky();
            J.prep = 1;
            J.row = 0; J.pn = 0;
        } else {
            float e = p * p * (3 - 2 * p);
            /* the path's ends only change with the city: worked out once per turn */
            static float v0[3], v1[3], om, so, key_a = 1000, key_b = 1000, key_c, key_d;
            if (key_a != anim_lat0 || key_b != anim_lon0 || key_c != c_lat || key_d != c_lon) {
                float la0 = anim_lat0 * 0.0174533f, lo0 = anim_lon0 * 0.0174533f;
                float la1 = c_lat * 0.0174533f, lo1 = c_lon * 0.0174533f;
                v0[0] = cosf(la0) * cosf(lo0); v0[1] = cosf(la0) * sinf(lo0); v0[2] = sinf(la0);
                v1[0] = cosf(la1) * cosf(lo1); v1[1] = cosf(la1) * sinf(lo1); v1[2] = sinf(la1);
                float d = v0[0] * v1[0] + v0[1] * v1[1] + v0[2] * v1[2];
                if (d > 1) d = 1;
                if (d < -0.999f) d = -0.999f;        /* opposite sides: any great circle will do */
                om = acosf(d);
                so = sinf(om);
                key_a = anim_lat0; key_b = anim_lon0; key_c = c_lat; key_d = c_lon;
            }
            float w0, w1;
            if (so < 0.001f) { w0 = 1 - e; w1 = e; }
            else { w0 = sinf((1 - e) * om) / so; w1 = sinf(e * om) / so; }
            float v[3];
            for (int k = 0; k < 3; k++) v[k] = w0 * v0[k] + w1 * v1[k];
            float vm = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (vm < 1e-4f) { v[0] = v1[0]; v[1] = v1[1]; v[2] = v1[2]; vm = 1; }
            vlat = asinf(v[2] / vm) * 57.29578f;
            vlon = atan2f(v[1], v[0]) * 57.29578f;
            set_view(vlat, vlon);
            turning = 1;
        }
    }
    J.lowres = turning;
    proj_select(vlat, turning);
    const float dlon = -vlon;            /* the table is centred on longitude 0 */
    static s32 cache_min = -1;
    int fresh = cache_min != utc / 60 || J.prep;
    cache_min = utc / 60;
    float cr = cosf(dlon * 0.0174533f), sr = sinf(dlon * 0.0174533f);
    J.a = *a;
    if (a->tide) { J.tide_copy = *a->tide; J.a.tide = &J.tide_copy; }

    /* sky rotation and the sun move slowly: once a minute (turn frames reuse them) */
    static int k_cs, k_sn, k_mw;
    static float slat, slon, Sx, Sy, Sz;
    if (fresh) {
        double D = UTC_DAYS2000(utc) - 0.5;
        float gmst = (float)fmod(280.46061837 + 360.98564736629 * D, 360.0);
        float rot = -gmst;                         /* celestial -> Earth frame */
        k_cs = (int)(cosf(rot * 0.0174533f) * 16384);
        k_sn = (int)(sinf(rot * 0.0174533f) * 16384);
        k_mw = (int)(gmst / 1.5f) % 240;
        if (k_mw < 0) k_mw += 240;
        moon_dir(utc, J.moon);
        subsolar_point(utc, &slat, &slon);
        float la = slat * 0.0174533f, lo = slon * 0.0174533f;
        Sx = cosf(la) * cosf(lo); Sy = cosf(la) * sinf(lo); Sz = sinf(la);
    }
    J.cs = k_cs; J.sn = k_sn; J.mw_shift = k_mw;

    ShadeCtx c;
    float Rx = Sx * cr - Sy * sr, Ry = Sx * sr + Sy * cr;    /* Rz(dlon) S */
    int sx = (int)(Rx * 127), sy = (int)(Ry * 127), sz = (int)(Sz * 127);

    /* ---- surface */
    static int nl_ready;
    if (!nl_ready) {
        build_night_lut();
        nl_ready = 1;
    }
    float days = (float)(UTC_DAYS2000(utc) - 9800.0);           /* keep float precision */
    c.tex = globe_tex; c.relief = globe_relief; c.cloud = globe_cloud; c.snow = globe_snow; c.rows = P_row; c.nl = night_lut;
    c.cols = P_col; c.nrm = P_nrm; c.x0 = span_x0; c.cnt = span_n;
    c.sx = sx; c.sy = sy; c.sz = sz;
    static const float POLES[2][2] = {{80.8f, -72.7f}, {-80.8f, 107.3f}};
    static float pw[2][3];
    static int pn_ready;
    if (!pn_ready) {                               /* geomagnetic poles: fixed */
        for (int k = 0; k < 2; k++) {
            float pl = POLES[k][0] * 0.0174533f, po = POLES[k][1] * 0.0174533f;
            pw[k][0] = cosf(pl) * cosf(po); pw[k][1] = cosf(pl) * sinf(po); pw[k][2] = sinf(pl);
        }
        pn_ready = 1;
    }
    for (int k = 0; k < 2; k++) {                  /* into the table's frame */
        c.pn[k][0] = (int)((pw[k][0] * cr - pw[k][1] * sr) * 127);
        c.pn[k][1] = (int)((pw[k][0] * sr + pw[k][1] * cr) * 127);
        c.pn[k][2] = (int)(pw[k][2] * 127);
    }
    int co = (int)(-dlon / 0.75f);
    co %= GTEX_W;
    if (co < 0) co += GTEX_W;
    c.col_off = co;
    /* slow-changing inputs: recompute once a minute (spin frames reuse them) */
    if (fresh) {
        {   /* four variations, cross-faded in a pseudo-random order (weather systems live days) */
            static u8 tables_ready;
            if (!tables_ready) {
                for (int i = 0; i < GTEX_W; i++) { cell_c[i] = (u8)(i / 15); frac_c[i] = (u8)(i % 15); }
                for (int i = 0; i < GTEX_H; i++) { cell_r[i] = (u8)(i / 15); frac_r[i] = (u8)(i % 15); }
                tables_ready = 1;
            }
            float per = days / CLOUD_PERIOD;
            int k = (int)floorf(per);
            float f = per - k;
            f = f * f * (3 - 2 * f);
    #define HASH(n) ((u32)(n) * 2654435761u ^ ((u32)(n) >> 7) * 40503u)
    #define PICK(n) ((int)((HASH(n) >> 13) & 3))
            int m0 = PICK(k), mp = PICK(k - 1), m1 = PICK(k + 1);
            if (m0 == mp) m0 = (m0 + 1) & 3;
            if (m1 == PICK(k)) m1 = (m1 + 1) & 3;
            if (m1 == m0) m1 = (m1 + 2) & 3;
            c.cl0 = m0 < 2 ? globe_cloud : globe_cloud2; c.sh0 = (m0 & 1) * 4;
            c.cl1 = m1 < 2 ? globe_cloud : globe_cloud2; c.sh1 = (m1 & 1) * 4;
            c.cw = (int)(f * 16 + 0.5f);
            /* regional growth / decay: random per 11 deg cell, 3-day cycle */
            static short bias[17 * 33];
            float dd3 = days / 3.0f;
            int j = (int)floorf(dd3);
            float fd = dd3 - j;
            int fi = (int)(fd * fd * (3 - 2 * fd) * 256);
            for (int y = 0; y < 17; y++)
                for (int x = 0; x < 33; x++) {
                    int xx = x & 31;
                    u32 h0 = HASH(j * 977 + y * 131 + xx * 7919), h1 = HASH((j + 1) * 977 + y * 131 + xx * 7919);
                    int v0 = (int)((h0 >> 8) & 255) - 128, v1 = (int)((h1 >> 8) & 255) - 128;
                    bias[y * 33 + x] = (short)(((v0 * (256 - fi) + v1 * fi) >> 8) * 56 / 128);   /* +-3.5 levels */
                }
            c.bias = bias;
    #undef PICK
    #undef HASH
        }
        {
            DateTime ud;
            secs_to_dt(utc, &ud);
            int doy = (dt_to_secs(&ud) - dt_to_secs(&(DateTime){ud.year, 1, 1, 0, 0, 0})) / 86400 + 1;
            c.lvN = (int)(7.5f + 7.5f * cosf(6.2831853f * (doy - 35) / 365.0f) + 0.5f);
            c.lvS = (int)(7.5f + 7.5f * cosf(6.2831853f * (doy - 235) / 365.0f) + 0.5f);
        }
        {
            float clon = vlon, dl = slon - clon;
            while (dl > 180) dl -= 360;
            while (dl < -180) dl += 360;
            c.shc = dl < 0 ? 2 : -2;
            c.shr = slat > c_lat ? 1 : -1;
        }
        {   /* once a day: random snow storms / thaws (4-day cycle) and aurora activity */
            static int last_day = -99999;
            static signed char snowb[17 * 33];
            static int aur[6];
            int dayn = (int)floorf(days);
            if (dayn != last_day) {
                last_day = dayn;
                {
                    DateTime ud;
                    secs_to_dt(utc, &ud);
                    DateTime j1 = {ud.year, 1, 1, 0, 0, 0};
                    update_wind((dt_to_secs(&ud) - dt_to_secs(&j1)) / 86400 + 1);
                }
    #define H32(n) (((u32)(n) * 2654435761u) ^ (((u32)(n) * 2246822519u) >> 13))
                int blk = dayn >> 2;
                float fr = (dayn & 3) / 4.0f;
                fr = fr * fr * (3 - 2 * fr);
                for (int y = 0; y < 17; y++)
                    for (int x = 0; x < 33; x++) {
                        int xx = x & 31;
                        int v0 = (int)(H32(blk * 7919 + y * 211 + xx * 31337) >> 24) - 128;
                        int v1 = (int)(H32((blk + 1) * 7919 + y * 211 + xx * 31337) >> 24) - 128;
                        snowb[y * 33 + x] = (signed char)((int)(v0 * (1 - fr) + v1 * fr) * 3 / 128);   /* -3..+3 levels */
                    }
                /* aurora: quiet 25%, normal 45%, active 20%, storm 10% */
                int r = (int)(H32(dayn * 104729 + 17) >> 24) % 100;
                int act = r < 25 ? 0 : r < 70 ? 1 : r < 90 ? 2 : 3;
                float centre = 19.5f + act * 1.8f, half = 0.8f + act * 0.35f;     /* degrees from the pole */
                aur[0] = act > 0;
                aur[1] = (int)(cosf((centre + half * 1.8f) * 0.0174533f) * 16129);
                aur[2] = (int)(cosf((centre + half) * 0.0174533f) * 16129);
                aur[3] = (int)(cosf((centre - half) * 0.0174533f) * 16129);
                aur[4] = (int)(cosf((centre - half * 1.8f) * 0.0174533f) * 16129);
                aur[5] = act == 3 ? 4 : act == 2 ? 2 : act == 1 ? 0 : -3;
    #undef H32
            }
            c.snowb = snowb;
            c.aur_on = aur[0]; c.a_out_lo = aur[1]; c.a_in_lo = aur[2]; c.a_in_hi = aur[3]; c.a_out_hi = aur[4];
            c.a_boost = aur[5];
        }
        {   /* each variation drifts from the moment it starts fading in, so the
             * latitude bands never shear into streaks */
            float per = days / CLOUD_PERIOD;
            float age0 = (per - floorf(per) + 1.0f) * CLOUD_PERIOD, age1 = (per - floorf(per)) * CLOUD_PERIOD;
            for (int r = 0; r < GTEX_H; r++) {
                int o0 = (int)(-cloud_speed[r] * age0 / 0.75f) % GTEX_W;
                int o1 = (int)(-cloud_speed[r] * age1 / 0.75f) % GTEX_W;
                if (o0 < 0) o0 += GTEX_W;
                if (o1 < 0) o1 += GTEX_W;
                cloud_off[r] = (u16)o0;
                cloud_off1[r] = (u16)o1;
            }
        }
        c.cloud_off = cloud_off;
        c.cloud_off1 = cloud_off1;
    } else {
        c.cl0 = J.c.cl0;
        c.cl1 = J.c.cl1;
        c.sh0 = J.c.sh0;
        c.sh1 = J.c.sh1;
        c.cw = J.c.cw;
        c.bias = J.c.bias;
        c.lvN = J.c.lvN;
        c.lvS = J.c.lvS;
        c.snowb = J.c.snowb;
        c.aur_on = J.c.aur_on;
        c.a_out_lo = J.c.a_out_lo;
        c.a_in_lo = J.c.a_in_lo;
        c.a_in_hi = J.c.a_in_hi;
        c.a_out_hi = J.c.a_out_hi;
        c.a_boost = J.c.a_boost;
        c.cloud_off = J.c.cloud_off;
        c.cloud_off1 = J.c.cloud_off1;
        c.shc = J.c.shc;
        c.shr = J.c.shr;
    }
    c.clouds = opt_clouds;
    c.aurora = opt_aurora;
    c.fx = opt_clouds || opt_aurora;
    {   /* glint: where the surface normal bisects sun and viewer */
        float ex = c_ec[0] / 16384.0f, ey = c_ec[1] / 16384.0f, ez = c_ec[2] / 16384.0f;
        float hx = Rx + ex, hy = Ry + ey, hz = Sz + ez, hm = sqrtf(hx * hx + hy * hy + hz * hz);
        c.gr2 = 0; c.gx = c.gy = -100;
        if (hm > 0.2f) {
            hx /= hm; hy /= hm; hz /= hm;
            float he = (hx * c_ee[0] + hy * c_ee[1] + hz * c_ee[2]) / 16384.0f;
            float hn = (hx * c_en[0] + hy * c_en[1] + hz * c_en[2]) / 16384.0f;
            float hc = hx * ex + hy * ey + hz * ez;
            if (hc > 0.25f) {
                c.gx = GX + (int)(he * GR);
                c.gy = GY - (int)(hn * GR);
                int rr = (int)(7 * hc);                  /* smaller towards the limb */
                c.gr2 = rr * rr;
                c.ginv = c.gr2 ? 16 * 65536 / c.gr2 : 0;
            }
        }
    }

    J.c = c;
    J.Rx = Sx; J.Ry = Sy; J.Sz = Sz;              /* Earth frame: moon side, atmosphere */
    J.sx = (int)(Sx * 127); J.sy = (int)(Sy * 127); J.sz = (int)(Sz * 127);
#ifdef DBG_LOOPS
    dbg_t[9] = TCLK() - tb;
#endif
    J.active = 1;
    J.phase = turning ? 0 : J.prep ? -1 : 0;
    if (!J.prep) J.row = 0;
}

/* sunlit atmosphere: lit fraction from the limb normal, Q8; ARM code in IWRAM */
IWRAM_CODE static void rim_paint(int sx, int sy, int sz)
{
    for (int i = 0; i < rim_n; i++) {
        int d = rim_n3[i][0] * sx + rim_n3[i][1] * sy + rim_n3[i][2] * sz;   /* Q14 */
        int lit = ((d + 2800) * 37) >> 10;          /* full at ~16 deg sun, zero ~10 deg past */
        if (lit > 256) lit = 256;
        if (lit < 0) lit = 0;
        int base = rim_lv[i] & 15;
        int off = rim_off[i];
        if (rim_lv[i] & 0x80) {
            /* haze over the disk edge, only where lit; dithered over the surface */
            int lv = base * lit >> 9;
            int y = (off * 273) >> 16, x = off - y * SCREEN_W;            /* /240 */
            if (x >= SCREEN_W) { x -= SCREEN_W; y++; }
            if (lv >= 2 && BAYER[((y & 3) << 2) | (x & 3)] < 8 + lv) scr[off] = (u8)(G_GLOW + (lv > 7 ? 7 : lv));
        } else {
            int lv = (base * (20 + (lit * 236 >> 8))) >> 9;   /* faint airglow at night */
            if (lv > 0) scr[off] = (u8)(G_GLOW + (lv > 7 ? 7 : lv));
        }
    }
}

/* do one slice of the render (< about a frame); returns 1 when finished */
static int globe_step_inner(void);
static void draw_place_info(const AstroInfo *a, int analog);
int globe_step(void)
{
#ifdef DBG_LOOPS
    int ph = J.phase;
    u32 t0 = TCLK();
    int r = globe_step_inner();
    dbg_t[(ph + 3) & 7] += TCLK() - t0;
    return r;
#else
    return globe_step_inner();
#endif
}

static int globe_step_inner(void)
{
    if (!J.active) return 1;
    const AstroInfo *a = &J.a;
    switch (J.phase) {
    case -1: {                                       /* sky grid directions */
        int g1 = J.row + 3;
        if (g1 > SGH) g1 = SGH;
        sky_rows(c_ec, c_ee, c_en, recip16, atan64, sg_row, sg_col, J.row, g1);
        J.row = g1;
        if (J.row < SGH) return 0;
        J.prep = 0;
        J.phase = 0; J.row = 0;
        return 0;
    }
    case 0: {                                        /* clear + Milky Way, 40 rows a slice */
        if (J.row == 0 && !J.lowres) {
            for (int i = 0; i < SGW * SGH; i++) {    /* sample the Milky Way on the grid */
                int sc = sg_col[i] + J.mw_shift;
                if (sc >= 240) sc -= 240;
                int si = sg_row[i] * SKY_W + sc;
                sg_val[i] = (u8)((sky_mw[si >> 1] >> ((si & 1) << 2)) & 15);
            }
        }
        if (J.row == 0) {
            u32 *p32 = (u32 *)scr;
            for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++) p32[i] = 0;
        }
        if (!J.lowres) {
            int y1 = J.row + 20;
            sky_paint(scr, sg_val, J.row, y1, span_x0, span_n);
            J.row = y1;
            if (J.row < SCREEN_H) return 0;
        }
        J.phase = 1; J.row = 0;
        return 0;
    }
    case 1: {                                        /* stars and the Moon */
        for (int i = 0; i < (J.lowres ? 0 : FAINT); i++) {     /* faint stars: settled frame only */
            int x, y;
            if (sky_project(faint[i], J.cs, J.sn, &x, &y)) {
                u8 cur = scr[y * SCREEN_W + x];
                scr[y * SCREEN_W + x] = cur >= RAMP_TEXT && cur < RAMP_TEXT + 16 ? (u8)(RAMP_TEXT + 11) : (u8)(RAMP_HINT + 8 + (i % 7));
            }
        }
        for (int i = 0; i < NUM_STARS; i++) {
            int x, y;
            if (!sky_project(sky_stars[i], J.cs, J.sn, &x, &y)) continue;
            int m = sky_stars[i][3];
            int lv = 15 - m / 4;
            if (lv < 8) lv = 8;
            scr[y * SCREEN_W + x] = (u8)(RAMP_TEXT + lv);
            if (m < 22) {
                u8 h = (u8)(RAMP_TEXT + lv - 6);
                scr[y * SCREEN_W + x - 1] = h; scr[y * SCREEN_W + x + 1] = h;
                scr[(y - 1) * SCREEN_W + x] = h; scr[(y + 1) * SCREEN_W + x] = h;
            }
        }
        {
            int cs = J.cs, sn = J.sn;
            float Rx = J.Rx, Ry = J.Ry, Sz = J.Sz;
            short *mv = J.moon;
            int x, y;
            if (sky_project(mv, cs, sn, &x, &y) && x > 6 && x < SCREEN_W - 6 && y > 6 && y < SCREEN_H - 6) {
                float mx = (mv[0] * (cs / 16384.0f) - mv[1] * (sn / 16384.0f)) / 16384.0f;
                float my = (mv[0] * (sn / 16384.0f) + mv[1] * (cs / 16384.0f)) / 16384.0f;
                float mz = mv[2] / 16384.0f;
                float me = (mx * c_ee[0] + my * c_ee[1] + mz * c_ee[2]) / 16384.0f;
                float se_ = (Rx * c_ee[0] + Ry * c_ee[1] + Sz * c_ee[2]) / 16384.0f;
                int right = se_ > me;
                int waxing = a->moon_q < 500;
                draw_moon(scr, SCREEN_W, x, y, 4, a->moon_q, right != waxing);
            }
        }
        J.phase = 2; J.row = 0;
        return 0;
    }
    case 2: {                                        /* the surface, 8 rows a slice */
        int rows = J.lowres ? 16 : 4;
        int r1 = J.row + rows;
        if (r1 > 2 * GR + 1) r1 = 2 * GR + 1;
        shade_fx(scr, &J.c, span_i0, J.row, r1, J.lowres ? 2 : 1);
        J.row = r1;
        if (J.row <= 2 * GR) return 0;
        J.phase = 3;
        return 0;
    }
    case 3: {                                        /* atmosphere rim + marker */
        int sx = J.sx, sy = J.sy, sz = J.sz;
        rim_paint(sx, sy, sz);

        J.phase = 4;
        return 0;
    }
    default:
        break;
    }
    if (J.lowres) {                                 /* no text on a turning frame */
        nm_pend = 0;
        J.active = 0;
        return 1;
    }
    draw_place_info(a, 0);
    J.active = 0;
    return 1;
}

/* The dial and Earth show exactly the same selected-place information. */
static void draw_place_info(const AstroInfo *a, int analog)
{
    char t[24];
    if (g_alarm_min >= 0) draw_alarm_tag(scr, SCREEN_W, 8, analog ? 0 : 4, g_alarm_min, a->mode12);
    /* info column, right aligned */
    {
        int lm = a->local.hour * 60 + a->local.minute;
        fmt_hm(t, lm, a->mode12, 0);
        int xr = 232;
        if (a->mode12) {
            const char *ap = lm >= 720 ? "PM" : "AM";
            draw_text(scr, SCREEN_W, xr - text_width(ap), 13, ap, RAMP_HINT);
            xr -= text_width(ap) + 3;
        }
        draw_med(scr, SCREEN_W, xr - med_width(t), 6, t, RAMP_WHITE);
        if (a->dst)                          /* small "DST" on the time's baseline, like AM / PM */
            draw_text(scr, SCREEN_W, xr - med_width(t) - 4 - text_width("DST"), 13, "DST", RAMP_HINT);
    }
    {
        char *q = t;
        const char *m = MON[a->local.month - 1];            /* DEC 4 FRI */
        while (*m) *q++ = *m++;
        *q++ = ' ';
        if (a->local.day >= 10) *q++ = (char)('0' + a->local.day / 10);
        *q++ = (char)('0' + a->local.day % 10);
        *q++ = ' ';
        const char *w = WDAY[weekday(a->local.year, a->local.month, a->local.day)];
        while (*w) *q++ = *w++;
        *q = 0;
        tr(29, t, RAMP_TEXT);
    }
    int yy = 57;                                       /* next free row under the name */
    /* Short names are static; long names are composited at the presentation phase. */
    if (text_width(a->city->name) <= NM_W) {
        tr(43, a->city->name, RAMP_ACCENT);
        nm_pend = 0;
    } else {
        for (int y = 0; y < NM_H; y++)
            for (int x = 0; x < NM_W; x++) nm_bg_pend[y * NM_W + x] = scr[(NM_Y + y) * SCREEN_W + NM_X + x];
        nm_pend = a->city->name;
    }
    if (a->city->kind != KIND_CITY) {
        /* The full fishing label extends two pixels into the white dial. */
        const char *fish = analog ? "FISHING" : "FISHING SPOT";
        tr(yy, a->city->kind == KIND_SURF ? "SURF SPOT" : fish, RAMP_HINT);
        yy += 14;
    }
    {                                                  /* moon phase under the name */
        char *q = t;
        int v = a->illum;
        if (v >= 100) *q++ = '1';
        if (v >= 10) *q++ = (char)('0' + (v / 10) % 10);
        *q++ = (char)('0' + v % 10);
        *q++ = '%';
        *q = 0;
        tr(yy + 1, t, RAMP_TEXT);
        draw_moon(scr, SCREEN_W, 232 - text_width(t) - 10, yy + 5, 6, a->moon_q, a->city->lat < 0);
        yy += 17;
    }
    /* sunrise and sunset along the bottom: icon, label left, time right */
    if (a->sun.state == SUN_NORMAL) {
        char t2[16];
        fmt_hm(t, a->sun.rise, a->mode12, 1);
        fmt_hm(t2, a->sun.set, a->mode12, 1);
        int wt = text_width(t) > text_width(t2) ? text_width(t) : text_width(t2);
        int lx = 232 - wt - 8 - text_width("RISE");     /* labels in one column, clear of the times */
        if (lx > 160) lx = 160;
        for (int k = 0; k < 2; k++) {
            int y = 135 + k * 14;
            draw_sun_icon(scr, SCREEN_W, lx - 15, y, k == 0);   /* horizon on the text baseline */
            draw_text(scr, SCREEN_W, lx, y, k ? "SET" : "RISE", RAMP_HINT);
            tr(y, k ? t2 : t, RAMP_TEXT);
        }
    } else {
        tr(149, a->sun.state == SUN_ALWAYS_UP ? "MIDNIGHT SUN" : "POLAR NIGHT", RAMP_TEXT);
    }
    if (a->city->coastal && a->tide) {
        const Tide *td = a->tide;
        if (td->real) {
            int now_m = a->local.hour * 60 + a->local.minute;
            int fx = now_m * (TIDE_SAMPLES - 1) * 16 / 1439, i0 = fx >> 4;
            int i1 = i0 + 1 < TIDE_SAMPLES ? i0 + 1 : i0;
            int lvl = td->h[i0] + (td->h[i1] - td->h[i0]) * (fx & 15) / 16;
            char *q = t;
            if (lvl < 0) { *q++ = '-'; lvl = -lvl; }
            int dd = (lvl + 50) / 100;
            if (dd >= 100) *q++ = (char)('0' + dd / 100);
            *q++ = (char)('0' + dd / 10 % 10);
            *q++ = '.';
            *q++ = (char)('0' + dd % 10);
            *q++ = 'M';
            *q = 0;
            int w = text_width(t);
            int ax = 232 - 5;
            draw_text(scr, SCREEN_W, ax - 3 - w, yy, t, RAMP_TEXT);
            draw_text(scr, SCREEN_W, ax - 3 - w - 4 - text_width("TIDE"), yy, "TIDE", RAMP_HINT);
            int up = td->h[i1] >= td->h[i0];
            for (int k = 0; k < 3; k++) {
                int ty = yy + 3 + (up ? k : 2 - k);
                for (int xx = 2 - k; xx <= 2 + k; xx++) scr[ty * SCREEN_W + ax + xx] = PAL_TIDE_LINE;
            }
        } else {
            tr(yy, "TIDE EST", RAMP_HINT);
        }
    }

}

/* ---- map pin: an orange teardrop (head circle plus the cone of its tangents to
 * the tip) with a see-through hole in a recessed ring. It turns about its
 * vertical axis now and then, drawn into the shown page over a saved patch. */
#define PIN_X0 (GX - 8)                    /* patch: 16 x 19, even x for 16-bit writes */
#define PIN_Y0 (GY - 16)
#define PIN_W 16
#define PIN_H 19
static u8 pin_bg[2][PIN_W * PIN_H];        /* globe pixels under the pin, per page */
static int pin_last[2];                    /* angle last drawn on each page */

/* colour of the pin at (X, Y) in quarter pixels, 0 = outside, 1 = hole */
static int pin_at(int X, int Y, int back)
{
    int rr = X * X + Y * Y;
    int cw = (9 * 4 - Y) * 577 / 1000;
    int head = rr <= 18 * 18;
    int cone = Y >= 9 && Y <= 36 && X <= cw && -X <= cw;
    if (!(head || cone)) return 0;
    if (rr < 6 * 6) return 1;
    int c;
    if (rr < 11 * 11) {
        c = Y < -2 ? 3 : Y < 4 ? 2 : 1;         /* recessed ring: shade 3 dark .. 0 light */
    } else {
        int g = X + Y * 2;
        c = X + Y < -20 ? 0 : g < 28 ? 1 : g < 56 ? 2 : 3;
    }
    if (back) c = c < 3 ? c + 1 : 3;            /* the far side is in shade */
    static const u8 pal[4] = {G_PIN_HI, PAL_ACCENT, G_PIN_SH, G_PIN_C};
    return pal[c];
}

/* angle: 0..1023 turn about the vertical axis */
static void pin_draw(u8 *dst, int stride, const u8 *bg, int angle)
{
    u8 col[PIN_W * PIN_H];
    int cs = cos1024_q(angle);                  /* Q14 */
    int back = cs < 0;
    int ac = cs < 0 ? -cs : cs;
    if (ac < 1600) ac = 1600;                   /* edge-on: keep a sliver */
    int inv = (16384 * 64) / ac;                /* 1/|cos|, Q6 */
    for (int y = 0; y < PIN_H; y++)
        for (int x = 0; x < PIN_W; x++) {
            int lx = x - 8, ly = y - 7;          /* head centre at (8, 7), tip at (8, 16) */
            int X = (lx * 4 * inv) >> 6;
            if (back) X = -X;
            col[y * PIN_W + x] = (u8)pin_at(X, ly * 4, back);
        }
    for (int y = 0; y < PIN_H; y++)
        for (int x = 0; x < PIN_W; x++) {
            int i = y * PIN_W + x;
            u8 v = bg[i];
            int c = col[i];
            if (c > 1) v = (u8)c;
            dst[y * stride + x] = v;
        }
}

static void present_place(u8 *page, int frame)
{
    nm_name = nm_pend;                               /* the shown image's name background */
    if (nm_name)
        for (int i = 0; i < NM_W * NM_H; i++) nm_bg[i] = nm_bg_pend[i];
    u32 *d = (u32 *)page;
    const u32 *s = (const u32 *)scr;
    for (int i = 0; i < SCREEN_W * SCREEN_H / 4; i++) d[i] = s[i];
    /* Keep the same scrolling phase when the back page becomes visible. */
    globe_name(page, frame & ~1);
}

void draw_analog(u8 *page, const AstroInfo *a, int frame)
{
    analog_face(scr, &a->local);
    draw_place_info(a, 1);
    present_place(page, frame);
}

void globe_present(u8 *page, int frame)
{
    int pg = page == (u8 *)0x06000000 ? 0 : 1;
    for (int y = 0; y < PIN_H; y++)
        for (int x = 0; x < PIN_W; x++) pin_bg[pg][y * PIN_W + x] = scr[(PIN_Y0 + y) * SCREEN_W + PIN_X0 + x];
    pin_draw(scr + PIN_Y0 * SCREEN_W + PIN_X0, SCREEN_W, pin_bg[pg], 0);
    pin_last[pg] = 0;
    present_place(page, frame);
}

/* Composite a long name onto the selected page with 16-bit VRAM writes. */
void globe_name(u8 *page, int frame)
{
    if (!nm_name) return;
    u8 buf[NM_W * NM_H];
    for (int i = 0; i < NM_W * NM_H; i++) buf[i] = nm_bg[i];
    int old_frame = g_frame, old_scrolling = g_scrolling;
    g_frame = frame;
    draw_text_scroll(buf, NM_W, 0, 0, NM_W, nm_name, RAMP_ACCENT);
    g_frame = old_frame;
    g_scrolling = old_scrolling;
    for (int y = 0; y < NM_H; y++) {
        u16 *row = (u16 *)(page + (NM_Y + y) * SCREEN_W + NM_X);
        for (int x = 0; x < NM_W; x += 2) row[x >> 1] = (u16)(buf[y * NM_W + x] | (buf[y * NM_W + x + 1] << 8));
    }
}

/* redraw just the pin on a shown page (16-bit writes into VRAM) */
void globe_pin(u8 *page, int angle)
{
    u8 buf[PIN_W * PIN_H];
    int pg = page == (u8 *)0x06000000 ? 0 : 1;
    angle &= 1023;
    if (angle == pin_last[pg]) return;
    pin_last[pg] = angle;
    pin_draw(buf, PIN_W, pin_bg[pg], angle);
    for (int y = 0; y < PIN_H; y++) {
        u16 *row = (u16 *)(page + (PIN_Y0 + y) * SCREEN_W + PIN_X0);
        for (int x = 0; x < PIN_W; x += 2) row[x >> 1] = (u16)(buf[y * PIN_W + x] | (buf[y * PIN_W + x + 1] << 8));
    }
}
