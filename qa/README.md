# FlipClock-GBA v1.0.3 performance and validation

**2026-12-29** · ARM7TDMI · 240 × 160 · Mode 4 · FLASH1M

Version 1.0.3 preserves the RTC protocol, calibration data and Flash record format from v1.0.2. The cartridge header uses revision 3 and the START menu shows 1.0.3. All four views still swap the hidden page at VBlank. Changing views, locations or calendar days invalidates the shared rendering cache. On the stopwatch, the paused indicator takes its half-second phase from hardware timer 2, started before the variable-length Flash scan. That keeps its blink independent of drawing speed.

| Earth | Analog | Flip | Moon and tide |
|---|---|---|---|
| ![Earth](frames/earth.png) | ![Analog](frames/analog.png) | ![Flip](frames/flip.png) | ![Moon and tide](frames/moon.png) |

These screenshots are from the v1.0.3 ROM running with a simulated clock.

![Version 1.0.3 on the START menu](frames/menu.png)

## What changed

| Area | Implementation | Typical work that remains |
|---|---|---|
| P1 Analog | The ROM holds the dial and ticks. Each back page tracks the previous hand spans by scanline. | Rasterize hands, restore their old spans, refresh time, moon and tide bands when their inputs change. |
| P2 Flip | The header, bar, date and astronomy rows have separate per-page checks. | Copy changed aligned words in the bar and any changed text areas. A scrolling city reuses the date area. |
| P3 Earth | The ROM holds 14,505 Q14 depths, row boundaries, coordinates and reciprocals. | Rebuild the selected latitude as needed. Preserve both full and reduced rotation sampling. |
| P4 Moon and tide | Keep the daily tide graph in the shared bitmap, free of the time cursor. Track the previous marker on each page. | Scroll the name window, restore the previous column and update the clock, events and moon when needed. |
| P5 Cards | Pre-render palette-indexed digits, rounded corners, hinges and card background. | Copy aligned digit rows and apply the original flip animation. Stopwatch digits share these assets. |
| P6 Astronomy | Cache illumination and quantized phase in the same ten-minute UTC bucket. | Advance lunar age within the bucket. Recompute illumination when the UTC bucket changes. |

## Isolated CPU measurements

Measured twice with matching results in mGBA 0.10.5 using temporary instrumented builds, Arm GNU Toolchain 14.2.Rel1 and identical release flags. Values are average emulated CPU cycles per operation, rounded to the nearest cycle. See the [full CSV](../tests/cycles/results.csv) and [measurement method](../tests/cycles/README.md). Input, interrupts, waiting for VBlank, RTC access, audio and saving are outside the measured sections. End-to-end frame rate, physical hardware performance and battery life were not measured.

| Operation | v1.0.2 | v1.0.3 | Cycles saved |
|---|---:|---:|---:|
| P1 Analog initialization per page | 932,333 | 748,568 | 19.71% |
| P1 Analog second within a minute | 945,427 | 189,949 | 79.91% |
| P2 Flip information on a second change | 351,051 | 5,665 | 98.39% |
| P3 Full projection | 5,536,735 | 2,529,458 | 54.31% |
| P3 Rotation projection | 1,536,468 | 647,768 | 57.84% |
| P4 Long city name scrolling | 853,192 | 59,715 | 93.00% |
| P4 Minute change with lunar values fixed | 846,777 | 163,099 | 80.74% |
| P5 Two-digit minute card | 435,235 | 38,771 | 91.09% |
| P5 Stopwatch digit | 39,297 | 6,180 | 84.27% |
| P6 Warm astronomy calculation | 11,091 | 3,943 | 64.45% |

The host write counters recorded 2,031.72 bytes on average and a peak of 3,112 bytes for hand-only updates over 12 hours. A full Mode 4 page is 38,400 bytes. These counts exclude initialization, scrolling city names and sidebar refreshes. The flip information area previously copied 12,960 bytes. On alternating pages the progress bar transferred 24 bytes from second 15 to 17 and 424 bytes on the 58 to 00 rollover. A long name in the narrow moon header transferred 1,296 bytes in the test fixture.

## Space used

The comparison uses the same compiler on both source trees. EWRAM includes initialized data and BSS. IWRAM includes code and reserved static working buffers up to the end of the clockram section. The linker keeps stack space separate.

| Bytes | v1.0.2 rebuilt | v1.0.3 | Difference |
|---|---:|---:|---:|
| ROM | 733,396 | 796,672 | +63,276 |
| EWRAM used | 261,248 | 241,336 | −19,912 |
| EWRAM free | 896 | 20,808 | +19,912 |
| IWRAM used before stack | 16,332 | 15,464 | −868 |

The published v1.0.2 ROM is 732,004 bytes. Its SHA-256 is `63656641bdd22b24dd1502e7dabee83e715eb705599777428e9f9147a06282df`. The source reference is [32cc508](https://github.com/bangooh/FlipClock-GBA/commit/32cc508ace29e6e89d1edff0cb216ebe6da1ac19). The v1.0.3 ROM has a separate [SHA-256](../FlipClock-GBA-SHA256.txt).

## Validation

- [60,113 full host buffers](compare.log) matched the original renderer byte for byte. The comparison covers 2,140 flip information updates, 5,043 moon and tide sequences, 11,951 analog and 11,951 moon frames across 629 locations, 1,440 minute positions in 12-hour mode with DST, 7,548 Earth frames and 20,040 card and stopwatch frames. A separate 7,320 lunar samples matched across positive and negative UTC times.
- [The reference checks](reference.log) matched all 43,200 seconds of a twelve-hour dial, 4,096 discontinuous updates and both Earth projections at 181 latitudes. [Host checks](host.log) include 2,632 simulated interruptions to save operations. [Sanitizer checks](sanitize.log) cover the new strip and page rendering paths.
- [mGBA checks](views.log) covered both navigation directions, four existing view saves, a menu round trip, 48 exact RGB comparisons at minute and ten-minute boundaries, and the paused stopwatch. The Earth navigation test allows a small starfield phase difference. Matched-phase Earth rendering is checked exactly on the host.
- [Flash and resume](flash.json), [RTC](rtc.log), [shared cartridge behavior](unified.log) and [save stress](stress.log) passed with temporary test saves. The emulator tests include writable, read-only, stopped and disconnected clocks. No physical cartridge was used.

## Reproduce on Linux

Use a clean v1.0.2 source tree at `../base` and the original ROM at `../release.gba`. Run these commands from the optimized source root. The ARM compiler must be on PATH. Set MGBA_INCLUDE and MGBA_LIB to the matching mGBA 0.10.5 include and library directories.

```sh
sh build.sh
sha256sum -c FlipClock-GBA-SHA256.txt
sh tools/check_host.sh
sh tools/check_reference.sh ../base
python3 -B tools/compare_pages.py ../base
python3 -B tests/cycles/measure.py ../base .
CPPFLAGS=-DFLIP_RTC_MODEL sh tests/mgba/build.sh
rom=FlipClock-GBA-v1.0.3.gba
python3 -B tests/mgba/optimized.py "$rom" ../release.gba
tests_out=$(mktemp -d)
python3 -B tests/mgba/qa.py "$rom" "$tests_out/qa" flash --extended
python3 -B tests/mgba/rtc.py "$rom" "$tests_out/rtc"
python3 -B tests/mgba/unified.py "$rom" "$tests_out/unified"
python3 -B tests/mgba/stress.py "$rom" "$tests_out/stress"
```

The generated headers are included. To regenerate the new graphics and geometry locally, run the following commands.

```sh
python3 tools/gen_analog.py
python3 tools/gen_globe_depth.py
cc -std=c11 -O2 -DHOST_BUILD -Isrc tools/gen_cards.c -o build/gen_cards
build/gen_cards > src/card_data.h
```
