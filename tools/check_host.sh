#!/bin/sh
# Linux host regression checks; does not build a GBA ROM.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT HUP INT TERM
sources="src/render.c src/screens.c src/astro.c src/tide.c src/globe.c src/analog.c src/ui.c"
for t in resume_host_test other_scroll_host_test globe_scroll_test analog_host_test; do
    "${CC:-cc}" -std=gnu11 -DHOST_BUILD -O2 -ffunction-sections -fdata-sections \
        -Wl,--gc-sections -Isrc "tools/$t.c" $sources -lm -o "$out/$t"
    "$out/$t"
done
for t in rtc_bus clock_sync journal; do
    "${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Itests "tests/$t.c" -o "$out/$t"
    "$out/$t"
done
