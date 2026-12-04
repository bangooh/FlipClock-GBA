/* Time zones, sun, moon and an approximate lunar tide model. */
#ifndef ASTRO_H
#define ASTRO_H

#include "render.h"

typedef int32_t s32;
typedef int8_t s8;

enum { DST_NONE = 0, DST_EU, DST_US, DST_AU, DST_NZ, DST_CL, DST_IL, DST_EG };

typedef struct {
    const char *name;
    float lat, lon;      /* degrees, north / east positive */
    short std_off;       /* standard UTC offset, minutes */
    u8 dst;              /* DST rule */
    u8 coastal;          /* 0 = inland: no tide graph */
    u8 primary;          /* default city of its zone (largest) */
    u8 kind;             /* KIND_CITY / KIND_SURF / KIND_FISH */
    signed char gauge;   /* index into gauges[], -1 = no tide gauge (estimate) */
} City;

enum { KIND_CITY = 0, KIND_SURF = 1, KIND_FISH = 2 };

#define NUM_TIDE_CONST 20
typedef struct {
    const char *name;
    s32 z0;                       /* mm: mean sea level above chart datum */
    u16 amp[NUM_TIDE_CONST];      /* mm */
    u16 ph[NUM_TIDE_CONST];       /* Greenwich phase lag, 0.1 degree */
} TideGauge;
extern const TideGauge gauges[];

extern const City cities[];
extern const int NUM_CITIES;
extern const unsigned city_hash_salt;
#define CITY_HASH_SALT city_hash_salt
extern const short city_alpha[];     /* indices in alphabetical order */
#define DEFAULT_CITY_NAME "SEOUL"

/* seconds since 2050-01-01 00:00 UTC, signed: covers 1982..2118, so the RTC's
 * whole 2000..2099 range fits. UTC_DAYS2000(u) = days since 2000-01-01 00:00 UTC */
#define EPOCH_DAYS_FROM_2000 18263
#define UTC_DAYS2000(u) ((u) / 86400.0 + EPOCH_DAYS_FROM_2000)
IWRAM_DECL s32 dt_to_secs(const DateTime *d);
IWRAM_DECL void secs_to_dt(s32 s, DateTime *d);   /* ARM code: constant divides become multiplies */
int days_in_month(int y, int m);
int weekday(int y, int m, int d);

int city_zone_step(int sel, int dir);
int city_in_zone_step(int sel, int dir);
void city_zone_pos(int sel, int *pos, int *count);
int city_offset(const City *c, s32 utc);          /* minutes, incl. DST */
int city_is_dst(const City *c, s32 utc);
extern int dst_disabled;                          /* menu option: ignore DST rules */

enum { SUN_NORMAL = 0, SUN_ALWAYS_UP, SUN_ALWAYS_DOWN };
typedef struct {
    int rise, set;   /* minutes after local midnight */
    int state;
} SunTimes;
void sun_times(const City *c, const DateTime *local_date, int offset_min, SunTimes *out);

void moon_times(const City *c, const DateTime *local_date, int offset_min, int *rise, int *set);

#define SYNODIC 29.530588853f
float moon_age(s32 utc, float *frac);    /* days since new moon; frac 0..1 of lunation */
int moon_illum_pct(float frac);
const char *moon_phase_name(float frac);

#define TIDE_SAMPLES 216                 /* one sample per graph pixel, 24h */
#define TIDE_MAX_EXT 8
typedef struct {
    short h[TIDE_SAMPLES];               /* mm above chart datum (real) / -100..100 (est) */
    int hmin, hmax;                      /* graph scale */
    int ext_min[TIDE_MAX_EXT];           /* minutes after local midnight */
    short ext_h[TIDE_MAX_EXT];
    u8 ext_high[TIDE_MAX_EXT];
    int n_ext;
    int range_pct;                       /* spring/neap, 0..100 */
    int real;                            /* 1 = harmonic prediction from a gauge */
    const char *gauge;
} Tide;
void tide_day(const City *c, const DateTime *local_date, int offset_min, s32 utc_noon, Tide *out);
int tide_now_mm(const City *c, s32 utc);

void subsolar_point(s32 utc, float *lat, float *lon);

#endif
