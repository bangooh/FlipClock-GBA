"""Compare complete frames against a clean v1.0.2 tree without retaining large raw dumps."""
import hashlib, os, subprocess, sys, tempfile
from pathlib import Path

here = Path(__file__).resolve().parent
base = Path(sys.argv[1]).resolve()
names = ['render', 'screens', 'globe', 'astro', 'tide', 'analog']

with tempfile.TemporaryDirectory() as tmp:
    cmds = []
    for index, root in enumerate([base, here.parent]):
        src = root/'src'
        binary = Path(tmp)/str(index)
        defs = ['-DREFERENCE'] if not index else ['-DFLIPCLOCK_PROFILE']
        subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu11', '-O2', '-DHOST_BUILD',
                        '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections',
                        '-Wl,--gc-sections', *defs, '-I'+str(src), here/'compare_pages.c',
                        *[src/(name+'.c') for name in names], '-lm', '-o', binary], check=True)
        cmds.append(binary)
    for mode in ['info','moon','analog','places','lunar','edges','globe','cards']:
        size = 12 if mode == 'lunar' else 240*160
        a,b = [subprocess.Popen([cmd,mode],stdout=subprocess.PIPE) for cmd in cmds]
        digest = hashlib.sha256()
        frames = 0
        try:
            while True:
                x,y = a.stdout.read(size),b.stdout.read(size)
                if x!=y:
                    diff = [i for i,(u,v) in enumerate(zip(x,y)) if u!=v]
                    raise ValueError((mode,frames,len(diff),[(i%240,i//240,x[i],y[i]) for i in diff[:8]]))
                if not x: break
                assert len(x)==size
                frames += 1
                digest.update(x)
            assert a.wait()==0 and b.wait()==0 and frames
            print('PASS',mode,frames,digest.hexdigest(),flush=True)
        finally:
            for p in [a,b]:
                if p.poll() is None: p.kill()
                p.wait()
