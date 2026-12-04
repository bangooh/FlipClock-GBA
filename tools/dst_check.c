/* host check: UTC offsets of cities near New York around the 2026-27 DST changes */
#include "astro.h"
#include <stdio.h>
#include <string.h>

static s32 utc_of(int y, int mo, int d, int h, int mi)
{
    DateTime t = {0};
    t.year = y; t.month = mo; t.day = d; t.hour = h; t.minute = mi;
    return dt_to_secs(&t);
}

int main(void)
{
    const char *names[] = {"NEW YORK", "BRIDGEPORT", "PHILADELPHIA", "MONTAUK", "PROVIDENCE", "BALTIMORE",
                           "BOSTON", "WASHINGTON D C", "BUFFALO", "PITTSBURGH", "MONTREAL", "TORONTO"};
    /* UTC instants: one minute before / after 02:00 EST on 2026-03-08 and 02:00 EDT on 2026-11-01 */
    s32 t[6] = {utc_of(2026, 3, 8, 6, 59), utc_of(2026, 3, 8, 7, 1), utc_of(2026, 7, 1, 12, 0),
                utc_of(2026, 11, 1, 5, 59), utc_of(2026, 11, 1, 6, 1), utc_of(2027, 3, 14, 7, 1)};
    printf("%-15s 03-08 01:59|03:01  07-01  11-01 01:59|01:01  2027-03-14\n", "");
    for (int n = 0; n < 12; n++) {
        int ci = -1;
        for (int i = 0; i < NUM_CITIES; i++)
            if (!strcmp(cities[i].name, names[n])) ci = i;
        if (ci < 0) { printf("%s missing\n", names[n]); continue; }
        printf("%-15s", names[n]);
        for (int k = 0; k < 6; k++) printf(" %+d", city_offset(&cities[ci], t[k]) / 60);
        printf("\n");
    }
    return 0;
}
