#!/usr/bin/env python3
"""Run with python3 tests/mgba/migration.py R2.gba FlipClock-GBA-v1.0.1.gba after building run with FLIP_RTC_MODEL.

Generate R2 saves through keystrokes. Boot both ROMs with independent copies of
the same 128 KiB cartridge data, excluding mGBA's own RTC trailer. No personal
save files are read or written.
"""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import zlib

SIZE = 128 * 1024
RUN = Path(__file__).with_name('run').resolve()
R2_SHA256 = '7feeda5eb0b8bc46d369f76604a3ab20f811e8aa2c401b670dbd2529e396bfca'
ENV = {k: v for k, v in os.environ.items() if not k.startswith('FLIP_RTC_')}
ENV.update(FLIP_RTC_TRACE='1', FLIP_RTC_WRITE='1', FLIP_RTC_TICK='1')


def latest(flash):
    records = []
    for bank in (0, 65536):
        for slot in range(7):
            offset = bank + 528 * slot
            data = flash[offset:offset + 528]
            if data[:4] != b'FCR1' or data[15] != 0x5a:
                continue
            assert zlib.crc32(data[:8] + data[16:]) == int.from_bytes(data[8:12], 'little')
            records.append((int.from_bytes(data[4:8], 'little'), data[16:]))
    assert records, 'Missing a committed flash record'
    return max(records)


def boot(rom, keys, seed=None, *, home_write=None):
    with tempfile.TemporaryDirectory(prefix='flip-migration-') as tmp:
        save = Path(tmp) / 'test.sav'
        if seed is not None:
            save.write_bytes(seed)
        env = ENV.copy()
        if home_write is False:
            del env['FLIP_RTC_WRITE']
        r = subprocess.run([RUN, rom, save, '3', '1', *keys.split(), '@end'],
                           env=env, cwd=tmp, capture_output=True, check=True, timeout=45)
        assert b'Bad flash write' not in r.stdout + r.stderr
        writes = [s for s in r.stderr.splitlines() if s.startswith(b'RTC_WRITE')]
        if home_write is None:
            assert not writes, 'Unexpected change to the RTC during migration'
        else:
            assert len(writes) == (1 if home_write else 2)
            assert all(w.endswith(b'accepted=%d' % home_write) for w in writes)
        flash = save.read_bytes()[:SIZE]
        image = (Path(tmp) / 'end.rgb').read_bytes()
        assert len(flash) == SIZE and len(image) == 240 * 160 * 3 and len(set(image)) > 4
        return flash, image


def compare(r2, candidate, seed, keys):
    reference, frame = boot(r2, keys, seed)
    migrated, actual = boot(candidate, keys, seed)
    assert reference == migrated == seed, f'Flash altered on boot at {keys}'
    assert actual == frame, f'R2/v1.0.1 rendered different pixels at {keys}'
    return actual


def test(r2, candidate):
    # Switch to 12h, add another city, select it, enable the alarm for 08:01.
    settings, _ = boot(r2, '120 T D D A U U A D A U A B B R 110 S D A U R U A 120')
    seq, original = latest(settings)
    assert original[:2] == b'\xab\x01' and original[2] & 8
    assert original[6:8] == bytes((2, 1)) and original[30:32] == bytes((8, 1))
    assert original[8:10] == original[28:30] != original[10:12]
    assert original[66:99] == b'\xff' * 33
    for keys in ('+90 165', '+90 165 S', '+90 165 T A'):
        compare(r2, candidate, settings, keys)
    print('PASS R2 clock, mode selector, city list and alarm. All three frames and 128 KiB match.')

    # R2 kept the prior UTC+9 raw clock basis if changing home to UTC+5
    # failed to update the chip. The displayed city is the same either way.
    _, baseline = boot(r2, '+90 165', settings)
    for writable in (True, False):
        zone, _ = boot(r2, '+25 165 T D D D A U A B 120', settings, home_write=writable)
        _, state = latest(zone)
        assert state[28:30] == original[10:12]
        basis = int.from_bytes(state[3:5], 'little', signed=True)
        assert basis == (300 if writable else 540)
        delta = 90 + (basis - 540) * 60
        restored = compare(r2, candidate, zone, f'+{delta} 165')
        assert baseline[20*720:116*720] == restored[20*720:116*720]
    print('PASS R2 home zone UTC+5 with a UTC+5 or UTC+9 raw RTC. Both display the same local time.')

    # First v1.0.1 settings edit, then restart again and verify with the equivalent R2 edit.
    edited, _ = boot(candidate, '+90 165 T D D A B 120', settings)
    updated_seq, updated = latest(edited)
    assert updated_seq == seq + 1 and updated[1] == 0
    assert updated[2:66] == original[2:66] and updated[99:] == original[99:]
    legacy_edit, _ = boot(r2, '+90 165 T D D A B 120', settings)
    _, expected = boot(r2, '+180 165', legacy_edit)
    restarted, actual = boot(candidate, '+180 165', edited)
    assert restarted == edited and expected == actual
    print('PASS First v1.0.1 settings write and second cold boot preserve R2 cities and alarm.')

    for mode, start in (('timer', 'S D D A R U A 120'), ('stopwatch', 'S D D D A A 120 x x x 120')):
        for paused in (False, True):
            seed, _ = boot(r2, '+25 150 ' + start + (' A 120' if paused else ''), settings)
            _, payload = latest(seed)
            assert payload[:32] == original[:32]
            assert payload[56 if mode == 'timer' else 41] == (2 if paused else 1)
            if mode == 'timer':
                assert payload[65] == 0xc1 and payload[502] == 1
                assert int.from_bytes(payload[57:61], 'little') == 26 * 60
            else:
                assert payload[65] == 0xc2 and payload[498] == 1 and payload[50] == 3
                assert len({payload[i:i+4] for i in range(100, 112, 4)}) == 3
            # Ignore the top-of-screen wall clock only for progress across two
            # RTC times. Each R2 vs v1.0.1 comparison still covers every pixel.
            frames = [compare(r2, candidate, seed, f'+{t} 165')[20*720:116*720] for t in (90, 180)]
            assert (frames[0] == frames[1]) == paused
            print('PASS', 'Paused' if paused else 'Running', mode,
                  'at +90s and +180s. Both frames and 128 KiB match.')
            if mode == 'stopwatch' and paused:
                views = {compare(r2, candidate, seed, '+90 165' + ' U' * n) for n in range(3)}
                assert len(views) == 3
                print('PASS All three saved split displays match after upgrade.')
            if mode == 'timer' and not paused:
                done, expected = boot(r2, '+1800 165', seed)
                expired, actual = boot(candidate, '+1800 165', seed)
                assert latest(expired)[1][56] == 3 and done == expired and actual == expected
                print('PASS Timer expiring during power-off commits the same completed state.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('r2', type=Path)
    p.add_argument('candidate', type=Path)
    args = p.parse_args()
    paths = [f.resolve(strict=True) for f in (args.r2, args.candidate)]
    hashes = [hashlib.sha256(f.read_bytes()).hexdigest() for f in paths]
    if not __debug__ or hashes[0] != R2_SHA256 or hashes[0] == hashes[1]:
        p.error('Run without -O and provide the released FLASH R2, followed by a distinct v1.0.1 build.')
    for path, digest in zip(paths, hashes):
        print(path.name, digest)
    test(*paths)
