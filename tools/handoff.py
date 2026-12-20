"""Run verify.py first. Exercise a real, visible WARP->GPU transition on Windows."""
import ctypes as c
from ctypes import wintypes as wt
import os, subprocess as sp, time
from pathlib import Path
from PIL import ImageGrab, ImageChops, ImageStat

root = Path(__file__).resolve().parents[1]
exe = root/'build/Release/BZViewer.exe'
image = root/'build/verification/icc.jpg'
user = c.WinDLL('user32', use_last_error=True)
user.SetWindowPos.argtypes = [wt.HWND, wt.HWND, c.c_int, c.c_int, c.c_int, c.c_int, wt.UINT]
user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
base = dict(os.environ, FLUXENT_FORCE_WARP='0', BZ_DIRECT_GPU='0', BZ_TEST_NO_GPU='0',
            BZ_TEST_NO_ATTACH='0', BZ_TEST_DELAY='0', BZ_TEST_ZOOM='0')


def exercise(action):
    env = dict(base, BZ_TEST_DELAY='1')
    with sp.Popen([exe, '--trace', image], stdout=sp.PIPE, env=env) as proc:
        try:
            hwnd = None
            @c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
            def find(h, _):
                nonlocal hwnd
                pid = wt.DWORD()
                user.GetWindowThreadProcessId(h, c.byref(pid))
                if pid.value == proc.pid and user.IsWindowVisible(h):
                    title = c.create_unicode_buffer(512)
                    user.GetWindowTextW(h, title, 512)
                    if title.value.startswith(image.name): hwnd = h
                return True
            for _ in range(160):
                time.sleep(.02); user.EnumWindows(find, 0)
                if hwnd: break
            assert hwnd
            def post(msg, wp=0, lp=0):
                assert user.PostMessageW(hwnd, msg, wp, lp)
            time.sleep(.10)
            if action == 'static':
                post(513,1,300 | 300<<16); post(514,0,300 | 300<<16)
                post(256,39); time.sleep(1.35); post(16)
                rows = [list(map(int,r.split(b','))) for r in proc.communicate(timeout=5)[0].splitlines()]
                assert proc.returncode == 0 and rows[-1][15]>1 and all(r[10:12]==[1,0] for r in rows), rows
                print('static, click and navigation stayed WARP')
                return
            if action == 'close':
                post(256,189); time.sleep(.05)
                post(16); assert proc.wait(timeout=5) == 0
                return
            if action == 'drag':
                post(513,1,300 | 300<<16); post(512,1,342 | 323<<16); post(514,0,342 | 323<<16)
                time.sleep(1.45)
            elif action == 'navigate':
                post(256,189); time.sleep(.04)
                for key in [39, 37, 39, 37, 39, 122]: post(256, key)
                time.sleep(1.5)
                post(256, 27)
            else:
                assert user.SetWindowPos(hwnd, -1, user.GetSystemMetrics(76)+18,
                                         user.GetSystemMetrics(77)+270, 1120, 760, 0x10), (hwnd, c.get_last_error(), proc.poll())
                post(256, 49); time.sleep(.08)
                post(513, 1, 300 | 300<<16); post(512, 1, 342 | 323<<16); post(514, 0, 342 | 323<<16)
                time.sleep(.32)
                pt = wt.POINT(); user.ClientToScreen(hwnd, c.byref(pt))
                box = (pt.x+50, pt.y+50, pt.x+950, pt.y+500)
                frames = []
                end = time.monotonic()+1.1
                while time.monotonic() < end:
                    shot = ImageGrab.grab(box, all_screens=True).convert('RGB')
                    shot.thumbnail((360,180)); frames.append(shot)
                    time.sleep(.01)
                for name, im in [('warp', frames[0]), ('gpu', frames[-1])]:
                    im.save(root/f'build/switch-{name}.png')
                diffs = [max(ImageStat.Stat(ImageChops.difference(frames[0], im)).mean) for im in frames]
                print('screen samples',len(frames),'max mean channel diff',max(diffs))
                assert len(frames)>=3 and min(ImageStat.Stat(frames[0]).stddev)>5 and max(diffs)<3
            post(16)
            data, _ = proc.communicate(timeout=5)
            rows = [list(map(int, r.split(b','))) for r in data.splitlines()]
            assert proc.returncode == 0 and rows[0][10:12]==[1,0], rows
            i = next(i for i,r in enumerate(rows) if r[10]==0)
            before, after = rows[i-1:i+1]
            print(action, before, after)
            assert after[11]==0 and before[:10]==after[:10] and before[12:]==after[12:]
            assert all(not r[10] for r in rows[i:])
            if action=='pan': assert after[4] and after[8] and after[12]==10000 and after[13] and after[14]
            elif action=='drag': assert after[13] and after[14]
            else: assert after[15] > 1 and after[0]
        finally:
            if proc.poll() is None: proc.kill()


for fault in ['BZ_TEST_NO_GPU', 'BZ_TEST_NO_ATTACH']:
    result = sp.run([exe,'--bench',image],env={**base, fault:'1','BZ_TEST_ZOOM':'1'}, capture_output=True, timeout=6, check=True)
    diag = list(map(int, result.stderr.split(b',')))
    assert diag[:2]==[1,1] and diag[3]<0 and diag[-2]==0 and bool(diag[-3])==(fault=='BZ_TEST_NO_ATTACH'), diag
    print(fault, 'WARP fallback OK')
for action in ['static', 'close', 'drag', 'pan', 'navigate']:
    exercise(action)
print('handoff tests passed')
