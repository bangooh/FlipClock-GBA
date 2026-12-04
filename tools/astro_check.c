#include <stdio.h>
#include <string.h>
#include "astro.h"
int main(void) {
    int dates[][3] = {{2026,12,3},{2026,6,21},{2026,3,20},{2027,1,15}};
    for (int di = 0; di < 4; di++)
    for (int i = 0; i < NUM_CITIES; i++) {
        const City *c = &cities[i];
        DateTime ld = {dates[di][0], dates[di][1], dates[di][2], 12, 0, 0};
        s32 utc = dt_to_secs(&ld) - c->std_off * 60;
        int off = city_offset(c, utc);
        SunTimes st; sun_times(c, &ld, off, &st);
        printf("%s|%04d-%02d-%02d|%d|%d|%d|%d\n", c->name, ld.year, ld.month, ld.day, off, st.state, st.rise, st.set);
    }
    for (int d = 0; d < 60; d += 3) {
        DateTime t = {2026, 11, 1, 0, 0, 0}; s32 u = dt_to_secs(&t) + d * 86400;
        DateTime x; secs_to_dt(u, &x);
        printf("MOON|%04d-%02d-%02d|%.2f\n", x.year, x.month, x.day, moon_age(u, 0));
    }
    /* DST checks */
    const char *names[] = {"NEW YORK","LONDON","SYDNEY","AUCKLAND"};
    int idx[4]; const char *nn[] = {"NEW YORK","LONDON","SYDNEY","AUCKLAND"};
    for (int q = 0; q < 4; q++) for (int i = 0; i < NUM_CITIES; i++) if (!strcmp(cities[i].name, nn[q])) idx[q] = i;
    int tests[][5] = {{2026,3,8,6,59},{2026,3,8,7,1},{2026,11,1,5,59},{2026,11,1,6,1},
                      {2026,3,29,0,59},{2026,3,29,1,1},{2026,10,25,0,59},{2026,10,25,1,1},
                      {2026,4,4,15,59},{2026,4,4,16,1},{2026,10,3,15,59},{2026,10,3,16,1},
                      {2026,4,4,13,59},{2026,4,4,14,1},{2026,9,26,13,59},{2026,9,26,14,1}};
    for (int k = 0; k < 16; k++) {
        DateTime t = {tests[k][0],tests[k][1],tests[k][2],tests[k][3],tests[k][4],0};
        printf("DST|%s|%04d-%02d-%02dT%02d:%02d|%d\n", names[k/4], t.year,t.month,t.day,t.hour,t.minute, city_offset(&cities[idx[k/4]], dt_to_secs(&t)));
    }
    /* round trip */
    for (s32 s = 0; s < 2000000000; s += 98765431) { DateTime d; secs_to_dt(s,&d); if (dt_to_secs(&d)!=s) printf("ROUNDTRIP FAIL %d\n", s); }
    return 0;
}
