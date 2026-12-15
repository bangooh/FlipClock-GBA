"""Verify cross-bank rollover and damage recovery on a forced FLASH1M + RTC cartridge."""
import subprocess,sys,zlib,struct,json
from pathlib import Path
exe=Path(__file__).resolve().parent/'run'
rom=Path(sys.argv[1]).resolve(strict=True)
out=Path(sys.argv[2]).resolve()
out.mkdir(parents=True,exist_ok=True)
assert not any(out.iterdir())
sav=out/'test.sav'
def run(tag,cmd,device=3,rtc=1):
    r=subprocess.run([exe,rom,sav,str(device),str(rtc),*cmd.split()],cwd=out,capture_output=True,check=True,timeout=25)
    (out/(tag+'.log')).write_bytes(r.stdout+r.stderr)
    assert b'Bad flash write' not in r.stdout
def valid(data):
    records=[]
    for a in [0,65536]:
        for i in range(7):
            off=a+528*i
            b=data[off:off+528]
            if b[:4]==b'FCR1' and b[15]==0x5a and zlib.crc32(b[:8]+b[16:])==int.from_bytes(b[8:12],'little'):
                records.append((int.from_bytes(b[4:8],'little'),off,b[16:]))
    return sorted(records,reverse=True)
def image(f): return (out/(f+'.rgb')).read_bytes()
def write_test(seq):
    run('test','120 T D D '+('A '*seq)+'120 @before')
    b=sav.read_bytes()
    print('Generation list:',[r[0] for r in valid(b)])
    assert valid(b)[0][0]==seq and valid(b)[1][0]==seq-1
    assert b[4096:65536]+b[65536+4096:131072]==bytes([255])*122880
    run('boot','120 T D D 120 @boot A 120 @alternate')
    assert image('before')==image('boot')!=image('alternate')
    latest,off,data=valid(b)[0]
    for reason,index in [('payload',17),('checksum',8),('commit',15)]:
        changed=bytearray(b)
        changed[off+index]^=0x01
        sav.write_bytes(changed)
        run(reason,'120 T D D 120 @old A 120 @restored')
        assert image('old')==image('alternate') and image('restored')==image('before')
        assert valid(sav.read_bytes())[0][0]==latest
        run(reason+'_reload','120 T D D 120 @new')
        assert image('new')==image('before')
        print('PASS',reason,'fallback, rewrite and cold boot')
    print('PASS',seq,'commits, erase/reuse in both banks and menu cold boot')
write_test(33)
sav.unlink()
run('auto','120 T D D A 120 @auto',-1,-1)
b=sav.read_bytes()
print('Auto-detection',len(b),'bytes',len(valid(b)),'records')
assert len(b)>=131072 and len(valid(b))==1
run('auto_reload','120 T D D 120 @a_reload',-1,-1)
assert image('auto')==image('a_reload')
print('PASS automatic save detection and reload')
from png import png
for name,keys in [('timer','S D D A R U A'),('watch','S D D D A A')]:
    sav.unlink()
    run(name, '120 '+keys+' 100 @'+name+'_initial 300')
    raw=sav.read_bytes()
    run(name+'_restart', '+60 120 @'+name+'_after60')
    assert image(name+'_initial')!=image(name+'_after60')
    assert raw[:131072]==sav.read_bytes()[:131072]
    print('PASS running '+name+' resume with +60s RTC and no redundant writes')
sav.unlink()
run('splits','120 S D D D A A '+'x15 '*99+' A 120 @splits')
seq,off,data=valid(sav.read_bytes())[0]
assert data[50]==99 and all(data[100+i*4:104+i*4]!=b'\xff'*4 for i in range(99))
# Compare every split's numeric display. PAUSED changes colour at 30-frame intervals.
run('splits_pre','120 '+ ' '.join('@p%d U10'%n for n in range(99)))
run('splits_reload','120 @splits_again '+ ' '.join('@r%d U10'%n for n in range(99)))
def numeric(name):
    b=image(name)
    return b[:128*720]+b''.join(b[i*720+3*70:i*720+720] for i in range(128,140))+b[140*720:]
assert numeric('splits')==numeric('splits_again')
assert all(numeric('p%d'%n)==numeric('r%d'%n) for n in range(99))
assert len(set(numeric('p%d'%n) for n in range(99)))==99
assert valid(sav.read_bytes())[0][2]==data

print('PASS 99 splits recovered, generation',seq)
for f in out.glob('*.rgb'):png(f.with_suffix('.png'),f.read_bytes())
