"""Measure painted image bounds in physical client pixels, not just Viewer::dx/dy."""

import ctypes as c, subprocess as sp, tempfile, time, os, sys
from ctypes import wintypes as wt
from pathlib import Path
from PIL import Image, ImageGrab, ImageCms
import numpy as np

root = Path(__file__).resolve().parents[1]
exe = (
    Path(sys.argv[1]).resolve()
    if len(sys.argv) > 1
    else root / "build/Release/BZViewer.exe"
)
u = c.windll.user32
u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
u.SetWindowPos.argtypes = [
    wt.HWND,
    wt.HWND,
    c.c_int,
    c.c_int,
    c.c_int,
    c.c_int,
    wt.UINT,
]


@c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
def find(h, _):
    global hwnd
    pid = wt.DWORD()
    u.GetWindowThreadProcessId(h, c.byref(pid))
    if proc.pid == pid.value and u.IsWindowVisible(h) and u.GetWindowTextLengthW(h):
        hwnd = h
    return True


def measure(name, hidden=False):
    time.sleep(0.38)
    pt = wt.POINT()
    u.ClientToScreen(hwnd, c.byref(pt))
    r = wt.RECT()
    u.GetClientRect(hwnd, c.byref(r))
    W, H = r.right, r.bottom
    im = np.asarray(
        ImageGrab.grab((pt.x, pt.y, pt.x + W, pt.y + H), all_screens=True).convert(
            "RGB"
        )
    )
    yy, xx = np.nonzero((im[:, :, 0] > 175) & (im[:, :, 1] < 90) & (im[:, :, 2] < 110))
    assert len(xx) > 5000, name
    bounds = (int(xx.min()), int(yy.min()), int(xx.max()) + 1, int(yy.max()) + 1)
    l, t, right, b = bounds
    x = (l + right - W) / 2
    y = (t + b - H) / 2
    print(
        name,
        "hidden" if hidden else "bar",
        W,
        H,
        bounds,
        "center-client",
        x,
        y,
        "center-canvas",
        x,
        y + (0 if hidden else 38 * dpi),
        flush=True,
    )
    source = next(sz for key, sz in cases if key == name)
    if "rotated" in name:
        source = source[::-1]
    canvas = H - (0 if hidden else round(76 * dpi))
    scale = min(1, W / source[0], canvas / source[1])
    return (
        abs(x) <= 1
        and abs(y + (0 if hidden else 38 * dpi)) <= 1
        and abs(right - l - scale * source[0]) <= 1.1
        and abs(b - t - scale * source[1]) <= 1.1
    )


with tempfile.TemporaryDirectory() as tmp:
    album = Path(tmp)
    profile = ImageCms.ImageCmsProfile(ImageCms.createProfile("sRGB")).tobytes()
    cases = [
        ("a-small.png", (311, 203)),
        ("b-wide.jpg", (3200, 810)),
        ("c-portrait.jpg", (601, 2101)),
        ("d-icc.jpg", (2600, 1700)),
        ("e-rotated.jpg", (2048, 1360)),
        ("f-icc.png", (307, 233)),
        ("g-icc.jpg", (509, 2501)),
    ]
    for name, size in cases:
        exif = Image.Exif()
        exif[274] = 6 if "rotated" in name else 1
        Image.new("RGB", size, (245, 28, 36)).save(
            album / name, exif=exif, icc_profile=profile if "icc" in name else None
        )
    with sp.Popen(
        [exe, album / cases[0][0]], env=dict(os.environ, LOCALAPPDATA=tmp)
    ) as proc:
        try:
            hwnd = None
            for i in range(120):
                u.EnumWindows(find, 0)
                if hwnd:
                    break
                time.sleep(0.025)
            assert hwnd
            dpi = u.GetDpiForWindow(hwnd) / 96
            assert u.SetWindowPos(hwnd, -1, 50, 50, int(960 * dpi), int(630 * dpi), 0)
            passed = []
            for i, (name, _) in enumerate(cases):
                if i:
                    u.PostMessageW(hwnd, 256, 39, 0)
                passed.append(measure(name))
                u.PostMessageW(hwnd, 256, 9, 0)
                passed.append(measure(name, True))
                u.PostMessageW(hwnd, 256, 9, 0)
            u.PostMessageW(hwnd, 16, 0, 0)
            assert proc.wait(timeout=5) == 0
            assert all(passed), passed
        finally:
            if proc.poll() is None:
                proc.kill()
