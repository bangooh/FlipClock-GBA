# FlipClock-GBA

I made FlipClock-GBA because I wanted to use my Game Boy Advance in everyday life, even when I wasn't playing games. It turns the GBA into a desk clock with a world clock, a daily alarm, a countdown timer, and a stopwatch.

**[v1.0.2](https://github.com/bangooh/FlipClock-GBA/releases/tag/v1.0.2)** adds an analog clock between Earth and Flip Clock. Press **R** from Earth or **L** from Flip Clock to open it. Press **START** to check the version at the bottom of the menu.

Use `FlipClock-GBA-v1.0.2.gba` or [build it from source](#build-and-test). The same ROM supports the EZ-FLASH Omega Definitive Edition B (EZODE-B) and compatible dedicated RTC cartridges. It can save a time correction when the cartridge clock can be read but ignores time changes. The clock covers 629 cities and places, with sunrise, sunset, lunar information, and coastal tides. A new save starts in **Seoul (UTC+9)**.

[Download FlipClock-GBA-v1.0.2.gba](https://github.com/bangooh/FlipClock-GBA/releases/download/v1.0.2/FlipClock-GBA-v1.0.2.gba) · [Google Drive mirror](https://drive.google.com/file/d/1genXbErkPrx31FQpPALZaK7CAComZAdE/view?usp=sharing) · [User guide (PDF)](https://github.com/bangooh/FlipClock-GBA/releases/download/v1.0.2/FlipClock-GBA-User-Guide.pdf) · [SHA-256](https://github.com/bangooh/FlipClock-GBA/releases/download/v1.0.2/FlipClock-GBA-SHA256.txt)

> **Upgrading from v1.0.1?** Back up your save. The 128 KiB Flash format is unchanged. If your flashcart matches saves by ROM name, copy the existing save under the new ROM’s base name and keep the original.
>
> **Upgrading from v1.0.0?** Keep a backup of your old ROM and save. Start fresh with v1.0.2 because the 32 KiB SRAM format cannot be imported.

## Getting started

| Cartridge | Setup |
|---|---|
| EZODE-B (blue PCB) | Copy the ROM to the microSD card. Set **GAME RTC → OPEN** and **SAVE TYPE → FLASH128** before launching. |
| Dedicated RTC cartridge | Use a board with at least 1 MiB of ROM space, a battery-backed S-3511-compatible RTC, and 128 KiB Flash save memory such as the MX29L010. Back up the cartridge before writing the ROM. |

1. Press **START** and choose **HOME TIME ZONE** to set the city for the daily alarm. To change the city shown on the clock, add it under **CITIES**, then use **Left / Right** on the clock.
2. Open **START → SET TIME AND DATE**. Enter the local date and time for the city **shown on the clock**. Press **A** or **START** to save at zero seconds.
3. Check the bottom of the menu. **RTC SAVED** means the time read back from the chip matched the requested time within one second. **RTC OFFSET SAVED** means FlipClock stored the difference in Flash. Both are successful outcomes.
4. To check your cartridge, leave the GBA off for a minute, then restart. The clock should reflect the elapsed time. **RTC OFFSET ACTIVE** means the saved correction is in use.

FlipClock selects the time-setting method automatically. A direct write can change the cartridge clock used by other software. If you change the kernel clock separately or move a save to another cartridge, set the time again in FlipClock.

The two RTC behaviors were tested in mGBA with simulated hardware. Physical testing of v1.0.2 on both cartridge types is still pending.

## Screens

Screenshots were captured in mGBA at the native 240 × 160 resolution.

Press **R** to cycle through **Earth → Analog → Flip Clock → Moon & Tide → Earth**. Press **L** to go in reverse. The clock remembers the last view.

![Clock view order with Analog selected](docs/screenshots/tabs.png)

### Earth (Globe)

An orange pin marks the selected city. Day and night follow the Sun's position, with twilight and city lights on the night side. Moving between cities rotates the globe along a great-circle path. Clouds and aurora are optional and off by default.

![Globe centered on Seoul, with daylight, city lights and sunrise/sunset](docs/screenshots/globe.png)

### Analog

The clock face takes the globe’s place on a black background. Its hour and minute hands and red second hand follow the selected city’s local time. The right side shows the same city, time, date, moon, sunrise, sunset, and coastal tide information as Earth.

![Analog clock in Seoul](docs/screenshots/analog.png)

### Flip Clock

Flip cards show hours and minutes, with a seconds bar, date, weekday, and city. Press **Up / Down** to switch between sun and moon details, upcoming tides where available, and home time with the selected city's UTC offset.

![Seoul flip clock in 24-hour mode](docs/screenshots/clock.png)

### Moon & Tide

See lunar phase, age, illumination, moonrise and moonset, sunrise and sunset, and daylight duration. Coastal locations show a 24-hour tide chart and upcoming highs and lows. Inland locations show no sea tide.

![Moon and Tide view for Seoul, an inland location](docs/screenshots/moon-tide.png)

## Controls

| Control | From any of the four clock views |
|---|---|
| Left / Right | Switch between saved cities |
| Up / Down | Cycle the lower information line on Flip Clock |
| L / R | Change clock view |
| START | Open the options menu |
| SELECT | Choose CLOCK, ALARM, TIMER, or STOPWATCH |

Use **A** to confirm and **B** to go back. When leaving an active timer or stopwatch through the mode selector, read the confirmation before ending it.

### Options (START)

- **CITIES** — Manage up to 10 saved cities. Select a city to move or remove it. Open **+ ADD CITY** to search with the on-screen QWERTY keyboard. **A** enters the highlighted key. **B** removes the last character or exits an empty search. Press **START** or move up from the top keyboard row to reach the results.
- **SET TIME AND DATE** — Enter the selected city's local date and time. Use Left / Right to choose a field and Up / Down to edit it. **A** or **START** saves and **B** cancels. The weekday is calculated from the date.
- **TIME FORMAT** — Choose 12- or 24-hour time.
- **HOME TIME ZONE** — Select the home city. The daily alarm uses its local time. When writing to the chip, FlipClock uses the home's standard time and applies daylight saving on screen.
- **DAYLIGHT SAVING** — Use automatic DST or force standard time for all cities.
- **CLOUDS / AURORA** — Toggle effects in the Globe view.

![Options menu showing Seoul as the home time zone](docs/screenshots/options.png)

### Alarm (SELECT → ALARM)

Set one daily alarm by choosing the hour or minute card with Left / Right and adjusting it with Up / Down. Press **START** to toggle the alarm and **A** to save. You can also toggle it with Left / Right on the **ALARM** row of the mode selector. Press any button to silence the alarm. It stops automatically after one minute. It cannot ring while the console is off.

![Daily alarm set to 07:00](docs/screenshots/alarm.png)

### Timer (SELECT → TIMER)

Set the duration and press **A** to start. The maximum in hours/minutes mode is 23 h 59 min. **A** pauses or resumes. **B** asks whether to stop. Press **L / R** to switch between the dial and flip cards. The dial represents one hour per turn and shades time beyond the current hour. The flip view changes to minutes and seconds below one hour. The end time is labeled **ENDS**. **+1D** means the next day. At **TIME UP**, press **A** to restart the same duration or **B** to leave.

![Running countdown shown on the circular timer](docs/screenshots/timer.png)

### Stopwatch (SELECT → STOPWATCH)

Press **A** to start, pause, or resume. **R** records a split (up to 99). Use Up / Down to browse splits. **B** opens the reset or close confirmation. The display uses seconds and hundredths below one minute, minutes and seconds below one hour, and hours and minutes thereafter. It stops at 99:59:59.99.

![Running stopwatch with one stored split](docs/screenshots/stopwatch.png)

## Saves and power-off behavior

FlipClock saves changes to settings and timer or stopwatch state in 128 KiB Flash. It alternates between two banks, checks each record before committing it, and can fall back to an earlier valid record if the latest one is damaged. The v1.0.1 and Analog R2 builds use the same 128 KiB Flash save format.

A running timer records its end time. A running stopwatch records its start time and prior elapsed time. If the RTC was working when you saved and is still working at startup, both account for time spent powered off. An expired timer shows **TIME UP**. Paused values remain paused.

If your EZ-FLASH kernel prompts you to back up a save, approve it. This copies the save to the microSD card's `SAVER` directory. The automatic backup prompt and the ROM's save type are separate settings. See the [Omega DE manual](https://www.ezflash.cn/omegade-en.pdf#page=9).

### Troubleshooting

| Menu message | What to do |
|---|---|
| **NO RTC**, **RTC HOLD**, or **RTC READ ERROR** | Check that the cartridge clock is enabled and advancing. The GBA's internal timer keeps the display moving while powered on, but it cannot measure time spent powered off. |
| **LOCAL ONLY - NOT SAVED** | The new time lasts for this session. Check the RTC and set the time again. |
| **RTC RESET - SET TIME** | The saved correction no longer fits the chip reading. Set the time again. |
| **FLASH 1M NOT FOUND** | Check that the cartridge supports 128 KiB Flash and that **FLASH128** is selected on EZODE-B. |
| **SAVE AREA IN USE** or **SAVE FAILED** | Back up the save. On a flashcart, try a new ROM filename and check the save type. |

## Time, tides, and limits

- Dates run from January 1, 2000 through December 31, 2099. Time-zone rules are based on IANA tzdata 2026e. FlipClock derives UTC from the RTC and any saved correction, then applies each city's offset and DST for display. An input in a skipped hour at the spring DST change can display differently from the value entered.
- The list combines manually selected locations, including surfing and fishing spots, with capitals and major cities from Natural Earth. Sunrise, sunset, and lunar data are calculated for all 629 locations.
- Nearby tide stations (within 35 km, where available) use 20 harmonic constituents with nodal corrections. Coastal locations without a nearby station show estimates marked **EST**. Estimates display only the times of high and low tide. Weather, pressure, and waves are not modeled. Use official tide tables for navigation or any safety-critical decision.
- Comparisons with independent implementations were within 5 cm for equivalent tidal constituents and within 1.8 cm / 5 minutes between the fixed-point and reference calculations for 50 stations. These tests are not guarantees of real-world tides. Sunrise/sunset matched the Astral comparison within two minutes in the sampled cases. Lunar phase timing was compared with PyEphem.

## Build and test

Install Arm GNU Toolchain (`arm-none-eabi-gcc`, binutils and newlib) and Python 3. The repository includes the generated data headers. The build uses `fixheader.py` to finalize the GBA header.

```sh
sh build.sh
```

The standard build produces `FlipClock-GBA-v1.0.2.gba`. For a debug build, run `sh build_dbg.sh`. On Linux, run `sh tools/check_host.sh` with a C compiler to check the dial and sidebar across all 629 locations, scrolling, save and restore behavior, RTC communication, clock synchronization, and the Flash journal.

To check navigation, hand positions, and existing saves against v1.0.1, build `tests/mgba/run` with the RTC model enabled (`-DFLIP_RTC_MODEL`). With both ROMs in the project root, run `python3 tests/mgba/analog.py`. The script also accepts the v1.0.2 and v1.0.1 ROM paths, in that order.

| Source | Purpose |
|---|---|
| `src/main.c` | Settings, timekeeping, mode changes, and input |
| `src/rtc_bus.h`, `src/clock_sync.h` | RTC communication, time correction, and fallback timing |
| `src/flash1m.c` | Flash detection, record verification, and recovery |
| `src/crt0.s` | Startup, memory initialization, and interrupts |
| `src/astro.c`, `src/tide.c` | Astronomical calculations and harmonic tide prediction |
| `src/analog.c` | Dial, tick marks, clock hands, and palette |
| `src/render.c`, `src/screens.c`, `src/globe.c`, `src/ui.c` | Display, globe, and menus |
| `src/places.h`, `src/zone_data.h` | Generated city, tide, and time-zone data |
| `tools/`, `tests/` | Generators, desktop previews, and regression tests |

## Data and credits

This release is noncommercial. Third-party datasets retain their own terms.

- **Tides** — [Slackwater tide database](https://github.com/openwatersio/slackwater-database), using NOAA CO-OPS (public domain), [TICON-4](https://doi.org/10.17882/109129) by Hart-Davis, Dettmering, and Seitz (mostly CC BY 4.0, with noncommercial exceptions), LINZ Toitū Te Whenua (CC BY 4.0), and the Japan Meteorological Agency.
- The 12 tide stations marked [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/) are Nazaré, Barcelona, Saint Petersburg, Hamburg, Porto, Seville, Helsinki, Copenhagen, Amsterdam, Riga, Tallinn, and Monaco. This release includes reduced, fixed-point harmonic data derived from those datasets.
- **Maps and globe** — Natural Earth 1:50m, Natural Earth II shaded relief (via CesiumJS tiles), and generated city lights derived from Natural Earth urban areas and population. Snow cover is simulated.
- **Moon and sky** — [NASA Scientific Visualization Studio, CGI Moon Kit](https://svs.gsfc.nasa.gov/4720), PyEphem's bright-star catalog, and a modeled Milky Way.
- **Time zones** — IANA tzdata, timezone-boundary-builder (ODbL), and `@photostructure/tz-lookup`.
- **Type** — generated from DejaVu Sans. See the [font notice](docs/notices/DejaVu.txt).
