/* Headless emulator test: runs the supplied FlipClock-GBA ROM in libmgba with RTC enabled,
 * presses keys on a script and dumps frames as PPM. */
#include <mgba/core/core.h>
#include <mgba/core/config.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/arm/arm.h>
#include <mgba/internal/gba/overrides.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static color_t buf[256 * 160];

static void dump(const char *name)
{
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 240 160 255\n");
    for (int y = 0; y < 160; y++)
        for (int x = 0; x < 240; x++) {
            color_t c = buf[y * 256 + x];
            unsigned char rgb[3];
#ifdef COLOR_16_BIT
            rgb[0] = (c & 31) << 3; rgb[1] = ((c >> 5) & 31) << 3; rgb[2] = ((c >> 10) & 31) << 3;
#else
            rgb[0] = c & 0xff; rgb[1] = (c >> 8) & 0xff; rgb[2] = (c >> 16) & 0xff;
#endif
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

int main(int argc, char **argv)
{
    int rtc = argc > 2 ? atoi(argv[2]) : 1;
    struct mCore *core = mCoreFind(argv[1]);
    core->init(core);
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, buf, 256);
    if (!mCoreLoadFile(core, argv[1])) { puts("load failed"); return 1; }
    core->reset(core);
    if (rtc) {
        struct GBACartridgeOverride ov = {0};
        memcpy(ov.id, "BFCK", 4);
        ov.savetype = SAVEDATA_AUTODETECT;
        ov.hardware = HW_RTC;
        ov.idleLoop = IDLE_LOOP_NONE;
        GBAOverrideApply(core->board, &ov);
        core->reset(core);
        GBAOverrideApply(core->board, &ov);
    }
    /* script: frame -> keys, and frames to dump */
    struct { int frame; int keys; const char *dump; } s[] = {
        {150, 1 << 9, NULL}, {155, 0, NULL},           /* L: earth */
        {230, 0, "s1_globe_kl.ppm"},
        {240, 1 << 3, NULL}, {245, 0, NULL},           /* START: map */
        {290, 0, "s2_map.ppm"},
        {300, 1 << 4, NULL}, {305, 0, NULL},           /* RIGHT: Tokyo */
        {340, 1 << 0, NULL}, {345, 0, NULL},           /* A: choose -> back to earth, spin */
        {395, 0, "t395.ppm"}, {405, 0, "t405.ppm"}, {415, 0, "t415.ppm"}, {425, 0, "t425.ppm"},
        {435, 0, "t435.ppm"}, {445, 0, "t445.ppm"}, {455, 0, "t455.ppm"}, {500, 0, "t500.ppm"},
        {510, 1 << 9, NULL}, {515, 0, NULL}, {550, 0, "back_clock.ppm"},
    };
    int n = sizeof(s) / sizeof(s[0]), idx = 0;
    if (argc > 6) { /* PC sampler: enter map, wait, press RIGHT, sample PC for 15 frames */
        for (int i = 0; i < 100; i++) core->runFrame(core);
        const char *ke = getenv("KEY");
        int key = ke ? atoi(ke) : 0;
        if (!key) { core->setKeys(core, 1 << 3); core->runFrame(core); core->setKeys(core, 0);
                    for (int i = 0; i < 60; i++) core->runFrame(core); key = 1 << 4; }
        core->setKeys(core, key);
        if (getenv("WAIT")) { core->runFrame(core); core->setKeys(core, 0); for (int w = atoi(getenv("WAIT")); w > 0; w--) core->runFrame(core); }
        struct ARMCore *cpu = core->cpu;
        FILE *f = fopen("pcs.txt", "w");
        long steps = getenv("STEPS") ? atol(getenv("STEPS")) : 4000000;
        for (long i = 0; i < steps; i++) {
            core->step(core);
            if (i % 200 == 0) fprintf(f, "%08x %08x\n", cpu->gprs[15], cpu->gprs[14]);
            if (i == 100000) core->setKeys(core, 0);
        }
        fclose(f);
        return 0;
    }
    if (argc > 5) { /* stall probe: enter map, press RIGHT every 30 frames, report gaps */
        unsigned addr = strtoul(argv[4], 0, 16);
        for (int i = 0; i < 100; i++) core->runFrame(core);
        const char *ke = getenv("KEY"); int key = ke ? atoi(ke) : (1 << 3);
        const char *ke2 = getenv("KEY2"); int key2 = ke2 ? atoi(ke2) : (1 << 4);
        core->setKeys(core, key); core->runFrame(core); core->setKeys(core, 0);
        unsigned last = core->busRead32(core, addr); int gap = 0;
        for (int f = 0; f < 400; f++) {
            core->setKeys(core, (f % 30) < 3 && f > 40 ? key2 : 0);
            core->runFrame(core);
            unsigned v = core->busRead32(core, addr);
            if (v == last) gap++; else { if (gap > 1) printf("frame %d: stalled %d frames\n", f, gap + 1); gap = 0; last = v; }
        }
        return 0;
    }
    if (argc > 4) { /* loop-rate probe: addr of dbg_loops in argv[4] */
        unsigned addr = strtoul(argv[4], 0, 16);
        const int ks[] = {0, 1 << 8, 1 << 9, 1 << 3};   /* clock, astro (R), globe (L), map (START) */
        const char *nm[] = {"clock", "astro", "globe", "map"};
        for (int m = 0; m < 4; m++) {
            core->setKeys(core, ks[m]); core->runFrame(core); core->setKeys(core, 0);
            for (int i = 0; i < 60; i++) core->runFrame(core);
            unsigned a0 = core->busRead32(core, addr);
            for (int i = 0; i < 120; i++) core->runFrame(core);
            unsigned a1 = core->busRead32(core, addr);
            printf("%s: %u loops per 120 frames\n", nm[m], a1 - a0);
        }
        return 0;
    }
    if (argc > 3) { /* sequence mode: press SELECT at 200, dump 200..240 */
        for (int fr = 0; fr < 241; fr++) {
            core->setKeys(core, fr == 200 ? (1 << 2) : 0);
            core->runFrame(core);
            if (fr >= 200) { char nm[32]; sprintf(nm, "q%03d.ppm", fr); dump(nm); }
        }
        return 0;
    }
    for (int fr = 0; fr <= 560; fr++) {
        while (idx < n && s[idx].frame == fr) {
            core->setKeys(core, s[idx].keys);
            if (s[idx].dump) { core->runFrame(core); fr++; dump(s[idx].dump); }
            idx++;
        }
        core->runFrame(core);
    }
    core->deinit(core);
    return 0;
}
