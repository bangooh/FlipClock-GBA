#!/bin/sh
# Build FlipClock-GBA.gba (needs arm-none-eabi-gcc + newlib, python3 + Pillow, gbafix)
set -e
cd "$(dirname "$0")"
GBAFIX=${GBAFIX:-gbafix}
CFLAGS="$EXTRA -mcpu=arm7tdmi -mtune=arm7tdmi -mthumb -mthumb-interwork -O2 -Wall -Wextra \
 -ffreestanding -fno-strict-aliasing -ffunction-sections -fdata-sections"
mkdir -p build
python3 tools/gen_font.py src/font_data.h
[ -f src/map_data.h ] || python3 tools/gen_map.py data/ne_50m_land.geojson src/map_data.h
OBJS=""
arm-none-eabi-gcc $CFLAGS -c src/crt0.s -o build/crt0.o
for f in main render screens astro tide globe ui libc_min; do
    arm-none-eabi-gcc $CFLAGS -c src/$f.c -o build/$f.o
    OBJS="$OBJS build/$f.o"
done
arm-none-eabi-gcc -mthumb-interwork -nostartfiles -T gba.ld -Wl,--gc-sections \
    build/crt0.o $OBJS -lm -lc -lgcc -o build/flipclock.elf -Wl,-Map,build/flipclock.map
arm-none-eabi-objcopy -O binary build/flipclock.elf FlipClock-GBA.gba
$GBAFIX FlipClock-GBA.gba -tFLIPCLOCK -cBFCK -m01 -r0
ls -l FlipClock-GBA.gba
