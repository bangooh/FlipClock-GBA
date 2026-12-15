/* Run with cc -std=c11 -O2 -Itests tests/journal.c -o tests/test && tests/test */
#include <stdio.h>
#define FC_TEST
#include "../src/flash1m.c"
static U8 snapshot[2][65536], old[FC_IMAGE_BYTES], now[FC_IMAGE_BYTES];
static void fresh(void) {
    memset(mem,255,sizeof mem);
    id_mock=0x09c2;
    remaining=-1;
    fc_open();
    assert(active == -1 && fc_status == FC_OK && selected == 0);
}
static void alter(unsigned seed) {
    for(unsigned i=0;i<FC_IMAGE_BYTES;i++) fc_image[i]=(U8)((i+seed)%255);
}
static void put(unsigned seed) {
    alter(seed);
    fc_sync();
    assert(fc_status==FC_OK && selected==0);
}
static void restart(const U8 *expect) {
    remaining=-1;
    fc_open();
    assert(selected==0 && fc_status==FC_OK);
    assert(!memcmp(fc_image,expect,sizeof fc_image));
}
static int cut_points(unsigned initial) {
    fresh();
    for(unsigned i=0;i<initial;++i) put(i);
    memcpy(snapshot,mem,sizeof mem);
    memcpy(old,fc_image,sizeof old);
    int start=writes+erases;
    put(initial);
    memcpy(now,fc_image,sizeof now);
    int operations=writes+erases-start;
    for(int n=0;n<=operations;++n) {
        memcpy(mem,snapshot,sizeof mem);
        restart(old);
        remaining=n;
        alter(initial);
        fc_sync();
        assert((fc_status==FC_OK)==(n==operations));
        restart(n==operations?now:old);
        put(initial+1);
        memcpy(now,fc_image,sizeof now);
        restart(now);
        alter(initial);
        memcpy(now,fc_image,sizeof now);
    }
    printf("PASS %d power-cut boundaries after %u prior saves, including a new save after recovery\n", operations+1, initial);
    return operations+1;
}
static void rejected(int status) {
    memcpy(snapshot,mem,sizeof mem);
    int w=writes, e=erases;
    fc_open(); alter(123); fc_sync();
    assert(fc_status==status && selected==0);
    assert(writes==w && erases==e && !memcmp(snapshot,mem,sizeof mem));
}
int main(void) {
    for (int mode=0;mode<3;++mode) {
        fresh();
        id_mock=mode==0 ? 0x09c2 : 0x1362;
        auto_detect=mode==2;
        int w=writes, e=erases;
        fc_open(); fc_sync();
        assert(fc_status==FC_OK && selected==0 && active==-1 && writes==w && erases==e);
        for(int i=0;i<16;++i) put(i);
        memcpy(now,fc_image,sizeof now);
        restart(now);
        assert(newest==16 && erases==e+2);
        auto_detect=0;
    }
    puts("PASS blank 0xff, both 1 Mbit IDs (09c2/1362), simulated 1b32 to 1362 detection, bank reuse");
    int count=cut_points(0)+cut_points(1)+cut_points(7)+cut_points(14)+cut_points(15);
    printf("TOTAL %d write/erase boundaries\n",count);
    fresh();
    for(int i=0;i<500;++i) {
        put(i);
        memcpy(now,fc_image,sizeof now);
        int w=writes,e=erases;
        fc_sync();
        assert(writes==w && erases==e);
        restart(now);
        assert(newest==(unsigned)(i+1));
    }
    puts("PASS 500 saves and restarts, unchanged-state deduplication");
    fresh();
    put(0); memcpy(old,fc_image,sizeof old);
    put(1);
    memcpy(snapshot,mem,sizeof mem);
    for(unsigned i=0;i<RECORD;++i) {
        if(i>=12 && i<15) continue;
        memcpy(mem,snapshot,sizeof mem);
        mem[1][i]^=0x10;
        restart(old);
        put(2);
        memcpy(now,fc_image,sizeof now);
        restart(now);
    }
    puts("PASS 525 single-byte corruptions, fallback, rewrite and restart");
    fresh(); put(1);
    memcpy(old,fc_image,sizeof old);
    bad_write=1; alter(2); fc_sync(); bad_write=0;
    assert(fc_status==FC_WRITE_ERROR);
    fc_open(); assert(!memcmp(fc_image,old,sizeof old));
    puts("PASS failed readback rejected");
    fresh();
    newest=0xfffffffeu; put(5); put(6);
    memcpy(now,fc_image,sizeof now);
    restart(now);
    assert(newest==0 && active==1);
    puts("PASS sequence rollover");
    fresh();
    for(int i=0;i<15;++i) put(i);
    memcpy(snapshot,mem,sizeof mem);
    int w=writes, e=erases;
    mirrored=1; alter(15); fc_sync(); mirrored=0;
    assert(fc_status==FC_WRITE_ERROR && selected==0 && writes==w && erases==e);
    assert(!memcmp(mem,snapshot,sizeof mem));
    alter(14); memcpy(now,fc_image,sizeof now); restart(now);
    puts("PASS aliased bank switch before erase preserves latest commit");
    fresh(); mem[1][12]=0xaa; rejected(FC_FOREIGN);
    fresh(); put(1); mem[0][RECORD+12]=0xaa; rejected(FC_FOREIGN);
    fresh(); put(1); mem[0][RECORD]=0x46; mem[0][RECORD+5]=1; rejected(FC_FOREIGN);
    fresh(); put(1); mem[0][SECTOR-1]=1; rejected(FC_FOREIGN);
    fresh(); memset(mem,0,sizeof mem); rejected(FC_FOREIGN);
    puts("PASS unknown slots, mixed foreign data, false partial header, tail and non-erased zero data protected");
    fresh();
    const unsigned unsupported[]={0,0xffff,0x1cc2,0x1b32,0x3d1f};
    for(unsigned i=0;i<sizeof unsupported/sizeof *unsupported;++i) {
        id_mock=unsupported[i]; rejected(FC_NO_CHIP);
    }
    puts("PASS 5 unsupported chip responses prevented all program/erase operations");
    return 0;
}
