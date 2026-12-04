/* GBA Flip Clock - reads the cartridge RTC (Seiko S-3511 compatible, as used
 * by Pokemon carts and emulated by flash carts such as EZ-Flash Omega DE). */
#include "app.h"

typedef volatile uint16_t vu16;
typedef volatile uint8_t vu8;

#define REG_DISPCNT   (*(vu16 *)0x04000000)
#define REG_DISPSTAT  (*(vu16 *)0x04000004)
#define REG_VCOUNT    (*(vu16 *)0x04000006)
#define REG_TM2CNT_L  (*(vu16 *)0x04000108)
#define REG_TM2CNT_H  (*(vu16 *)0x0400010A)
#define REG_TM3CNT_L  (*(vu16 *)0x0400010C)
#define REG_TM3CNT_H  (*(vu16 *)0x0400010E)
#define REG_KEYINPUT  (*(vu16 *)0x04000130)
#define REG_IE        (*(vu16 *)0x04000200)
#define REG_WAITCNT   (*(vu16 *)0x04000204)
#define REG_IME       (*(vu16 *)0x04000208)
#define PAL_BG_MEM    ((u16 *)0x05000000)
#define VRAM_PAGE0    ((u8 *)0x06000000)
#define VRAM_PAGE1    ((u8 *)0x0600A000)
#define SRAM          ((vu8 *)0x0E000000)

#define KEY_A      0x0001
#define KEY_B      0x0002
#define KEY_SELECT 0x0004
#define KEY_START  0x0008
#define KEY_RIGHT  0x0010
#define KEY_LEFT   0x0020
#define KEY_UP     0x0040
#define KEY_DOWN   0x0080
#define KEY_R      0x0100
#define KEY_L      0x0200

/* tell flash-cart loaders this ROM uses SRAM saves (settings, cities, alarm) */
__attribute__((used, aligned(4))) const char sram_tag[] = "SRAM_V113";

/* data credits, carried in the ROM as the licences ask */
__attribute__((used)) const char credits[] =
    "Tide constants: NOAA CO-OPS (public domain); TICON-4: Hart-Davis, Dettmering, Seitz (2025), "
    "TIdal CONstants based on GESLA-4, SEANOE, doi:10.17882/109129, CC BY 4.0 (NazareTG CC BY-NC 4.0); "
    "LINZ Toitu Te Whenua (CC BY 4.0); JMA. Via the Slackwater tide database. "
    "Map, globe and cities: Natural Earth, Natural Earth II (public domain). Moon: NASA SVS CGI Moon Kit (public domain). "
    "Time zones: timezone-boundary-builder via tz-lookup (ODbL), IANA tz database.";

volatile u16 key_latch;      /* new presses seen by the VBlank interrupt */
volatile u16 key_irq_prev;   /* keys down at the interrupt's last look */

static inline void vblank_wait(void)
{
#ifdef FLIPCLOCK_HOST_TEST
    extern void host_vblank(void);
    host_vblank();
#else
    __asm__ volatile("swi 0x05" ::: "r0", "r1", "r2", "r3", "memory");
#endif
}

/* ------------------------------------------------------------------- RTC */

#define GPIO_DATA (*(vu16 *)0x080000C4)
#define GPIO_DIR  (*(vu16 *)0x080000C6)
#define GPIO_CTRL (*(vu16 *)0x080000C8)

#define SCK 1
#define SIO 2
#define CS  4

#define CMD_RESET    0x60
#define CMD_STATUS   0x62
#define CMD_DATETIME 0x64
#define RTC_WR 0
#define RTC_RD 1

#define STATUS_24H   0x40
#define STATUS_POWER 0x80

static void rtc_begin(void)
{
    GPIO_DATA = SCK;
    GPIO_DATA = SCK | CS;
    GPIO_DIR = SCK | SIO | CS;
}

static void rtc_end(void)
{
    GPIO_DATA = SCK;
    GPIO_DATA = SCK;
}

static void rtc_send_bit(int bit)
{
    u16 v = (u16)((bit << 1) | CS);
    GPIO_DATA = v;
    GPIO_DATA = v;
    GPIO_DATA = v;
    GPIO_DATA = v | SCK;
}

static void rtc_cmd(u8 cmd) /* MSB first */
{
    for (int i = 7; i >= 0; i--)
        rtc_send_bit((cmd >> i) & 1);
}

static void rtc_write(u8 v) /* LSB first */
{
    for (int i = 0; i < 8; i++)
        rtc_send_bit((v >> i) & 1);
}

static u8 rtc_read(void) /* LSB first */
{
    u8 v = 0;
    for (int i = 0; i < 8; i++) {
        GPIO_DATA = CS;
        GPIO_DATA = CS;
        GPIO_DATA = CS;
        GPIO_DATA = CS;
        GPIO_DATA = CS | SCK;
        v = (u8)((v >> 1) | (((GPIO_DATA & SIO) >> 1) << 7));
    }
    return v;
}

static u8 rtc_get_status(void)
{
    rtc_begin();
    rtc_cmd(CMD_STATUS | RTC_RD);
    GPIO_DIR = SCK | CS;
    u8 s = rtc_read();
    rtc_end();
    return s;
}

static void rtc_set_status(u8 s)
{
    rtc_begin();
    rtc_cmd(CMD_STATUS | RTC_WR);
    rtc_write(s);
    rtc_end();
}

static void rtc_reset(void)
{
    rtc_begin();
    rtc_cmd(CMD_RESET | RTC_WR);
    rtc_end();
}

static int bcd2bin(u8 b) { return (b >> 4) * 10 + (b & 15); }
static u8 bin2bcd(int v) { return (u8)(((v / 10) << 4) | (v % 10)); }

static int valid_dt(const DateTime *d)
{
    return d->month >= 1 && d->month <= 12 && d->day >= 1 &&
           d->day <= days_in_month(d->year, d->month) && d->hour < 24 &&
           d->minute < 60 && d->second < 60;
}

static int rtc_get(DateTime *d)
{
#ifdef FLIPCLOCK_HOST_TEST
    extern int host_rtc_read(DateTime *);
    return host_rtc_read(d);
#else
    u8 b[7];
    rtc_begin();
    rtc_cmd(CMD_DATETIME | RTC_RD);
    GPIO_DIR = SCK | CS;
    for (int i = 0; i < 7; i++)
        b[i] = rtc_read();
    rtc_end();
    for (int i = 0; i < 7; i++)
        if ((b[i] & 0x0F) > 9)
            return 0;
    d->year = 2000 + bcd2bin(b[0]);
    d->month = bcd2bin(b[1] & 0x1F);
    d->day = bcd2bin(b[2] & 0x3F);
    d->hour = bcd2bin(b[4] & 0x3F);
    d->minute = bcd2bin(b[5] & 0x7F);
    d->second = bcd2bin(b[6] & 0x7F);
    return valid_dt(d);
#endif
}

static void rtc_set(const DateTime *d)
{
    rtc_begin();
    rtc_cmd(CMD_DATETIME | RTC_WR);
    rtc_write(bin2bcd(d->year % 100));
    rtc_write(bin2bcd(d->month));
    rtc_write(bin2bcd(d->day));
    rtc_write((u8)weekday(d->year, d->month, d->day));
    rtc_write(bin2bcd(d->hour));
    rtc_write(bin2bcd(d->minute));
    rtc_write(bin2bcd(d->second));
    rtc_end();
}

static int rtc_init(void)
{
    GPIO_CTRL = 1;
    u8 s = rtc_get_status();
    if (s & STATUS_POWER) {
        rtc_reset();
        rtc_set_status(STATUS_24H);
    } else if (!(s & STATUS_24H)) {
        rtc_set_status(STATUS_24H);
    }
    DateTime d;
    return rtc_get(&d);
}

/* --------------------------------------------------------- settings (SRAM) */

#define SRAM_MAGIC_V1 0xA5
#define SRAM_MAGIC_V2 0xA6   /* old city order: keep settings, reset city */
#define SRAM_MAGIC_V3 0xA7   /* 43-city order: keep settings, reset city */
#define SRAM_MAGIC_V4 0xA8   /* city by index */
#define SRAM_MAGIC_V5 0xA9   /* city by name hash: survives list changes */
#define SRAM_MAGIC_V6 0xAA   /* saved city list, home zone, alarm, options */
#define SRAM_MAGIC_V7 0xAB   /* V6 layout; names hashed with the salt that keeps 630 cities unique */

/* SRAM V6 layout */
enum { S_MAGIC = 0, S_MODE12 = 1, S_FLAGS = 2, S_RTCOFF = 3, S_VIEW = 5, S_N = 6, S_CUR = 7,
       S_LIST = 8, S_HOME = 28, S_AH = 30, S_AM = 31, S_TMIN = 32, S_PAGE = 33, S_TSEC = 34, S_TA = 35, S_TB = 36,
       /* stopwatch: its own block, kept across power-off by the RTC */
       S_SW_MAGIC = 40, S_SW_STATE = 41, S_SW_BASE = 42, S_SW_START = 46, S_SW_NSPLIT = 50, S_SW_SPLIT = 51,
       /* countdown timer: running (end as RTC time) or paused (seconds left) */
       S_T_MAGIC = 55, S_T_STATE = 56, S_T_TOTAL = 57, S_T_VAL = 61,
       S_LAST = 65,
       S_SPL_MAGIC = 99, S_SPLITS = 100,
       /* Optional extension, after the 99 legacy split slots. */
       S_SW_RTC_MAGIC = 496, S_SW_RTC = 498,
       S_T_RTC_MAGIC = 500, S_T_RTC = 502, S_T_LEFT = 504 };     /* every split, 4 bytes each */
#define SPL_MAGIC 0x5D
#define SW_SPLITS 99                           /* the screen to power on into */
enum { LAST_CLOCK = 0xC0, LAST_TIMER, LAST_SW };
#define T_MAGIC 0x5C
enum { TS_OFF, TS_RUN, TS_PAUSE, TS_DONE };
#define SW_RTC_MAGIC 0xB751
#define T_RTC_MAGIC 0xB752
#define SW_MAGIC 0x5B
enum { F_DST_OFF = 1, F_CLOUDS = 2, F_AURORA = 4, F_ALARM = 8, F_TSTYLE = 16, F_TMS = 32, F_TSET = 64 };

static int find_city(const char *name)
{
    for (int i = 0; i < NUM_CITIES; i++) {
        const char *a = cities[i].name, *b = name;
        while (*a && *a == *b) { a++; b++; }
        if (!*a && !*b) return i;
    }
    return 0;
}

static u16 hash_with(const char *n, u32 salt)
{
    u32 h = 2166136261u ^ salt;
    while (*n) { h ^= (u8)*n++; h *= 16777619u; }
    return (u16)(h ^ (h >> 16));
}

static u32 hash_salt;                    /* 0 while reading a V6 save */

static u16 name_hash(const char *n) { return hash_with(n, hash_salt); }

static int city_by_hash(u16 h)
{
    for (int i = 0; i < NUM_CITIES; i++)
        if (name_hash(cities[i].name) == h) return i;
    return -1;
}

static u16 sram16(int a) { return (u16)(SRAM[a] | (SRAM[a + 1] << 8)); }
static void sram16_set(int a, u16 v) { SRAM[a] = (u8)(v & 0xFF); SRAM[a + 1] = (u8)(v >> 8); }

/* a home zone for an RTC offset carried over from an older save */
static int home_for(int city, int rtc_off)
{
    if (cities[city].std_off == rtc_off) return city;
    for (int i = 0; i < NUM_CITIES; i++)
        if (cities[i].std_off == rtc_off && cities[i].primary) return i;
    return city;
}

static void settings_load(Settings *s)
{
    hash_salt = CITY_HASH_SALT;
    int def = find_city(DEFAULT_CITY_NAME);
    s->mode12 = 0;
    s->n = 1;
    s->cur = 0;
    s->list[0] = (short)def;
    s->rtc_off = cities[def].std_off;
    s->home = def;
    s->view = VIEW_CLOCK;
    s->dst_off = s->clouds = s->aurora = 0;
    s->alarm_on = 0;
    s->alarm_h = 7;
    s->alarm_m = 0;
    s->t_a = 0;
    s->t_b = 25;
    s->timer_ms = 0;
    s->timer_style = 0;
    s->info_page = 0;
    int m = SRAM[S_MAGIC], city = -1, oldview = -1;
    if (m == SRAM_MAGIC_V6 || m == SRAM_MAGIC_V7) {
        hash_salt = m == SRAM_MAGIC_V7 ? CITY_HASH_SALT : 0;
        s->mode12 = SRAM[S_MODE12] & 1;
        int f = SRAM[S_FLAGS];
        s->dst_off = !!(f & F_DST_OFF);
        s->clouds = !!(f & F_CLOUDS);
        s->aurora = !!(f & F_AURORA);
        s->alarm_on = !!(f & F_ALARM);
        s->timer_style = !!(f & F_TSTYLE);
        s->rtc_off = (int16_t)sram16(S_RTCOFF);
        s->view = SRAM[S_VIEW] <= VIEW_ASTRO ? SRAM[S_VIEW] : VIEW_CLOCK;
        int n = 0, cnt = SRAM[S_N] <= MAX_SAVED ? SRAM[S_N] : 0;
        for (int i = 0; i < cnt; i++) {
            int c = city_by_hash(sram16(S_LIST + 2 * i));
            if (c >= 0) s->list[n++] = (short)c;
        }
        if (n) {
            s->n = n;
            s->cur = SRAM[S_CUR] < n ? SRAM[S_CUR] : 0;
        }
        int h = city_by_hash(sram16(S_HOME));
        s->home = h >= 0 ? h : home_for(s->list[s->cur], s->rtc_off);
        if (SRAM[S_AH] < 24) s->alarm_h = SRAM[S_AH];
        if (SRAM[S_AM] < 60) s->alarm_m = SRAM[S_AM];
        if (f & F_TSET) {                       /* timer saved with its unit */
            s->timer_ms = 0;                    /* always hours : minutes now */
            int a = SRAM[S_TA], b = SRAM[S_TB];
            if (a < (s->timer_ms ? 100 : 24) && b < 60 && (a || b)) { s->t_a = a; s->t_b = b; }
        }
        s->info_page = SRAM[S_PAGE] < 3 ? SRAM[S_PAGE] : 0;
        hash_salt = CITY_HASH_SALT;
        return;
    }
    /* older saves: one city, RTC offset, 12/24h, view (old order clock, astro, globe) */
    if (m == SRAM_MAGIC_V1) {
        s->mode12 = SRAM[1] & 1;
    } else if (m == SRAM_MAGIC_V5) {
        s->mode12 = SRAM[1] & 1;
        hash_salt = 0;
        city = city_by_hash(sram16(6));
        hash_salt = CITY_HASH_SALT;
        s->rtc_off = (int16_t)sram16(3);
        oldview = SRAM[5];
    } else if (m == SRAM_MAGIC_V2 || m == SRAM_MAGIC_V3) {
        s->mode12 = SRAM[1] & 1;
        s->rtc_off = (int16_t)sram16(3);
        oldview = SRAM[5] & 1;
    } else if (m == SRAM_MAGIC_V4) {
        s->mode12 = SRAM[1] & 1;
        /* V4 list had no PENANG: shift indices at or after it */
        int idx = SRAM[2], pen = find_city("PENANG");
        if (idx >= pen) idx++;
        if (idx < NUM_CITIES) city = idx;
        s->rtc_off = (int16_t)sram16(3);
        oldview = SRAM[5];
    }
    if (city >= 0) s->list[0] = (short)city;
    if (oldview == 1) s->view = VIEW_ASTRO;
    else if (oldview == 2) s->view = VIEW_GLOBE;
    s->home = home_for(s->list[0], s->rtc_off);
}

static void settings_save(const Settings *s)
{
    SRAM[S_MODE12] = (u8)s->mode12;
    SRAM[S_FLAGS] = (u8)((s->dst_off ? F_DST_OFF : 0) | (s->clouds ? F_CLOUDS : 0) |
                         (s->aurora ? F_AURORA : 0) | (s->alarm_on ? F_ALARM : 0) |
                         (s->timer_style ? F_TSTYLE : 0) | (s->timer_ms ? F_TMS : 0) | F_TSET);
    sram16_set(S_RTCOFF, (u16)s->rtc_off);
    SRAM[S_VIEW] = (u8)s->view;
    SRAM[S_N] = (u8)s->n;
    SRAM[S_CUR] = (u8)s->cur;
    for (int i = 0; i < MAX_SAVED; i++)
        sram16_set(S_LIST + 2 * i, i < s->n ? name_hash(cities[s->list[i]].name) : 0);
    sram16_set(S_HOME, name_hash(cities[s->home].name));
    SRAM[S_AH] = (u8)s->alarm_h;
    SRAM[S_AM] = (u8)s->alarm_m;
    SRAM[S_TA] = (u8)s->t_a;
    SRAM[S_TB] = (u8)s->t_b;
    SRAM[S_PAGE] = (u8)s->info_page;
    SRAM[S_MAGIC] = SRAM_MAGIC_V7;
}

static u32 sram32(int a) { return (u32)sram16(a) | ((u32)sram16(a + 2) << 16); }
static void sram32_set(int a, u32 v) { sram16_set(a, (u16)v); sram16_set(a + 2, (u16)(v >> 16)); }

/* ------------------------------------------------------------ stopwatch
 * Elapsed time in 1/100 s: sw_base before the current run, plus the run so far
 * by the hardware timers. The save keeps sw_base and the RTC time the run
 * started, so a running stopwatch carries on through a power-off. */
enum { SW_READY, SW_RUN, SW_PAUSE, SW_MAX };
#define SW_LIMIT (100u * 360000u - 1u)          /* 99:59:59.99 */
static int sw_state, sw_nsplit;
static u32 sw_base, sw_start_cs, sw_split;
static u32 sw_splits[SW_SPLITS];
static int sw_view;                             /* split shown, UP / DOWN cycles */
static s32 sw_start_utc;
static u32 mono;                                /* seconds since power-on */
static u16 mono_tick;

/* monotonic 1/100 s: TM3 seconds (folded into mono) and TM2's 1/16384 s */
static u32 now_cs(void)
{
    u16 t3, t2;
    do { t3 = REG_TM3CNT_L; t2 = REG_TM2CNT_L; } while (t3 != REG_TM3CNT_L);
    u32 sec = mono + (u16)(t3 - mono_tick);
    return sec * 100u + (u32)(u16)(t2 - (65536 - 16384)) * 100u / 16384u;
}

static u32 sw_elapsed(void)
{
    if (sw_state != SW_RUN) return sw_base;
    u32 e = sw_base + (now_cs() - sw_start_cs);
    return e > SW_LIMIT ? SW_LIMIT : e;
}

static void sw_save_split(void)
{
    if (sw_nsplit) {
        /* Older saves kept just the last split; migrate it when adding a new one. */
        int from = SRAM[S_SPL_MAGIC] == SPL_MAGIC ? sw_nsplit - 1 : 0;
        for (int i = from; i < sw_nsplit; ++i)
            sram32_set(S_SPLITS + 4 * i, sw_splits[i]);
    }
    sram32_set(S_SW_SPLIT, sw_split);
    SRAM[S_SPL_MAGIC] = SPL_MAGIC;
    SRAM[S_SW_NSPLIT] = (u8)sw_nsplit;
}
static void sw_save(int rtc_ok)
{
    SRAM[S_SW_STATE] = (u8)sw_state;
    sram32_set(S_SW_BASE, sw_base);
    sram32_set(S_SW_START, (u32)sw_start_utc);
    sw_save_split();
    SRAM[S_SW_RTC] = (u8)!!rtc_ok;
    sram16_set(S_SW_RTC_MAGIC, SW_RTC_MAGIC);
    SRAM[S_SW_MAGIC] = SW_MAGIC;
}

static void sw_load(s32 utc, int rtc_ok)
{
    if (SRAM[S_SW_MAGIC] != SW_MAGIC || SRAM[S_SW_STATE] > SW_MAX) return;
    sw_state = SRAM[S_SW_STATE];
    sw_base = sram32(S_SW_BASE);
    sw_start_utc = (s32)sram32(S_SW_START);
    sw_nsplit = SRAM[S_SW_NSPLIT];
    sw_split = sram32(S_SW_SPLIT);
    if (sw_nsplit > SW_SPLITS) sw_nsplit = SW_SPLITS;
    if (SRAM[S_SPL_MAGIC] == SPL_MAGIC) {
        for (int i = 0; i < sw_nsplit; i++) sw_splits[i] = sram32(S_SPLITS + 4 * i);
    } else if (sw_nsplit) {                     /* older save: only the last split */
        sw_nsplit = 1;
        sw_splits[0] = sw_split;
    }
    sw_view = sw_nsplit - 1;
    if (sw_base > SW_LIMIT) sw_base = SW_LIMIT;
    if (sw_state == SW_RUN) {                   /* the time it ran while switched off */
        int had_rtc = sram16(S_SW_RTC_MAGIC) != SW_RTC_MAGIC || SRAM[S_SW_RTC] == 1;
        int64_t off = (int64_t)utc - sw_start_utc;
        if (rtc_ok && had_rtc && off > 0) {
            uint64_t elapsed = (uint64_t)sw_base + (uint64_t)off * 100u;
            sw_base = elapsed >= SW_LIMIT ? SW_LIMIT : (u32)elapsed;
        }
        sw_start_cs = now_cs();   /* runtime only; leave the persisted start intact */
        if (sw_base >= SW_LIMIT) {
            sw_base = SW_LIMIT;
            sw_state = SW_MAX;
            sw_save(rtc_ok);
        }
    }
}

/* Keep the old state/total/deadline offsets readable by legacy saves.
   The extension records the last remaining time if RTC cannot be trusted. */
static void t_save(int state, int total, int left, s32 utc, int rtc_ok)
{
    sram32_set(S_T_TOTAL, (u32)total);
    sram32_set(S_T_VAL, (u32)(state == TS_RUN ? utc + left : left));
    sram32_set(S_T_LEFT, (u32)left);
    SRAM[S_T_RTC] = (u8)!!rtc_ok;
    sram16_set(S_T_RTC_MAGIC, T_RTC_MAGIC);
    SRAM[S_T_STATE] = (u8)state;
    SRAM[S_T_MAGIC] = T_MAGIC;
}

static int t_load(s32 utc, int rtc_ok, int *total, int *left)
{
    int state = SRAM[S_T_STATE], len = (int)sram32(S_T_TOTAL);
    if (SRAM[S_T_MAGIC] != T_MAGIC || state < TS_RUN || state > TS_DONE ||
        len < 1 || len > 23 * 3600 + 59 * 60)
        return TS_OFF;
    s32 saved = (s32)sram32(S_T_VAL);
    int64_t remaining = saved;
    if (state == TS_RUN) {
        int ext = sram16(S_T_RTC_MAGIC) == T_RTC_MAGIC;
        if (rtc_ok && (!ext || SRAM[S_T_RTC] == 1))
            remaining = (int64_t)saved - utc;
        else
            remaining = ext ? (s32)sram32(S_T_LEFT) : len;
    } else if (state == TS_DONE) {
        remaining = 0;
    }
    *total = len;
    *left = remaining <= 0 ? 0 : remaining > len ? len : (int)remaining;
    return state == TS_RUN && *left == 0 ? TS_DONE : state;
}
static int resume_screen(int last, int timer_state, int watch_state)
{
    if (last == LAST_SW) return LAST_SW;
    if (last == LAST_TIMER && timer_state != TS_OFF) return LAST_TIMER;
    if (watch_state == SW_RUN || watch_state == SW_PAUSE) return LAST_SW;
    return timer_state != TS_OFF ? LAST_TIMER : LAST_CLOCK;
}

static void sw_start(const Settings *cfg, s32 utc, int rtc_ok)
{
    if (SRAM[S_MAGIC] != SRAM_MAGIC_V7) settings_save(cfg);
    sw_start_cs = now_cs();
    sw_start_utc = utc;
    sw_state = SW_RUN;
    sw_save(rtc_ok);
    SRAM[S_LAST] = LAST_SW;
}

static void sw_reset(void)
{
    sw_state = SW_READY;
    sw_base = sw_split = 0;
    sw_view = -1;
    sw_nsplit = 0;
    sw_save(0);
}

/* split time: M:SS.CC, or H:MM:SS from an hour */
static char *fmt_sw(char *p, u32 cs)
{
    u32 s = cs / 100;
    if (s >= 3600) {
        u32 h = s / 3600;
        if (h >= 10) *p++ = (char)('0' + h / 10);
        *p++ = (char)('0' + h % 10);
        *p++ = ':';
        p = put2(p, (int)(s / 60 % 60));
        *p++ = ':';
        p = put2(p, (int)(s % 60));
    } else {
        p = put2(p, (int)(s / 60));
        *p++ = ':';
        p = put2(p, (int)(s % 60));
        *p++ = '.';
        p = put2(p, (int)(cs % 100));
    }
    *p = 0;
    return p;
}

int timer_total(const Settings *s)
{
    return s->timer_ms ? s->t_a * 60 + s->t_b : s->t_a * 3600 + s->t_b * 60;
}

/* ------------------------------------------------------------ timers */

static void timers_start(void)
{
    /* TM2: 16.78MHz / 1024 = 16384 Hz, overflow once per second; TM3 counts seconds */
    REG_TM2CNT_H = 0;
    REG_TM3CNT_H = 0;
    REG_TM2CNT_L = (u16)(65536 - 16384);
    REG_TM3CNT_L = 0;
    REG_TM3CNT_H = 0x0084;
    REG_TM2CNT_H = 0x0083;
}

/* ------------------------------------------------------------------ sound */

#define REG_SND1SWEEP (*(vu16 *)0x04000060)
#define REG_SND1CNT   (*(vu16 *)0x04000062)
#define REG_SND1FREQ  (*(vu16 *)0x04000064)
#define REG_SNDDMGCNT (*(vu16 *)0x04000080)
#define REG_SNDDSCNT  (*(vu16 *)0x04000082)
#define REG_SNDSTAT   (*(vu16 *)0x04000084)

static int beep_state;

static void sound_init(void)
{
    REG_SNDSTAT = 0x0080;          /* sound on */
    REG_SNDDMGCNT = 0x1177;        /* channel 1 left + right, full volume */
    REG_SNDDSCNT = 0x0002;         /* DMG channels at 100% */
    REG_SND1SWEEP = 0;
}

static void beep(int on)
{
    if (on == beep_state) return;
    beep_state = on;
    REG_SND1CNT = on ? 0xF080 : 0x0000;      /* volume 15 / 0, 50% duty */
    REG_SND1FREQ = 0x8000 | 1985;            /* ~2.1 kHz, restart */
}

/* alarm: four short beeps a second; timer: two */
static int beep_pattern(int frame, int n)
{
    int f = frame % 60;
    return f < n * 10 && (f % 10) < 6;
}

/* ------------------------------------------------------------- card state */

typedef struct {
    u8 *cur, *prev;
    int key;
    int frame; /* -1 idle */
} Card;

#ifdef DBG_LOOPS
volatile u32 dbg_loops, dbg_draws, dbg_why;
#endif
static u8 face_mem[4][FACE_SIZE] __attribute__((aligned(4)));
static Tide tide_cur;

static void card_set(Card *c, int value, int ampm, int nolead, int animate)
{
    int key = value | (ampm << 8) | (nolead << 11);
    if (key == c->key)
        return;
    u8 *t = c->prev;
    c->prev = c->cur;
    c->cur = t;
    build_face(c->cur, value, ampm, nolead);
    c->key = key;
    c->frame = animate ? 0 : -1;
}

static void field_adjust(DateTime *e, int field, int delta)
{
    switch (field) {
    case 0: e->year += delta; if (e->year < 2000) e->year = 2099; if (e->year > 2099) e->year = 2000; break;
    case 1: e->month += delta; if (e->month < 1) e->month = 12; if (e->month > 12) e->month = 1; break;
    case 2: {
        int dim = days_in_month(e->year, e->month);
        e->day += delta; if (e->day < 1) e->day = dim; if (e->day > dim) e->day = 1;
        break;
    }
    case 3: e->hour += delta; if (e->hour < 0) e->hour = 23; if (e->hour > 23) e->hour = 0; break;
    case 4: e->minute += delta; if (e->minute < 0) e->minute = 59; if (e->minute > 59) e->minute = 0; break;
    }
    int dim = days_in_month(e->year, e->month);
    if (e->day > dim) e->day = dim;
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int info_equal(const InfoState *a, const InfoState *b)
{
    return a->dt.year == b->dt.year && a->dt.month == b->dt.month && a->dt.day == b->dt.day &&
           a->dt.second == b->dt.second && a->weekday == b->weekday &&
           a->has_rtc == b->has_rtc && a->set_mode == b->set_mode &&
           a->set_field == b->set_field && a->show_hint == b->show_hint && a->r1_ramp == b->r1_ramp && a->dst_tag == b->dst_tag && a->scroll == b->scroll &&
           a->mode12 == b->mode12 && a->city == b->city && a->rise == b->rise &&
           a->set == b->set && a->sun_state == b->sun_state && a->moon_q / 4 == b->moon_q / 4 &&
           a->illum == b->illum && a->alarm_min == b->alarm_min && a->now_min == b->now_min && a->custom == b->custom &&
           a->bar_q == b->bar_q && a->flash == b->flash && str_eq(a->l1, b->l1) &&
           str_eq(a->r1, b->r1) && str_eq(a->l2, b->l2);
}

/* key repeat for held direction buttons */
static int repeat_dir(u16 pressed, u16 keys, u16 neg, u16 pos, int *timer)
{
    if (pressed & (neg | pos)) {
        *timer = 20;
        return (pressed & pos) ? 1 : -1;
    }
    if (keys & (neg | pos)) {
        if (--*timer <= 0) {
            *timer = 4;
            return (keys & pos) ? 1 : -1;
        }
    }
    return 0;
}

static char *sput(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static char *put_int(char *p, int v)
{
    char t[8];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = t[--n];
    *p = 0;
    return p;
}

static void fmt_utc_off(char *p, int off)
{
    p = sput(p, "UTC");
    *p++ = off < 0 ? '-' : '+';
    if (off < 0) off = -off;
    if (off / 60 >= 10) *p++ = (char)('0' + off / 600);
    *p++ = (char)('0' + off / 60 % 10);
    if (off % 60) { *p++ = ':'; p = put2(p, off % 60); }
    *p = 0;
}

/* second info line, chosen with UP / DOWN: 1 = next tides, 2 = home time and zone */
static void info_page_text(char *out, int page, const AstroInfo *ai, const Settings *cfg, s32 utc)
{
    out[0] = 0;
    char t[12];
    if (page == 1) {
        const Tide *td = ai->tide;
        if (!ai->city->coastal || !td) {
            sput(out, "NO TIDE HERE (INLAND)");
            return;
        }
        int now = ai->local.hour * 60 + ai->local.minute, shown = 0;
        char *p = sput(out, "TIDE");
        for (int i = 0; i < td->n_ext && shown < 2; i++) {
            if (td->ext_min[i] < now) continue;
            char *q = p;
            p = sput(p, td->ext_high[i] ? "  HIGH " : "  LOW ");
            fmt_hm(t, td->ext_min[i], cfg->mode12, 1);
            p = sput(p, t);
            if (shown && text_width(out) > CARD1_X + CARD_W - CARD0_X) { *q = 0; break; }   /* only what fits */
            shown++;
        }
        if (!shown) sput(p, "  NO MORE TODAY");
    } else if (page == 2) {
        const City *h = &cities[cfg->home];
        DateTime d;
        secs_to_dt(utc + city_offset(h, utc) * 60, &d);
        char *p = sput(out, "HOME ");
        fmt_hm(t, d.hour * 60 + d.minute, cfg->mode12, 1);
        p = sput(p, t);
        if (city_is_dst(h, utc)) p = sput(p, " DST");   /* the home time's own DST */
        p = sput(p, "   ");
        fmt_utc_off(t, ai->offset);                     /* the shown city's offset now */
        sput(p, t);
    }
}

/* ------------------------------------------------------------------- main */

enum { MODE_NORMAL, MODE_SET, MODE_MAP, MODE_MENU, MODE_CITIES, MODE_SEARCH, MODE_SELECT, MODE_ALARMSET, MODE_TIMERSET, MODE_TIMER,
       MODE_SW };

/* the four modes of the SELECT list: clock, alarm, timer, stopwatch */
static int mode_kind(int m)
{
    return m == MODE_ALARMSET ? 1 : m == MODE_TIMER || m == MODE_TIMERSET ? 2 : m == MODE_SW ? 3 : 0;
}

enum { PAGE_UNKNOWN, PAGE_CLOCK, PAGE_OTHER, PAGE_MAP, PAGE_GLOBE, PAGE_TIMER };

int main(void)
{
    REG_WAITCNT = 0x4317;
    /* reference the save-type tag so --gc-sections keeps it in the ROM;
       flash carts scan for it to give the game a battery/SD-backed SRAM save */
    (void)*(volatile const char *)sram_tag;
    REG_DISPCNT = 0x0080; /* forced blank while setting up */

    init_palette(PAL_BG_MEM);
    clear_page(VRAM_PAGE0);
    clear_page(VRAM_PAGE1);

    REG_DISPSTAT = 0x0008; /* VBlank IRQ */
    REG_IE = 0x0001;
    REG_IME = 1;

    Settings cfg;
    settings_load(&cfg);
    dst_disabled = cfg.dst_off;
    globe_set_options(cfg.clouds, cfg.aurora);
    sound_init();

    int has_rtc = rtc_init();
    s32 utc;
    {
        DateTime d = {2026, 1, 1, 0, 0, 0};
        DateTime actual;
        if (has_rtc && rtc_get(&actual)) d = actual;
        else has_rtc = 0;
        utc = dt_to_secs(&d) - cfg.rtc_off * 60;
    }
    int rtc_ok = has_rtc;
    timers_start();
    u16 last_tick = REG_TM3CNT_L;
    mono_tick = last_tick;
    mono = 0;
    sw_load(utc, rtc_ok);
    int sw_popup = 0;                   /* 1 = reset?  2 = close? */

    Card cards[2] = {{face_mem[0], face_mem[1], -1, -1}, {face_mem[2], face_mem[3], -1, -1}};
    AstroInfo ai, sel_ai;
    astro_compute(&ai, &tide_cur, cfg.list[cfg.cur], utc, cfg.mode12);

    /* power on into the timer or stopwatch if that was the screen in use */
    int last = SRAM[S_LAST];
    int mode = MODE_NORMAL, field = 3, sel = 0;
    int menu_sel = 0, list_sel = 0, popup = 0, psel = 0, moving = 0, alarm_sel = 0;
    int sel_from = MODE_NORMAL, sel_popup = 0, e_on = 1;   /* mode select: where from; "end it?" */
    int e_a = 0, e_b = 0, e_field = 3;   /* alarm / timer setter: hour|min or min|sec, card being changed */
    int set_from_menu = 0;
    char query[20] = "";
    int qlen = 0;
    static short results[SEARCH_MAX];
    int nres = ui_search("", results, SEARCH_MAX), rsel = 0, rtop = 0, focus = 0, kr = 0, kc = 0;
    const char *msg = 0;
    int search_home = 0;                /* search picks the home zone, not a city to add */
    int msg_timer = 0;
    /* timer */
    int t_total = 0, t_paused = 0, t_done = 0, t_left = 0, t_confirm = 0;
    u32 t_end = 0, t_done_at = 0;
    int saved_timer = t_load(utc, rtc_ok, &t_total, &t_left);
    int resume = resume_screen(last, saved_timer, sw_state);
    if (resume == LAST_SW) mode = MODE_SW;
    if (resume == LAST_TIMER) {
        mode = MODE_TIMER;
        t_paused = saved_timer == TS_PAUSE;
        t_done = saved_timer == TS_DONE;
        t_end = mono + (u32)t_left;
        t_done_at = mono;
        if (t_done && SRAM[S_T_STATE] != TS_DONE) t_save(TS_DONE, t_total, 0, utc, rtc_ok);
    }
    /* alarm */
    int ringing = 0, ring_key = -1;
    u32 ring_start = 0;
    int fired_key = -1;

    DateTime edit = ai.local;
    int hint_timer = 60 * 10, rep_ud = 0, rep_lr = 0;
    u16 keys_prev = 0;
    int frame_count = 0;
    int last_second = -1;
    int dirty = 1, pending_flip = 0, first = 1;
    int page_kind[2] = {PAGE_UNKNOWN, PAGE_UNKNOWN};
    int pal_state = PAGE_MAP;
    int globe_ready = 0;
    int trans = 0, trans_t0 = 0, trans_drawn = 0;  /* view-change screen */
    int page_card[2][2] = {{-2, -2}, {-2, -2}};
    InfoState page_info[2];
    page_info[0].dt.year = page_info[1].dt.year = -1;

    for (;;) {
        vblank_wait();
        int flipped = pending_flip;
        if (pending_flip) {
            REG_DISPCNT ^= 0x0010;
            pending_flip = 0;
            /* map and globe share palette slots 176..239: swap with the page */
            int shown_kind = page_kind[(REG_DISPCNT & 0x0010) ? 1 : 0];
            /* slots 16..111 hold the card ramps, the globe's colours or the timer's blends */
            int want = shown_kind == PAGE_GLOBE ? PAGE_GLOBE : shown_kind == PAGE_TIMER ? PAGE_TIMER
                     : shown_kind == PAGE_UNKNOWN ? pal_state : PAGE_MAP;
            if (want != pal_state) {
                if (want == PAGE_GLOBE) {
                    palette_globe(PAL_BG_MEM);
                } else {
                    if (pal_state == PAGE_GLOBE) palette_map(PAL_BG_MEM);
                    palette_cards(PAL_BG_MEM);
                    if (want == PAGE_TIMER) palette_timer(PAL_BG_MEM);
                }
                pal_state = want;
            }
        }
        /* place pin on the Earth view: still for 4 s, one turn in 2 s */
        if (!pending_flip && page_kind[(REG_DISPCNT & 0x0010) ? 1 : 0] == PAGE_GLOBE) {
            u32 ticks = (u32)REG_TM3CNT_L * 16384u + (u32)(REG_TM2CNT_L - (65536 - 16384));
            int f = (int)((ticks * 60u / 16384u) % 360u), ang = 0;
            if (f >= 240) {
                int t = (f - 240) * 1024 / 120;                  /* ease in and out */
                ang = (int)((3 * t * t - 2 * t * t / 1024 * t) / 1024);
            }
            globe_pin((REG_DISPCNT & 0x0010) ? VRAM_PAGE1 : VRAM_PAGE0, ang);
            /* A flipped page already has this VBlank's name phase. */
            if (!flipped && !(frame_count & 1))
                globe_name((REG_DISPCNT & 0x0010) ? VRAM_PAGE1 : VRAM_PAGE0, frame_count);
        }
        if (first) {
            REG_DISPCNT = 0x0404; /* mode 4, BG2, page 0 */
            first = 0;
        }
        frame_count++;
#ifdef DBG_LOOPS
        dbg_loops++;
#endif

        /* ---- time (UTC) */
        {
            u16 t = REG_TM3CNT_L;
            mono += (u16)(t - mono_tick);
            mono_tick = t;
        }
        if (has_rtc) {
            if ((frame_count & 3) == 0) {
                DateTime d;
                rtc_ok = rtc_get(&d);
                if (rtc_ok)
                    utc = dt_to_secs(&d) - cfg.rtc_off * 60;
            }
        } else {
            u16 t = REG_TM3CNT_L;
            utc += (u16)(t - last_tick);
            last_tick = t;
        }

        /* ---- input */
        REG_IME = 0;                     /* keys seen here aren't counted again by the interrupt */
        u16 keys = (u16)(~REG_KEYINPUT & 0x03FF);
        u16 latched = key_latch;
        key_latch = 0;
        key_irq_prev |= keys;
        REG_IME = 1;
        u16 pressed = (keys & ~keys_prev) | latched;
        keys_prev = keys;
        if (pressed) {
            hint_timer = 60 * 10;
            dirty = 1;
        }
        if (msg_timer > 0 && --msg_timer == 0) { msg = 0; dirty = 1; }

        int city = cfg.list[cfg.cur];

        /* ---- alarm (kept in home-zone time) */
        static int home_key;
        static DateTime hd;
        static s32 hd_utc = 0x7FFFFFFF;
        {
            if (utc != hd_utc) {                 /* home time: once a second is enough */
                secs_to_dt(utc + city_offset(&cities[cfg.home], utc) * 60, &hd);
                home_key = ((hd.month * 32 + hd.day) * 24 + hd.hour) * 60 + hd.minute;
                hd_utc = utc;
            }
            int key = home_key;
            if (frame_count == 1) fired_key = key;     /* powering on inside the alarm minute: no ring */
            /* not while the alarm is being set: reaching the current minute there doesn't ring */
            if (cfg.alarm_on && !ringing && mode != MODE_ALARMSET &&
                hd.hour == cfg.alarm_h && hd.minute == cfg.alarm_m && fired_key != key) {
                fired_key = key;
                ringing = 1;
                ring_key = key;
                ring_start = mono;
                if (mode != MODE_NORMAL && mode != MODE_TIMER && mode != MODE_SW && mode != MODE_SELECT) mode = MODE_NORMAL;
                dirty = 1;
            }
        }
        (void)ring_key;

        if (ringing) {
            /* any button stops it; it gives up after a minute */
            if (pressed || mono - ring_start >= 60) {
                ringing = 0;
                pressed = 0;
                dirty = 1;
            }
        }

        /* ---- timer bookkeeping */
        if ((mode == MODE_TIMER || (mode == MODE_SELECT && sel_from == MODE_TIMER)) && !t_paused && !t_done) {
            int left = (int)(t_end - mono);
            if (left <= 0) {
                left = 0;
                t_done = 1;
                t_done_at = mono;
                t_save(TS_DONE, t_total, 0, utc, rtc_ok);
                dirty = 1;
            }
            if (left != t_left) dirty = 1;
            t_left = left;
        }

        g_alarm_min = cfg.alarm_on ? cfg.alarm_h * 60 + cfg.alarm_m : -1;

        /* SELECT anywhere outside the menus: the mode list */
        if ((pressed & KEY_SELECT) && !trans &&
            (mode == MODE_NORMAL || mode == MODE_ALARMSET || mode == MODE_TIMERSET ||
             (mode == MODE_TIMER && !t_confirm) || (mode == MODE_SW && !sw_popup))) {
            sel_from = mode;
            mode = MODE_SELECT;
            alarm_sel = mode_kind(sel_from);
            sel_popup = 0;
            pressed = 0;
            dirty = 1;
        }

        if (mode == MODE_NORMAL) {
            int dc = repeat_dir(pressed, keys, KEY_LEFT, KEY_RIGHT, &rep_lr);
            if (dc && cfg.n > 1) {                   /* LEFT / RIGHT: saved cities */
                cfg.cur = (cfg.cur + dc + cfg.n) % cfg.n;
                settings_save(&cfg);
                if (globe_busy() || globe_ready) {   /* drop a render of the old place: turn now */
                    globe_abort();
                    globe_ready = 0;
                }
            }
            if (pressed & (KEY_UP | KEY_DOWN)) {     /* UP / DOWN: second info line */
                cfg.info_page = (cfg.info_page + ((pressed & KEY_UP) ? 2 : 1)) % 3;
                hint_timer = 0;
                settings_save(&cfg);
            }
            if (pressed & KEY_START) {
                mode = MODE_MENU;
                menu_sel = 0;
            } else if (pressed & (KEY_L | KEY_R)) {
                cfg.view = (cfg.view + ((pressed & KEY_L) ? 2 : 1)) % 3;
                settings_save(&cfg);
                trans = 1;                       /* show where we are going at once */
                trans_t0 = frame_count;
                trans_drawn = 0;
            }
        } else if (mode == MODE_SET) {
            int d = repeat_dir(pressed, keys, KEY_DOWN, KEY_UP, &rep_ud);
            if (d) field_adjust(&edit, field, d);
            if (pressed & KEY_LEFT) field = (field + 4) % 5;
            if (pressed & KEY_RIGHT) field = (field + 1) % 5;
            if (pressed & (KEY_A | KEY_START)) {
                edit.second = 0;
                const City *c = &cities[city];
                s32 guess = dt_to_secs(&edit) - c->std_off * 60;
                int off = city_offset(c, guess);
                utc = dt_to_secs(&edit) - off * 60;
                if (has_rtc) {
                    DateTime w;
                    secs_to_dt(utc + cfg.rtc_off * 60, &w);
                    rtc_set(&w);
                }
                settings_save(&cfg);
                last_tick = REG_TM3CNT_L;
                mode = set_from_menu ? MODE_MENU : MODE_NORMAL;
            } else if (pressed & KEY_B) {
                mode = set_from_menu ? MODE_MENU : MODE_NORMAL;
            }
        } else if (mode == MODE_MAP) {               /* home time zone */
            int dz = repeat_dir(pressed, keys, KEY_LEFT, KEY_RIGHT, &rep_lr);
            int dc = repeat_dir(pressed, keys, KEY_UP, KEY_DOWN, &rep_ud);
            if (dz) sel = city_zone_step(sel, dz);
            if (dc) sel = city_in_zone_step(sel, dc);
            if (pressed & KEY_A) {
                /* the RTC keeps the home zone's standard time: rewrite it for the new zone */
                cfg.home = sel;
                cfg.rtc_off = cities[sel].std_off;
                if (has_rtc) {
                    DateTime w;
                    secs_to_dt(utc + cfg.rtc_off * 60, &w);
                    rtc_set(&w);
                }
                settings_save(&cfg);
                mode = MODE_MENU;
            } else if (pressed & KEY_B) {
                mode = MODE_MENU;
            }
            if ((frame_count % 20) == 0) dirty = 1; /* cursor blink */
        } else if (mode == MODE_MENU) {
            int d = repeat_dir(pressed, keys, KEY_UP, KEY_DOWN, &rep_ud);
            if (d) menu_sel = (menu_sel + d + MI_COUNT) % MI_COUNT;
            int act = (pressed & (KEY_A | KEY_LEFT | KEY_RIGHT)) != 0;
            if (act) {
                switch (menu_sel) {
                case MI_CITIES:
                    if (pressed & KEY_A) { mode = MODE_CITIES; list_sel = cfg.cur; popup = moving = 0; }
                    break;
                case MI_TIME:
                    if (pressed & KEY_A) {
                        mode = MODE_SET;
                        set_from_menu = 1;
                        edit = ai.local;
                        edit.second = 0;
                        field = 3;
                    }
                    break;
                case MI_HOME:
                    if (pressed & KEY_A) {       /* home zone: search a city (the map stays unused) */
                        mode = MODE_SEARCH;
                        search_home = 1;
                        query[0] = 0;
                        qlen = 0;
                        nres = ui_search(query, results, SEARCH_MAX);
                        rsel = rtop = 0;
                        focus = 0;
                        kr = kc = 0;
                    }
                    break;
                case MI_FORMAT: cfg.mode12 ^= 1; break;
                case MI_DST: cfg.dst_off ^= 1; dst_disabled = cfg.dst_off; break;
                case MI_CLOUDS: cfg.clouds ^= 1; globe_set_options(cfg.clouds, cfg.aurora); break;
                case MI_AURORA: cfg.aurora ^= 1; globe_set_options(cfg.clouds, cfg.aurora); break;
                }
                settings_save(&cfg);
            }
            if (pressed & (KEY_B | KEY_START)) mode = MODE_NORMAL;
        } else if (mode == MODE_CITIES) {
            int rows = cfg.n + (cfg.n < MAX_SAVED);
            int d = repeat_dir(pressed, keys, KEY_UP, KEY_DOWN, &rep_ud);
            if (popup) {
                if (d) psel = (psel + d + 3) % 3;
                if (pressed & KEY_A) {
                    popup = 0;
                    if (psel == 0) {
                        moving = 1;
                    } else if (psel == 1 && cfg.n > 1) {
                        int cur_city = cfg.list[cfg.cur];
                        for (int i = list_sel; i < cfg.n - 1; i++) cfg.list[i] = cfg.list[i + 1];
                        cfg.n--;
                        if (list_sel == cfg.cur) cfg.cur = list_sel < cfg.n ? list_sel : cfg.n - 1;
                        else for (int i = 0; i < cfg.n; i++) if (cfg.list[i] == cur_city) cfg.cur = i;
                        if (list_sel >= cfg.n) list_sel = cfg.n - 1;
                        settings_save(&cfg);
                    } else if (psel == 1) {
                        msg = "KEEP ONE CITY";
                        msg_timer = 90;
                    }
                } else if (pressed & KEY_B) {
                    popup = 0;
                }
            } else if (moving) {
                if (d) {
                    int j = list_sel + d;
                    if (j >= 0 && j < cfg.n) {
                        short t = cfg.list[j];
                        cfg.list[j] = cfg.list[list_sel];
                        cfg.list[list_sel] = t;
                        if (cfg.cur == list_sel) cfg.cur = j;
                        else if (cfg.cur == j) cfg.cur = list_sel;
                        list_sel = j;
                    }
                }
                if (pressed & (KEY_A | KEY_B)) {
                    moving = 0;
                    settings_save(&cfg);
                }
            } else {
                if (d) list_sel = (list_sel + d + rows) % rows;
                if (pressed & KEY_A) {
                    if (list_sel == cfg.n) {
                        mode = MODE_SEARCH;
                        search_home = 0;
                        query[0] = 0;
                        qlen = 0;
                        nres = ui_search(query, results, SEARCH_MAX);
                        rsel = rtop = 0;
                        focus = 0;
                        kr = kc = 0;
                    } else {
                        popup = 1;
                        psel = 0;
                    }
                } else if (pressed & KEY_B) {
                    mode = MODE_MENU;
                }
            }
        } else if (mode == MODE_SEARCH) {
            int changed = 0;
            int dv = repeat_dir(pressed, keys, KEY_UP, KEY_DOWN, &rep_ud);
            int dh = repeat_dir(pressed, keys, KEY_LEFT, KEY_RIGHT, &rep_lr);
            if (focus == 1) {                        /* result list */
                if (dv < 0) {
                    if (rsel > 0) rsel--;
                } else if (dv > 0) {
                    if (rsel + 1 < nres) rsel++;
                    else { focus = 0; kr = 0; }
                }
                if (dh) { focus = 0; kr = 0; }
                if (rsel < rtop) rtop = rsel;
                if (rsel >= rtop + 3) rtop = rsel - 2;
                if ((pressed & KEY_A) && nres > 0 && search_home) {
                    /* the RTC keeps the home zone's standard time: rewrite it for the new zone */
                    int c = results[rsel];
                    cfg.home = c;
                    cfg.rtc_off = cities[c].std_off;
                    if (has_rtc) {
                        DateTime w;
                        secs_to_dt(utc + cfg.rtc_off * 60, &w);
                        rtc_set(&w);
                    }
                    settings_save(&cfg);
                    mode = MODE_MENU;
                } else if ((pressed & KEY_A) && nres > 0) {
                    int c = results[rsel], dup = 0;
                    for (int i = 0; i < cfg.n; i++) if (cfg.list[i] == c) dup = 1;
                    if (dup) { msg = "ALREADY SAVED"; msg_timer = 90; }
                    else if (cfg.n >= MAX_SAVED) { msg = "LIST IS FULL"; msg_timer = 90; }
                    else {
                        cfg.list[cfg.n++] = (short)c;
                        settings_save(&cfg);
                        list_sel = cfg.n - 1;
                        mode = MODE_CITIES;
                    }
                }
            } else {                                 /* keyboard */
                if (dv < 0) {
                    if (kr == 0) {
                        if (nres > 0) {
                            focus = 1;
                            if (rsel < rtop || rsel >= rtop + 3) rsel = rtop;
                        }
                    } else {
                        if (kr == 3) kc = kc ? 6 : 3;
                        kr--;
                    }
                } else if (dv > 0 && kr < 3) {
                    kr++;
                    if (kr == 3) kc = kc >= 5 ? 1 : 0;
                }
                if (kr < 3 && kc >= kb_row_len(kr)) kc = kb_row_len(kr) - 1;
                if (dh) kc = (kc + dh + kb_row_len(kr)) % kb_row_len(kr);
                if (pressed & KEY_A) {
                    if (kr < 3) {
                        if (qlen < 16) { query[qlen++] = KB_ROWS[kr][kc]; query[qlen] = 0; changed = 1; }
                    } else if (kc == 0) {
                        if (qlen > 0 && qlen < 16 && query[qlen - 1] != ' ') {
                            query[qlen++] = ' ';
                            query[qlen] = 0;
                            changed = 1;
                        }
                    } else if (qlen > 0) {
                        query[--qlen] = 0;
                        changed = 1;
                    }
                }
            }
            if (pressed & KEY_B) {
                if (qlen > 0) { query[--qlen] = 0; changed = 1; }
                else mode = search_home ? MODE_MENU : MODE_CITIES;
            }
            if (pressed & KEY_START) {               /* jump to the results */
                if (nres > 0) { focus = 1; rsel = rtop; }
            }
            if (changed) {
                nres = ui_search(query, results, SEARCH_MAX);
                rsel = rtop = 0;
            }
        } else if (mode == MODE_SELECT) {          /* CLOCK / ALARM / TIMER / STOPWATCH */
            int cur = mode_kind(sel_from), go = -1;
            if (sel_popup) {                       /* "end the current mode?" */
                if (pressed & KEY_A) {
                    if (cur == 2) { t_save(TS_OFF, 0, 0, utc, rtc_ok); t_paused = t_done = t_confirm = 0; }
                    if (cur == 3) sw_reset();
                    go = alarm_sel;
                    sel_popup = 0;
                } else if (pressed & KEY_B) {
                    sel_popup = 0;
                }
            } else {
                if (pressed & KEY_UP) alarm_sel = (alarm_sel + 3) % 4;
                if (pressed & KEY_DOWN) alarm_sel = (alarm_sel + 1) % 4;
                if (alarm_sel == 1 && (pressed & (KEY_LEFT | KEY_RIGHT))) {   /* < > alarm on / off */
                    cfg.alarm_on ^= 1;
                    fired_key = home_key;            /* turned on in its own minute: rings tomorrow */
                    settings_save(&cfg);
                }
                if (pressed & KEY_A) {
                    if (alarm_sel == cur) mode = sel_from;          /* the one in use: back to it */
                    else if (cur == 0) go = alarm_sel;              /* from the clock: no question */
                    else sel_popup = 1;
                } else if (pressed & (KEY_B | KEY_SELECT)) {
                    mode = sel_from;
                }
            }
            if (go >= 0) {
                e_field = 3;
                SRAM[S_LAST] = go == 3 ? LAST_SW : LAST_CLOCK;
                if (go == 0) mode = MODE_NORMAL;
                else if (go == 1) { mode = MODE_ALARMSET; e_a = cfg.alarm_h; e_b = cfg.alarm_m; e_on = 1; }
                else if (go == 2) { mode = MODE_TIMERSET; e_a = cfg.t_a; e_b = cfg.t_b; }
                else { mode = MODE_SW; sw_popup = 0; }
            }
        } else if (mode == MODE_ALARMSET || mode == MODE_TIMERSET) {
            /* turn the flip cards: LEFT / RIGHT picks a card, UP / DOWN turns it */
            int al = mode == MODE_ALARMSET;
            if (pressed & (KEY_LEFT | KEY_RIGHT)) e_field = e_field == 3 ? 4 : 3;
            int d = repeat_dir(pressed, keys, KEY_DOWN, KEY_UP, &rep_ud);
            if (d) {
                if (e_field == 3) { int n = al || !cfg.timer_ms ? 24 : 100; e_a = (e_a + d + n) % n; }
                else e_b = (e_b + d + 60) % 60;
            }
            if (pressed & KEY_A) {
                if (al) {
                    cfg.alarm_h = e_a;
                    cfg.alarm_m = e_b;
                    cfg.alarm_on = e_on;
                    fired_key = home_key;      /* set to the current minute: rings tomorrow */
                    settings_save(&cfg);
                    mode = MODE_NORMAL;
                } else if (e_a || e_b) {
                    cfg.t_a = e_a;
                    cfg.t_b = e_b;
                    cfg.timer_style = 0;               /* a new timer starts on the ring view */
                    settings_save(&cfg);
                    mode = MODE_TIMER;
                    t_confirm = 0;
                    t_total = timer_total(&cfg);
                    t_left = t_total;
                    t_end = mono + (u32)t_total;
                    t_paused = t_done = 0;
                    t_save(TS_RUN, t_total, t_total, utc, rtc_ok);
                    SRAM[S_LAST] = LAST_TIMER;
                }
            } else if (al && (pressed & KEY_START)) {
                e_on ^= 1;                          /* ON / OFF, kept with A */
            } else if (pressed & KEY_B) {
                mode = MODE_NORMAL;
            }
        } else if (mode == MODE_TIMER) {
            if ((pressed & (KEY_L | KEY_R)) && !t_confirm) {
                cfg.timer_style ^= 1;
                settings_save(&cfg);
            }
            if (t_done) {
                if (pressed & KEY_A) {            /* again, same length */
                    t_left = t_total;
                    t_end = mono + (u32)t_total;
                    t_done = 0;
                    dirty = 1;
                    t_save(TS_RUN, t_total, t_total, utc, rtc_ok);
                } else if (pressed & KEY_B) {
                    mode = MODE_NORMAL;
                    t_save(TS_OFF, 0, 0, utc, rtc_ok);
                    SRAM[S_LAST] = LAST_CLOCK;
                }
            } else if (t_confirm) {               /* "STOP TIMER?" */
                if (pressed & KEY_A) { t_confirm = 0; mode = MODE_NORMAL; t_save(TS_OFF, 0, 0, utc, rtc_ok); SRAM[S_LAST] = LAST_CLOCK; }
                else if (pressed & KEY_B) t_confirm = 0;
            } else {
                if (pressed & KEY_A) {
                    if (t_paused) { t_end = mono + (u32)t_left; t_paused = 0; t_save(TS_RUN, t_total, t_left, utc, rtc_ok); }
                    else { t_paused = 1; t_save(TS_PAUSE, t_total, t_left, utc, rtc_ok); }
                }
                if (pressed & KEY_B) t_confirm = 1;
            }
            if (t_done && (frame_count % 30) == 0) dirty = 1;   /* blink */
        } else if (mode == MODE_SW) {
            if (sw_popup) {
                if (pressed & KEY_A) {
                    if (sw_popup == 1) sw_reset();
                    else { mode = MODE_NORMAL; SRAM[S_LAST] = LAST_CLOCK; }
                    sw_popup = 0;
                } else if (pressed & KEY_B) {
                    sw_popup = 0;
                }
            } else {
                if (sw_state == SW_RUN && sw_elapsed() >= SW_LIMIT) {   /* 99:59:59.99: stop there */
                    sw_base = SW_LIMIT;
                    sw_state = SW_MAX;
                    sw_save(rtc_ok);
                    dirty = 1;
                }
                if (pressed & KEY_A) {
                    if (sw_state == SW_READY || sw_state == SW_PAUSE) sw_start(&cfg, utc, rtc_ok);
                    else if (sw_state == SW_RUN) { sw_base = sw_elapsed(); sw_state = SW_PAUSE; sw_save(rtc_ok); }
                }
                if ((pressed & KEY_R) && sw_state == SW_RUN && sw_nsplit < SW_SPLITS) {
                    sw_split = sw_elapsed();
                    sw_splits[sw_nsplit++] = sw_split;
                    sw_view = sw_nsplit - 1;
                    sw_save_split();  /* keep RTC start anchor intact */
                }
                if ((pressed & (KEY_UP | KEY_DOWN)) && sw_nsplit > 1)   /* look back through the splits */
                    sw_view = (sw_view + ((pressed & KEY_UP) ? sw_nsplit - 1 : 1)) % sw_nsplit;
                if (pressed & KEY_B) sw_popup = sw_state == SW_READY ? 2 : 1;
            }
            if (sw_state == SW_RUN) dirty = 1;
        }

        /* ---- a view change shows the tabs first, before any slow work for the new view */
        if (trans && !trans_drawn && !pending_flip && mode == MODE_NORMAL) {
            int bp = (REG_DISPCNT & 0x0010) ? 0 : 1;
            ui_draw_transition(bp ? VRAM_PAGE1 : VRAM_PAGE0, cfg.view, cfg.view == VIEW_GLOBE ? 0 : -1);
            page_kind[bp] = PAGE_OTHER;
            pending_flip = 1;
            trans_drawn = 1;
            continue;                            /* shown at the next VBlank; the work follows */
        }

        /* ---- sound */
        {
            int on = 0;
            if (ringing) on = beep_pattern(frame_count, 4);
            else if (mode == MODE_TIMER && t_done && mono - t_done_at < 10) on = beep_pattern(frame_count, 2);
            beep(on);
            if (ringing && (frame_count % 30) == 0) dirty = 1;
        }

        if (hint_timer > 0 && (--hint_timer == 0 || hint_timer % 150 == 0))
            dirty = 1;

        /* ---- derived data */
        city = cfg.list[cfg.cur];
        {   /* the city's time, sun and tide: only when the second, city or format changes */
            static s32 ai_utc = 0x7FFFFFFF;
            static int ai_city = -1, ai_m12 = -1, ai_dst = -1;
            if (utc != ai_utc || city != ai_city || cfg.mode12 != ai_m12 || dst_disabled != ai_dst) {
                astro_compute(&ai, &tide_cur, city, utc, cfg.mode12);
                ai_utc = utc; ai_city = city; ai_m12 = cfg.mode12; ai_dst = dst_disabled;
            }
            g_dst_now = ai.dst;
            g_utc_now = utc;
        }
        const DateTime *shown = mode == MODE_SET ? &edit : &ai.local;
        if (shown->second != last_second) {
            last_second = shown->second;
            /* the Earth and moon views only change once a minute (they show HH:MM) */
            if (!(mode == MODE_NORMAL && (cfg.view == VIEW_GLOBE || cfg.view == VIEW_ASTRO) && !ringing) ||
                shown->second == 0)
                dirty = 1;
        }

        int timer_flip = mode == MODE_TIMER && cfg.timer_style == 1;
        /* when a running timer ends, local clock: "ENDS 15:12" ("+1D" past midnight) */
        char t_ends[20];
        t_ends[0] = 0;
        if (mode == MODE_TIMER && !t_paused && !t_done) {
            int end = (ai.local.hour * 3600 + ai.local.minute * 60 + ai.local.second + t_left) / 60;
            char *p = sput(t_ends, "ENDS ");
            fmt_hm(p, end % 1440, cfg.mode12, 1);
            if (end >= 1440) { while (*p) p++; sput(p, " +1D"); }
        }
        int view;
        switch (mode) {
        case MODE_NORMAL: view = ringing ? VIEW_CLOCK : cfg.view; break;
        case MODE_SET: case MODE_ALARMSET: case MODE_TIMERSET: case MODE_SW: view = VIEW_CLOCK; break;
        case MODE_MAP: view = VIEW_MAP; break;
        case MODE_TIMER: view = timer_flip ? VIEW_CLOCK : -1; break;
        default: view = -1; break;                  /* menu screens */
        }
        if (view == VIEW_GLOBE && globe_animating())
            dirty = 1;

        /* cards always track the time so they flip when returning to the clock */
        int c0, c1, ampm = AMPM_NONE, nolead = 0;
        u32 sw_e = mode == MODE_SW ? sw_elapsed() : 0;
        /* stopwatch under a minute while running: the hundredths card is redrawn
           digit by digit every frame instead of flipping */
        int sw_fast = mode == MODE_SW && sw_state == SW_RUN && sw_e < 6000;
        static int sw_fast_prev;
        if (sw_fast && !sw_fast_prev) {      /* the plain card under the digits needs a face */
            if (cards[1].key < 0) build_face(cards[1].cur, 0, AMPM_NONE, 0);
            cards[1].frame = -1;
            cards[1].key = -1;
        }
        if (mode == MODE_SW) {
            if (sw_e < 6000) { c0 = (int)(sw_e / 100); c1 = (int)(sw_e % 100); }
            else if (sw_e < 360000) { c0 = (int)(sw_e / 6000); c1 = (int)(sw_e / 100 % 60); }
            else { c0 = (int)(sw_e / 360000); c1 = (int)(sw_e / 6000 % 60); }
        } else if (mode == MODE_TIMER) {             /* both styles, so switching view doesn't flip */
            c0 = t_left >= 3600 ? t_left / 3600 : t_left / 60;
            c1 = t_left >= 3600 ? t_left / 60 % 60 : t_left % 60;
        } else if (mode == MODE_TIMERSET) {
            c0 = e_a;
            c1 = e_b;
            ampm = CARD_HOURS;
        } else if (mode == MODE_ALARMSET) {
            c0 = e_a;
            c1 = e_b;
            if (cfg.mode12) {
                ampm = c0 < 12 ? AMPM_AM : AMPM_PM;
                c0 %= 12;
                if (c0 == 0) c0 = 12;
                nolead = 1;
            }
        } else {
            c0 = shown->hour;
            c1 = shown->minute;
            if (cfg.mode12) {
                ampm = c0 < 12 ? AMPM_AM : AMPM_PM;
                c0 %= 12;
                if (c0 == 0) c0 = 12;
                nolead = 1;
            }
        }
        /* the ring timer doesn't show the cards: skip building faces every second, and
           when the flip view appears, put the current timer values up without a flip */
        /* faces are only built while the cards are on screen (a face costs a few
           frames); when they come back they show the current values without a flip */
        static int prev_vis;
        int vis = view == VIEW_CLOCK;
        int animate = cards[0].key >= 0 && vis && prev_vis;
        prev_vis = vis;
        if (vis) {
            card_set(&cards[0], c0, ampm, nolead, animate);
            if (!sw_fast) card_set(&cards[1], c1, mode == MODE_TIMERSET ? CARD_MINUTES : AMPM_NONE, 0, animate && !sw_fast_prev);
        }
        sw_fast_prev = sw_fast;
        if (view == VIEW_CLOCK)
            for (int i = 0; i < 2; i++)
                if (cards[i].frame >= 0) dirty = 1;

        /* ---- Earth view: rendered progressively, a slice per frame, then shown */
        if (view == VIEW_GLOBE) {
            if (dirty && !globe_busy() && !globe_ready) {
                /* real-time clock for the spin: TM3 counts seconds, TM2 1/16384 s */
                u32 ticks = (u32)REG_TM3CNT_L * 16384u + (u32)(REG_TM2CNT_L - (65536 - 16384));
                globe_begin(&ai, utc, (int)(ticks * 60u / 16384u));
                dirty = 0;
            }
            /* use the rest of this frame for render slices, stop before the next VBlank */
            while (globe_busy()) {
                if (globe_step()) { globe_ready = 1; break; }
                u16 vc = REG_VCOUNT;
                if (vc >= 136 && vc < 160) break;
            }
            if (globe_ready && !pending_flip) {
                int bp = (REG_DISPCNT & 0x0010) ? 0 : 1;
                trans = 0;
                globe_present(bp ? VRAM_PAGE1 : VRAM_PAGE0, frame_count);
                page_kind[bp] = PAGE_GLOBE;
                pending_flip = 1;
                globe_ready = 0;
                if (globe_animating()) dirty = 1;
            }
        } else if (globe_busy() || globe_ready) {
            globe_abort();
            globe_ready = 0;
        }

        /* ---- view change: tabs (and the Earth's progress) until the view is drawn */
        if (trans && mode != MODE_NORMAL) trans = 0;
        if (trans && !pending_flip) {
            int bp = (REG_DISPCNT & 0x0010) ? 0 : 1;
            if (view == VIEW_GLOBE) {
                if (!trans_drawn || (frame_count & 3) == 0) {
                    ui_draw_transition(bp ? VRAM_PAGE1 : VRAM_PAGE0, view, globe_progress());
                    page_kind[bp] = PAGE_OTHER;
                    pending_flip = 1;
                    trans_drawn = 1;
                }
            } else if (!trans_drawn) {
                ui_draw_transition(bp ? VRAM_PAGE1 : VRAM_PAGE0, view, -1);
                page_kind[bp] = PAGE_OTHER;
                pending_flip = 1;
                trans_drawn = 1;
            } else if (frame_count - trans_t0 >= 6) {
                trans = 0;                       /* now the view itself */
                dirty = 1;
            }
        }

        /* a scrolling name: redraw every other frame */
        static int scroll_active;
        if (scroll_active && !(frame_count & 1) && view != VIEW_GLOBE) dirty = 1;

        /* ---- draw into the hidden page; it is shown at the next VBlank */
        if (dirty && !pending_flip && view != VIEW_GLOBE && !trans) {
            g_frame = frame_count & ~1;   /* same phase across both pages */
            g_scrolling = 0;
#ifdef DBG_LOOPS
            dbg_draws++;
#endif
            int bp = (REG_DISPCNT & 0x0010) ? 0 : 1;
            u8 *back = bp ? VRAM_PAGE1 : VRAM_PAGE0;
            int finished = 0;

            if (view == -1) {
                switch (mode) {
                case MODE_MENU: ui_draw_menu(back, &cfg, menu_sel); break;
                case MODE_CITIES: ui_draw_cities(back, &cfg, list_sel, popup, psel, moving, utc); break;
                case MODE_SEARCH:
                    ui_draw_search(back, &cfg, query, results, nres, rsel, rtop, focus, kr, kc, msg, search_home);
                    break;
                case MODE_SELECT: {
                    int cur = mode_kind(sel_from);
                    ui_draw_select(back, &cfg, alarm_sel, cur, ai.local.hour * 60 + ai.local.minute, sw_state,
                                   sel_from == MODE_TIMER ? t_left : -1);
                    if (sel_popup)
                        ui_popup(back, cur == 1 ? "LEAVE ALARM SETTING" : cur == 2 ? "END THE TIMER" : "END THE STOPWATCH",
                                 "B NO   A YES");
                    break;
                }
                case MODE_TIMER:
                    ui_draw_timer_ring(back, t_left, t_total, t_paused, t_done, (frame_count / 30) & 1,
                                       cfg.mode12, &ai.local, t_confirm, t_ends);
                    break;
                }
                page_kind[bp] = mode == MODE_TIMER ? PAGE_TIMER : PAGE_OTHER;
            } else if (view == VIEW_MAP) {
                astro_compute(&sel_ai, 0, sel, utc, cfg.mode12); /* no tide needed on the map */
                MapInfo m = {sel, utc, (frame_count / 20) & 1, &sel_ai};
                draw_map(back, &m);
                page_kind[bp] = PAGE_MAP;
                astro_compute(&ai, &tide_cur, city, utc, cfg.mode12);
            } else if (view == VIEW_ASTRO) {
                draw_astro(back, &ai);
                page_kind[bp] = PAGE_OTHER;
            } else {
                if (page_kind[bp] != PAGE_CLOCK) {
                    clear_page(back);
                    page_card[bp][0] = page_card[bp][1] = -2;
                    page_info[bp].dt.year = -1;
                    page_kind[bp] = PAGE_CLOCK;
                }
                static const int xs[2] = {CARD0_X, CARD1_X};
                static int fast_d[2][2];
                if (sw_fast) {                       /* hundredths: plain card once, then digits */
                    if (page_card[bp][1] != -3) {
                        draw_card(back, CARD1_X, cards[1].cur, cards[1].cur, -1);
                        page_card[bp][1] = -3;
                        fast_d[bp][0] = fast_d[bp][1] = -1;
                    }
                    int d[2] = {c1 / 10, c1 % 10};
                    for (int k = 0; k < 2; k++)
                        if (fast_d[bp][k] != d[k]) { draw_card_digit(back, CARD1_X, k, d[k]); fast_d[bp][k] = d[k]; }
                }
                for (int i = 0; i < 2; i++) {
                    Card *c = &cards[i];
                    if (i == 1 && sw_fast) break;
                    if (c->frame >= 0 || page_card[bp][i] != c->key) {
                        draw_card(back, xs[i], c->prev, c->cur, c->frame);
                        page_card[bp][i] = c->frame >= 0 ? -2 : c->key;
                    }
                    if (c->frame >= 0 && ++c->frame >= ANIM_FRAMES) {
                        c->frame = -1;
                        finished = 1; /* one more pass draws the settled card */
                    }
                }
                InfoState st;
                st.dt = *shown;
                st.weekday = weekday(shown->year, shown->month, shown->day);
                st.has_rtc = has_rtc;
                st.set_mode = mode == MODE_SET;
                st.set_field = field;
                st.show_hint = hint_timer > 0 && mode == MODE_NORMAL ? 1 + ((hint_timer / 150) & 1) : 0;
                st.mode12 = cfg.mode12;
                st.city = ai.city->name;
                st.rise = ai.sun.rise;
                st.set = ai.sun.set;
                st.sun_state = ai.sun.state;
                st.moon_q = ai.moon_q;
                st.illum = ai.illum;
                st.south = ai.city->lat < 0;
                st.alarm_min = cfg.alarm_on ? cfg.alarm_h * 60 + cfg.alarm_m : -1;
                st.now_min = timer_flip || mode == MODE_SW || mode == MODE_TIMERSET ? ai.local.hour * 60 + ai.local.minute : -1;
                st.custom = 0;
                st.r1_ramp = 0;
                st.dst_tag = ai.dst && mode != MODE_ALARMSET;   /* not over the alarm's cards */
                st.scroll = g_info_scroll ? frame_count / 2 : 0;
                st.bar_q = -1;
                st.flash = 0;
                st.l1[0] = st.r1[0] = st.l2[0] = 0;
                if (mode == MODE_ALARMSET || mode == MODE_TIMERSET) {
                    int al = mode == MODE_ALARMSET;
                    st.custom = 1;
                    st.set_mode = 1;
                    st.set_field = e_field;
                    sput(st.l1, al ? "SET ALARM" : "SET TIMER");
                    if (al) {
                        sput(st.r1, e_on ? "ALARM ON" : "ALARM OFF");
                        st.r1_ramp = e_on ? RAMP_ACCENT : RAMP_HINT;
                        st.alarm_min = e_on ? e_a * 60 + e_b : -1;
                    } else if (e_a || e_b) {        /* when it would end if started now */
                        int now_m = ai.local.hour * 60 + ai.local.minute;
                        int end = now_m + e_a * 60 + e_b, days = end / 1440;
                        char *p = sput(st.r1, "ENDS ");
                        fmt_hm(p, end % 1440, cfg.mode12, 1);
                        if (days) { while (*p) p++; sput(p, " +1D"); }
                    }
                    sput(st.l2, al ? "START ON/OFF   B CLOSE   A SAVE" : "B CLOSE   A START");
                } else if (timer_flip) {
                    char *p;
                    st.custom = 1;
                    st.bar_q = t_total ? (t_total - t_left) * 1000 / t_total : 0;
                    p = sput(st.l1, "TIMER ");
                    fmt_dur(p, t_total);
                    /* running: "RUNNING" and "ENDS 15:12" take turns, 3 s each */
                    if (t_ends[0] && (t_left / 3) & 1) {           /* paced by the countdown itself */
                        const char *e = t_ends;
                        if (text_width(st.l1) + 8 + text_width(e) > CARD1_X + CARD_W - CARD0_X) e += 5;   /* drop "ENDS " */
                        sput(st.r1, e);
                    } else {
                        sput(st.r1, t_done ? "TIME UP" : t_paused ? "PAUSED" : "RUNNING");
                    }
                    st.flash = !(t_done && ((frame_count / 30) & 1));
                    sput(st.l2, t_done ? "A AGAIN   B EXIT" : t_paused ? "A RESUME  B STOP  L R VIEW"
                                                           : "A PAUSE  B STOP  L R VIEW");
                } else if (mode == MODE_SW) {
                    st.custom = 1;
                    st.bar_q = (int)(sw_e % 6000 / 25 * 25 * 1000 / 6000);
                    st.flash = sw_state != SW_PAUSE || ((frame_count / 30) & 1);
                    sput(st.l1, sw_state == SW_PAUSE ? "PAUSED" : sw_state == SW_MAX ? "MAX" : "STOPWATCH");
                    if (sw_nsplit) {
                        int v = sw_view < 0 || sw_view >= sw_nsplit ? sw_nsplit - 1 : sw_view;
                        char *p = sput(st.r1, "SPLIT ");
                        p = put_int(p, v + 1);
                        p = sput(p, "  ");
                        fmt_sw(p, sw_splits[v]);
                    } else {
                        sput(st.r1, sw_state == SW_READY ? "READY" : sw_state == SW_RUN ? "RUNNING" : "");
                    }
                    sput(st.l2, sw_state == SW_READY ? "R SPLIT   B CLOSE   A START"
                              : sw_state == SW_RUN ? "R SPLIT   B RESET   A PAUSE"
                              : sw_state == SW_PAUSE ? "B RESET   A RESUME" : "B RESET");
                } else if (ringing) {
                    st.custom = 1;
                    sput(st.l1, "ALARM");
                    fmt_hm(st.r1, cfg.alarm_h * 60 + cfg.alarm_m, cfg.mode12, 1);
                    st.flash = (frame_count / 30) & 1;
                    sput(st.l2, "PRESS ANY BUTTON TO STOP");
                } else if (mode == MODE_NORMAL && cfg.info_page) {
                    info_page_text(st.l2, cfg.info_page, &ai, &cfg, utc);
                }
                if (!info_equal(&st, &page_info[bp])) {
                    draw_info(back, &st);
                    page_info[bp] = st;
                }
                /* question box over the cards; the cards are redrawn once it goes */
                const char *pq = 0, *pk = 0;
                if (timer_flip && t_confirm) { pq = "STOP THE TIMER"; pk = "B NO   A YES"; }
                else if (mode == MODE_SW && sw_popup == 1) { pq = "RESET THE STOPWATCH"; pk = "B NO   A YES"; }
                else if (mode == MODE_SW && sw_popup == 2) { pq = "CLOSE THE STOPWATCH"; pk = "B NO   A YES"; }
                if (pq) {
                    ui_popup(back, pq, pk);
                    page_kind[bp] = PAGE_OTHER;      /* next clock draw clears the page */
                }
            }
            dirty = finished;
            pending_flip = 1;
            scroll_active = g_scrolling || (view == VIEW_CLOCK && g_info_scroll);
        }
    }
}
