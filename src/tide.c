/* Harmonic tide prediction (20 constituents) with nodal corrections.
 * Equations checked against @neaps/tide-predictor: <=5 cm difference on the
 * same constituents (tools/tide_compare.py). Falls back to a rough lunar
 * estimate where no gauge is available. */
#include "astro.h"
#include <math.h>

#define PI 3.14159265f
#define D2R (PI / 180.0f)

/* constituent order must match tools/places.py CONST */
enum { C_M2, C_S2, C_N2, C_K2, C_2N2, C_MU2, C_NU2, C_L2, C_T2, C_K1, C_O1, C_P1, C_Q1, C_J1,
       C_M4, C_MS4, C_MN4, C_M6, C_SA, C_SSA };

/* coefficients on T, s, h, p, p1 and phase offset (degrees); compounds = 0 row */
static const signed char DOOD[NUM_TIDE_CONST][6] = {
    {2, -2, 2, 0, 0, 0},   {2, 0, 0, 0, 0, 0},   {2, -3, 2, 1, 0, 0},  {2, 0, 2, 0, 0, 0},
    {2, -4, 2, 2, 0, 0},   {2, -4, 4, 0, 0, 0},  {2, -3, 4, -1, 0, 0}, {2, -1, 2, -1, 0, 2},
    {2, 0, -1, 0, 1, 0},   {1, 0, 1, 0, 0, -1},  {1, -2, 1, 0, 0, 1},  {1, 0, -1, 0, 0, 1},
    {1, -3, 1, 1, 0, 1},   {1, 1, 1, -1, 0, -1}, {0}, {0}, {0}, {0},
    {0, 0, 1, 0, 0, 0},    {0, 0, 2, 0, 0, 0},
};

enum { NOD_NONE, NOD_M2, NOD_O1, NOD_K1, NOD_K2, NOD_J1 };
static const u8 NODAL[NUM_TIDE_CONST] = {
    NOD_M2, NOD_NONE, NOD_M2, NOD_K2, NOD_M2, NOD_M2, NOD_M2, NOD_M2, NOD_NONE, NOD_K1,
    NOD_O1, NOD_NONE, NOD_O1, NOD_J1, 0, 0, 0, 0, NOD_NONE, NOD_NONE,
};


typedef struct {
    s32 amp[NUM_TIDE_CONST];   /* f * H, 1/4 mm */
    u32 ph0[NUM_TIDE_CONST];   /* phase at start, 2^32 = one turn */
    u32 step[NUM_TIDE_CONST];  /* phase advance per minute */
    s32 z0;
} Prep;

#include "cos_table.h"

/* ---- integer preparation: no floating point at all.
 * Mean longitudes are linear in time, so they are kept as turns in Q32 from a
 * 64-bit product (rate in turns per second, Q48); the Doodson sums then wrap
 * by themselves. Nodal factors use the cosine table. */
static const u32 ARG0[5] = {            /* s, h, p, N, p1 at J2000 noon, turns Q32 */
    (u32)(218.3165 / 360.0 * 4294967296.0), (u32)(280.4661 / 360.0 * 4294967296.0),
    (u32)(83.3535 / 360.0 * 4294967296.0), (u32)(125.0445 / 360.0 * 4294967296.0),
    (u32)(282.9384 / 360.0 * 4294967296.0)};
static const long long RATE48[5] = {    /* turns per second, Q48 */
    (long long)(13.17639648 / 360.0 / 86400.0 * 281474976710656.0),
    (long long)(0.98564736 / 360.0 / 86400.0 * 281474976710656.0),
    (long long)(0.11140353 / 360.0 / 86400.0 * 281474976710656.0),
    (long long)(-0.05295377 / 360.0 / 86400.0 * 281474976710656.0),
    (long long)(0.0000470684 / 360.0 / 86400.0 * 281474976710656.0)};

/* cosine of turns Q32, Q14, interpolated */
static int cos_t(u32 t)
{
    int k = t >> 22, fr = (t >> 6) & 0xFFFF;
    int c0 = cos1024[k], c1 = cos1024[(k + 1) & 1023];
    return c0 + (((c1 - c0) * fr) >> 16);
}
#define COS_T(t) cos_t(t)
#define SIN_T(t) cos_t((t) - 0x40000000u)

/* nodal factor f (Q14) and angle u (turns Q32); coefficients from the float version */
static void nodal_i(int type, u32 N, s32 *f, s32 *u)
{
    int c1 = COS_T(N), c2 = COS_T(2 * N), c3 = COS_T(3 * N);
    int s1 = SIN_T(N), s2 = SIN_T(2 * N), s3 = SIN_T(3 * N);
#define F(a, b, c, d) (s32)((a) * 16384 + ((int)((b) * 16384) * c1 >> 14) + ((int)((c) * 16384) * c2 >> 14) + ((int)((d) * 16384) * c3 >> 14))
#define U(a, b, c) (s32)((int)((a) * 728.178) * s1 + (int)((b) * 728.178) * s2 + (int)((c) * 728.178) * s3)
    switch (type) {
    case NOD_M2: *f = F(1.0004, -0.0373, 0.0002, 0); *u = U(-2.14, 0, 0); break;
    case NOD_O1: *f = F(1.0089, 0.1871, -0.0147, 0.0014); *u = U(10.80, -1.34, 0.19); break;
    case NOD_K1: *f = F(1.0060, 0.1150, -0.0088, 0.0006); *u = U(-8.86, 0.68, -0.07); break;
    case NOD_K2: *f = F(1.0241, 0.2863, 0.0083, -0.0015); *u = U(-17.74, 0.68, -0.04); break;
    case NOD_J1: *f = F(1.1029, 0.1676, -0.0170, 0.0016); *u = U(-12.94, 1.34, -0.19); break;
    default: *f = 16384; *u = 0; break;
    }
#undef F
#undef U
}

static void prepare(const TideGauge *g, s32 utc_start, Prep *p)
{
    /* seconds since J2000 noon (fits easily in 64 bits) */
    long long S = (long long)utc_start + (long long)EPOCH_DAYS_FROM_2000 * 86400 - 43200;
    u32 arg[5];
    for (int k = 0; k < 5; k++) arg[k] = ARG0[k] + (u32)((S * RATE48[k]) >> 16);
    /* T = 15 * hours + 180 degrees: half a turn past the UTC hour angle */
    s32 sod = utc_start % 86400;
    if (sod < 0) sod += 86400;
    u32 T = (u32)(((long long)sod << 32) / 86400) + 0x80000000u;

    static u32 W[NUM_TIDE_CONST];               /* speeds: turns Q32 per minute, fixed */
    static int w_ready;
    if (!w_ready) {
        static const long long RM[5] = {           /* per minute, Q48 */
            (long long)(13.17639648 / 360.0 / 1440.0 * 281474976710656.0),
            (long long)(0.98564736 / 360.0 / 1440.0 * 281474976710656.0),
            (long long)(0.11140353 / 360.0 / 1440.0 * 281474976710656.0), 0,
            (long long)(0.0000470684 / 360.0 / 1440.0 * 281474976710656.0)};
        const long long T48 = (long long)(1.0 / 1440.0 * 281474976710656.0);
        for (int i = 0; i < NUM_TIDE_CONST; i++) {
            const signed char *c = DOOD[i];
            long long w = c[0] * T48 + c[1] * RM[0] + c[2] * RM[1] + c[3] * RM[2] + c[4] * RM[4];
            W[i] = (u32)(w >> 16);
        }
        W[C_M4] = 2 * W[C_M2]; W[C_MS4] = W[C_M2] + W[C_S2]; W[C_MN4] = W[C_M2] + W[C_N2]; W[C_M6] = 3 * W[C_M2];
        w_ready = 1;
    }
    u32 V[NUM_TIDE_CONST];
    s32 f[NUM_TIDE_CONST], u[NUM_TIDE_CONST];
    for (int i = 0; i < NUM_TIDE_CONST; i++) {
        const signed char *c = DOOD[i];
        V[i] = (u32)c[0] * T + (u32)c[1] * arg[0] + (u32)c[2] * arg[1] + (u32)c[3] * arg[2] +
               (u32)c[4] * arg[4] + (u32)c[5] * 0x40000000u;
        nodal_i(NODAL[i], arg[3], &f[i], &u[i]);
    }
    /* shallow-water compounds */
    V[C_M4] = 2 * V[C_M2]; f[C_M4] = (f[C_M2] * f[C_M2]) >> 14; u[C_M4] = 2 * u[C_M2];
    V[C_MS4] = V[C_M2] + V[C_S2]; f[C_MS4] = f[C_M2]; u[C_MS4] = u[C_M2];
    V[C_MN4] = V[C_M2] + V[C_N2]; f[C_MN4] = (f[C_M2] * f[C_M2]) >> 14; u[C_MN4] = 2 * u[C_M2];
    V[C_M6] = 3 * V[C_M2]; f[C_M6] = (((f[C_M2] * f[C_M2]) >> 14) * f[C_M2]) >> 14; u[C_M6] = 3 * u[C_M2];

    for (int i = 0; i < NUM_TIDE_CONST; i++) {
        p->amp[i] = (s32)((f[i] * (s32)g->amp[i] + 2048) >> 12);
        p->ph0[i] = V[i] + (u32)u[i] - (u32)((u32)g->ph[i] * 1193046u + ((u32)g->ph[i] * 15u >> 5));
        p->step[i] = W[i];
    }
    p->z0 = g->z0;
}



/* height at `minute` after the prepared start, in 1/1024 mm (no per-term
 * rounding, so extremes on flat tops are located cleanly) */
IWRAM_CODE static s32 eval_fine(const Prep *p, int minute)
{
    s32 z = p->z0 << 10;
    for (int i = 0; i < NUM_TIDE_CONST; i++) {
        if (!p->amp[i]) continue;
        u32 ph = p->ph0[i] + (u32)minute * p->step[i];
        int k = ph >> 22, fr = (ph >> 6) & 0xFFFF;
        int c0 = cos1024[k], c1 = cos1024[(k + 1) & 1023];
        int c = c0 + (((c1 - c0) * fr) >> 16);          /* linear interpolation */
        z += (p->amp[i] * c) >> 6;
    }
    return z;
}

static s32 eval(const Prep *p, int minute) { return (eval_fine(p, minute) + 512) >> 10; }

static void add_ext(Tide *out, int minute, int h, int high)
{
    if (minute < 0 || minute >= 1440) return;
    /* highs and lows must alternate: keep the more extreme of a repeated pair */
    if (out->n_ext && out->ext_high[out->n_ext - 1] == high) {
        int last = out->ext_h[out->n_ext - 1];
        if (high ? h > last : h < last) {
            out->ext_min[out->n_ext - 1] = minute;
            out->ext_h[out->n_ext - 1] = (short)h;
        }
        return;
    }
    if (out->n_ext >= TIDE_MAX_EXT) return;
    out->ext_min[out->n_ext] = minute;
    out->ext_h[out->n_ext] = (short)h;
    out->ext_high[out->n_ext] = (u8)high;
    out->n_ext++;
}

/* spring/neap factor from moon age, shared by both paths */
static float spring_factor(s32 utc_noon)
{
    float frac;
    moon_age(utc_noon, &frac);
    /* cos(4 pi (frac - 1.5 / SYNODIC)) from the table */
    float t = 2.0f * frac - 3.0f / SYNODIC;
    return cos1024[(int)(t * 1024.0f) & 1023] / 16384.0f;
}

void tide_day(const City *c, const DateTime *ld, int offset_min, s32 utc_noon, Tide *out)
{
    out->n_ext = 0;
    out->range_pct = (int)((0.6f + 0.4f * spring_factor(utc_noon)) * 100.0f + 0.5f);

    if (c->gauge >= 0) {
        const TideGauge *g = &gauges[c->gauge];
        DateTime mid = *ld;
        mid.hour = mid.minute = mid.second = 0;
        Prep p;
        prepare(g, dt_to_secs(&mid) - offset_min * 60, &p);
        out->real = 1;
        out->gauge = g->name;
        int lo = 1 << 30, hi = -(1 << 30);
        for (int i = 0; i < TIDE_SAMPLES; i++) {
            s32 z = eval(&p, i * 1440 / (TIDE_SAMPLES - 1));
            out->h[i] = (short)z;
            if (z < lo) lo = z;
            if (z > hi) hi = z;
        }
        /* extremes: zigzag with hysteresis so rounding noise near a flat
         * top can't create false highs/lows */
        s32 thr = ((hi - lo) / 20) << 10;
        if (thr < (8 << 10)) thr = 8 << 10;
        const int m0 = -180;
        s32 maxv = eval_fine(&p, m0), minv = maxv;
        int dir = 0, maxt = m0, mint = m0;
        for (int m = m0 + 2; m <= 1440 + 180; m += 2) {
            s32 v = eval_fine(&p, m);
            if (v > maxv) { maxv = v; maxt = m; }
            if (v < minv) { minv = v; mint = m; }
            if (dir >= 0 && maxv - v > thr) {
                if (maxt != m0) add_ext(out, maxt, (maxv + 512) >> 10, 1);
                dir = -1; minv = v; mint = m;
            } else if (dir <= 0 && v - minv > thr) {
                if (mint != m0) add_ext(out, mint, (minv + 512) >> 10, 0);
                dir = 1; maxv = v; maxt = m;
            }
        }
        /* keep a sensible scale even on very small tides */
        int pad = (hi - lo) / 8 + 20;
        out->hmin = lo - pad;
        out->hmax = hi + pad;
        return;
    }

    /* rough estimate: semidiurnal wave timed by the moon's meridian passage */
    const float M2 = 12.4206f;
    float frac;
    moon_age(utc_noon, &frac);
    float hw = 12.0f + 24.0f * frac - c->lon / 15.0f + offset_min / 60.0f;
    hw = fmodf(hw, M2);
    if (hw < 0) hw += M2;
    float amp = 0.45f + 0.55f * (out->range_pct / 100.0f);
    out->real = 0;
    out->gauge = 0;
    {
        int a100 = (int)(amp * 100.0f), hw_m = (int)(hw * 60.0f);
        const int M2M = 745;                              /* M2 period, minutes (12.42 h) */
        for (int i = 0; i < TIDE_SAMPLES; i++) {
            int m = i * 1440 / (TIDE_SAMPLES - 1) - hw_m;  /* minutes from high water */
            int k = ((m % M2M + M2M) % M2M) * 1024 / M2M;
            out->h[i] = (short)((a100 * cos1024[k & 1023]) >> 14);
        }
    }
    out->hmin = -110;
    out->hmax = 110;
    float lw = hw + M2 / 2;
    if (lw >= M2) lw -= M2;
    float th = hw, tl = lw;
    while (th < 24.0f || tl < 24.0f) {     /* merge highs and lows in time order */
        if (th <= tl) { add_ext(out, (int)(th * 60.0f + 0.5f), 100, 1); th += M2; }
        else { add_ext(out, (int)(tl * 60.0f + 0.5f), -100, 0); tl += M2; }
    }
}
