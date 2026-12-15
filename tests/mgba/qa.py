#!/usr/bin/env python3
"""FlipClock GBA cold-start QA. Usage: python3 qa.py ROM OUTPUTDIR [flash|sram]."""
from pathlib import Path
import argparse, hashlib, json, subprocess
from png import png
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('rom', type=Path)
p.add_argument('out', type=Path)
p.add_argument('mode', choices=['flash','sram'],nargs='?',default='flash')
p.add_argument('--extended',action='store_true',help='also test alarm, paused timer and paused stopwatch saves separately')
args=p.parse_args()
rom=args.rom.expanduser().resolve(strict=True)
out=args.out.expanduser().resolve()
exe=Path(__file__).resolve().parent/'run'
out.mkdir(exist_ok=True,parents=True)
if any(out.iterdir()):p.error(f'Use a new/empty output directory: {out}')
mode,n={'flash':('3',131072),'sram':('1',32768)}[args.mode]
def run(log,seq,save='state.sav'):
    # Match cold starts at the same elapsed second and animation phase.
    # "=N" waits until 45 frames into second N, clear of the tick boundary.
    frames=0
    tokens=[]
    for token in seq.split():
        if token.startswith('='):
            wait=60*int(token[1:])+45-frames
            if wait<0:raise ValueError(f'{log}: missed {token} at frame {frames}')
            token=str(wait)
        if token.isdigit():frames+=int(token)
        elif token[0] not in '@+':
            # run.c holds each key for four frames, then releases for 32 by default.
            frames+=4+(int(token[1:] or 0) or 32)
        tokens.append(token)
    with (out/(log+'.log')).open('wb') as f:
        r=subprocess.run([exe,rom,save,mode,'1',*tokens],cwd=out,stdout=f,stderr=subprocess.PIPE,timeout=40)
    (out/(log+'.stderr')).write_bytes(r.stderr)
    r.check_returncode()
def frame(name):return (out/(name+'.rgb')).read_bytes()
run('before','120 @boot T @menu D D @format A @changed U U A @cities D A @search U A @added B B R 110 =13 @clock2 T @menu2 B')
saved=(out/'state.sav').read_bytes()
(out/'before.sav').write_bytes(saved)
run('after','520 T B =13 @reboot T @re_menu A @re_city B B +60 120 @rtc_plus60')

checks={
'boot_nonblank':len(set(frame('boot')))>4,
'menu_opened':frame('menu')!=frame('boot'),
'format_toggled':frame('format')!=frame('changed'),
'city_list_changed':frame('cities')!=frame('added'),
'clock_changed':frame('boot')!=frame('clock2'),
'save_written':len(saved)>=n and saved[:n].count(255)<n,
'cold_boot_clock_matches':frame('clock2')==frame('reboot'),
'cold_boot_settings_match':frame('menu2')==frame('re_menu'),
'rtc_advanced':frame('reboot')!=frame('rtc_plus60'),
}
if args.extended:
    run('alarm','120 S @mode_initial D A U R U A 120 =9 @alarm_set S @mode_saved 120','alarm.sav')
    run('alarm_reload','=9 @alarm_boot S @mode_reloaded 120','alarm.sav')
    checks['alarm_on_at_boot']=frame('alarm_set')==frame('alarm_boot')!=frame('boot')
    checks['alarm_mode_restored']=frame('mode_saved')==frame('mode_reloaded')!=frame('mode_initial')
    for name,seq in [('timer','D D A R U'),('stopwatch','D D D A')]:
        run(name,'120 S '+seq+' @'+name+'_edit A 120 A 120 =12 @'+name+'_paused',name+'.sav')
        run(name+'_reload','=12 @'+name+'_boot',name+'.sav')
        checks[name+'_paused_restored']=frame(name+'_paused')==frame(name+'_boot')!=frame('boot') and frame(name+'_edit')!=frame(name+'_paused')
for f in out.glob('*.rgb'):png(f.with_suffix('.png'),f.read_bytes())
data=dict(rom=rom.name,sha256=hashlib.sha256(rom.read_bytes()).hexdigest(),mode=args.mode,save_size=len(saved),save_non_ff=n-saved[:n].count(255),prefix=saved[:16].hex(),bad_flash_write_count=sum(f.read_bytes().count(b'Bad flash write') for f in out.glob('*.log')),checks=checks,passed=all(checks.values()))
report=json.dumps(data,indent=2)
(out/'report.json').write_text(report+'\n')
print(report)
raise SystemExit(0 if data['passed'] else 1)
