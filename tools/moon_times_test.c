/* host check of moon_times(): prints rise / set minutes for a few cities */
#include "astro.h"
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *names[] = {"KUALA LUMPUR", "SEOUL", "LONDON", "NEW YORK", "SYDNEY", "REYKJAVIK"};
    static const int dates[][3] = {{2025, 12, 19}, {2026, 1, 14}, {2026, 8, 6}, {2026, 12, 4}};
    for (int k = 0; k < 4; k++) {               /* Kuala Lumpur reference days */
        DateTime d = {0};
        d.year = dates[k][0]; d.month = dates[k][1]; d.day = dates[k][2]; d.hour = 12;
        int r, s;
        int kl = 0; while (strcmp(cities[kl].name, "KUALA LUMPUR")) kl++;
        moon_times(&cities[kl], &d, 480, &r, &s);
        printf("ref %s %d-%02d-%02d rise %d:%02d set %d:%02d\n", "KUALA LUMPUR", d.year, d.month, d.day,
               r / 60, r % 60, s / 60, s % 60);
    }
    for (int n = 0; n < 6; n++) {
        int ci = -1;
        for (int i = 0; i < NUM_CITIES; i++)
            if (!strcmp(cities[i].name, names[n])) ci = i;
        if (ci < 0) continue;
        for (int day = 1; day <= 6; day++) {
            DateTime d = {0};
            d.year = 2026; d.month = 12; d.day = day; d.hour = 12;
            s32 u = dt_to_secs(&d) - cities[ci].std_off * 60;
            int off = city_offset(&cities[ci], u);
            int r, s;
            moon_times(&cities[ci], &d, off, &r, &s);
            printf("%-13s 12-%02d rise %02d:%02d set %02d:%02d\n", names[n], day,
                   r < 0 ? 99 : r / 60, r < 0 ? 99 : r % 60, s < 0 ? 99 : s / 60, s < 0 ? 99 : s % 60);
        }
    }
    return 0;
}
