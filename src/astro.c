#include "astro.h"
#include <math.h>

#define PI 3.14159265f
#define D2R (PI / 180.0f)
#define R2D (180.0f / PI)

#include "places.h"

#include "city_alpha.h"
const int NUM_CITIES = sizeof(cities) / sizeof(cities[0]);
const unsigned city_hash_salt = CITY_HASH_SALT_VALUE;

/* ------------------------------------------------------------------ dates */

int days_in_month(int y, int m)
{
    static const u8 dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dim[m - 1];
}

int weekday(int y, int m, int d)
{
    static const u8 t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

/* days since the epoch, 2050-01-01 (H. Hinnant's days_from_civil, shifted) */
static inline __attribute__((always_inline)) s32 days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = y / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 730425 - EPOCH_DAYS_FROM_2000;
}

IWRAM_CODE s32 dt_to_secs(const DateTime *d)
{
    return days_from_civil(d->year, d->month, d->day) * 86400 + d->hour * 3600 + d->minute * 60 +
           d->second;
}

IWRAM_CODE void secs_to_dt(s32 s, DateTime *d)
{
    s32 days = s / 86400, rem = s % 86400;
    if (rem < 0) { rem += 86400; days--; }
    d->hour = rem / 3600;
    d->minute = rem % 3600 / 60;
    d->second = rem % 60;
    s32 z = days + 730425 + EPOCH_DAYS_FROM_2000;
    int era = z / 146097;
    int doe = z - era * 146097;
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    d->day = doy - (153 * mp + 2) / 5 + 1;
    d->month = mp < 10 ? mp + 3 : mp - 9;
    d->year = yoe + era * 400 + (d->month <= 2);
}

/* ------------------------------------------------------------------- DST */

static int nth_sunday(int y, int m, int n)
{
    int first = 1 + (7 - weekday(y, m, 1)) % 7;
    return first + (n - 1) * 7;
}

static int last_sunday(int y, int m)
{
    int last = days_in_month(y, m);
    return last - weekday(y, m, last);
}

static int last_weekday(int y, int m, int wd)   /* wd: 0 = Sunday */
{
    int last = days_in_month(y, m);
    return last - (weekday(y, m, last) - wd + 7) % 7;
}

static s32 at(int y, int m, int d, int hour, int minus_min)
{
    DateTime t = {y, m, d, hour, 0, 0};
    return dt_to_secs(&t) - minus_min * 60;
}

int dst_disabled;

int city_is_dst(const City *c, s32 utc)
{
    if (dst_disabled) return 0;
    DateTime d;
    secs_to_dt(utc, &d);
    int y = d.year, so = c->std_off;
    switch (c->dst) {
    case DST_EU:
        return utc >= at(y, 3, last_sunday(y, 3), 1, 0) && utc < at(y, 10, last_sunday(y, 10), 1, 0);
    case DST_US:
        return utc >= at(y, 3, nth_sunday(y, 3, 2), 2, so) &&
               utc < at(y, 11, nth_sunday(y, 11, 1), 2, so + 60);
    case DST_AU:
        return utc >= at(y, 10, nth_sunday(y, 10, 1), 2, so) ||
               utc < at(y, 4, nth_sunday(y, 4, 1), 3, so + 60);
    case DST_NZ:
        return utc >= at(y, 9, last_sunday(y, 9), 2, so) ||
               utc < at(y, 4, nth_sunday(y, 4, 1), 3, so + 60);
    case DST_CL: { /* Chile: Sunday on or after 2 September .. Sunday on or after 2 April (UTC 04:00 / 03:00) */
        int s9 = 2 + (7 - weekday(y, 9, 2)) % 7, s4 = 2 + (7 - weekday(y, 4, 2)) % 7;
        return utc >= at(y, 9, s9, 4, 0) || utc < at(y, 4, s4, 3, 0);
    }
    case DST_IL:   /* Israel: Friday before the last Sunday of March .. last Sunday of October */
        return utc >= at(y, 3, last_sunday(y, 3) - 2, 2, so) &&
               utc < at(y, 10, last_sunday(y, 10), 2, so + 60);
    case DST_EG:   /* Egypt: last Friday of April .. last Thursday of October, midnight */
        return utc >= at(y, 4, last_weekday(y, 4, 5), 0, so) &&
               utc < at(y, 10, last_weekday(y, 10, 4), 24, so + 60);
    }
    return 0;
}

/* LEFT/RIGHT: neighbouring zone's primary city (wraps) */
int city_zone_step(int sel, int dir)
{
    int off = cities[sel].std_off, i = sel;
    do {
        i = (i + dir + NUM_CITIES) % NUM_CITIES;
    } while (cities[i].std_off == off && i != sel);
    int z = cities[i].std_off;
    while (cities[(i - 1 + NUM_CITIES) % NUM_CITIES].std_off == z && i > 0) i--;
    for (int j = i; j < NUM_CITIES && cities[j].std_off == z; j++)
        if (cities[j].primary) return j;
    return i;
}

/* UP/DOWN: next city north (-1) or south (+1) in the same zone (no wrap) */
int city_in_zone_step(int sel, int dir)
{
    int j = sel + dir;
    if (j >= 0 && j < NUM_CITIES && cities[j].std_off == cities[sel].std_off) return j;
    return sel;
}

void city_zone_pos(int sel, int *pos, int *count)
{
    int z = cities[sel].std_off, n = 0, p = 0;
    for (int j = 0; j < NUM_CITIES; j++)
        if (cities[j].std_off == z) {
            if (j == sel) p = n;
            n++;
        }
    *pos = p + 1;
    *count = n;
}

int city_offset(const City *c, s32 utc)
{
    return c->std_off + (city_is_dst(c, utc) ? 60 : 0);
}

/* -------------------------------------------------------------------- sun */

static float norm360(float a)
{
    a = fmodf(a, 360.0f);
    return a < 0 ? a + 360.0f : a;
}

/* true longitude of the sun for day-of-year t (fractional) */
static float sun_true_lon(float t)
{
    float M = 0.9856f * t - 3.289f;
    return norm360(M + 1.916f * sinf(M * D2R) + 0.020f * sinf(2 * M * D2R) + 282.634f);
}

static int day_of_year(int y, int m, int d)
{
    return days_from_civil(y, m, d) - days_from_civil(y, 1, 1) + 1;
}

/* returns local clock time in minutes, or -1 / -2 for always up / down */
static int sun_event(const City *c, int N, int offset_min, int rising)
{
    const float zenith = 90.833f;
    float lng_hour = c->lon / 15.0f;
    float t = N + ((rising ? 6.0f : 18.0f) - lng_hour) / 24.0f;
    float M = 0.9856f * t - 3.289f;
    float L = sun_true_lon(t);
    float RA = norm360(atanf(0.91764f * tanf(L * D2R)) * R2D);
    RA += floorf(L / 90.0f) * 90.0f - floorf(RA / 90.0f) * 90.0f;
    RA /= 15.0f;
    (void)M;
    float sin_dec = 0.39782f * sinf(L * D2R);
    float cos_dec = cosf(asinf(sin_dec));
    float cos_h = (cosf(zenith * D2R) - sin_dec * sinf(c->lat * D2R)) / (cos_dec * cosf(c->lat * D2R));
    if (cos_h > 1.0f) return -2;
    if (cos_h < -1.0f) return -1;
    float H = rising ? 360.0f - acosf(cos_h) * R2D : acosf(cos_h) * R2D;
    H /= 15.0f;
    float T = H + RA - 0.06571f * t - 6.622f;
    float ut = fmodf(T - lng_hour, 24.0f);
    if (ut < 0) ut += 24.0f;
    int m = (int)(ut * 60.0f + 0.5f) + offset_min;
    m %= 1440;
    if (m < 0) m += 1440;
    return m;
}

void sun_times(const City *c, const DateTime *ld, int offset_min, SunTimes *out)
{
    int N = day_of_year(ld->year, ld->month, ld->day);
    int r = sun_event(c, N, offset_min, 1);
    int s = sun_event(c, N, offset_min, 0);
    out->state = SUN_NORMAL;
    if (r == -1 || s == -1) out->state = SUN_ALWAYS_UP;
    if (r == -2 || s == -2) out->state = SUN_ALWAYS_DOWN;
    out->rise = r;
    out->set = s;
}

/* ------------------------------------------------------------ moonrise */

/* geocentric moon RA / Dec in degrees, d = days since 2000-01-01 00:00 UTC.
 * Low-precision orbit plus the main perturbations (about 2 arcmin). */
static void moon_radec(double d, float *ra, float *dec)
{
    d += 1.0;                                   /* the orbit's day 0 is 1999-12-31 */
#define WRAP(x) ((float)fmod((x), 360.0))
    float N = WRAP(125.1228 - 0.0529538083 * d), w = WRAP(318.0634 + 0.1643573223 * d);
    float M = WRAP(115.3654 + 13.0649929509 * d);
    float Ms = WRAP(356.0470 + 0.9856002585 * d), ws = WRAP(282.9404 + 4.70935e-5 * d);
#undef WRAP
    const float e = 0.054900f, inc = 5.1454f * D2R;
    float E = M + e * R2D * sinf(M * D2R) * (1.0f + e * cosf(M * D2R));
    E = E - (E - e * R2D * sinf(E * D2R) - M) / (1.0f - e * cosf(E * D2R));
    float xv = cosf(E * D2R) - e, yv = sqrtf(1.0f - e * e) * sinf(E * D2R);
    float v = atan2f(yv, xv) * R2D;
    float vw = (v + w) * D2R, n = N * D2R;
    float xh = cosf(n) * cosf(vw) - sinf(n) * sinf(vw) * cosf(inc);
    float yh = sinf(n) * cosf(vw) + cosf(n) * sinf(vw) * cosf(inc);
    float zh = sinf(vw) * sinf(inc);
    float lon = atan2f(yh, xh) * R2D, lat = atan2f(zh, sqrtf(xh * xh + yh * yh)) * R2D;
    float Ls = Ms + ws, Lm = M + w + N, D = Lm - Ls, F = Lm - N;
#define S(x) sinf((x) * D2R)
    lon += -1.274f * S(M - 2 * D) + 0.658f * S(2 * D) - 0.186f * S(Ms) - 0.059f * S(2 * M - 2 * D)
         - 0.057f * S(M - 2 * D + Ms) + 0.053f * S(M + 2 * D) + 0.046f * S(2 * D - Ms) + 0.041f * S(M - Ms)
         - 0.035f * S(D) - 0.031f * S(M + Ms) - 0.015f * S(2 * F - 2 * D) + 0.011f * S(M - 4 * D);
    lat += -0.173f * S(F - 2 * D) - 0.055f * S(M - F - 2 * D) - 0.046f * S(M + F - 2 * D)
         + 0.033f * S(F + 2 * D) + 0.017f * S(2 * M + F);
#undef S
    float ecl = (23.4393f - 3.563e-7f * (float)d) * D2R;
    float x = cosf(lat * D2R) * cosf(lon * D2R), y = cosf(lat * D2R) * sinf(lon * D2R), z = sinf(lat * D2R);
    float ye = y * cosf(ecl) - z * sinf(ecl), ze = y * sinf(ecl) + z * cosf(ecl);
    *ra = atan2f(ye, x) * R2D;
    if (*ra < 0) *ra += 360.0f;
    *dec = atan2f(ze, sqrtf(x * x + ye * ye)) * R2D;
}

/* moonrise and moonset on the local day, minutes after midnight, -1 = none that day.
 * Altitude each hour, the crossing of +0.125 deg (parallax, refraction, radius)
 * found by halving. RA / Dec are interpolated from three positions. */
void moon_times(const City *c, const DateTime *ld, int offset_min, int *rise, int *set)
{
    DateTime m0 = *ld;
    m0.hour = m0.minute = m0.second = 0;
    s32 u0 = dt_to_secs(&m0) - offset_min * 60;
    double d0 = UTC_DAYS2000(u0);
    float ra[3], de[3];
    for (int k = 0; k < 3; k++) moon_radec(d0 + 0.5 * k, &ra[k], &de[k]);
    for (int k = 1; k < 3; k++) {               /* keep RA continuous */
        while (ra[k] - ra[k - 1] > 180.0f) ra[k] -= 360.0f;
        while (ra[k] - ra[k - 1] < -180.0f) ra[k] += 360.0f;
    }
    double g = fmod(280.46061837 + 360.98564736629 * (d0 - 0.5) + c->lon, 360.0);
    float lst0 = (float)g, sl = sinf(c->lat * D2R), cl = cosf(c->lat * D2R);
    const float sh0 = 0.0021817f;               /* sin(0.125 deg) */
#define ALT(t) ({ float _t = (t) / 12.0f;                                                     \
        float _a = ra[0] + _t * (-1.5f * ra[0] + 2.0f * ra[1] - 0.5f * ra[2]) + _t * _t * (0.5f * ra[0] - ra[1] + 0.5f * ra[2]); \
        float _d = de[0] + _t * (-1.5f * de[0] + 2.0f * de[1] - 0.5f * de[2]) + _t * _t * (0.5f * de[0] - de[1] + 0.5f * de[2]); \
        float _h = (lst0 + 15.04107f * (t) - _a) * D2R;                                   \
        sl * sinf(_d * D2R) + cl * cosf(_d * D2R) * cosf(_h) - sh0; })
    *rise = *set = -1;
    float prev = ALT(0.0f);
    for (int h = 1; h <= 24; h++) {
        float cur = ALT((float)h);
        if ((prev < 0) != (cur < 0)) {
            float lo = h - 1, hi = h, flo = prev;
            for (int it = 0; it < 7; it++) {
                float mid = 0.5f * (lo + hi), fm = ALT(mid);
                if ((fm < 0) == (flo < 0)) { lo = mid; flo = fm; } else hi = mid;
            }
            int m = (int)(0.5f * (lo + hi) * 60.0f + 0.5f);
            if (m > 1439) m = 1439;
            if (cur >= 0) { if (*rise < 0) *rise = m; }
            else if (*set < 0) *set = m;
        }
        prev = cur;
    }
#undef ALT
}

void subsolar_point(s32 utc, float *lat, float *lon)
{
    DateTime d;
    secs_to_dt(utc, &d);
    float hours = d.hour + d.minute / 60.0f + d.second / 3600.0f;
    float t = day_of_year(d.year, d.month, d.day) + (hours - 12.0f) / 24.0f;
    float L = sun_true_lon(t);
    *lat = asinf(0.39782f * sinf(L * D2R)) * R2D;
    float B = 360.0f / 365.0f * (t - 81.0f) * D2R;
    float eot = 9.87f * sinf(2 * B) - 7.53f * cosf(B) - 1.5f * sinf(B); /* minutes */
    float lo = -15.0f * (hours - 12.0f + eot / 60.0f);
    while (lo < -180.0f) lo += 360.0f;
    while (lo > 180.0f) lo -= 360.0f;
    *lon = lo;
}

/* ------------------------------------------------------------------- moon */

/* Meeus ch.49 new moon (JDE, days since our epoch); accurate to minutes */
static double new_moon_days(int k)
{
    double T = k / 1236.85;
    double jde = 2451550.09766 + 29.530588861 * k + 0.00015437 * T * T;
    float M = (float)(2.5534 + 29.10535670 * k) * D2R;
    float Mp = (float)(201.5643 + 385.81693528 * k + 0.0107582 * T * T) * D2R;
    float F = (float)(160.7108 + 390.67050284 * k) * D2R;
    float Om = (float)(124.7746 - 1.56375588 * k) * D2R;
    float E = (float)(1.0 - 0.002516 * T);
    /* reduce angles before sinf (large k) */
    M = fmodf(M, 2 * PI); Mp = fmodf(Mp, 2 * PI); F = fmodf(F, 2 * PI); Om = fmodf(Om, 2 * PI);
    float c = -0.40720f * sinf(Mp) + 0.17241f * E * sinf(M) + 0.01608f * sinf(2 * Mp) +
              0.01039f * sinf(2 * F) + 0.00739f * E * sinf(Mp - M) - 0.00514f * E * sinf(Mp + M) +
              0.00208f * E * E * sinf(2 * M) - 0.00111f * sinf(Mp - 2 * F) -
              0.00057f * sinf(Mp + 2 * F) + 0.00056f * E * sinf(2 * Mp + M) -
              0.00042f * sinf(3 * Mp) + 0.00042f * E * sinf(M + 2 * F) +
              0.00038f * E * sinf(M - 2 * F) - 0.00024f * E * sinf(2 * Mp - M) -
              0.00017f * sinf(Om);
    return jde + c - 2451544.5;
}

#ifndef HOST_BUILD
#include "moon_table.h"
#endif

float moon_age(s32 utc, float *frac)
{
#ifndef HOST_BUILD
    /* new moons are tabled (2000..2100): a binary search, no series */
    if (utc > new_moon_s[0] && utc < new_moon_s[NEW_MOON_N - 1]) {
        int lo = 0, hi = NEW_MOON_N - 1;
        while (hi - lo > 1) {
            int mid = (lo + hi) >> 1;
            if (new_moon_s[mid] <= utc) lo = mid; else hi = mid;
        }
        s32 a = utc - new_moon_s[lo], len = new_moon_s[hi] - new_moon_s[lo];
        if (frac) *frac = (float)a / (float)len;
        return (float)a / 86400.0f;
    }
#endif
    double t = UTC_DAYS2000(utc);
    int k = (int)floor((t - 5.6) / 29.530588861);
    double nm = new_moon_days(k);
    while (nm > t) nm = new_moon_days(--k);
    double next = new_moon_days(k + 1);
    while (next <= t) { k++; nm = next; next = new_moon_days(k + 1); }
    float age = (float)(t - nm);
    if (frac) *frac = (float)((t - nm) / (next - nm));
    return age;
}

int moon_illum_pct(float frac)
{
    return (int)((1.0f - cosf(2 * PI * frac)) * 50.0f + 0.5f);
}

const char *moon_phase_name(float frac)
{
    float p = frac;
    if (p < 0.0339f || p >= 0.9661f) return "NEW MOON";
    if (p < 0.2161f) return "WAXING CRESCENT";
    if (p < 0.2839f) return "FIRST QUARTER";
    if (p < 0.4661f) return "WAXING GIBBOUS";
    if (p < 0.5339f) return "FULL MOON";
    if (p < 0.7161f) return "WANING GIBBOUS";
    if (p < 0.7839f) return "LAST QUARTER";
    return "WANING CRESCENT";
}

