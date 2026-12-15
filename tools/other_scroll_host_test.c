/* Render the other scrolling screens on alternating host framebuffers. */
#include "app.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static _Alignas(4) u8 page[2][SCREEN_W*SCREEN_H];
static u16 pal[256];
static InfoState info;
static AstroInfo ai;
static Settings cfg;
static short results[1];
static s32 utc;

enum { FLIP, MOON, OPTIONS, CITIES, SEARCH, SHORT_CLOCK, TIMER_CARDS, N };
static const char *names[]={"flip clock","moon and tide","home options","saved cities","search results","short clock","timer cards"};

static void draw(int mode, u8 *p, int frame)
{
    g_frame=frame&~1; g_scrolling=0;
    switch(mode){
    case FLIP: draw_info(p,&info); break;
    case MOON: draw_astro(p,&ai); break;
    case OPTIONS: ui_draw_menu(p,&cfg,MI_HOME,0); break;
    case CITIES: ui_draw_cities(p,&cfg,0,0,0,0,utc); break;
    case SEARCH: ui_draw_search(p,&cfg,"",results,1,0,0,1,0,0,NULL,0); break;
    case SHORT_CLOCK:{ InfoState a=info; a.city="SEOUL"; draw_info(p,&a); break; }
    case TIMER_CARDS:{ InfoState a=info; a.custom=1;strcpy(a.l1,"TIMER");draw_info(p,&a);break; }
    }
}
int main(void)
{
    init_palette(pal);
    int n=0;
    for(int i=0;i<NUM_CITIES;i++) if(text_width(cities[i].name)>text_width(cities[n].name)) n=i;
    utc=dt_to_secs(&(DateTime){2026,12,4,5,0,0});
    astro_compute(&ai,NULL,n,utc,1);
    ai.dst=1;
    /* An oversized input stresses clipping in the narrow Moon/DST header;
       the settings screens also run against the longest shipped name. */
    City stressed=*ai.city;
    stressed.name="PUERTO ESCONDIDO PUERTO ESCONDIDO";
    ai.city=&stressed;
    g_alarm_min=7*60;
    g_utc_now=utc;
    info=(InfoState){.dt=ai.local,.weekday=weekday(ai.local.year,ai.local.month,ai.local.day),
         .has_rtc=1,.city=cities[n].name,.rise=ai.sun.rise,.set=ai.sun.set,.sun_state=ai.sun.state,.alarm_min=-1,.now_min=-1};
    cfg=(Settings){.n=1,.cur=0,.home=n,.mode12=1};
    cfg.list[0]=results[0]=n;
    for(int mode=0;mode<N;mode++){
        int moving=0;
        for(int f=0;f<420;f+=2){
            memset(page,0,sizeof page);
            draw(mode,page[0],f);moving|=g_scrolling;
            draw(mode,page[1],f+1);
            assert(!memcmp(page[0],page[1],sizeof page[0]));
        }
        if(mode<=OPTIONS) assert(moving);
        if(mode>=SHORT_CLOCK) assert(!moving && !g_info_scroll);
        printf("PASS: %s: 210 paired even/odd frames, %s\n",names[mode],moving?"scrolls":"fits");
    }
}
