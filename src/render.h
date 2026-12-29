/* Flip clock renderer: Mode 4 (240x160, 8-bit paletted). Platform neutral so it
 * can also be compiled on a PC to preview frames. */
#ifndef RENDER_H
#define RENDER_H

#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#ifdef HOST_BUILD
#define IWRAM_CODE
#define IWRAM_DECL
#define EWRAM_BSS
#else
#define IWRAM_DECL __attribute__((long_call))
#define IWRAM_CODE __attribute__((section(".iwram"), target("arm"), long_call, noinline))
#define EWRAM_BSS
#endif

#define SCREEN_W 240
#define SCREEN_H 160

#define CARD_W 104
#define CARD_H 104
#define CARD_HALF (CARD_H / 2)
#define CARD_Y 12
#define CARD0_X 12
#define CARD1_X 124
#define INFO_Y 118
#define INFO_H (SCREEN_H - INFO_Y)
#define TOP_H 12             /* strip above the cards */

#define ANIM_FRAMES 18

/* palette layout */
enum {
    PAL_BG = 0,
    PAL_HINGE = 1,
    PAL_BAR_TRACK = 2,
    PAL_BAR_FILL = 3,
    PAL_ACCENT = 4,
    PAL_PANEL = 5,       /* daylight band in tide graph */
    PAL_TIDE_FILL = 6,
    PAL_TIDE_LINE = 7,
    PAL_GRID = 8,
    PAL_SUN = 9,
    PAL_CITY = 10,
    PAL_TIDE_FILL_DAY = 11,
    PAL_RED = 12,        /* pomodoro timer */
    PAL_SEP = 13,
    PAL_REF = 14,        /* timer reference line */
    PAL_RED_DK = 15,     /* timer: full hours under the red sector */
    RAMP_TOP = 16,       /* card colour -> digit colour, 16 steps each */
    RAMP_BOT = 32,
    RAMP_TOP_D1 = 48,
    RAMP_TOP_D2 = 64,
    RAMP_BOT_D1 = 80,
    RAMP_BOT_D2 = 96,
    RAMP_TEXT = 112,     /* background -> info text */
    RAMP_ACCENT = 128,   /* background -> accent */
    RAMP_AMPM = 144,     /* top card -> dim label */
    RAMP_HINT = 160,     /* background -> dim hint text */
    RAMP_MAP_DAY = 176,  /* ocean -> land, 16 steps each */
    RAMP_MAP_NIGHT = 192,
    RAMP_MAP_BAND = 208,
    RAMP_MAP_BAND_NIGHT = 224,
    RAMP_MOON = 240,     /* background -> lit moon (neutral white) */
    RAMP_WHITE = 240     /* the same ramp: white text such as the current time */
};

#define FACE_SIZE (CARD_W * CARD_H)

enum { AMPM_NONE = 0, AMPM_AM = 1, AMPM_PM = 2, CARD_HOURS = 3, CARD_MINUTES = 4 };   /* small text on the face */

typedef struct {
    int year, month, day, hour, minute, second;
} DateTime;

typedef struct {
    DateTime dt;
    int weekday;        /* 0 = Sunday */
    int has_rtc;
    int set_mode;       /* 1 = editing */
    int set_field;      /* 0 year 1 month 2 day 3 hour 4 minute */
    int show_hint;
    int mode12;
    const char *city;
    int rise, set, sun_state;
    int moon_q;         /* lunation fraction * 1000 */
    int illum;
    int south;
    int alarm_min;      /* -1 = none, else minutes: bell + time at the top left */
    int now_min;        /* -1 = none, else minutes: current time at the top right */
    int r1_ramp;        /* 0 = normal text colour for r1 */
    int dst_tag;        /* the shown time is daylight saving time: "DST" at the top right */
    int scroll;         /* cached city scroll window width, zero if stationary */
    int custom;         /* 1 = l1 / r1 / l2 replace the date and sun lines */
    int bar_q;          /* custom: progress bar 0..1000, -1 = none */
    int flash;          /* custom: l1 in the accent colour */
    char l1[28], r1[28];
    char l2[44];        /* normal mode: non-empty replaces the sun / moon line */
} InfoState;

void init_palette(u16 *pal);
void palette_map(u16 *pal);
void palette_cards(u16 *pal);
void build_face(u8 *face, int value, int ampm, int no_leading_zero);
IWRAM_DECL void draw_card(u8 *page, int x, const u8 *old_face, const u8 *new_face, int frame);
IWRAM_DECL void draw_card_digit(u8 *page, int x, int pos, int d);
void draw_info(u8 *page, const InfoState *st);
void draw_info_update(u8 *page, const InfoState *st, InfoState *old);
extern int g_alarm_min;
extern int g_dst_now;
extern int g_utc_now;     /* current UTC, seconds (s32), for screens that list other cities */     /* the shown city's time is daylight saving time */   /* -1 = alarm off, else minutes: bell at the top left of every screen */
void draw_bell(u8 *buf, int stride, int x, int y);
void draw_sun_icon(u8 *buf, int stride, int x, int y, int up);
void draw_moon_icon(u8 *buf, int stride, int x, int y, int up);   /* the same in grey */
int draw_alarm_tag(u8 *buf, int stride, int x, int y, int alarm_min, int mode12);
void clear_page(u8 *page);

/* shared text helpers (draw into 8-bit buffers, not VRAM) */
int text_width(const char *s);
const char *fit_text(const char *s, int maxw);   /* shortened with "..." to fit */
extern int text_clip0, text_clip1;
extern int g_frame, g_scrolling, g_info_scroll;                  /* frame count; a name was drawn scrolling */
int draw_text_scroll(u8 *buf, int stride, int x, int y, int w, const char *s, int ramp);
IWRAM_DECL int draw_text(u8 *buf, int stride, int x, int y, const char *s, int ramp_base);
int med_width(const char *s);
int draw_med(u8 *buf, int stride, int x, int y, const char *s, int ramp_base);
char *put2(char *p, int v);
char *fmt_hm(char *p, int minutes, int mode12, int pad);
char *fmt_dur(char *p, int secs);       /* "25 MIN", "1H 30 MIN", "4:30", "1:02:03" */
char *fmt_clock(char *p, int secs);     /* "MM:SS" or "H:MM:SS" */
void draw_moon(u8 *buf, int stride, int cx, int cy, int r, int frac_q, int south);

#endif
