"""mGBA 0.10.5. Compile run with FLIP_RTC_MODEL to observe the actual ROM's GPIO writes."""
import hashlib, os, re, subprocess, sys
from pathlib import Path
from png import png
exe=Path(__file__).resolve().parent/'run'
rom=Path(sys.argv[1]).resolve(strict=True)
out=Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True,parents=True)
assert not any(out.iterdir())
def run(tag, seq, *, target=rom, hw=1, tick=False, accept=False, state=None):
    env={k:v for k,v in os.environ.items() if not k.startswith('FLIP_RTC_')}
    env['FLIP_RTC_TRACE']='1'
    if tick:env['FLIP_RTC_TICK']='1'
    if accept:env['FLIP_RTC_WRITE']='1'
    r=subprocess.run([exe,target,(state or tag)+'.sav','3',str(hw),*seq.split()],
                     env=env,cwd=out,capture_output=True,timeout=45,check=True)
    assert b'Bad flash write' not in r.stdout
    writes=[s for s in r.stderr.decode().splitlines() if s.startswith('RTC_WRITE')]
    for w in writes: print(tag,w)
    return writes
def frame(name):return (out/(name+'.rgb')).read_bytes()
def cards(name):return frame(name)[12*720:116*720]
def bar(name):return frame(name)[120*720:122*720]
def line(name):return frame(name)[145*720:158*720]
print(rom.name,hashlib.sha256(rom.read_bytes()).hexdigest())
if len(sys.argv)>3:
    old=Path(sys.argv[3]).resolve(strict=True)
    assert not run('r1','150 @old 300 @old5 3300 @old60',target=old)
    assert bar('old')==bar('old5') and cards('old')==cards('old60')
    print('R1 frozen RTC reproduced, seconds bar and minute cards stayed fixed for 60 s')
assert not run('frozen','150 @base 300 @s5 3300 @s60 3600 @s120 T @hold')
assert bar('base')!=bar('s5')
assert len(set(cards(x) for x in ['base','s60','s120']))==3
assert not run('ref1','+60 150 @m1')
assert not run('ref2','+120 150 @m2')
assert cards('s60')==cards('m1') and cards('s120')==cards('m2')
print('PASS frozen RTC: seconds bar moves, minute cards match 11:34, 11:35, 11:36')
assert not run('lost','150 @absent 300 @absent5 3300 @absent60 T @none',hw=0)
assert bar('absent')!=bar('absent5') and cards('absent')!=cards('absent60')
print('PASS absent RTC: internal seconds and minutes advance')
assert not run('rec','300 T @stalled B +60 120 @recovered T @online')
assert cards('recovered')==cards('m1') and line('stalled')!=line('online')
print('PASS polling recovers after a stalled clock returns a fresh reading')
assert not run('cancel','120 T D A U R U B 120 B @canceled',tick=True,accept=True)
assert cards('canceled')==cards('base')
print('PASS B cancels without any date/time write')
set_keys='120 T D A U R U @edit A'
w=run('set',set_keys+' @ok 210 @verified B 120 @new 3600 @next',tick=True,accept=True)
assert len(w)==1 and w[0].startswith('RTC_WRITE 26 12 15 02 92 35 00 ') and w[0].endswith('accepted=1')
assert line('ok')==line('verified') and line('ok')!=line('online')
assert cards('new')==cards('edit')!=cards('base')
epoch=int(re.search('epoch=(\\d+)',w[0]).group(1))
# Cold boot uses the GPIO-decoded chip date plus 65 seconds. Do not rely
# on mGBA's .sav RTC trailer to emulate write persistence.
assert not run('reboot','+'+str(epoch-1797334445+65)+' 150 @reboot',state='set',tick=True,accept=True)
assert cards('next')==cards('reboot')!=cards('new')
print('PASS simulated writable RTC: verified 12:35:00, next minute and cold boot at 12:36')
w=run('readonly',set_keys+' @offset B 120 @retained 3600 @retained60',tick=True)
assert len(w)==2 and all(i.endswith('accepted=0') for i in w)
assert cards('retained')==cards('new') and cards('retained60')==cards('next')
assert line('offset') not in (line('ok'),line('hold'),line('online'))
print('PASS ignored write: 2 attempts, separate offset status, edited time continues')
w=run('date','120 T D A L U A @date_saved B 120 @newdate',tick=True,accept=True)
assert len(w)==1 and w[0].startswith('RTC_WRITE 26 12 16 03 11 34 00 ')
print('PASS next-day write includes corrected weekday and zero seconds')
for f in out.glob('*.rgb'): png(f.with_suffix('.png'),f.read_bytes())
