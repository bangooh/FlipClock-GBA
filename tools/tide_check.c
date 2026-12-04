#include <stdio.h>
#include <string.h>
#include "astro.h"
int main(void) {
    static Tide t;
    for (int i = 0; i < NUM_CITIES; i++) {
        const City *c = &cities[i];
        if (c->gauge < 0) continue;
        DateTime ld = {2026, 12, 3, 0, 0, 0};
        s32 utc0 = dt_to_secs(&ld) - c->std_off * 60;
        int off = city_offset(c, utc0 + 43200);
        DateTime noon = ld; noon.hour = 12;
        tide_day(c, &ld, off, dt_to_secs(&noon) - off * 60, &t);
        printf("%s|%d|%d", c->name, off, gauges[c->gauge].z0);
        for (int k = 0; k < TIDE_SAMPLES; k += 15) printf("|%d", t.h[k]);
        printf("|EXT");
        for (int k = 0; k < t.n_ext; k++) printf("|%c%d:%d", t.ext_high[k] ? 'H' : 'L', t.ext_min[k], t.ext_h[k]);
        printf("\n");
    }
    return 0;
}
