/* Read cycle counts from the benchmark ROM without instrumenting mGBA. */
#ifdef __linux__
#include <mgba/flags.h>
#endif
#include <mgba/core/core.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
static color_t buffer[256*160];
int main(int argc, char **argv)
{
    if (argc != 3) return 1;
    struct mCore *core = mCoreFind(argv[1]);
    if (!core || !core->init(core)) return 2;
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, buffer, 256);
    if (!mCoreLoadFile(core, argv[1])) return 3;
    core->reset(core);
    uint32_t addr = strtoul(argv[2], NULL, 16);
    for (int f = 0; f < 2048; ++f) {
        core->runFrame(core);
        if (core->busRead32(core, addr) != 0xF17C0102u) continue;
        printf("BENCH");
        for (int i = 1; i <= 22; ++i) printf(" %" PRIu32, core->busRead32(core, addr + 4*i));
        putchar('\n');
        core->deinit(core);
        return 0;
    }
    fprintf(stderr, "No benchmark completion after 2048 frames\n");
    for (int i = 0; i <= 22; ++i) fprintf(stderr, " %" PRIu32, core->busRead32(core, addr + 4*i));
    core->deinit(core);
    return 4;
}
