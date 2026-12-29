# ARM cycle comparison

Run `python3 measure.py /path/to/original-v1.0.2 /path/to/P1-P6` with the Arm GNU toolchain on PATH and MGBA_INCLUDE and MGBA_LIB set as for tests/mgba/build.sh. Use a C compiler named `cc`, Python 3, a POSIX shell and compatible libmgba headers and library. The two input directories must each contain the release source tree, including src, build.sh, fixheader.py and gba.ld.

The program copies both source trees to temporary directories and builds instrumented GBA ROMs with the same release flags. The ROMs retain the regular startup and renderer. The benchmark entry point disables interrupts, sets WAITCNT to 0x4317 and uses Mode 4 with BG2 enabled. No save or RTC file is loaded. TM0 runs at the CPU clock and TM1 counts TM0 overflows. The benchmark first checks that the elapsed time between two scanline 160 starts is 280,896 cycles within a tolerance of 100 cycles. The host reads the results from an EWRAM mailbox after the final measurement.

The CSV lists average emulated ARM cycles per operation, including loop and timing overhead. The initial comparison used Arm GNU Toolchain 14.2.Rel1 and mGBA 0.10.5 on Linux. Lower values indicate less CPU time. These are isolated renderer and calculation costs. Actual device timing, frame rate, battery life, view changes and end-to-end input latency require separate testing. Input, RTC traffic, sound, save I/O, VBlank waits and page flips are outside the measured windows.

| Label | Workload |
| --- | --- |
| P1 first two analog pages | Two complete Seoul pages on 2026-12-29 at 12:14:15 and 12:14:16 local time |
| P1 analog seconds | Next 40 ticks, alternating the two VRAM pages. Excludes the minute boundary and any name scrolling |
| P2 exact 15 to 17 seconds | One hidden page advances by two seconds because the other page contains the intervening tick |
| P2 steady seconds | Next 40 alternating page updates with synchronized RTC, short city name and stable labels. Both versions include state comparison |
| P3 full projection | Rebuild the projection for eight different whole-degree latitudes, 34 through 41 north, with initialization warm |
| P3 turning projection | Same latitude changes at the reduced sampling density used during rotation. Shading and presentation are excluded in both projection cases |
| P4 long-name scroll | 40 steps with Puerto Escondido, its real tide data, 10:14 AM in 12-hour mode and an alarm. The city name must scroll |
| P4 minute change | 40 minute changes, Puerto Escondido in 24-hour mode without alarm. The fixture holds the day, tide and lunar data fixed to isolate the header and marker updates |
| P5 minute face | Build each two-digit minute value from 00 through 59 in EWRAM |
| P5 stopwatch digit | Write one digit of the right card to VRAM 60 times, cycling through 0 to 9 |
| P6 cached astro | 40 successive one-second changes in Seoul, all inside the same 10-minute interval with warm day and tide caches |
