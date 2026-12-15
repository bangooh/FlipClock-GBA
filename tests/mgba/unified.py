"""Black-box checks of the same release .gba with two RTC write policies.
Use mGBA 0.10.5 run.c built with FLIP_RTC_MODEL. Reboots carry only 128 KiB,
never the emulator RTC trailer. The new chip time is supplied independently.
"""
from datetime import datetime, timezone
from pathlib import Path
import hashlib, os, re, struct, subprocess, sys
from migration import latest
from png import png

rom = Path(sys.argv[1]).resolve(strict=True)
out = Path(sys.argv[2]).resolve()
out.mkdir(exist_ok=True, parents=True)
assert __debug__ and not any(out.iterdir())
exe = Path(__file__).resolve().with_name("run")
base = 1797334445  # 2026-12-15 11:34:05
origin = int(datetime(2050, 1, 1, tzinfo=timezone.utc).timestamp())
edit = '120 T D A U R U A'
blank = b'\xff' * 12

def run(name, seq, seed=None, raw=base, writable=False, rtc=True):
    path = out / (name+'.sav')
    if seed is not None:
        assert len(seed)==131072
        path.write_bytes(seed)
    env = {k:v for k,v in os.environ.items() if not k.startswith("FLIP_RTC_")}
    env.update(FLIP_RTC_TICK="1", FLIP_RTC_TRACE="1")
    if writable:
        env["FLIP_RTC_WRITE"]="1"
    args = [exe,rom,path,"3",str(int(rtc)),"+"+str(raw-base),*seq.split(),"@"+name]
    r = subprocess.run(args,env=env,cwd=out,check=True,capture_output=True,timeout=45)
    assert b"Bad flash write" not in r.stdout+r.stderr
    writes = re.findall(r'epoch=(\d+) accepted=([01])',r.stderr.decode())
    (out/(name+'.log')).write_bytes(r.stdout + r.stderr)
    return path.read_bytes()[:131072], [(int(t),int(w)) for t,w in writes]

def screen(name):
    return (out/(name+'.rgb')).read_bytes()
def status(name):
    return screen(name)[145*720:158*720]
def anchors(seed):
    data=latest(seed)[1]
    assert data[68:72]==b'CAL3'
    a,b=struct.unpack_from('<ii',data,72)
    return a+origin,b+origin
def match(name, seed, raw, expected):
    # Exact pixels, including seconds bar, date, and local information line.
    after,w=run(name,'165',seed,raw)
    assert not w and after==seed
    _,w=run(name+'_ref','165',raw=expected,writable=True)
    assert not w and screen(name)==screen(name+'_ref'),name

print(rom.name,hashlib.sha256(rom.read_bytes()).hexdigest())
normal,w=run('accepted',edit,writable=True)
assert w==[(1797338100,1)] and latest(normal)[1][68:80]==blank
readonly,w=run('calibrated',edit)
assert w==[(1797338100,0)]*2
raw,target=anchors(readonly)
assert target==1797338100 and 4<=raw-base<=6
assert status('calibrated')!=status('accepted')
print('PASS read-only write rejection, corrected seconds:',target-raw)
for elapsed in (65,12*3600, 86400+90, 17*86400+65, 366*86400+1):
    match('off_'+str(elapsed),readonly,raw+elapsed,target+elapsed)
print('PASS cold boot +65 seconds, +12 hours, +1 day 90 seconds, new year and +366 days 1 second, all pixels exact')
after,w=run('active','165 T',readonly,raw+65)
assert after==readonly and not w and status('active') not in (status('calibrated'),status('accepted'))
# Subsequent changes replace the offset even if its sign reverses.
changed,w=run('negative','120 T D A D D A',readonly,raw+65)
a,b=anchors(changed)
assert len(w)==2 and a>b and b==target+60-7200
match('negative_reboot',changed,a+125,b+125)
print('PASS second edit reverses the offset without accumulating previous corrections')
# A removable or later write-capable RTC must clear, not reapply, the old correction.
restored,w=run('direct_again',edit,changed,a+140,writable=True)
assert len(w)==1 and w[0][1]==1 and latest(restored)[1][68:80]==blank
match('direct_reboot',restored,w[0][0]+65,w[0][0]+65)
print('PASS a verified hardware write clears the old correction, no double application')
# A home-zone switch on a calibrated unit keeps the same true UTC.
zone,w=run('home','120 T D D D A U A B 120',readonly,raw+120)
payload=latest(zone)[1]
assert not w and anchors(zone)==(raw,target)
assert payload[28:30]!=latest(readonly)[1][28:30]
match('home_boot',zone,raw+180,target+180)
print('PASS change home to UTC+5 with a calibrated UTC+9 basis, no extra hardware write or time jump')
# No synthetic calibration on unreadable clocks. Interrupted transactions should
# display the local warning and keep the last saved anchors for the next boot.
missing,w=run('unplugged',edit,readonly,rtc=False)
assert not w and missing==readonly and status('unplugged')!=status('calibrated')
match('reconnect',missing,raw+300,target+300)
reset,w=run('rewound','165 T',readonly,raw-600)
assert not w and reset==readonly and status('rewound')!=status('active')
print('PASS unplugged RTC keeps previous calibration, reattachment recovers, rewound chip flagged')
foreign=bytearray(b'\xff'*131072)
foreign[:6]=b'SAMPLE'
same,w=run('foreign',edit,bytes(foreign))
assert same==foreign and status('foreign')!=status('calibrated') and len(w)==2
print('PASS foreign save remains identical, save error overrides success text')
# Running modes after power-off: compare to an unmodified, directly set
# reference chip using the same wall time, through both sides of the reboot.
for name,keys in [('timer','120 S D D A R U A 120'),('watch','120 S D D D A A 120 x x 120')]:
    c,w=run(name,keys,readonly,raw+10)
    d,v=run(name+'_real',keys,normal,target+10)
    assert not w and not v
    assert anchors(c)==(raw,target)
    assert latest(c)[1][498 if name=='watch' else 502]==1
    def watch_compare(p,q):
        # The two separately generated journals differ by one record. Flash scan
        # time before starting TM2 varies, so a VBlank key can land 1 cs apart.
        assert p[:51]==q[:51] and p[55:68]==q[55:68] and p[80:100]==q[80:100] and p[108:]==q[108:]
        for start in (51,100,104):
            left,right=[int.from_bytes(z[start:start+4],'little') for z in (p,q)]
            assert 0<left<600 and abs(left-right)<=2
        assert p[51:55]==p[104:108] and q[51:55]==q[104:108]
    if name=='timer':
        assert screen(name)==screen(name+'_real')
    else:
        watch_compare(latest(c)[1],latest(d)[1])
    for sec in (90,360,1800):
        tag=name+'_'+str(sec)
        reboot,w=run(tag,'165',c,raw+sec)
        direct,v=run(tag+'_real','165',d,target+sec)
        assert not w and not v
        assert anchors(reboot)==(raw,target)
        u,s=latest(reboot)[1],latest(direct)[1]
        if name=='watch':
            assert reboot==c and direct==d
            watch_compare(u,s)
            # Exact clock header, minute/second cards, progress bar, controls.
            # Check the independently timed split values numerically above.
            def no_split(img):return img[:128*720]+img[141*720:]
            assert no_split(screen(tag))==no_split(screen(tag+'_real')),tag
        else:
            assert screen(tag)==screen(tag+'_real'),tag
            assert u[:68]+u[80:]==s[:68]+s[80:]
        if name=='timer' and sec==1800: assert u[56]==3
    print('PASS corrected',name,'matches direct chip at +90, +360 and +1800 seconds')
# Envelope of the time-setting UI: both anchors must be signed seconds since 2050,
# including differences too large to store as a single signed 32-bit offset.
for y,button,year in [(2000,'D',2099),(2099,'U',2000)]:
    epoch=int(datetime(y,1,5,8,5,30,tzinfo=timezone.utc).timestamp())
    c,w=run('wrap_'+str(y),'120 T D A L L L '+button+' A',raw=epoch)
    a,b=anchors(c)
    assert len(w)==2 and abs(a-b)>2**31 and datetime.fromtimestamp(b,timezone.utc).year==year
    match('span_'+str(y),c,a+70,b+70)
print('PASS full calendar span both directions (2000 to 2099 and back)')
for f in out.glob('*.rgb'):
    png(f.with_suffix('.png'),f.read_bytes())
