/* Linux host integration: run the actual entrypoint, script GBA input/MMIO,
 * restart independent child processes with the same SRAM and a simulated RTC. */
#define _GNU_SOURCE
#define FLIPCLOCK_HOST_TEST
#define main flipclock_entry
#include "../src/main.c"
#undef main
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

enum Scenario { TIMER_START, TIMER_PAUSE, WATCH_START, WATCH_PAUSE, REBOOT, REBOOT_TOGGLE };
static int frame, limit, rtc_present;
static s32 boot_utc;
static enum Scenario scenario;
static void *bus(uintptr_t addr, size_t size)
{
    void *p=mmap((void *)addr,size,PROT_READ|PROT_WRITE,MAP_SHARED|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(p==(void *)addr);
    return p;
}
int host_rtc_read(DateTime *d)
{
    if(!rtc_present) return 0;
    secs_to_dt(boot_utc+540*60+frame/60,d);
    return 1;
}
void host_vblank(void)
{
    if(frame>=limit) _exit(0);
    int keys=0;
    if(scenario==REBOOT_TOGGLE){ if(frame==30) keys=KEY_A; }
    else if(scenario!=REBOOT){
        if(frame==10) keys=KEY_SELECT;
        const int timer=scenario==TIMER_START||scenario==TIMER_PAUSE;
        if(frame==20) keys=timer?KEY_DOWN:KEY_UP;
        if(timer&&frame==30) keys=KEY_DOWN;
        if(frame==40||frame==50) keys=KEY_A;
        if(!timer&&frame==125) keys=KEY_R;
        if(frame==170&&(scenario==TIMER_PAUSE||scenario==WATCH_PAUSE)) keys=KEY_A;
    }
    REG_KEYINPUT=(u16)(0x3ff&~keys);
    REG_TM3CNT_L=frame/60;
    REG_TM2CNT_L=(u16)(65536-16384+(frame%60)*16384/60);
    ++frame;
}
static void run(enum Scenario s, int frames, s32 now, int rtc)
{
    memset((void *)0x04000000,0,4096);
    REG_KEYINPUT=0x3ff;
    scenario=s;limit=frames;boot_utc=now;rtc_present=rtc;frame=0;
    pid_t pid=fork();
    assert(pid>=0);
    if(!pid){flipclock_entry();_exit(2);}
    int code=0;assert(waitpid(pid,&code,0)==pid && WIFEXITED(code)&&WEXITSTATUS(code)==0);
}
int main(void)
{
    bus(0x04000000,4096);bus(0x05000000,4096);bus(0x06000000,0x14000);
    bus(0x08000000,4096);void *save=bus(0x0E000000,32768);
    const s32 utc=dt_to_secs(&(DateTime){2026,12,4,5,0,0});
    int total=0,left=0;
    memset(save,0xff,32768);
    run(TIMER_START,180,utc,1);
    assert(SRAM[S_MAGIC]==SRAM_MAGIC_V7 && SRAM[S_LAST]==LAST_TIMER && SRAM[S_T_STATE]==TS_RUN);
    assert(t_load(utc+105,1,&total,&left)==TS_RUN && total==1500 && left==1395);
    u8 timer_snapshot[32768];
    memcpy(timer_snapshot,save,sizeof timer_snapshot);
    run(REBOOT,4200,utc+105,1);
    assert(!memcmp(timer_snapshot,save,sizeof timer_snapshot));
    run(REBOOT,90,utc+1501,1);
    assert(SRAM[S_T_STATE]==TS_DONE);
    memset(save,0xff,32768);
    run(TIMER_START,180,utc,1);
    run(REBOOT_TOGGLE,70,utc+100,1);
    assert(SRAM[S_T_STATE]==TS_PAUSE && (s32)sram32(S_T_VAL)==1400);
    memset(save,0xff,32768);
    run(TIMER_PAUSE,180,utc,1);
    assert(t_load(utc+10000,1,&total,&left)==TS_PAUSE && left>=1497 && left<=1499);
    assert(t_load(utc+10000,0,&total,&left)==TS_PAUSE && left>=1497 && left<=1499);
    memset(save,0xff,32768);
    run(WATCH_START,180,utc,1);
    assert(SRAM[S_MAGIC]==SRAM_MAGIC_V7 && SRAM[S_LAST]==LAST_SW && SRAM[S_SW_STATE]==SW_RUN);
    assert(SRAM[S_SW_NSPLIT]==1);
    u8 snapshot[32768];
    assert(sram32(S_SW_SPLIT)>=100 && sram32(S_SW_SPLIT)<=140);
    assert(sram32(S_SW_BASE)==0 && (s32)sram32(S_SW_START)==utc);
    memcpy(snapshot,save,sizeof snapshot);
    run(REBOOT,4200,utc+103,1);
    assert(!memcmp(snapshot,save,sizeof snapshot));
    run(REBOOT_TOGGLE,75,utc+200,1);
    assert(SRAM[S_SW_STATE]==SW_PAUSE && sram32(S_SW_BASE)>=20000 && sram32(S_SW_BASE)<20100);
    memcpy(save,snapshot,sizeof snapshot);
    run(REBOOT,75,utc+44*1000*1000,1);
    assert(SRAM[S_SW_STATE]==SW_MAX && sram32(S_SW_BASE)==SW_LIMIT);
    memset(save,0xff,32768);
    run(WATCH_PAUSE,180,utc,1);
    u32 paused=sram32(S_SW_BASE);
    run(REBOOT,180,utc+600,1);
    assert(SRAM[S_SW_STATE]==SW_PAUSE&&sram32(S_SW_BASE)==paused);
    memset(save,0x00,32768);
    run(TIMER_START,4200,utc,0);
    assert(SRAM[S_T_RTC]==0);
    assert(t_load(utc+800,1,&total,&left)==TS_RUN&&left==1500);
    memcpy(snapshot,save,sizeof snapshot);
    run(REBOOT,4200,utc+800,0);
    assert(!memcmp(snapshot,save,sizeof snapshot));
    memset(save,0xff,32768);
    run(WATCH_START,4200,utc,0);
    assert(SRAM[S_SW_RTC]==0 && sram32(S_SW_BASE)==0);
    memcpy(snapshot,save,sizeof snapshot);
    run(REBOOT,4200,utc+500,1);
    assert(!memcmp(snapshot,save,sizeof snapshot));
    /* Legacy timer block (no extension) remains readable. */
    memset(save,0xff,32768);
    SRAM[S_T_MAGIC]=T_MAGIC;SRAM[S_T_STATE]=TS_RUN;
    sram32_set(S_T_TOTAL,1500);sram32_set(S_T_VAL,(u32)(utc+1500));
    assert(t_load(utc+20,1,&total,&left)==TS_RUN&&left==1480);
    assert(t_load(utc+20,0,&total,&left)==TS_RUN&&left==1500);
    puts("PASS: entrypoint; timer run/pause/expiry; stopwatch run/split/pause/max; RTC fallback; legacy SRAM; unchanged SRAM over 70-second running intervals.");
}
