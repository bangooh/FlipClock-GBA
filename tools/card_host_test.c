/* Compare the pre-rendered ROM assets with the v1.0.2 coverage-mask path.
 * Check whole buffers to catch accidental writes outside the digit cell. */
#include <stdio.h>
#include <string.h>
#include "render.h"
#include "font_data.h"

_Alignas(4) static u8 expected[FACE_SIZE], actual[FACE_SIZE];
_Alignas(4) static u8 ref_page[SCREEN_W * SCREEN_H], page[SCREEN_W * SCREEN_H];

static void reference_face(int value, int label, int no_zero)
{
    const int dy = (CARD_H - BIG_H) / 2;
    for (int y = 0; y < CARD_H; ++y) {
        int cy = y < 6 ? 5 - y : y - (CARD_H - 6);
        for (int x = 0; x < CARD_W; ++x) {
            int cx = x < 6 ? 5 - x : x - (CARD_W - 6);
            int cut = cx >= 0 && cy >= 0 && cx * cx + cy * cy > 27;
            expected[y * CARD_W + x] = cut ? PAL_BG : y < CARD_HALF ? RAMP_TOP : RAMP_BOT;
        }
    }
    int digits = no_zero && value < 10 ? 1 : 2;
    int x0 = (CARD_W - digits * BIG_W) / 2;
    for (int i = 0; i < digits; ++i) {
        int d = i == digits - 1 ? value % 10 : value / 10;
        for (int y = 0; y < BIG_H; ++y)
            for (int x = 0; x < BIG_W; ++x)
                expected[(dy + y) * CARD_W + x0 + i * BIG_W + x] += big_digits[d][y * BIG_W + x];
    }
    if (label == AMPM_AM || label == AMPM_PM)
        draw_text(expected, CARD_W, 8, 6, label == AMPM_AM ? "AM" : "PM", RAMP_AMPM);
    if (label == CARD_HOURS || label == CARD_MINUTES) {
        const char *text = label == CARD_HOURS ? "HOURS" : "MINUTES";
        draw_text(expected, CARD_W, (CARD_W - text_width(text)) / 2, dy + BIG_H - 1, text, RAMP_AMPM);
    }
    memset(expected + (CARD_HALF - 1) * CARD_W, PAL_HINGE, 2 * CARD_W);
    for (int y = CARD_HALF - 3; y < CARD_HALF + 3; ++y) {
        memset(expected + y * CARD_W, PAL_BG, 2);
        memset(expected + (y + 1) * CARD_W - 2, PAL_BG, 2);
    }
}

int main(void)
{
    u16 pal[256];
    init_palette(pal);
    for (int label = AMPM_NONE; label <= CARD_MINUTES; ++label)
        for (int hide = 0; hide <= 1; ++hide)
            for (int v = 0; v < 100; ++v) {
                memset(actual, 0xa5, sizeof actual);
                reference_face(v, label, hide);
                build_face(actual, v, label, hide);
                if (memcmp(expected, actual, sizeof actual)) {
                    fprintf(stderr, "face mismatch value=%d label=%d hide_zero=%d\n", v, label, hide);
                    return 1;
                }
            }

    for (int card = 0; card < 2; ++card)
        for (int pos = 0; pos < 2; ++pos)
            for (int d = 0; d < 10; ++d) {
                int x = card ? CARD1_X : CARD0_X;
                int gx = (CARD_W - 2 * BIG_W) / 2 + pos * BIG_W;
                memset(ref_page, 0xa5, sizeof ref_page);
                memset(page, 0xa5, sizeof page);
                reference_face(d * 11, AMPM_NONE, 0);
                for (int y = 0; y < BIG_H; ++y) {
                    int fy = (CARD_H - BIG_H) / 2 + y;
                    memcpy(ref_page + (CARD_Y + fy) * SCREEN_W + x + gx,
                           expected + fy * CARD_W + gx, BIG_W);
                }
                draw_card_digit(page, x, pos, d);
                if (memcmp(ref_page, page, sizeof page)) {
                    fprintf(stderr, "stopwatch mismatch x=%d pos=%d digit=%d\n", x, pos, d);
                    return 1;
                }
            }
    puts("card: 1000 faces and 40 stopwatch writes match the original masks");
    return 0;
}
