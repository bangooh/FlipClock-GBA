/* Exercise the production synchronization policy with controllable samples. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
typedef uint32_t u32;
typedef int32_t s32;
typedef struct { s32 value; } DateTime;
static s32 dt_to_secs(const DateTime *d) { return d->value; }
static int present, calls, inconsistent;
static s32 wall;
static int rtc_get(DateTime *d) {
    ++calls;
    d->value=wall;
    if (inconsistent) wall+=100;
    return present;
}
static int rtc_init(DateTime *d) { return rtc_get(d); }
#include "../src/clock_sync.h"
int main(void) {
    ClockSync c;
    s32 utc=86399;
    const int zone=540;
    wall=utc+zone*60;
    present=1;
    clock_anchor(&c,utc,0,CLOCK_SYNC);
    assert(!clock_message(&c));
    clock_poll(&c,&utc,zone,99);
    assert(utc==86399 && !calls);
    clock_poll(&c,&utc,zone,100);
    assert(utc==86400);
    clock_poll(&c,&utc,zone,360033);
    assert(utc==89999 && c.state==CLOCK_STALE);
    wall=utc+zone*60+1;
    clock_poll(&c,&utc,zone,360100);
    assert(c.state==CLOCK_SYNC && utc==90000);
    present=0;
    clock_poll(&c,&utc,zone,360400);
    assert(c.state==CLOCK_READ_ERROR && utc==90003);
    present=1;
    wall=utc+zone*60-100;
    clock_poll(&c,&utc,zone,360500);
    assert(utc==90004 && c.state==CLOCK_STALE);
    wall=utc+zone*60+500;
    inconsistent=1;
    clock_poll(&c,&utc,zone,360600);
    assert(utc==90005);
    inconsistent=0;
    wall=utc+zone*60+60;
    clock_poll(&c,&utc,zone,360700);
    assert(utc==90065 && c.state==CLOCK_SYNC);
    clock_anchor(&c,utc,0,CLOCK_WRITE_ERROR);
    calls=0;
    clock_poll(&c,&utc,zone,6100);
    assert(utc==90126 && !calls && !strcmp(clock_message(&c),"LOCAL ONLY - NOT SAVED"));
    clock_anchor(&c,utc,0,CLOCK_MISSING);
    clock_poll(&c,&utc,zone,400);
    assert(!calls && utc==90130);
    wall=zone*60+12345;
    clock_poll(&c,&utc,zone,500);
    assert(c.state==CLOCK_SYNC && utc==12345);
    clock_anchor(&c,utc,UINT32_MAX-49,CLOCK_SYNC);
    clock_poll(&c,&utc,zone,50);
    assert(utc==12346);
    puts("PASS clock: midnight, 1 h stale, recovery, read error, backward protection, inconsistent reads, forward sync, failed set, boot retry, counter wrap");
    ClockCalibration ref={0,0};
    present=0;
    assert(!clock_reference(10,&ref));
    present=1; inconsistent=1;
    assert(!clock_reference(10,&ref));
    inconsistent=0; wall=10;
    assert(clock_reference(9,&ref) && !clock_calibrated(ref));
    wall=500;
    assert(clock_reference(100,&ref) && clock_calibrated(ref));
    assert(clock_convert(ref,501,0,&utc) && utc==101);
    assert(clock_convert(ref,500,zone,&utc) && utc==100-zone*60);
    assert(!clock_convert(ref,499,zone,&utc));
    assert(!clock_convert((ClockCalibration){INT32_MIN,INT32_MAX},0,0,&utc));
    assert(clock_convert((ClockCalibration){RTC_EARLIEST,RTC_END-1},RTC_EARLIEST,0,&utc) && utc==RTC_END-1);
    assert(clock_convert((ClockCalibration){RTC_END-1,RTC_EARLIEST},RTC_END-1,0,&utc) && utc==RTC_EARLIEST);
    assert(!clock_convert((ClockCalibration){RTC_EARLIEST,RTC_END-1},0,0,&utc));
    clock_anchor(&c,0,0,CLOCK_MISSING);
    c.cal=ref;
    utc=0; wall=505;
    clock_poll(&c,&utc,0,500);
    assert(c.state==CLOCK_SYNC && utc==105);
    assert(!strcmp(clock_message(&c),"RTC OFFSET ACTIVE"));
    c.saved=1;
    assert(!strcmp(clock_message(&c),"RTC OFFSET SAVED"));
    wall=506;
    clock_poll(&c,&utc,0,600);
    assert(c.state==CLOCK_SYNC && utc==106);
    wall=510;
    clock_poll(&c,&utc,0,700);
    assert(utc==110);
    clock_poll(&c,&utc,0,1000);
    assert(c.state==CLOCK_STALE && utc==113);
    wall=514;
    clock_poll(&c,&utc,0,1100);
    assert(c.state==CLOCK_SYNC && utc==114);
    clock_anchor(&c,0,0,CLOCK_MISSING);
    c.cal=ref; wall=200;
    clock_poll(&c,&utc,0,500);
    assert(c.state==CLOCK_RESET);
    clock_anchor(&c,0,0,CLOCK_SYNC);
    assert(!clock_calibrated(c.cal));
    puts("PASS calibration: stable reads, 100-year span, invalid range, rewind, delayed attachment, repeated polls, recovery, reset, clear");
    return 0;
}
