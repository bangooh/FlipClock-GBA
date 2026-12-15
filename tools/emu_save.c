/* Save persistence test: run 1 picks a city and exits; run 2 reloads the
 * save file and dumps the clock screen. usage: emu_save rom sav run(1|2) out.ppm */
#include <mgba/core/core.h>
#include <mgba/core/config.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/overrides.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static color_t buf[256 * 160];
static void dump(const char *name)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 240 160 255\n");
    for (int i = 0; i < 240 * 160; i++) {
        color_t c = buf[(i / 240) * 256 + i % 240];
        unsigned char rgb[3] = {c & 0xff, (c >> 8) & 0xff, (c >> 16) & 0xff};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}
int main(int argc, char **argv)
{
    struct mCore *core = mCoreFind(argv[1]);
    core->init(core);
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, buf, 256);
    mCoreLoadFile(core, argv[1]);
    mCoreLoadSaveFile(core, argv[2], false);
    core->reset(core);
    int run = atoi(argv[3]);
    for (int fr = 0; fr < 400; fr++) {
        int k = 0;
        if (run == 1) {
            if (fr == 100) k = 1 << 3;        /* START: map */
            if (fr == 150) k = 1 << 4;        /* RIGHT: next zone */
            if (fr == 200) k = 1 << 4;        /* RIGHT */
            if (fr == 250) k = 1 << 0;        /* A: choose */
        }
        core->setKeys(core, k);
        core->runFrame(core);
    }
    printf("Save bank 0:"); for (int i = 0; i < 8; i++) printf(" %02x", core->busRead8(core, 0x0E000000 + i)); printf("\n");
    dump(argv[4]);
    core->deinit(core);
    return 0;
}
