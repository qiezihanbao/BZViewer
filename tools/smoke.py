"""Black box smoke test for the D2D image path. Run verify.py first."""
from pathlib import Path
import ctypes as c, time, subprocess as sp
from ctypes import wintypes as wt
root=Path(__file__).resolve().parents[1]
u=c.windll.user32
@c.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)
def find(h,_):
    global hwnd
    pid=wt.DWORD();u.GetWindowThreadProcessId(h,c.byref(pid))
    if pid.value==p.pid and u.IsWindowVisible(h):hwnd=h
    return True
for name in ('plain.jpg','icc.jpg','alpha.png'):
    p=sp.Popen([root/'build/Release/BZViewer.exe','--trace',root/'build/verification'/name],stdout=sp.PIPE);hwnd=0
    try:
        for i in range(80):
            time.sleep(.05);u.EnumWindows(find,0)
            if hwnd:break
        assert hwnd
        def key(v,delay=.4):
            assert u.PostMessageW(hwnd,256,v,0)
            time.sleep(delay)
        time.sleep(.4);key(49,.6)
        for i in range(10):key(189,.03)
        time.sleep(.25);key(48);key(122);key(27);key(39);key(37);end=time.perf_counter();key(27,.05)
        data,err=p.communicate(timeout=5);assert p.returncode==0
        rows=[list(map(int,r.split(b','))) for r in data.splitlines()];print(name,round(time.perf_counter()-end,3),len(rows),[max(c) for c in zip(*rows)])
        if name=="alpha.png":assert any(r[:2]==[1360,2048] for r in rows),"EXIF navigation timed out"
        assert any(row[6] for row in rows), 'no mip'
        assert any(row[7] for row in rows), 'no async upload'
        if name=='plain.jpg':assert any(row[4] and row[9] for row in rows),'no ROI'
        if name=='icc.jpg':assert any(row[8] for row in rows),'no ICC effect'
    finally:
        if p.poll() is None:p.kill()
