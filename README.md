# FlipClock-GBA

I made FlipClock-GBA because I wanted to use my Game Boy Advance in everyday life, even when I wasn't playing games. It turns the GBA into a desk clock, with a world clock, an alarm, a countdown timer, and a stopwatch.

The ROM uses the cartridge's real-time clock (RTC). It covers 629 cities and places, with local time, sunrise and sunset, lunar information, and tide predictions or estimates for coastal locations. A new save starts in **Seoul (UTC+9)**. Existing saves keep their selected city and home time zone.

[Download FlipClock-GBA.gba](https://github.com/bangooh/FlipClock-GBA/releases/download/v1.0.0/FlipClock-GBA.gba) · [Release notes](https://github.com/bangooh/FlipClock-GBA/releases/tag/v1.0.0) · [English user guide (PDF)](docs/FlipClock-GBA-User-Guide.pdf)

## Getting started

1. Copy `FlipClock-GBA.gba` to your flash cartridge's SD card. Enable `GAME RTC` if the cartridge offers it.
2. The ROM uses **32 KB SRAM (256 Kbit)**, not 128 KB Flash. Start with automatic save-type detection. If manual selection is needed, choose SRAM.
3. The first screen is the flip clock. From it, press **START** and open **SET TIME AND DATE** to set the date and the selected city's local time. Use **HOME TIME ZONE** to choose the city that governs the daily alarm.

> **Known EZ-FLASH Omega DE issue:** The clock has been observed nine hours ahead after powering off with a running timer. One test with SRAM forced showed the same offset on first launch. Manual clock changes did not persist in those cases. Timer and stopwatch restoration was tested in mGBA; this release does not include the experimental RTC calibration build.

## Screens

The screenshots below were captured from this ROM in mGBA at 240 × 160 and enlarged 2×. They are not photos of a GBA screen.

Press **L / R** to cycle through **Globe · Flip Clock · Moon & Tide**. The clock remembers the last view.

### Flip Clock

Flip cards show hours and minutes, with a seconds bar, date, weekday, and city. Press **Up / Down** to cycle the lower line: sunrise, sunset and moon illumination; upcoming tide times where available; or home time and the selected city's UTC offset.

![Seoul flip clock in 24-hour mode](docs/screenshots/clock.png)

### Globe

An orange pin marks the selected city. Day and night follow the Sun's position, with twilight and city lights on the night side. Moving between cities rotates the globe along a great-circle path. Clouds and aurora are optional and off by default.

![Globe centered on Seoul, with daylight, city lights and sunrise/sunset](docs/screenshots/globe.png)

### Moon & Tide

See lunar phase, age, illumination, moonrise and moonset, sunrise and sunset, and daylight duration. Coastal locations show a 24-hour tide chart and upcoming highs and lows. Inland locations show no sea tide.

![Moon and Tide view for Seoul, an inland location](docs/screenshots/moon-tide.png)

## Controls

| Control | From any of the three clock views |
|---|---|
| Left / Right | Switch between saved cities |
| Up / Down | Cycle the clock's lower information line |
| L / R | Change clock view |
| START | Open the options menu |
| SELECT | Choose CLOCK, ALARM, TIMER, or STOPWATCH |

Use **A** to confirm and **B** to go back. When leaving an active timer or stopwatch through the mode selector, read the confirmation before ending it.

### Options (START)

- **CITIES:** Manage up to 10 saved cities. Select a city to move or remove it. Open **+ ADD CITY** to search with the on-screen QWERTY keyboard. **A** enters the highlighted key; **B** removes the last character or exits an empty search. Press **START** or move up from the top keyboard row to reach the results.
- **SET TIME AND DATE:** Enter the selected city's local date and time. Use Left / Right to choose a field and Up / Down to edit it. **A** saves and **B** cancels. The weekday is calculated from the date.
- **TIME FORMAT:** Choose 12- or 24-hour time.
- **HOME TIME ZONE:** Select the home city. The daily alarm uses its local time. The cartridge RTC stores the home's standard time, without daylight saving.
- **DAYLIGHT SAVING:** Use automatic DST or force standard time for all cities.
- **CLOUDS / AURORA:** Toggle effects in the Globe view.

![Options menu showing Seoul as the home time zone](docs/screenshots/options.png)

### Alarm (SELECT → ALARM)

Set one daily alarm by choosing the hour or minute card with Left / Right and adjusting it with Up / Down. Press **START** to toggle the alarm and **A** to save. You can also toggle it with Left / Right on the **ALARM** row of the mode selector. Any button silences the alarm; otherwise it stops after one minute. It cannot ring while the console is off.

![Daily alarm set to 07:00](docs/screenshots/alarm.png)

### Timer (SELECT → TIMER)

Set the duration and press **A** to start. The maximum in hours/minutes mode is 23 h 59 min. **A** pauses or resumes; **B** asks whether to stop. Press **L / R** to switch between the dial and flip cards. The dial represents one hour per turn and shades time beyond the current hour. The flip view changes to minutes and seconds below one hour. The end time is labeled **ENDS**; **+1D** means the next day. At **TIME UP**, press **A** to restart the same duration or **B** to leave.

![Running countdown shown on the circular timer](docs/screenshots/timer.png)

### Stopwatch (SELECT → STOPWATCH)

Press **A** to start, pause, or resume; **R** records a split (up to 99). Use Up / Down to browse splits. **B** opens the reset or close confirmation. The display uses seconds and hundredths below one minute, minutes and seconds below one hour, and hours and minutes thereafter. It stops at 99:59:59.99.

![Running stopwatch with one stored split](docs/screenshots/stopwatch.png)

## Saves and power-off behavior

- Settings live in 32 KB SRAM. A running timer records its end time; a running stopwatch records its start time and prior elapsed time. The ROM saves on state changes and does not write periodic checkpoints.
- If the RTC is readable both when saved and at startup, the timer and stopwatch account for the time the console was off. An expired timer shows **TIME UP**. Paused values remain paused. If the RTC cannot be read, only the last saved state is restored; the software cannot measure time spent powered off.
- On the EZ-FLASH Omega DE, returning to the kernel menu backs the last game's FRAM save up to the SD card's `SAVER` directory. Approve the backup if prompted. The kernel's **AUTO SAVE** controls this prompt. It is separate from **SAVE TYPE → AUTO**, which detects the ROM's save type. See the [Omega DE manual](https://www.ezflash.cn/omegade-en.pdf#page=9).

## Time, tides, and limits

- Date range: January 1, 2000 through December 31, 2099. Time-zone rules are based on IANA tzdata 2026e. UTC is derived from the RTC and each city's offset and DST are applied for display. An input in a skipped hour at the spring DST change can display differently from the value entered.
- The list combines manually selected locations, including surfing and fishing spots, with capitals and major cities from Natural Earth. Sunrise, sunset, and lunar data are calculated for all 629 locations.
- Nearby tide stations (within 35 km, where available) use 20 harmonic constituents with nodal corrections. Coastal locations without a nearby station show estimates marked **EST**. Estimates display times, not heights. Weather, pressure, and waves are not modeled. Use official tide tables for navigation or any safety-critical decision.
- Comparisons with independent implementations were within 5 cm for equivalent tidal constituents and within 1.8 cm / 5 minutes between the fixed-point and reference calculations for 50 stations. These tests are not guarantees of real-world tides. Sunrise/sunset matched the Astral comparison within two minutes in the sampled cases; lunar phase timing was compared with PyEphem.
- For dedicated cartridges, use at least 1 MB of ROM capacity, a battery-backed Seiko S-3511-compatible RTC, and 32 KB SRAM or compatible FRAM. The RTC design follows the type used by Pokémon Ruby, Sapphire, and Emerald.

## Build and test

The build requires `arm-none-eabi-gcc` and newlib, Python 3 with Pillow, DejaVu Sans Bold and DejaVu Sans Condensed Bold, and `gbafix` from devkitPro gba-tools. The font generator currently uses Linux's `/usr/share/fonts/truetype/dejavu/` directory. Generated map and other data headers are included; regenerating all assets requires additional upstream inputs.

```sh
GBAFIX=/path/to/gbafix ./build.sh
```

The standard build writes `FlipClock-GBA.gba`. The optional debug build writes `FlipClock-GBA-debug.gba`. Run `./tools/check_host.sh` on Linux for scroll and save/restore tests. Host and emulator tests do not replace real-cartridge testing.

- `src/main.c`: RTC, settings, state transitions, input, and SRAM.
- `src/crt0.s`: GBA startup, memory initialization, and IRQ handling.
- `src/astro.c`, `src/tide.c`: astronomical calculations and harmonic tide prediction.
- `src/render.c`, `src/screens.c`, `src/globe.c`, `src/ui.c`: display, globe, and menus.
- `src/places.h`, `src/zone_data.h`: generated city, tide, and time-zone data.
- `tools/`: generators, desktop previews, and validation tools.

## Data and credits

This release is noncommercial. Third-party datasets retain their own terms.

- **Tides:** [Slackwater tide database](https://github.com/openwatersio/slackwater-database), using NOAA CO-OPS (public domain), [TICON-4](https://doi.org/10.17882/109129) by Hart-Davis, Dettmering, and Seitz (mostly CC BY 4.0, with noncommercial exceptions), LINZ Toitū Te Whenua (CC BY 4.0), and the Japan Meteorological Agency.
- The generated tide data includes 12 stations marked [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/): Nazaré, Barcelona, Saint Petersburg, Hamburg, Porto, Seville, Helsinki, Copenhagen, Amsterdam, Riga, Tallinn, and Monaco. This release includes reduced, fixed-point harmonic data derived from those datasets.
- **Maps and globe:** Natural Earth 1:50m, Natural Earth II shaded relief (via CesiumJS tiles), and generated city lights derived from Natural Earth urban areas and population. Snow cover is modeled, not live.
- **Moon and sky:** [NASA Scientific Visualization Studio, CGI Moon Kit](https://svs.gsfc.nasa.gov/4720), PyEphem's bright-star catalog, and a modeled Milky Way.
- **Time zones:** IANA tzdata, timezone-boundary-builder (ODbL), and `@photostructure/tz-lookup`.
- **Type:** generated from DejaVu Sans. See the [font notice](docs/notices/DejaVu.txt).
