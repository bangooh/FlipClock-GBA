"""Run against release v1.0.3 and the published v1.0.2 ROM with the tick model."""
from pathlib import Path
import sys
from analog import boot, latest, GLOBE, FLIP, MOON, ANALOG, test

def compare(candidate, baseline):
    # Keep both back pages live through 11:35 and 11:40. Sample away
    # from each tick so the old and new display latencies can differ.
    for keys, view in (('y116', ANALOG), ('x116', MOON), ('y116 x116', FLIP)):
        seed, _ = boot(baseline, '165 '+keys)
        assert latest(seed)[1][5]==view
        for seconds in (48, 348):
            script = f'+{seconds} 165 @a 60 @b 60 @c 60 @d 60 @e 60 @f 60 @g 60 @h'
            previous, frames = boot(baseline, script, seed)
            current, updated = boot(candidate, script, seed)
            assert previous==seed==current
            assert set(frames)==set(updated) and len(updated)==8
            for name in frames:
                n = sum(x!=y for x,y in zip(frames[name],updated[name]))
                assert n==0, (view,seconds,name,n)
        print('PASS 16 RGB captures across minute and 10-minute boundaries, view',view)
    # A paused stopwatch must continue to blink once per second on either
    # side of a reboot, including when no key or RTC change drives a redraw.
    seed,_ = boot(candidate, '120 S D D D A A 120 A 120')
    saved,frames = boot(candidate, '165 @a 30 @b 30 @c 30 @d',seed)
    assert seed==saved
    assert frames['a']==frames['c']!=frames['b']==frames['d']
    changed=[i for i,(x,y) in enumerate(zip(frames['a'],frames['b'])) if x!=y]
    assert changed and all(128<=i//240<140 and i%240<90 for i in changed)
    print('PASS monotonic PAUSED indicator, unchanged digits and Flash after reboot')

if __name__=='__main__':
    assert __debug__ and len(sys.argv)==3
    new, old = [Path(s).resolve(strict=True) for s in sys.argv[1:]]
    test(new,old,four=True)
    compare(new,old)
