#!/bin/sh
# Compare against a clean extracted copy of v1.0.2 on Linux.
set -eu
base=$(cd "$1" && pwd)
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT HUP INT TERM
flags="-std=gnu11 -DHOST_BUILD -fno-strict-aliasing -O2 -ffunction-sections -fdata-sections"
cc $flags -I"$base/src" -Danalog_face=baseline_face -Dpalette_analog=baseline_palette \
    -c "$base/src/analog.c" -o "$out/old.o"
cc $flags -Isrc -DANALOG_BASELINE -DFLIPCLOCK_PROFILE tools/analog_update_test.c \
    src/analog.c "$out/old.o" -o "$out/hands"
"$out/hands"
for label in original test; do
    src=src
    if [ "$label" = original ]; then src="$base/src"; fi
    cc $flags -I"$src" -Wl,--gc-sections tools/projection_host_test.c -lm -o "$out/disk"
    "$out/disk" "$out/$label.bin"
done
cmp "$out/original.bin" "$out/test.bin"
echo "PASS both Earth projections are byte-identical at all 181 latitudes"
