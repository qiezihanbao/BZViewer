"""Run from the source tree: python tools/bench.py [-n 10] [images ...]"""
import argparse, csv, ctypes, math, statistics, subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
exe = ROOT/'build/Release/BZViewer.exe'
freq = ctypes.c_longlong()
ctypes.windll.kernel32.QueryPerformanceFrequency(ctypes.byref(freq))

def sample_files():
    from PIL import Image
    import numpy as np
    folder = ROOT/'build/samples'
    folder.mkdir(exist_ok=True)
    for width, height, ext in [(6000,4000,'jpg'),(3840,2160,'png')]:
        file = folder/f'{width}x{height}.{ext}'
        if not file.exists():
            # Reproducible textured RGB gradients, not a solid-color compression best case.
            rng = np.random.default_rng(1234)
            y,x = np.ogrid[:height,:width]
            a = np.empty((height,width,3),dtype=np.uint8)
            a[:,:,0] = 25 + x*190//width
            a[:,:,1] = 35 + y*190//height
            a[:,:,2] = 130 + 80*np.cos(x/108+y/179)
            noise = rng.integers(0,28,(height,width,1),dtype=np.uint8)
            Image.fromarray(a+noise).save(file,quality=92,compress_level=3)
        yield file

def run(path):
    cmd = [exe,'--bench'] + ([path] if path else [])
    start = ctypes.c_longlong()
    ctypes.windll.kernel32.QueryPerformanceCounter(ctypes.byref(start))
    data = subprocess.run(cmd, capture_output=True, check=True, timeout=30).stdout
    shown,submit,flush,ws,private,commit,peak,w,h,tw,th,frames,dpi,init = map(int,data.strip().split(b','))
    assert shown>start.value and flush>=max(shown,submit) and bool(w)==bool(path), data
    times = [round((v-start.value)*1000/freq.value,3) for v in (shown,submit,flush)]
    return [path.name if path else 'empty',*times,*[round(v/1048576,3) for v in (private,ws,commit,peak)],w,h,tw,th,frames,dpi,round(init*1000/freq.value,3)]

if __name__=='__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('-n',type=int,default=10)
    ap.add_argument('images',nargs='*',type=Path)
    ap.add_argument('--out',type=Path,default=ROOT/'build/bench.csv')
    opt = ap.parse_args()
    cases = [None] + ([f.resolve(strict=True) for f in opt.images] or list(sample_files()))
    with opt.out.open('w',newline='',encoding='utf-8-sig') as fp:
        csvout = csv.writer(fp)
        csvout.writerow('run,case,show_ms,submit_ms,flush_ms,private_ws_MiB,ws_MiB,private_commit_MiB,peak_ws_MiB,width,height,texture_w,texture_h,frames,dpi,host_init_ms'.split(','))
        rows = [[] for _ in cases]
        for i in range(opt.n+1):
            for j,case in enumerate(cases):
                r = run(case)
                csvout.writerow([i,*r]);fp.flush()
                if i: rows[j].append(r)
                else: print('warmup',r,flush=True)
        for group in rows:
            median = [round(statistics.median(col),2) for col in list(zip(*group))[1:8]]
            p95 = sorted(r[3] for r in group)[math.ceil(len(group)*.95)-1]
            print(group[0][0],median,'flush P95',p95,flush=True)
