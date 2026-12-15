/* Optional write-capable cartridge model for mGBA 0.10.5. Observe real
 * ARM stores to the GPIO bus. The normal mGBA read path stays intact.
 * No host clock, app RAM or ROM contents are patched. */
#include <mgba/internal/arm/arm.h>
#include <assert.h>
static void (*normal_store)(struct ARMCore *, uint32_t, int16_t, int *);
static int model_write, model_tick, model_trace;
static unsigned tick_frames;
static int unbcd(uint8_t b) {
    assert((b & 15) < 10 && b < 0xa0);
    return (b >> 4) * 10 + (b & 15);
}
static void receive_write(uint8_t *b) {
    struct tm t = {0};
    t.tm_year = 100 + unbcd(b[0]);
    t.tm_mon = unbcd(b[1])-1;
    t.tm_mday = unbcd(b[2]);
    t.tm_hour = unbcd(b[4]&0x3f);
    t.tm_min = unbcd(b[5]);
    t.tm_sec = unbcd(b[6]);
    time_t when = mktime(&t); /* TZ=UTC set by run.c */
    assert(when > 0 && b[3] == t.tm_wday);
    fprintf(stderr, "RTC_WRITE");
    for(int i=0;i<7;i++) fprintf(stderr," %02x",b[i]);
    fprintf(stderr, " epoch=%lld accepted=%d\n",(long long)when,model_write);
    if (model_write) {
        core->rtc.value = (int64_t)when*1000LL;
        tick_frames = 0;
    }
}
static void trace_store(struct ARMCore *cpu, uint32_t a, int16_t v, int *cycles) {
    static uint16_t dir, prev;
    static uint8_t cmd, payload[7];
    static unsigned count;
    normal_store(cpu,a,v,cycles);
    if (a==0x080000c6) dir=v;
    if (a!=0x080000c4) return;
    if ((v&4) && !(prev&4)) {
        cmd = count = 0;
        memset(payload,0,sizeof(payload));
    } else if ((v&4) && (v&1) && !(prev&1)) {
        unsigned bit=(v>>1)&1;
        if (count<8) cmd=(cmd<<1)|bit;
        else if(cmd==0x64 && count<64) {
            assert(dir&2);
            payload[(count-8)/8] |= bit<<(count%8);
        }
        ++count;
    } else if (!(v&4) && (prev&4) && cmd==0x64) {
        assert(count==64);
        receive_write(payload);
    }
    prev=v;
}
static void model_init(void) {
    model_write=getenv("FLIP_RTC_WRITE")!=NULL;
    model_tick=getenv("FLIP_RTC_TICK")!=NULL;
    model_trace=getenv("FLIP_RTC_TRACE")!=NULL;
    if(model_write||model_trace) {
        struct ARMCore *cpu=core->cpu;
        normal_store=cpu->memory.store16;
        assert(normal_store);
        cpu->memory.store16=trace_store;
    }
}
static void model_frame(void) {
    if(model_tick && ++tick_frames==60) {
        core->rtc.value+=1000LL;
        tick_frames=0;
    }
}
