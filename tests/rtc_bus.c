/* Host test. Decode actual GPIO transitions, never the driver's commands. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef int32_t s32;
typedef struct { int year, month, day, hour, minute, second; } DateTime;

static int days_in_month(int y, int m)
{
    static const int lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    assert(m >= 1 && m <= 12);
    return lengths[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}

static int calendar_days(int y, int m, int d)
{
    int days = d - 1;
    for (int i = 2000; i < y; ++i) days += 337 + days_in_month(i, 2);
    for (int i = 1; i < m; ++i) days += days_in_month(y, i);
    return days;
}

static int weekday(int y, int m, int d) { return (calendar_days(y, m, d) + 6) % 7; }
static s32 dt_to_secs(const DateTime *d)
{
    return (calendar_days(d->year, d->month, d->day) - 18263) * 86400 +
           d->hour * 3600 + d->minute * 60 + d->second;
}

#define RTC_BUS_TEST 1
static u16 fake_ime = 1;
#define REG_IME fake_ime

/* The battery-backed registers survive resets of the GBA-side pins. */
static struct {
    u8 status, date[7], output[7], input[7], op;
    unsigned data, dir, ctrl, clocks, samples, waits;
    int absent, drop_writes, bad_reads, writes, reads, resets;
    int transient_power, rollover, locked_status, no_status;
} chip;

static void rtc_ctrl(u16 v)
{
    assert(!fake_ime && v <= 1 && chip.ctrl != v);
    assert(!(chip.data & 4));
    if (v) chip.waits = 0;
    else assert(chip.waits);
    chip.ctrl = v;
}
static void rtc_dir(u16 v) { chip.dir = v; }
static void rtc_wait(void) { ++chip.waits; }

static void command_received(void)
{
    assert(chip.op == 0x60 || chip.op == 0x62 || chip.op == 0x63 ||
           chip.op == 0x64 || chip.op == 0x65);
    if (chip.op == 0x63) {
        chip.output[0] = chip.no_status ? 0xff : chip.status;
        if (chip.transient_power) { chip.output[0] |= 0x80; chip.transient_power = 0; }
    }
    if (chip.op == 0x65) {
        ++chip.reads;
        memcpy(chip.output, chip.date, 7);
        if (chip.bad_reads > 0) {
            --chip.bad_reads;
            chip.output[1] = 0x1a; /* invalid BCD month */
        }
    }
    if (chip.absent) memset(chip.output, 0xff, 7);
}

static void end_transfer(void)
{
    if (!chip.clocks) return;
    unsigned bits = chip.op == 0x60 ? 0 : chip.op < 0x64 ? 8 : 56;
    assert(chip.clocks == 8 + bits);
    assert(chip.samples == ((chip.op & 1) ? bits : 0));
    if (chip.absent) return;
    switch (chip.op) {
    case 0x60:
        ++chip.resets;
        chip.status = 0;
        memcpy(chip.date, (u8[]){0,1,1,0,0,0,0}, 7);
        break;
    case 0x62:
        if (!chip.locked_status) chip.status = (chip.status & 0x80) | (chip.input[0] & 0x6a);
        break;
    case 0x64:
        ++chip.writes;
        assert(chip.status & 0x40);
        if (chip.drop_writes > 0) --chip.drop_writes;
        else if (chip.rollover) {
            assert(!memcmp(chip.input, (u8[]){0x28,0x12,0x31,0,0xa3,0x59,0x59}, 7));
            memcpy(chip.date, (u8[]){0x29,1,1,1,0,0,0}, 7);
            chip.rollover = 0;
        } else memcpy(chip.date, chip.input, 7);
        break;
    }
}

static void rtc_data(u16 v)
{
    unsigned prev = chip.data;
    assert(!fake_ime && chip.ctrl);
    if ((prev | v) & 4) assert(chip.waits);
    chip.waits = 0;
    chip.data = v;
    if (!(prev & 4) && (v & 4)) {
        assert(v & 1);
        chip.clocks = chip.samples = chip.op = 0;
        memset(chip.input, 0, 7);
        return;
    }
    if ((prev & 4) && !(v & 4)) { end_transfer(); return; }
    if (!(v & 4) || (prev & 1) || !(v & 1)) return;
    assert(chip.ctrl && (chip.dir & 5) == 5);
    unsigned i = chip.clocks++;
    assert(i < 64);
    if (i < 8) {
        assert(chip.dir & 2);
        chip.op = (u8)((chip.op << 1) | ((v >> 1) & 1)); /* MSB first */
        if (i == 7) command_received();
    } else if (chip.op & 1) {
        assert(!(chip.dir & 2));
    } else {
        assert(chip.dir & 2);
        chip.input[(i - 8) / 8] |= ((v >> 1) & 1) << (i % 8); /* LSB first */
    }
}

static u16 rtc_sample(void)
{
    assert(chip.ctrl && (chip.data & 5) == 5 && !(chip.dir & 2));
    assert((chip.op & 1) && chip.clocks == 9 + chip.samples);
    unsigned i = chip.samples++;
    return (u16)(5 | (((chip.output[i / 8] >> (i % 8)) & 1) << 1));
}

#include "../src/rtc_bus.h"

static void check_time(const DateTime *d, DateTime expected)
{
    assert(d->year == expected.year && d->month == expected.month && d->day == expected.day);
    assert(d->hour == expected.hour && d->minute == expected.minute && d->second == expected.second);
    assert(!(chip.data & 4));
}

int main(void)
{
    const DateTime first = {2026,12,15,19,42,31}, leap = {2024,2,29,11,59,58};
    const DateTime noon = {2028,1,2,12,0,0}, midnight = {2029,1,1,0,0,0};
    DateTime d;
    chip.status = 0x40;
    memcpy(chip.date, (u8[]){0x26,0x12,0x15,2,0x99,0x42,0x31}, 7);
    assert(rtc_init(&d));
    check_time(&d, first);
    assert(!chip.resets && !chip.writes && fake_ime == 1 && !chip.ctrl);
    chip.transient_power = 1;
    chip.bad_reads = 1;
    assert(rtc_init(&d));
    check_time(&d, first);
    assert(!chip.resets);

    /* A silent failed write must be detected by reading the chip back. */
    int prev = chip.writes;
    chip.drop_writes = 1;
    assert(rtc_set_verified(&leap));
    assert(chip.writes - prev == 2);
    assert(!memcmp(chip.date, (u8[]){0x24,2,0x29,4,0x11,0x59,0x58}, 7));
    chip.data = chip.dir = chip.ctrl = 0;
    assert(rtc_init(&d));
    check_time(&d, leap);

    prev = chip.writes;
    chip.drop_writes = 10;
    assert(!rtc_set_verified(&noon));
    assert(chip.writes - prev >= 2 && chip.writes - prev <= 3);
    assert(rtc_get(&d));
    check_time(&d, leap);
    chip.drop_writes = 0;
    assert(rtc_set_verified(&noon));
    assert(!memcmp(chip.date, (u8[]){0x28,1,2,0,0x92,0,0}, 7));
    chip.date[6] = 0x01;
    assert(rtc_get(&d));
    check_time(&d, (DateTime){2028,1,2,12,0,1});

    chip.bad_reads = 100;
    assert(!rtc_get(&d));
    chip.bad_reads = 0;
    chip.absent = 1;
    assert(!rtc_init(&d));
    assert(!rtc_set_verified(&midnight));
    chip.absent = 0;
    fake_ime = 0;
    /* A manual setting must work after a failed boot probe. */
    assert(rtc_set_verified(&midnight));
    assert(!memcmp(chip.date, (u8[]){0x29,1,1,1,0,0,0}, 7));
    assert(rtc_get(&d));
    check_time(&d, midnight);
    prev = chip.writes;
    assert(!rtc_set_verified(&(DateTime){2025,2,29,0,0,0}));
    assert(!rtc_set_verified(&(DateTime){2025,12,31,24,0,0}));
    assert(chip.writes == prev);
    chip.rollover = 1;
    assert(rtc_set_verified(&(DateTime){2028,12,31,23,59,59}));
    assert(chip.writes == prev + 1 && !chip.rollover);
    assert(rtc_get(&d));
    check_time(&d, midnight);
    chip.status = 0x80;
    assert(rtc_init(&d));
    check_time(&d, (DateTime){2000,1,1,0,0,0});
    assert(chip.resets == 1 && chip.status == 0x40);
    assert(!fake_ime && chip.waits && chip.reads && !chip.ctrl);
    prev = chip.writes;
    chip.status = 0;
    chip.locked_status = 1;
    memcpy(chip.date, (u8[]){0x26,0x12,0x15,2,0x87,0x42,0x31}, 7);
    assert(rtc_init(&d));
    check_time(&d, first);
    assert(!rtc_set_verified(&noon) && chip.writes == prev);
    chip.date[4] = 0x80;
    assert(rtc_init(&d) && d.hour == 12);
    chip.date[4] = 0;
    assert(rtc_init(&d) && d.hour == 0);
    chip.no_status = 1;
    chip.date[4] = 0x23;
    assert(rtc_init(&d) && d.hour == 23);
    chip.bad_reads = 1;
    assert(!rtc_init(&d));
    memset(chip.date, 0, 7);
    assert(!rtc_init(&d));
    puts("PASS read-only 12-hour PM, noon and midnight, missing status, invalid BCD and zero port");
    puts("RTC GPIO PASS: serial order, calendar, PM, write/readback, rollover, retry, cold boot, power flag, IME, disconnect and recovery");
    return 0;
}
