/* FlipClock 1 Mbit flash backend. One 4 KiB sector per bank, seven slots
 * per sector. The latest verified record stays in the opposite bank.
 * Little-endian fields. Program the commit byte last. */
#include "flash1m.h"
#include <stddef.h>

typedef uint8_t U8;
typedef uint32_t U32;
enum { SECTOR = 4096, RECORD = 528, SLOTS = SECTOR / RECORD,
       MAGIC = 0x31524346u, COMMIT = 0x5a };
typedef struct {
    U32 magic, sequence, crc;
    U8 reserved[3], committed;
    U8 data[FC_IMAGE_BYTES];
} Record;
_Static_assert(sizeof(Record) == RECORD && offsetof(Record, committed) == 15, "record layout");
#ifdef FC_TEST
#define FAST
#include "test_flash_io.h"
#else
#define FAST __attribute__((section(".clockram"), aligned(4)))
#define IO __attribute__((section(".iwram.flashio"),target("arm"),long_call,noinline))
#define PORT ((volatile U8 *)0x0e000000)
#define IME (*(volatile uint16_t *)0x04000208)
#define COMMAND(c) do { PORT[0x5555] = 0xaa; PORT[0x2aaa] = 0x55; PORT[0x5555] = (c); } while (0)
__attribute__((used, section(".saveid"), aligned(4)))
static const char flash_tag[] = "FLASH1M_V103";

static IO void settle(void)
{
    for (volatile unsigned i = 0; i < 300; ++i) __asm__ volatile ("nop");
}
static IO void bank(unsigned n)
{
    unsigned old = IME; IME = 0;
    COMMAND(0xb0); PORT[0] = (U8)n;
    IME = old;
}
static IO unsigned chip_id(void)
{
    unsigned old = IME; IME = 0;
    COMMAND(0x90); settle();
    unsigned id = PORT[0];
    id |= (unsigned)PORT[1] << 8;
    COMMAND(0xf0); settle();
    IME = old;
    return id;
}
static IO U8 read8(unsigned a) { return PORT[a]; }
static IO int poll(unsigned a, U8 v, unsigned budget)
{
    do {
        if (PORT[a] == v && PORT[a] == v) return 1;
    } while (--budget);
    COMMAND(0xf0);
    settle();
    return 0;
}
static IO int program(unsigned a, U8 v)
{
    unsigned old = IME; IME = 0;
    COMMAND(0xa0); PORT[a] = v;
    /* VBlank runs from Game Pak ROM. Keep the byte program and readback
       together in IWRAM, restoring IRQs between bytes. */
    int ok = poll(a, v, 50000);
    IME = old;
    return ok;
}
static IO int erase(void)
{
    unsigned old = IME; IME = 0;
    COMMAND(0x80);
    PORT[0x5555] = 0xaa; PORT[0x2aaa] = 0x55; PORT[0] = 0x30;
    IME = old;
    return poll(0, 0xff, 2000000);
}
#endif

U8 fc_image[FC_IMAGE_BYTES] FAST;
static U8 previous[FC_IMAGE_BYTES] FAST;
static Record scratch FAST;
static unsigned next_slot[2];
static U32 newest;
static int active;
int fc_status;

static U32 checksum(const Record *r)
{
    U32 c = ~0u;
    const U8 *p = (const U8 *)r;
    for (unsigned i = 0; i < RECORD; ++i) {
        if (i >= 8 && i < 16) continue;
        c ^= p[i];
        for (unsigned k = 0; k < 8; ++k) c = (c >> 1) ^ ((0u - (c & 1)) & 0xedb88320u);
    }
    return ~c;
}
static int blank(unsigned base, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) if (read8(base + i) != 0xff) return 0;
    return 1;
}
static U32 read_word(unsigned base)
{
    U32 value = 0;
    for (unsigned k = 0; k < 4; ++k) value |= (U32)read8(base + k) << (8 * k);
    return value;
}
static int load_slot(unsigned base, int check_damaged_magic)
{
    U8 *p = (U8 *)&scratch;
    if (read8(base + 15) != COMMIT) return 0;
    for (unsigned i = 0; i < RECORD; ++i) p[i] = read8(base + i);
    /* A CRC match with the magic restored establishes ownership, but the
       damaged slot must never be selected for loading. */
    if (check_damaged_magic) scratch.magic = MAGIC;
    return scratch.magic == MAGIC && scratch.committed == COMMIT &&
           scratch.crc == checksum(&scratch);
}
static void scan(int b)
{
    bank(b);
    next_slot[b] = 0;
    for (unsigned i = 0; i < SLOTS; ++i) {
        unsigned base = i * RECORD;
        if (blank(base, RECORD)) continue;
        next_slot[b] = i + 1;
        /* A complete header also identifies an interrupted first write. */
        U32 id = read_word(base);
        /* A power cut during the first three program cycles leaves only
           a prefix of FCR1. Skip that slot rather than disabling future saves. */
        if (id != MAGIC) {
            /* A known record elsewhere does not authorize erasing this slot. */
            int prefix = id == 0xffffff46u || id == 0xffff4346u || id == 0xff524346u;
            if (!(prefix && blank(base + 4, RECORD - 4)) && !load_slot(base, 1))
                fc_status = FC_FOREIGN;
            continue;
        }
        if (!load_slot(base, 0)) continue;
        if (active < 0 || (int32_t)(scratch.sequence - newest) > 0) {
            active = b;
            newest = scratch.sequence;
            for (unsigned k = 0; k < FC_IMAGE_BYTES; ++k) fc_image[k] = scratch.data[k];
        }
    }
    if (!blank(SLOTS * RECORD, SECTOR - SLOTS * RECORD)) fc_status = FC_FOREIGN;
}

void fc_open(void)
{
    fc_status = FC_OK;
    active = -1;
    newest = 0;
    for (unsigned i = 0; i < FC_IMAGE_BYTES; ++i) fc_image[i] = previous[i] = 0xff;
    unsigned id = chip_id();
    if (id == 0x1b32) { /* emulator auto-detection initially reports 64 KiB */
        bank(1);
        id = chip_id();
        bank(0);
    }
    if (id != 0x09c2 && id != 0x1362) { fc_status = FC_NO_CHIP; return; }
    scan(0);
    scan(1);
    bank(0);
    for (unsigned i = 0; i < FC_IMAGE_BYTES; ++i) previous[i] = fc_image[i];
}

static int append(int b)
{
    bank(b);
    if (next_slot[b] >= SLOTS) {
        /* A failed bank switch or a mirrored save window could otherwise
           erase the newest commit before the replacement exists. */
        if (b == active) return 0;
        if (active >= 0)
            for (unsigned i = 0; i < SLOTS; ++i)
                if (read8(i * RECORD + 15) == COMMIT &&
                    read_word(i * RECORD + 4) == newest) return 0;
        if (!erase() || !blank(0, SECTOR)) return 0;
        next_slot[b] = 0;
    }
    unsigned base = next_slot[b] * RECORD;
    if (!blank(base, RECORD)) return 0;
    scratch.magic = MAGIC;
    scratch.sequence = newest + 1;
    scratch.committed = 0xff;
    for (unsigned i = 0; i < 3; ++i) scratch.reserved[i] = 0xff;
    for (unsigned i = 0; i < FC_IMAGE_BYTES; ++i) scratch.data[i] = fc_image[i];
    scratch.crc = checksum(&scratch);
    const U8 *p = (const U8 *)&scratch;
    for (unsigned i = 0; i < RECORD; ++i)
        if (p[i] != 0xff && !program(base + i, p[i])) return 0;
    for (unsigned i = 0; i < RECORD; ++i)
        if (read8(base + i) != p[i]) return 0;
    if (!program(base + 15, COMMIT) || !load_slot(base, 0) || scratch.sequence != newest + 1)
        return 0;
    for (unsigned i = 0; i < FC_IMAGE_BYTES; ++i)
        if (scratch.data[i] != fc_image[i]) return 0;
    ++next_slot[b];
    active = b;
    newest = scratch.sequence;
    for (unsigned i = 0; i < FC_IMAGE_BYTES; ++i) previous[i] = fc_image[i];
    return 1;
}
void fc_sync(void)
{
    if (fc_status != FC_OK) return;
    for (unsigned i = 0; i < FC_IMAGE_BYTES; ++i) {
        if (fc_image[i] == previous[i]) continue;
        if (!append(active == 0 ? 1 : 0)) fc_status = FC_WRITE_ERROR;
        bank(0);
        break;
    }
}
