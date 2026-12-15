/* Scripted UI test: emu_ui rom save script
 * script lines: "wait N" | "key NAME [frames]" | "dump FILE"  (keys: A B SEL START R L U D RT LT) */
#include <mgba/core/core.h>
#include <mgba/core/config.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/overrides.h>
#include <mgba/internal/arm/arm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static color_t buf[256 * 160];
static struct mCore *core;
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
static void run(int n, int keys) { while (n--) { core->setKeys(core, keys); core->runFrame(core); } }
static int keybit(const char *k)
{
    static const char *nm[] = {"A", "B", "SEL", "START", "RT", "LT", "U", "D", "R", "L"};
    for (int i = 0; i < 10; i++) if (!strcmp(k, nm[i])) return 1 << i;
    return 0;
}
int main(int argc, char **argv)
{
    core = mCoreFind(argv[1]);
    core->init(core);
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, buf, 256);
    mCoreLoadFile(core, argv[1]);
    struct GBACartridgeOverride ov = {0};
    memcpy(ov.id, "BFCK", 4);
    ov.savetype = SAVEDATA_FLASH1M; ov.hardware = HW_RTC; ov.idleLoop = IDLE_LOOP_NONE;
    GBAOverrideApply(core->board, &ov);
    mCoreLoadSaveFile(core, argv[2], false);
    core->reset(core);
    GBAOverrideApply(core->board, &ov);
    FILE *f = fopen(argv[3], "r");
    char a[64], b[64];
    int n;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        int k = sscanf(line, "%63s %63s %d", a, b, &n);
        if (k < 1 || a[0] == '#') continue;
        if (!strcmp(a, "wait")) run(atoi(b), 0);
        else if (!strcmp(a, "key")) { run(k == 3 ? n : 2, keybit(b)); run(3, 0); }
        else if (!strcmp(a, "dump")) dump(b);
        else if (!strcmp(a, "prof")) {
            /* sample the PC every ~1000 cycles for N frames */
            FILE *o = fopen("prof.txt", "w");
            int frames = atoi(b);
            for (int f2 = 0; f2 < frames; f2++) {
                core->setKeys(core, 0);
                for (int i = 0; i < 280; i++) {
                    for (int k = 0; k < 250; k++) core->step(core);
                    fprintf(o, "%x %x\n", ((struct ARMCore *)core->cpu)->gprs[15], ((struct ARMCore *)core->cpu)->gprs[14]);
                }
            }
            fclose(o);
        }
        else if (!strcmp(a, "peek")) printf("PEEK %s = %u\n", b, core->busRead32(core, (uint32_t)strtoul(b, 0, 16)));
        else if (!strcmp(a, "sleep")) { for (int i = 0; i < atoi(b) * 10; i++) { usleep(100000); run(6, 0); } }
    }
    core->deinit(core);
    return 0;
}
