#!/usr/bin/env python3
"""mGBA 0.10.5 regression checks for the four-view analog clock.

Build tests/mgba/run with FLIP_RTC_MODEL. Invoke with optional analog and
baseline ROM paths. Every boot uses a fresh temporary directory and only
generated saves. No real cartridge, game save or system clock is touched.
"""
import argparse
import hashlib
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from migration import latest

RUN = Path(__file__).resolve().with_name("run")
ROOT = RUN.parents[2]
SIZE = 128 * 1024
WIDTH, HEIGHT = 240, 160
GLOBE, FLIP, MOON, ANALOG = 0, 1, 2, 4
ENV = {k: v for k, v in os.environ.items() if not k.startswith("FLIP_RTC_")}
ENV.update(FLIP_RTC_TICK="1", FLIP_RTC_TRACE="1")


def boot(rom, keys, seed=None):
    with tempfile.TemporaryDirectory(prefix="flip-analog-") as tmp:
        directory = Path(tmp)
        save = directory / "test.sav"
        if seed is not None:
            assert len(seed) == SIZE
            save.write_bytes(seed)
        result = subprocess.run([RUN, rom, save, "3", "1", *keys.split()],
                                cwd=tmp, env=ENV, capture_output=True, check=True, timeout=45)
        assert b"Bad flash write" not in result.stdout + result.stderr
        assert b"RTC_WRITE" not in result.stderr
        frames = {}
        for f in directory.glob("*.rgb"):
            data = f.read_bytes()
            assert len(data) == WIDTH * HEIGHT * 3
            frames[f.stem] = list(zip(data[::3], data[1::3], data[2::3]))
        # Drop mGBA's RTC trailer, as on a 128 KiB cartridge.
        return save.read_bytes()[:SIZE], frames


def sidebar(frame):
    return [p for i, p in enumerate(frame) if i % WIDTH >= 152]


def check_sidebar(analog, globe):
    # The globe has a star field. Compare bright text and icons while
    # requiring flat negative space between moon and sun data for Seoul.
    panel = sidebar(analog)
    reference = sidebar(globe)
    blank = panel[78*88:125*88]
    assert len(set(blank)) == 1 and max(blank[0]) < 48, "sidebar sky or stray pixels"
    for start, end in ((6, 27), (29, 41), (43, 55), (56, 72), (130, 160)):
        ink = [i for i in range(start*88, end*88) if max(panel[i]) > 110 or max(reference[i]) > 110]
        assert len(ink) > 22, ("empty sidebar band", start)
        assert sum(panel[i] == reference[i] for i in ink) >= 0.94 * len(ink), ("globe data mismatch", start)


def second_angle(frame):
    # Angle in seconds, clockwise from noon. Exclude the hub and counterweight.
    points = [(i % WIDTH - 76, i // WIDTH - 80) for i, (r, g, b) in enumerate(frame)
              if i % WIDTH < 149 and r > 145 and r > g + 60 and r > b + 60]
    arm = [(x, y) for x, y in points if 25**2 < x*x + y*y < 69**2]
    assert len(arm) >= 100, "missing red seconds hand or disc"
    x, y = map(sum, zip(*arm))
    theta = math.atan2(x, -y)
    cx, cy = 41 * math.sin(theta), -41 * math.cos(theta)
    assert sum((u-cx)**2 + (v-cy)**2 <= 6.5**2 for u, v in arm) >= 108, "red disc shape"
    return theta * 30 / math.pi % 60


def check_face(frame):
    def pixel(x, y):
        return frame[round(y)*WIDTH + round(x)]
    white = [(i % WIDTH, i // WIDTH) for i, p in enumerate(frame)
             if i % WIDTH < 150 and min(p) > 204]
    assert 11000 < len(white) < 15000, ("white clock face", len(white))
    for axis, center in enumerate((76, 80)):
        coords = [p[axis] for p in white]
        assert abs(min(coords) - (center - 68)) <= 3 and abs(max(coords) - (center + 68)) <= 3
    # Probe radial marks inside the dial, leaving the outer outline alone.
    ticks = 0
    for n in range(60):
        a = n * math.pi / 30
        ticks += any(max(pixel(76 + r*math.sin(a), 80 - r*math.cos(a))) < 90
                     for r in range(53, 66))
    assert ticks >= 55, ("minute ticks", ticks)


def check_hands(frame, hour, minute, second):
    # Test independently computed hand directions, avoiding the tip of
    # the hour hand and the minute markers near the rim.
    minutes = minute + second / 60
    for turns, radii in (((hour + minutes / 60) / 12, range(24, 40)),
                         (minutes / 60, range(26, 49))):
        a = turns * 2 * math.pi
        pixels = [frame[round(80 - r*math.cos(a))*WIDTH + round(76 + r*math.sin(a))]
                  for r in radii]
        assert sum(max(p) < 90 for p in pixels) >= .9 * len(pixels), ("black hand", turns)


def test(rom, baseline, four=False):
    # The runner holds a button for four frames. y116 and x116 each take
    # 120 frames. Match baseline timing by idling instead of entering analog.
    # v1.0.2 places analog between Earth and Flip. First L lands on the
    # analog face at frame 405, aligned with the reboot and hand checks.
    ring = ("165 @start 120 y116 @analog y116 @earth y116 @moon y116 @flip "
            "x116 @moon2 x116 @earth2 x116 @analog2 x116 @end")
    ref = ring.replace("y116 @analog ", "120 ").replace("x116 @analog2 ", "120 ")
    _, original = boot(baseline, ring if four else ref)
    saved, views = boot(rom, ring)
    expected = [ANALOG, GLOBE, MOON, FLIP, MOON, GLOBE, ANALOG, FLIP]
    # Only eight commits. Both 7-slot banks still contain the entire sequence.
    records = []
    for bank in (0, 65536):
        for slot in range(7):
            offset = bank + 528*slot
            record = saved[offset:offset + 528]
            if record[:4] == b"FCR1":
                seq, payload = latest(record)
                records.append((seq, payload[5]))
    assert sorted(records) == list(enumerate(expected, 1)), records
    for name in original:
        # The Earth sky varies with render phase. Text and terrain must agree.
        changes = sum(a != b for a, b in zip(views[name], original[name]))
        assert changes <= (300 if name.startswith("earth") else 0), (name, changes)
    check_face(views["analog"])
    check_face(views["analog2"])
    check_hands(views["analog"], 11, 34, 11)
    check_sidebar(views["analog"], original["earth"])
    print("PASS L and R rings, eight saved IDs and all three legacy screens")
    print("PASS Analog dial, minute ticks, and flat sidebar with Globe time, date, city, moon and sun")

    seed, entered = boot(rom, "165 120 y116 @face")
    assert latest(seed)[1][5] == ANALOG
    after, frames = boot(rom, "405 @boot 60 @s1 60 @s2 T @menu B 48 @back", seed)
    assert after == seed and frames["boot"] == entered["face"] == views["analog"]
    _, flip_menu = boot(rom, "525 T @menu")
    assert frames["menu"] == flip_menu["menu"] != frames["boot"]
    plain, no_menu = boot(rom, "645 @normal", seed)
    assert plain == seed and frames["back"] == no_menu["normal"]
    assert all(sidebar(frames[k]) == sidebar(frames["boot"]) for k in ("s1", "s2", "back"))
    # RTC starts at 11:34:05. Sample 45 frames into each second.
    angles = [second_angle(frames[k]) for k in ("boot", "s1", "s2", "back")]
    assert all(abs(a - b) < .45 for a, b in zip(angles, (11, 12, 13, 15))), angles
    print("PASS Analog cold boot, START/B return, unchanged sidebar and flash, second hand",
          [round(a, 2) for a in angles])

    # Advance exactly one minute. Only the HH:MM band changes in the sidebar.
    later, minute = boot(rom, "+60 405 @new", seed)
    assert later == seed
    previous, current = sidebar(frames["boot"]), sidebar(minute["new"])
    assert current[:27*88] != previous[:27*88] and current[27*88:] == previous[27*88:]
    assert abs(second_angle(minute["new"]) - angles[0]) < .25
    check_hands(minute["new"], 11, 35, 11)
    print("PASS Sidebar updates on the next minute with the same seconds angle")

    # Create each legacy view in the old ROM, including an explicit flip save.
    old_views = [("y116 y116" if four else "y116", GLOBE), ("x116", MOON), ("y116 x116", FLIP)]
    if four:
        old_views.append(("y116", ANALOG))
    for keys, view in old_views:
        old, _ = boot(baseline, "165 " + keys)
        assert latest(old)[1][5] == view
        ref_save, before = boot(baseline, "405 @boot", old)
        new_save, after = boot(rom, "405 @boot", old)
        assert old == ref_save == new_save and before == after, ("legacy cold boot", view)
    print("PASS", len(old_views), "unmodified view saves reload with identical pixels")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("rom", nargs="?", type=Path, default=ROOT / "FlipClock-GBA-v1.0.3.gba")
    p.add_argument("baseline", nargs="?", type=Path, default=ROOT / "FlipClock-GBA-v1.0.1.gba")
    p.add_argument("--four", action="store_true", help="baseline already includes the analog view (v1.0.2)")
    args = p.parse_args()
    paths = [f.resolve(strict=True) for f in (args.rom, args.baseline)]
    if not __debug__:
        p.error("Run with Python assertions enabled")
    for path in paths:
        print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())
    test(*paths, four=args.four)
