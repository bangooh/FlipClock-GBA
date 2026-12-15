/* Documentation previews from the original renderers, using fixed demo data.
 * cc -DHOST_BUILD -O2 -ffunction-sections -Wl,--gc-sections -Isrc tools/doc_previews.c src/{render,screens,astro,tide,globe,ui}.c -lm -o doc_previews
 */
#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u8 page[SCREEN_W*SCREEN_H], face[2][FACE_SIZE];
static u16 pal[256];
static Tide tide;
static int find(const char *n) {
    for(int i=0;i<NUM_CITIES;i++) if(!strcmp(cities[i].name,n)) return i;
    fprintf(stderr,"Unknown city: %s\n",n); exit(2);
}
static void save(const char *path) {
    FILE *p=fopen(path,"wb");
    if(!p) exit(3);
    fprintf(p,"P6 %d %d 255\n",SCREEN_W,SCREEN_H);
    for(int i=0;i<SCREEN_W*SCREEN_H;i++){
        u16 c=pal[page[i]];
        fputc((c&31)*255/31,p); fputc(((c>>5)&31)*255/31,p); fputc(((c>>10)&31)*255/31,p);
    }
    fclose(p);
}
static void cards(int h,int m) {
    init_palette(pal);
    clear_page(page);
    build_face(face[0],h,AMPM_NONE,0); build_face(face[1],m,AMPM_NONE,0);
    draw_card(page,CARD0_X,face[0],face[0],-1); draw_card(page,CARD1_X,face[1],face[1],-1);
}
int main(void) {
    const int home=find(DEFAULT_CITY_NAME);
    const s32 utc=dt_to_secs(&(DateTime){2026,12,4,4,8,31});
    AstroInfo a;
    astro_compute(&a,&tide,home,utc,0);
    InfoState st={0};
    st.dt=a.local; st.has_rtc=1; st.weekday=weekday(a.local.year,a.local.month,a.local.day);
    st.city=a.city->name; st.rise=a.sun.rise; st.set=a.sun.set; st.sun_state=a.sun.state;
    st.illum=a.illum; st.moon_q=a.moon_q; st.alarm_min=-1; st.now_min=-1; st.bar_q=-1;
    cards(st.dt.hour,st.dt.minute); draw_info(page,&st); save("clock.ppm");
    init_palette(pal); palette_globe(pal); clear_page(page); globe_set_options(0,0);
    globe_begin(&a,utc,0); while(!globe_step()){}
    globe_begin(&a,utc,100000); while(!globe_step()){}
    globe_begin(&a,utc+60,200000); while(!globe_step()){}
    globe_present(page, 0); save("globe.ppm");
    init_palette(pal); clear_page(page);
    astro_compute(&a,&tide,find("SAINT MALO"),utc,0);
    draw_astro(page,&a); save("moon-tide.ppm");

    cards(7,0); st.custom=1; st.set_mode=1; st.set_field=3; st.alarm_min=420; st.r1_ramp=RAMP_ACCENT;
    strcpy(st.l1,"SET ALARM"); strcpy(st.r1,"ALARM ON"); strcpy(st.l2,"START ON/OFF   B CLOSE   A SAVE");
    draw_info(page,&st); save("alarm.ppm");

    init_palette(pal); palette_timer(pal); clear_page(page);
    ui_draw_timer_ring(page,18*60+42,25*60,0,0,0,0,&st.dt,0,"ENDS 13:27"); save("timer.ppm");

    cards(32,48); st.custom=1; st.set_mode=0; st.alarm_min=-1; st.now_min=st.dt.hour*60+st.dt.minute;
    st.r1_ramp=0; st.flash=1; st.bar_q=540;
    strcpy(st.l1,"STOPWATCH"); strcpy(st.r1,"SPLIT 1  0:18.14"); strcpy(st.l2,"R SPLIT   B RESET   A PAUSE");
    draw_info(page,&st); save("stopwatch.ppm");

    init_palette(pal); clear_page(page);
    Settings cfg={.n=1,.cur=0,.home=home,.rtc_off=540}; cfg.list[0]=(short)home;
    ui_draw_menu(page,&cfg,MI_HOME,0); save("options.ppm");
    return 0;
}
