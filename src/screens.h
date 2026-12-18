#ifndef SCREENS_H
#define SCREENS_H

#include "astro.h"

typedef struct {
    const City *city;
    DateTime local;
    int offset;          /* minutes */
    int dst;
    int mode12;
    SunTimes sun;
    float moon_age;
    int moon_q;          /* lunation fraction * 1000 */
    int illum;
    int moon_rise, moon_set;   /* minutes after local midnight, -1 = not today */
    const Tide *tide;
} AstroInfo;

void draw_astro(u8 *page, const AstroInfo *a);

typedef struct {
    int sel;             /* index into cities[] */
    s32 utc;
    int blink;
    const AstroInfo *sel_info;   /* local time / sun for selected city */
} MapInfo;

void draw_map(u8 *page, const MapInfo *m);
enum { PLACE_X = 76, PLACE_Y = 80, PLACE_RADIUS = 68 };
void analog_face(u8 *buf, const DateTime *local);
void palette_analog(u16 *pal);
void draw_analog(u8 *page, const AstroInfo *a, int frame);
void globe_begin(const AstroInfo *a, s32 utc, int vframe);
int globe_step(void);
int globe_busy(void);
int globe_progress(void);
void globe_abort(void);
void globe_present(u8 *page, int frame);
void globe_pin(u8 *page, int angle);    /* turn the place pin on the shown page */
void globe_name(u8 *page, int frame);              /* move a long city name along on the shown page */
int globe_animating(void);
void globe_set_options(int clouds, int aurora);
void palette_globe(u16 *pal);
void palette_map(u16 *pal);
void palette_cards(u16 *pal);
void astro_compute(AstroInfo *a, Tide *tide, int city, s32 utc, int mode12);

#endif
