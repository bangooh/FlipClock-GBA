#include <assert.h>
#include <string.h>
static U8 mem[2][65536];
static unsigned selected, id_mock = 0x09c2;
static int remaining = -1, writes, erases, bad_write, mirrored, auto_detect;
static void bank(unsigned n) { assert(n <= 1); selected = mirrored ? 0 : n; }
static unsigned chip_id(void) { return auto_detect && !selected ? 0x1b32 : id_mock; }
static U8 read8(unsigned a) { assert(a < 4096); return mem[selected][a]; }
static int fail(void) { return remaining >= 0 && remaining-- == 0; }
static int program(unsigned a, U8 v) {
    if (fail()) return 0;
    assert(a < 4096 && mem[selected][a] == 255);
    mem[selected][a] = (U8)(v ^ bad_write);
    ++writes;
    return 1;
}
static int erase(void) {
    if (fail()) return 0;
    memset(mem[selected],255,4096);
    ++erases;
    return 1;
}
