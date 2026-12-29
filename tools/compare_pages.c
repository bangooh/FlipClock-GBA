/* Stream exact Mode 4 screen bytes to compare_pages.py. The same driver is
 * compiled with the original sources and the optimized sources. */
#include "screens.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

static _Alignas(4) u8 pages[2][SCREEN_W * SCREEN_H];
static u16 pal[256];
static Tide tide;
static unsigned seq;
static InfoState history[2];
#ifdef FLIPCLOCK_PROFILE
unsigned fc_analog_bytes;
extern unsigned fc_info_bytes, fc_astro_bytes;
#endif

static int location(const char *name)
{
    for (int c = 0; c < NUM_CITIES; ++c)
        if (!strcmp(cities[c].name, name)) return c;
    abort();
}

static int next(void)
{
    g_frame = (seq * 2 + 96) % 10800;
    g_scrolling = 0;
    return seq++ & 1;
}

static void send_frame(int bp)
{
    assert(fwrite(pages[bp], sizeof pages[bp], 1, stdout) == 1);
}

static void place(const AstroInfo *a, int analog, int reset)
{
    int bp = next();
#ifdef REFERENCE
    if (analog) draw_analog(pages[bp], a, g_frame);
    else draw_astro(pages[bp], a);
#else
    draw_place_page(pages[bp], a, g_frame, bp, analog, reset);
#endif
    send_frame(bp);
}

static void clock_page(InfoState *st)
{
    int bp = next();
#ifdef REFERENCE
    draw_info(pages[bp], st);
#else
    draw_info_update(pages[bp], st, &history[bp]);
#endif
    send_frame(bp);
}

static void check_info(void)
{
    memset(pages, 0xAA, sizeof pages);
    history[0].dt.year = history[1].dt.year = -1;
    InfoState s = {.dt={2026,12,29,12,15,0}, .weekday=2, .city="SEOUL", .has_rtc=1,
                   .rise=410, .set=1062, .moon_q=983, .illum=2, .alarm_min=-1, .now_min=-1};
    for (int i=0; i<120; ++i) {
        s.dt.second=i%60;
#ifdef FLIPCLOCK_PROFILE
        fc_info_bytes = 0;
#endif
        clock_page(&s);
#ifdef FLIPCLOCK_PROFILE
        if (i==17 || i==60)
            fprintf(stderr, "P2 %02d->%02d writes %u B\n", (i-2)%60, i%60, fc_info_bytes);
#endif
    }
    for (int i=0; i<420; ++i) {
        s.dt.second=i/30;
        s.has_rtc=i<180;
        s.city="PUERTO ESCONDIDO";
        s.mode12=i>=120;
        s.dst_tag=i>=75;
        s.alarm_min=i<23?-1:780;
        s.show_hint=i<50?2:i<100?1:0;
        if (i==145) strcpy(s.l2, "UT WEST");
        if (i==215) s.l2[0]=0;
        if (i==275) s.dt.day++, s.weekday++;
        clock_page(&s);
    }
    for (int i=0; i<1600; ++i) {
        s.dt.second=i%60;
        s.mode12=(i/57)&1;
        s.set_mode=i%101<16;
        s.set_field=(i/3)%5;
        s.moon_q=i/2;
        s.south=(i/73)&1;
        s.illum=(i/4)%101;
        s.sun_state=(i/193)%3;
        s.custom=(i/157)&1;
        s.bar_q=i%19<3?-1:i%1001;
        s.now_min=s.custom?17+i/20:-1;
        s.flash=i%30>=15;
        strcpy(s.l1, i%43<25?"TIMER":"STOPWATCH");
        strcpy(s.r1, i%73<50?"RUNNING":"PAUSED");
        strcpy(s.l2, s.custom?"A ON   B OFF":"");
        clock_page(&s);
    }
}

static void check_globe(void)
{
    palette_globe(pal);
    const s32 utc = dt_to_secs(&(DateTime){2026,12,4,4,8,0});
    AstroInfo a;
    int frame = 0;
    for (int options=0; options<4; ++options) {
        globe_set_options(options & 1, options >> 1);
        for(int city=0; city<NUM_CITIES; ++city) {
            astro_compute(&a, NULL, city, utc, 0);
            for(int ix=0;ix<3;++ix) {
                globe_begin(&a, utc, frame);
                int steps=0;
                while (!globe_step()) { ++steps; assert(steps < 1000); }
                globe_present(pages[0], frame);
                send_frame(0);
                frame+=35;
            }
        }
    }
}

static void check_cards(void)
{
    static _Alignas(4) u8 face[2][FACE_SIZE];
    for (int label=0; label<5; ++label)
        for (int zero=0; zero<2; ++zero)
            for (int val=0; val<100; ++val) {
                for (int i=0;i<2;++i)
                    build_face(face[i],(val+i)%100,label,zero);
                for (int frame=-1;frame<=ANIM_FRAMES;++frame) {
                    draw_card(pages[0], (val&1)?CARD0_X:CARD1_X, face[0], face[1], frame);
                    send_frame(0);
                }
            }
    for (int pos=0;pos<2;++pos)
        for (int x=CARD0_X;x<=CARD1_X;x+=(CARD1_X-CARD0_X))
            for (int d=0;d<10;++d) {
                draw_card_digit(pages[0], x, pos, d);
                send_frame(0);
            }
}

int main(int argc,char **argv)
{
    assert(argc==2);
    init_palette(pal);
    s32 utc=dt_to_secs(&(DateTime){2026,12,29,0,0,0});
    if (!strcmp(argv[1],"info")) check_info();
    else if (!strcmp(argv[1],"globe")) check_globe();
    else if (!strcmp(argv[1],"cards")) check_cards();
    else if (!strcmp(argv[1],"edges")) {
        AstroInfo a;
        for (int i=0;i<1440;++i) {
            astro_compute(&a, &tide, location("PENANG"), utc + i*60, 1);
            a.dst=1;
            a.moon_q=i%1000;
            a.illum=i%101;
            g_alarm_min=1439;
            place(&a,1,!i);
        }
    }
    else if (!strcmp(argv[1],"moon")) {
        int c = location("PUERTO ESCONDIDO");
        g_alarm_min=12*60+13;
        AstroInfo a;
        astro_compute(&a, &tide, c, utc, 1);
        a.dst=1;
        for (int i=0;i<480;++i) {
#ifdef FLIPCLOCK_PROFILE
            fc_astro_bytes=0;
#endif
            place(&a,0,i==0);
#ifdef FLIPCLOCK_PROFILE
            if (i==20) fprintf(stderr,"P4 scrolling writes %u B, scrolling=%d\n",fc_astro_bytes,g_scrolling);
#endif
        }
        for (int k=0;k<3;++k) {
            int city=k==0?c:location(k==1?"SEOUL":"PENANG");
            for (int i=-60;i<=1460;++i) {
                astro_compute(&a,&tide,city,utc+i*60,k&1);
                place(&a,0,0);
            }
        }
    } else if (!strcmp(argv[1],"analog") || !strcmp(argv[1],"places")) {
        int analog=!strcmp(argv[1],"analog");
        AstroInfo a;
        const int times[]={57,58,59,60,61,62,597,598,599,600,601,602,603,59,602,603,665,666,667};
        for (int city=0;city<NUM_CITIES;++city) {
            g_alarm_min=city%3?719:-1;
            for (int j=0;j<(int)(sizeof times/sizeof *times);++j) {
                astro_compute(&a,&tide,city,utc+times[j],city&1);
                place(&a,analog,city==0 && !j);
            }
        }
    } else if (!strcmp(argv[1],"lunar")) {
        s32 mod[] = {-1234123456,-1200,-600,0,600,1250110000};
        AstroInfo a;
        for (int j=0;j<6;++j) for (int i=-10;i<1210;++i) {
            astro_compute(&a, NULL, 0, mod[j]+i,0);
            fwrite(&a.moon_age,sizeof(float),1,stdout);
            fwrite(&a.moon_q,sizeof(int),1,stdout);
            fwrite(&a.illum,sizeof(int),1,stdout);
        }
    } else return 2;
    return 0;
}
