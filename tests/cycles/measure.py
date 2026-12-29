#!/usr/bin/env python3
"""Compare mGBA-renderer timings in two temporary GBA builds.

Set MGBA_INCLUDE, MGBA_LIB, and PATH as for tests/mgba/build.sh and build.sh.
Pass the v1.0.2 and optimized source roots in that order.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
METRICS = [
    'P1 first two analog pages', 'P1 analog seconds', 'P2 exact 15 to 17 seconds', 'P2 steady seconds',
    'P3 full projection', 'P3 turning projection', 'P4 long-name scroll',
    'P4 minute change', 'P5 minute face', 'P5 stopwatch digit', 'P6 cached astro',
]


def measure(source, new, helper):
    with tempfile.TemporaryDirectory(prefix='clock-arm-') as temp:
        d = Path(temp)
        shutil.copytree(source / 'src', d / 'src')
        for f in ('build.sh', 'fixheader.py', 'gba.ld'):
            shutil.copy2(source / f, d / f)
        main = d / 'src/main.c'
        app = main.read_text().replace('int main(void)', 'int regular_main(void)')
        main.write_text(app + '\n' + (HERE / 'measure.c').read_text())
        with (d / 'src/globe.c').open('a') as g:
            g.write('\nvoid profile_select(float lat, int half) { proj_select(lat, half); }\n')
        env = dict(os.environ, EXTRA='-DBENCH_NEW=' + str(int(new)))
        subprocess.run(['sh', 'build.sh'], cwd=d, env=env, check=True, stdout=subprocess.DEVNULL)
        nm = subprocess.check_output(['arm-none-eabi-nm', 'build/release/flipclock.elf'], cwd=d, text=True)
        addr = next(row.split()[0] for row in nm.splitlines() if row.endswith(' bench_out'))
        rom, = d.glob('*.gba')
        out = subprocess.check_output([helper, rom, addr], cwd=d, text=True, timeout=60)
        line, = [x for x in out.splitlines() if x.startswith('BENCH ')]
        vals = [int(x) for x in line.split()[1:]]
        assert len(vals) == len(METRICS)*2 and min(vals) > 0
        return [a / n for a, n in zip(vals[0::2], vals[1::2])]


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: python3 measure.py /path/to/v1.0.2 /path/to/new')
    with tempfile.TemporaryDirectory(prefix='clock-mgba-') as d:
        helper = Path(d) / 'collect'
        lib = os.environ['MGBA_LIB']
        subprocess.run(['cc', '-O2', '-I' + os.environ['MGBA_INCLUDE'], HERE / 'collect.c',
                        '-L' + lib, '-lmgba', '-Wl,-rpath,' + lib, '-o', helper], check=True)
        old = measure(Path(sys.argv[1]).resolve(), False, helper)
        new = measure(Path(sys.argv[2]).resolve(), True, helper)
    print('task,base_cycles,new_cycles,reduction_pct')
    for label, a, b in zip(METRICS, old, new):
        print(f'{label},{a:.1f},{b:.1f},{(1-b/a)*100:.2f}')


if __name__ == '__main__':
    main()
