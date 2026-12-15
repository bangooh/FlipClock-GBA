#ifndef FLIPCLOCK_RTC_BUS_H
#define FLIPCLOCK_RTC_BUS_H
/* S-3511 compatible Game Pak GPIO. Keep the entire bus transaction in
 * IWRAM, including data buffers on the stack. No ROM opcode fetch or IRQ
 * handler should interleave with serial pin changes. */
#ifdef RTC_BUS_TEST
#define RTC_CODE
#else
#define RTC_CODE IWRAM_CODE
#define rtc_ctrl(v) (*(vu16 *)0x080000C8 = (v))
#define rtc_dir(v)  (*(vu16 *)0x080000C6 = (v))
#define rtc_data(v) (*(vu16 *)0x080000C4 = (v))
#define rtc_sample() (*(vu16 *)0x080000C4)
/* At least 18 ARM cycles (>1 us) per phase even at the fastest wait state. */
#define rtc_wait() __asm__ volatile (".rept 18\n\tnop\n\t.endr" ::: "memory")
#endif

enum { RTC_CLK = 1, RTC_IO = 2, RTC_CS = 4,
       CMD_RESET = 0x60, CMD_STATUS = 0x62, CMD_DATETIME = 0x64,
       RTC_RD = 1, STATUS_24H = 0x40, STATUS_POWER = 0x80 };

static RTC_CODE void rtc_transfer(u8 cmd, u8 *data, int count)
{
    u16 ime = REG_IME;
    REG_IME = 0;
    rtc_ctrl(1);
    rtc_dir(RTC_CLK | RTC_IO | RTC_CS);
    rtc_data(RTC_CLK);
    rtc_wait();
    rtc_data(RTC_CLK | RTC_CS);
    rtc_wait();
    /* Commands are MSB-first. Payload bytes are LSB-first. */
    for (int i = 7; i >= 0; --i) {
        u16 pins = RTC_CS | (((cmd >> i) & 1) << 1);
        rtc_data(pins);
        rtc_wait();
        rtc_data(pins | RTC_CLK);
        rtc_wait();
    }
    if (cmd & RTC_RD) rtc_dir(RTC_CLK | RTC_CS);
    for (int i = 0; i < count; ++i) {
        u8 value = (cmd & RTC_RD) ? 0 : data[i];
        for (int j = 0; j < 8; ++j) {
            u16 pins = RTC_CS;
            if (!(cmd & RTC_RD)) pins |= ((value >> j) & 1) << 1;
            rtc_data(pins);
            rtc_wait();
            rtc_data(pins | RTC_CLK);
            rtc_wait();
            if (cmd & RTC_RD) value |= ((rtc_sample() & RTC_IO) >> 1) << j;
        }
        if (cmd & RTC_RD) data[i] = value;
    }
    rtc_data(RTC_CLK);
    rtc_wait();
    rtc_ctrl(0);
    REG_IME = ime;
}

static int bcd2bin(u8 b) { return (b >> 4) * 10 + (b & 15); }
static u8 bin2bcd(int v) { return (u8)(((v / 10) << 4) | (v % 10)); }

static int valid_dt(const DateTime *d)
{
    return d->year >= 2000 && d->year <= 2099 &&
           d->month >= 1 && d->month <= 12 && d->day >= 1 &&
           d->day <= days_in_month(d->year, d->month) &&
           (unsigned)d->hour < 24 && (unsigned)d->minute < 60 && (unsigned)d->second < 60;
}

static int rtc_get(DateTime *out)
{
#ifdef FLIPCLOCK_HOST_TEST
    extern int host_rtc_read(DateTime *);
    return host_rtc_read(out);
#else
    u8 b[7];
    rtc_transfer(CMD_DATETIME | RTC_RD, b, 7);
    u8 pm = b[4] & 0x80;
    b[4] &= 0x7f;
    for (int i = 0; i < 7; ++i)
        if ((b[i] & 15) > 9 || b[i] > 0x99) return 0;
    if (b[3] > 6) return 0;
    DateTime d = {2000 + bcd2bin(b[0]), bcd2bin(b[1]), bcd2bin(b[2]),
                  bcd2bin(b[4]), bcd2bin(b[5]), bcd2bin(b[6])};
    /* A device may export a read-only 12-hour S-3511 clock. Its PM
       register holds 00..11. Never add 12 to a 24-hour PM value. */
    if (pm && d.hour < 12) d.hour += 12;
    if (!valid_dt(&d)) return 0;
    *out = d;
    return 1;
#endif
}

static int rtc_prepare(void)
{
#ifdef FLIPCLOCK_HOST_TEST
    return 1; /* Host reads come from host_rtc_read, independent of GPIO. */
#else
    u8 status;
    rtc_transfer(CMD_STATUS | RTC_RD, &status, 1);
    if (status == 0xff) return 0;
    if (status & STATUS_POWER) {
        /* A single corrupt read must never reset a running chip. */
        u8 check;
        rtc_transfer(CMD_STATUS | RTC_RD, &check, 1);
        if (check != status) return 0;
        rtc_transfer(CMD_RESET, 0, 0);
        status = 0;
    }
    if (!(status & STATUS_24H)) {
        status |= STATUS_24H;
        rtc_transfer(CMD_STATUS, &status, 1);
        rtc_transfer(CMD_STATUS | RTC_RD, &status, 1);
    }
    return (status & (STATUS_POWER | STATUS_24H)) == STATUS_24H;
#endif
}

static int rtc_init(DateTime *out)
{
    int prepared = 0;
    for (int i = 0; i < 3; ++i) {
        if (!rtc_prepare()) continue;
        prepared = 1;
        if (rtc_get(out)) return 1;
    }
    /* Time can be readable even when the status register is absent or
       refuses 24-hour mode. This path never authorizes a hardware write.
       An empty GPIO port fails the BCD/calendar checks. */
    if (!prepared) {
        DateTime a, b;
        if (rtc_get(&a) && rtc_get(&b)) {
            s32 t = dt_to_secs(&a), u = dt_to_secs(&b);
            if (u == t || u == t + 1) {
                *out = b;
                return 1;
            }
        }
    }
    return 0;
}

/* Re-probe even if boot detection failed. Only report a match after the
 * chip has returned the entire date and time, allowing a second rollover. */
static int rtc_set_verified(const DateTime *d)
{
    if (!valid_dt(d)) return 0;
    u8 b[7] = {bin2bcd(d->year - 2000), bin2bcd(d->month), bin2bcd(d->day),
               (u8)weekday(d->year, d->month, d->day),
               (u8)(bin2bcd(d->hour) | (d->hour >= 12 ? 0x80 : 0)),
               bin2bcd(d->minute), bin2bcd(d->second)};
    for (int i = 0; i < 2; ++i) {
        if (!rtc_prepare()) continue;
        rtc_transfer(CMD_DATETIME, b, 7);
        DateTime check;
        if (rtc_get(&check)) {
            s32 target = dt_to_secs(d), actual = dt_to_secs(&check);
            if (actual == target || actual == target + 1) return 1;
        }
    }
    return 0;
}
#endif
