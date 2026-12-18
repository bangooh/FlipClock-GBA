/* Settings shared by the main loop and the menu screens. */
#ifndef APP_H
#define APP_H

#include "screens.h"

#define MAX_SAVED 10

/* Preserve saved IDs. The time-zone map is a menu, never a clock view. */
enum { VIEW_GLOBE = 0, VIEW_CLOCK = 1, VIEW_ASTRO = 2, VIEW_MAP = 3, VIEW_ANALOG = 4 };
static const u8 clock_views[] = { VIEW_GLOBE, VIEW_ANALOG, VIEW_CLOCK, VIEW_ASTRO };
enum { CLOCK_VIEW_COUNT = sizeof clock_views / sizeof clock_views[0] };

static inline int clock_tab(int view)
{
    for (int i = 0; i < CLOCK_VIEW_COUNT; i++)
        if (clock_views[i] == view) return i;
    return -1;
}

typedef struct {
    int mode12;
    int n, cur;                /* saved cities: count, the one shown */
    short list[MAX_SAVED];     /* indices into cities[] */
    int home;                  /* city for home time and the daily alarm */
    int rtc_off;               /* minutes: standard zone of the corrected RTC reading */
    int view;
    int dst_off, clouds, aurora;
    int alarm_on, alarm_h, alarm_m;
    int t_a, t_b;                /* last timer set: hours:minutes, or minutes:seconds */
    int timer_ms;                /* 0 = set as H:M (default), 1 = as M:S */
    int timer_style;             /* 0 = pomodoro ring, 1 = flip cards */
    int info_page;
} Settings;

/* menu rows */
enum { MI_CITIES, MI_TIME, MI_FORMAT, MI_HOME, MI_DST, MI_CLOUDS, MI_AURORA, MI_COUNT };
int timer_total(const Settings *s);

/* on-screen keyboard: rows 0..2 letters, row 3 = SPACE, DEL */
extern const char *const KB_ROWS[3];
int kb_row_len(int r);

#define SEARCH_MAX 700
int ui_search(const char *q, short *out, int max);

void ui_draw_menu(u8 *page, const Settings *s, int sel, const char *rtc_note);
void ui_draw_cities(u8 *page, const Settings *s, int sel, int popup, int psel, int moving, s32 utc);
void ui_draw_search(u8 *page, const Settings *s, const char *q, const short *res, int nres,
                    int rsel, int rtop, int focus, int kr, int kc, const char *msg, int home);
void palette_timer(u16 *pal);
void ui_draw_transition(u8 *page, int view, int progress);
void ui_draw_select(u8 *page, const Settings *s, int sel, int cur, int now_min, int sw_state, int t_left);
void ui_popup(u8 *page, const char *title, const char *keys);
void ui_draw_timer_ring(u8 *page, int remain, int total, int paused, int done, int blink, int mode12,
                        const DateTime *now, int confirm, const char *ends);

#endif
