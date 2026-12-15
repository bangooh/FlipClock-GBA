#ifndef FLIPCLOCK_SYNC_H
#define FLIPCLOCK_SYNC_H

/* Run in UTC. Only the user's time-setting action may establish an offset.
 * Keep two 2050-relative timestamps rather than a signed 32-bit delta:
 * the difference between a chip in 2000 and an edit in 2099 exceeds INT32_MAX.
 * These times are both wall times in the same fixed standard zone. */
typedef struct { s32 raw, wall; } ClockCalibration;
enum ClockState { CLOCK_MISSING, CLOCK_SYNC, CLOCK_STALE, CLOCK_READ_ERROR,
                  CLOCK_WRITE_ERROR, CLOCK_RESET };
typedef struct {
    s32 last;
    u32 mark_cs, moved_cs;
    enum ClockState state;
    int saved;
    ClockCalibration cal;
} ClockSync;

static int clock_calibrated(ClockCalibration cal)
{
    return cal.raw != cal.wall;
}

/* 2000-01-01 through 2099-12-31, allowing two days either side for
 * conversion between the displayed city and the home time zone. */
#define RTC_EARLIEST (-1577923200)
#define RTC_END       1577836800
static int clock_convert(ClockCalibration cal, s32 raw, int offset, s32 *utc)
{
    int64_t wall = (int64_t)raw + cal.wall - cal.raw;
    /* A reset/rewind of the chip invalidates the old reference. Never
     * mistake this for elapsed time when resuming a timer or stopwatch. */
    if (clock_calibrated(cal) &&
        (cal.raw < RTC_EARLIEST || cal.raw >= RTC_END || raw < cal.raw ||
         cal.wall < RTC_EARLIEST - 172800 || cal.wall >= RTC_END + 172800))
        return 0;
    if (wall < RTC_EARLIEST - 172800 || wall >= RTC_END + 172800) return 0;
    *utc = (s32)wall - offset * 60;
    return 1;
}

static void clock_anchor(ClockSync *c, s32 utc, u32 now, enum ClockState state)
{
    c->last = utc;
    c->mark_cs = c->moved_cs = now;
    c->state = state;
    c->saved = 0;
    c->cal = (ClockCalibration){0, 0};
}

static const char *clock_message(const ClockSync *c)
{
    switch (c->state) {
    case CLOCK_MISSING: return "NO RTC - LOCAL CLOCK";
    case CLOCK_WRITE_ERROR: return "LOCAL ONLY - NOT SAVED";
    case CLOCK_READ_ERROR: return "RTC READ ERROR";
    case CLOCK_STALE: return "RTC HOLD - LOCAL CLOCK";
    case CLOCK_RESET: return "RTC RESET - SET TIME";
    default:
        if (clock_calibrated(c->cal))
            return c->saved ? "RTC OFFSET SAVED" : "RTC OFFSET ACTIVE";
        return c->saved ? "RTC SAVED" : 0;
    }
}

/* Record an offset only against two consistent, valid physical readings
 * after the chip write. Never build a correction from another correction,
 * from the local timer or from a fabricated date when no RTC is connected. */
static int clock_reference(s32 wall, ClockCalibration *cal)
{
    DateTime a, b;
    if (!rtc_init(&a) || !rtc_get(&b)) return 0;
    s32 first = dt_to_secs(&a), last = dt_to_secs(&b);
    if (last != first && last != first + 1) return 0;
    if (last == wall || last == wall + 1) *cal = (ClockCalibration){0, 0};
    else *cal = (ClockCalibration){last, wall};
    return 1;
}

static void clock_poll(ClockSync *c, s32 *utc, int offset, u32 now)
{
    u32 elapsed = (now - c->mark_cs) / 100u;
    if (!elapsed) return;
    c->mark_cs += elapsed * 100u;
    *utc += (s32)elapsed;
    /* Preserve an edit when the chip could not be read at all. */
    if (c->state == CLOCK_WRITE_ERROR || c->state == CLOCK_RESET) return;
    DateTime raw;
    int missing = c->state == CLOCK_MISSING;
    if (missing) {
        if (now - c->moved_cs < 500u) return;
        c->moved_cs = now;
        if (!rtc_init(&raw)) return;
    } else if (!rtc_get(&raw)) {
        if (now - c->moved_cs >= 300u) c->state = CLOCK_READ_ERROR;
        return;
    }
    s32 sample;
    if (!clock_convert(c->cal, dt_to_secs(&raw), offset, &sample)) {
        if (missing) c->state = CLOCK_RESET;
        else if (now - c->moved_cs >= 300u) c->state = CLOCK_STALE;
        return;
    }
    if (!missing && sample == c->last) {
        if (now - c->moved_cs >= 300u) c->state = CLOCK_STALE;
        return;
    }
    if (missing || sample > *utc + 1) {
        /* Require a second consistent sample for a large forward correction. */
        s32 again;
        if (!rtc_get(&raw) ||
            !clock_convert(c->cal, dt_to_secs(&raw), offset, &again) ||
            (again != sample && again != sample + 1)) return;
        *utc = sample = again;
    } else if (sample < *utc - 1) {
        /* An old chip time must not rewind a clock kept alive by TM3. */
        c->state = CLOCK_STALE;
        return;
    }
    c->state = CLOCK_SYNC;
    c->last = sample;
    c->moved_cs = now;
}
#endif
