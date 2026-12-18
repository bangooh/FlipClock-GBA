#!/bin/sh
# Build the release using the generated headers checked into src/.
set -eu
cd "$(dirname "$0")"
if ! command -v arm-none-eabi-gcc >/dev/null; then
    for d in /Applications/ArmGNUToolchain/*/arm-none-eabi/bin; do
        if [ -x "$d/arm-none-eabi-gcc" ]; then PATH="$d:$PATH"; fi
    done
fi
flags="${EXTRA:-} -mcpu=arm7tdmi -mtune=arm7tdmi -mthumb -mthumb-interwork -O2 -Wall -Wextra -ffreestanding -fno-strict-aliasing -ffunction-sections -fdata-sections -DFLIPCLOCK_FLASH1M"
out=build/release
rom=FlipClock-GBA-v1.0.2.gba
case "${1:-release}" in
    release) ;;
    debug) flags="$flags -DDBG_LOOPS"; out=build/debug; rom=FlipClock-GBA-debug-v1.0.2.gba ;;
    *) echo "usage: $0 [release|debug]" >&2; exit 2 ;;
esac
mkdir -p "$out"
arm-none-eabi-gcc $flags -c src/crt0.s -o "$out/crt0.o"
objs="$out/crt0.o"
for f in main render screens astro tide globe analog ui libc_min flash1m; do
    arm-none-eabi-gcc $flags -c "src/$f.c" -o "$out/$f.o"
    objs="$objs $out/$f.o"
done
arm-none-eabi-gcc -mcpu=arm7tdmi -mthumb -mthumb-interwork -nostartfiles -T gba.ld -Wl,--gc-sections $objs -lm -lc -lgcc -o "$out/flipclock.elf" -Wl,-Map,"$out/flipclock.map"
arm-none-eabi-objcopy -O binary "$out/flipclock.elf" "$rom"
python3 fixheader.py "$rom"
arm-none-eabi-size "$out/flipclock.elf"
